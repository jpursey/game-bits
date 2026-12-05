// Copyright (c) 2026 John Pursey
//
// Use of this source code is governed by an MIT-style License that can be found
// in the LICENSE file or at https://opensource.org/licenses/MIT.

#include "gb/imgui/imgui_instance.h"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <memory>
#include <string>
#include <vector>

#include "absl/status/status.h"
#include "absl/status/statusor.h"
#include "absl/time/time.h"
#include "absl/types/span.h"
#include "gb/base/context_builder.h"
#include "gb/file/file_system.h"
#include "gb/pilot/fake_pilot.h"
#include "gb/pilot/pilot.h"
#include "gb/render/binding_data.h"
#include "gb/render/draw_list.h"
#include "gb/render/material.h"
#include "gb/render/render_system.h"
#include "gb/render/render_test.h"
#include "gb/render/sampler_options.h"
#include "gb/render/test_render_backend.h"
#include "gb/render/test_texture.h"
#include "gb/render/texture.h"
#include "gb/render/texture_array.h"
#include "gb/resource/resource_set.h"
#include "gmock/gmock.h"
#include "gtest/gtest.h"
#include "imgui.h"
#include "imgui_internal.h"

namespace gb {
namespace {

using ::testing::HasSubstr;
using ::testing::IsSupersetOf;

constexpr int kWidth = 800;
constexpr int kHeight = 600;

class ImGuiInstanceTest : public RenderTest {
 protected:
  void SetUp() override {
    CreateSystem();
    state_.frame_dimensions = {kWidth, kHeight};
  }

  // Creates an instance that doesn't save its settings, driven by "pilot" if
  // it isn't null.
  std::unique_ptr<ImGuiInstance> CreateInstance(Pilot* pilot = nullptr) {
    ContextBuilder builder;
    builder.SetPtr(file_system_.get()).SetPtr(render_system_.get());
    if (pilot != nullptr) {
      builder.SetPtr<Pilot>(pilot);
    }
    auto instance = ImGuiInstance::Create(builder.Build());
    if (instance != nullptr) {
      ImGui::GetIO().IniFilename = nullptr;
    }
    return instance;
  }

  // Starts a frame on the active instance, as a platform backend would, with
  // the real mouse in the window's corner and no button down.
  void NewFrame() {
    ImGuiIO& io = ImGui::GetIO();
    io.DisplaySize = ImVec2(kWidth, kHeight);
    io.DeltaTime = 1.0f / 60.0f;
    io.AddMousePosEvent(0, 0);
    io.AddMouseButtonEvent(ImGuiMouseButton_Left, false);
    ImGui::NewFrame();
  }

  // Begins a window at a place, so its items are where a test expects.
  static void BeginWindow(const char* name, float x, float y) {
    ImGui::SetNextWindowPos(ImVec2(x, y));
    ImGui::Begin(name);
  }

  // Returns the center of the last item, as a pilot finds it.
  static PilotPoint GetItemCenter() {
    const ImVec2 min = ImGui::GetItemRectMin();
    const ImVec2 max = ImGui::GetItemRectMax();
    return {.x = static_cast<int>(std::floor((min.x + max.x) * 0.5f)),
            .y = static_cast<int>(std::floor((min.y + max.y) * 0.5f))};
  }

  // What DrawPanelFrame() drew.
  struct Panel {
    bool pressed = false;
    PilotPoint button;
    PilotPoint check_box;
  };

  // Draws a frame of a window with a button and a check box. A window is
  // hidden in its first frame, as ImGui sizes it, so a test draws two before
  // its items can be found.
  Panel DrawPanelFrame(ImGuiInstance* instance, bool* checked) {
    Panel panel;
    NewFrame();
    BeginWindow("Panel", 100, 50);
    panel.pressed = ImGui::Button("Go##go_button");
    panel.button = GetItemCenter();
    ImGui::Checkbox("Check", checked);
    panel.check_box = GetItemCenter();
    ImGui::End();
    DrawFrame(instance);
    return panel;
  }

  // Draws text at a size the atlas has no glyphs for yet.
  static void DrawLargeText() {
    ImGui::PushFont(nullptr, 40.0f);
    ImGui::Text("Large text");
    ImGui::PopFont();
  }

  // Returns the texture drawn for ImGui's texture data, or null if there is
  // none.
  static const TestTexture* GetTestTexture(ImTextureData* data) {
    auto* material = static_cast<Material*>(data->GetTexID());
    if (material == nullptr) {
      return nullptr;
    }
    return static_cast<const TestTexture*>(
        material->GetMaterialBindingData()->GetTexture(0));
  }

