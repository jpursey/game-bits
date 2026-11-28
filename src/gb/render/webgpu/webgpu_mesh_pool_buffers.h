// Copyright (c) 2026 John Pursey
//
// Use of this source code is governed by an MIT-style License that can be found
// in the LICENSE file or at https://opensource.org/licenses/MIT.

#ifndef GB_RENDER_WEBGPU_WEBGPU_MESH_POOL_BUFFERS_H_
#define GB_RENDER_WEBGPU_WEBGPU_MESH_POOL_BUFFERS_H_

#include <cstdint>
#include <memory>
#include <vector>

#include "absl/base/thread_annotations.h"
#include "absl/synchronization/mutex.h"
#include "gb/render/mesh_pool_buffers.h"
#include "gb/render/render_types.h"
#include "gb/render/webgpu/webgpu_format.h"
#include "webgpu/webgpu_cpp.h"

namespace gb {

// WebGpuMeshPoolBuffers and WebGpuBackend refer to each other.
class WebGpuBackend;

// WebGPU implementation of MeshPoolBuffers.
//
// The vertices and indices are in GPU buffers. A write is copied as it is made,
// and written to the GPU as the next frame ends, when the backend calls
// WritePending(). Growth is applied then too: larger buffers are made, and the
// old contents copied into them on the GPU, before the frame's writes.
//
// The indices are also kept on the CPU, for the bytes around a write that isn't
// 4-byte aligned (a 16-bit index), as WebGPU writes buffers in whole 4-byte
// words. A vertex is a whole number of words, so vertices need no copy.
//
// The MeshPoolBuffers functions are thread-safe. The others, and destruction,
// are only on the browser's main thread, as the backend's other resources are.
class WebGpuMeshPoolBuffers final : public MeshPoolBuffers {
 public:
  // The buffers a draw reads. A pool that grows replaces them as the frame
  // ends, before its draws are encoded, so a draw holds these rather than the
  // buffers themselves.
  struct Buffers {
    wgpu::Buffer vertices;
    wgpu::Buffer indices;
  };

  //----------------------------------------------------------------------------
  // Construction / Destruction
  //----------------------------------------------------------------------------

  // Returns null, having logged why, if the buffers can't be created.
  // `backend` must outlive this.
  static std::unique_ptr<WebGpuMeshPoolBuffers> Create(WebGpuBackend* backend,
                                                       int vertex_size,
                                                       IndexType index_type,
                                                       int vertex_capacity,
                                                       int index_capacity);

  ~WebGpuMeshPoolBuffers() override;

  //----------------------------------------------------------------------------
  // Rendering
  //----------------------------------------------------------------------------

  // The buffers to draw from, as they are when the frame's draws are encoded.
  std::shared_ptr<const Buffers> GetBuffers() const { return buffers_; }

  wgpu::IndexFormat GetIndexFormat() const { return index_format_; }

  // Applies any growth, then writes what was written since the last call.
  void WritePending(const wgpu::Queue& queue);

  //----------------------------------------------------------------------------
  // MeshPoolBuffers overrides
  //----------------------------------------------------------------------------

  bool WriteMesh(int vertex_offset, const void* vertices, int vertex_count,
                 int index_offset, const void* indices,
                 int index_count) override;
  bool Grow(int vertex_capacity, int index_capacity) override;
  uint64_t GetReuseTicket() const override;
  bool CanReuse(uint64_t ticket) const override;

 private:
  // Vertices waiting to be written, from byte `offset`.
  struct VertexWrite {
    int64_t offset;
    std::vector<uint8_t> bytes;
  };

  // Bytes [begin, end) of the indices, waiting to be written from the CPU
  // copy. Writes are kept apart, so two far apart don't write all between.
  struct IndexWrite {
    int64_t begin;
    int64_t end;
  };

  WebGpuMeshPoolBuffers(WebGpuBackend* backend, int vertex_size,
                        IndexType index_type, int vertex_capacity,
                        int index_capacity);

  // The bytes of buffers holding the capacities, in whole words.
  int64_t GetVertexBytes(int vertex_capacity) const;
  int64_t GetIndexBytes(int index_capacity) const;

  // Creates a buffer of `size` bytes, for `usage`.
  wgpu::Buffer CreateBuffer(wgpu::BufferUsage usage, int64_t size) const;

  // Makes larger buffers if Grow() asked for them, copying the contents.
  void ApplyGrowth(const wgpu::Queue& queue)
      ABSL_EXCLUSIVE_LOCKS_REQUIRED(mutex_);

  WebGpuBackend* const backend_;
  const int vertex_size_;
  const int index_size_;
  const wgpu::IndexFormat index_format_;

  // Only the main thread uses these, as the frame ends. Draws share the
  // buffers, so a pool destroyed in a frame can still be drawn in it.
  std::shared_ptr<Buffers> buffers_;
  int64_t vertex_bytes_ = 0;
  int64_t index_bytes_ = 0;

  absl::Mutex mutex_;
  int vertex_capacity_ ABSL_GUARDED_BY(mutex_);
  int index_capacity_ ABSL_GUARDED_BY(mutex_);
  std::vector<uint8_t> index_data_ ABSL_GUARDED_BY(mutex_);
  std::vector<VertexWrite> vertex_writes_ ABSL_GUARDED_BY(mutex_);
  std::vector<IndexWrite> index_writes_ ABSL_GUARDED_BY(mutex_);
};

}  // namespace gb

#endif  // GB_RENDER_WEBGPU_WEBGPU_MESH_POOL_BUFFERS_H_
