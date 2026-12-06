// Copyright (c) 2020 John Pursey
//
// Use of this source code is governed by an MIT-style License that can be found
// in the LICENSE file or at https://opensource.org/licenses/MIT.

#include "gb/imgui/imgui_instance.h"

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <string_view>
#include <vector>

#include "absl/log/log.h"
#include "absl/memory/memory.h"
#include "absl/types/span.h"
#include "gb/file/file.h"
#include "gb/file/file_system.h"
#include "gb/image/image_view.h"
#include "gb/imgui/imgui_shaders.h"
#include "gb/render/binding.h"
#include "gb/render/binding_data.h"
#include "gb/render/draw_list.h"
#include "gb/render/material.h"
#include "gb/render/material_type.h"
#include "gb/render/mesh.h"
#include "gb/render/mesh_view.h"
#include "gb/render/render_system.h"
#include "gb/render/render_view.h"
#include "gb/render/sampler_options.h"
#include "gb/render/texture.h"
#include "gb/render/texture_array.h"
#include "imgui_internal.h"

ImFileHandle ImFileOpen(const char* filename, const char* mode) {
  auto* instance = gb::ImGuiInstance::GetActive();
  if (instance == nullptr) {
    return nullptr;
  }
  auto* file_system = instance->GetContext().GetPtr<gb::FileSystem>();

  gb::FileFlags flags = gb::FromFopenMode(mode);
  if (flags.IsEmpty()) {
    return nullptr;
  }

  auto file = file_system->OpenFile(filename, flags);
  if (file == nullptr) {
    return nullptr;
  }
  if (mode[0] == 'a') {
    if (file->SeekEnd() < 0) {
      return nullptr;
    }
  }
  return file.release();
}

bool ImFileClose(ImFileHandle handle) {
  delete static_cast<gb::File*>(handle);
  return true;
}

// ImGui treats a size of -1 as an error.
uint64_t ImFileGetSize(ImFileHandle handle) {
  auto* file = static_cast<gb::File*>(handle);
  if (file == nullptr) {
    return static_cast<uint64_t>(-1);
  }
  auto position = file->GetPosition();
  auto size = file->SeekEnd();
  position = file->SeekTo(position);
  if (position < 0 || size < 0) {
    LOG(ERROR) << "Error determining file size in ImGui.";
    return static_cast<uint64_t>(-1);
  }
  return static_cast<uint64_t>(size);
}

// Like fread() and fwrite(), these return the number of whole items read or
// written.
uint64_t ImFileRead(void* data, uint64_t size, uint64_t count,
                    ImFileHandle handle) {
  auto* file = static_cast<gb::File*>(handle);
  if (file == nullptr || size == 0) {
    return 0;
  }
  return static_cast<uint64_t>(
             file->Read(data, static_cast<int64_t>(size * count))) /
         size;
}

uint64_t ImFileWrite(const void* data, uint64_t size, uint64_t count,
                     ImFileHandle handle) {
  auto* file = static_cast<gb::File*>(handle);
  if (file == nullptr || size == 0) {
    return 0;
  }
  return static_cast<uint64_t>(
             file->Write(data, static_cast<int64_t>(size * count))) /
         size;
}

