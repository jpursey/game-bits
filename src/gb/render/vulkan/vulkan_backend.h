// Copyright (c) 2020 John Pursey
//
// Use of this source code is governed by an MIT-style License that can be found
// in the LICENSE file or at https://opensource.org/licenses/MIT.

#ifndef GB_RENDER_VULKAN_VULKAN_BACKEND_H_
#define GB_RENDER_VULKAN_VULKAN_BACKEND_H_

#include <array>
#include <atomic>
#include <cstdint>
#include <memory>
#include <optional>
#include <string>
#include <vector>

#include "absl/container/flat_hash_map.h"
#include "absl/container/flat_hash_set.h"
#include "absl/functional/any_invocable.h"
#include "absl/synchronization/mutex.h"
#include "absl/types/span.h"
#include "gb/base/callback_scope.h"
#include "gb/base/validated_context.h"
#include "gb/image/image.h"
#include "gb/render/render_backend.h"
#include "gb/render/vulkan/vulkan_allocator.h"
#include "gb/render/vulkan/vulkan_garbage_collector.h"
#include "gb/render/vulkan/vulkan_render_state.h"
#include "gb/render/vulkan/vulkan_types.h"

namespace gb {

// This is the Vulkan implementation of RenderBackend.
//
// This class meets the thread-safety standards required by all RenderBackend
// derived classes. See below for thread-safety of additional public methods.
class VulkanBackend final : public RenderBackend {
 public:
  //----------------------------------------------------------------------------
  // Contract constraints
  //----------------------------------------------------------------------------

  // Callbacks that can be registered to do additional work during BeginFrame
  // and EndFrame.
  //
  // This callback should return true for as long as it should continue to be
  // called on subsequent frames. If this returns false, it is implicitly
  // unregistered and will never be called again.
  //
  // The recommended approach when adding end frame callbacks is to use a
  // gb::CallbackScope to manage the lifecycle and automatically return false.
  using FrameCallback = absl::AnyInvocable<bool(vk::CommandBuffer commands)>;

  // Render stage within EndFrame.
  enum class RenderStage {
    kBeginFrame,   // At the beginning of a successful BeginFrame.
    kBeginRender,  // Right after render pass has begun.
    kEndRender,    // Right before render pass is ended.
    kPostRender,   // After render pass is completed, but before submission.
  };

  //----------------------------------------------------------------------------
  // Contract constraints
  //----------------------------------------------------------------------------

  // REQUIRED: The application name which is passed to Vulkan.
  static inline constexpr const char* kKeyAppName = "AppName";
  static GB_CONTEXT_CONSTRAINT_NAMED(kConstraintAppName, kInRequired,
                                     std::string, kKeyAppName);

  // REQUIRED: VulkanWindow interface.
  static GB_CONTEXT_CONSTRAINT(kConstraintWindow, kInRequired, VulkanWindow);

  // OPTIONAL: Debug flag which controls whether validation and debug logging
  // are enabled.
  static inline constexpr const char* kKeyEnableDebug = "EnableDebug";
#ifdef _DEBUG
  static inline constexpr bool kDefaultEnableDebug = true;
#else
  static inline constexpr bool kDefaultEnableDebug = false;
#endif
  static GB_CONTEXT_CONSTRAINT_NAMED_DEFAULT(kConstraintEnableDebug,
                                             kInOptional, bool, kKeyEnableDebug,
                                             kDefaultEnableDebug);

  // OPTIONAL: What Vulkan severity levels should be logged. This only has an
  // effect if "EnableDebug" is true in the context.
  static GB_CONTEXT_CONSTRAINT_DEFAULT(
      kConstraintDebugMessageSeverity, kInOptional,
      vk::DebugUtilsMessageSeverityFlagsEXT,
      vk::DebugUtilsMessageSeverityFlagsEXT{
          vk::DebugUtilsMessageSeverityFlagBitsEXT::eVerbose |
          vk::DebugUtilsMessageSeverityFlagBitsEXT::eWarning |
          vk::DebugUtilsMessageSeverityFlagBitsEXT::eError});

