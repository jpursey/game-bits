// Copyright (c) 2026 John Pursey
//
// Use of this source code is governed by an MIT-style License that can be found
// in the LICENSE file or at https://opensource.org/licenses/MIT.

#include "gb/render/webgpu/webgpu_pass.h"

#include <utility>

#include "absl/memory/memory.h"
#include "gb/render/webgpu/webgpu_format.h"
#include "gb/render/webgpu/webgpu_render_target.h"

namespace gb {

namespace {

WebGpuPassKind GetPassKind(const RenderPassConfig& config) {
  WebGpuPassKind kind;
  if (config.color != nullptr) {
    kind.color_format = GetWebGpuFormat(config.color->GetFormat());
  }
  if (config.depth != nullptr) {
    kind.depth_format = GetWebGpuFormat(config.depth->GetFormat());
    kind.depth_read_only = config.depth_use == DepthUse::kReadOnly;
  }
  kind.sample_count = config.multisample ? WebGpuBackend::kSampleCount : 1;
  return kind;
}

}  // namespace

std::unique_ptr<WebGpuPass> WebGpuPass::Create(WebGpuBackend* backend,
                                               const RenderPassConfig& config,
                                               int pass_order) {
  return absl::WrapUnique(new WebGpuPass(backend, config, pass_order));
}

WebGpuPass::WebGpuPass(WebGpuBackend* backend, const RenderPassConfig& config,
                       int pass_order)
    : RenderPass(config, pass_order),
      backend_(backend),
      kind_(GetPassKind(config)) {}

WebGpuPass::~WebGpuPass() { ReleaseMultisampleTextures(); }

FrameDimensions WebGpuPass::GetTargetSize() const {
  const RenderTarget* target =
      GetColorTarget() != nullptr ? GetColorTarget() : GetDepthTarget();
  return {target->GetWidth(), target->GetHeight()};
}

void WebGpuPass::UpdateMultisampleTextures(FrameDimensions size) {
  if (size.width == multisample_size_.width &&
      size.height == multisample_size_.height) {
    return;
  }
  ReleaseMultisampleTextures();
  multisample_size_ = size;
  const wgpu::Device& device = backend_->GetDevice();
  constexpr int kSamples = WebGpuBackend::kSampleCount;
  if (const RenderTarget* target = GetColorTarget(); target != nullptr) {
    multisample_color_ = CreateWebGpuDrawTexture(
        device, kind_.color_format, size.width, size.height, kSamples,
        wgpu::TextureUsage::None);
    multisample_color_view_ = multisample_color_.CreateView();
    multisample_color_bytes_ =
        GetWebGpuTextureSizeInBytes(target->GetFormat(), size.width,
                                    size.height) *
        kSamples;
    backend_->AddAllocatedBytes(multisample_color_bytes_);
  }
  if (const RenderTarget* target = GetDepthTarget(); target != nullptr) {
    // The depth copy reads it, as it resolves it.
    multisample_depth_ = CreateWebGpuDrawTexture(
        device, kind_.depth_format, size.width, size.height, kSamples,
        wgpu::TextureUsage::TextureBinding);
    multisample_depth_view_ = multisample_depth_.CreateView();
    multisample_depth_bytes_ =
        GetWebGpuTextureSizeInBytes(target->GetFormat(), size.width,
                                    size.height) *
        kSamples;
    backend_->AddAllocatedBytes(multisample_depth_bytes_);
  }
}

void WebGpuPass::ReleaseMultisampleTextures() {
  // A frame being drawn may still use them.
  multisample_color_view_ = nullptr;
  multisample_depth_view_ = nullptr;
  if (multisample_color_ != nullptr) {
    backend_->DestroyAfterFrame(std::move(multisample_color_),
                                multisample_color_bytes_);
  }
  if (multisample_depth_ != nullptr) {
    backend_->DestroyAfterFrame(std::move(multisample_depth_),
                                multisample_depth_bytes_);
  }
  multisample_color_bytes_ = 0;
  multisample_depth_bytes_ = 0;
  multisample_size_ = {0, 0};
}

void WebGpuPass::Encode(
    const wgpu::CommandEncoder& encoder, const WebGpuDepthCopy& depth_copy,
    absl::FunctionRef<void(const wgpu::RenderPassEncoder& pass,
                           FrameDimensions size)>
        encode_draws) {
  const FrameDimensions size = GetTargetSize();
  const bool multisampled = IsMultisampled();
  if (multisampled) {
    UpdateMultisampleTextures(size);
  }
  auto* color_target = static_cast<WebGpuRenderTarget*>(GetColorTarget());
  auto* depth_target = static_cast<WebGpuRenderTarget*>(GetDepthTarget());

  // A multisampled pass always clears its targets (see RenderPassConfig), and
  // its multisampled color is discarded once it is resolved. Its multisampled
  // depth is kept for the depth copy, which resolves it.
  wgpu::RenderPassDescriptor descriptor;
  wgpu::RenderPassColorAttachment color;
  if (color_target != nullptr) {
    if (multisampled) {
      color.view = multisample_color_view_;
      color.resolveTarget = color_target->GetAttachmentView();
      color.storeOp = wgpu::StoreOp::Discard;
    } else {
      color.view = color_target->GetAttachmentView();
      color.storeOp = wgpu::StoreOp::Store;
    }
    color.loadOp = KeepsColor() ? wgpu::LoadOp::Load : wgpu::LoadOp::Clear;
    color.clearValue = GetWebGpuClearColor(GetClearColor());
    descriptor.colorAttachmentCount = 1;
    descriptor.colorAttachments = &color;
  }
  wgpu::RenderPassDepthStencilAttachment depth;
  if (depth_target != nullptr) {
    depth.view = multisampled ? multisample_depth_view_
                              : depth_target->GetAttachmentView();

    // The browser requires a clear value even for read-only depth.
    depth.depthClearValue = 1.0f;
    switch (GetDepthUse()) {
      case DepthUse::kClear:
        depth.depthLoadOp = wgpu::LoadOp::Clear;
        depth.depthStoreOp = wgpu::StoreOp::Store;
        break;
      case DepthUse::kKeep:
        depth.depthLoadOp = wgpu::LoadOp::Load;
        depth.depthStoreOp = wgpu::StoreOp::Store;
        break;
      case DepthUse::kReadOnly:
        depth.depthReadOnly = true;
        break;
    }
    descriptor.depthStencilAttachment = &depth;
  }
  const wgpu::RenderPassEncoder pass = encoder.BeginRenderPass(&descriptor);
  encode_draws(pass, size);
  pass.End();

  if (depth_target != nullptr && GetDepthUse() != DepthUse::kReadOnly) {
    if (depth.view.Get() != depth_copy_source_.Get()) {
      depth_copy_source_ = depth.view;
      depth_copy_group_ = depth_copy.MakeBindGroup(depth.view, multisampled);
    }
    depth_copy.Encode(encoder, depth_copy_group_, multisampled, depth_target);
  }
}

}  // namespace gb
