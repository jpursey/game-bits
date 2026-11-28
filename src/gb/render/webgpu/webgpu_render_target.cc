// Copyright (c) 2026 John Pursey
//
// Use of this source code is governed by an MIT-style License that can be found
// in the LICENSE file or at https://opensource.org/licenses/MIT.

#include "gb/render/webgpu/webgpu_render_target.h"

#include <utility>

#include "absl/log/log.h"
#include "gb/render/webgpu/webgpu_format.h"

namespace gb {

namespace {

// The bytes of a 4-byte texel copy, or 2 for R16Float.
int GetCopyTexelSize(wgpu::TextureFormat format) {
  return format == wgpu::TextureFormat::R16Float ? 2 : 4;
}

}  // namespace

WebGpuRenderTarget* WebGpuRenderTarget::Create(ResourceEntry entry,
                                               WebGpuBackend* backend,
                                               TextureFormat format,
                                               const RenderTargetSize& size,
                                               int width, int height,
                                               const SamplerOptions& options) {
  if (!ValidateSize(backend, width, height)) {
    return nullptr;
  }
  return new WebGpuRenderTarget(std::move(entry), backend, format, size, width,
                                height, options);
}

wgpu::TextureFormat WebGpuRenderTarget::GetDepthCopyFormat(
    WebGpuBackend* backend) {
  return backend->GetDevice().HasFeature(wgpu::FeatureName::Float32Filterable)
             ? wgpu::TextureFormat::R32Float
             : wgpu::TextureFormat::R16Float;
}

bool WebGpuRenderTarget::ValidateSize(WebGpuBackend* backend, int width,
                                      int height) {
  // WebGPU makes an invalid texture, rather than none, for a size beyond its
  // limits, so it is checked here.
  const int64_t max_size = backend->GetLimits().maxTextureDimension2D;
  if (width > max_size || height > max_size) {
    LOG(ERROR) << "A render target of " << width << "x" << height
               << " is beyond the WebGPU device's limits (" << max_size << "x"
               << max_size << ")";
    return false;
  }
  return true;
}

WebGpuRenderTarget::WebGpuRenderTarget(ResourceEntry entry,
                                       WebGpuBackend* backend,
                                       TextureFormat format,
                                       const RenderTargetSize& size, int width,
                                       int height,
                                       const SamplerOptions& options)
    : RenderTarget(std::move(entry), format, size, width, height, options),
      WebGpuPendingWrite(backend),
      sampler_(backend->GetSampler(options)) {
  MakeTextures(width, height);
}

WebGpuRenderTarget::~WebGpuRenderTarget() { ReleaseTextures(); }

bool WebGpuRenderTarget::DoResize(int width, int height) {
  if (!ValidateSize(GetBackend(), width, height)) {
    return false;
  }
  ReleaseTextures();
  MakeTextures(width, height);
  return true;
}

void WebGpuRenderTarget::MakeTextures(int width, int height) {
  const wgpu::Device& device = GetBackend()->GetDevice();
  attachment_ =
      CreateWebGpuDrawTexture(device, GetWebGpuFormat(GetFormat()), width,
                              height, 1, wgpu::TextureUsage::TextureBinding);
  attachment_view_ = attachment_.CreateView();
  gpu_bytes_ = GetWebGpuTextureSizeInBytes(GetFormat(), width, height);
  if (IsDepth()) {
    const wgpu::TextureFormat copy_format = GetDepthCopyFormat(GetBackend());
    copy_ = CreateWebGpuDrawTexture(device, copy_format, width, height, 1,
                                    wgpu::TextureUsage::TextureBinding);
    copy_view_ = copy_.CreateView();
    gpu_bytes_ += int64_t{width} * height * GetCopyTexelSize(copy_format);
  }
  GetBackend()->AddAllocatedBytes(gpu_bytes_);
  ++version_;
  MarkPendingWrite();
}

void WebGpuRenderTarget::ReleaseTextures() {
  // A draw in the frame may still sample the textures.
  attachment_view_ = nullptr;
  copy_view_ = nullptr;
  GetBackend()->DestroyAfterFrame(std::move(attachment_), gpu_bytes_);
  if (copy_ != nullptr) {
    GetBackend()->DestroyAfterFrame(std::move(copy_), 0);
  }
}

void WebGpuRenderTarget::WritePending(const wgpu::Queue&,
                                      const wgpu::CommandEncoder& encoder) {
  // The textures are cleared by a pass that only clears them.
  wgpu::RenderPassDescriptor descriptor;
  wgpu::RenderPassColorAttachment color;
  wgpu::RenderPassDepthStencilAttachment depth;
  if (IsDepth()) {
    depth.view = attachment_view_;
    depth.depthLoadOp = wgpu::LoadOp::Clear;
    depth.depthStoreOp = wgpu::StoreOp::Store;
    depth.depthClearValue = 1.0f;
    descriptor.depthStencilAttachment = &depth;
    color.view = copy_view_;
    color.clearValue = {1, 1, 1, 1};
  } else {
    color.view = attachment_view_;
    color.clearValue = {0, 0, 0, 0};
  }
  color.loadOp = wgpu::LoadOp::Clear;
  color.storeOp = wgpu::StoreOp::Store;
  descriptor.colorAttachmentCount = 1;
  descriptor.colorAttachments = &color;
  encoder.BeginRenderPass(&descriptor).End();
}

}  // namespace gb