  // OPTIONAL: What types of Vulkan messages should be logged. This only has an
  // effect if "EnableDebug" is true in the context.
  static GB_CONTEXT_CONSTRAINT_DEFAULT(
      kConstraintDebugMessageType, kInOptional,
      vk::DebugUtilsMessageTypeFlagsEXT,
      vk::DebugUtilsMessageTypeFlagsEXT{
          vk::DebugUtilsMessageTypeFlagBitsEXT::ePerformance |
          vk::DebugUtilsMessageTypeFlagBitsEXT::eValidation});

  // SCOPED: This backend instance.
  static GB_CONTEXT_CONSTRAINT(kConstraintBackend, kScoped, VulkanBackend);

  using Contract =
      gb::ContextContract<kConstraintAppName, kConstraintWindow,
                          kConstraintEnableDebug,
                          kConstraintDebugMessageSeverity,
                          kConstraintDebugMessageType, kConstraintBackend>;

  //----------------------------------------------------------------------------
  // Construction / Destruction
  //----------------------------------------------------------------------------

  // This function is thread-compatible.
  static std::unique_ptr<VulkanBackend> Create(Contract contract);
  ~VulkanBackend() override;

  //----------------------------------------------------------------------------
  // General properties
  //
  // Thread-safety: These are set at creation, and so are thread-safe.
  //----------------------------------------------------------------------------

  // Vulkan handles
  vk::Instance GetInstance() const { return instance_; }
  vk::PhysicalDevice GetPhysicalDevice() const { return physical_device_; }
  const vk::PhysicalDeviceProperties& GetPhysicalDeviceProperties() {
    return physical_device_properties_;
  }
  vk::Device GetDevice() const { return device_; }
  uint32_t GetGraphicsQueueFamilyIndex() const {
    return queues_.graphics_index.value();
  }
  vk::Queue GetGraphicsQueue() const { return queues_.graphics; }

  // Allocator
  VmaAllocator GetAllocator() { return allocator_; }

  // Returns the bytes of memory in the buffers and images the backend holds,
  // both the GPU's own memory and memory the CPU can map. This changes as they
  // are made and destroyed, and walks every allocation, so it isn't for
  // calling every frame.
  int64_t GetAllocatedBytes() const;

  // Returns true if the device can draw many indirect draws in one call.
  bool IsMultiDrawSupported() const { return max_draw_indirect_count_ > 1; }

  // Returns the number of samples the frame, and multisampled passes, draw
  // with. It is one on a device that can't multisample.
  vk::SampleCountFlagBits GetMsaaSampleCount() const { return msaa_count_; }

  // Returns the store op for an attachment a render pass only reads: eNone
  // where the device supports it, and otherwise eStore, which writes back what
  // it held, and which synchronization validation reports as a hazard.
  vk::AttachmentStoreOp GetReadOnlyStoreOp() const {
    return read_only_store_op_;
  }

  //----------------------------------------------------------------------------
  // Options
  //
  // Thread-safety: These are thread-safe, and take effect from the next frame
  // that is ended.
  //----------------------------------------------------------------------------

  // Sets whether indirect draws are drawn in one call where the device
  // supports it, rather than one call each. It is enabled by default, and is
  // turned off to check the fallback for devices without it.
  void SetMultiDrawEnabled(bool enabled) {
    multi_draw_enabled_.store(enabled, std::memory_order_relaxed);
  }

  //----------------------------------------------------------------------------
  // Render properties
  //
  // Thread-safety: These are updated each render frame. These are used
  // generally throughout the Vulkan implementation and so are thread-safe.
  //----------------------------------------------------------------------------

  // Garbage collector that defers destruction until frame is not in use.
  VulkanGarbageCollector* GetGarbageCollector() {
    return &garbage_collectors_[garbage_collector_index_.load(
        std::memory_order_acquire)];
  }

  // Current frame
  int GetFrame() const {
    return frame_counter_.load(std::memory_order_acquire);
  }

  // Returns true if a frame may still be rendering, so resources it used must
  // not be modified or reused.
  bool IsFrameInUse(int frame) const {
    return frame > GetFrame() - kMaxFramesInFlight;
  }

  //----------------------------------------------------------------------------
  // Helper methods
  //----------------------------------------------------------------------------

