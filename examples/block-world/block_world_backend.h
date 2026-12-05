// Copyright (c) 2026 John Pursey
//
// Use of this source code is governed by an MIT-style License that can be found
// in the LICENSE file or at https://opensource.org/licenses/MIT.

#ifndef BLOCK_WORLD_BACKEND_H_
#define BLOCK_WORLD_BACKEND_H_

#include <cstdint>
#include <memory>

#include "SDL3/SDL.h"
#include "gb/base/validated_context.h"
#include "gb/render/render_backend.h"

//==============================================================================
// BlockWorldBackend
//==============================================================================

// Creates block-world's render backend. Each platform's backend has its own
// implementation, which CMakeLists.txt picks.
class BlockWorldBackend {
 public:
  BlockWorldBackend() = delete;

  // Returns the flags SDL_CreateWindow() needs, for the backend to draw into
  // the window.
  static SDL_WindowFlags GetWindowFlags();

  // Creates the backend, drawing into the context's SDL_Window, and taking
  // anything else it needs from `context` (Vulkan's takes the message system
  // and channel the window's SDL events are sent on). Returns null, having
  // logged an error, if it can't.
  static std::unique_ptr<gb::RenderBackend> Create(
      const gb::ValidatedContext& context);

  // Initializes ImGui's SDL support, for drawing with the backend into
  // `window`. The caller shuts it down with ImGui_ImplSDL3_Shutdown(), as for
  // any backend.
  static void InitImGui(SDL_Window* window);
};

#endif  // BLOCK_WORLD_BACKEND_H_
