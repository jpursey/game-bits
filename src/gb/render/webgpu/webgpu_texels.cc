// Copyright (c) 2026 John Pursey
//
// Use of this source code is governed by an MIT-style License that can be found
// in the LICENSE file or at https://opensource.org/licenses/MIT.

#include "gb/render/webgpu/webgpu_texels.h"

#include <algorithm>
#include <cstring>

#include "absl/log/log.h"
#include "absl/memory/memory.h"
#include "absl/types/span.h"
#include "gb/render/mipmaps.h"
#include "gb/render/webgpu/webgpu_format.h"

namespace gb {

namespace {

wgpu::TextureView CreateView(const wgpu::Texture& texture,
                             wgpu::TextureViewDimension dimension) {
  wgpu::TextureViewDescriptor descriptor;
  descriptor.dimension = dimension;
  return texture.CreateView(&descriptor);
}

}  // namespace

std::unique_ptr<WebGpuTexels> WebGpuTexels::Create(
    WebGpuBackend* backend, DataVolatility volatility,
    const Properties& properties) {
  if (properties.format == TextureFormat::kDepth) {
    LOG(ERROR) << "Only a render target can have the depth format";
    return nullptr;
  }

  // WebGPU makes an invalid texture, rather than none, for a size beyond its
  // limits, so they are checked here.
  const wgpu::Limits& limits = backend->GetLimits();
  const bool is_3d =
      properties.view_dimension == wgpu::TextureViewDimension::e3D;
  const int64_t max_size =
      is_3d ? limits.maxTextureDimension3D : limits.maxTextureDimension2D;
  const int64_t max_depth =
      is_3d ? limits.maxTextureDimension3D : limits.maxTextureArrayLayers;
  if (properties.width > max_size || properties.height > max_size ||
      properties.depth > max_depth) {
    LOG(ERROR) << "A texture of " << properties.width << "x"
               << properties.height << "x" << properties.depth
               << " is beyond the WebGPU device's limits (" << max_size << "x"
               << max_size << "x" << max_depth << ")";
    return nullptr;
  }

  const int mip_levels =
      is_3d ? 1
            : GetMipLevelCount(properties.width, properties.height,
                               properties.options);
  int64_t gpu_bytes = 0;
  for (int mip = 0; mip < mip_levels; ++mip) {
    gpu_bytes +=
        GetWebGpuTextureSizeInBytes(properties.format, properties.width >> mip,
                                    properties.height >> mip, properties.depth);
  }

  wgpu::TextureDescriptor descriptor;
  descriptor.usage =
      wgpu::TextureUsage::TextureBinding | wgpu::TextureUsage::CopyDst;
  descriptor.dimension =
      is_3d ? wgpu::TextureDimension::e3D : wgpu::TextureDimension::e2D;
  descriptor.size = {static_cast<uint32_t>(properties.width),
                     static_cast<uint32_t>(properties.height),
                     static_cast<uint32_t>(properties.depth)};
  descriptor.format = GetWebGpuFormat(properties.format);
  descriptor.mipLevelCount = static_cast<uint32_t>(mip_levels);
  return absl::WrapUnique(
      new WebGpuTexels(backend, volatility, properties, mip_levels, gpu_bytes,
                       backend->GetDevice().CreateTexture(&descriptor)));
}

WebGpuTexels::WebGpuTexels(WebGpuBackend* backend, DataVolatility volatility,
                           const Properties& properties, int mip_levels,
                           int64_t gpu_bytes, wgpu::Texture texture)
    : WebGpuPendingWrite(backend),
      format_(properties.format),
      width_(properties.width),
      height_(properties.height),
      depth_(properties.depth),
      texel_size_(GetTexelSize(properties.format)),
      mip_levels_(mip_levels),
      tile_size_(properties.options.tile_size),
      gpu_bytes_(gpu_bytes),
      texture_(std::move(texture)),
      view_(CreateView(texture_, properties.view_dimension)),
      sampler_(backend->GetSampler(properties.options)) {
  if (volatility != DataVolatility::kStaticWrite) {
    texels_.resize(GetLayerSize() * depth_);
  }
  GetBackend()->AddAllocatedBytes(gpu_bytes_);
}

WebGpuTexels::~WebGpuTexels() {
  // A draw in the frame may read the texture, so it gets its last changes, and
  // lasts until the frame is submitted.
  WritePending(GetBackend()->GetQueue(), {});
  GetBackend()->DestroyAfterFrame(std::move(texture_), gpu_bytes_);
}

bool WebGpuTexels::ValidateStaticWrite(const Region& region) const {
  if (mip_levels_ == 1 ||
      (region.x == 0 && region.y == 0 && region.width == width_ &&
       region.height == height_)) {
    return true;
  }
  LOG(ERROR)
      << "A kStaticWrite texture with mipmaps can only be written in whole "
         "layers";
  return false;
}

bool WebGpuTexels::Clear(const Region& region, const void* texel) {
  if (texels_.empty()) {
    if (!ValidateStaticWrite(region)) {
      return false;
    }
    std::vector<uint8_t> texels(GetTextureSizeInBytes(
        format_, region.width, region.height, region.depth));
    FillTexels(format_, texel, region.width * region.height * region.depth,
               texels.data());
    WriteRegion(GetBackend()->GetQueue(), region, texels.data(), region.width,
                region.height);
    return true;
  }
  for (int z = region.z; z < region.z + region.depth; ++z) {
    for (int y = region.y; y < region.y + region.height; ++y) {
      FillTexels(format_, texel, region.width,
                 texels_.data() + z * GetLayerSize() +
                     (int64_t{y} * width_ + region.x) * texel_size_);
    }
  }
  MarkPending(region);
  return true;
}

bool WebGpuTexels::Set(const Region& region, const void* texels, int stride,
                       int slice_height) {
  if (texels_.empty()) {
    if (!ValidateStaticWrite(region)) {
      return false;
    }
    WriteRegion(GetBackend()->GetQueue(), region, texels, stride, slice_height);
    return true;
  }
  const uint8_t* src = static_cast<const uint8_t*>(texels);
  const int64_t row_bytes = int64_t{region.width} * texel_size_;
  for (int z = 0; z < region.depth; ++z) {
    for (int y = 0; y < region.height; ++y) {
      const uint8_t* src_row =
          src + (int64_t{z} * slice_height + y) * stride * texel_size_;
      uint8_t* dst_row =
          texels_.data() + (region.z + z) * GetLayerSize() +
          (int64_t{region.y + y} * width_ + region.x) * texel_size_;
      std::memcpy(dst_row, src_row, row_bytes);
    }
  }
  MarkPending(region);
  return true;
}

bool WebGpuTexels::Get(void* out_texels) const {
  if (texels_.empty()) {
    return false;
  }
  std::memcpy(out_texels, texels_.data(), texels_.size());
  return true;
}

bool WebGpuTexels::GetLayer(int z, void* out_texels) const {
  if (texels_.empty()) {
    return false;
  }
  std::memcpy(out_texels, texels_.data() + z * GetLayerSize(), GetLayerSize());
  return true;
}

void* WebGpuTexels::EditBegin() {
  if (texels_.empty()) {
    return nullptr;
  }
  return texels_.data();
}

void WebGpuTexels::EditEnd(bool modified) {
  if (modified) {
    MarkPending(GetWholeRegion());
  }
}

void WebGpuTexels::MarkPending(const Region& region) {
  if (!pending_.has_value()) {
    pending_ = region;
    MarkPendingWrite();
    return;
  }
  Region& pending = *pending_;
  const int x1 = std::max(pending.x + pending.width, region.x + region.width);
  const int y1 = std::max(pending.y + pending.height, region.y + region.height);
  const int z1 = std::max(pending.z + pending.depth, region.z + region.depth);
  pending.x = std::min(pending.x, region.x);
  pending.y = std::min(pending.y, region.y);
  pending.z = std::min(pending.z, region.z);
  pending.width = x1 - pending.x;
  pending.height = y1 - pending.y;
  pending.depth = z1 - pending.z;
}

void WebGpuTexels::WritePending(const wgpu::Queue& queue,
                                const wgpu::CommandEncoder&) {
  if (!pending_.has_value()) {
    return;
  }
  const Region& region = *pending_;
  const uint8_t* first = texels_.data() + region.z * GetLayerSize() +
                         (int64_t{region.y} * width_ + region.x) * texel_size_;
  WriteRegion(queue, region, first, width_, height_);
  pending_.reset();
}

void WebGpuTexels::WriteRegion(const wgpu::Queue& queue, const Region& region,
                               const void* texels, int stride,
                               int slice_height) {
  WriteLevel(queue, 0, region, texels, stride, slice_height);
  if (mip_levels_ == 1) {
    return;
  }

  // Each layer's mip levels are made from the whole layer: the CPU copy's, or
  // for kStaticWrite, the texels written, which are whole layers (see
  // ValidateStaticWrite()).
  for (int z = region.z; z < region.z + region.depth; ++z) {
    if (!texels_.empty()) {
      WriteMipmaps(queue, z, texels_.data() + z * GetLayerSize(), width_);
    } else {
      WriteMipmaps(
          queue, z,
          static_cast<const uint8_t*>(texels) +
              int64_t{z - region.z} * slice_height * stride * texel_size_,
          stride);
    }
  }
}

void WebGpuTexels::WriteLevel(const wgpu::Queue& queue, int mip_level,
                              const Region& region, const void* texels,
                              int stride, int slice_height) {
  // kRgba4 texels are expanded into a copy of the region, which is then
  // written as the GPU holds it.
  std::vector<uint8_t> expanded;
  int gpu_texel_size = texel_size_;
  if (format_ == TextureFormat::kRgba4) {
    gpu_texel_size = GetWebGpuTexelSize(format_);
    expanded.resize(int64_t{region.width} * region.height * region.depth *
                    gpu_texel_size);
    const int64_t row_size = int64_t{region.width} * gpu_texel_size;
    for (int z = 0; z < region.depth; ++z) {
      for (int y = 0; y < region.height; ++y) {
        const uint16_t* src = static_cast<const uint16_t*>(texels) +
                              (int64_t{z} * slice_height + y) * stride;
        ExpandRgba4(
            absl::MakeConstSpan(src, region.width),
            expanded.data() + (int64_t{z} * region.height + y) * row_size);
      }
    }
    texels = expanded.data();
    stride = region.width;
    slice_height = region.height;
  }

  wgpu::TexelCopyTextureInfo destination;
  destination.texture = texture_;
  destination.mipLevel = static_cast<uint32_t>(mip_level);
  destination.origin = {static_cast<uint32_t>(region.x),
                        static_cast<uint32_t>(region.y),
                        static_cast<uint32_t>(region.z)};
  wgpu::TexelCopyBufferLayout layout;
  layout.bytesPerRow = static_cast<uint32_t>(stride * gpu_texel_size);
  layout.rowsPerImage = static_cast<uint32_t>(slice_height);
  const wgpu::Extent3D size = {static_cast<uint32_t>(region.width),
                               static_cast<uint32_t>(region.height),
                               static_cast<uint32_t>(region.depth)};

  // The data ends with the region's last texel.
  const int64_t data_size =
      ((int64_t{region.depth - 1} * slice_height + region.height - 1) * stride +
       region.width) *
      gpu_texel_size;
  queue.WriteTexture(&destination, texels, static_cast<size_t>(data_size),
                     &layout, &size);
}

void WebGpuTexels::WriteMipmaps(const wgpu::Queue& queue, int z,
                                const uint8_t* layer, int stride) {
  std::vector<uint8_t> chain(
      GetMipChainSizeInBytes(format_, width_, height_, mip_levels_));
  const int64_t row_size = int64_t{width_} * texel_size_;
  for (int y = 0; y < height_; ++y) {
    std::memcpy(chain.data() + y * row_size,
                layer + int64_t{y} * stride * texel_size_, row_size);
  }
  GenerateMipmaps(format_, width_, height_, mip_levels_, tile_size_,
                  chain.data());
  for (int mip = 1; mip < mip_levels_; ++mip) {
    const int width = width_ >> mip;
    const int height = height_ >> mip;
    WriteLevel(queue, mip, {0, 0, z, width, height, 1},
               chain.data() + GetMipLevelOffset(format_, width_, height_, mip),
               width, height);
  }
}

}  // namespace gb