  // This method is thread-safe.
  std::optional<vk::Format> FindSupportedFormat(
      absl::Span<const vk::Format> formats, vk::ImageTiling tiling,
      vk::FormatFeatureFlags features);

  //----------------------------------------------------------------------------
  // Backend hooks
  //----------------------------------------------------------------------------

  // This method is thread-compatible. If called, it must be synchronized with
  // BeginFrame/EndFrame calls.
  void AddFrameCallback(RenderStage stage, FrameCallback callback);

  // Called by VulkanMeshPoolBuffers as it is created and destroyed, so each
  // frame that is ended copies its writes, whether or not it draws the pool.
  //
  // These methods are thread-safe.
  void RegisterMeshPool(VulkanInternal, VulkanMeshPoolBuffers* buffers);
  void UnregisterMeshPool(VulkanInternal, VulkanMeshPoolBuffers* buffers);

  //----------------------------------------------------------------------------
  // RenderBackend overrides
  //----------------------------------------------------------------------------

  FrameDimensions GetFrameDimensions(RenderInternal) const override;
  bool CanFilter(RenderInternal, TextureFormat format) const override;

  Texture* CreateTexture(RenderInternal, gb::ResourceEntry entry,
                         DataVolatility volatility, int width, int height,
                         const SamplerOptions& options,
                         TextureFormat format) override;
  TextureArray* CreateTextureArray(RenderInternal, ResourceEntry entry,
                                   DataVolatility volatility, int count,
                                   int width, int height,
                                   const SamplerOptions& options,
                                   TextureFormat format) override;
  VolumeTexture* CreateVolumeTexture(RenderInternal, ResourceEntry entry,
                                     DataVolatility volatility, int width,
                                     int height, int depth,
                                     const SamplerOptions& options,
                                     TextureFormat format) override;
  RenderTarget* CreateRenderTarget(RenderInternal, ResourceEntry entry,
                                   TextureFormat format,
                                   const RenderTargetSize& size, int width,
                                   int height,
                                   const SamplerOptions& options) override;
  std::unique_ptr<ShaderCode> CreateShaderCode(RenderInternal, const void* code,
                                               int64_t code_size) override;
  std::unique_ptr<BindingLayout> CreateBindingLayout(
      RenderInternal, absl::Span<const Binding> bindings) override;
  std::unique_ptr<RenderPass> CreatePass(RenderInternal,
                                         const RenderPassConfig& config,
                                         int pass_order) override;
  std::unique_ptr<RenderView> CreateView(RenderInternal, RenderPass* pass,
                                         BindingLayout* binding_layout,
                                         int view_order) override;
  std::unique_ptr<RenderPipeline> CreatePipeline(
      RenderInternal, BindingLayout* binding_layout,
      const VertexType* vertex_type, absl::Span<const Binding> bindings,
      ShaderCode* vertex_shader, ShaderCode* fragment_shader,
      const MaterialConfig& config) override;
  std::unique_ptr<RenderBuffer> CreateVertexBuffer(
      RenderInternal, DataVolatility volatility, int vertex_size,
      int vertex_capacity) override;
  std::unique_ptr<RenderBuffer> CreateIndexBuffer(RenderInternal,
                                                  DataVolatility volatility,
                                                  int index_capacity) override;
  std::unique_ptr<RenderBuffer> CreateStorageBuffer(RenderInternal,
                                                    DataVolatility volatility,
                                                    int value_size,
                                                    int capacity) override;
  std::unique_ptr<MeshPoolBuffers> CreateMeshPoolBuffers(
      RenderInternal, int vertex_size, IndexType index_type,
      int vertex_capacity, int index_capacity) override;

  void SetClearColor(RenderInternal, Pixel color) override;
  void SetDefaultBindings(RenderInternal,
                          const DefaultBindings& defaults) override;
  bool BeginFrame(RenderInternal,
                  absl::Span<RenderPass* const> passes) override;
  void Draw(RenderInternal, RenderView* view, RenderPipeline* pipeline,
            BindingData* material_data, BindingData* instance_data,
            RenderBuffer* vertices, RenderBuffer* indices) override;
  void Draw(RenderInternal, RenderView* view,
            absl::Span<const DrawCommand> commands) override;
  void EndFrame(RenderInternal) override;
  std::unique_ptr<Image> EndFrameAndReadImage(RenderInternal) override;

