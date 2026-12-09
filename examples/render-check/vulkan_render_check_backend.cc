// Copyright (c) 2026 John Pursey
//
// Use of this source code is governed by an MIT-style License that can be found
// in the LICENSE file or at https://opensource.org/licenses/MIT.

#include <memory>
#include <string>
#include <string_view>
#include <utility>

#include "SDL3/SDL.h"
#include "absl/log/log.h"
#include "gb/base/context_builder.h"
#include "gb/message/message_dispatcher.h"
#include "gb/message/message_system.h"
#include "gb/render/vulkan/sdl/sdl_vulkan_window.h"
#include "gb/render/vulkan/vulkan_allocator.h"
#include "gb/render/vulkan/vulkan_backend.h"
#include "imgui_impl_sdl3.h"
#include "render_check_backend.h"

namespace {

// Draws with gb::VulkanBackend.
class VulkanRenderCheckBackend final : public RenderCheckBackend {
 public:
  // `window` must outlive this.
  explicit VulkanRenderCheckBackend(SDL_Window* window) : window_(window) {}

  // Creates the backend, returning false if it can't.
  bool Init();

  std::unique_ptr<gb::RenderBackend> TakeRenderBackend() override {
    return std::move(owned_backend_);
  }
  void InitImGui() override { ImGui_ImplSDL3_InitForVulkan(window_); }
  void OnEvent(const SDL_Event& event) override {
    message_system_->Send<SDL_Event>(sdl_channel_, event);
  }
  int64_t GetGpuBytes() const override;
  std::string_view GetGpuBytesLabel() const override { return "GPU memory"; }
  bool IsMultiDrawSupported() const override {
    return backend_->IsMultiDrawSupported();
  }
  void SetMultiDrawEnabled(bool enabled) override {
    backend_->SetMultiDrawEnabled(enabled);
  }
  bool CanUpdateDrawnStaticTextures() const override { return false; }

 private:
  SDL_Window* const window_;

  // Window events are handled on the dispatcher's thread, so the backend's
  // size changed callback is called on another thread.
  gb::ThreadMessageDispatcher dispatcher_;
  std::unique_ptr<gb::MessageSystem> message_system_;
  gb::MessageEndpointId sdl_channel_ = gb::kNoMessageEndpointId;

  // Owned until TakeRenderBackend() passes it on.
  std::unique_ptr<gb::VulkanBackend> owned_backend_;
  gb::VulkanBackend* backend_ = nullptr;
};

bool VulkanRenderCheckBackend::Init() {
  message_system_ = gb::MessageSystem::Create(&dispatcher_);
  if (message_system_ == nullptr) {
    LOG(ERROR) << "Could not create the message system for window events";
    return false;
  }
  sdl_channel_ = message_system_->AddChannel("sdl");
  if (sdl_channel_ == gb::kNoMessageEndpointId) {
    LOG(ERROR) << "Could not add the channel for window events";
    return false;
  }

  auto window = gb::SdlVulkanWindow::Create(
      gb::ContextBuilder()
          .SetPtr<SDL_Window>(window_)
          .SetPtr<gb::MessageSystem>(message_system_.get())
          .SetValue<gb::MessageEndpointId>(
              gb::SdlVulkanWindow::kKeySdlEndpointId, sdl_channel_)
          .Build());
  if (window == nullptr) {
    LOG(ERROR) << "Could not create Vulkan window";
    return false;
  }
  // Validation is enabled in every build, so a release build (which needs no
  // debug runtime) can be run directly and still reports validation errors.
  owned_backend_ = gb::VulkanBackend::Create(
      gb::ContextBuilder()
          .SetValue<std::string>(gb::VulkanBackend::kKeyAppName, "Render Check")
          .SetValue<bool>(gb::VulkanBackend::kKeyEnableDebug, true)
          .SetOwned<gb::VulkanWindow>(std::move(window))
          .Build());
  if (owned_backend_ == nullptr) {
    LOG(ERROR) << "Could not create Vulkan backend";
    return false;
  }
  backend_ = owned_backend_.get();
  return true;
}

int64_t VulkanRenderCheckBackend::GetGpuBytes() const {
  VmaTotalStatistics stats = {};
  vmaCalculateStatistics(backend_->GetAllocator(), &stats);
  return static_cast<int64_t>(stats.total.statistics.allocationBytes);
}

}  // namespace

SDL_WindowFlags RenderCheckBackend::GetWindowFlags() {
  return SDL_WINDOW_VULKAN;
}

std::unique_ptr<RenderCheckBackend> RenderCheckBackend::Create(
    SDL_Window* window) {
  auto backend = std::make_unique<VulkanRenderCheckBackend>(window);
  if (!backend->Init()) {
    return nullptr;
  }
  return backend;
}
