# WebGPU render backend

`gb_render` draws in a browser. A new backend, `WebGpuBackend` in
`gb_render_webgpu`, implements `RenderBackend` on WebGPU, through Dawn's
bindings for Emscripten (the `emdawnwebgpu` port, which Emscripten 7.0.1 pins
to Dawn's release of 5 November 2026). A program creates it in place of
`VulkanBackend` and otherwise uses `gb_render` exactly as it does on Windows
and Linux: the same resources, materials, passes, draw lists, and pilot frame
saves. A web build converts every shader `gb_embed_shader` compiles to WGSL,
so a project's CMake doesn't change. ImGui draws with it, and render-check runs
as a page: by hand in a browser, and with its seven pilot scripts in headless
Chromium, in sessions and CI, saving frames as it does with Vulkan on Linux.
[Web support](../designs/web_support.md) is the design for the whole project,
with its scope and the decisions every feature shares, and
[Programs in the browser](programs_in_the_browser.md) is the feature this
builds on: pages, the frame wait, and `tools/run-program.sh` for pages.

`RenderBackend` and `gb_render`'s API don't change. On Windows and Linux,
gb_imgui's font atlas is clamped to its edge rather than to a transparent
border, which draws the same pixels, and render-check chooses its backend
through a small interface of its own. Nothing else changes there.

## Behavior

- `WebGpuBackend::Create()` makes a backend that draws into the page's canvas
  (`#canvas`, which SDL's window is). It blocks until the browser gives it a
  device, and fails, with an error, if there is none, or the device lacks
  `indirect-first-instance`, as `VulkanBackend` fails without its equivalent.
- The frame is the canvas's size, which SDL sets as the window is created and
  resized, read as each frame begins.
- Frames look as they do with Vulkan: the same colors (the frame is sRGB, as
  Vulkan's swap chain is), the same orientation and winding, multisampled with
  4 samples (Vulkan takes up to 8, so edges differ by a shade), and
  `EndFrameAndReadImage()` returns the same pixels.
- What WebGPU can't do, and what the backend does instead:
  - `kRgba4` textures are kept as `kRgba4` for the CPU (`Get()`, `Edit()`, and
    saving give back what was set), and expanded to 8 bits a channel for the
    GPU, which reads the same values.
  - Indirect draws are one call per draw, as on Vulkan without multi-draw.
    `IsMultiDrawSupported()` is false.
  - `kClampBorder` fails to create the texture, with an error naming
    `kClampEdge`. gb_imgui no longer uses it.
  - `RasterMode::kLine` fails to create the pipeline, with an error.
  - A vertex type with a 3-channel 8 or 16-bit attribute (`kI8Norm3`,
    `kU16Vec3`, and the like) fails to create the pipeline, with an error.
    WebGPU has no 3-channel vertex formats narrower than 32 bits.
- Limits that are lower than `gb_render`'s, each failing creation with an
  error: a texture array has at most the device's `maxTextureArrayLayers`
  (256 on SwiftShader; `gb_render` allows 2048), a binding index is at most
  499 (`kMaxBindingIndex` is 1023), and a pipeline has at most the device's
  `maxUniformBuffersPerShaderStage` constants bindings in each stage, across
  its three sets (12 by default).
- `CreateShaderCode()` takes WGSL text, which `gb_embed_shader` makes in a web
  build. A shader with an error fails to create, with the browser's message.
- Every WebGPU error the browser reports is logged as an error, so a pilot run
  fails on it, as one fails on a Vulkan validation error.
- The page exits once the program returns, after the backend is destroyed:
  the backend releases every WebGPU object it holds, without which the page's
  runtime stays alive.
- In a web build, `gb_embed_shader` compiles GLSL to SPIR-V with `glslc` as
  before, then converts it to WGSL with `spirv-opt` and `naga`, and embeds the
  WGSL. `tools/install-vulkan-sdk.sh` installs `spirv-opt`, and
  `tools/install-naga.sh` installs `naga`.
- render-check builds for the web, and `tools/run-program.sh --exe
  examples/render-check/bin/render_check.html --script ...` runs each of its
  scripts, as on Linux. CI does the same, and uploads the frames.

## Design

### Names

- `gb_render_webgpu`, in `src/gb/render/webgpu`, beside `gb_render_vulkan`.
  Its classes are `WebGpuBackend`, `WebGpuTexture`, and so on, and its files
  `webgpu_backend.cc` and so on, mirroring `Vulkan`. `Wgpu` would read as
  Dawn's own namespace (`wgpu::Texture`), and `Dawn` names one implementation,
  where the browser's WebGPU may be another's. Recommended: `WebGpu`.
- The files are named for the API, as `vulkan_` files are, not `web_`: `web_`
  names a platform's implementation of a portable interface, and this backend
  is a library of its own, chosen by the program.
- `CMake/GameBitsWgslBindings.cmake` renumbers a shader's bindings (see
  [Shaders](#shaders)). `GameBitsShaderBindings.cmake` would hide that it
  works on WGSL text.
- `tools/install-naga.sh`, beside `tools/install-vulkan-sdk.sh` and
  `tools/install-emsdk.sh`.
- render-check's `RenderCheckBackend`, in `render_check_backend.h`, is what
  render-check needs of a backend beyond `RenderBackend`.
  `vulkan_render_check_backend.cc` and `webgpu_render_check_backend.cc`
  implement it, named for the backend as the libraries are.
  `BackendSupport` says less, and `CheckedBackend` reads as the backend under
  check.
- gb_imgui's shaders move behind `imgui_shaders.h`, with the pasted SPIR-V in
  `gen_imgui_shaders.cc` (every platform but the web) and WGSL in
  `web_imgui_shaders.cc`. These are platform files in the usual sense: the
  build picks one.
- A depth target's *sampled copy* is the `r32float` texture that shaders
  sample it through (see [Depth targets](#depth-targets)).

### Shaders

A web build of `gb_embed_shader` runs four steps, all in its one custom
command, so a project's CMake doesn't change:

```
glslc -Werror -MD -MF <out>.d -o <out>.spv <in>
spirv-opt --split-combined-image-sampler <out>.spv -o <out>.split.spv
naga --validate 0 <out>.split.spv <out>.raw.wgsl
cmake -DINPUT=<out>.raw.wgsl -DOUTPUT=<out>.bound.wgsl \
  -P GameBitsWgslBindings.cmake
naga <out>.bound.wgsl <out>.wgsl
```

and embeds `<out>.wgsl` with `gb_embed_data`, as the SPIR-V is embedded
elsewhere. The tools are found as `glslc` is: `spirv-opt` beside `glslc` in
the Vulkan SDK, and `naga` on the `PATH`. A web build without them fails to
configure where a shader is embedded, with a message naming the install
script.

**Binding numbers.** WGSL gives a texture and its sampler a binding each,
where GLSL's combined image sampler is one. A binding's WGSL number depends
only on its own GLSL number `n`: a sampler is at `2n + 1`, and everything else
(a texture, constants, or a storage buffer) at `2n`. Every shader of a
pipeline agrees, whatever else each declares, and the backend computes the
same numbers from a `Binding`'s index alone.

`spirv-opt --resolve-binding-conflicts` can't do this: it numbers by what each
shader declares, so `pass_mist.frag` (only binding 1) and `pass_water.frag`
(bindings 0 and 1) would put `world_depth` at different numbers. Instead,
`naga` converts without validation (`--validate 0`), which leaves a texture
and its sampler on one binding, `GameBitsWgslBindings.cmake` renumbers each
`@binding(n)` by the type of the `var` that follows it (`sampler` or
`sampler_comparison`, or anything else), and `naga` reads the result back,
validating it, and writes it out again (which, unlike validating alone,
prints nothing). The script is about 50 lines of CMake, so the conversion
needs no tool beyond those the design names.

What else the conversion does, checked on render-check's shaders:
- `naga` flips `gl_Position.y` (its default, `--keep-coordinate-space`
  unset), so a GLSL shader written for Vulkan's clip space draws the right way
  up. The frame's pixels are where Vulkan puts them, and so is
  `gl_FragCoord`.
- `gl_InstanceIndex` becomes `instance_index`, which includes the first
  instance, as in Vulkan.
- Entry points are `main`.

gb_imgui's two shaders are converted by the same steps from
`assets/shaders/imgui_shader.vert` and `.frag` (the sources of the pasted
SPIR-V), and pasted into `web_imgui_shaders.cc` as raw string literals, with a
comment giving the commands, so gb_imgui still needs no tools to build.

**Brittleness:** the renumbering reads `naga`'s WGSL text, so a `naga` that
writes bindings differently breaks it. `naga` is pinned, the second `naga`
validates the result, and a mismatch between a shader and the backend's
layout is a pipeline error in the first page run. A WGSL shader written by
hand for `CreateShaderCode()` must number its bindings the same way, which
`WebGpuBackend`'s class comment says.

### WebGpuBackend

```
class WebGpuBackend final : public RenderBackend {
 public:
  // OPTIONAL: The CSS selector of the canvas to draw into.
  static inline constexpr const char* kKeyCanvasSelector = "CanvasSelector";
  static GB_CONTEXT_CONSTRAINT_NAMED_DEFAULT(
      kConstraintCanvasSelector, kInOptional, std::string,
      kKeyCanvasSelector, "#canvas");
  // SCOPED: This backend instance.
  static GB_CONTEXT_CONSTRAINT(kConstraintBackend, kScoped, WebGpuBackend);
  using Contract =
      ContextContract<kConstraintCanvasSelector, kConstraintBackend>;

  // Creates the backend, waiting for the browser's adapter and device. Returns
  // null, having logged why, if there is no device with what gb_render needs.
  // Call it from main(), in a page linked with JSPI, on the browser's main
  // thread.
  static std::unique_ptr<WebGpuBackend> Create(Contract contract);

  // Bytes of GPU memory in the buffers and textures the backend holds.
  int64_t GetAllocatedBytes() const;

  // RenderBackend overrides...
};
```

- `gb_render_webgpu` is built only in a web build (`if (EMSCRIPTEN)` in
  `src/gb/render/CMakeLists.txt`), as `gb_render_vulkan` is built only where
  there is Vulkan. Its CMake adds `--use-port=emdawnwebgpu` to its compile and
  link options, as `PUBLIC`, so whatever links it gets the bindings. The port
  is downloaded from GitHub the first time, into the Emscripten SDK's cache.
- **Header:** Dawn's `webgpu_cpp.h`. Its handles release their object when
  destroyed and are reference counted, so nothing is released by hand, its
  enums and flags are typed, and its callbacks are lambdas. It is said not to
  be stable, but Emscripten pins it, so a change only arrives with a new
  Emscripten, as compile errors. The C header (`webgpu.h`) would need a
  `wgpu*Release()` for every object, by hand. The experiments below used
  `webgpu_cpp.h`.
- **No SDL part.** `VulkanBackend` needs `VulkanWindow` for a surface and for
  size changes. Here the surface comes from the canvas's selector
  (`EmscriptenSurfaceSourceCanvasHTMLSelector`), and the size from
  `emscripten_get_canvas_element_size()` as each frame begins, so there is
  nothing to adapt from SDL and no size callback (nor a message dispatcher to
  deliver it, which in render-check is a thread).
- **Creation:** an instance with `TimedWaitAny`; an adapter and a device,
  each requested with `CallbackMode::WaitAnyOnly` and waited for with
  `Instance::WaitAny()` and a timeout (`kWaitTimeoutSecs`, 10). The device
  requires `indirect-first-instance`, and takes `float32-filterable` where the
  adapter has it, and the adapter's `maxTextureArrayLayers`,
  `maxBufferSize`, and `maxStorageBufferBindingSize`, so `gb_render`'s limits
  hold where the adapter allows. Its uncaptured error callback logs each error
  as `LOG(ERROR)`, and its lost callback logs why the device was lost.
- **Waits** are `Instance::WaitAny()` with the timeout, which with JSPI
  returns to the browser until the future is ready. They are for the adapter,
  the device, a frame read back, and creating shader code and pipelines (see
  [Pipelines](#pipelines)). While one waits, the browser runs its handlers,
  SDL's included, which only queue events.
- **Threads:** WebGPU objects belong to the thread that made the device, the
  browser's main thread. The backend's own state is guarded by mutexes as
  `VulkanBackend`'s is, so its factory methods are thread-safe in the sense
  `RenderBackend` asks. In a web build with threads, a factory method called
  on any other thread logs an error and returns null, rather than touching
  WebGPU there. Nothing checks a build with threads (*Threads in the browser*
  in the backlog).
- **Destruction** releases every object, the device last. A page whose
  program returns with WebGPU objects still held never exits (see
  [To confirm](#to-confirm)).

**Brittleness:** a program must create the backend from `main()`'s thread in
a page linked with JSPI. Both are true of every page `gb_add_win_executable`
makes. A program that creates it elsewhere fails at once, in its first run.

### Resources and updates

WebGPU orders `Queue::WriteBuffer()` and `Queue::WriteTexture()` with the
submissions around them: a write made after frame N is submitted doesn't
change what frame N reads. So the Vulkan backend's per-frame copies of
`kPerFrame` resources, its host buffers, and its garbage collector all go:
- **Buffers** (`WebGpuRenderBuffer`, one class for vertices, indices,
  constants, and storage): one GPU buffer, and a CPU copy, which keeps the
  bytes around a write that isn't 4-byte aligned, as `WriteBuffer()` writes
  whole 4-byte words. `Set()`, `SetRange()`, `Clear()`, and `Edit()` change
  the CPU copy and mark the range, and each frame that is ended writes the
  marked ranges with `WriteBuffer()`. A `kStaticWrite` buffer writes at once
  with `WriteBuffer()`, so its partial writes always succeed (Vulkan's can
  fail while the buffer is in use). Storage buffers have `Storage | Indirect |
  CopyDst` usage, so a storage buffer of `MeshDraw` can be drawn from.
- **Textures** (`WebGpuTexture`, `WebGpuTextureArray`, `WebGpuVolumeTexture`,
  sharing `WebGpuTexels`, as the Vulkan ones share `VulkanTexels`): one GPU
  texture, and a CPU copy unless `kStaticWrite`. Updates mark regions, and each
  frame that is ended writes them with `WriteTexture()`, then each mip level
  generated on the CPU with `GenerateMipmaps()` (`gb/render/mipmaps.h`), as
  Vulkan does. Formats: `kRgba8Srgb` is `rgba8unorm-srgb`, `kRgba8`
  `rgba8unorm`, `kRg8` `rg8unorm`, `kR8` `r8unorm`, and `kRgba4` is
  `rgba8unorm`, its texels expanded (each 4 bits `v` to `v * 17`) as they are
  written. A texture array's view is always `2d-array`, even with one layer.
- **Samplers**, cached by options as Vulkan's are: filter is linear or
  nearest for magnification and minification, and the mip filter linear with
  mipmaps; address modes `repeat`, `mirror-repeat`, and `clamp-to-edge`;
  no `lodMaxClamp`, as the view holds only the texture's own mip levels (which
  stop at the tile size's). Anisotropy is 16
  where every filter is linear (a filtered, mipmapped texture), and otherwise
  1, as WebGPU allows nothing else. `kClampBorder` fails (see
  [The gaps](#the-gaps)).
- **Release:** a resource's destructor writes its pending changes, and gives
  its texture or buffer to the backend, which calls `Destroy()` on it once the
  frame being drawn is submitted, as a draw gathered in the frame may use it.
  `Destroy()` frees the GPU memory once work already submitted is done, so
  memory doesn't wait for JavaScript's garbage collector.
- `GetAllocatedBytes()` adds and subtracts each buffer's and texture's size
  as it is created and destroyed, which render-check shows where Vulkan shows
  VMA's total.

**Brittleness:** `Destroy()` is safe only because it waits for the frame's
submit, after which nothing recorded can use the resource. A later change that
records work outside a frame (such as uploads on another thread) must keep a
destroyed resource out of it.
The class comment says so.

### Bindings

Each `BindingSet` is a bind group (`kView` 0, `kMaterial` 1, `kInstance` 2),
within WebGPU's limit of 4. `WebGpuBindingLayout` makes a bind group layout
per set from the `Binding`s, numbered as in [Shaders](#shaders), visible in
the stages of the binding's `shader_types`:

| Binding | WGSL bindings | Layout entry |
|---|---|---|
| `kConstants` at `n` | `2n` | uniform buffer |
| `kStorageBuffer` at `n` | `2n` | read-only storage buffer |
| `kTexture` at `n` | `2n`, `2n + 1` | `float` 2D texture, `filtering` sampler |
| `kTextureArray` at `n` | `2n`, `2n + 1` | `float` 2D array texture, `filtering` sampler |
| `kVolumeTexture` at `n` | `2n`, `2n + 1` | `float` 3D texture, `filtering` sampler |

- Every texture binding is `float` with a `filtering` sampler, which a
  nearest sampler also fits, so a layout never depends on what is bound. Every
  color format is filterable, and depth targets are sampled through their
  sampled copy (see [Depth targets](#depth-targets)).
- Constants work as in Vulkan's `VulkanBindingDataFactory`: binding data
  takes a slot in a group's uniform buffers, aligned to
  `minUniformBufferOffsetAlignment` (256), with as many slots as fit
  `maxUniformBufferBindingSize` (64 KiB). Its bind group's entries are at its
  slot's offset, so it needs no dynamic offset. Constants are written into
  their slot, so changing them never changes the bind group. A slot never
  moves, and buffers never grow: a factory with no free slot adds a buffer,
  so no bind group is ever made again for its constants.
- `WebGpuBindingData` holds one bind group, made when it is first drawn, and
  again when a texture or storage buffer binding is set to another resource.
  A null texture or storage buffer is bound to its `DefaultBindings`
  resource. Textures and storage buffers never replace their GPU objects, so
  nothing else changes a bind group until a render target replaces its
  texture as it is resized (CL7), which a version number on the target will
  mark, as Vulkan's descriptor sets track theirs.
- Limits, each failing the layout or pipeline with an error: a binding index
  above 499 (WebGPU numbers bindings below `maxBindingsPerBindGroup`, 1000),
  and more constants, storage buffer, or texture bindings in a stage, across
  a pipeline's three sets, than the device allows
  (`maxUniformBuffersPerShaderStage`, 12 by default,
  `maxStorageBuffersPerShaderStage`, 8, and the smaller of
  `maxSampledTexturesPerShaderStage` and `maxSamplersPerShaderStage`, 16),
  which `WebGpuRenderPipeline` counts before WebGPU sees the layout.

**Brittleness:** the numbering is computed in two places, the CMake script
and `WebGpuBindingLayout`, which must agree. A unit test of the backend's
function (`GetWgslBinding()`) states it, and render-check's shaders exercise
every binding type through the script.

### Pipelines

`WebGpuRenderPipeline` keeps what `CreatePipeline()` was given and makes a
`wgpu::RenderPipeline` the first time it is drawn in each kind of pass, as
`VulkanRenderPipeline::Get(pass)` does, as WebGPU bakes into a pipeline the
formats it draws into and their sample count. The kind is the color format
(or none), whether there is depth and whether it is read-only, and the sample
count. A read-only depth pass needs its own pipeline, as WebGPU refuses one
that writes depth there, where Vulkan's backend already draws depth-writing
material types as test-only.
- From `MaterialConfig`: depth compare and write from `DepthMode` and
  `DepthTest`; cull mode; blend states as Vulkan's; color write mask from the
  color channels; depth bias (its constant rounded to an integer, as WebGPU's
  is). Front faces are `CCW`, as on Vulkan: the converted shader's y flip
  makes up for WebGPU's y-up clip space, so a triangle's winding on the
  screen is as on Vulkan (see [To confirm](#to-confirm)).
- Vertex attributes from `VertexType`, packed as Vulkan's are, each
  `ShaderValue` to its `VertexFormat`. 3-channel 8 and 16-bit values fail.
- A pass without a color target has no color targets in its pipelines;
  WebGPU accepts a fragment shader that writes color there, as Vulkan does.
- Creating a pipeline, or shader code, is wrapped in a validation error scope,
  waited for, so a failure returns null with the browser's message instead of
  a later uncaptured error. This happens once per pipeline and kind of pass.
  Creating pipelines before their first draw is the backlog's *Pipelines
  created before their first draw*.

**Brittleness:** none beyond Vulkan's: what the pipeline needs of the pass is
looked up at draw time, not remembered by the caller.

### Frames

```
BeginFrame:  read the canvas's size; if it changed, reconfigure the canvas
             and make the frame's textures again; false if it is zero.
EndFrame:    write marked buffers, textures, and mesh pools; clear new render
             targets; make bind groups again where needed.
             Encode each pass, in order, then the frame:
               frame color (4 samples, sRGB) and depth (4 samples),
               resolved into the frame texture (1 sample, sRGB).
             Copy the frame texture into the canvas's current texture.
             (EndFrameAndReadImage: copy the frame texture to a buffer.)
             Submit, and wait for the oldest frame while more than two are
             in flight.
             (EndFrameAndReadImage: map the buffer, wait, make the Image.)
```

- **Color.** The canvas is configured as `rgba8unorm` (every browser takes it;
  Windows prefers `bgra8unorm`, which costs Chrome a conversion it does
  anyway for presentation), with `RenderAttachment | CopyDst` usage. The
  frame is drawn into a multisampled `rgba8unorm-srgb` texture, resolved into
  the frame texture, also `rgba8unorm-srgb` (with `CopySrc` usage), which is
  copied into the canvas byte for byte (WebGPU copies between formats that
  differ only in sRGB).
  Shaders write linear color, which the sRGB targets encode, the clear color
  is given as Vulkan gives it (each channel over 255), and `kRgba8Srgb`
  textures are read decoded, so the bytes are Vulkan's. Resolving straight
  into an sRGB view of the canvas's texture does not work: on SwiftShader the
  canvas got the linear values. The copy costs one frame-sized copy a frame.
- **The canvas's texture** is taken in `EndFrame()`, just before it is copied
  into, and never kept: in Chromium, the canvas has a new, transparent
  texture after every return to the browser, whether it waited for an
  animation frame or only yielded with a `MessageChannel`. Every frame is drawn
  whole into the frame texture, so this changes nothing. A piloted run shows
  whichever frame was last copied when the browser draws the page.
- **Reading a frame** copies the frame texture (not the canvas's) to a
  buffer with `MapRead`, in the same submission, then waits for its map.
  Rows are 256-byte aligned, as copies need. Alpha is set opaque, as Vulkan's
  read back is.
- **Resize:** the canvas's size is read with
  `emscripten_get_canvas_element_size()` as each frame begins. A change
  reconfigures the canvas and makes the frame's textures again, and render
  targets that follow the frame resize then, as `RenderSystem` already does.
  `GetFrameDimensions()` is guarded by a mutex, as Vulkan's is.
- **Draws** are gathered by `Draw()` into a structure like
  `VulkanRenderState` (pass, view order, view, pipeline, material, buffers,
  instances, and draw lists' commands), and encoded in `EndFrame()`, in the
  same order. Scissors are set as Vulkan's are, and reset at each draw list's
  end.
- **Default bindings and the clear color** are kept as Vulkan keeps them.
- **Frames in flight:** at most two, as Vulkan's backend keeps. After each
  submit, the frame's end keeps the future of
  `Queue::OnSubmittedWorkDone()`, and while more than two are outstanding,
  waits for the oldest (`WaitAny()` with the backend's timeout, which works
  under JSPI). A wait that times out is logged and its future dropped, as the
  next frame's wait covers it. The backend waits for every frame in flight
  as it is destroyed. A page the browser paces never waits, as each frame
  is drawn before the next animation frame; a piloted page, which only yields
  between frames, otherwise submits faster than SwiftShader draws, and after
  about 300 frames without a read back, the next read back times out.

**Brittleness:** taking the canvas's texture anywhere but `EndFrame()` would
break in a piloted run, where the program yields between frames. It is only
used in one function, which says why.

### Depth targets

WebGPU can neither sample a `depth32float` texture through a `float` binding
(only `depth` or `unfilterable-float`, which take a different sampler and
WGSL type than `naga` writes for GLSL's `sampler2D`), nor resolve depth. So
each depth target is two textures:
- the depth texture, `depth32float`, that passes draw into, and
- its sampled copy, `r32float` (filterable with `float32-filterable`; where
  the device lacks it, `r16float`, which is filterable everywhere but holds
  about 3 decimal digits), which bind groups bind for it.

The sampled copy is written by a pass of its own, after each pass that writes
the depth target: a full-frame triangle whose fragment shader loads each
pixel's depth (`textureLoad`) and writes it to the copy. For a multisampled
pass, the same pass is the depth resolve: it loads the first sample of the
multisampled depth, as `RenderPassConfig` says a resolve does, and writes it
both to the depth target (`frag_depth`) and to its copy. The two WGSL shaders
are the backend's own, as strings in `webgpu_depth_copy.cc`.

`CanFilter(kDepth)` is true, so render-check's depth targets (created with
the default, filtered sampler options) work as they do on Vulkan.
- `DepthUse::kReadOnly`: the pass attaches the depth texture read-only (with
  a finite `depthClearValue`, which the browser requires even then), and
  samples its copy, which holds the same depth, so there is no hazard.
- A target sampled before the pass that draws it holds last frame's depth, as
  its copy is last frame's.
- Creating or resizing a depth target clears both textures.
- Cost: one full-frame pass for each pass that writes a depth target, each
  frame.

**Brittleness:** the copy must follow every write of the depth texture. Only
`EndFrame()`'s pass encoding writes it (passes and clears), in one function,
which adds the copy pass.

### Passes and render targets

- `WebGpuPass` keeps its config, and the textures it draws into: the
  targets' own, or for a multisampled pass, 4-sample color and depth textures
  of the targets' size, made again when they resize, which the pass resolves
  from (color with `resolveTarget`, depth with the resolve above).
- Load and store: color clears to the pass's clear color unless it keeps it;
  depth clears to 1, loads (`kKeep`), or is read-only (`kReadOnly`); a
  multisampled pass's multisampled color is discarded after the resolve, and
  its multisampled depth is stored for the depth resolve that follows.
- Passes are encoded in the order `BeginFrame()` gave them, then the frame,
  all in one command encoder, so a later pass samples what an earlier one drew
  this frame.
- `WebGpuRenderTarget` is a `WebGpuTexture` without a CPU copy, created with
  `RenderAttachment | TextureBinding` usage, in its color format, or as a depth
  target as above. Its sampler is a normal one. A new or resized target is
  cleared at the next `EndFrame()` by a pass that only clears it.

### Mesh pools and indirect draws

- `WebGpuMeshPoolBuffers` holds a vertex and an index buffer (`uint16` or
  `uint32`). `WriteMesh()` copies the data into a pending list, written at the
  next `EndFrame()` with `WriteBuffer()`, so a write is never more than a frame
  late, as on Vulkan. `Grow()` makes larger buffers at the next `EndFrame()`
  and copies the old contents in on the GPU (`CopyBufferToBuffer`, so the
  buffers have `CopySrc` usage), then writes what is pending.
- Reuse tickets are the number of frames ended: space freed while frame `N` is
  being built can be written again once frame `N` is submitted, as later writes
  are ordered after it. `CanReuse(ticket)` is true once a frame has ended
  since. The backend registers and unregisters pools as Vulkan's does.
- `DrawCommand::kIndirect` is a `DrawIndexedIndirect()` per draw, each at the
  next 20-byte `MeshDraw` in the storage buffer. With
  `indirect-first-instance`, which the backend requires, each draw's first
  instance is its own, as `gl_InstanceIndex` needs.

### The gaps

What WebGPU lacks, and what the backend does:

| Gap | Backend | Needed by |
|---|---|---|
| Clamp to border | Fails to create, with an error | Nothing, once gb_imgui clamps to the edge |
| Wireframe (`kLine`) | Fails to create the pipeline | Nothing |
| `kRgba4` | Expanded to `rgba8unorm` for the GPU | render-check's texture formats |
| Many indirect draws in one call | One call each | Nothing (one call each draws the same) |
| Multisampling other than 1 or 4 | Always 4 | render-check's passes (Vulkan uses up to 8) |
| `indirect-first-instance` missing | Fails to create the backend | render-check's mesh pools |
| Depth sampled or resolved | A sampled copy, written by a pass | render-check's passes |
| 3-channel 8 and 16-bit vertex values | Fails to create the pipeline | Nothing |

**gb_imgui's border.** It creates its font atlas with `kClampBorder` and a
transparent border. Its texture coordinates are always within the atlas (each
glyph's rectangle, and the white texel, with the atlas's padding around them),
and it samples without filtering, so no sample ever reaches the border, and
`kClampEdge` draws exactly the same pixels. gb_imgui changes to `kClampEdge`
on every platform, which render-check's `gui.txt` frames on Linux show
unchanged, and `kClampBorder` then fails on the web, rather than drawing
something close to it. Emulating a border in the shader conversion (a branch
on the coordinates before each sample) needs the sampler's options when the
shader is built, which it doesn't have; that is the backlog's *Clamp to border
on the web*, for a program that needs it.

### render-check on the web

`RenderCheckBackend` (`render_check_backend.h`) is what render-check uses of
a backend beyond `RenderBackend`:

```
class RenderCheckBackend {
 public:
  // Flags for SDL_CreateWindow(): SDL_WINDOW_VULKAN for Vulkan, none for
  // WebGPU.
  static uint32_t GetWindowFlags();

  // Creates the backend for the platform, drawing into the window.
  static std::unique_ptr<RenderCheckBackend> Create(SDL_Window* window);
  virtual ~RenderCheckBackend() = default;

  // Passes the RenderBackend on, for RenderSystem to own. Called once. This
  // must outlive it.
  virtual std::unique_ptr<RenderBackend> TakeRenderBackend() = 0;

  // Initializes ImGui's SDL support for the backend.
  virtual void InitImGui() = 0;

  // Called with every SDL event the game reads.
  virtual void OnEvent(const SDL_Event& event) = 0;

  virtual int64_t GetGpuBytes() const = 0;
  virtual bool IsMultiDrawSupported() const = 0;
  virtual void SetMultiDrawEnabled(bool enabled) = 0;

  // Whether part of a kStaticWrite texture or texture array can be updated
  // once it has been drawn: false for Vulkan, which fails it while the
  // texture may be in use, and true for WebGPU, which writes it at once.
  virtual bool CanUpdateDrawnStaticTextures() const = 0;
};
```

- `vulkan_render_check_backend.cc` holds what is Vulkan's today:
  `SdlVulkanWindow`, its message system and `ThreadMessageDispatcher` (which
  only carry window events to it, so `OnEvent()` sends them), `VulkanBackend`
  with validation on, `ImGui_ImplSDL2_InitForVulkan`, VMA's total, and
  multi-draw. Its `CanUpdateDrawnStaticTextures()` is false, so render-check's
  "Update part of the drawn texture" and "Set layer 0 of the drawn array"
  checks expect a failure there, as now (CL8a).
- `webgpu_render_check_backend.cc`: `WebGpuBackend`,
  `ImGui_ImplSDL2_InitForOpenGL(window, nullptr)`, `GetAllocatedBytes()`, no
  multi-draw, and `CanUpdateDrawnStaticTextures()` true. `OnEvent()` does
  nothing. Game Bits' copy of ImGui's SDL backend has no `InitForOther()`
  (newer ImGui does), and its `InitForOpenGL()` only calls the same shared
  `ImGui_ImplSDL2_Init()`, ignoring its context, where `InitForVulkan()`
  asserts that SDL has Vulkan, which a web build's SDL doesn't. A comment
  there says why.
- `CMakeLists.txt` picks the file and the backend library with `if
  (EMSCRIPTEN)`, as Game Bits' modules pick platform files, and embeds the
  same shaders (as WGSL in a web build).
- The help text and comments that named Vulkan say "the render backend"
  (CL8a). The GPU memory line reads "GPU memory (backend's count)" on the
  web, which CL8b adds to the interface. The shared code has no `#ifdef`.
- The scripts are unchanged. A frame's text that names a platform (the
  multi-draw line: "Indirect, a call per range") differs, as it does on a
  Vulkan device without multi-draw.

**Brittleness:** a new Vulkan-only call in render-check now has to go through
`RenderCheckBackend`, which the web build enforces by not compiling it.

### Tools and CI

- `tools/install-vulkan-sdk.sh` also extracts `bin/spirv-opt` (6.5 MB), so
  every machine with Game Bits' Vulkan SDK has it. CI's cache key already
  hashes the script, so CI picks it up.
- `tools/install-naga.sh <dir> <version>` runs `cargo install naga-cli
  --version <version> --locked --root <dir>` (about three minutes), and says
  to put `<dir>/bin` on the `PATH`. The version is `30.0.2`, set once in
  `cmake.yml` as `NAGA_VERSION` and named in CLAUDE.md.
- `.github/actions/naga` installs it, cached by version and the script's
  hash, as `.github/actions/vulkan-sdk` does. GitHub's Ubuntu runners have
  `cargo`.
- A `build-render-check-web` job, beside the Linux render-check job: the
  Vulkan SDK (for `glslc` and `spirv-opt`), `naga`, the Emscripten SDK
  (`.github/actions/emsdk`), and Playwright (`.github/actions/playwright`), then
  render-check built for the web in Release and each of its scripts run with
  `tools/run-program.sh`, uploading `out/run/render_check` as the
  `render-check-web-frames` artifact.
- The cloud environment (`game-bits`) needs `naga` and the new `spirv-opt`
  installed when it starts, which the owner approves. Until then, a session
  installs both itself, as above.
- CLAUDE.md's Web section says how to build render-check for the web and run
  its scripts, and Cloud sessions lists the new job.

### To confirm

Checked in experiments outside the repository: render-check's 14 shaders and
gb_imgui's 2, converted as in [Shaders](#shaders) with `glslc` and
`spirv-opt` from the Vulkan SDK 1.4.363.1 and `naga` 30.0.2, drawn by one page
built with Emscripten 7.0.1 (`-sJSPI --use-port=emdawnwebgpu`, with
`webgpu_cpp.h`) and run in headless Chromium 158 with WebGPU on SwiftShader
(Playwright, under `xvfb-run`, with the flags `run-page.js` uses). The page
drew, with layouts and bind groups made by hand as the backend will make
them: a world pass (4 samples, depth) of a turned quad (`pass.vert`,
`quad.frag`); its depth resolved by the shader above into a depth target and
its `r32float` copy; a mist pass (`pass_mist.frag`) tested against that depth
read-only while sampling the copy; and the frame (4 samples), with the world
composited (`pass_composite.frag`), the unset bindings quad (`unset.frag`:
texture, array, volume, and storage at WGSL bindings 0 to 6), an sRGB quad, a
storage buffer read in a vertex shader, and an indirect draw with a first
instance (`pool.vert`, `storage.frag`). It read each back and checked pixels.
- The binding numbering works through real pipelines: every binding type, in
  sets 0 to 2, and `world_depth` at the same numbers in `pass_mist.frag` and
  `pass_water.frag`. All 16 shaders converted and validated. (CL1, CL4, CL5)
- A storage buffer read in a vertex shader drew each instance from it. (CL5)
- An indirect draw with `firstInstance` 2 drew with the third color.
  SwiftShader has `indirect-first-instance` and `float32-filterable`, but not
  `multi-draw-indirect`. (CL6)
- Front faces: CL4's scratch quads were culled with `CCW` and drew with `CW`,
  but nothing compared them with Vulkan drawing with culling (render-check's
  materials cull nothing), and CL4 shipped `CW`. Block-world, the first thing
  drawn with culling, showed that wrong: with `CullMode::kBack` its terrain
  drew only its back faces. With `CCW`, as Vulkan's backend has, its frames
  match Linux's with `kBack` and with `kFront` (*Web demos* CL3b).
- Colors: with the frame resolved into an `rgba8unorm-srgb` texture and copied
  into an `rgba8unorm` canvas, the clear color (32, 32, 48) read back as
  (99, 99, 120), and a shader's (0.5, 0.25, 0) as (188, 137, 0): the sRGB
  encoding Vulkan's swap chain gives. Resolving into an sRGB view of the
  canvas's texture gave (32, 32, 48) and (128, 64, 0), the encoding lost.
  Drawing into that view without multisampling did encode. (CL3)
- Depth: the world's quad kept the mist off it, and the mist's alpha followed
  the sampled depth; the edges in the world's color were smooth. A
  `depth32float` texture in a `float` texture binding is refused. A pipeline
  that writes depth is refused in a read-only depth pass. A read-only depth
  attachment with `depthClearValue` unset (NaN) is a page error. (CL7)
- Reading back: every frame's canvas texture was new and transparent black,
  after a `MessageChannel` yield as after an animation frame, whether or not
  the frame before it was read. A frame's copy, submitted before the map
  wait, read back what was drawn. (CL3)
- A page whose program returned while holding the device, queue, surface,
  adapter, and instance never exited (no `onExit`); releasing them first, it
  exited with its code. (CL3)
- Validation error scopes, waited for with `WaitAny()`, report a bad shader
  and a bad pipeline at creation. A depth-only pipeline whose shader writes
  color is valid; a color pipeline whose shader writes no color is valid only
  with a write mask of none (a material with no color channels). Binding
  number 1000 is refused. (CL4, CL7)
- SwiftShader's limits: 4 bind groups, 8 dynamic uniform buffers per pipeline
  layout, 10 storage buffers and 16 sampled textures and samplers per stage,
  256-byte uniform and storage offset alignment, 64 KiB uniform bindings,
  1 GiB storage bindings and buffers, 8192 2D and 2048 3D textures, 256 array
  layers, 1000 bindings per group. A 257-layer array is refused. (CL5)
- The canvas's preferred format on SwiftShader is `rgba8unorm`. (CL3)

Settled by CL1, with Game Bits' own CMake and tools:
- `gb_embed_shader` in a web build converted render-check's 14 shaders, and
  Chromium's `createShaderModule()` accepted each with no errors in
  `getCompilationInfo()`. Each was byte for byte the WGSL the experiments
  above drew with.
- `glslc -MT` names the WGSL as the depfile's target, so a shader is
  converted again when a file it `#include`s changes, as it is compiled again
  in a native build.
- A native build's shaders are unchanged: the same `glslc` command, and the
  same SPIR-V bytes, as before CL1.
- `tools/install-naga.sh` and `tools/install-vulkan-sdk.sh` install `naga`
  and `spirv-opt` in an empty folder.

Settled by CL2:
- gb_imgui's font atlas clamped to its edge draws what clamping to a
  transparent border drew. render-check's seven scripts, run on Linux with
  each, saved 34 frames that are byte for byte the same, apart from the
  process memory figure in 16 of them, which differs as much between two runs
  of the same build.
- The SPIR-V pasted into gb_imgui and `glslc`'s output for
  `assets/shaders/imgui_shader.*` today differ only in a generator version, a
  struct's name, and the order of decorations, so the WGSL converted from the
  GLSL is the same shader. naga converts `texture()` of an array's layer by
  truncating it to an integer, where GLSL rounds it, which gb_imgui's whole
  layer numbers don't notice.

Settled by CL3, with a scratch page (a `Game` with an SDL window, the pilot
flags, and a `RenderSystem` on `WebGpuBackend`, clearing to (32, 32, 48)) run
with `tools/run-program.sh`:
- The bindings link into a test program run under Node, and
  `gb_render_webgpu_test` passes there: nothing in them touches WebGPU until
  it is called. They need C++20 (`std::type_identity`), which the build has.
- The frame reads back as (99, 99, 120) everywhere, the sRGB encoding of the
  clear color, as Vulkan's swap chain gives.
- The pilot's `resize 640 360` (`SDL_SetWindowSize()`) resizes the canvas; the
  next frame reconfigures the canvas and reads back 640 by 360.
- Creating and destroying a hundred 64 KiB textures and storage buffers a
  frame for 300 frames: `GetAllocatedBytes()` went from 65,548 to 13,172,748
  within a frame and back to 65,548, with no WebGPU errors.
- With every object released by the backend's destructor, the page exits with
  the program's code.
- A context constraint's default is kept as the type it is written in, so the
  canvas selector's is `std::string("#canvas")`: a bare `"#canvas"` is a
  `const char*`, which `GetValue<std::string>()` doesn't find.
- Every buffer keeps a CPU copy, `kStaticWrite` ones too: WebGPU writes
  buffers in whole 4-byte words, so a write that isn't 4-byte aligned (such as
  a single `uint16_t` index) needs the bytes around it. A `kStaticWrite`
  buffer still writes each change at once.
- WebGPU makes an invalid object, not none, for a texture or buffer beyond the
  device's limits, so `CreateTexture()` and `CreateBuffer()` never return
  null. The backend checks sizes against the device's limits first, and
  fails creation with its own error: a 300-layer array fails on SwiftShader
  (256 layers), with no WebGPU error after it.
- Resources register their changes through `WebGpuPendingWrite`, whose base
  class adds and removes the registration, so a resource only marks and
  writes. `WritePending()` is given the frame's command encoder as well as
  the queue, for the later CLs whose updates are commands (a mesh pool's
  `Grow()` copy, a new render target's clear). The queue's writes land before
  every command in the frame, so a CL that adds commands which must come
  before a write (a copy into a grown buffer, then a write into it) orders
  them itself.

Settled by CL4, with a scratch page drawing render-check's quads section
(`quad.vert`, `quad.frag`, its constants, and 10 quads whose instance constants
change each frame) run with `tools/run-program.sh`:
- The quads are where render-check's Linux `instances.txt` frames have them,
  none culled. With the frame term of their color held at 0, as render-check's
  is until its grid is recreated, the area of the 10 quads is the same, pixel
  for pixel, as render-check's `start.png`. With it advancing, each quad's
  color changes from frame to frame.
- A material type with `RasterMode::kLine`, and WGSL with an error, each fail
  at creation with an error (the browser's message, for the shader), and the
  run logs no uncaptured WebGPU error.
- Each binding data's bind group points at its own slot in its factory's
  uniform buffer, so constants need no dynamic offset, which the plan had.
  The limit on constants bindings is then WebGPU's per-stage uniform buffer
  limit (12 by default), not the 8 dynamic uniform buffers a pipeline layout
  allows. A pipeline over it fails to create with the backend's own error
  naming the limit. A slot never moves and a factory's buffers never grow
  (it adds another), so a bind group is never made again for its constants;
  CL5's texture and storage buffer bindings are what will make them again.
- Draws are gathered as they are made and encoded as the frame ends, so what
  a draw uses may be destroyed before then, as render-check's recreated
  instances are. A draw holds the handles it draws with (pipeline, bind
  groups, buffers), and a destroyed resource writes its last changes at once
  and hands its buffer or texture to the backend (`DestroyAfterFrame()`),
  which destroys it once the frame is submitted and only then takes its bytes
  from `GetAllocatedBytes()`. A destroyed binding data's slot is returned to
  its factory then too (`ReleaseAfterFrame()`), so it isn't written by new
  binding data while the frame may still read it. Outside a frame (before the
  first, or while the canvas has no size), they are destroyed and released at
  once. This is the backend's one place for it, which CL5 to CL7's resources
  use as they are added.
- A view's bindings are visible in both stages, as its bind group layout is
  made once for the binding layout, and a material's shaders may read a view
  binding in a stage the binding layout didn't name (`RenderSystem` combines
  the shaders' bindings with the layout's). They count against the per-stage
  limit in both.
- Constants larger than the device's `maxUniformBufferBindingSize` (64 KiB)
  fail the layout with an error, rather than an invalid bind group that would
  blank every frame it is drawn in.
- Binding data is made on the main thread only, as the backend's other
  objects are; elsewhere it fails with an error.
- A vertex type's every attribute needs a WebGPU format, even one the vertex
  shader doesn't read: the pipeline doesn't know which the shader reads.
- Each draw sets only the pipeline, bind groups, and buffers that differ from
  the draw before it, as each call reaches JavaScript.
- Draws are kept by view order only. CL7 keys them by pass, then view order,
  as the plan's Frames section has it (CL6 has no passes to key them by).
- Vertex attributes are packed as Vulkan's are. WebGPU needs each attribute's
  offset to be a multiple of 4 (or of its size, if smaller), and the vertex's
  size a multiple of 4, so a vertex type that packs otherwise fails to create
  its pipeline, with WebGPU's message. gb_imgui's and render-check's vertex
  types pack to whole 4-byte values.

Settled by CL5, with a scratch page that is render-check itself, built for
the web on `WebGpuBackend`: its GUI isn't drawn, its mesh pool and passes
aren't made (CL6, CL7), its blend quads are drawn one at a time rather than
in a draw list, and the textures its GUI shows are drawn with quads of their
own, at the GUI's sizes:
- Against render-check's Linux `textures.txt` frame, the blend modes, unset
  bindings, and storage buffers sections are the same pixel for pixel, and the
  quad grid and volume textures to within 1 in a channel, which is how far
  SwiftShader's and lavapipe's sRGB encoding of the same float differ. The
  read-write texture and the static-write texture (after its two-region
  update) are the same pixel for pixel as the GUI's images of them.
- The texture formats (`kRgba4` included) and the texture arrays match
  render-check's, but not pixel for pixel: the GUI's quad samples a little
  off each texel's center, so its first row blends in the wrapped last row,
  and rows next to a step in `kRgba4`'s 4-bit values blend too. A quad of the
  page's own samples each texel's center. render-check on the web (CL8b) draws
  them with the GUI, where they can be compared exactly. Their 16 px images,
  drawn from mip levels, match to within 1, apart from 32 pixels along the
  2 px stripe in the sRGB one (up to 78), where SwiftShader and lavapipe
  filter between levels differently.
- Painting the checkerboards each frame, changing an array's layer each
  frame, the format stripes and volume regions written a few frames in, and a
  texture binding changed after it was drawn (then set to null, which binds
  the white default) all draw as they should.
- A `kStaticWrite` texture writes each change at once, so updating part of
  one already drawn succeeds, where Vulkan's fails while the texture is in
  use: render-check's "Update part of the drawn texture" check, which expects
  it to fail, logs an error on the web. CL8a makes that expectation the
  backend's. Part of a layer of a mipmapped `kStaticWrite` texture fails, as
  on Vulkan, as its mip levels are made from the whole layer; it fails even
  after the whole layer was written in the same frame, which Vulkan allows,
  as it keeps the layer until the frame ends. A texture array's layers have
  mip levels, as Vulkan's do; a volume texture has none. Each write makes
  the whole mip chain of each layer it touches again, from a new buffer, as
  Vulkan does from its host buffer, so painting a texture each frame costs a
  resize of every layer painted.
- A texture's size and tile size are checked as Vulkan checks them (a tile
  size dividing the size, and powers of two for mipmaps), so a texture that
  fails there fails here too, rather than reading past its layer's edge as
  its mip levels are made.
- A binding with nothing set, drawn when the render system has no defaults
  (before it sets them, or after it clears them), draws nothing, with an
  error, rather than an invalid bind group.
- A texture array of 257 layers fails with an error naming the limit (256),
  and no WebGPU error.
- Vulkan's `maxLod` (from the tile size, or the texture's size without
  tiles) always ends at the texture's last mip level, which a WebGPU view
  already holds no more than, so the sampler leaves `lodMaxClamp` at its
  default, and samplers are cached without the tile size.
- A binding data's bind group is made when it is first drawn, and again when
  a texture or storage buffer binding changes, so a binding data made before
  the defaults are set (or after they are cleared) is never drawn with them
  missing. Textures are never replaced, so no version numbers are needed
  until render targets (CL7).

Settled by CL6, with a scratch page drawing render-check's mesh pools section
(its shapes, `pool.vert`, and the same draws, from a 32-bit pool that starts
at 16 vertices and triangles), with a fragment shader that colors each draw
by its first instance in place of `storage.frag`, whose storage buffer binding
is CL5's. Below the two rows, three more draw lists draw the row again: one
with a scissor around half of it, one with none, and one with a scissor past
the frame's edges. It was run with a shape replaced each frame for 126 frames,
saving a frame every 30:
- The direct row and the indirect row match pixel for pixel in every frame,
  as the shapes turn and the pool grows to 128 vertices and triangles. A
  16-bit pool draws the same frames, byte for byte, so 16-bit index writes
  that start or end within a 4-byte word are right.
- A draw list's scissor clips only its own draws: the next draw list draws
  whole. WebGPU fails a scissor outside the frame, where Vulkan clips it, so
  the backend clips it to the frame (`GetWebGpuScissor()`, unit tested). No
  WebGPU error is logged.
- A draw list's commands become draws when `Draw()` is called, each holding
  what it draws with, as a mesh's draw does, so what a draw list names may be
  destroyed before the frame ends. A mesh pool's buffers are the exception: a
  draw holds the pool's `Buffers`, read as the frame is encoded, so a draw
  made before the pool grows in the same frame reads the grown buffers, which
  hold what was written after the growth. A pool destroyed in a frame writes
  its pending growth and writes as it is destroyed, as a buffer does. As on
  Vulkan, a draw list that sets a pool and then vertices of its own keeps the
  pool's indices.
- Growth makes the larger buffers as the frame ends, and copies the old
  contents in with a command buffer of its own, submitted before the pool's
  writes: the queue orders its writes and submissions as they are made, and a
  copy in the frame's own commands would land after the writes, overwriting
  them. This is the ordering CL3's notes said a CL adding commands must do.
- `DrawCommand::kIndirect` is one `DrawIndexedIndirect()` for each `MeshDraw`
  (WebGPU has no multi-draw), at the storage buffer's value size apart (20
  bytes). Draws past the end of the storage buffer are skipped with an error,
  as WebGPU would fail the whole frame for them.
- A mesh pool takes writes and growth on any thread, under its own mutex, and
  uses WebGPU only on the main thread, as the frame ends. Its vertices must
  be a whole number of 4-byte words, which every pipeline's vertices already
  are; a pool whose aren't fails to create with an error. Its indices are
  also kept on the CPU, for the bytes around a 16-bit write. A pool is
  destroyed on the main thread, as the backend's other resources are.
- A reuse ticket is the number of frames ended, so while no frame ends (a
  canvas with no size), freed space isn't reused and the pool grows instead.
- Once CL5 bound textures, the same page drew two ImGui windows through
  `ImGuiInstance`'s draw list: the font atlas's text, solid colors, a
  checkbox, and in a small window, text clipped by scissors at its right and
  bottom edges. The pool's rows were the same, pixel for pixel, as without
  the GUI. As with a mesh's draw, a draw list's draw whose bind group can't
  be made (which is logged) draws nothing.

Settled by CL7, with a scratch page that is render-check built for the web
as in CL5, now with its passes section (and still without its GUI and mesh
pool), multisampling toggled with a pilot command where `passes.txt` clicks:
- Against render-check's Linux `passes.txt` frames, saved at the same frames
  (65, 96, 102, 107, 119 at 1085 by 399, and 135): the world pass with its
  mist and water, the world's depth, and the depth-only pass's depth match,
  multisampled and not, before and after the resize. They differ only along
  the quads' edges, where SwiftShader and lavapipe cover edge pixels
  differently (in the single-sampled depth-only pass as well as the
  multisampled world), and on a few contours of the water's ripples; about
  1,100 of the world's 76,800 pixels differ by more than 8. With the passes
  hidden, the frame is within 1.
- The mist's material type, which writes depth, draws in the read-only depth
  pass (its pipeline for that kind of pass doesn't write depth), and the
  composite and water sample the world's depth through its copy, as the plan
  has it.
- A binding data made again when a bound render target is resized (its
  version changed) checks the targets it bound as each draw takes its bind
  group, so a texture or render target bound to binding data must outlive
  it while it is drawn, as on Vulkan, whose binding data reads its bound
  textures' images each frame.
- At most two frames in flight, which settles what CL6 found: a piloted page
  submitted frames faster than SwiftShader drew them, and a read back after
  about 300 frames without one timed out. With the bound, a piloted run of
  714 frames, saving after 412 and 713, passes.
- With CL6 merged, render-check (built for the web as above, now with its GUI
  drawn by `ImGuiInstance` and its mesh pools section) runs its own
  `passes.txt` and `mesh_pools.txt` scripts unchanged, clicks included, and
  passes, in 57 and 108 seconds. Its GUI matches the Linux frames to within
  8 in each channel, apart from text that says what differs on the web
  (multi-draw unsupported, the pool's range counts).
- Frame time on SwiftShader, at 1280 by 800, is almost all 4-sample work:
  10 quads in the frame take 0.18 s a frame, with or without the copy into
  the canvas, and 0.02 s with the frame drawn with 1 sample instead of 4.
  render-check's passes section, with the multisampled world pass, takes
  about 0.38 s a frame, and 0.21 s with it single-sampled: each frame-sized
  4-sample pass (its clear, draws, and resolve) costs about 0.17 s, and the
  depth copies, a single-sampled pass each, little. render-check's seven
  scripts run 84 to 265 frames on Linux, so about 15 to 50 s each on
  SwiftShader, close to `run-program.sh`'s 60 s timeout (CL8b, CL9).

- render-check's seven scripts, run as a page with `tools/run-program.sh`
  (Release, headless Chromium on SwiftShader, at 1280 by 800), take, from
  start to exit: `gui.txt` 53 s (138 frames), `instances.txt` 33 s (84),
  `mesh_pools.txt` 90 s (265), `passes.txt` 46 s (136), `scene.txt` 33 s
  (92), `texture_arrays.txt` 31 s (84), and `textures.txt` 32 s (91). That is
  about 0.3 s a frame after about 6 s of starting up. All but
  `mesh_pools.txt` fit `run-program.sh`'s 60 s timeout; it passes with
  `--timeout-secs 300`. The same scripts take 3 to 10 s each on Linux, on
  lavapipe. (CL8b)
- On a CI runner, in CL9's `build-render-check-web` job (its first run), the
  same scripts took `gui.txt` 39 s, `instances.txt` 23 s, `mesh_pools.txt`
  73 s, `passes.txt` 35 s, `scene.txt` 25 s, `texture_arrays.txt` 24 s, and
  `textures.txt` 26 s: 245 s in all, about 0.25 s a frame, a little faster
  than in a cloud session. Building render-check for the web took 4.1
  minutes, and the job 9.5 minutes, beside the Windows jobs' 15. So each page
  run may take 240 s (`--timeout-secs`, about three times `mesh_pools.txt`'s),
  and the job 45 minutes, enough for all seven to reach theirs. (CL9)
- `instances.txt`'s GPU bytes stay level as it recreates every instance each
  frame (47.75 MB before, during, and after), as Linux's do. (CL8b)
- `textures.txt` failed on the page at first: the WebGPU backend logged an
  error when part of a mipmapped `kStaticWrite` layer was written, which
  Texture documents as failing and Vulkan refuses without logging. It
  doesn't log now. (CL8b)
- The page's frames show what Linux's do, differing in: multisampled and
  filtered edges (a few hundred to two thousand pixels a frame, by more than 24
  in a channel); the GPU memory line (the backend's own count, 47.75 MB, against
  VMA's 81 MB); process memory, which reads "not available", as a web build has
  no measure of it (`GetProcessMemoryBytes()` returns none); the multi-draw line
  ("a call per range"); and the two drawn-texture checks, which succeed and show
  the change (a white square in the kStaticWrite texture's corner, and layer 0
  of the drawn array white). `gui.txt`'s `after_over_limit` frame also logs 19
  errors to Linux's 2, as the GUI's vertex limit error is logged at most once a
  second of real time, and the page takes about 19 s over the script's 60
  frames; the longer log gives the panel a scroll bar, which narrows its text.
  That is a difference a slow frame makes, left as it is. (CL8b)

- The frame is still encoded beside the passes rather than as one of them:
  `DoEndFrame()` sets up its 4-sample color and depth and the resolve as
  `WebGpuPass::Encode()` does for a multisampled pass, and its draws are kept
  under a null pass. Making the frame a pass of the backend's own (its
  textures the frame's) would leave one way to encode a pass. With CL6's draw
  encoding in, it reworks `DoEndFrame()`, the frame's textures, and the null
  pass's draws together, which is more than a follow-up here, so it is left
  for a CL of its own.

Not checked:
- A real GPU: Chrome on Windows (whose canvas prefers `bgra8unorm`) with the
  canvas configured as `rgba8unorm`, and whether its sRGB resolve differs
  from SwiftShader's. The copy is right either way. (The owner, by hand, after
  CL8b.)
- Texture arrays beyond 256 layers where an adapter allows them.
- A web build with threads, which nothing checks.

## CLs

Each CL that draws is checked by a scratch page in the session's scratchpad
until render-check runs (CL8b): a `Game` like `templates/sdl` with a
`RenderSystem` on `WebGpuBackend`, linked against the CL's build, drawing
render-check's pieces with its shaders, run with `tools/run-program.sh` and a
`--steps` script that saves frames, which the session reads. The CL's
verification comment says what the page drew and what the frames showed, and
compares them with the same pieces in render-check's Linux frames.

CL1 and CL3 can run at the same time, and CL2 any time after CL1. CL5 and CL6
each depend on CL4, and can run at the same time; CL7 follows CL5, whose
textures render targets are. CL8a can be done at any time; CL8b needs every
one before it, and CL9 needs CL8b.

### CL1 [x] build: shaders converted to WGSL in a web build

Depends on: *Web platform* CL1.

- `gb_embed_shader` (`CMake/GameBitsTargetCommands.cmake`): in a web build,
  the steps in [Shaders](#shaders), finding `spirv-opt` and `naga`, with a
  message naming the install scripts when one is missing. Its comment says
  what a web build embeds, and how bindings are numbered.
- `CMake/GameBitsWgslBindings.cmake`, as in [Shaders](#shaders).
- `tools/install-vulkan-sdk.sh` extracts `spirv-opt`; `tools/install-naga.sh`.
- CLAUDE.md: installing `naga`, and what `gb_embed_shader` makes in a web
  build. The `gb_embed_shader` line under Build system says so.
- Unused in a web build of Game Bits itself, which embeds no shaders.

**Verify**
- Standard checks (the CMake change touches every platform's configure).
- A ctest (`gb_wgsl_bindings_test`, registered on every platform, as it
  needs only CMake, running `cmake -P` on WGSL fixtures and comparing the
  output) covers a texture, an array, a volume, constants, a storage buffer,
  several sets, and a `var` split over two lines as `naga` writes it.
- A scratch CMake project embedding render-check's 14 shaders in a web build
  builds, and each WGSL is accepted by Chromium's `createShaderModule()` with
  no errors in `getCompilationInfo()`, checked with a Playwright snippet.
- `tools/install-naga.sh` and the new `install-vulkan-sdk.sh` run in a clean
  folder in a cloud session.

### CL2 [x] imgui: font atlas clamped to its edge, and WGSL shaders

Depends on: CL1.

- `imgui_instance.cc`: the font atlas uses `kClampEdge` (see
  [The gaps](#the-gaps)). A cross-platform change, which draws the same pixels.
- `imgui_shaders.h`, `gen_imgui_shaders.cc` (the pasted SPIR-V, moved),
  `web_imgui_shaders.cc` (WGSL converted from `assets/shaders/imgui_shader.*`
  as in [Shaders](#shaders), with the commands in a comment), picked in
  `src/gb/imgui/CMakeLists.txt`.

**Verify**
- Standard checks. `gb_imgui_test` passes on Linux, Windows (CI), and under
  Node.
- Linux: render-check's `gui.txt`, run before and after, saves frames that
  are byte for byte the same (`cmp`).
- The WGSL is what CL1's steps give for the GLSL now (the CL says the
  commands), and Chromium accepts it, as in CL1.

### CL3 [x] render: the WebGPU backend clears a frame

Depends on: *Programs in the browser* CL1 and CL4, *Web platform* CL6.

- `src/gb/render/webgpu`: `gb_render_webgpu`, built only in a web build.
  `WebGpuBackend` with creation, destruction, the frame (color, canvas, copy,
  resize), `EndFrameAndReadImage()`, the clear color, and
  `GetAllocatedBytes()`, as in [WebGpuBackend](#webgpubackend) and
  [Frames](#frames).
- `WebGpuRenderBuffer` for every volatility, and textures, texture arrays,
  and volume textures created and written (without mipmaps, and failing
  `kRgba4` and `kClampBorder` for now), as in
  [Resources and updates](#resources-and-updates), enough for `RenderSystem`
  to make its default bindings. The other factory methods log that they
  aren't supported yet and return null.
- `webgpu_format.h`/`.cc` with the backend's pure functions (formats,
  `GetWgslBinding()`, `kRgba4` expansion), and `webgpu_format_test.cc`, run
  under Node.
- CLAUDE.md's Web section: what the backend is, and that it needs a page.

**Verify**
- Standard checks; Windows and Linux are unchanged (the library isn't built).
- Web: `gb_render_webgpu_test` passes under Node.
- A scratch page with a `RenderSystem` on `WebGpuBackend` and clear color
  (32, 32, 48), run with `--steps 'wait 2; save clear; resize 640 360; wait 2;
  save resized'`: both frames are (99, 99, 120) everywhere, the second 640 by
  360, and the run exits with code 0.
- The same page creating and destroying a hundred 64 KiB buffers and
  textures a frame for 300 frames: `GetAllocatedBytes()` returns to where it
  started, with no WebGPU errors. Whether the browser frees the memory at once
  isn't visible to the page; CL8b's `instances.txt` run is the check that it
  doesn't grow.

### CL4 [x] render: shaders, bindings, and pipelines draw quads

Depends on: CL1, CL3.

- `WebGpuShaderCode`, `WebGpuBindingLayout`, `WebGpuBindingData` and its
  factory (constants in slots, bind groups made again as bindings change),
  `WebGpuView`, and `WebGpuRenderPipeline` (pipelines per kind of pass,
  error scopes), as in [Bindings](#bindings) and [Pipelines](#pipelines).
- `Draw()` of meshes, gathered and encoded in the frame as in
  [Frames](#frames). Draw lists' commands, passes, and render targets still
  fail (CL6, CL7).
- `WebGpuBackend`'s class comment: how a hand-written WGSL shader numbers its
  bindings.

**Verify**
- Standard checks; `gb_render_webgpu_test` covers `GetWgslBinding()` and
  vertex formats, including the 3-channel ones that fail.
- A scratch page drawing render-check's quads section (its `quad.vert` and
  `quad.frag` and the same constants, 10 quads with per-instance constants,
  changed each frame): its saved frames show the quads where render-check's
  Linux `instances.txt` frames show them, the same colors, and none culled.
- A material with `RasterMode::kLine`, and a shader with an error, each fail
  to create with an error and no uncaptured WebGPU error.

### CL5 [x] render: textures, samplers, and storage buffers

Depends on: CL4.

- Texture binding and sampling for textures, texture arrays, and volume
  textures; samplers; mip levels; `kRgba4`; `Get()` and `Edit()`; storage
  buffers bound, in either stage; default bindings for unset ones;
  `kClampBorder` failing, as in [Resources and updates](#resources-and-updates)
  and [The gaps](#the-gaps).

**Verify**
- Standard checks; `gb_render_webgpu_test` covers `kRgba4` expansion.
- A scratch page drawing render-check's textures, texture arrays, blend
  modes, texture formats, volume textures, storage buffers, and unset
  bindings sections, with their shaders: its frames match the same sections
  in render-check's Linux frames (`textures.txt`, `texture_arrays.txt`).
- A texture array of 257 layers fails with an error naming the limit.

### CL6 [x] render: draw lists, mesh pools, and indirect draws

Depends on: CL4.

- `Draw()` of draw lists (pipelines, buffers, scissors, resets),
  `WebGpuMeshPoolBuffers` (writes, growth, reuse tickets), and indirect draws,
  as in [Mesh pools and indirect draws](#mesh-pools-and-indirect-draws).

**Verify**
- Standard checks.
- A scratch page drawing render-check's mesh pools section with
  `pool.vert` and `storage.frag`, replacing a shape each frame: its frames
  show both rows matching, as in render-check's Linux `mesh_pools.txt`
  frames, while the pool grows.
- The same page with an ImGui window (`ImGuiInstance`), clipped by a scissor:
  the window draws as render-check's does on Linux (the font atlas, colors,
  and clipping).

### CL7 [x] render: passes, render targets, and depth

Depends on: CL5.

- `WebGpuPass`, `WebGpuRenderTarget` (color and depth, with sampled copies),
  multisampled passes and the depth resolve, read-only depth, and pipelines
  for each kind of pass, as in [Depth targets](#depth-targets) and
  [Passes and render targets](#passes-and-render-targets).

**Verify**
- Standard checks.
- A scratch page drawing render-check's passes section (world, mist, water,
  depth views, depth-only pass) with its shaders, toggling multisampling and
  resizing, as `passes.txt` does: its frames match render-check's Linux
  `passes.txt` frames, apart from the shade of the multisampled edges.

### CL8a [x] examples: render-check chooses its backend

Depends on: nothing.

- `RenderCheckBackend` (`render_check_backend.h`) and
  `vulkan_render_check_backend.cc`, as in
  [render-check on the web](#render-check-on-the-web); `render_check.cc`,
  `render_check.h`, and `main.cc` lose their Vulkan names.
- render-check's `CMakeLists.txt` picks the backend's file and libraries with
  `if (EMSCRIPTEN)`, failing to configure for the web until CL8b adds its file.

**Verify**
- Standard checks. Linux: render-check's seven scripts pass, and their frames
  are byte for byte as before this CL. Windows: `build-render-check-windows`
  in a `workflow_dispatch` run.

### CL8b [x] examples: render-check in the browser

Depends on: CL2, CL6, CL7, CL8a, *Programs in the browser* CL5.

- `webgpu_render_check_backend.cc`, as in
  [render-check on the web](#render-check-on-the-web), and render-check's
  `CMakeLists.txt` picking it and `gb_render_webgpu` in a web build.
- README.md: building render-check for the web, and opening it.
- CLAUDE.md's Web section: running render-check's scripts in a page.

**Verify**
- Standard checks.
- Web: render-check builds in Release, and each of its seven scripts passes
  with `tools/run-program.sh`, with `--timeout-secs 300` (SwiftShader takes
  about 0.3 s a frame, so `mesh_pools.txt` takes about 90 s). Every saved frame
  is compared with the Linux frame of the same name: the same things in the
  same places and colors, differing only in multisampled edges, the
  multi-draw line, and the memory figures. The verification comment lists any
  other difference and why.
- Web: `instances.txt`'s GPU bytes stay level as it recreates resources.

### CL9 [x] CI: render-check in a headless browser

Depends on: CL8b, *Programs in the browser* CL6.

- `.github/actions/naga`, `NAGA_VERSION` in `cmake.yml`, and the
  `build-render-check-web` job, as in [Tools and CI](#tools-and-ci).
- CLAUDE.md's Cloud sessions lists the job.
- The job runs each of render-check's scripts as a page with one generous
  `--timeout-secs` for all seven, set from their times on a runner: in a
  cloud session they take 31 to 90 s (see CL8b's in [To confirm](#to-confirm)),
  past `run-program.sh`'s 60 s default for `mesh_pools.txt`.

**Verify**
- A `workflow_dispatch` run of the CMake workflow on the PR's branch passes,
  with the new job's `render-check-web-frames` artifact holding every
  script's frames, and a second run takes `naga` from the cache.
