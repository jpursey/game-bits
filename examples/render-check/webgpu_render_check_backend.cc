// Copyright (c) 2026 John Pursey
//
// Use of this source code is governed by an MIT-style License that can be found
// in the LICENSE file or at https://opensource.org/licenses/MIT.

#include <memory>
#include <string_view>
#include <utility>

#include "SDL3/SDL.h"
#include "absl/log/log.h"
#include "gb/base/context_builder.h"
#include "gb/render/webgpu/webgpu_backend.h"
#include "imgui_impl_sdl3.h"
#include "render_check_backend.h"

namespace {

// Draws with gb::WebGpuBackend, into the page's canvas.
class WebGpuRenderCheckBackend final : public RenderCheckBackend {
 public:
  // `window` must outlive this.
  explicit WebGpuRenderCheckBackend(SDL_Window* window) : window_(window) {}

  // Creates the backend, returning false if it can't.
  bool Init();

  std::unique_ptr<gb::RenderBackend> TakeRenderBackend() override {
    return std::move(owned_backend_);
  }

  // WebGPU is none of the APIs ImGui's SDL support names.
  void InitImGui() override { ImGui_ImplSDL3_InitForOther(window_); }

  // The backend follows the canvas's size itself.
  void OnEvent(const SDL_Event& event) override {}

  int64_t GetGpuBytes() const override { return backend_->GetAllocatedBytes(); }
  std::string_view GetGpuBytesLabel() const override {
    return "GPU memory (backend's count)";
  }
  bool IsMultiDrawSupported() const override { return false; }
  void SetMultiDrawEnabled(bool enabled) override {}
  bool CanUpdateDrawnStaticTextures() const override { return true; }

 private:
  SDL_Window* const window_;

  // Owned until TakeRenderBackend() passes it on.
  std::unique_ptr<gb::WebGpuBackend> owned_backend_;
  gb::WebGpuBackend* backend_ = nullptr;
};

bool WebGpuRenderCheckBackend::Init() {
  owned_backend_ = gb::WebGpuBackend::Create(gb::ContextBuilder().Build());
  if (owned_backend_ == nullptr) {
    LOG(ERROR) << "Could not create WebGPU backend";
    return false;
  }
  backend_ = owned_backend_.get();
  return true;
}

}  // namespace

SDL_WindowFlags RenderCheckBackend::GetWindowFlags() { return 0; }

std::unique_ptr<RenderCheckBackend> RenderCheckBackend::Create(
    SDL_Window* window) {
  auto backend = std::make_unique<WebGpuRenderCheckBackend>(window);
  if (!backend->Init()) {
    return nullptr;
  }
  return backend;
}
