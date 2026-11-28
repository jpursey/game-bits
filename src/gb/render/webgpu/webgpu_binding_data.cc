// Copyright (c) 2026 John Pursey
//
// Use of this source code is governed by an MIT-style License that can be found
// in the LICENSE file or at https://opensource.org/licenses/MIT.

#include "gb/render/webgpu/webgpu_binding_data.h"

#include <algorithm>
#include <cstring>
#include <utility>

#include "absl/log/log.h"
#include "absl/memory/memory.h"
#include "absl/synchronization/mutex.h"
#include "gb/render/webgpu/webgpu_format.h"

namespace gb {

namespace {

wgpu::ShaderStage GetShaderStages(ShaderTypes types) {
  wgpu::ShaderStage stages = wgpu::ShaderStage::None;
  if (types.IsSet(ShaderType::kVertex)) {
    stages |= wgpu::ShaderStage::Vertex;
  }
  if (types.IsSet(ShaderType::kFragment)) {
    stages |= wgpu::ShaderStage::Fragment;
  }
  return stages;
}

}  // namespace

//==============================================================================
// WebGpuBindingDataFactory
//==============================================================================

std::shared_ptr<WebGpuBindingDataFactory> WebGpuBindingDataFactory::Create(
    WebGpuBackend* backend, BindingSet set,
    absl::Span<const gb::Binding> bindings) {
  const int64_t offset_alignment =
      backend->GetLimits().minUniformBufferOffsetAlignment;
  std::vector<Binding> set_bindings;
  int64_t slot_size = 0;
  std::vector<wgpu::BindGroupLayoutEntry> entries;
  for (const gb::Binding& binding : bindings) {
    if (binding.set != set) {
      continue;
    }
    if (binding.binding_type != BindingType::kConstants) {
      LOG(ERROR) << "The WebGPU backend doesn't support binding type "
                 << static_cast<int>(binding.binding_type) << " yet";
      return nullptr;
    }
    if (binding.index > kMaxWebGpuBindingIndex) {
      LOG(ERROR) << "Binding index " << binding.index
                 << " is beyond the WebGPU backend's limit of "
                 << kMaxWebGpuBindingIndex;
      return nullptr;
    }
    const int64_t max_size =
        static_cast<int64_t>(backend->GetLimits().maxUniformBufferBindingSize);
    if (binding.data_type->GetSize() > max_size) {
      LOG(ERROR) << "Constants of " << binding.data_type->GetSize()
                 << " bytes are beyond the WebGPU device's limit of "
                 << max_size;
      return nullptr;
    }
    if (binding.index >= static_cast<int>(set_bindings.size())) {
      set_bindings.resize(binding.index + 1);
    }
    Binding& set_binding = set_bindings[binding.index];
    set_binding.binding_type = binding.binding_type;
    set_binding.data_type = binding.data_type;

    // A uniform binding is bound in whole 16-byte rows, as WGSL lays it out.
    set_binding.offset = AlignUp(slot_size, offset_alignment);
    set_binding.size = AlignUp(binding.data_type->GetSize(), 16);
    slot_size = set_binding.offset + set_binding.size;

    wgpu::BindGroupLayoutEntry& entry = entries.emplace_back();
    entry.binding = static_cast<uint32_t>(
        GetWgslBinding(binding.index, WgslBindingKind::kResource));

    // A view's bindings are made once for every pipeline that uses the
    // binding layout, whose shaders may read them in either stage.
    entry.visibility =
        set == BindingSet::kView
            ? wgpu::ShaderStage::Vertex | wgpu::ShaderStage::Fragment
            : GetShaderStages(binding.shader_types);
    entry.buffer.type = wgpu::BufferBindingType::Uniform;
    entry.buffer.minBindingSize = static_cast<uint64_t>(set_binding.size);
  }

  wgpu::BindGroupLayoutDescriptor descriptor;
  descriptor.entryCount = entries.size();
  descriptor.entries = entries.data();
  wgpu::BindGroupLayout layout =
      backend->GetDevice().CreateBindGroupLayout(&descriptor);
  return std::shared_ptr<WebGpuBindingDataFactory>(new WebGpuBindingDataFactory(
      backend, set, std::move(set_bindings),
      AlignUp(slot_size, offset_alignment), std::move(layout)));
}

WebGpuBindingDataFactory::WebGpuBindingDataFactory(
    WebGpuBackend* backend, BindingSet set, std::vector<Binding> bindings,
    int64_t slot_size, wgpu::BindGroupLayout layout)
    : backend_(backend),
      set_(set),
      bindings_(std::move(bindings)),
      slot_size_(slot_size),
      slots_per_buffer_(
          slot_size == 0
              ? 0
              : static_cast<int>(std::max<int64_t>(
                    1, backend->GetLimits().maxUniformBufferBindingSize /
                           slot_size))),
      layout_(std::move(layout)) {}

WebGpuBindingDataFactory::~WebGpuBindingDataFactory() {
  // A draw in the frame may still read a buffer.
  const int64_t buffer_size = slot_size_ * slots_per_buffer_;
  for (wgpu::Buffer& buffer : buffers_) {
    backend_->DestroyAfterFrame(std::move(buffer), buffer_size);
  }
}

std::unique_ptr<WebGpuBindingData> WebGpuBindingDataFactory::NewBindingData(
    RenderPipeline* pipeline) {
  std::optional<Slot> slot;
  if (slot_size_ > 0) {
    slot = AllocateSlot();
  }
  std::vector<wgpu::BindGroupEntry> entries;
  const int binding_count = static_cast<int>(bindings_.size());
  for (int index = 0; index < binding_count; ++index) {
    const Binding& binding = bindings_[index];
    if (binding.binding_type != BindingType::kConstants) {
      continue;
    }
    wgpu::BindGroupEntry& entry = entries.emplace_back();
    entry.binding = static_cast<uint32_t>(
        GetWgslBinding(index, WgslBindingKind::kResource));
    entry.buffer = slot->buffer;
    entry.offset = static_cast<uint64_t>(slot->offset + binding.offset);
    entry.size = static_cast<uint64_t>(binding.size);
  }

  wgpu::BindGroupDescriptor descriptor;
  descriptor.layout = layout_;
  descriptor.entryCount = entries.size();
  descriptor.entries = entries.data();
  return absl::WrapUnique(new WebGpuBindingData(
      backend_, pipeline, shared_from_this(), std::move(slot),
      backend_->GetDevice().CreateBindGroup(&descriptor)));
}

WebGpuBindingDataFactory::Slot WebGpuBindingDataFactory::AllocateSlot() {
  absl::MutexLock lock(&mutex_);
  if (free_slots_.empty()) {
    const int64_t buffer_size = slot_size_ * slots_per_buffer_;
    wgpu::BufferDescriptor descriptor;
    descriptor.usage = wgpu::BufferUsage::Uniform | wgpu::BufferUsage::CopyDst;
    descriptor.size = static_cast<uint64_t>(buffer_size);
    wgpu::Buffer buffer = backend_->GetDevice().CreateBuffer(&descriptor);
    backend_->AddAllocatedBytes(buffer_size);

    // Slots are taken from the back, so the first is used first.
    for (int i = slots_per_buffer_ - 1; i >= 0; --i) {
      free_slots_.push_back({buffer, i * slot_size_});
    }
    buffers_.push_back(std::move(buffer));
  }
  Slot slot = std::move(free_slots_.back());
  free_slots_.pop_back();
  return slot;
}

void WebGpuBindingDataFactory::FreeSlot(Slot slot) {
  absl::MutexLock lock(&mutex_);
  free_slots_.push_back(std::move(slot));
}

//==============================================================================
// WebGpuBindingData
//==============================================================================

WebGpuBindingData::WebGpuBindingData(
    WebGpuBackend* backend, RenderPipeline* pipeline,
    std::shared_ptr<WebGpuBindingDataFactory> factory,
    std::optional<WebGpuBindingDataFactory::Slot> slot,
    wgpu::BindGroup bind_group)
    : BindingData(pipeline, factory->GetSet()),
      WebGpuPendingWrite(backend),
      factory_(std::move(factory)),
      slot_(std::move(slot)),
      bind_group_(std::move(bind_group)),
      data_(factory_->GetSlotSize()) {}

WebGpuBindingData::~WebGpuBindingData() {
  if (!slot_.has_value()) {
    return;
  }

  // A draw in the frame may read the slot, so it gets its last changes, and
  // isn't reused until the frame is submitted.
  WritePending(GetBackend()->GetQueue(), {});
  GetBackend()->ReleaseAfterFrame(
      [factory = factory_, slot = *slot_]() mutable {
        factory->FreeSlot(std::move(slot));
      });
}

const WebGpuBindingDataFactory::Binding* WebGpuBindingData::FindBinding(
    int index) const {
  const absl::Span<const WebGpuBindingDataFactory::Binding> bindings =
      factory_->GetBindings();
  if (index < 0 || index >= static_cast<int>(bindings.size())) {
    return nullptr;
  }
  return &bindings[index];
}

bool WebGpuBindingData::Validate(int index, TypeKey* type) const {
  const WebGpuBindingDataFactory::Binding* binding = FindBinding(index);
  if (binding == nullptr) {
    return false;
  }
  switch (binding->binding_type) {
    case BindingType::kNone:
      return false;
    case BindingType::kConstants:
      return binding->data_type->GetType() == type;
    case BindingType::kTexture:
      return type == TypeKey::Get<Texture*>();
    case BindingType::kTextureArray:
      return type == TypeKey::Get<TextureArray*>();
    case BindingType::kVolumeTexture:
      return type == TypeKey::Get<VolumeTexture*>();
    case BindingType::kStorageBuffer:
      return type == TypeKey::Get<StorageBuffer*>();
  }
  return false;
}

bool WebGpuBindingData::ValidateDataType(int index,
                                         const RenderDataType* type) const {
  const WebGpuBindingDataFactory::Binding* binding = FindBinding(index);
  return binding != nullptr &&
         binding->binding_type == BindingType::kStorageBuffer &&
         binding->data_type->GetType() == type->GetType();
}

void WebGpuBindingData::DoSet(int index, const void* value) {
  // Only constants bindings can be made so far.
  const WebGpuBindingDataFactory::Binding& binding =
      factory_->GetBindings()[index];
  if (binding.binding_type != BindingType::kConstants) {
    return;
  }
  const int64_t size = binding.data_type->GetSize();
  std::memcpy(data_.data() + binding.offset, value, size);
  if (pending_.Add(binding.offset, binding.offset + size)) {
    MarkPendingWrite();
  }
}

void WebGpuBindingData::DoGet(int index, void* value) const {
  const WebGpuBindingDataFactory::Binding& binding =
      factory_->GetBindings()[index];
  if (binding.binding_type != BindingType::kConstants) {
    return;
  }
  std::memcpy(value, data_.data() + binding.offset,
              binding.data_type->GetSize());
}

void WebGpuBindingData::DoGetDependencies(ResourceDependencyList*) const {}

void WebGpuBindingData::WritePending(const wgpu::Queue& queue,
                                     const wgpu::CommandEncoder&) {
  // Each binding is sized to whole 16-byte rows, so whole words are always
  // within the slot.
  pending_.Write(queue, slot_->buffer, slot_->offset, data_.data());
}

}  // namespace gb
