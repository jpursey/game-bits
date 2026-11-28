// Copyright (c) 2026 John Pursey
//
// Use of this source code is governed by an MIT-style License that can be found
// in the LICENSE file or at https://opensource.org/licenses/MIT.

#include "gb/render/webgpu/webgpu_render_buffer.h"

#include <algorithm>
#include <cstring>

#include "absl/log/log.h"
#include "absl/memory/memory.h"
#include "gb/render/webgpu/webgpu_format.h"

namespace gb {

std::unique_ptr<WebGpuRenderBuffer> WebGpuRenderBuffer::Create(
    WebGpuBackend* backend, wgpu::BufferUsage usage, DataVolatility volatility,
    int value_size, int capacity) {
  const int64_t gpu_bytes =
      std::max(AlignUp(int64_t{value_size} * capacity, kWebGpuWriteAlignment),
               kWebGpuWriteAlignment);
  // WebGPU makes an invalid buffer, rather than none, for a size beyond its
  // limits, so the size is checked here.
  const wgpu::Limits& limits = backend->GetLimits();
  int64_t max_bytes = static_cast<int64_t>(limits.maxBufferSize);
  if (usage & wgpu::BufferUsage::Storage) {
    max_bytes = std::min(
        max_bytes, static_cast<int64_t>(limits.maxStorageBufferBindingSize));
  }
  if (gpu_bytes > max_bytes) {
    LOG(ERROR) << "A buffer of " << gpu_bytes
               << " bytes is beyond the WebGPU device's limit of " << max_bytes;
    return nullptr;
  }

  wgpu::BufferDescriptor descriptor;
  descriptor.usage = usage | wgpu::BufferUsage::CopyDst;
  descriptor.size = static_cast<uint64_t>(gpu_bytes);
  wgpu::Buffer buffer = backend->GetDevice().CreateBuffer(&descriptor);
  if (buffer == nullptr) {
    LOG(ERROR) << "Failed to create a WebGPU buffer of " << gpu_bytes
               << " bytes";
    return nullptr;
  }
  return absl::WrapUnique(new WebGpuRenderBuffer(
      backend, volatility, value_size, capacity, std::move(buffer), gpu_bytes));
}

WebGpuRenderBuffer::WebGpuRenderBuffer(WebGpuBackend* backend,
                                       DataVolatility volatility,
                                       int value_size, int capacity,
                                       wgpu::Buffer buffer, int64_t gpu_bytes)
    : RenderBuffer(volatility, value_size, capacity),
      WebGpuPendingWrite(backend),
      buffer_(std::move(buffer)),
      gpu_bytes_(gpu_bytes),
      data_(gpu_bytes) {
  GetBackend()->AddAllocatedBytes(gpu_bytes_);
}

WebGpuRenderBuffer::~WebGpuRenderBuffer() {
  // A draw in the frame may read the buffer, so it gets its last changes, and
  // lasts until the frame is submitted.
  WritePending(GetBackend()->GetQueue(), {});
  GetBackend()->DestroyAfterFrame(std::move(buffer_), gpu_bytes_);
}

bool WebGpuRenderBuffer::DoClear(int offset, int size) {
  const int64_t begin = int64_t{offset} * GetValueSize();
  const int64_t end = begin + int64_t{size} * GetValueSize();
  std::memset(data_.data() + begin, 0, end - begin);
  MarkPending(begin, end);
  return true;
}

bool WebGpuRenderBuffer::DoSet(int offset, const void* data, int size) {
  const int64_t begin = int64_t{offset} * GetValueSize();
  const int64_t end = begin + int64_t{size} * GetValueSize();
  std::memcpy(data_.data() + begin, data, end - begin);
  MarkPending(begin, end);
  return true;
}

bool WebGpuRenderBuffer::DoGet(int offset, void* data, int size) const {
  std::memcpy(data, data_.data() + int64_t{offset} * GetValueSize(),
              int64_t{size} * GetValueSize());
  return true;
}

void* WebGpuRenderBuffer::DoEditBegin() { return data_.data(); }

void WebGpuRenderBuffer::OnEditEnd(bool modified) {
  if (modified) {
    MarkPending(0, int64_t{GetCapacity()} * GetValueSize());
  }
}

void WebGpuRenderBuffer::MarkPending(int64_t begin, int64_t end) {
  if (begin >= end) {
    return;
  }
  const bool first = pending_.Add(begin, end);
  if (GetVolatility() == DataVolatility::kStaticWrite) {
    pending_.Write(GetBackend()->GetQueue(), buffer_, 0, data_.data());
  } else if (first) {
    MarkPendingWrite();
  }
}

void WebGpuRenderBuffer::WritePending(const wgpu::Queue& queue,
                                      const wgpu::CommandEncoder&) {
  pending_.Write(queue, buffer_, 0, data_.data());
}

}  // namespace gb
