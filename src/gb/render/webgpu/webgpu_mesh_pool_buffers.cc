// Copyright (c) 2026 John Pursey
//
// Use of this source code is governed by an MIT-style License that can be found
// in the LICENSE file or at https://opensource.org/licenses/MIT.

#include "gb/render/webgpu/webgpu_mesh_pool_buffers.h"

#include <algorithm>
#include <cstring>
#include <utility>

#include "absl/log/log.h"
#include "absl/memory/memory.h"
#include "gb/render/webgpu/webgpu_backend.h"

namespace gb {

namespace {

// The bytes of a buffer of `count` values of `size` bytes, in whole words.
int64_t GetBufferBytes(int count, int size) {
  return std::max(AlignUp(int64_t{count} * size, kWebGpuWriteAlignment),
                  kWebGpuWriteAlignment);
}

// Returns true if buffers of the sizes are within `backend`'s device's limits,
// logging why not if they aren't. WebGPU makes an invalid buffer, rather than
// none, for a size beyond its limits, so the sizes are checked first.
bool ValidateBufferBytes(const WebGpuBackend* backend, int64_t vertex_bytes,
                         int64_t index_bytes) {
  const int64_t max_bytes =
      static_cast<int64_t>(backend->GetLimits().maxBufferSize);
  if (vertex_bytes > max_bytes || index_bytes > max_bytes) {
    LOG(ERROR) << "A mesh pool of " << vertex_bytes << " bytes of vertices and "
               << index_bytes
               << " bytes of indices is beyond the WebGPU device's limit of "
               << max_bytes << " bytes a buffer";
    return false;
  }
  return true;
}

}  // namespace

std::unique_ptr<WebGpuMeshPoolBuffers> WebGpuMeshPoolBuffers::Create(
    WebGpuBackend* backend, int vertex_size, IndexType index_type,
    int vertex_capacity, int index_capacity) {
  if (vertex_size % kWebGpuWriteAlignment != 0) {
    LOG(ERROR) << "A mesh pool's vertices are " << vertex_size
               << " bytes, but WebGPU needs a multiple of "
               << kWebGpuWriteAlignment;
    return nullptr;
  }
  if (!ValidateBufferBytes(
          backend, GetBufferBytes(vertex_capacity, vertex_size),
          GetBufferBytes(index_capacity, GetIndexSize(index_type)))) {
    return nullptr;
  }
  return absl::WrapUnique(new WebGpuMeshPoolBuffers(
      backend, vertex_size, index_type, vertex_capacity, index_capacity));
}

WebGpuMeshPoolBuffers::WebGpuMeshPoolBuffers(WebGpuBackend* backend,
                                             int vertex_size,
                                             IndexType index_type,
                                             int vertex_capacity,
                                             int index_capacity)
    : backend_(backend),
      vertex_size_(vertex_size),
      index_size_(GetIndexSize(index_type)),
      index_format_(index_type == IndexType::kUint16
                        ? wgpu::IndexFormat::Uint16
                        : wgpu::IndexFormat::Uint32),
      buffers_(std::make_shared<Buffers>()),
      vertex_bytes_(GetVertexBytes(vertex_capacity)),
      index_bytes_(GetIndexBytes(index_capacity)),
      vertex_capacity_(vertex_capacity),
      index_capacity_(index_capacity),
      index_data_(index_bytes_) {
  buffers_->vertices = CreateBuffer(wgpu::BufferUsage::Vertex, vertex_bytes_);
  buffers_->indices = CreateBuffer(wgpu::BufferUsage::Index, index_bytes_);
  backend_->AddAllocatedBytes(vertex_bytes_ + index_bytes_);
  backend_->RegisterMeshPool(this);
}

WebGpuMeshPoolBuffers::~WebGpuMeshPoolBuffers() {
  backend_->UnregisterMeshPool(this);

  // A draw in the frame being built may still read the buffers, so they are
  // written now, as the frame would have, and destroyed after it.
  WritePending(backend_->GetQueue());
  backend_->DestroyAfterFrame(buffers_->vertices, vertex_bytes_);
  backend_->DestroyAfterFrame(buffers_->indices, index_bytes_);
}

int64_t WebGpuMeshPoolBuffers::GetVertexBytes(int vertex_capacity) const {
  return GetBufferBytes(vertex_capacity, vertex_size_);
}

int64_t WebGpuMeshPoolBuffers::GetIndexBytes(int index_capacity) const {
  return GetBufferBytes(index_capacity, index_size_);
}

wgpu::Buffer WebGpuMeshPoolBuffers::CreateBuffer(wgpu::BufferUsage usage,
                                                 int64_t size) const {
  // A buffer that grows is copied into its replacement on the GPU.
  wgpu::BufferDescriptor descriptor;
  descriptor.usage =
      usage | wgpu::BufferUsage::CopyDst | wgpu::BufferUsage::CopySrc;
  descriptor.size = static_cast<uint64_t>(size);
  return backend_->GetDevice().CreateBuffer(&descriptor);
}

bool WebGpuMeshPoolBuffers::WriteMesh(int vertex_offset, const void* vertices,
                                      int vertex_count, int index_offset,
                                      const void* indices, int index_count) {
  absl::MutexLock lock(&mutex_);
  if (vertex_offset < 0 || vertex_count < 0 ||
      vertex_offset > vertex_capacity_ - vertex_count || index_offset < 0 ||
      index_count < 0 || index_offset > index_capacity_ - index_count) {
    LOG(ERROR) << "A mesh pool write of " << vertex_count << " vertices at "
               << vertex_offset << " and " << index_count << " indices at "
               << index_offset << " is outside its capacity of "
               << vertex_capacity_ << " vertices and " << index_capacity_
               << " indices";
    return false;
  }
  if (vertex_count > 0) {
    const auto* begin = static_cast<const uint8_t*>(vertices);
    vertex_writes_.push_back(
        {.offset = int64_t{vertex_offset} * vertex_size_,
         .bytes = std::vector<uint8_t>(
             begin, begin + int64_t{vertex_count} * vertex_size_)});
  }
  if (index_count > 0) {
    const int64_t begin = int64_t{index_offset} * index_size_;
    const int64_t size = int64_t{index_count} * index_size_;
    std::memcpy(index_data_.data() + begin, indices, size);
    index_writes_.push_back({.begin = begin, .end = begin + size});
  }
  return true;
}

bool WebGpuMeshPoolBuffers::Grow(int vertex_capacity, int index_capacity) {
  if (!ValidateBufferBytes(backend_, GetVertexBytes(vertex_capacity),
                           GetIndexBytes(index_capacity))) {
    return false;
  }

  // The buffers are made as the frame ends, so this only takes the
  // capacities. The bigger capacities are kept.
  absl::MutexLock lock(&mutex_);
  vertex_capacity_ = std::max(vertex_capacity_, vertex_capacity);
  index_capacity_ = std::max(index_capacity_, index_capacity);
  const int64_t index_bytes = GetIndexBytes(index_capacity_);
  if (index_bytes > static_cast<int64_t>(index_data_.size())) {
    index_data_.resize(index_bytes);
  }
  return true;
}

uint64_t WebGpuMeshPoolBuffers::GetReuseTicket() const {
  return backend_->GetFramesEnded();
}

bool WebGpuMeshPoolBuffers::CanReuse(uint64_t ticket) const {
  // Writes are ordered after the frames submitted before them, so space freed
  // while a frame is built can be written once that frame has ended, which
  // also writes whatever was written to the space before it was freed.
  return backend_->GetFramesEnded() > ticket;
}

void WebGpuMeshPoolBuffers::WritePending(const wgpu::Queue& queue) {
  absl::MutexLock lock(&mutex_);
  ApplyGrowth(queue);
  for (const VertexWrite& write : vertex_writes_) {
    queue.WriteBuffer(buffers_->vertices, static_cast<uint64_t>(write.offset),
                      write.bytes.data(), write.bytes.size());
  }
  vertex_writes_.clear();

  // A 16-bit index may share its word with one around it, so the indices are
  // written in whole words from the CPU copy.
  for (const IndexWrite& write : index_writes_) {
    WebGpuPendingBytes bytes;
    bytes.Add(write.begin, write.end);
    bytes.Write(queue, buffers_->indices, 0, index_data_.data());
  }
  index_writes_.clear();
}

void WebGpuMeshPoolBuffers::ApplyGrowth(const wgpu::Queue& queue) {
  const int64_t vertex_bytes = GetVertexBytes(vertex_capacity_);
  const int64_t index_bytes = GetIndexBytes(index_capacity_);
  if (vertex_bytes <= vertex_bytes_ && index_bytes <= index_bytes_) {
    return;
  }

  // The copies are submitted before the writes that follow, which land in the
  // new buffers: the queue orders writes and submissions as they are made,
  // and the frame's own commands are submitted after its writes.
  wgpu::CommandEncoder encoder = backend_->GetDevice().CreateCommandEncoder();
  if (vertex_bytes > vertex_bytes_) {
    wgpu::Buffer vertices =
        CreateBuffer(wgpu::BufferUsage::Vertex, vertex_bytes);
    encoder.CopyBufferToBuffer(buffers_->vertices, 0, vertices, 0,
                               static_cast<uint64_t>(vertex_bytes_));
    backend_->DestroyAfterFrame(std::exchange(buffers_->vertices, vertices),
                                vertex_bytes_);
    backend_->AddAllocatedBytes(vertex_bytes);
    vertex_bytes_ = vertex_bytes;
  }
  if (index_bytes > index_bytes_) {
    wgpu::Buffer indices = CreateBuffer(wgpu::BufferUsage::Index, index_bytes);
    encoder.CopyBufferToBuffer(buffers_->indices, 0, indices, 0,
                               static_cast<uint64_t>(index_bytes_));
    backend_->DestroyAfterFrame(std::exchange(buffers_->indices, indices),
                                index_bytes_);
    backend_->AddAllocatedBytes(index_bytes);
    index_bytes_ = index_bytes;
  }
  wgpu::CommandBuffer commands = encoder.Finish();
  queue.Submit(1, &commands);
}

}  // namespace gb