  // Draws a frame with a line of text.
  void DrawTextFrame(ImGuiInstance* instance) {
    NewFrame();
    ImGui::Text("Text");
    DrawFrame(instance);
  }

  // Returns whether the texture is ImGui's texture data: the same size, with
  // the same pixels.
  static bool HoldsImGuiTexture(const TestTexture* texture,
                                ImTextureData* data) {
    return texture->GetWidth() == data->Width &&
           texture->GetHeight() == data->Height &&
           texture->GetTexels() ==
               absl::MakeConstSpan(
                   static_cast<const uint8_t*>(data->GetPixels()),
                   data->GetSizeInBytes());
  }

  // Adds rectangles (4 vertices and 6 indices each) to the draw list.
  static void AddRects(ImDrawList* draw_list, int count) {
    for (int i = 0; i < count; ++i) {
      draw_list->AddRectFilled(ImVec2(10, 10), ImVec2(20, 20), IM_COL32_WHITE);
    }
  }

  // Ends the frame and draws it, keeping only this frame's draw commands.
  void DrawFrame(ImGuiInstance* instance) {
    state_.draw_commands.clear();
    ASSERT_TRUE(render_system_->BeginFrame());
    instance->Draw();
    render_system_->EndFrame();
  }

  // Returns the number of indices drawn by the last DrawFrame().
  int GetDrawnIndexCount() const {
    int count = 0;
    for (const DrawCommand& command : state_.draw_commands) {
      if (command.type == DrawCommand::Type::kDraw) {
        count += static_cast<int>(command.draw.index_count);
      }
    }
    return count;
  }

