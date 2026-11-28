// Copyright (c) 2026 John Pursey
//
// Use of this source code is governed by an MIT-style License that can be found
// in the LICENSE file or at https://opensource.org/licenses/MIT.

#ifndef GB_RENDER_WEBGPU_WEBGPU_RENDER_TARGET_H_
#define GB_RENDER_WEBGPU_WEBGPU_RENDER_TARGET_H_

#include <cstdint>

#include "gb/render/render_target.h"
#include "gb/render/render_types.h"
#include "gb/render/sampler_options.h"
#include "gb/render/webgpu/webgpu_backend.h"
#include "gb/resource/resource_entry.h"
#include "webgpu/webgpu_cpp.h"

namespace gb {

// WebGPU implementation of a render target, color or depth.
//
// A color target is one texture, which passes draw into and bindings sample.
// A depth target is two: its depth texture (Depth32Float), which passes draw
// into, and its sampled copy (R32Float, or R16Float where the device can't
// filter 32-bit floats), which bindings sample, as WebGPU can't sample a depth
// texture through a float binding. Each pass that writes the depth texture is
// followed by one that copies it (see WebGpuDepthCopy).
//
// A new or resized target is cleared as the next frame ends, before any pass:
// color to transparent black, and depth (and its copy) to the far plane.
// Resizing replaces the textures, which GetVersion() counts, so a bind group
// holding the old views is made again.
//
// This class is thread-compatible.
class WebGpuRenderTarget final : public RenderTarget,
                                 public WebGpuPendingWrite {
 public:
  // Creates a render target, or returns null having logged why (a size beyond
  // the device's limits). `backend` must outlive it.
  static WebGpuRenderTarget* Create(ResourceEntry entry, WebGpuBackend* backend,
                                    TextureFormat format,
                                    const RenderTargetSize& size, int width,
                                    int height, const SamplerOptions& options);

  // Returns the format of the copy a depth target is sampled through.
  static wgpu::TextureFormat GetDepthCopyFormat(WebGpuBackend* backend);

  bool IsDepth() const { return GetFormat() == TextureFormat::kDepth; }

  // The texture passes draw into: the color texture, or the depth texture.
  const wgpu::TextureView& GetAttachmentView() const {
    return attachment_view_;
  }

  // What a binding samples: the color texture, or the depth target's copy.
  const wgpu::TextureView& GetSampledView() const {
    return IsDepth() ? copy_view_ : attachment_view_;
  }
  const wgpu::Sampler& GetSampler() const { return sampler_; }

  // Changes each time the textures are replaced.
  int GetVersion() const { return version_; }

  void WritePending(const wgpu::Queue& queue,
                    const wgpu::CommandEncoder& encoder) override;

 protected:
  bool DoResize(int width, int height) override;

 private:
  WebGpuRenderTarget(ResourceEntry entry, WebGpuBackend* backend,
                     TextureFormat format, const RenderTargetSize& size,
                     int width, int height, const SamplerOptions& options);
  ~WebGpuRenderTarget() override;

  // Returns true if the device can hold a target of this size, logging why
  // not if it can't.
  static bool ValidateSize(WebGpuBackend* backend, int width, int height);

  // Makes the textures for a size, to be cleared as the next frame ends.
  void MakeTextures(int width, int height);

  // Gives the textures to the backend to destroy once the frame is submitted.
  void ReleaseTextures();

  const wgpu::Sampler sampler_;
  wgpu::Texture attachment_;
  wgpu::TextureView attachment_view_;
  wgpu::Texture copy_;
  wgpu::TextureView copy_view_;
  int64_t gpu_bytes_ = 0;
  int version_ = 0;
};

}  // namespace gb

#endif  // GB_RENDER_WEBGPU_WEBGPU_RENDER_TARGET_H_
