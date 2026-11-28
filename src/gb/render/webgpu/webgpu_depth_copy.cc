// Copyright (c) 2026 John Pursey
//
// Use of this source code is governed by an MIT-style License that can be found
// in the LICENSE file or at https://opensource.org/licenses/MIT.

#include "gb/render/webgpu/webgpu_depth_copy.h"

#include <string_view>

#include "absl/memory/memory.h"
#include "gb/render/webgpu/webgpu_format.h"

namespace gb {

namespace {

// One triangle that covers the target.
constexpr std::string_view kVertexShader = R"wgsl(
@vertex fn main(@builtin(vertex_index) index: u32) -> @builtin(position) vec4f {
  let corner = vec2f(f32((index << 1u) & 2u), f32(index & 2u));
  return vec4f(corner * 2.0 - 1.0, 0.0, 1.0);
}
)wgsl";

constexpr std::string_view kCopyShader = R"wgsl(
@group(0) @binding(0) var depth: texture_depth_2d;

@fragment fn main(@builtin(position) position: vec4f) -> @location(0) vec4f {
  let value = textureLoad(depth, vec2i(position.xy), 0);
  return vec4f(value, 0.0, 0.0, 1.0);
}
)wgsl";

constexpr std::string_view kResolveShader = R"wgsl(
@group(0) @binding(0) var depth: texture_depth_multisampled_2d;

struct Output {
  @location(0) copy: vec4f,
  @builtin(frag_depth) depth: f32,
}

@fragment fn main(@builtin(position) position: vec4f) -> Output {
  let value = textureLoad(depth, vec2i(position.xy), 0);
  return Output(vec4f(value, 0.0, 0.0, 1.0), value);
}
)wgsl";

wgpu::ShaderModule CreateModule(const wgpu::Device& device,
                                std::string_view code) {
  wgpu::ShaderSourceWGSL source;
  source.code = code;
  wgpu::ShaderModuleDescriptor descriptor;
  descriptor.nextInChain = &source;
  return device.CreateShaderModule(&descriptor);
}

wgpu::RenderPipeline CreatePipeline(const wgpu::Device& device,
                                    const wgpu::ShaderModule& vertex,
                                    std::string_view fragment_code,
                                    wgpu::TextureFormat copy_format,
                                    bool resolve) {
  wgpu::ColorTargetState target;
  target.format = copy_format;
  wgpu::FragmentState fragment;
  fragment.module = CreateModule(device, fragment_code);
  fragment.targetCount = 1;
  fragment.targets = &target;
  wgpu::RenderPipelineDescriptor descriptor;
  descriptor.vertex.module = vertex;
  descriptor.fragment = &fragment;
  wgpu::DepthStencilState depth;
  if (resolve) {
    depth.format = kWebGpuDepthFormat;
    depth.depthWriteEnabled = wgpu::OptionalBool::True;
    depth.depthCompare = wgpu::CompareFunction::Always;
    descriptor.depthStencil = &depth;
  }
  return device.CreateRenderPipeline(&descriptor);
}

}  // namespace

std::unique_ptr<WebGpuDepthCopy> WebGpuDepthCopy::Create(
    WebGpuBackend* backend) {
  Pipeline copy;
  Pipeline resolve;
  if (!backend->CreateInErrorScope("the depth copy pipelines", [&] {
        const wgpu::Device& device = backend->GetDevice();
        const wgpu::TextureFormat copy_format =
            WebGpuRenderTarget::GetDepthCopyFormat(backend);
        const wgpu::ShaderModule vertex = CreateModule(device, kVertexShader);
        copy.pipeline = CreatePipeline(device, vertex, kCopyShader, copy_format,
                                       /*resolve=*/false);
        copy.layout = copy.pipeline.GetBindGroupLayout(0);
        resolve.pipeline = CreatePipeline(device, vertex, kResolveShader,
                                          copy_format, /*resolve=*/true);
        resolve.layout = resolve.pipeline.GetBindGroupLayout(0);
      })) {
    return nullptr;
  }
  return absl::WrapUnique(
      new WebGpuDepthCopy(backend, std::move(copy), std::move(resolve)));
}

wgpu::BindGroup WebGpuDepthCopy::MakeBindGroup(const wgpu::TextureView& depth,
                                               bool multisampled) const {
  wgpu::BindGroupEntry entry;
  entry.binding = 0;
  entry.textureView = depth;
  wgpu::BindGroupDescriptor descriptor;
  descriptor.layout = multisampled ? resolve_.layout : copy_.layout;
  descriptor.entryCount = 1;
  descriptor.entries = &entry;
  return backend_->GetDevice().CreateBindGroup(&descriptor);
}

void WebGpuDepthCopy::Encode(const wgpu::CommandEncoder& encoder,
                             const wgpu::BindGroup& bind_group,
                             bool multisampled,
                             const WebGpuRenderTarget* target) const {
  wgpu::RenderPassColorAttachment color;
  color.view = target->GetSampledView();
  color.loadOp = wgpu::LoadOp::Clear;
  color.storeOp = wgpu::StoreOp::Store;
  wgpu::RenderPassDepthStencilAttachment target_depth;
  wgpu::RenderPassDescriptor descriptor;
  descriptor.colorAttachmentCount = 1;
  descriptor.colorAttachments = &color;
  if (multisampled) {
    target_depth.view = target->GetAttachmentView();
    target_depth.depthLoadOp = wgpu::LoadOp::Clear;
    target_depth.depthStoreOp = wgpu::StoreOp::Store;
    target_depth.depthClearValue = 1.0f;
    descriptor.depthStencilAttachment = &target_depth;
  }
  const wgpu::RenderPassEncoder pass = encoder.BeginRenderPass(&descriptor);
  pass.SetPipeline(multisampled ? resolve_.pipeline : copy_.pipeline);
  pass.SetBindGroup(0, bind_group);
  pass.Draw(3);
  pass.End();
}

}  // namespace gb
