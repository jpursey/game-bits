// Copyright (c) 2026 John Pursey
//
// Use of this source code is governed by an MIT-style License that can be found
// in the LICENSE file or at https://opensource.org/licenses/MIT.

#include <memory>
#include <string>
#include <utility>

#include "SDL3/SDL.h"
#include "absl/log/log.h"
#include "block_world_backend.h"
#include "gb/base/context_builder.h"
#include "gb/render/vulkan/sdl/sdl_vulkan_window.h"
#include "gb/render/vulkan/vulkan_backend.h"
#include "imgui_impl_sdl3.h"

SDL_WindowFlags BlockWorldBackend::GetWindowFlags() {
  return SDL_WINDOW_VULKAN;
}

std::unique_ptr<gb::RenderBackend> BlockWorldBackend::Create(
    const gb::ValidatedContext& context) {
  auto window = gb::SdlVulkanWindow::Create(
      gb::ContextBuilder().SetParent(context).Build());
  auto backend = gb::VulkanBackend::Create(
      gb::ContextBuilder()
          .SetParent(context)
          .SetValue<std::string>(gb::VulkanBackend::kKeyAppName, "Block World")
          .SetOwned<gb::VulkanWindow>(std::move(window))
          .Build());
  if (backend == nullptr) {
    LOG(ERROR) << "Could not create the Vulkan backend.";
    return nullptr;
  }
  return backend;
}

void BlockWorldBackend::InitImGui(SDL_Window* window) {
  ImGui_ImplSDL3_InitForVulkan(window);
}
