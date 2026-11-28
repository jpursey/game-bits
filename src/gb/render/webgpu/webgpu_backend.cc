// Copyright (c) 2026 John Pursey
//
// Use of this source code is governed by an MIT-style License that can be found
// in the LICENSE file or at https://opensource.org/licenses/MIT.

#include "gb/render/webgpu/webgpu_backend.h"

#include <emscripten/html5.h>
#include <emscripten/threading.h>

#include <algorithm>
#include <optional>
#include <utility>
#include <vector>

#include "absl/log/log.h"
#include "absl/memory/memory.h"
#include "gb/render/webgpu/webgpu_binding_layout.h"
#include "gb/render/webgpu/webgpu_depth_copy.h"
#include "gb/render/webgpu/webgpu_format.h"
#include "gb/render/webgpu/webgpu_mesh_pool_buffers.h"
#include "gb/render/webgpu/webgpu_pass.h"
#include "gb/render/webgpu/webgpu_render_buffer.h"
#include "gb/render/webgpu/webgpu_render_pipeline.h"
#include "gb/render/webgpu/webgpu_render_target.h"
#include "gb/render/webgpu/webgpu_shader_code.h"
#include "gb/render/webgpu/webgpu_texture.h"
#include "gb/render/webgpu/webgpu_texture_array.h"
#include "gb/render/webgpu/webgpu_view.h"
#include "gb/render/webgpu/webgpu_volume_texture.h"

