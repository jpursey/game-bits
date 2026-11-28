// Copyright (c) 2026 John Pursey
//
// Use of this source code is governed by an MIT-style License that can be found
// in the LICENSE file or at https://opensource.org/licenses/MIT.

#include <memory>

#include "SDL.h"
#include "absl/log/log.h"
#include "block_world_backend.h"
#include "gb/base/context_builder.h"
#include "gb/render/webgpu/webgpu_backend.h"
#include "imgui_impl_sdl.h"

uint32_t BlockWorldBackend::GetWindowFlags() { return 0; }

std::unique_ptr<gb::RenderBackend> BlockWorldBackend::Create(
    const gb::ValidatedContext& context) {
  auto backend = gb::WebGpuBackend::Create(
      gb::ContextBuilder().SetParent(context).Build());
  if (backend == nullptr) {
    LOG(ERROR) << "Could not create the WebGPU backend.";
    return nullptr;
  }
  return backend;
}

// This copy of ImGui's SDL support has no InitForOther(). InitForOpenGL() does
// the same setup, ignoring the GL context, where InitForVulkan() asserts that
// SDL has Vulkan support, which a web build doesn't have.
void BlockWorldBackend::InitImGui(SDL_Window* window) {
  ImGui_ImplSDL2_InitForOpenGL(window, nullptr);
}
