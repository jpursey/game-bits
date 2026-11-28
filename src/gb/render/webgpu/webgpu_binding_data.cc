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
#include "gb/render/storage_buffer.h"
#include "gb/render/texture.h"
#include "gb/render/texture_array.h"
#include "gb/render/volume_texture.h"
#include "gb/render/webgpu/webgpu_format.h"
#include "gb/render/webgpu/webgpu_render_buffer.h"
#include "gb/render/webgpu/webgpu_texture.h"
#include "gb/render/webgpu/webgpu_texture_array.h"
#include "gb/render/webgpu/webgpu_volume_texture.h"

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
  const wgpu::Limits& limits = backend->GetLimits();
  const int64_t offset_alignment = limits.minUniformBufferOffsetAlignment;
  const int64_t max_constants_size = limits.maxUniformBufferBindingSize;
  std::vector<Binding> set_bindings;
  int64_t slot_size = 0;
  std::vector<wgpu::BindGroupLayoutEntry> entries;
  for (const gb::Binding& binding : bindings) {
    if (binding.set != set) {
      continue;
    }
    if (binding.index > kMaxWebGpuBindingIndex) {
      LOG(ERROR) << "Binding index " << binding.index
                 << " is beyond the WebGPU backend's limit of "
                 << kMaxWebGpuBindingIndex;
      return nullptr;
    }
    if (binding.binding_type == BindingType::kNone) {
      continue;
    }
    if (binding.index >= static_cast<int>(set_bindings.size())) {
      set_bindings.resize(binding.index + 1);
    }
    Binding& set_binding = set_bindings[binding.index];
    set_binding.binding_type = binding.binding_type;
    set_binding.data_type = binding.data_type;

    // A view's bindings are made once for every pipeline that uses the
    // binding layout, whose shaders may read them in either stage.
    const wgpu::ShaderStage visibility =
        set == BindingSet::kView
            ? wgpu::ShaderStage::Vertex | wgpu::ShaderStage::Fragment
            : GetShaderStages(binding.shader_types);
    wgpu::BindGroupLayoutEntry& entry = entries.emplace_back();
    entry.binding = static_cast<uint32_t>(
        GetWgslBinding(binding.index, WgslBindingKind::kResource));
    entry.visibility = visibility;
    wgpu::TextureViewDimension view_dimension =
        wgpu::TextureViewDimension::Undefined;
    switch (binding.binding_type) {
      case BindingType::kNone:
        break;
      case BindingType::kConstants: {
        if (binding.data_type->GetSize() > max_constants_size) {
          LOG(ERROR) << "Constants of " << binding.data_type->GetSize()
                     << " bytes are beyond the WebGPU device's limit of "
                     << max_constants_size;
          return nullptr;
        }

        // A uniform binding is bound in whole 16-byte rows, as WGSL lays it
        // out.
        set_binding.offset = AlignUp(slot_size, offset_alignment);
        set_binding.size = AlignUp(binding.data_type->GetSize(), 16);
        slot_size = set_binding.offset + set_binding.size;
        entry.buffer.type = wgpu::BufferBindingType::Uniform;
        entry.buffer.minBindingSize = static_cast<uint64_t>(set_binding.size);
      } break;
      case BindingType::kStorageBuffer:
        entry.buffer.type = wgpu::BufferBindingType::ReadOnlyStorage;
        break;
      case BindingType::kTexture:
        view_dimension = wgpu::TextureViewDimension::e2D;
        break;
      case BindingType::kTextureArray:
        view_dimension = wgpu::TextureViewDimension::e2DArray;
        break;
      case BindingType::kVolumeTexture:
        view_dimension = wgpu::TextureViewDimension::e3D;
        break;
    }
    if (view_dimension != wgpu::TextureViewDimension::Undefined) {
      entry.texture.sampleType = wgpu::TextureSampleType::Float;
      entry.texture.viewDimension = view_dimension;
      wgpu::BindGroupLayoutEntry& sampler = entries.emplace_back();
      sampler.binding = static_cast<uint32_t>(
          GetWgslBinding(binding.index, WgslBindingKind::kSampler));
      sampler.visibility = visibility;
      sampler.sampler.type = wgpu::SamplerBindingType::Filtering;
    }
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
  return absl::WrapUnique(new WebGpuBindingData(
      backend_, pipeline, shared_from_this(), std::move(slot)));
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
    std::optional<WebGpuBindingDataFactory::Slot> slot)
    : BindingData(pipeline, factory->GetSet()),
      WebGpuPendingWrite(backend),
      factory_(std::move(factory)),
      slot_(std::move(slot)),
      resources_(factory_->GetBindings().size()),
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

