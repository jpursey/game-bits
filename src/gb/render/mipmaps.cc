// Copyright (c) 2026 John Pursey
//
// Use of this source code is governed by an MIT-style License that can be found
// in the LICENSE file or at https://opensource.org/licenses/MIT.

#include "gb/render/mipmaps.h"

#include <algorithm>
#include <cstring>
#include <vector>

#include "absl/log/check.h"
#include "absl/log/log.h"
#include "gb/image/pixel.h"
#include "stb_image_resize2.h"

namespace gb {

namespace {

// Returns how stb_image_resize reads the channels of a format whose channels
// are each one byte (any but kRgba4). The color of a four channel format is
// weighted by its alpha, which isn't premultiplied.
stbir_pixel_layout GetPixelLayout(TextureFormat format) {
  switch (format) {
    case TextureFormat::kR8:
      return STBIR_1CHANNEL;
    case TextureFormat::kRg8:
      return STBIR_2CHANNEL;
    case TextureFormat::kRgba8Srgb:
    case TextureFormat::kRgba8:
      return STBIR_RGBA;
    case TextureFormat::kRgba4:
    case TextureFormat::kDepth:
      break;
  }
  LOG(FATAL) << "Format has no pixel layout: " << static_cast<int>(format);
  return STBIR_RGBA;
}

// Resizes each tile of a level to half its size, into the level below it,
// which is half the level's size. Each tile is resized on its own, so tiles
// don't blend. The level's size is a multiple of the tile's, and its format's
// channels are each one byte (any but kRgba4).
void ResizeTiles(TextureFormat format, const uint8_t* src, int width,
                 int height, int tile_width, int tile_height, uint8_t* dst) {
  const int texel_size = GetTexelSize(format);
  const int src_stride = width * texel_size;
  const int dst_stride = (width >> 1) * texel_size;

  // Every tile resizes the same way, so what stb_image_resize works out for a
  // resize is built once, and used for each tile. It clamps at a tile's edges,
  // with its default filter.
  STBIR_RESIZE resize;
  stbir_resize_init(&resize, src, tile_width, tile_height, src_stride, dst,
                    tile_width >> 1, tile_height >> 1, dst_stride,
                    GetPixelLayout(format),
                    format == TextureFormat::kRgba8Srgb ? STBIR_TYPE_UINT8_SRGB
                                                        : STBIR_TYPE_UINT8);
  CHECK(stbir_build_samplers(&resize)) << "Failed to set up a mipmap resize";
  for (int y = 0; y < height; y += tile_height) {
    for (int x = 0; x < width; x += tile_width) {
      stbir_set_buffer_ptrs(
          &resize, src + y * src_stride + x * texel_size, src_stride,
          dst + (y / 2) * dst_stride + (x / 2) * texel_size, dst_stride);
      CHECK(stbir_resize_extended(&resize)) << "Failed to resize a mipmap";
    }
  }
  stbir_free_samplers(&resize);
}

Pixel UnpackRgba4(const uint8_t* texel) {
  uint16_t value = 0;
  std::memcpy(&value, texel, sizeof(value));
  return Pixel(static_cast<uint8_t>(((value >> 12) & 0xF) * 17),
               static_cast<uint8_t>(((value >> 8) & 0xF) * 17),
               static_cast<uint8_t>(((value >> 4) & 0xF) * 17),
               static_cast<uint8_t>((value & 0xF) * 17));
}

// stb_image_resize has no 4-bit channels, so the mipmaps are generated as
// kRgba8, and packed.
void GenerateRgba4Mipmaps(int width, int height, int mip_levels, int tile_size,
                          uint8_t* texels) {
  constexpr int kTexelSize = GetTexelSize(TextureFormat::kRgba4);
  const int64_t texel_count =
      GetMipChainSizeInBytes(TextureFormat::kRgba4, width, height, mip_levels) /
      kTexelSize;
  const int64_t base_count = static_cast<int64_t>(width) * height;
  std::vector<Pixel> pixels(texel_count);
  for (int64_t i = 0; i < base_count; ++i) {
    pixels[i] = UnpackRgba4(texels + i * kTexelSize);
  }
  GenerateMipmaps(TextureFormat::kRgba8, width, height, mip_levels, tile_size,
                  pixels.data());
  for (int64_t i = base_count; i < texel_count; ++i) {
    const uint32_t texel = PixelToTexel(TextureFormat::kRgba4, pixels[i]);
    std::memcpy(texels + i * kTexelSize, &texel, kTexelSize);
  }
}

}  // namespace

int GetMipLevelCount(int width, int height, const SamplerOptions& options) {
  if (!options.mipmap) {
    return 1;
  }
  int size = options.tile_size;
  if (size == 0) {
    size = std::min(width, height);
  }
  int mip_levels = 1;
  for (size >>= 1; size != 0; size >>= 1) {
    ++mip_levels;
  }
  return mip_levels;
}

int64_t GetMipLevelOffset(TextureFormat format, int width, int height,
                          int mip_level) {
  int64_t offset = 0;
  for (int mip = 0; mip < mip_level; ++mip) {
    offset += GetTextureSizeInBytes(format, width >> mip, height >> mip);
  }
  return offset;
}

void GenerateMipmaps(TextureFormat format, int width, int height,
                     int mip_levels, int tile_size, void* texels) {
  if (mip_levels <= 1) {
    return;
  }
  if (format == TextureFormat::kRgba4) {
    GenerateRgba4Mipmaps(width, height, mip_levels, tile_size,
                         static_cast<uint8_t*>(texels));
    return;
  }

  uint8_t* src = static_cast<uint8_t*>(texels);
  for (int mip = 1; mip < mip_levels; ++mip) {
    uint8_t* const dst = src + GetTextureSizeInBytes(format, width, height);
    if (tile_size == 0) {
      ResizeTiles(format, src, width, height, width, height, dst);
    } else {
      ResizeTiles(format, src, width, height, tile_size, tile_size, dst);
      tile_size >>= 1;
    }
    src = dst;
    width >>= 1;
    height >>= 1;
  }
}

}  // namespace gb
