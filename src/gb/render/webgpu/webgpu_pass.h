// Copyright (c) 2026 John Pursey
//
// Use of this source code is governed by an MIT-style License that can be found
// in the LICENSE file or at https://opensource.org/licenses/MIT.

#ifndef GB_RENDER_WEBGPU_WEBGPU_PASS_H_
#define GB_RENDER_WEBGPU_WEBGPU_PASS_H_

#include <memory>

#include "absl/functional/function_ref.h"
#include "gb/render/render_pass.h"
#include "gb/render/render_types.h"
#include "gb/render/webgpu/webgpu_backend.h"
#include "gb/render/webgpu/webgpu_depth_copy.h"
#include "gb/render/webgpu/webgpu_render_pipeline.h"
#include "webgpu/webgpu_cpp.h"

namespace gb {

// WebGPU implementation of a render pass.
//
// It draws into its targets, or for a multisampled pass, into multisampled
// color and depth textures of the targets' size, made again when they resize,
// which it resolves into its targets as it ends: color as the pass ends, and
// depth with the depth copy (see WebGpuDepthCopy). A pass that writes a depth
// target is followed by its depth copy.
//
// This class is thread-compatible.
class WebGpuPass final : public RenderPass {
 public:
  // Creates the pass. `backend` must outlive it.
  static std::unique_ptr<WebGpuPass> Create(WebGpuBackend* backend,
                                            const RenderPassConfig& config,
                                            int pass_order);

  ~WebGpuPass() override;

  // What a pipeline draws into in this pass.
  const WebGpuPassKind& GetKind() const { return kind_; }

  // Encodes the pass into `encoder`, with `encode_draws` encoding its draws
  // into the render pass, which is `size` in pixels, and then the depth copy.
  void Encode(const wgpu::CommandEncoder& encoder,
              const WebGpuDepthCopy& depth_copy,
              absl::FunctionRef<void(const wgpu::RenderPassEncoder& pass,
                                     FrameDimensions size)>
                  encode_draws);

 private:
  WebGpuPass(WebGpuBackend* backend, const RenderPassConfig& config,
             int pass_order);

  // Returns the size of the pass's targets.
  FrameDimensions GetTargetSize() const;

  // Makes the multisampled textures again if the targets' size changed.
  void UpdateMultisampleTextures(FrameDimensions size);

  // Gives the multisampled textures to the backend to destroy once the frame
  // is submitted.
  void ReleaseMultisampleTextures();

  WebGpuBackend* const backend_;
  const WebGpuPassKind kind_;

  // A multisampled pass's textures, and the size they were made for.
  FrameDimensions multisample_size_ = {0, 0};
  int64_t multisample_color_bytes_ = 0;
  int64_t multisample_depth_bytes_ = 0;
  wgpu::Texture multisample_color_;
  wgpu::TextureView multisample_color_view_;
  wgpu::Texture multisample_depth_;
  wgpu::TextureView multisample_depth_view_;

  // The depth texture the depth copy last read, and the bind group that reads
  // it, made again when the depth texture is replaced.
  wgpu::TextureView depth_copy_source_;
  wgpu::BindGroup depth_copy_group_;
};

}  // namespace gb

#endif  // GB_RENDER_WEBGPU_WEBGPU_PASS_H_
