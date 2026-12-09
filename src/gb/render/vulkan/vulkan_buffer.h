// Copyright (c) 2020 John Pursey
//
// Use of this source code is governed by an MIT-style License that can be found
// in the LICENSE file or at https://opensource.org/licenses/MIT.

#ifndef GB_RENDER_VULKAN_VULKAN_BUFFER_H_
#define GB_RENDER_VULKAN_VULKAN_BUFFER_H_

#include <memory>

#include "gb/render/vulkan/vulkan_allocator.h"
#include "gb/render/vulkan/vulkan_types.h"

namespace gb {

// How a VulkanBuffer's memory is used by the CPU (the host) and the GPU (the
// device), which decides where it is allocated.
enum class VulkanMemoryUse {
  // Only the GPU uses the memory, and it is never mapped.
  kDevice,

  // The CPU reads and writes the memory, which is always mapped, and what it
  // writes is visible to the GPU at once.
  kHost,

  // As kHost, but the CPU only writes the memory, and never reads it.
  kHostWrite,

  // The CPU writes the memory between MapData() and UnmapData(), which makes
  // what it wrote visible to the GPU. The CPU doesn't read it.
  kHostToDevice,

  // The GPU writes the memory, and the CPU reads it after MapData(), which
  // makes what the GPU has written visible to the CPU, each time it is
  // called.
  kDeviceToHost,
};

// This class wraps a vk::Buffer and its associated memory allocation.
//
// This class is thread-compatible, except as noted.
class VulkanBuffer final {
 public:
  //----------------------------------------------------------------------------
  // Construction / Destruction
  //----------------------------------------------------------------------------

  // The Create functions are thread-safe.
  static std::unique_ptr<VulkanBuffer> Create(
      VulkanBackend* backend, const vk::BufferCreateInfo& create_info,
      VulkanMemoryUse memory_use = VulkanMemoryUse::kDevice);
  static std::unique_ptr<VulkanBuffer> Create(
      VulkanBackend* backend, vk::BufferUsageFlags usage, vk::DeviceSize size,
      VulkanMemoryUse memory_use = VulkanMemoryUse::kDevice);

  VulkanBuffer(const VulkanBuffer&) = delete;
  VulkanBuffer(VulkanBuffer&&) = delete;
  VulkanBuffer& operator=(const VulkanBuffer&) = delete;
  VulkanBuffer& operator=(VulkanBuffer&&) = delete;
  ~VulkanBuffer();

  //----------------------------------------------------------------------------
  // Properties
  //----------------------------------------------------------------------------

  // These functions are thread-safe.
  vk::Buffer Get() const { return buffer_; }
  vk::DeviceSize GetSize() const { return size_; }

  //----------------------------------------------------------------------------
  // Data access
  //----------------------------------------------------------------------------

  // Returns a pointer to the CPU accessible data for the buffer.
  //
  // When and if this is available depends on the buffer's memory use:
  //  - kDevice: This always returns null.
  //  - kHost and kHostWrite: This always returns a pointer to the memory.
  //  - kHostToDevice and kDeviceToHost: This returns a pointer iff it is mapped
  //    (see MapData/UnmapData).
  void* GetData() { return data_; }
  const void* GetData() const { return data_; }

  // Maps the data so it is accessible to the CPU.
  //
  // If mapping fails, or it is not allowed (the memory use is kDevice), this
  // will return false and GetData() will continue to return null. If the
  // memory is already mapped, this succeeds, and for kDeviceToHost memory,
  // still makes what the GPU has written since visible.
  bool MapData();

  // Unmaps the data so it is no longer visible to the CPU.
  //
  // This does nothing if the memory use is kHost or kHostWrite, or if the data
  // is already unmapped.
  void UnmapData();

 private:
  VulkanBuffer();

  bool Init(VulkanBackend* backend, const vk::BufferCreateInfo& create_info,
            VulkanMemoryUse memory_use);

  VulkanBackend* backend_ = nullptr;
  VulkanMemoryUse memory_use_ = VulkanMemoryUse::kDevice;
  vk::Buffer buffer_;
  VmaAllocation allocation_ = VK_NULL_HANDLE;
  vk::DeviceSize size_ = 0;
  void* data_ = nullptr;
};

}  // namespace gb

#endif  // GB_RENDER_VULKAN_VULKAN_BUFFER_H_
