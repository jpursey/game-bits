// Copyright (c) 2026 John Pursey
//
// Use of this source code is governed by an MIT-style License that can be found
// in the LICENSE file or at https://opensource.org/licenses/MIT.

#ifndef GB_RENDER_WEBGPU_WEBGPU_BINDING_DATA_H_
#define GB_RENDER_WEBGPU_WEBGPU_BINDING_DATA_H_

#include <cstdint>
#include <memory>
#include <optional>
#include <utility>
#include <vector>

#include "absl/base/thread_annotations.h"
#include "absl/synchronization/mutex.h"
#include "absl/types/span.h"
#include "gb/render/binding.h"
#include "gb/render/binding_data.h"
#include "gb/render/render_types.h"
#include "gb/render/webgpu/webgpu_backend.h"
#include "gb/render/webgpu/webgpu_format.h"
#include "gb/render/webgpu/webgpu_render_target.h"
#include "gb/render/webgpu/webgpu_texels.h"
#include "gb/resource/resource.h"
#include "webgpu/webgpu_cpp.h"

namespace gb {

//==============================================================================
// WebGpuBindingDataFactory
//==============================================================================

class WebGpuBindingData;

// Makes the binding data of one binding set: its bind group layout, and the
// uniform buffers its constants are in. Each binding data takes a slot in one
// of them, which holds all of its constants bindings, each at an offset of its
// own. A factory is shared by what makes its binding data (a binding layout or
// a pipeline) and each binding data, so either may outlive the other.
//
// A texture binding at index `n` is a float texture at WGSL binding `2n` and a
// filtering sampler at `2n + 1`, and a storage buffer a read-only storage
// buffer at `2n` (see GetWgslBinding()).
//
// This class is thread-safe.
class WebGpuBindingDataFactory final
    : public std::enable_shared_from_this<WebGpuBindingDataFactory> {
 public:
  // One binding index.
  struct Binding {
    BindingType binding_type = BindingType::kNone;
    const RenderDataType* data_type = nullptr;

    // Where a constants binding's values are in a binding data's slot, and
    // their size as bound.
    int64_t offset = 0;
    int64_t size = 0;
  };

  // Creates the factory for the bindings in `bindings` that are in `set`.
  // Returns null, having logged why, if a binding's index is beyond
  // kMaxWebGpuBindingIndex, or its constants are beyond the device's
  // maxUniformBufferBindingSize.
  //
  // A view's bindings are visible in both stages, as every pipeline using its
  // binding layout shares them.
  //
  // `backend` must outlive this.
  static std::shared_ptr<WebGpuBindingDataFactory> Create(
      WebGpuBackend* backend, BindingSet set,
      absl::Span<const gb::Binding> bindings);

  WebGpuBindingDataFactory(const WebGpuBindingDataFactory&) = delete;
  WebGpuBindingDataFactory& operator=(const WebGpuBindingDataFactory&) = delete;
  ~WebGpuBindingDataFactory();

  BindingSet GetSet() const { return set_; }
  const wgpu::BindGroupLayout& GetBindGroupLayout() const { return layout_; }

  // By binding index, kNone where the set has no binding.
  absl::Span<const Binding> GetBindings() const { return bindings_; }

  // The size of a binding data's slot, or 0 if the set has no constants.
  int64_t GetSlotSize() const { return slot_size_; }

  // Creates binding data for `pipeline` (null for a view's).
  std::unique_ptr<WebGpuBindingData> NewBindingData(RenderPipeline* pipeline);

 private:
  friend class WebGpuBindingData;

  // A slot in one of the uniform buffers, which never moves.
  struct Slot {
    wgpu::Buffer buffer;
    int64_t offset = 0;
  };

  WebGpuBindingDataFactory(WebGpuBackend* backend, BindingSet set,
                           std::vector<Binding> bindings, int64_t slot_size,
                           wgpu::BindGroupLayout layout);

  // Returns a free slot, adding a buffer if there is none.
  Slot AllocateSlot() ABSL_LOCKS_EXCLUDED(mutex_);

  // Returns the slot to be reused. Nothing may draw with it any more.
  void FreeSlot(Slot slot) ABSL_LOCKS_EXCLUDED(mutex_);

  WebGpuBackend* const backend_;
  const BindingSet set_;
  const std::vector<Binding> bindings_;
  const int64_t slot_size_;
  const int slots_per_buffer_;
  const wgpu::BindGroupLayout layout_;

  absl::Mutex mutex_;
  std::vector<wgpu::Buffer> buffers_ ABSL_GUARDED_BY(mutex_);
  std::vector<Slot> free_slots_ ABSL_GUARDED_BY(mutex_);
};

//==============================================================================
// WebGpuBindingData
//==============================================================================

// WebGPU implementation of binding data: one bind group, and a slot in one of
// its factory's uniform buffers that holds every constants binding. Constants
// are written to a CPU copy and marked, and the changes are written into the
// slot as the next frame ends, so changing them never changes the bind group.
//
// A texture or storage buffer binding binds what was set, or the backend's
// default for its type if nothing was. Setting one makes the bind group again
// when it is next drawn, so a draw made before the change in the same frame
// draws with what was bound when it was made.
//
// This class is thread-compatible.
class WebGpuBindingData final : public BindingData, public WebGpuPendingWrite {
 public:
  ~WebGpuBindingData() override;