 private:
  struct Queues {
    Queues() = default;

    std::optional<uint32_t> graphics_index;
    vk::Queue graphics;

    std::optional<uint32_t> present_index;
    vk::Queue present;

    bool IsComplete() const {
      return graphics_index.has_value() && present_index.has_value();
    }
  };

  struct FrameBuffer {
    vk::Image image;
    vk::ImageView image_view;
    vk::Framebuffer frame_buffer;

    // Presenting the image waits on this, and it is only safe to signal again
    // once the image is acquired again, so there is one per image rather than
    // one per frame in flight.
    vk::Semaphore render_finished_semaphore;
    vk::Fence render_finished_fence;
  };

  struct Frame {
    vk::Semaphore image_available_semaphore;
    vk::Fence render_finished_fence;
    vk::CommandPool command_pool;
    vk::CommandBuffer commands;
  };

  VulkanBackend(gb::ValidatedContext context);

  bool Init();
  bool InitInstance();
  bool InitWindow();
  bool InitDevice();
  void InitFormat(const std::vector<vk::SurfaceFormatKHR>& formats);
  bool InitRenderPass();
  bool InitSwapChain();
  bool InitFrames();
  void CleanUp();
  void CleanUpSwap();
  bool RecreateSwap();

  VulkanRenderPassInfo GetFrameRenderPass() const {
    return {.render_pass = render_pass_,
            .layout = {.color_format = format_.format,
                       .depth_format = depth_format_,
                       .sample_count = msaa_count_}};
  }

  friend vk::Bool32 DebugMessageCallback(
      vk::DebugUtilsMessageSeverityFlagBitsEXT message_severity,
      vk::DebugUtilsMessageTypeFlagsEXT message_type,
      const vk::DebugUtilsMessengerCallbackDataEXT* callback_data,
      void* user_data);
  void OnDebugMessage(
      vk::DebugUtilsMessageSeverityFlagBitsEXT message_severity,
      vk::DebugUtilsMessageTypeFlagsEXT message_type,
      const vk::DebugUtilsMessengerCallbackDataEXT& callback_data);

  bool CreateSemaphore(const vk::SemaphoreCreateInfo& create_info,
                       vk::Semaphore* semaphore);
  bool CreateFence(const vk::FenceCreateInfo& create_info, vk::Fence* fence);
  vk::ImageView CreateImageView(vk::Image image, vk::Format format);
  vk::Sampler GetSamplerWithValidation(SamplerOptions options, int width,
                                       int height);
  vk::Sampler GetSampler(SamplerOptions options, int width, int height);

  // Returns the Vulkan format of textures and render targets in `format`, or
  // eUndefined if the device has none.
  vk::Format GetVulkanFormat(TextureFormat format) const;

  void CallFrameCallbacks(std::vector<FrameCallback>* callbacks);

  // Ends the frame, copying its image to `read_buffer` unless it is null.
  // Returns the fence signaled once the frame has rendered.
  vk::Fence DoEndFrame(vk::Buffer read_buffer);
  void EndFrameProcessUpdates();
  void EndFrameUpdateBuffers();
  void EndFrameUpdateImages();
  void EndFrameClearTargets();
  void EndFrameUpdateDescriptorSets();
  void EndFrameRenderPass();
  void DrawPass(VulkanPass* pass);

  // Begins a render pass covering `extent`, and sets the viewport and scissor
  // to it.
  void BeginRenderPass(vk::RenderPass render_pass, vk::Framebuffer framebuffer,
                       vk::Extent2D extent,
                       absl::Span<const vk::ClearValue> clear_values);

  // Records the draws of `views` in the render pass that has begun, which is
  // `pass`, covering `extent`.
  void DrawViews(const VulkanRenderState::ViewGroupDraw& views,
                 const VulkanRenderPassInfo& pass, vk::Extent2D extent);

  // Records an indirect draw, in calls of at most `max_count` draws.
  void DrawIndirect(vk::CommandBuffer commands,
                    const DrawCommand::Indirect& indirect, uint32_t max_count);

