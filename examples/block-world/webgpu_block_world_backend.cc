// Copyright (c) 2026 John Pursey
//
// Use of this source code is governed by an MIT-style License that can be found
// in the LICENSE file or at https://opensource.org/licenses/MIT.

#include <memory>

#include "SDL3/SDL.h"
#include "absl/log/log.h"
#include "block_world_backend.h"
#include "gb/base/context_builder.h"
#include "gb/render/webgpu/webgpu_backend.h"
#include "imgui_impl_sdl3.h"

SDL_WindowFlags BlockWorldBackend::GetWindowFlags() { return 0; }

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

// WebGPU is none of the APIs ImGui's SDL support names.
void BlockWorldBackend::InitImGui(SDL_Window* window) {
  ImGui_ImplSDL3_InitForOther(window);
}
