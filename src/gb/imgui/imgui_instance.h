// Copyright (c) 2020 John Pursey
//
// Use of this source code is governed by an MIT-style License that can be found
// in the LICENSE file or at https://opensource.org/licenses/MIT.

#ifndef GB_IMGUI_IMGUI_INSTANCE_H_
#define GB_IMGUI_IMGUI_INSTANCE_H_

#include <memory>
#include <utility>

#include "absl/container/flat_hash_map.h"
#include "gb/base/validated_context.h"
#include "gb/file/file_types.h"
#include "gb/imgui/imgui_pilot_hooks.h"
#include "gb/imgui/imgui_types.h"
#include "gb/pilot/pilot.h"
#include "gb/render/draw_list.h"
#include "gb/render/render_types.h"
#include "gb/resource/resource.h"
#include "gb/resource/resource_set.h"
#include "imgui.h"

namespace gb {

// This class manages an ImGuiContext, and draws its GUI with a RenderSystem.
//
// ImGui's own textures, such as its font atlas, need nothing from the caller:
// Draw() creates and updates them as ImGui asks. Fonts are added through
// ImGui::GetIO().Fonts while the instance is active, which reads their files
// through the instance's file system, at any time:
//
//  bool LoadGameFonts() {
//    ImGuiIO& io = ImGui::GetIO();
//    io.Fonts->AddFontDefault();
//    title_font = io.Fonts->AddFontFromFileTTF(
//        "asset:/fonts/title_font.ttf", 100.0f);
//    return title_font != nullptr;
//  }
class ImGuiInstance final {
 public:
  //----------------------------------------------------------------------------
  // Contract constraints
  //----------------------------------------------------------------------------

  // REQUIRED: FileSystem interface. The file system is used as needed by ImGui
  // (for instance, to load fonts or write configuration files).
  static GB_CONTEXT_CONSTRAINT(kConstraintFileSystem, kInRequired, FileSystem);

  // REQUIRED: RenderSystem interface. This is used to draw the GUI.
  static GB_CONTEXT_CONSTRAINT(kConstraintRenderSystem, kInRequired,
                               RenderSystem);

  // OPTIONAL: View order for the GUI view. By default this is 100, which is
  // suitably late.
  static inline constexpr const char* kKeyViewOrder = "ViewOrder";
  static GB_CONTEXT_CONSTRAINT_NAMED_DEFAULT(kConstraintViewOrder, kInOptional,
                                             int, kKeyViewOrder, 100);

  // OPTIONAL: Pilot driving the program (see Pilot for how it is stored). With
  // one, each ImGui::NewFrame() takes the mouse and delta time from the pilot,
  // in place of what the platform backend set, and clears io.IniFilename, so
  // window settings are neither loaded from an earlier run nor saved for a
  // later one. ImGui::LoadIniSettingsFromDisk() still loads a file it is
  // given. The pilot can find the labelled items drawn in the last frame,
  // where a click at their center reaches them (not clipped, or behind another
  // window). An item is found by its label as shown (before any "##"), or
  // after its top level window's name and a "/" ("Settings/Save"), if more
  // than one item has the label. The pilot must outlive the instance.
  static GB_CONTEXT_CONSTRAINT(kConstraintPilot, kInOptional, Pilot);

  // SCOPED: The ImGuiContext that this instance is managing.
  static GB_CONTEXT_CONSTRAINT(kConstraintImGuiContext, kScoped, ImGuiContext);

  using CreateContract =
      ContextContract<kConstraintFileSystem, kConstraintRenderSystem,
                      kConstraintViewOrder, kConstraintPilot,
                      kConstraintImGuiContext>;

  //----------------------------------------------------------------------------
  // Construction / Destruction
  //----------------------------------------------------------------------------

  ImGuiInstance(const ImGuiInstance&) = delete;
  ImGuiInstance(ImGuiInstance&&) = delete;
  ImGuiInstance& operator=(const ImGuiInstance&) = delete;
  ImGuiInstance& operator=(ImGuiInstance&&) = delete;

  // Destroying the active instance leaves no instance active.
  ~ImGuiInstance();

  // Creates a new ImGuiInstance, and makes it the active instance.
  //
  // Any number of instances may share a render system. On failure, this
  // returns null and the active instance is unchanged.
  static std::unique_ptr<ImGuiInstance> Create(CreateContract contract);