  void EndFrameCopyImage(vk::Buffer buffer);
  vk::Fence EndFramePresent();

  std::unique_ptr<VulkanBuffer> CreateReadBuffer();
  std::unique_ptr<Image> ReadImage(vk::Fence fence, VulkanBuffer* buffer);

  //----------------------------------------------------------------------------
  // The following members are set at construction / initialization, and then
  // never updated. They are implicitly thread-safe to access.
  //----------------------------------------------------------------------------

  // General properties
  gb::ValidatedContext context_;
  const bool debug_;

  // Instance
  vk::Instance instance_;
  vk::DebugUtilsMessengerEXT debug_messenger_;

  // Window
  VulkanWindow* window_;
  vk::SurfaceKHR window_surface_;
  vk::SurfaceFormatKHR format_;

  // Device
  vk::PhysicalDevice physical_device_;
  vk::PhysicalDeviceProperties physical_device_properties_;
  vk::Device device_;
  Queues queues_;
  vk::Format depth_format_;
  // eUndefined if the device can't create depth targets.
  vk::Format depth_target_format_ = vk::Format::eUndefined;
  vk::SampleCountFlagBits msaa_count_ = vk::SampleCountFlagBits::e1;
  uint32_t max_draw_indirect_count_ = 1;  // One without multi-draw.
  vk::AttachmentStoreOp read_only_store_op_ = vk::AttachmentStoreOp::eStore;
  VmaAllocator allocator_ = VK_NULL_HANDLE;

  // Render pass
  vk::RenderPass render_pass_;

  //----------------------------------------------------------------------------
  // The following members may be changed and/or queried at any time, and so
  // must be synchronized.
  //----------------------------------------------------------------------------

  mutable absl::Mutex frame_dimensions_mutex_;
  FrameDimensions frame_dimensions_
      ABSL_GUARDED_BY(frame_dimensions_mutex_) = {};

  mutable absl::Mutex samplers_mutex_;
  absl::flat_hash_map<SamplerOptions, vk::Sampler> samplers_
      ABSL_GUARDED_BY(samplers_mutex_);

  absl::Mutex mesh_pools_mutex_;
  absl::flat_hash_set<VulkanMeshPoolBuffers*> mesh_pools_
      ABSL_GUARDED_BY(mesh_pools_mutex_);

  //----------------------------------------------------------------------------
  // The following members are accessed only during rendering and
  // initialization, except as noted.
  //----------------------------------------------------------------------------

  // Swap chain
  vk::Extent2D swap_extent_;
  vk::SwapchainKHR swap_chain_;
  bool can_copy_swap_images_ = false;  // Created with eTransferSrc usage.
  std::vector<FrameBuffer> frame_buffers_;
  std::unique_ptr<VulkanImage> color_image_;
  std::unique_ptr<VulkanImage> depth_image_;

  // Set by the window's size changed callback, which may be called on any
  // thread.
  std::atomic<bool> recreate_swap_ = false;

  // Set by SetMultiDrawEnabled(), which may be called on any thread.
  std::atomic<bool> multi_draw_enabled_ = true;

  // Frame management
  std::atomic<int> frame_counter_;
  int frame_index_ = 0;
  uint32_t frame_buffer_index_ = 0;
  std::array<Frame, kMaxFramesInFlight> frames_;
  VulkanRenderState render_state_;

  // Global render properties
  vk::ClearColorValue clear_color_;
  DefaultBindings default_bindings_;

  // Garbage collection
  std::array<VulkanGarbageCollector, kMaxFramesInFlight + 1>
      garbage_collectors_;
  std::atomic<int> garbage_collector_index_;

  // Callbacks
  std::vector<FrameCallback> begin_frame_callbacks_;
  std::vector<FrameCallback> begin_render_callbacks_;
  std::vector<FrameCallback> end_render_callbacks_;
  std::vector<FrameCallback> post_render_callbacks_;

  //----------------------------------------------------------------------------
  // Must be last
  //----------------------------------------------------------------------------

  gb::CallbackScope callback_scope_;
};

}  // namespace gb

#endif  // GB_RENDER_VULKAN_VULKAN_BACKEND_H_