namespace gb {

namespace {

struct ImGuiViewConstants {
  float scale_x, scale_y;
  float offset_x, offset_y;
};

// ImGui's vertices are copied directly into the mesh.
struct ImGuiVertex {
  float x, y;
  float u, v;
  Pixel pixel;
};
static_assert(sizeof(ImGuiVertex) == sizeof(ImDrawVert) &&
                  offsetof(ImGuiVertex, u) == offsetof(ImDrawVert, uv) &&
                  offsetof(ImGuiVertex, pixel) == offsetof(ImDrawVert, col),
              "ImGuiVertex must match ImDrawVert");

// Render types, shared by every instance on a render system.
constexpr std::string_view kViewConstantsName = "ImGuiViewConstants";
constexpr std::string_view kSamplerInfoName = "ImGuiSamplerInfo";
constexpr std::string_view kVertexName = "ImGuiVertex";
constexpr std::string_view kBindingLayoutName = "ImGui";

// ImGui's draw callback for resetting the render state is any function the
// renderer chooses, which Draw() looks for, but never calls.
void ResetRenderState(const ImDrawList* draw_list, const ImDrawCmd* cmd) {}

// Returns a rectangle of ImGui's texture data as RGBA pixels. An Alpha8 texture
// is white, with its alpha.
std::vector<Pixel> GetImGuiPixels(ImTextureData* data, int x, int y, int width,
                                  int height) {
  std::vector<Pixel> pixels;
  if (data->Format == ImTextureFormat_RGBA32) {
    ImageView(data->Width, data->Height, data->GetPixels())
        .GetRegion(x, y, width, height)
        .GetAll(&pixels);
    return pixels;
  }
  pixels.reserve(width * height);
  for (int row = y; row < y + height; ++row) {
    const auto* alpha = static_cast<const uint8_t*>(data->GetPixelsAt(x, row));
    for (int column = 0; column < width; ++column) {
      pixels.emplace_back(255, 255, 255, alpha[column]);
    }
  }
  return pixels;
}

}  // namespace

std::unique_ptr<ImGuiInstance> ImGuiInstance::Create(CreateContract contract) {
  ValidatedContext context = std::move(contract);
  if (!context.IsValid()) {
    LOG(ERROR) << "Failed to create ImGuiInstance";
    return nullptr;
  }
  ImGuiContext* previous_imgui_context = ImGui::GetCurrentContext();
  ImGuiContext* imgui_context = ImGui::CreateContext();
  ImGui::SetCurrentContext(imgui_context);
  context.SetPtr(imgui_context);
  auto instance = absl::WrapUnique(new ImGuiInstance(std::move(context)));
  if (!instance->Init()) {
    instance.reset();
    ImGui::SetCurrentContext(previous_imgui_context);
    return nullptr;
  }
  return instance;
}

ImGuiInstance::ImGuiInstance(ValidatedContext context)
    : context_(std::move(context)) {
  ImGuiIO& io = ImGui::GetIO();
  io.UserData = this;
  io.BackendRendererName = "gb_imgui";
  io.BackendFlags |= ImGuiBackendFlags_RendererHasTextures;
  ImGui::GetPlatformIO().DrawCallback_ResetRenderState = &ResetRenderState;
  base_style_ = ImGui::GetStyle();
}

ImGuiInstance::~ImGuiInstance() {
  // The hooks are removed from the context, so before it is destroyed.
  pilot_hooks_.reset();
  ImGui::DestroyContext(context_.GetPtr<ImGuiContext>());
}

bool ImGuiInstance::Init() {
  if (Pilot* pilot = context_.GetPtr<Pilot>(); pilot != nullptr) {
    pilot_hooks_ = std::make_unique<internal::ImGuiPilotHooks>(
        pilot, context_.GetPtr<ImGuiContext>());
  }

  auto* render_system = context_.GetPtr<RenderSystem>();

  const RenderDataType* view_constants_type =
      render_system->RegisterConstantsType<ImGuiViewConstants>(
          kViewConstantsName);
  const RenderDataType* material_constants =
      render_system->RegisterConstantsType<float>(kSamplerInfoName);
  const VertexType* vertex_type =
      render_system->RegisterVertexType<ImGuiVertex>(
          kVertexName,
          {ShaderValue::kVec2, ShaderValue::kVec2, ShaderValue::kColor});
  if (view_constants_type == nullptr || material_constants == nullptr ||
      vertex_type == nullptr) {
    LOG(ERROR) << "Could not register ImGui render types";
    return false;
  }
  auto view_binding =
      Binding()
          .SetShaders(ShaderType::kVertex)
          .SetLocation(BindingSet::kView, 0)
          .SetConstants(view_constants_type, DataVolatility::kPerFrame);
  BindingLayout* binding_layout =
      render_system->RegisterBindingLayout(kBindingLayoutName, {view_binding});
  view_ = render_system->CreateView(binding_layout,
                                    context_.GetValue<int>(kKeyViewOrder));
  if (view_ == nullptr) {
    LOG(ERROR) << "Could not create ImGui render view";
    return false;
  }

// Enable to debug or change the shaders from source in the BlockWorld example.
// This loads SPIR-V, so it is for Vulkan only, not a web build.
#if 0
  auto vertex_code =
      render_system->LoadShaderCode("asset:/shaders/imgui_shader.vert.spv");
  if (vertex_code == nullptr) {
    LOG(ERROR) << "Failed to load ImGui vertex shader.";
    return false;
  }
  auto fragment_code =
      render_system->LoadShaderCode("asset:/shaders/imgui_shader.frag.spv");
  if (fragment_code == nullptr) {
    LOG(ERROR) << "Failed to load ImGui fragement shader.";
    return false;
  }
#else
  auto vertex_code =
      render_system->CreateShaderCode(internal::GetImGuiVertexShaderCode());
  auto fragment_code =
      render_system->CreateShaderCode(internal::GetImGuiFragmentShaderCode());
#endif

  auto* vertex_shader = render_system->CreateShader(
      &resources_, ShaderType::kVertex, std::move(vertex_code), {view_binding},
      {ShaderParam(ShaderValue::kVec2, 0), ShaderParam(ShaderValue::kVec2, 1),
       ShaderParam(ShaderValue::kVec4, 2)},
      {ShaderParam(ShaderValue::kVec4, 0), ShaderParam(ShaderValue::kVec2, 1)});
  auto* fragment_shader = render_system->CreateShader(
      &resources_, ShaderType::kFragment, std::move(fragment_code),
      {Binding()
           .SetShaders(ShaderType::kFragment)
           .SetLocation(BindingSet::kMaterial, 0)
           .SetTexture(),
       Binding()
           .SetShaders(ShaderType::kFragment)
           .SetLocation(BindingSet::kMaterial, 1)
           .SetTextureArray(),
       Binding()
           .SetShaders(ShaderType::kFragment)
           .SetLocation(BindingSet::kMaterial, 2)
           .SetConstants(material_constants)},
      {ShaderParam(ShaderValue::kVec4, 0), ShaderParam(ShaderValue::kVec2, 1)},
      {});
  auto* material_type = render_system->CreateMaterialType(
      &resources_, binding_layout, vertex_type, vertex_shader, fragment_shader,
      MaterialConfig()
          .SetCullMode(CullMode::kNone)
          .SetDepthMode(DepthMode::kNone));
  if (material_type == nullptr) {
    LOG(ERROR) << "Failed to create ImGui material type";
    return false;
  }

  // -1 indicates the texture should be used instead of the texture array. A
  // material sets only the one it uses, and the other draws with its default.
  material_type->GetDefaultMaterialBindingData()->SetConstants<float>(2, -1.0f);

  material_ = render_system->CreateMaterial(&resources_, material_type);
  if (material_ == nullptr) {
    LOG(ERROR) << "Failed to create ImGui material";
    return false;
  }
  mesh_ = render_system->CreateMesh(&resources_, vertex_type,
                                    DataVolatility::kPerFrame, 1000, 1000);
  if (mesh_ == nullptr) {
    LOG(ERROR) << "Failed to create ImGui render resources";
    return false;
  }
  instance_data_ = material_->CreateInstanceBindingData();
  if (instance_data_ == nullptr) {
    LOG(ERROR) << "Failed to create ImGui instance data";
    return false;
  }
  return true;
}

void ImGuiInstance::SetActive() {
  ImGui::SetCurrentContext(context_.GetPtr<ImGuiContext>());
}

void ImGuiInstance::SetContentScale(float scale) {
  if (!(scale > 0.0f)) {
    LOG(ERROR) << "Invalid GUI content scale: " << scale;
    return;
  }
  ImGuiStyle& style = context_.GetPtr<ImGuiContext>()->Style;
  style = base_style_;
  style.ScaleAllSizes(scale);
  style.FontScaleDpi = scale;
}

ImTextureID ImGuiInstance::AddTexture(gb::Texture* texture) {
  if (texture == nullptr) {
    LOG(ERROR) << "Null texture added to the GUI";
    return nullptr;
  }
  const std::pair<const Resource*, int> key = {texture, -1};
  auto it = texture_materials_.find(key);
  if (it != texture_materials_.end()) {
    return static_cast<ImTextureID>(it->second);
  }
  if (!resources_.Add(texture)) {
    LOG(ERROR) << "Texture added to the GUI is from another resource system";
    return nullptr;
  }
  Material* material = CreateTextureMaterial();
  if (material == nullptr) {
    return nullptr;
  }
  material->GetMaterialBindingData()->SetTexture(0, texture);
  texture_materials_[key] = material;
  return static_cast<ImTextureID>(material);
}

ImTextureID ImGuiInstance::AddTexture(gb::TextureArray* texture_array,
                                      int index) {
  if (texture_array == nullptr || index < 0 ||
      index >= texture_array->GetCount()) {
    LOG(ERROR) << "Invalid texture array or index added to the GUI";
    return nullptr;
  }
  const std::pair<const Resource*, int> key = {texture_array, index};
  auto it = texture_materials_.find(key);
  if (it != texture_materials_.end()) {
    return static_cast<ImTextureID>(it->second);
  }
  if (!resources_.Add(texture_array)) {
    LOG(ERROR)
        << "Texture array added to the GUI is from another resource system";
    return nullptr;
  }
  Material* material = CreateTextureMaterial();
  if (material == nullptr) {
    return nullptr;
  }
  material->GetMaterialBindingData()->SetTextureArray(1, texture_array);
  material->GetMaterialBindingData()->SetConstants<float>(
      2, static_cast<float>(index));
  texture_materials_[key] = material;
  return static_cast<ImTextureID>(material);
}

Material* ImGuiInstance::CreateTextureMaterial() {
  auto* material = context_.GetPtr<RenderSystem>()->CreateMaterial(
      &resources_, material_->GetType());
  if (material == nullptr) {
    LOG(ERROR) << "Failed to create GUI texture";
  }
  return material;
}

ImTextureID ImGuiInstance::SetDrawDefaults(DrawList* draw) {
  draw->SetMaterial(material_);
  draw->SetMesh(mesh_, instance_data_.get());
  return static_cast<ImTextureID>(material_);
}

bool ImGuiInstance::UpdateImGuiTextures(ImDrawData* draw_data) {
  if (draw_data->Textures == nullptr) {
    return true;
  }
  bool ready = true;
  for (ImTextureData* data : *draw_data->Textures) {
    switch (data->Status) {
      case ImTextureStatus_WantCreate:
        ready = AddImGuiTexture(data) && ready;
        break;
      case ImTextureStatus_WantUpdates:
        ready = UpdateImGuiTexture(data) && ready;
        break;
      case ImTextureStatus_WantDestroy:
        RemoveImGuiTexture(data);
        break;
      default:
        break;
    }
  }
  return ready;
}

bool ImGuiInstance::AddImGuiTexture(ImTextureData* data) {
  auto* render_system = context_.GetPtr<RenderSystem>();
  ImGuiTexture imgui_texture;

  // ImGui's texture coordinates stay within the texture, which it samples
  // without filtering, so nothing is ever read past its edge. WebGPU has no
  // clamp to a border color. ImGui writes parts of the texture as it adds to
  // it, which a kStaticWrite texture may not allow once it has been drawn.
  imgui_texture.texture = render_system->CreateTexture(
      &imgui_texture.resources, DataVolatility::kStaticReadWrite, data->Width,
      data->Height,
      SamplerOptions().SetFilter(false).SetMipmap(false).SetAddressMode(
          SamplerAddressMode::kClampEdge));
  Material* material = render_system->CreateMaterial(&imgui_texture.resources,
                                                     material_->GetType());
  if (imgui_texture.texture == nullptr || material == nullptr ||
      !imgui_texture.texture->Set(
          GetImGuiPixels(data, 0, 0, data->Width, data->Height))) {
    LOG_EVERY_N_SEC(ERROR, 1) << "Failed to create GUI texture";
    return false;
  }
  material->GetMaterialBindingData()->SetTexture(0, imgui_texture.texture);
  imgui_textures_[data] = std::move(imgui_texture);
  data->SetTexID(static_cast<ImTextureID>(material));
  data->SetStatus(ImTextureStatus_OK);
  return true;
}

bool ImGuiInstance::UpdateImGuiTexture(ImTextureData* data) {
  auto it = imgui_textures_.find(data);
  if (it == imgui_textures_.end()) {
    LOG_EVERY_N_SEC(ERROR, 1) << "GUI texture to update was never created";
    RemoveImGuiTexture(data);
    return false;
  }

  const ImTextureRect& rect = data->UpdateRect;
  if (!it->second.texture->SetRegion(
          rect.x, rect.y, rect.w, rect.h,
          GetImGuiPixels(data, rect.x, rect.y, rect.w, rect.h))) {
    LOG_EVERY_N_SEC(ERROR, 1) << "Failed to update GUI texture";

    // ImGui asks for it to be created again, with all its pixels.
    RemoveImGuiTexture(data);
    return false;
  }
  data->SetStatus(ImTextureStatus_OK);
  return true;
}

void ImGuiInstance::RemoveImGuiTexture(ImTextureData* data) {
  // The render system keeps what the GPU still uses until it is done with it.
  imgui_textures_.erase(data);
  data->SetTexID(ImTextureID_Invalid);
  data->SetStatus(ImTextureStatus_Destroyed);
}

void ImGuiInstance::Draw(ImDrawData* draw_data) {
  if (!IsActive()) {
    return;
  }
  if (draw_data == nullptr) {
    ImGui::Render();
    draw_data = ImGui::GetDrawData();
  }
  if (!UpdateImGuiTextures(draw_data)) {
    return;
  }
  if (draw_data->DisplaySize.x <= 0.0f || draw_data->DisplaySize.y <= 0.0f) {
    return;
  }
  if (draw_data->TotalVtxCount > kMaxMeshVertices) {
    LOG_EVERY_N_SEC(ERROR, 1)
        << "GUI has " << draw_data->TotalVtxCount
        << " vertices, which is more than the maximum of " << kMaxMeshVertices;
    return;
  }

  // Mesh::Set() keeps the current buffers if larger ones can't be created, so
  // a failure only skips this frame.
  if (draw_data->TotalVtxCount > mesh_->GetVertexCapacity() ||
      draw_data->TotalIdxCount > mesh_->GetTriangleCapacity() * 3) {
    const int max_vertices =
        std::clamp(draw_data->TotalVtxCount * 2, mesh_->GetVertexCapacity(),
                   kMaxMeshVertices);
    const int max_indices = std::max(draw_data->TotalIdxCount * 2,
                                     mesh_->GetTriangleCapacity() * 3);
    if (!mesh_->Set(absl::Span<const ImGuiVertex>(),
                    absl::Span<const Triangle>(), max_vertices,
                    max_indices / 3)) {
      LOG(ERROR) << "Failed to grow mesh for GUI!";
      return;
    }
  }
  auto mesh_view = mesh_->Edit();
  if (mesh_view == nullptr) {
    LOG_EVERY_N_SEC(ERROR, 1) << "Failed to edit mesh for GUI!";
    return;
  }
  mesh_view->RemoveVertices(0, mesh_view->GetVertexCount());
  mesh_view->RemoveTriangles(0, mesh_view->GetTriangleCount());

  auto* render_system = context_.GetPtr<RenderSystem>();
  auto dimensions = render_system->GetFrameDimensions();
  float frame_width = static_cast<float>(dimensions.width);
  float frame_height = static_cast<float>(dimensions.height);

  DrawList draw;
  ImTextureID last_texture_id = SetDrawDefaults(&draw);
  ImVec2 clip_off = draw_data->DisplayPos;
  ImVec2 clip_scale = draw_data->FramebufferScale;
  int vertex_offset = 0;
  int index_offset = 0;
  for (const ImDrawList* cmd_list : draw_data->CmdLists) {
    mesh_view->AddVertices(absl::MakeConstSpan(
        reinterpret_cast<ImGuiVertex*>(cmd_list->VtxBuffer.Data),
        cmd_list->VtxBuffer.Size));
    mesh_view->AddTriangles(absl::MakeConstSpan(cmd_list->IdxBuffer.Data,
                                                cmd_list->IdxBuffer.Size));
    for (int i = 0; i < cmd_list->CmdBuffer.Size; i++) {
      const ImDrawCmd* cmd = &cmd_list->CmdBuffer[i];
      if (cmd->UserCallback == &ResetRenderState) {
        draw.Reset();
        last_texture_id = SetDrawDefaults(&draw);
        continue;
      }
      if (cmd->UserCallback != nullptr) {
        cmd->UserCallback(cmd_list, cmd);
        continue;
      }

      const float min_x =
          std::max((cmd->ClipRect.x - clip_off.x) * clip_scale.x, 0.0f);
      const float min_y =
          std::max((cmd->ClipRect.y - clip_off.y) * clip_scale.y, 0.0f);
      const float max_x =
          std::min((cmd->ClipRect.z - clip_off.x) * clip_scale.x, frame_width);
      const float max_y =
          std::min((cmd->ClipRect.w - clip_off.y) * clip_scale.y, frame_height);
      if (max_x <= min_x || max_y <= min_y) {
        continue;
      }
      draw.SetScissor(static_cast<int>(min_x), static_cast<int>(min_y),
                      static_cast<int>(max_x - min_x),
                      static_cast<int>(max_y - min_y));
      ImTextureID texture_id = cmd->GetTexID();
      if (texture_id != last_texture_id) {
        last_texture_id = texture_id;
        draw.SetMaterial(static_cast<gb::Material*>(texture_id));
      }
      draw.DrawPartial((cmd->IdxOffset + index_offset) / 3, cmd->ElemCount / 3,
                       cmd->VtxOffset + vertex_offset);
    }
    index_offset += cmd_list->IdxBuffer.Size;
    vertex_offset += cmd_list->VtxBuffer.Size;
  }

  ImGuiViewConstants view_values;
  view_values.scale_x = 2.0f / draw_data->DisplaySize.x;
  view_values.scale_y = 2.0f / draw_data->DisplaySize.y;
  view_values.offset_x = -1.0f - draw_data->DisplayPos.x * view_values.scale_x;
  view_values.offset_y = -1.0f - draw_data->DisplayPos.y * view_values.scale_y;
  view_->GetViewBindingData()->SetConstants<ImGuiViewConstants>(0, view_values);

  render_system->Draw(view_.get(), draw);
}

}  // namespace gb
