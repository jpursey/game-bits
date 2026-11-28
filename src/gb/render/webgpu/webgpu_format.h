// Copyright (c) 2026 John Pursey
//
// Use of this source code is governed by an MIT-style License that can be found
// in the LICENSE file or at https://opensource.org/licenses/MIT.

#ifndef GB_RENDER_WEBGPU_WEBGPU_FORMAT_H_
#define GB_RENDER_WEBGPU_WEBGPU_FORMAT_H_

#include <cstdint>
#include <optional>

#include "absl/types/span.h"
#include "gb/image/pixel.h"
#include "gb/render/draw_list.h"
#include "gb/render/render_types.h"
#include "webgpu/webgpu_cpp.h"

namespace gb {

//==============================================================================
// Formats
//==============================================================================

// Returns the WebGPU format the GPU holds texels of `format` in. kRgba4 is held
// as RGBA8Unorm, expanded by ExpandRgba4(), as WebGPU has no 4-bit format, and
// kDepth as Depth32Float.
wgpu::TextureFormat GetWebGpuFormat(TextureFormat format);

// Returns the size in bytes of one texel of `format` as the GPU holds it: 4 for
// kRgba4, and otherwise GetTexelSize().
int GetWebGpuTexelSize(TextureFormat format);

// Returns the size in bytes of a texture's texels as the GPU holds them.
inline int64_t GetWebGpuTextureSizeInBytes(TextureFormat format, int width,
                                           int height, int depth = 1) {
  return int64_t{width} * height * depth * GetWebGpuTexelSize(format);
}

// Expands kRgba4 texels to the RGBA8Unorm texels the GPU holds: each 4-bit
// channel `v` becomes `v * 17`, so 0 stays 0 and 15 becomes 255, and a shader
// reads the same value it would from a 4-bit channel. `out` holds 4 bytes for
// each texel.
void ExpandRgba4(absl::Span<const uint16_t> texels, uint8_t* out);

// The format of every depth texture the backend draws into.
inline constexpr wgpu::TextureFormat kWebGpuDepthFormat =
    wgpu::TextureFormat::Depth32Float;

// Creates a 2D texture of one mip level, for drawing into (with
// RenderAttachment usage, and `usage` too).
wgpu::Texture CreateWebGpuDrawTexture(const wgpu::Device& device,
                                      wgpu::TextureFormat format, int width,
                                      int height, int sample_count,
                                      wgpu::TextureUsage usage);

// Returns the color a pass clears to for `color`: each channel over 255, as
// the Vulkan backend gives it, which an sRGB target encodes.
inline wgpu::Color GetWebGpuClearColor(Pixel color) {
  return {color.r / 255.0, color.g / 255.0, color.b / 255.0, color.a / 255.0};
}

// Returns `value` rounded up to a multiple of `alignment`, as WebGPU's copies
// and writes need.
inline constexpr int64_t AlignUp(int64_t value, int64_t alignment) {
  return (value + alignment - 1) / alignment * alignment;
}

// WebGPU writes buffers in whole words of this many bytes.
inline constexpr int64_t kWebGpuWriteAlignment = 4;

// The bytes of a buffer's CPU copy changed since the GPU was last written:
// changes are kept as the one range that holds them all.
class WebGpuPendingBytes {
 public:
  // Adds bytes [begin, end). Returns true if none were pending before.
  bool Add(int64_t begin, int64_t end);

  // Writes the pending bytes of `data` (the CPU copy) into `buffer`, whose
  // byte 0 is at `buffer_offset`, widened to whole words, and clears them.
  // `data` must hold the whole words around the pending bytes.
  void Write(const wgpu::Queue& queue, const wgpu::Buffer& buffer,
             int64_t buffer_offset, const uint8_t* data);

 private:
  struct Range {
    int64_t begin = 0;
    int64_t end = 0;
  };

  std::optional<Range> pending_;
};

//==============================================================================
// Vertices
//==============================================================================

// A vertex attribute's WebGPU format, and its size in bytes. Attributes are
// packed one after another, as the Vulkan backend packs them.
struct WebGpuVertexFormat {
  wgpu::VertexFormat format = wgpu::VertexFormat(0);
  int size = 0;
};

// Returns the WebGPU format of a vertex attribute. The format is undefined
// (zero) for a 3-channel 8 or 16-bit value, as WebGPU has no 3-channel vertex
// formats narrower than 32 bits, but the size is still the value's.
WebGpuVertexFormat GetWebGpuVertexFormat(ShaderValue value);

//==============================================================================
// Bindings
//==============================================================================

// The highest binding index the backend takes. WebGPU numbers a bind group's
// bindings below 1000, and a texture binding takes two of them.
inline constexpr int kMaxWebGpuBindingIndex = 499;

// What a WGSL binding holds, which decides its number.
enum class WgslBindingKind {
  kResource,  // A texture, constants, or a storage buffer.
  kSampler,   // The sampler of a texture binding.
};

// Returns the WGSL @binding number of a gb_render binding index: 2 * index for
// a resource, and 2 * index + 1 for a texture's sampler, as gb_embed_shader
// numbers them in a web build. A WGSL shader written by hand numbers its
// bindings the same way.
inline constexpr int GetWgslBinding(int index, WgslBindingKind kind) {
  return 2 * index + (kind == WgslBindingKind::kSampler ? 1 : 0);
}

//==============================================================================
// Scissors
//==============================================================================

// A scissor rectangle as WebGPU takes it, in pixels.
struct WebGpuScissor {
  bool operator==(const WebGpuScissor&) const = default;

  uint32_t x = 0;
  uint32_t y = 0;
  uint32_t width = 0;
  uint32_t height = 0;
};

// Returns `rect` clipped to a frame of `frame` size, or the whole frame if
// `rect` is unset. WebGPU fails a scissor outside the frame, where Vulkan clips
// it.
WebGpuScissor GetWebGpuScissor(const std::optional<DrawCommand::Rect>& rect,
                               FrameDimensions frame);

}  // namespace gb

#endif  // GB_RENDER_WEBGPU_WEBGPU_FORMAT_H_