  const WebGpuBindingDataFactory* GetFactory() const { return factory_.get(); }
  // Returns the bind group, made again if a texture or storage buffer binding
  // changed since it was last made, or a render target bound in it was
  // resized. Returns null, having logged why, if it
  // can't be made, as a binding with nothing set has no default (before the
  // render system sets them, or after it clears them).
  const wgpu::BindGroup& GetBindGroup();

  void WritePending(const wgpu::Queue& queue,
                    const wgpu::CommandEncoder& encoder) override;

 protected:
  bool Validate(int index, TypeKey* type) const override;
  bool ValidateDataType(int index, const RenderDataType* type) const override;
  void DoSet(int index, const void* value) override;
  void DoGet(int index, void* value) const override;
  void DoGetDependencies(ResourceDependencyList* dependencies) const override;

 private:
  friend class WebGpuBindingDataFactory;

  WebGpuBindingData(WebGpuBackend* backend, RenderPipeline* pipeline,
                    std::shared_ptr<WebGpuBindingDataFactory> factory,
                    std::optional<WebGpuBindingDataFactory::Slot> slot);

  // Returns the binding at `index`, or null if there is none.
  const WebGpuBindingDataFactory::Binding* FindBinding(int index) const;

  // Makes the bind group from the slot and what is bound. Leaves it null,
  // having logged why, if a binding with nothing set has no default.
  void MakeBindGroup();

  // Logs, once, that a binding had no default to bind.
  static void LogMissingDefault();

  // What a texture binding binds.
  struct SampledTexture {
    wgpu::TextureView view;
    wgpu::Sampler sampler;

    // Set for a render target, whose view changes as it is resized.
    const WebGpuRenderTarget* target = nullptr;
  };

  // Returns what a texture binding of `binding_type` binds: `resource`, or its
  // default if it is null, or nothing if there is no default.
  static std::optional<SampledTexture> GetSampledTexture(
      BindingType binding_type, Resource* resource,
      const DefaultBindings& defaults);

  // Returns true if a render target bound in the bind group has replaced its
  // textures since the bind group was made.
  bool HasTargetChanged() const;

  const std::shared_ptr<WebGpuBindingDataFactory> factory_;

  // The slot, if the set has constants.
  const std::optional<WebGpuBindingDataFactory::Slot> slot_;

  // The resource bound at each texture and storage buffer binding index, or
  // null for the default.
  std::vector<Resource*> resources_;

  // Null until it is first made, and when a resource binding changed.
  wgpu::BindGroup bind_group_;

  // The render targets bound in the bind group, with their versions then.
  std::vector<std::pair<const WebGpuRenderTarget*, int>> bound_targets_;

  // The slot's CPU copy, and the bytes of it changed since the GPU was last
  // written.
  std::vector<uint8_t> data_;
  WebGpuPendingBytes pending_;
};

}  // namespace gb

#endif  // GB_RENDER_WEBGPU_WEBGPU_BINDING_DATA_H_
