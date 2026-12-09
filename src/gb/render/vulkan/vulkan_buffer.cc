// Copyright (c) 2020 John Pursey
//
// Use of this source code is governed by an MIT-style License that can be found
// in the LICENSE file or at https://opensource.org/licenses/MIT.

#include "gb/render/vulkan/vulkan_buffer.h"

#include "absl/memory/memory.h"
#include "gb/render/vulkan/vulkan_backend.h"

namespace gb {

namespace {

// Returns how VulkanMemoryAllocator is asked for memory for `memory_use`.
VmaAllocationCreateInfo GetAllocationCreateInfo(VulkanMemoryUse memory_use) {
  VmaAllocationCreateInfo alloc_info = {};
  alloc_info.usage = VMA_MEMORY_USAGE_AUTO;
  switch (memory_use) {
    case VulkanMemoryUse::kDevice:
      break;
    case VulkanMemoryUse::kHost:
      // kHost and kHostWrite memory is never flushed, so it must be coherent.
      alloc_info.flags = VMA_ALLOCATION_CREATE_HOST_ACCESS_RANDOM_BIT;
      alloc_info.requiredFlags = VK_MEMORY_PROPERTY_HOST_COHERENT_BIT;
      break;
    case VulkanMemoryUse::kHostWrite:
      alloc_info.flags = VMA_ALLOCATION_CREATE_HOST_ACCESS_SEQUENTIAL_WRITE_BIT;
      alloc_info.requiredFlags = VK_MEMORY_PROPERTY_HOST_COHERENT_BIT;
      break;
    case VulkanMemoryUse::kHostToDevice:
      alloc_info.flags = VMA_ALLOCATION_CREATE_HOST_ACCESS_SEQUENTIAL_WRITE_BIT;
      break;
    case VulkanMemoryUse::kDeviceToHost:
      alloc_info.flags = VMA_ALLOCATION_CREATE_HOST_ACCESS_RANDOM_BIT;
      break;
  }
  return alloc_info;
}

}  // namespace

std::unique_ptr<VulkanBuffer> VulkanBuffer::Create(
    VulkanBackend* backend, const vk::BufferCreateInfo& create_info,
    VulkanMemoryUse memory_use) {
  auto buffer = absl::WrapUnique(new VulkanBuffer);
  if (!buffer->Init(backend, create_info, memory_use)) {
    return nullptr;
  }
  return buffer;
}

std::unique_ptr<VulkanBuffer> VulkanBuffer::Create(VulkanBackend* backend,
                                                   vk::BufferUsageFlags usage,
                                                   vk::DeviceSize size,
                                                   VulkanMemoryUse memory_use) {
  return Create(backend, vk::BufferCreateInfo({}, size, usage), memory_use);
}

VulkanBuffer::VulkanBuffer() {}

VulkanBuffer::~VulkanBuffer() {
  if (data_ != nullptr) {
    vmaUnmapMemory(backend_->GetAllocator(), allocation_);
  }
  auto* gc = backend_->GetGarbageCollector();
  gc->Dispose(buffer_, allocation_);
}

bool VulkanBuffer::Init(VulkanBackend* backend,
                        const vk::BufferCreateInfo& create_info,
                        VulkanMemoryUse memory_use) {
  backend_ = backend;
  memory_use_ = memory_use;

  const VmaAllocationCreateInfo alloc_info =
      GetAllocationCreateInfo(memory_use);
  VkBuffer buffer = VK_NULL_HANDLE;
  VmaAllocationInfo allocation_info = {};
  if (vmaCreateBuffer(backend_->GetAllocator(),
                      &(VkBufferCreateInfo&)create_info, &alloc_info, &buffer,
                      &allocation_, &allocation_info) != VK_SUCCESS) {
    return false;
  }
  size_ = create_info.size;
  buffer_ = buffer;

  if (memory_use == VulkanMemoryUse::kHost ||
      memory_use == VulkanMemoryUse::kHostWrite) {
    if (vmaMapMemory(backend_->GetAllocator(), allocation_, &data_) !=
        VK_SUCCESS) {
      return false;
    }
  }
  return true;
}

bool VulkanBuffer::MapData() {
  if (memory_use_ == VulkanMemoryUse::kDevice) {
    return false;
  }
  if (data_ == nullptr && vmaMapMemory(backend_->GetAllocator(), allocation_,
                                       &data_) != VK_SUCCESS) {
    return false;
  }
  if (memory_use_ == VulkanMemoryUse::kDeviceToHost &&
      vmaInvalidateAllocation(backend_->GetAllocator(), allocation_, 0,
                              VK_WHOLE_SIZE) != VK_SUCCESS) {
    vmaUnmapMemory(backend_->GetAllocator(), allocation_);
    data_ = nullptr;
    return false;
  }
  return true;
}

void VulkanBuffer::UnmapData() {
  if (data_ == nullptr || memory_use_ == VulkanMemoryUse::kHost ||
      memory_use_ == VulkanMemoryUse::kHostWrite) {
    return;
  }
  if (memory_use_ == VulkanMemoryUse::kHostToDevice) {
    vmaFlushAllocation(backend_->GetAllocator(), allocation_, 0, VK_WHOLE_SIZE);
  }
  vmaUnmapMemory(backend_->GetAllocator(), allocation_);
  data_ = nullptr;
}

}  // namespace gb