const wgpu::BindGroup& WebGpuBindingData::GetBindGroup() {
  if (bind_group_ == nullptr || HasTargetChanged()) {
    MakeBindGroup();
  }
  return bind_group_;
}

bool WebGpuBindingData::HasTargetChanged() const {
  for (const auto& [target, version] : bound_targets_) {
    if (target->GetVersion() != version) {
      return true;
    }
  }
  return false;
}

void WebGpuBindingData::MakeBindGroup() {
  bind_group_ = nullptr;
  bound_targets_.clear();
  const DefaultBindings& defaults = GetBackend()->GetDefaultBindings();
  std::vector<wgpu::BindGroupEntry> entries;
  const absl::Span<const WebGpuBindingDataFactory::Binding> bindings =
      factory_->GetBindings();
  const int binding_count = static_cast<int>(bindings.size());
  for (int index = 0; index < binding_count; ++index) {
    const WebGpuBindingDataFactory::Binding& binding = bindings[index];
    Resource* const resource = resources_[index];
    switch (binding.binding_type) {
      case BindingType::kNone:
        break;
      case BindingType::kConstants: {
        wgpu::BindGroupEntry& entry = entries.emplace_back();
        entry.binding = static_cast<uint32_t>(
            GetWgslBinding(index, WgslBindingKind::kResource));
        entry.buffer = slot_->buffer;
        entry.offset = static_cast<uint64_t>(slot_->offset + binding.offset);
        entry.size = static_cast<uint64_t>(binding.size);
      } break;
      case BindingType::kStorageBuffer: {
        const RenderBuffer* buffer =
            resource != nullptr
                ? GetRenderBuffer(static_cast<StorageBuffer*>(resource))
                : defaults.storage_buffer;
        if (buffer == nullptr) {
          LogMissingDefault();
          return;
        }
        wgpu::BindGroupEntry& entry = entries.emplace_back();
        entry.binding = static_cast<uint32_t>(
            GetWgslBinding(index, WgslBindingKind::kResource));
        entry.buffer =
            static_cast<const WebGpuRenderBuffer*>(buffer)->GetBuffer();
      } break;
      case BindingType::kTexture:
      case BindingType::kTextureArray:
      case BindingType::kVolumeTexture: {
        const std::optional<SampledTexture> sampled =
            GetSampledTexture(binding.binding_type, resource, defaults);
        if (!sampled.has_value()) {
          LogMissingDefault();
          return;
        }
        if (sampled->target != nullptr) {
          bound_targets_.emplace_back(sampled->target,
                                      sampled->target->GetVersion());
        }
        wgpu::BindGroupEntry& texture = entries.emplace_back();
        texture.binding = static_cast<uint32_t>(
            GetWgslBinding(index, WgslBindingKind::kResource));
        texture.textureView = sampled->view;
        wgpu::BindGroupEntry& sampler = entries.emplace_back();
        sampler.binding = static_cast<uint32_t>(
            GetWgslBinding(index, WgslBindingKind::kSampler));
        sampler.sampler = sampled->sampler;
      } break;
    }
  }

  wgpu::BindGroupDescriptor descriptor;
  descriptor.layout = factory_->GetBindGroupLayout();
  descriptor.entryCount = entries.size();
  descriptor.entries = entries.data();
  bind_group_ = GetBackend()->GetDevice().CreateBindGroup(&descriptor);
}

