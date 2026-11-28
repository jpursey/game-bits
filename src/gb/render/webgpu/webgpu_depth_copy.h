// Copyright (c) 2026 John Pursey
//
// Use of this source code is governed by an MIT-style License that can be found
// in the LICENSE file or at https://opensource.org/licenses/MIT.

#ifndef GB_RENDER_WEBGPU_WEBGPU_DEPTH_COPY_H_
#define GB_RENDER_WEBGPU_WEBGPU_DEPTH_COPY_H_

#include <memory>

#include "gb/render/webgpu/webgpu_backend.h"
#include "gb/render/webgpu/webgpu_render_target.h"
#include "webgpu/webgpu_cpp.h"

namespace gb {

// Copies depth into a depth target's sampled copy (see WebGpuRenderTarget),
// with a pass that draws one triangle over the target, whose fragment shader
// loads each pixel's depth.
//
// From a multisampled depth texture, the same pass is the depth resolve: it
// takes each pixel's first sample, and writes it to the target's depth texture
// as well as to its copy.
//
// This class is thread-compatible.
class WebGpuDepthCopy final {
 public:
  // Creates the copy's pipelines. Returns null, having logged why, if they
  // can't be made. `backend` must outlive it.
  static std::unique_ptr<WebGpuDepthCopy> Create(WebGpuBackend* backend);

  // Returns the bind group that copies from `depth`: the target's own depth
  // texture, or for a multisampled pass, its multisampled depth texture. It
  // stays valid while `depth` does, so a pass keeps it until `depth` changes.
  wgpu::BindGroup MakeBindGroup(const wgpu::TextureView& depth,
                                bool multisampled) const;

  // Encodes the copy, from the depth texture `bind_group` was made for, into
  // `target`.
  void Encode(const wgpu::CommandEncoder& encoder,
              const wgpu::BindGroup& bind_group, bool multisampled,
              const WebGpuRenderTarget* target) const;

 private:
  // A pipeline, and the layout of its bind group.
  struct Pipeline {
    wgpu::RenderPipeline pipeline;
    wgpu::BindGroupLayout layout;
  };

  WebGpuDepthCopy(WebGpuBackend* backend, Pipeline copy, Pipeline resolve)
      : backend_(backend),
        copy_(std::move(copy)),
        resolve_(std::move(resolve)) {}

  WebGpuBackend* const backend_;
  const Pipeline copy_;
  const Pipeline resolve_;
};

}  // namespace gb

#endif  // GB_RENDER_WEBGPU_WEBGPU_DEPTH_COPY_H_