namespace gb {

namespace {

// The canvas is held as RGBA8Unorm, which every browser takes, and the frame
// as its sRGB form, which is copied into it byte for byte.
constexpr wgpu::TextureFormat kCanvasFormat = wgpu::TextureFormat::RGBA8Unorm;
constexpr wgpu::TextureFormat kFrameFormat =
    wgpu::TextureFormat::RGBA8UnormSrgb;

// What the frame's pipelines draw into.
constexpr WebGpuPassKind kFrameKind = {
    .color_format = kFrameFormat,
    .depth_format = kWebGpuDepthFormat,
    .sample_count = WebGpuBackend::kSampleCount,
};

// Rows of a texture copied to a buffer are this many bytes apart, at least.
constexpr int kCopyRowAlignment = 256;

constexpr uint64_t kWaitTimeoutNs =
    uint64_t{WebGpuBackend::kWaitTimeoutSecs} * 1'000'000'000;

// Returns what pipelines draw into in `view`'s pass.
const WebGpuPassKind& GetPassKind(const RenderView* view) {
  const auto* pass = static_cast<const WebGpuPass*>(view->GetPass());
  return pass != nullptr ? pass->GetKind() : kFrameKind;
}

// Returns `pipeline`'s WebGPU pipeline for a kind of pass, or null if it can't
// be made (which was logged).
wgpu::RenderPipeline GetPassPipeline(RenderPipeline* pipeline,
                                     const WebGpuPassKind& kind) {
  return static_cast<WebGpuRenderPipeline*>(pipeline)->Get(kind);
}

// Returns true if `indirect`'s draws are within its buffer, logging an error if
// they aren't: WebGPU fails the whole frame for one that isn't.
bool ValidateIndirect(const DrawCommand::Indirect& indirect) {
  const int64_t end = int64_t{indirect.first} + indirect.count;
  if (end > indirect.draws->GetCapacity()) {
    LOG(ERROR) << "An indirect draw of " << indirect.count << " draws from "
               << indirect.first << " is past the end of its buffer of "
               << indirect.draws->GetCapacity();
    return false;
  }
  return true;
}

wgpu::BindGroup GetViewGroup(RenderView* view) {
  return static_cast<WebGpuView*>(view)
      ->GetWebGpuViewBindingData()
      ->GetBindGroup();
}

wgpu::BindGroup GetBindGroup(BindingData* binding_data) {
  return static_cast<WebGpuBindingData*>(binding_data)->GetBindGroup();
}

wgpu::Buffer GetBuffer(RenderBuffer* buffer) {
  return static_cast<WebGpuRenderBuffer*>(buffer)->GetBuffer();
}

}  // namespace

//------------------------------------------------------------------------------
// Construction / Destruction
//------------------------------------------------------------------------------

std::unique_ptr<WebGpuBackend> WebGpuBackend::Create(Contract contract) {
  ValidatedContext context(std::move(contract));
  if (!context.IsValid()) {
    return nullptr;
  }
  auto backend = absl::WrapUnique(new WebGpuBackend(std::move(context)));
  if (!backend->ValidateThread("Creating the backend") || !backend->Init()) {
    return nullptr;
  }
  return backend;
}

WebGpuBackend::WebGpuBackend(ValidatedContext context)
    : context_(std::move(context)),
      canvas_selector_(context_.GetValue<std::string>(kKeyCanvasSelector)) {}

WebGpuBackend::~WebGpuBackend() {
  // Once one wait fails (as when the device is lost), the rest would too.
  while (!frames_in_flight_.empty()) {
    if (!WaitForOldestFrame()) {
      frames_in_flight_.clear();
    }
  }
  DoAfterFrame();
  DestroyFrameTextures();
  if (surface_ != nullptr) {
    surface_.Unconfigure();
  }
  LOG_IF(ERROR, !context_.Complete())
      << "WebGpuBackend's context is not complete";
}

bool WebGpuBackend::Init() {
  if (!InitDevice() || !InitSurface()) {
    return false;
  }
  depth_copy_ = WebGpuDepthCopy::Create(this);
  if (depth_copy_ == nullptr) {
    return false;
  }
  UpdateFrameSize();
  context_.SetPtr<WebGpuBackend>(this);
  return true;
}

bool WebGpuBackend::InitDevice() {
  const wgpu::InstanceFeatureName instance_feature =
      wgpu::InstanceFeatureName::TimedWaitAny;
  wgpu::InstanceDescriptor instance_descriptor;
  instance_descriptor.requiredFeatureCount = 1;
  instance_descriptor.requiredFeatures = &instance_feature;
  instance_ = wgpu::CreateInstance(&instance_descriptor);
  if (instance_ == nullptr) {
    LOG(ERROR) << "This browser has no WebGPU";
    return false;
  }

  std::string adapter_error;
  wgpu::Future adapter_future = instance_.RequestAdapter(
      nullptr, wgpu::CallbackMode::WaitAnyOnly,
      [this, &adapter_error](wgpu::RequestAdapterStatus status,
                             wgpu::Adapter adapter, wgpu::StringView message) {
        // A request cancelled after its wait timed out runs once the
        // instance is released, when nothing it captured is left.
        if (status == wgpu::RequestAdapterStatus::CallbackCancelled) {
          return;
        }
        if (status == wgpu::RequestAdapterStatus::Success) {
          adapter_ = std::move(adapter);
        } else {
          adapter_error = std::string_view(message);
        }
      });
  if (!Wait(adapter_future, "a WebGPU adapter")) {
    return false;
  }
  if (adapter_ == nullptr) {
    LOG(ERROR) << "No WebGPU adapter: " << adapter_error;
    return false;
  }

  // The device takes the adapter's limits where gb_render needs more than
  // WebGPU's defaults.
  std::vector<wgpu::FeatureName> features;
  if (!adapter_.HasFeature(wgpu::FeatureName::IndirectFirstInstance)) {
    LOG(ERROR) << "The WebGPU adapter lacks indirect-first-instance";
    return false;
  }
  features.push_back(wgpu::FeatureName::IndirectFirstInstance);
  if (adapter_.HasFeature(wgpu::FeatureName::Float32Filterable)) {
    features.push_back(wgpu::FeatureName::Float32Filterable);
  }
  wgpu::Limits adapter_limits;
  adapter_.GetLimits(&adapter_limits);
  wgpu::Limits limits;
  limits.maxTextureArrayLayers = adapter_limits.maxTextureArrayLayers;
  limits.maxBufferSize = adapter_limits.maxBufferSize;
  limits.maxStorageBufferBindingSize =
      adapter_limits.maxStorageBufferBindingSize;

  wgpu::DeviceDescriptor device_descriptor;
  device_descriptor.requiredFeatureCount = features.size();
  device_descriptor.requiredFeatures = features.data();
  device_descriptor.requiredLimits = &limits;
  device_descriptor.SetUncapturedErrorCallback(
      [](const wgpu::Device&, wgpu::ErrorType type, wgpu::StringView message) {
        LOG(ERROR) << "WebGPU error (" << static_cast<int>(type)
                   << "): " << std::string_view(message);
      });
  device_descriptor.SetDeviceLostCallback(
      wgpu::CallbackMode::AllowSpontaneous,
      [](const wgpu::Device&, wgpu::DeviceLostReason reason,
         wgpu::StringView message) {
        if (reason != wgpu::DeviceLostReason::Destroyed &&
            reason != wgpu::DeviceLostReason::CallbackCancelled) {
          LOG(ERROR) << "The WebGPU device was lost: "
                     << std::string_view(message);
        }
      });

  std::string device_error;
  wgpu::Future device_future = adapter_.RequestDevice(
      &device_descriptor, wgpu::CallbackMode::WaitAnyOnly,
      [this, &device_error](wgpu::RequestDeviceStatus status,
                            wgpu::Device device, wgpu::StringView message) {
        // A request cancelled after its wait timed out runs once the
        // instance is released, when nothing it captured is left.
        if (status == wgpu::RequestDeviceStatus::CallbackCancelled) {
          return;
        }
        if (status == wgpu::RequestDeviceStatus::Success) {
          device_ = std::move(device);
        } else {
          device_error = std::string_view(message);
        }
      });
  if (!Wait(device_future, "a WebGPU device")) {
    return false;
  }
  if (device_ == nullptr) {
    LOG(ERROR) << "No WebGPU device: " << device_error;
    return false;
  }
  device_.GetLimits(&limits_);
  queue_ = device_.GetQueue();
  return true;
}

bool WebGpuBackend::InitSurface() {
  wgpu::EmscriptenSurfaceSourceCanvasHTMLSelector canvas;
  canvas.selector = std::string_view(canvas_selector_);
  wgpu::SurfaceDescriptor descriptor;
  descriptor.nextInChain = &canvas;
  surface_ = instance_.CreateSurface(&descriptor);
  if (surface_ == nullptr) {
    LOG(ERROR) << "Failed to create a WebGPU surface for the canvas \""
               << canvas_selector_ << "\"";
    return false;
  }
  return true;
}

bool WebGpuBackend::Wait(const wgpu::Future& future,
                         std::string_view what) const {
  const wgpu::WaitStatus status = instance_.WaitAny(future, kWaitTimeoutNs);
  if (status == wgpu::WaitStatus::Success) {
    return true;
  }
  if (status == wgpu::WaitStatus::TimedOut) {
    LOG(ERROR) << "Timed out waiting " << kWaitTimeoutSecs << " seconds for "
               << what;
  } else {
    LOG(ERROR) << "Failed to wait for " << what;
  }
  return false;
}

bool WebGpuBackend::CreateInErrorScope(std::string_view what,
                                       absl::FunctionRef<void()> create) const {
  device_.PushErrorScope(wgpu::ErrorFilter::Validation);
  create();
  std::string error;
  bool failed = false;
  wgpu::Future future = device_.PopErrorScope(
      wgpu::CallbackMode::WaitAnyOnly,
      [&error, &failed](wgpu::PopErrorScopeStatus status, wgpu::ErrorType type,
                        wgpu::StringView message) {
        // A scope cancelled after its wait timed out runs once the instance is
        // released, when nothing it captured is left.
        if (status == wgpu::PopErrorScopeStatus::CallbackCancelled) {
          return;
        }
        if (status != wgpu::PopErrorScopeStatus::Success ||
            type != wgpu::ErrorType::NoError) {
          failed = true;
          error = std::string_view(message);
        }
      });
  if (!Wait(future, what)) {
    return false;
  }
  if (failed) {
    LOG(ERROR) << "Failed to create " << what << ": " << error;
    return false;
  }
  return true;
}

bool WebGpuBackend::ValidateSamplerOptions(const SamplerOptions& options,
                                           int width, int height) const {
  if (options.address_mode == SamplerAddressMode::kClampBorder) {
    LOG(ERROR) << "WebGPU has no clamp to border: use kClampEdge";
    return false;
  }
  if (options.tile_size != 0 &&
      (width % options.tile_size != 0 || height % options.tile_size != 0)) {
    LOG(ERROR) << "Texture tile size " << options.tile_size
               << " is not evenly divisible into dimensions " << width << ","
               << height;
    return false;
  }
  if (options.mipmap) {
    if ((width & (width - 1)) != 0 || (height & (height - 1)) != 0) {
      LOG(ERROR) << "Texture dimensions " << width << "," << height
                 << " must be a power of two for mipmapping";
      return false;
    }
    if ((options.tile_size & (options.tile_size - 1)) != 0) {
      LOG(ERROR) << "Texture tile size " << options.tile_size
                 << " must be a power of two for mipmapping";
      return false;
    }
  }
  return true;
}

wgpu::Sampler WebGpuBackend::GetSampler(SamplerOptions options) {
  // A texture's view holds only its own mip levels, which already end at the
  // tile size's (see GetMipLevelCount()), so the sampler needn't clamp them.
  options.tile_size = 0;
  auto [it, inserted] = samplers_.try_emplace(options);
  if (!inserted) {
    return it->second;
  }

  wgpu::AddressMode address_mode = wgpu::AddressMode::Repeat;
  switch (options.address_mode) {
    case SamplerAddressMode::kRepeat:
      address_mode = wgpu::AddressMode::Repeat;
      break;
    case SamplerAddressMode::kMirrorRepeat:
      address_mode = wgpu::AddressMode::MirrorRepeat;
      break;
    case SamplerAddressMode::kClampEdge:
    case SamplerAddressMode::kClampBorder:
      address_mode = wgpu::AddressMode::ClampToEdge;
      break;
  }
  const wgpu::FilterMode filter =
      options.filter ? wgpu::FilterMode::Linear : wgpu::FilterMode::Nearest;

  wgpu::SamplerDescriptor descriptor;
  descriptor.addressModeU = address_mode;
  descriptor.addressModeV = address_mode;
  descriptor.addressModeW = address_mode;
  descriptor.magFilter = filter;
  descriptor.minFilter = filter;
  descriptor.mipmapFilter = options.mipmap ? wgpu::MipmapFilterMode::Linear
                                           : wgpu::MipmapFilterMode::Nearest;

  // WebGPU allows anisotropy only where every filter is linear.
  descriptor.maxAnisotropy = (options.filter && options.mipmap) ? 16 : 1;
  it->second = device_.CreateSampler(&descriptor);
  return it->second;
}

bool WebGpuBackend::ValidateThread(std::string_view what) const {
  if (emscripten_is_main_runtime_thread()) {
    return true;
  }
  LOG(ERROR) << what
             << " failed: the WebGPU backend is only used on the browser's "
                "main thread";
  return false;
}

void WebGpuBackend::LogUnsupported(std::string_view what) const {
  LOG(ERROR) << "The WebGPU backend doesn't support " << what << " yet";
}

//------------------------------------------------------------------------------
// Pending writes
//------------------------------------------------------------------------------

WebGpuPendingWrite::~WebGpuPendingWrite() {
  backend_->pending_writes_.erase(this);
}

void WebGpuPendingWrite::MarkPendingWrite() {
  backend_->pending_writes_.insert(this);
}

void WebGpuBackend::DestroyAfterFrame(wgpu::Buffer buffer, int64_t size) {
  after_frame_buffers_.push_back(std::move(buffer));
  after_frame_bytes_ += size;
  if (!in_frame_) {
    DoAfterFrame();
  }
}

void WebGpuBackend::DestroyAfterFrame(wgpu::Texture texture, int64_t size) {
  after_frame_textures_.push_back(std::move(texture));
  after_frame_bytes_ += size;
  if (!in_frame_) {
    DoAfterFrame();
  }
}

void WebGpuBackend::ReleaseAfterFrame(absl::AnyInvocable<void() &&> release) {
  after_frame_releases_.push_back(std::move(release));
  if (!in_frame_) {
    DoAfterFrame();
  }
}

void WebGpuBackend::RegisterMeshPool(WebGpuMeshPoolBuffers* buffers) {
  absl::MutexLock lock(&mesh_pools_mutex_);
  mesh_pools_.insert(buffers);
}

void WebGpuBackend::UnregisterMeshPool(WebGpuMeshPoolBuffers* buffers) {
  absl::MutexLock lock(&mesh_pools_mutex_);
  mesh_pools_.erase(buffers);
}

void WebGpuBackend::DoAfterFrame() {
  // Releases go first, as one may destroy more (a binding data factory's last
  // slot releases the factory, which destroys its buffers).
  std::vector<absl::AnyInvocable<void() &&>> releases =
      std::exchange(after_frame_releases_, {});
  for (absl::AnyInvocable<void() &&>& release : releases) {
    std::move(release)();
  }
  for (wgpu::Buffer& buffer : after_frame_buffers_) {
    buffer.Destroy();
  }
  for (wgpu::Texture& texture : after_frame_textures_) {
    texture.Destroy();
  }
  after_frame_buffers_.clear();
  after_frame_textures_.clear();
  AddAllocatedBytes(-after_frame_bytes_);
  after_frame_bytes_ = 0;
}

void WebGpuBackend::WritePending(const wgpu::CommandEncoder& encoder) {
  for (WebGpuPendingWrite* write : pending_writes_) {
    write->WritePending(queue_, encoder);
  }
  pending_writes_.clear();
  absl::MutexLock lock(&mesh_pools_mutex_);
  for (WebGpuMeshPoolBuffers* mesh_pool : mesh_pools_) {
    mesh_pool->WritePending(queue_);
  }
}

//------------------------------------------------------------------------------
// Properties
//------------------------------------------------------------------------------

FrameDimensions WebGpuBackend::GetFrameDimensions(RenderInternal) const {
  return DoGetFrameDimensions();
}

FrameDimensions WebGpuBackend::DoGetFrameDimensions() const {
  absl::MutexLock lock(&frame_mutex_);
  return frame_dimensions_;
}

bool WebGpuBackend::CanFilter(RenderInternal, TextureFormat format) const {
  switch (format) {
    case TextureFormat::kRgba8Srgb:
    case TextureFormat::kRgba8:
    case TextureFormat::kRg8:
    case TextureFormat::kR8:

    // Held as RGBA8Unorm (see GetWebGpuFormat()).
    case TextureFormat::kRgba4:
      return true;

    // Sampled through its copy (see WebGpuRenderTarget), which is filterable.
    case TextureFormat::kDepth:
      return true;
  }
  return false;
}

//------------------------------------------------------------------------------
// Factory methods
//------------------------------------------------------------------------------

Texture* WebGpuBackend::CreateTexture(RenderInternal, ResourceEntry entry,
                                      DataVolatility volatility, int width,
                                      int height, const SamplerOptions& options,
                                      TextureFormat format) {
  if (!ValidateThread("Creating a texture") ||
      !ValidateSamplerOptions(options, width, height)) {
    return nullptr;
  }
  return WebGpuTexture::Create(std::move(entry), this, volatility, width,
                               height, options, format);
}

TextureArray* WebGpuBackend::CreateTextureArray(
    RenderInternal, ResourceEntry entry, DataVolatility volatility, int count,
    int width, int height, const SamplerOptions& options,
    TextureFormat format) {
  if (!ValidateThread("Creating a texture array") ||
      !ValidateSamplerOptions(options, width, height)) {
    return nullptr;
  }
  return WebGpuTextureArray::Create(std::move(entry), this, volatility, count,
                                    width, height, options, format);
}

VolumeTexture* WebGpuBackend::CreateVolumeTexture(
    RenderInternal, ResourceEntry entry, DataVolatility volatility, int width,
    int height, int depth, const SamplerOptions& options,
    TextureFormat format) {
  if (!ValidateThread("Creating a volume texture") ||
      !ValidateSamplerOptions(options, width, height)) {
    return nullptr;
  }
  return WebGpuVolumeTexture::Create(std::move(entry), this, volatility, width,
                                     height, depth, options, format);
}

RenderTarget* WebGpuBackend::CreateRenderTarget(RenderInternal,
                                                ResourceEntry entry,
                                                TextureFormat format,
                                                const RenderTargetSize& size,
                                                int width, int height,
                                                const SamplerOptions& options) {
  if (!ValidateThread("Creating a render target") ||
      !ValidateSamplerOptions(options, width, height)) {
    return nullptr;
  }
  return WebGpuRenderTarget::Create(std::move(entry), this, format, size, width,
                                    height, options);
}

std::unique_ptr<ShaderCode> WebGpuBackend::CreateShaderCode(RenderInternal,
                                                            const void* code,
                                                            int64_t code_size) {
  if (!ValidateThread("Creating shader code")) {
    return nullptr;
  }
  return WebGpuShaderCode::Create(this, code, code_size);
}

std::unique_ptr<BindingLayout> WebGpuBackend::CreateBindingLayout(
    RenderInternal, absl::Span<const Binding> bindings) {
  if (!ValidateThread("Creating a binding layout")) {
    return nullptr;
  }
  return WebGpuBindingLayout::Create(this, bindings);
}

std::unique_ptr<RenderPass> WebGpuBackend::CreatePass(
    RenderInternal, const RenderPassConfig& config, int pass_order) {
  if (!ValidateThread("Creating a pass")) {
    return nullptr;
  }
  return WebGpuPass::Create(this, config, pass_order);
}

std::unique_ptr<RenderView> WebGpuBackend::CreateView(
    RenderInternal, RenderPass* pass, BindingLayout* binding_layout,
    int view_order) {
  if (!ValidateThread("Creating a view")) {
    return nullptr;
  }
  return WebGpuView::Create(
      pass, static_cast<WebGpuBindingLayout*>(binding_layout), view_order);
}

std::unique_ptr<RenderPipeline> WebGpuBackend::CreatePipeline(
    RenderInternal, BindingLayout* binding_layout,
    const VertexType* vertex_type, absl::Span<const Binding> bindings,
    ShaderCode* vertex_shader, ShaderCode* fragment_shader,
    const MaterialConfig& config) {
  if (!ValidateThread("Creating a pipeline")) {
    return nullptr;
  }
  return WebGpuRenderPipeline::Create(
      this, static_cast<WebGpuBindingLayout*>(binding_layout), vertex_type,
      bindings, static_cast<WebGpuShaderCode*>(vertex_shader),
      static_cast<WebGpuShaderCode*>(fragment_shader), config, kFrameKind);
}

std::unique_ptr<RenderBuffer> WebGpuBackend::CreateVertexBuffer(
    RenderInternal, DataVolatility volatility, int vertex_size,
    int vertex_capacity) {
  if (!ValidateThread("Creating a vertex buffer")) {
    return nullptr;
  }
  return WebGpuRenderBuffer::Create(this, wgpu::BufferUsage::Vertex, volatility,
                                    vertex_size, vertex_capacity);
}

std::unique_ptr<RenderBuffer> WebGpuBackend::CreateIndexBuffer(
    RenderInternal, DataVolatility volatility, int index_capacity) {
  if (!ValidateThread("Creating an index buffer")) {
    return nullptr;
  }
  return WebGpuRenderBuffer::Create(this, wgpu::BufferUsage::Index, volatility,
                                    GetIndexSize(IndexType::kUint16),
                                    index_capacity);
}

std::unique_ptr<RenderBuffer> WebGpuBackend::CreateStorageBuffer(
    RenderInternal, DataVolatility volatility, int value_size, int capacity) {
  if (!ValidateThread("Creating a storage buffer")) {
    return nullptr;
  }

  // A storage buffer of MeshDraw values can be drawn from.
  return WebGpuRenderBuffer::Create(
      this, wgpu::BufferUsage::Storage | wgpu::BufferUsage::Indirect,
      volatility, value_size, capacity);
}

std::unique_ptr<MeshPoolBuffers> WebGpuBackend::CreateMeshPoolBuffers(
    RenderInternal, int vertex_size, IndexType index_type, int vertex_capacity,
    int index_capacity) {
  if (!ValidateThread("Creating a mesh pool")) {
    return nullptr;
  }
  return WebGpuMeshPoolBuffers::Create(this, vertex_size, index_type,
                                       vertex_capacity, index_capacity);
}

//------------------------------------------------------------------------------
// Rendering
//------------------------------------------------------------------------------

void WebGpuBackend::SetClearColor(RenderInternal, Pixel color) {
  // The frame is sRGB, so the clear color, as Vulkan takes it, is encoded as
  // the frame is written.
  clear_color_ = GetWebGpuClearColor(color);
}

void WebGpuBackend::SetDefaultBindings(RenderInternal,
                                       const DefaultBindings& defaults) {
  default_bindings_ = defaults;
}

bool WebGpuBackend::BeginFrame(RenderInternal,
                               absl::Span<RenderPass* const> passes) {
  in_frame_ = UpdateFrameSize();
  if (in_frame_) {
    frame_passes_.clear();
    for (RenderPass* pass : passes) {
      frame_passes_.push_back(static_cast<WebGpuPass*>(pass));
    }
  }
  return in_frame_;
}

bool WebGpuBackend::UpdateFrameSize() {
  int width = 0;
  int height = 0;
  if (emscripten_get_canvas_element_size(canvas_selector_.c_str(), &width,
                                         &height) !=
      EMSCRIPTEN_RESULT_SUCCESS) {
    LOG(ERROR) << "Failed to read the size of the canvas \"" << canvas_selector_
               << "\"";
    return false;
  }
  if (width <= 0 || height <= 0) {
    LOG_FIRST_N(WARNING, 1) << "The canvas \"" << canvas_selector_
                            << "\" has no size, so no frame is drawn";
    return false;
  }
  bool resized = false;
  {
    absl::MutexLock lock(&frame_mutex_);
    if (frame_dimensions_.width != width ||
        frame_dimensions_.height != height) {
      frame_dimensions_ = {width, height};
      resized = true;
    }
  }
  if (resized) {
    ResizeFrame(width, height);
  }
  return true;
}

void WebGpuBackend::ResizeFrame(int width, int height) {
  wgpu::SurfaceConfiguration config;
  config.device = device_;
  config.format = kCanvasFormat;
  config.usage =
      wgpu::TextureUsage::RenderAttachment | wgpu::TextureUsage::CopyDst;
  config.width = static_cast<uint32_t>(width);
  config.height = static_cast<uint32_t>(height);
  config.alphaMode = wgpu::CompositeAlphaMode::Opaque;
  surface_.Configure(&config);

  DestroyFrameTextures();
  frame_color_ =
      CreateWebGpuDrawTexture(device_, kFrameFormat, width, height,
                              kSampleCount, wgpu::TextureUsage::None);
  frame_depth_ =
      CreateWebGpuDrawTexture(device_, kWebGpuDepthFormat, width, height,
                              kSampleCount, wgpu::TextureUsage::None);
  frame_texture_ = CreateWebGpuDrawTexture(device_, kFrameFormat, width, height,
                                           1, wgpu::TextureUsage::CopySrc);
  frame_color_view_ = frame_color_.CreateView();
  frame_depth_view_ = frame_depth_.CreateView();
  frame_texture_view_ = frame_texture_.CreateView();
}

void WebGpuBackend::DestroyFrameTextures() {
  if (frame_color_ == nullptr) {
    return;
  }
  frame_color_view_ = nullptr;
  frame_depth_view_ = nullptr;
  frame_texture_view_ = nullptr;
  frame_color_.Destroy();
  frame_depth_.Destroy();
  frame_texture_.Destroy();
}

void WebGpuBackend::Draw(RenderInternal, RenderView* view,
                         RenderPipeline* pipeline, BindingData* material_data,
                         BindingData* instance_data, RenderBuffer* vertices,
                         RenderBuffer* indices) {
  FrameDraw draw = {
      .pipeline = GetPassPipeline(pipeline, GetPassKind(view)),
      .view_group = GetViewGroup(view),
      .material_group = GetBindGroup(material_data),
      .instance_group = GetBindGroup(instance_data),
      .vertices = GetBuffer(vertices),
      .indices = GetBuffer(indices),
      .draw = {.index_count = static_cast<uint32_t>(indices->GetSize())},
  };
  if (draw.CanDraw()) {
    frame_draws_[view->GetPass()][view->GetOrder()].push_back(std::move(draw));
  }
}

void WebGpuBackend::Draw(RenderInternal, RenderView* view,
                         absl::Span<const DrawCommand> commands) {
  // Draws before the first pipeline command use that pipeline, as Vulkan's do.
  auto first_pipeline = std::find_if(
      commands.begin(), commands.end(), [](const DrawCommand& command) {
        return command.type == DrawCommand::Type::kPipeline;
      });
  if (first_pipeline == commands.end()) {
    return;
  }

  // Each command changes `state`, which each draw is a copy of. A pipeline
  // that can't be made for the view's pass (which was logged) draws nothing
  // until the next.
  const WebGpuPassKind& kind = GetPassKind(view);
  FrameDraw state = {
      .pipeline = GetPassPipeline(first_pipeline->pipeline, kind),
      .view_group = GetViewGroup(view),
  };
  std::vector<FrameDraw>& draws =
      frame_draws_[view->GetPass()][view->GetOrder()];
  for (const DrawCommand& command : commands) {
    switch (command.type) {
      case DrawCommand::Type::kPipeline:
        state.pipeline = GetPassPipeline(command.pipeline, kind);
        break;
      case DrawCommand::Type::kVertices:
        state.vertices = GetBuffer(command.buffer);
        state.vertex_pool = nullptr;
        break;
      case DrawCommand::Type::kIndices:
        state.indices = GetBuffer(command.buffer);
        state.index_format = wgpu::IndexFormat::Uint16;
        state.index_pool = nullptr;
        break;
      case DrawCommand::Type::kMeshPool: {
        auto* buffers =
            static_cast<WebGpuMeshPoolBuffers*>(command.mesh_pool_buffers);
        state.vertices = nullptr;
        state.indices = nullptr;
        state.vertex_pool = buffers->GetBuffers();
        state.index_pool = state.vertex_pool;
        state.index_format = buffers->GetIndexFormat();
        break;
      }
      case DrawCommand::Type::kMaterialData:
        state.material_group = GetBindGroup(command.binding_data);
        break;
      case DrawCommand::Type::kInstanceData:
        state.instance_group = GetBindGroup(command.binding_data);
        break;
      case DrawCommand::Type::kScissor:
        state.scissor = command.rect;
        break;
      case DrawCommand::Type::kDraw:
        if (state.CanDraw()) {
          draws.emplace_back(state).draw = command.draw;
        }
        break;
      case DrawCommand::Type::kIndirect:
        if (state.CanDraw() && command.indirect.count > 0 &&
            ValidateIndirect(command.indirect)) {
          FrameDraw& draw = draws.emplace_back(state);
          draw.indirect = GetBuffer(command.indirect.draws);
          draw.indirect_first = command.indirect.first;
          draw.indirect_count = command.indirect.count;
          draw.indirect_stride =
              static_cast<uint32_t>(command.indirect.draws->GetValueSize());
        }
        break;
      case DrawCommand::Type::kReset:
        // As in Vulkan, what is bound is kept, and the scissor reset.
        state.scissor.reset();
        break;
    }
  }
}

void WebGpuBackend::EncodeDraws(const wgpu::RenderPassEncoder& pass,
                                const RenderPass* frame_pass,
                                FrameDimensions size) {
  auto it = frame_draws_.find(frame_pass);
  if (it == frame_draws_.end()) {
    return;
  }
  const FrameDraw none;
  const FrameDraw* last = &none;
  WebGpuScissor scissor = GetWebGpuScissor(std::nullopt, size);
  const wgpu::Buffer* last_vertices = &none.vertices;
  const wgpu::Buffer* last_indices = &none.indices;
  for (const auto& [order, draws] : it->second) {
    for (const FrameDraw& draw : draws) {
      // Each call reaches JavaScript, so state is only set as it changes. A
      // mesh pool's buffers are read now, after any growth was applied.
      if (draw.pipeline.Get() != last->pipeline.Get()) {
        pass.SetPipeline(draw.pipeline);
      }
      if (const WebGpuScissor next = GetWebGpuScissor(draw.scissor, size);
          next != scissor) {
        pass.SetScissorRect(next.x, next.y, next.width, next.height);
        scissor = next;
      }
      if (draw.view_group.Get() != last->view_group.Get()) {
        pass.SetBindGroup(0, draw.view_group);
      }
      if (draw.material_group.Get() != last->material_group.Get()) {
        pass.SetBindGroup(1, draw.material_group);
      }
      if (draw.instance_group.Get() != last->instance_group.Get()) {
        pass.SetBindGroup(2, draw.instance_group);
      }
      const wgpu::Buffer* vertices = draw.vertex_pool != nullptr
                                         ? &draw.vertex_pool->vertices
                                         : &draw.vertices;
      const wgpu::Buffer* indices = draw.index_pool != nullptr
                                        ? &draw.index_pool->indices
                                        : &draw.indices;
      if (vertices->Get() != last_vertices->Get()) {
        pass.SetVertexBuffer(0, *vertices);
      }

      // An index buffer is only ever read with one index format.
      if (indices->Get() != last_indices->Get()) {
        pass.SetIndexBuffer(*indices, draw.index_format);
      }
      if (draw.indirect != nullptr) {
        // With indirect-first-instance, which the device has, each draw's
        // first instance is its own.
        uint64_t offset = uint64_t{draw.indirect_first} * draw.indirect_stride;
        for (uint32_t i = 0; i < draw.indirect_count; ++i) {
          pass.DrawIndexedIndirect(draw.indirect, offset);
          offset += draw.indirect_stride;
        }
      } else {
        pass.DrawIndexed(draw.draw.index_count, 1, draw.draw.index_offset,
                         draw.draw.vertex_offset, draw.draw.first_instance);
      }
      last = &draw;
      last_vertices = vertices;
      last_indices = indices;
    }
  }
}

void WebGpuBackend::ClearFrameDraws() {
  // A pass and view order drawn this frame keep their vector's capacity for
  // the next. One not drawn in this frame (as a destroyed pass) is removed.
  for (auto& [pass, view_draws] : frame_draws_) {
    std::erase_if(view_draws,
                  [](const auto& entry) { return entry.second.empty(); });
    for (auto& [order, draws] : view_draws) {
      draws.clear();
    }
  }
  absl::erase_if(frame_draws_,
                 [](const auto& entry) { return entry.second.empty(); });
}

void WebGpuBackend::EndFrame(RenderInternal) { DoEndFrame(nullptr, 0); }

std::unique_ptr<Image> WebGpuBackend::EndFrameAndReadImage(RenderInternal) {
  const FrameDimensions frame = DoGetFrameDimensions();
  const int row_bytes =
      static_cast<int>(AlignUp(int64_t{frame.width} * 4, kCopyRowAlignment));
  const int64_t buffer_size = int64_t{row_bytes} * frame.height;
  wgpu::BufferDescriptor descriptor;
  descriptor.usage = wgpu::BufferUsage::MapRead | wgpu::BufferUsage::CopyDst;
  descriptor.size = static_cast<uint64_t>(buffer_size);
  wgpu::Buffer buffer = device_.CreateBuffer(&descriptor);
  DoEndFrame(buffer, row_bytes);

  bool mapped = false;
  wgpu::Future future = buffer.MapAsync(
      wgpu::MapMode::Read, 0, static_cast<size_t>(buffer_size),
      wgpu::CallbackMode::WaitAnyOnly,
      [&mapped](wgpu::MapAsyncStatus status, wgpu::StringView message) {
        if (status == wgpu::MapAsyncStatus::Success) {
          mapped = true;
        } else {
          LOG(ERROR) << "Failed to map the frame read back: "
                     << std::string_view(message);
        }
      });
  if (!Wait(future, "the frame to be read back") || !mapped) {
    buffer.Destroy();
    return nullptr;
  }

  // The canvas is opaque, so the image is too.
  const uint8_t* src =
      static_cast<const uint8_t*>(buffer.GetConstMappedRange());
  auto image = std::make_unique<Image>(frame.width, frame.height);
  Pixel* dst = image->Edit().ModifyPixels();
  for (int y = 0; y < frame.height; ++y) {
    const uint8_t* row = src + int64_t{y} * row_bytes;
    for (int x = 0; x < frame.width; ++x, row += 4, ++dst) {
      *dst = Pixel(row[0], row[1], row[2]);
    }
  }
  buffer.Unmap();
  buffer.Destroy();
  return image;
}

void WebGpuBackend::DoEndFrame(const wgpu::Buffer& read_buffer,
                               int read_row_bytes) {
  const FrameDimensions frame = DoGetFrameDimensions();
  const wgpu::Extent3D frame_size = {static_cast<uint32_t>(frame.width),
                                     static_cast<uint32_t>(frame.height), 1};

  // New and resized render targets are cleared as their changes are written,
  // before the passes, which are encoded in order, before the frame.
  wgpu::CommandEncoder encoder = device_.CreateCommandEncoder();
  WritePending(encoder);
  for (WebGpuPass* pass : frame_passes_) {
    pass->Encode(encoder, *depth_copy_,
                 [this, pass](const wgpu::RenderPassEncoder& render_pass,
                              FrameDimensions size) {
                   EncodeDraws(render_pass, pass, size);
                 });
  }
  wgpu::RenderPassColorAttachment color;
  color.view = frame_color_view_;
  color.resolveTarget = frame_texture_view_;
  color.loadOp = wgpu::LoadOp::Clear;
  color.storeOp = wgpu::StoreOp::Discard;
  color.clearValue = clear_color_;
  wgpu::RenderPassDepthStencilAttachment depth;
  depth.view = frame_depth_view_;
  depth.depthLoadOp = wgpu::LoadOp::Clear;
  depth.depthStoreOp = wgpu::StoreOp::Discard;
  depth.depthClearValue = 1.0f;
  wgpu::RenderPassDescriptor pass_descriptor;
  pass_descriptor.colorAttachmentCount = 1;
  pass_descriptor.colorAttachments = &color;
  pass_descriptor.depthStencilAttachment = &depth;
  wgpu::RenderPassEncoder pass = encoder.BeginRenderPass(&pass_descriptor);
  EncodeDraws(pass, nullptr, frame);
  pass.End();
  ClearFrameDraws();
  frame_passes_.clear();

  // The canvas has a new texture after every return to the browser, so it is
  // only taken here, as the frame is copied into it.
  wgpu::SurfaceTexture canvas;
  surface_.GetCurrentTexture(&canvas);
  wgpu::TexelCopyTextureInfo source;
  source.texture = frame_texture_;
  if (canvas.status == wgpu::SurfaceGetCurrentTextureStatus::SuccessOptimal ||
      canvas.status ==
          wgpu::SurfaceGetCurrentTextureStatus::SuccessSuboptimal) {
    wgpu::TexelCopyTextureInfo destination;
    destination.texture = canvas.texture;
    encoder.CopyTextureToTexture(&source, &destination, &frame_size);
  } else {
    LOG(ERROR) << "Failed to get the canvas's texture ("
               << static_cast<int>(canvas.status) << ")";

    // The next frame configures the canvas again.
    absl::MutexLock lock(&frame_mutex_);
    frame_dimensions_ = {0, 0};
  }
  if (read_buffer != nullptr) {
    wgpu::TexelCopyBufferInfo destination;
    destination.buffer = read_buffer;
    destination.layout.bytesPerRow = static_cast<uint32_t>(read_row_bytes);
    destination.layout.rowsPerImage = static_cast<uint32_t>(frame.height);
    encoder.CopyTextureToBuffer(&source, &destination, &frame_size);
  }
  wgpu::CommandBuffer commands = encoder.Finish();
  queue_.Submit(1, &commands);
  in_frame_ = false;
  ++frames_ended_;
  DoAfterFrame();
  LimitFramesInFlight();
}

void WebGpuBackend::LimitFramesInFlight() {
  frames_in_flight_.push_back(queue_.OnSubmittedWorkDone(
      wgpu::CallbackMode::WaitAnyOnly,
      [](wgpu::QueueWorkDoneStatus, wgpu::StringView) {}));
  while (static_cast<int>(frames_in_flight_.size()) > kMaxFramesInFlight) {
    WaitForOldestFrame();
  }
}

bool WebGpuBackend::WaitForOldestFrame() {
  // A frame that isn't drawn in time (which is logged) is no longer waited
  // for: its future is dropped, as the next frame's wait covers it too.
  const bool drawn = Wait(frames_in_flight_.front(), "a frame to be drawn");
  frames_in_flight_.pop_front();
  return drawn;
}

}  // namespace gb
