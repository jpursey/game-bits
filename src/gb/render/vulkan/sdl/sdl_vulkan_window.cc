// Copyright (c) 2020 John Pursey
//
// Use of this source code is governed by an MIT-style License that can be found
// in the LICENSE file or at https://opensource.org/licenses/MIT.

#include "gb/render/vulkan/sdl/sdl_vulkan_window.h"

#include <utility>

#include "SDL3/SDL_vulkan.h"
#include "absl/memory/memory.h"
#include "gb/message/message_system.h"

namespace gb {

std::unique_ptr<SdlVulkanWindow> SdlVulkanWindow::Create(Contract contract) {
  gb::ValidatedContext context = std::move(contract);
  if (!context.IsValid()) {
    return nullptr;
  }

  std::unique_ptr<gb::MessageEndpoint> endpoint;
  auto message_system = context.GetPtr<gb::MessageSystem>();
  auto sdl_endpoint_id =
      context.GetValue<gb::MessageEndpointId>(kKeySdlEndpointId);
  if (message_system != nullptr &&
      sdl_endpoint_id != gb::kNoMessageEndpointId) {
    endpoint = message_system->CreateEndpoint("SdlVulkanWindow");
    endpoint->Subscribe(sdl_endpoint_id);
  }

  return absl::WrapUnique(
      new SdlVulkanWindow(context.GetPtr<SDL_Window>(), std::move(endpoint)));
}

SdlVulkanWindow::SdlVulkanWindow(SDL_Window* window,
                                 std::unique_ptr<gb::MessageEndpoint> endpoint)
    : window_(window), endpoint_(std::move(endpoint)) {
  if (endpoint_ != nullptr) {
    endpoint_->SetHandler<SDL_Event>(
        [this](gb::MessageEndpointId, const SDL_Event& message) {
          OnEvent(message);
        });
  }
}

void SdlVulkanWindow::OnEvent(const SDL_Event& event) {
  switch (event.type) {
    case SDL_EVENT_WINDOW_RESIZED:
    case SDL_EVENT_WINDOW_PIXEL_SIZE_CHANGED:
    case SDL_EVENT_WINDOW_MINIMIZED:
    case SDL_EVENT_WINDOW_MAXIMIZED:
    case SDL_EVENT_WINDOW_RESTORED:
      break;
    default:
      return;
  }
  absl::MutexLock lock(&mutex_);
  if (size_changed_callback_) {
    size_changed_callback_();
  }
}

void SdlVulkanWindow::SetSizeChangedCallback(
    absl::AnyInvocable<void()> size_changed_callback) {
  absl::MutexLock lock(&mutex_);
  size_changed_callback_ = std::move(size_changed_callback);
}

bool SdlVulkanWindow::GetExtensions(vk::Instance instance,
                                    std::vector<const char*>* extensions) {
  // SDL owns the array and its names, which last until Vulkan is unloaded.
  Uint32 extension_count = 0;
  const char* const* sdl_extensions =
      SDL_Vulkan_GetInstanceExtensions(&extension_count);
  if (sdl_extensions == nullptr) {
    extensions->clear();
    return false;
  }
  extensions->assign(sdl_extensions, sdl_extensions + extension_count);
  return true;
}

vk::SurfaceKHR SdlVulkanWindow::CreateSurface(vk::Instance instance) {
  VkSurfaceKHR window_surface;
  if (!SDL_Vulkan_CreateSurface(window_, static_cast<VkInstance>(instance),
                                /*allocator=*/nullptr, &window_surface)) {
    return {};
  }
  return window_surface;
}

vk::Extent2D SdlVulkanWindow::GetSize() {
  int width;
  int height;
  if (!SDL_GetWindowSizeInPixels(window_, &width, &height)) {
    return {};
  }
  return {static_cast<uint32_t>(width), static_cast<uint32_t>(height)};
}

}  // namespace gb