std::optional<WebGpuBindingData::SampledTexture>
WebGpuBindingData::GetSampledTexture(BindingType binding_type,
                                     Resource* resource,
                                     const DefaultBindings& defaults) {
  const WebGpuTexels* texels = nullptr;
  switch (binding_type) {
    case BindingType::kTexture: {
      const Texture* texture = resource != nullptr
                                   ? static_cast<Texture*>(resource)
                                   : defaults.texture;
      if (texture != nullptr && texture->IsRenderTarget()) {
        const auto* target = static_cast<const WebGpuRenderTarget*>(texture);
        return SampledTexture{target->GetSampledView(), target->GetSampler(),
                              target};
      }
      if (texture != nullptr) {
        texels = static_cast<const WebGpuTexture*>(texture)->GetTexels();
      }
    } break;
    case BindingType::kTextureArray: {
      const TextureArray* texture_array =
          resource != nullptr ? static_cast<TextureArray*>(resource)
                              : defaults.texture_array;
      if (texture_array != nullptr) {
        texels =
            static_cast<const WebGpuTextureArray*>(texture_array)->GetTexels();
      }
    } break;
    case BindingType::kVolumeTexture: {
      const VolumeTexture* volume_texture =
          resource != nullptr ? static_cast<VolumeTexture*>(resource)
                              : defaults.volume_texture;
      if (volume_texture != nullptr) {
        texels = static_cast<const WebGpuVolumeTexture*>(volume_texture)
                     ->GetTexels();
      }
    } break;
    default:
      break;
  }
  if (texels == nullptr) {
    return std::nullopt;
  }
  return SampledTexture{texels->GetView(), texels->GetSampler()};
}

void WebGpuBindingData::LogMissingDefault() {
  LOG_FIRST_N(ERROR, 1) << "A binding with nothing set was drawn without the "
                           "render system's default bindings, so it draws "
                           "nothing";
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
  const WebGpuBindingDataFactory::Binding& binding =
      factory_->GetBindings()[index];
  Resource* resource = nullptr;
  switch (binding.binding_type) {
    case BindingType::kNone:
      return;
    case BindingType::kConstants: {
      const int64_t size = binding.data_type->GetSize();
      std::memcpy(data_.data() + binding.offset, value, size);
      if (pending_.Add(binding.offset, binding.offset + size)) {
        MarkPendingWrite();
      }
      return;
    }
    case BindingType::kStorageBuffer:
      resource = *static_cast<StorageBuffer* const*>(value);
      break;
    case BindingType::kTexture:
      resource = *static_cast<Texture* const*>(value);
      break;
    case BindingType::kTextureArray:
      resource = *static_cast<TextureArray* const*>(value);
      break;
    case BindingType::kVolumeTexture:
      resource = *static_cast<VolumeTexture* const*>(value);
      break;
  }
  if (resources_[index] != resource) {
    resources_[index] = resource;
    bind_group_ = nullptr;
  }
}

void WebGpuBindingData::DoGet(int index, void* value) const {
  const WebGpuBindingDataFactory::Binding& binding =
      factory_->GetBindings()[index];
  Resource* const resource = resources_[index];
  switch (binding.binding_type) {
    case BindingType::kNone:
      break;
    case BindingType::kConstants:
      std::memcpy(value, data_.data() + binding.offset,
                  binding.data_type->GetSize());
      break;
    case BindingType::kStorageBuffer:
      *static_cast<StorageBuffer**>(value) =
          static_cast<StorageBuffer*>(resource);
      break;
    case BindingType::kTexture:
      *static_cast<Texture**>(value) = static_cast<Texture*>(resource);
      break;
    case BindingType::kTextureArray:
      *static_cast<TextureArray**>(value) =
          static_cast<TextureArray*>(resource);
      break;
    case BindingType::kVolumeTexture:
      *static_cast<VolumeTexture**>(value) =
          static_cast<VolumeTexture*>(resource);
      break;
  }
}

void WebGpuBindingData::DoGetDependencies(
    ResourceDependencyList* dependencies) const {
  for (Resource* resource : resources_) {
    if (resource != nullptr) {
      dependencies->push_back(resource);
    }
  }
}

void WebGpuBindingData::WritePending(const wgpu::Queue& queue,
                                     const wgpu::CommandEncoder&) {
  // Each binding is sized to whole 16-byte rows, so whole words are always
  // within the slot.
  pending_.Write(queue, slot_->buffer, slot_->offset, data_.data());
}

}  // namespace gb
