// Copyright (c) 2026 John Pursey
//
// Use of this source code is governed by an MIT-style License that can be found
// in the LICENSE file or at https://opensource.org/licenses/MIT.

#ifndef RENDER_CHECK_BACKEND_H_
#define RENDER_CHECK_BACKEND_H_

#include <cstdint>
#include <memory>
#include <string_view>

#include "SDL3/SDL.h"
#include "gb/render/render_backend.h"

//==============================================================================
// RenderCheckBackend
//==============================================================================

// What render-check uses of its render backend beyond gb::RenderBackend. Each
// platform's backend has its own implementation, which CMakeLists.txt picks.
class RenderCheckBackend {
 public:
  // Returns the flags SDL_CreateWindow() needs, for the backend to draw into
  // the window.
  static SDL_WindowFlags GetWindowFlags();

  // Creates the backend, drawing into `window`, which must outlive it. Returns
  // null, having logged an error, if it can't.
  static std::unique_ptr<RenderCheckBackend> Create(SDL_Window* window);

  RenderCheckBackend(const RenderCheckBackend&) = delete;
  RenderCheckBackend& operator=(const RenderCheckBackend&) = delete;
  virtual ~RenderCheckBackend() = default;

  // Passes the gb::RenderBackend on, for a gb::RenderSystem to own. Called
  // once. This must outlive the render backend.
  virtual std::unique_ptr<gb::RenderBackend> TakeRenderBackend() = 0;

  // Initializes ImGui's SDL support, for drawing with this backend. The caller
  // shuts it down with ImGui_ImplSDL3_Shutdown(), as for any backend.
  virtual void InitImGui() = 0;

  // Gives the backend an SDL event the game read (such as a resize).
  virtual void OnEvent(const SDL_Event& event) = 0;

  // Returns the GPU memory the backend has allocated, in bytes, and the name
  // of that figure for the panel, which says how it is counted.
  virtual int64_t GetGpuBytes() const = 0;
  virtual std::string_view GetGpuBytesLabel() const = 0;

  // Returns whether an indirect draw of many ranges can be one call
  // (multi-draw), and sets whether it may be.
  virtual bool IsMultiDrawSupported() const = 0;
  virtual void SetMultiDrawEnabled(bool enabled) = 0;

  // Returns whether part of a kStaticWrite texture or texture array can be
  // updated once it has been drawn.
  virtual bool CanUpdateDrawnStaticTextures() const = 0;

 protected:
  RenderCheckBackend() = default;
};

#endif  // RENDER_CHECK_BACKEND_H_