  FakePilot pilot_;
};

TEST_F(ImGuiInstanceTest, CreateIsActive) {
  auto instance = CreateInstance();
  ASSERT_NE(instance, nullptr);
  EXPECT_TRUE(instance->IsActive());
  EXPECT_EQ(ImGuiInstance::GetActive(), instance.get());
}

TEST_F(ImGuiInstanceTest, NoActiveInstanceAfterDestroy) {
  auto instance = CreateInstance();
  ASSERT_NE(instance, nullptr);
  instance.reset();
  EXPECT_EQ(ImGuiInstance::GetActive(), nullptr);
}

TEST_F(ImGuiInstanceTest, CreateTwoInstances) {
  auto first = CreateInstance();
  ASSERT_NE(first, nullptr);
  auto second = CreateInstance();
  ASSERT_NE(second, nullptr);
  EXPECT_TRUE(second->IsActive());
  EXPECT_FALSE(first->IsActive());
  EXPECT_EQ(ImGuiInstance::GetActive(), second.get());

  first->SetActive();
  EXPECT_TRUE(first->IsActive());
  EXPECT_FALSE(second->IsActive());
  EXPECT_EQ(ImGuiInstance::GetActive(), first.get());

  // Each instance draws on its own.
  for (ImGuiInstance* instance : {first.get(), second.get()}) {
    instance->SetActive();
    NewFrame();
    AddRects(ImGui::GetForegroundDrawList(), 2);
    DrawFrame(instance);
    EXPECT_EQ(GetDrawnIndexCount(), 12);
  }

  // Destroying an inactive instance leaves the active one.
  first.reset();
  EXPECT_EQ(ImGuiInstance::GetActive(), second.get());
}

TEST_F(ImGuiInstanceTest, FailedCreateKeepsActiveInstance) {
  auto instance = CreateInstance();
  ASSERT_NE(instance, nullptr);
  state_.fail_create_pipeline = true;
  EXPECT_EQ(CreateInstance(), nullptr);
  EXPECT_EQ(ImGuiInstance::GetActive(), instance.get());
}

TEST_F(ImGuiInstanceTest, SetContentScaleScalesStyle) {
  auto instance = CreateInstance();
  ASSERT_NE(instance, nullptr);
  NewFrame();
  const float base_font_size = ImGui::GetFontSize();
  ImGui::EndFrame();
  ASSERT_GT(base_font_size, 0.0f);
  const ImGuiStyle base = ImGui::GetStyle();
  ImGuiStyle expected = base;
  expected.ScaleAllSizes(2.0f);
  ASSERT_GT(expected.WindowPadding.x, base.WindowPadding.x);

  instance->SetContentScale(2.0f);
  const ImGuiStyle& style = ImGui::GetStyle();
  EXPECT_EQ(style.WindowPadding.x, expected.WindowPadding.x);
  EXPECT_EQ(style.WindowPadding.y, expected.WindowPadding.y);
  EXPECT_EQ(style.FramePadding.x, expected.FramePadding.x);
  EXPECT_EQ(style.ItemSpacing.y, expected.ItemSpacing.y);
  EXPECT_EQ(style.ScrollbarSize, expected.ScrollbarSize);
  EXPECT_EQ(style.FontScaleDpi, 2.0f);

  // The font is drawn at twice its size.
  NewFrame();
  EXPECT_EQ(ImGui::GetFontSize(), base_font_size * 2.0f);
  ImGui::EndFrame();
}

TEST_F(ImGuiInstanceTest, SetContentScaleDoesNotCompound) {
  auto instance = CreateInstance();
  ASSERT_NE(instance, nullptr);
  const ImGuiStyle base = ImGui::GetStyle();
  ImGuiStyle expected = base;
  expected.ScaleAllSizes(1.5f);

  instance->SetContentScale(2.0f);
  instance->SetContentScale(1.5f);
  const ImGuiStyle& style = ImGui::GetStyle();
  EXPECT_EQ(style.WindowPadding.x, expected.WindowPadding.x);
  EXPECT_EQ(style.ScrollbarSize, expected.ScrollbarSize);
  EXPECT_EQ(style.FontScaleDpi, 1.5f);

  // Back to 1.0 is the style as it was.
  instance->SetContentScale(1.0f);
  EXPECT_EQ(style.WindowPadding.x, base.WindowPadding.x);
  EXPECT_EQ(style.ScrollbarSize, base.ScrollbarSize);
  EXPECT_EQ(style.FontScaleDpi, base.FontScaleDpi);
}

TEST_F(ImGuiInstanceTest, SetContentScaleOfInactiveInstance) {
  auto first = CreateInstance();
  ASSERT_NE(first, nullptr);
  auto second = CreateInstance();
  ASSERT_NE(second, nullptr);

  first->SetContentScale(2.0f);
  EXPECT_EQ(ImGui::GetStyle().FontScaleDpi, 1.0f);
  first->SetActive();
  EXPECT_EQ(ImGui::GetStyle().FontScaleDpi, 2.0f);
}

TEST_F(ImGuiInstanceTest, SetContentScaleIgnoresInvalidScale) {
  auto instance = CreateInstance();
  ASSERT_NE(instance, nullptr);
  instance->SetContentScale(2.0f);
  instance->SetContentScale(0.0f);
  instance->SetContentScale(-1.0f);
  EXPECT_EQ(ImGui::GetStyle().FontScaleDpi, 2.0f);
}

TEST_F(ImGuiInstanceTest, CreateFailsWithoutRenderResources) {
  using State = TestRenderBackend::State;
  for (bool State::* fail :
       {&State::fail_create_shader_code, &State::fail_create_view,
        &State::fail_create_pipeline, &State::fail_create_vertex_buffer,
        &State::fail_create_index_buffer}) {
    state_.ResetState();
    state_.*fail = true;
    EXPECT_EQ(CreateInstance(), nullptr);
    EXPECT_EQ(ImGuiInstance::GetActive(), nullptr);
  }
}

TEST_F(ImGuiInstanceTest, DrawCreatesFontTexture) {
  auto instance = CreateInstance();
  ASSERT_NE(instance, nullptr);
  DrawTextFrame(instance.get());

  ImTextureData* data = ImGui::GetIO().Fonts->TexData;
  EXPECT_EQ(data->Status, ImTextureStatus_OK);
  const TestTexture* texture = GetTestTexture(data);
  ASSERT_NE(texture, nullptr);
  EXPECT_TRUE(HoldsImGuiTexture(texture, data));
  EXPECT_GT(GetDrawnIndexCount(), 0);
}

TEST_F(ImGuiInstanceTest, DrawCreatesAlpha8FontTextureAsWhite) {
  auto instance = CreateInstance();
  ASSERT_NE(instance, nullptr);
  ImGui::GetIO().Fonts->TexDesiredFormat = ImTextureFormat_Alpha8;
  DrawTextFrame(instance.get());

  ImTextureData* data = ImGui::GetIO().Fonts->TexData;
  ASSERT_EQ(data->Format, ImTextureFormat_Alpha8);
  EXPECT_EQ(data->Status, ImTextureStatus_OK);
  const TestTexture* texture = GetTestTexture(data);
  ASSERT_NE(texture, nullptr);
  ASSERT_EQ(texture->GetWidth(), data->Width);
  ASSERT_EQ(texture->GetHeight(), data->Height);
  const absl::Span<const uint8_t> texels = texture->GetTexels();
  const auto* alpha = static_cast<const uint8_t*>(data->GetPixels());
  const int count = data->Width * data->Height;
  ASSERT_EQ(static_cast<int>(texels.size()), count * 4);
  int mismatches = 0;
  for (int i = 0; i < count; ++i) {
    if (texels[i * 4] != 255 || texels[i * 4 + 1] != 255 ||
        texels[i * 4 + 2] != 255 || texels[i * 4 + 3] != alpha[i]) {
      ++mismatches;
    }
  }
  EXPECT_EQ(mismatches, 0);
  EXPECT_GT(GetDrawnIndexCount(), 0);
}

// The font atlas is sampled without filtering and clamped to its edge, which
// every backend has (WebGPU has no clamp to a border color). ImGui's texture
// coordinates stay within the atlas, so this draws as clamping to a border
// would.
TEST_F(ImGuiInstanceTest, FontTextureClampsToItsEdge) {
  auto instance = CreateInstance();
  ASSERT_NE(instance, nullptr);
  NewFrame();
  DrawFrame(instance.get());

  const TestTexture* texture = GetTestTexture(ImGui::GetIO().Fonts->TexData);
  ASSERT_NE(texture, nullptr);
  const SamplerOptions& options = texture->GetSamplerOptions();
  EXPECT_EQ(options.address_mode, SamplerAddressMode::kClampEdge);
  EXPECT_FALSE(options.filter);
  EXPECT_FALSE(options.mipmap);
}

TEST_F(ImGuiInstanceTest, DrawUpdatesFontTexture) {
  auto instance = CreateInstance();
  ASSERT_NE(instance, nullptr);
  DrawTextFrame(instance.get());
  const TestTexture* texture = GetTestTexture(ImGui::GetIO().Fonts->TexData);
  ASSERT_NE(texture, nullptr);

  // Text at a new size adds its glyphs to the atlas.
  NewFrame();
  DrawLargeText();
  DrawFrame(instance.get());
  ImTextureData* data = ImGui::GetIO().Fonts->TexData;
  EXPECT_EQ(data->Status, ImTextureStatus_OK);
  EXPECT_EQ(GetTestTexture(data), texture);
  EXPECT_TRUE(HoldsImGuiTexture(texture, data));
}

TEST_F(ImGuiInstanceTest, DrawCreatesFontTextureAfterFailure) {
  auto instance = CreateInstance();
  ASSERT_NE(instance, nullptr);

  // Everything ImGui draws uses its atlas, so nothing is drawn without it.
  state_.fail_create_texture = true;
  NewFrame();
  AddRects(ImGui::GetForegroundDrawList(), 2);
  DrawFrame(instance.get());
  EXPECT_EQ(GetDrawnIndexCount(), 0);
  EXPECT_EQ(ImGui::GetIO().Fonts->TexData->Status, ImTextureStatus_WantCreate);

  state_.fail_create_texture = false;
  NewFrame();
  AddRects(ImGui::GetForegroundDrawList(), 2);
  DrawFrame(instance.get());
  EXPECT_EQ(GetDrawnIndexCount(), 12);
  EXPECT_EQ(ImGui::GetIO().Fonts->TexData->Status, ImTextureStatus_OK);
}

TEST_F(ImGuiInstanceTest, FailedFontTextureUpdateCreatesItAgain) {
  auto instance = CreateInstance();
  ASSERT_NE(instance, nullptr);
  DrawTextFrame(instance.get());

  state_.texture_config.fail_set = true;
  NewFrame();
  DrawLargeText();
  DrawFrame(instance.get());
  EXPECT_EQ(GetDrawnIndexCount(), 0);

  state_.texture_config.fail_set = false;
  NewFrame();
  DrawLargeText();
  DrawFrame(instance.get());
  EXPECT_GT(GetDrawnIndexCount(), 0);
  ImTextureData* data = ImGui::GetIO().Fonts->TexData;
  EXPECT_EQ(data->Status, ImTextureStatus_OK);
  const TestTexture* texture = GetTestTexture(data);
  ASSERT_NE(texture, nullptr);
  EXPECT_TRUE(HoldsImGuiTexture(texture, data));
}

TEST_F(ImGuiInstanceTest, DrawReplacesGrownFontTexture) {
  auto instance = CreateInstance();
  ASSERT_NE(instance, nullptr);
  DrawTextFrame(instance.get());
  ImTextureData* old_data = ImGui::GetIO().Fonts->TexData;
  const ResourceId old_material_id =
      static_cast<Material*>(old_data->GetTexID())->GetResourceId();

  // ImGui destroys the old texture once it has gone unused for a frame.
  ImFontAtlasTextureGrow(ImGui::GetIO().Fonts);
  ImTextureData* data = ImGui::GetIO().Fonts->TexData;
  ASSERT_NE(data, old_data);
  for (int i = 0; i < 3; ++i) {
    DrawTextFrame(instance.get());
  }
  EXPECT_EQ(data->Status, ImTextureStatus_OK);
  const TestTexture* texture = GetTestTexture(data);
  ASSERT_NE(texture, nullptr);
  EXPECT_TRUE(HoldsImGuiTexture(texture, data));
  EXPECT_EQ(resource_system_->Get<Material>(old_material_id), nullptr);
}

TEST_F(ImGuiInstanceTest, AddTexture) {
  auto instance = CreateInstance();
  ASSERT_NE(instance, nullptr);
  ResourceSet resources;
  Texture* texture = render_system_->CreateTexture(
      &resources, DataVolatility::kStaticReadWrite, 4, 4);
  ASSERT_NE(texture, nullptr);
  TextureArray* texture_array = render_system_->CreateTextureArray(
      &resources, DataVolatility::kStaticReadWrite, 2, 4, 4);
  ASSERT_NE(texture_array, nullptr);

  ImTextureID texture_id = instance->AddTexture(texture);
  ASSERT_NE(texture_id, nullptr);
  EXPECT_EQ(static_cast<Material*>(texture_id)
                ->GetMaterialBindingData()
                ->GetTexture(0),
            texture);
  EXPECT_EQ(instance->AddTexture(texture), texture_id);

  ImTextureID layer_0_id = instance->AddTexture(texture_array, 0);
  ImTextureID layer_1_id = instance->AddTexture(texture_array, 1);
  ASSERT_NE(layer_0_id, nullptr);
  ASSERT_NE(layer_1_id, nullptr);
  EXPECT_NE(layer_0_id, layer_1_id);
  EXPECT_NE(layer_0_id, texture_id);
  EXPECT_EQ(static_cast<Material*>(layer_1_id)
                ->GetMaterialBindingData()
                ->GetTextureArray(1),
            texture_array);
  EXPECT_EQ(instance->AddTexture(texture_array, 0), layer_0_id);
  EXPECT_EQ(instance->AddTexture(texture_array, 1), layer_1_id);
}

TEST_F(ImGuiInstanceTest, AddInvalidTexture) {
  auto instance = CreateInstance();
  ASSERT_NE(instance, nullptr);
  ResourceSet resources;
  TextureArray* texture_array = render_system_->CreateTextureArray(
      &resources, DataVolatility::kStaticReadWrite, 2, 4, 4);
  ASSERT_NE(texture_array, nullptr);

  EXPECT_EQ(instance->AddTexture(static_cast<Texture*>(nullptr)), nullptr);
  EXPECT_EQ(instance->AddTexture(static_cast<TextureArray*>(nullptr), 0),
            nullptr);
  EXPECT_EQ(instance->AddTexture(texture_array, -1), nullptr);
  EXPECT_EQ(instance->AddTexture(texture_array, 2), nullptr);
}

TEST_F(ImGuiInstanceTest, DrawGrowsMesh) {
  auto instance = CreateInstance();
  ASSERT_NE(instance, nullptr);

  for (int count : {10, 300, 10000, 10}) {
    NewFrame();
    AddRects(ImGui::GetForegroundDrawList(), count);
    DrawFrame(instance.get());
    EXPECT_EQ(GetDrawnIndexCount(), count * 6) << "Where count=" << count;
  }
}

TEST_F(ImGuiInstanceTest, DrawSkipsFrameOverMeshLimit) {
  auto instance = CreateInstance();
  ASSERT_NE(instance, nullptr);

  // Each draw list must stay under 64K vertices, so the frame is split
  // across two of them.
  NewFrame();
  AddRects(ImGui::GetBackgroundDrawList(), 8500);
  AddRects(ImGui::GetForegroundDrawList(), 8500);
  DrawFrame(instance.get());
  EXPECT_EQ(GetDrawnIndexCount(), 0);

  NewFrame();
  AddRects(ImGui::GetForegroundDrawList(), 10);
  DrawFrame(instance.get());
  EXPECT_EQ(GetDrawnIndexCount(), 60);
}

TEST_F(ImGuiInstanceTest, DrawRecoversFromEditFailure) {
  auto instance = CreateInstance();
  ASSERT_NE(instance, nullptr);

  state_.vertex_buffer_config.fail_edit_begin = true;
  NewFrame();
  AddRects(ImGui::GetForegroundDrawList(), 10);
  DrawFrame(instance.get());
  EXPECT_EQ(GetDrawnIndexCount(), 0);

  state_.vertex_buffer_config.fail_edit_begin = false;
  NewFrame();
  AddRects(ImGui::GetForegroundDrawList(), 10);
  DrawFrame(instance.get());
  EXPECT_EQ(GetDrawnIndexCount(), 60);
}

TEST_F(ImGuiInstanceTest, DrawAfterResetRenderState) {
  auto instance = CreateInstance();
  ASSERT_NE(instance, nullptr);

  NewFrame();
  ImDrawList* draw_list = ImGui::GetForegroundDrawList();
  AddRects(draw_list, 1);
  draw_list->AddCallback(ImGui::GetPlatformIO().DrawCallback_ResetRenderState,
                         nullptr);
  AddRects(draw_list, 1);
  DrawFrame(instance.get());
  EXPECT_EQ(GetDrawnIndexCount(), 12);

  // Everything a draw needs is set again after the reset.
  const std::vector<DrawCommand>& commands = state_.draw_commands;
  auto reset = std::find_if(commands.begin(), commands.end(),
                            [](const DrawCommand& command) {
                              return command.type == DrawCommand::Type::kReset;
                            });
  ASSERT_NE(reset, commands.end());
  std::vector<DrawCommand::Type> types;
  for (auto it = reset + 1;
       it != commands.end() && it->type != DrawCommand::Type::kDraw; ++it) {
    types.push_back(it->type);
  }
  EXPECT_THAT(
      types,
      IsSupersetOf(
          {DrawCommand::Type::kPipeline, DrawCommand::Type::kMaterialData,
           DrawCommand::Type::kVertices, DrawCommand::Type::kIndices,
           DrawCommand::Type::kInstanceData, DrawCommand::Type::kScissor}));
}

TEST_F(ImGuiInstanceTest, DrawClipsToFrame) {
  auto instance = CreateInstance();
  ASSERT_NE(instance, nullptr);

  NewFrame();
  ImDrawList* draw_list = ImGui::GetForegroundDrawList();
  draw_list->PushClipRect(ImVec2(-10, -20), ImVec2(kWidth + 10, kHeight + 20));
  AddRects(draw_list, 1);
  draw_list->PopClipRect();

  // Nothing can be drawn in an empty clip rectangle.
  draw_list->PushClipRect(ImVec2(10, 10), ImVec2(10, 20));
  AddRects(draw_list, 1);
  draw_list->PopClipRect();
  DrawFrame(instance.get());
  EXPECT_EQ(GetDrawnIndexCount(), 6);

  std::vector<DrawCommand::Rect> scissors;
  for (const DrawCommand& command : state_.draw_commands) {
    if (command.type == DrawCommand::Type::kScissor) {
      scissors.push_back(command.rect);
    }
  }
  ASSERT_EQ(scissors.size(), 1);
  EXPECT_EQ(scissors[0].x, 0);
  EXPECT_EQ(scissors[0].y, 0);
  EXPECT_EQ(scissors[0].width, kWidth);
  EXPECT_EQ(scissors[0].height, kHeight);
}

TEST_F(ImGuiInstanceTest, SavesAndLoadsSettings) {
  static constexpr const char* kIniFilename = "mem:/imgui.ini";

  auto instance = CreateInstance();
  ASSERT_NE(instance, nullptr);
  ImGui::GetIO().IniFilename = kIniFilename;
  NewFrame();
  ImGui::SetNextWindowPos(ImVec2(123, 45));
  ImGui::Begin("Test");
  ImGui::End();
  DrawFrame(instance.get());
  instance.reset();

  std::string settings;
  ASSERT_TRUE(file_system_->ReadFile(kIniFilename, &settings));
  EXPECT_THAT(settings, HasSubstr("[Window][Test]"));

  instance = CreateInstance();
  ASSERT_NE(instance, nullptr);
  ImGui::GetIO().IniFilename = kIniFilename;
  NewFrame();
  ImGui::Begin("Test");
  EXPECT_EQ(ImGui::GetWindowPos().x, 123);
  EXPECT_EQ(ImGui::GetWindowPos().y, 45);
  ImGui::End();
  DrawFrame(instance.get());
}

TEST_F(ImGuiInstanceTest, WithoutPilotItemHooksAreOff) {
  auto instance = CreateInstance();
  ASSERT_NE(instance, nullptr);
  EXPECT_FALSE(ImGui::GetCurrentContext()->TestEngineHookItems);
}

TEST_F(ImGuiInstanceTest, PilotFindsItemsDrawnInLastFrame) {
  auto instance = CreateInstance(&pilot_);
  ASSERT_NE(instance, nullptr);
  EXPECT_TRUE(ImGui::GetCurrentContext()->TestEngineHookItems);
  bool checked = false;
  DrawPanelFrame(instance.get(), &checked);
  EXPECT_EQ(pilot_.FindItem("Go").status().code(), absl::StatusCode::kNotFound);

  const Panel panel = DrawPanelFrame(instance.get(), &checked);
  absl::StatusOr<PilotPoint> point = pilot_.FindItem("Go");
  ASSERT_TRUE(point.ok()) << point.status();
  EXPECT_EQ(*point, panel.button);
  point = pilot_.FindItem("Check");
  ASSERT_TRUE(point.ok()) << point.status();
  EXPECT_EQ(*point, panel.check_box);
  point = pilot_.FindItem("Panel/Go");
  ASSERT_TRUE(point.ok()) << point.status();
  EXPECT_EQ(*point, panel.button);

  // Only the label as shown is found.
  EXPECT_EQ(pilot_.FindItem("Go##go_button").status().code(),
            absl::StatusCode::kNotFound);
  EXPECT_EQ(pilot_.FindItem("Missing").status().code(),
            absl::StatusCode::kNotFound);
  EXPECT_EQ(pilot_.FindItem("Other/Go").status().code(),
            absl::StatusCode::kNotFound);

  // Destroying the instance removes its items.
  instance.reset();
  EXPECT_EQ(pilot_.FindItem("Go").status().code(), absl::StatusCode::kNotFound);
}

TEST_F(ImGuiInstanceTest, PilotFindsOnlyLastFrameItems) {
  auto instance = CreateInstance(&pilot_);
  ASSERT_NE(instance, nullptr);
  bool checked = false;
  DrawPanelFrame(instance.get(), &checked);
  DrawPanelFrame(instance.get(), &checked);
  ASSERT_TRUE(pilot_.FindItem("Go").ok());

  NewFrame();
  DrawFrame(instance.get());
  EXPECT_EQ(pilot_.FindItem("Go").status().code(), absl::StatusCode::kNotFound);
}

TEST_F(ImGuiInstanceTest, PilotFindsLabelInTwoWindowsByWindow) {
  auto instance = CreateInstance(&pilot_);
  ASSERT_NE(instance, nullptr);
  PilotPoint one;
  PilotPoint two;
  for (int frame = 0; frame < 2; ++frame) {
    NewFrame();
    BeginWindow("One", 10, 10);
    ImGui::Button("OK");
    one = GetItemCenter();
    ImGui::End();
    BeginWindow("Two##second", 300, 10);
    ImGui::Button("OK");
    two = GetItemCenter();
    ImGui::End();
    DrawFrame(instance.get());
  }

  EXPECT_EQ(pilot_.FindItem("OK").status().code(),
            absl::StatusCode::kInvalidArgument);
  absl::StatusOr<PilotPoint> point = pilot_.FindItem("One/OK");
  ASSERT_TRUE(point.ok()) << point.status();
  EXPECT_EQ(*point, one);
  point = pilot_.FindItem("Two/OK");
  ASSERT_TRUE(point.ok()) << point.status();
  EXPECT_EQ(*point, two);
}

TEST_F(ImGuiInstanceTest, PilotDoesNotFindClippedItems) {
  auto instance = CreateInstance(&pilot_);
  ASSERT_NE(instance, nullptr);

  // A check box reports its label even when it is clipped.
  bool checked = false;
  for (int frame = 0; frame < 2; ++frame) {
    NewFrame();
    ImGui::SetNextWindowSize(ImVec2(200, 100));
    BeginWindow("Panel", 10, 10);
    ImGui::Checkbox("Above", &checked);
    ImGui::Dummy(ImVec2(10, 1000));
    ImGui::Checkbox("Below", &checked);
    ImGui::End();
    DrawFrame(instance.get());
  }

  EXPECT_TRUE(pilot_.FindItem("Above").ok());
  EXPECT_EQ(pilot_.FindItem("Below").status().code(),
            absl::StatusCode::kNotFound);
}

TEST_F(ImGuiInstanceTest, PilotDoesNotFindItemsBehindWindows) {
  auto instance = CreateInstance(&pilot_);
  ASSERT_NE(instance, nullptr);
  PilotPoint inside;
  for (int frame = 0; frame < 2; ++frame) {
    NewFrame();
    BeginWindow("Back", 10, 10);
    ImGui::Button("Behind");
    ImGui::End();

    // A window begun for the first time is in front of those before it.
    ImGui::SetNextWindowSize(ImVec2(300, 200));
    BeginWindow("Front", 10, 10);
    ImGui::BeginChild("Child", ImVec2(200, 100));
    ImGui::Button("Inside");
    inside = GetItemCenter();
    ImGui::EndChild();
    ImGui::End();
    DrawFrame(instance.get());
  }

  EXPECT_EQ(pilot_.FindItem("Behind").status().code(),
            absl::StatusCode::kNotFound);
  const absl::StatusOr<PilotPoint> point = pilot_.FindItem("Inside");
  ASSERT_TRUE(point.ok()) << point.status();
  EXPECT_EQ(*point, inside);
}

TEST_F(ImGuiInstanceTest, PilotMousePressesItems) {
  auto instance = CreateInstance(&pilot_);
  ASSERT_NE(instance, nullptr);
  bool checked = false;
  DrawPanelFrame(instance.get(), &checked);
  DrawPanelFrame(instance.get(), &checked);
  const absl::StatusOr<PilotPoint> button = pilot_.FindItem("Go");
  ASSERT_TRUE(button.ok()) << button.status();
  const absl::StatusOr<PilotPoint> check_box = pilot_.FindItem("Check");
  ASSERT_TRUE(check_box.ok()) << check_box.status();

  // A click is down for a frame, and up the next, as a StepPilot gives it.
  // NewFrame() sets the real mouse elsewhere, with no button down.
  pilot_.SetMouse({.position = *button, .left = true});
  EXPECT_FALSE(DrawPanelFrame(instance.get(), &checked).pressed);
  pilot_.SetMouse({.position = *button});
  EXPECT_TRUE(DrawPanelFrame(instance.get(), &checked).pressed);
  EXPECT_FALSE(checked);

  pilot_.SetMouse({.position = *check_box, .left = true});
  DrawPanelFrame(instance.get(), &checked);
  pilot_.SetMouse({.position = *check_box});
  EXPECT_FALSE(DrawPanelFrame(instance.get(), &checked).pressed);
  EXPECT_TRUE(checked);
}

// Losing focus clears ImGui's mouse, so the pilot keeps its own mouse through
// it.
TEST_F(ImGuiInstanceTest, PilotMouseStaysThroughFocusLoss) {
  auto instance = CreateInstance(&pilot_);
  ASSERT_NE(instance, nullptr);
  pilot_.SetMouse({.position = {.x = 10, .y = 20}, .left = true});
  ImGui::GetIO().AddFocusEvent(false);
  NewFrame();
  EXPECT_TRUE(ImGui::IsMouseDown(ImGuiMouseButton_Left));
  EXPECT_EQ(ImGui::GetMousePos().x, 10.0f);
  EXPECT_EQ(ImGui::GetMousePos().y, 20.0f);
  DrawFrame(instance.get());
}

TEST_F(ImGuiInstanceTest, PilotTurnsOffSettingsFile) {
  static constexpr const char* kIniFilename = "mem:/imgui.ini";
  ASSERT_TRUE(
      file_system_->WriteFile(kIniFilename, "[Window][Test]\nPos=123,45\n"));

  auto instance = CreateInstance(&pilot_);
  ASSERT_NE(instance, nullptr);
  ImGui::GetIO().IniFilename = kIniFilename;
  NewFrame();
  EXPECT_EQ(ImGui::GetIO().IniFilename, nullptr);
  ImGui::SetNextWindowPos(ImVec2(10, 20), ImGuiCond_FirstUseEver);
  ImGui::Begin("Test");
  EXPECT_EQ(ImGui::GetWindowPos().x, 10);
  EXPECT_EQ(ImGui::GetWindowPos().y, 20);
  ImGui::End();
  DrawFrame(instance.get());
  instance.reset();

  std::string settings;
  ASSERT_TRUE(file_system_->ReadFile(kIniFilename, &settings));
  EXPECT_EQ(settings, "[Window][Test]\nPos=123,45\n");
}

TEST_F(ImGuiInstanceTest, PilotSetsDeltaTime) {
  auto instance = CreateInstance(&pilot_);
  ASSERT_NE(instance, nullptr);
  pilot_.SetDeltaTime(absl::Seconds(1) / 30);
  NewFrame();
  EXPECT_FLOAT_EQ(ImGui::GetIO().DeltaTime, 1.0f / 30.0f);
  DrawFrame(instance.get());
}

}  // namespace
}  // namespace gb