  //----------------------------------------------------------------------------
  // Textures
  //----------------------------------------------------------------------------

  // Adds a texture, or one texture of a texture array, to be used with ImGui.
  //
  // The texture will remain loaded until the ImGuiInstance is destroyed.
  // Adding the same texture again returns the same ID. This returns null if
  // the texture is null or the index is out of range.
  ImTextureID AddTexture(gb::Texture* texture);
  ImTextureID AddTexture(gb::TextureArray* texture_array, int index);

  //----------------------------------------------------------------------------
  // Properties
  //----------------------------------------------------------------------------

  // Returns the active instance that ImGui is using, or null if there is none.
  //
  // The active instance can be switched by setting a different ImGuiContext as
  // current.
  static ImGuiInstance* GetActive() {
    if (ImGui::GetCurrentContext() == nullptr) {
      return nullptr;
    }
    return static_cast<ImGuiInstance*>(ImGui::GetIO().UserData);
  }

  // Sets this ImGuiInstance as active. All ImGui operations will happen
  // relative to this instance.
  void SetActive();

  // Returns true if this instance is active.
  bool IsActive() const { return GetActive() == this; }

  // Returns the context used to construct this instance.
  const ValidatedContext& GetContext() const { return context_; }

  // Scales ImGui's style sizes and its fonts by `scale`, where 1.0 is ImGui's
  // own size: 1.5 draws it half again as big, for a display scaled to 150%
  // (see GetWindowContentScale() in gb/sdl/sdl_window.h).
  //
  // This replaces the instance's ImGui style with the style it had when the
  // instance was created, scaled. A program that changes the style itself
  // makes its changes again after each call. A scale that isn't greater than 0
  // is logged as an error, and leaves the style as it is.
  void SetContentScale(float scale);

  //----------------------------------------------------------------------------
  // Operations
  //----------------------------------------------------------------------------

  // Draws the GUI.
  //
  // This implicitly calls ImGui::Render if draw data is null (implicitly ending
  // the frame). This *must* be called within the render system's
  // BeginFrame/EndFrame calls. A GUI with more than kMaxMeshVertices vertices
  // is not drawn. ImGui's own textures are created, updated, and destroyed
  // first, as the draw data asks. If one of them can't be created or updated,
  // the GUI is not drawn, and the next draw tries again.
  void Draw(ImDrawData* draw_data = nullptr);

 private:
  explicit ImGuiInstance(ValidatedContext context);

  // A texture ImGui asked for (see ImTextureData), which draws with the
  // material that is its texture ID.
  struct ImGuiTexture {
    ResourceSet resources;  // The texture and the material.
    Texture* texture = nullptr;
  };

  bool Init();
  Material* CreateTextureMaterial();

  // Does what ImGui asks of each of its textures: creates, updates, or
  // destroys it. Returns false if a texture couldn't be created or updated, so
  // it can't be drawn, in which case ImGui asks for it to be created again.
  bool UpdateImGuiTextures(ImDrawData* draw_data);
  bool AddImGuiTexture(ImTextureData* data);
  bool UpdateImGuiTexture(ImTextureData* data);
  void RemoveImGuiTexture(ImTextureData* data);

  // Sets the default material and the mesh on the draw list, and returns the
  // texture ID that is now set. No draw command uses the default material's
  // texture ID, so the first command always sets its own material.
  ImTextureID SetDrawDefaults(DrawList* draw);

  ValidatedContext context_;
  ImGuiStyle base_style_;  // As it was when the instance was created.
  std::unique_ptr<RenderView> view_;
  ResourceSet resources_;
  // Draws nothing itself: every texture's material is of its type, and the
  // mesh is set with its instance data.
  Material* material_ = nullptr;
  Mesh* mesh_ = nullptr;
  std::unique_ptr<BindingData> instance_data_;
  std::unique_ptr<internal::ImGuiPilotHooks> pilot_hooks_;  // Null without one.

  // Materials from AddTexture(), keyed by the texture and texture array index
  // (-1 for a texture).
  absl::flat_hash_map<std::pair<const Resource*, int>, Material*>
      texture_materials_;

  // ImGui's textures, keyed by its data for them.
  absl::flat_hash_map<const ImTextureData*, ImGuiTexture> imgui_textures_;
};

}  // namespace gb

#endif  // GB_IMGUI_IMGUI_INSTANCE_H_
