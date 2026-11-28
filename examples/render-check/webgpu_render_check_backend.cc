// Copyright (c) 2026 John Pursey
//
// Use of this source code is governed by an MIT-style License that can be found
// in the LICENSE file or at https://opensource.org/licenses/MIT.

#include <memory>
#include <string_view>
#include <utility>

#include "SDL.h"
#include "absl/log/log.h"
#include "gb/base/context_builder.h"
#include "gb/render/webgpu/webgpu_backend.h"
#include "imgui_impl_sdl.h"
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

  // This copy of ImGui's SDL support has no InitForOther(). InitForOpenGL()
  // does the same setup, ignoring the GL context, where InitForVulkan() fails
  // without SDL's Vulkan support, which a web build doesn't have.
  void InitImGui() override { ImGui_ImplSDL2_InitForOpenGL(window_, nullptr); }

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

uint32_t RenderCheckBackend::GetWindowFlags() { return 0; }

std::unique_ptr<RenderCheckBackend> RenderCheckBackend::Create(
    SDL_Window* window) {
  auto backend = std::make_unique<WebGpuRenderCheckBackend>(window);
  if (!backend->Init()) {
    return nullptr;
  }
  return backend;
}
