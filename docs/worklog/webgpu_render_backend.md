# WebGPU render backend

`gb_render` draws in a browser. `WebGpuBackend`, in `gb_render_webgpu`,
implements `RenderBackend` on WebGPU, through Dawn's bindings for Emscripten
(the `emdawnwebgpu` port, which Emscripten 7.0.1 pins to Dawn's release
v20261105.214757). A program creates it in place of `VulkanBackend` and
otherwise uses `gb_render` as it does on Windows and Linux: the same resources,
materials, passes, draw lists, mesh pools, and pilot frame saves. A web build
of `gb_embed_shader` converts each shader to WGSL, so a project's CMake doesn't
change. gb_imgui draws with it, and render-check runs as a page: by hand in a
browser, and with its seven pilot scripts in headless Chromium, in sessions and
CI, saving frames as it does with Vulkan on Linux.

[Web support](../designs/web_support.md) is the design for the whole project,
with its scope and the decisions every feature shares. *Programs in the
browser* made the page, the frame wait, and `tools/run-program.sh` for pages,
which this builds on. *Web demos* draws block-world with this backend and
publishes both examples' pages.

`RenderBackend` and `gb_render`'s API didn't change. On Windows and Linux, the
only changes are that gb_imgui's font atlas is clamped to its edge rather than
to a transparent border, which draws the same pixels, and that render-check
picks its backend through a small interface of its own (`RenderCheckBackend`).

## Behavior

### Drawing in a page

- `WebGpuBackend::Create()` makes a backend that draws into a canvas on the
  page, by default `#canvas`, which is SDL's window. It waits for the browser's
  adapter and device, and fails, having logged why, if there is no WebGPU, no
  adapter or device, or the device lacks `indirect-first-instance`, as
  `VulkanBackend` fails without its equivalent. It is created from `main()`'s
  thread in a page linked with JSPI, as every page `gb_add_win_executable`
  makes is.
- The frame is the canvas's size, read as each frame begins, which SDL sets as
  its window is created and resized (in a page, a resizable window follows the
  browser window: see *Programs in the browser*). While the canvas has no
  size, no frame is drawn (`BeginFrame()` returns false), as with a minimized
  window on Vulkan.
- Frames look as Vulkan's do: the same colors (the frame is sRGB, as Vulkan's
  swap chain is), the same orientation and winding, and multisampled, with 4
  samples. `EndFrameAndReadImage()` returns the same pixels, opaque, so pilot
  `save` steps work as on Linux.
- Every WebGPU error the browser reports is logged as an error, so a pilot run
  fails on it, as one fails on a Vulkan validation error.
- Writes are ordered with the frames around them: a change made after a frame
  ends is seen by the next frame, not the one ended. What a frame draws may be
  destroyed before the frame ends, as the frame holds what it draws with until
  it is submitted.
- The page exits with the program's code once it returns: the backend releases
  every WebGPU object it holds as it is destroyed, without which the page's
  runtime would stay alive.

### How it differs from Vulkan

- Multisampling is always 4 samples, where Vulkan takes up to 8, so
  multisampled edges differ by a shade.
- `kRgba4` textures are kept as `kRgba4` for the CPU (`Get()`, `Edit()`, and
  saving give back what was set), and expanded to 8 bits a channel for the
  GPU, which reads the same values.
- A `kStaticWrite` texture or buffer writes each change at once, so updating
  part of one that has already been drawn succeeds, where Vulkan fails it while
  it may be in use. Part of a layer of a mipmapped `kStaticWrite` texture
  fails, without logging, as on Vulkan, even after the whole layer was written
  in the same frame (which Vulkan allows).
- Indirect draws are one call per draw, as on a Vulkan device without
  multi-draw, and `IsMultiDrawSupported()` is false.
- Creation fails, with an error, for what WebGPU can't do (see
  [The gaps](#the-gaps)): `kClampBorder` textures, `RasterMode::kLine`
  pipelines, and vertex types with a 3-channel 8 or 16-bit attribute.
- Limits lower than `gb_render`'s, each failing creation with an error: a
  texture array has at most the device's `maxTextureArrayLayers` layers (256
  on SwiftShader, where `gb_render` allows `kMaxTextureArrayCount`, 2048), a
  binding index is at most 499 (`kMaxBindingIndex` is 1023), and a pipeline
  has at most the device's per-stage limits of constants, storage buffer, and
  texture bindings, across its three sets (see [Bindings](#bindings)). A
  texture, buffer, or render target beyond the device's sizes fails with the
  backend's own error, as WebGPU would otherwise make an invalid object, not
  none.
- `CreateShaderCode()` takes WGSL text. A shader with an error fails to
  create, with the browser's message.
- `GetAllocatedBytes()` is the backend's own count of the bytes in its buffers
  and textures, which render-check shows where Vulkan shows VMA's total.
- WebGPU is only used on the browser's main thread. In a web build with
  threads, a factory method called on another thread logs an error and returns
  null (see the backlog's *Threads in the browser*).

### Shaders in a web build

`gb_embed_shader` compiles GLSL to SPIR-V with `glslc` as on every platform,
then converts it to WGSL with `spirv-opt` and `naga` and embeds the WGSL.
Bindings are renumbered on the way: GLSL's binding `n` is WGSL's `2n + 1` for
a sampler, and `2n` for anything else. naga flips `gl_Position.y`, so a shader
written for Vulkan's clip space draws the right way up; `gl_FragCoord` and the
frame's pixels are where Vulkan puts them, and `gl_InstanceIndex` includes the
first instance, as on Vulkan.

A float texture array layer is truncated in a converted shader, where Vulkan
rounds it, so a shader whose layer may not be a whole number (such as one
interpolated from its vertices) rounds it itself:
`texture(s, vec3(uv, roundEven(layer)))`, as block-world's `block.frag` does.
`gb_embed_shader`'s comment and CLAUDE.md say so, and the backlog's *Texture
array layers rounded on the web* would make the conversion do it.

A WGSL shader written by hand for `CreateShaderCode()` puts each binding in the
group of its `BindingSet` (0 for `kView`, 1 for `kMaterial`, 2 for
`kInstance`), at the number `GetWgslBinding()` gives, and its vertex shader
flips y, as `WebGpuBackend`'s class comment says.

### render-check in a page

render-check builds for the web as `bin/render_check.html`, drawing with
`WebGpuBackend`, and `tools/run-program.sh --exe bin/render_check.html
--script ...` runs each of its scripts in headless Chromium on SwiftShader, as
on Linux. Its frames show what the Linux build's do, apart from:
- multisampled and filtered edges (a few hundred to two thousand pixels a
  frame differ by more than 24 in a channel);
- the GPU memory line, which reads "GPU memory (backend's count)" (47.75 MB
  against VMA's 81 MB on Linux);
- process memory, which reads "not available", as a browser has no measure of
  it (`GetProcessMemoryBytes()` returns none);
- the multi-draw line ("a call per range");
- the "Update part of the drawn texture" and "Set layer 0 of the drawn array"
  checks, which succeed and show the change (a white square in the
  `kStaticWrite` texture's corner, and layer 0 of the drawn array white), as
  the page expects (`RenderCheckBackend::CanUpdateDrawnStaticTextures()`);
- `gui.txt`'s `after_over_limit` frame, whose log holds 19 errors to Linux's
  2: the GUI's vertex limit error is logged at most once a second of real
  time, and the page takes about 19 s over the script's 60 frames. The longer
  log gives the panel a scroll bar, which narrows its text.

README.md ("Running the RenderCheck example") and CLAUDE.md ("Web") give the
commands.

## Structure

### gb_render_webgpu

`src/gb/render/webgpu`, beside `gb_render_vulkan`, built only in a web build
(`if (EMSCRIPTEN)` in `src/gb/render/CMakeLists.txt`). Its classes and files
are named for the API (`WebGpuBackend`, `webgpu_backend.cc`), as `vulkan_`
files are, not `web_`, which names a platform's implementation of a portable
interface: this backend is a library of its own, which the program chooses.
`Wgpu` would read as Dawn's namespace, and `Dawn` names one implementation of
WebGPU.

Its CMake adds `--use-port=emdawnwebgpu` to its compile and link options as
`PUBLIC`, so whatever links it gets the bindings too. Emscripten downloads the
port from GitHub into its cache the first time a build needs it.

It uses Dawn's C++ header, `webgpu/webgpu_cpp.h`: its handles are reference
counted and release their object when destroyed, so nothing is released by
hand, its enums and flags are typed, and its callbacks are lambdas. It isn't
promised to be stable, but Emscripten pins it, so a change only arrives with a
new Emscripten, as compile errors.

| File | What it holds |
|---|---|
| `webgpu_backend.h` / `.cc` | `WebGpuBackend`, and `WebGpuPendingWrite` |
| `webgpu_format.h` / `.cc` | The backend's pure functions: formats, texel sizes, `kRgba4` expansion, vertex formats, `GetWgslBinding()`, scissors, the clear color, and `WebGpuPendingBytes` |
| `webgpu_render_buffer.h` / `.cc` | `WebGpuRenderBuffer`: vertex, index, and storage buffers |
| `webgpu_texels.h` / `.cc` | `WebGpuTexels`, which the three texture classes share |
| `webgpu_texture.h`, `webgpu_texture_array.h`, `webgpu_volume_texture.h` / `.cc` | The texture classes |
| `webgpu_render_target.h` / `.cc` | `WebGpuRenderTarget`, color and depth |
| `webgpu_depth_copy.h` / `.cc` | `WebGpuDepthCopy`, the depth copy and resolve, with its two WGSL shaders |
| `webgpu_pass.h` / `.cc` | `WebGpuPass` |
| `webgpu_shader_code.h` / `.cc` | `WebGpuShaderCode` |
| `webgpu_binding_layout.h` / `.cc` | `WebGpuBindingLayout` |
| `webgpu_binding_data.h` / `.cc` | `WebGpuBindingDataFactory` and `WebGpuBindingData` |
| `webgpu_view.h` / `.cc` | `WebGpuView` |
| `webgpu_render_pipeline.h` / `.cc` | `WebGpuRenderPipeline`, and `WebGpuPassKind` |
| `webgpu_mesh_pool_buffers.h` / `.cc` | `WebGpuMeshPoolBuffers` |

### WebGpuBackend

Its contract has one optional value, `kKeyCanvasSelector` (the canvas's CSS
selector, `std::string("#canvas")` by default: a constraint's default keeps
the type it is written in, and a bare `"#canvas"` is a `const char*`, which
`GetValue<std::string>()` doesn't find), and the backend, scoped. Unlike
`VulkanBackend`, which needs a `VulkanWindow`, it has no SDL part: the surface
comes from the canvas's selector (`EmscriptenSurfaceSourceCanvasHTMLSelector`),
and the size from `emscripten_get_canvas_element_size()` as each frame begins,
so there is nothing to adapt from SDL, and no size callback or message
dispatcher to deliver one.

- **Creation:** an instance with `TimedWaitAny`, then an adapter and a device,
  each requested with `CallbackMode::WaitAnyOnly` and waited for. The device
  requires `indirect-first-instance`, takes `float32-filterable` where the
  adapter has it, and asks for the adapter's `maxTextureArrayLayers`,
  `maxBufferSize`, and `maxStorageBufferBindingSize`, so `gb_render`'s limits
  hold where the adapter allows. Its uncaptured error callback logs each error,
  and its lost callback logs why the device was lost.
- **Waits** are `Instance::WaitAny()` with a timeout (`kWaitTimeoutSecs`, 10),
  which under JSPI returns to the browser until the future is ready. The
  backend waits for the adapter and device, a frame read back, the oldest
  frame in flight, and each error scope around creating shader code and
  pipelines (`CreateInErrorScope()`). While it waits, the browser runs its
  handlers, SDL's included, which only queue events.
- **Threads:** WebGPU objects belong to the thread that made the device, the
  browser's main thread. The backend's own state is guarded by mutexes as
  `VulkanBackend`'s is, so its factory methods are thread-safe as
  `RenderBackend` asks, and `ValidateThread()` fails each one called on
  another thread. Nothing checks a build with threads.
- **Destruction** waits for every frame in flight, destroys what is waiting
  for the frame's end, and releases every object, the instance last (the
  members are declared in that order): a page whose program returns still
  holding WebGPU objects never exits.

### Writes and destruction

WebGPU orders `Queue::WriteBuffer()` and `Queue::WriteTexture()` with the
submissions around them, so the Vulkan backend's per-frame copies of
`kPerFrame` resources, its host buffers, and its garbage collector have no
counterpart here.
- **Pending writes:** a resource with changes for the GPU derives from
  `WebGpuPendingWrite`, calls `MarkPendingWrite()` as it changes, and has
  `WritePending()` called once as the next frame ends. The base class adds and
  removes the registration, so a resource only marks and writes. A mesh pool,
  which takes writes on any thread, is registered with the backend as it is
  created instead (`RegisterMeshPool()`), and written every frame.
  `WritePending()` is given the queue, whose writes land before every command
  in the frame, and the frame's command encoder, for changes that are commands
  (a new render target's clear), which come before the frame's passes. A change
  whose commands must come before a write orders them itself, as a mesh
  pool's growth does (see
  [Mesh pools and indirect draws](#mesh-pools-and-indirect-draws)).
- **After the frame:** a destroyed resource writes its pending changes at once,
  and hands its buffer or texture to the backend (`DestroyAfterFrame()`), which
  calls `Destroy()` on it once the frame being drawn is submitted, and only
  then takes its bytes from `GetAllocatedBytes()`. `Destroy()` frees the GPU
  memory once work already submitted is done, so memory doesn't wait for
  JavaScript's garbage collector. A destroyed binding data's constants slot is
  returned to its factory then too (`ReleaseAfterFrame()`), so new binding
  data doesn't write it while the frame may still read it. Outside a frame
  (before the first, or while the canvas has no size), both happen at once.
  This is the backend's one place for it, which every resource uses.

**Brittleness:** `Destroy()` is safe only because it waits for the frame's
submit, after which nothing recorded can use the resource. Work recorded
outside a frame (such as uploads on another thread) would have to keep a
destroyed resource out of it.

### Buffers

`WebGpuRenderBuffer` is one class for vertices, indices, and storage: one GPU
buffer, with `CopyDst` added to its usage, and a CPU copy of every volatility,
`kStaticWrite` too, as `WriteBuffer()` writes whole 4-byte words and a write
that isn't aligned (such as one `uint16_t` index) needs the bytes around it.
`Set()`, `SetRange()`, `Clear()`, and `Edit()` change the CPU copy and mark the
bytes (`WebGpuPendingBytes`, one range holding a frame's changes), written as
the frame ends. A `kStaticWrite` buffer writes each change at once. Storage
buffers have `Indirect` usage too, so a storage buffer of `MeshDraw` values can
be drawn from.

### Textures and samplers

- **Texels:** `WebGpuTexture`, `WebGpuTextureArray`, and `WebGpuVolumeTexture`
  share `WebGpuTexels`, as the Vulkan ones share `VulkanTexels`: one GPU
  texture, the view and sampler a binding reads it with, and, unless it is
  `kStaticWrite`, a CPU copy, which `Get()` and editing read. Changes mark a
  region (one region holding a frame's changes, in three dimensions: in a
  texture array, z is the layer), written with `WriteTexture()` as the frame
  ends. A texture array's view is always `2d-array`, even with one layer.
- **Formats:** `kRgba8Srgb` is `rgba8unorm-srgb`, `kRgba8` `rgba8unorm`,
  `kRg8` `rg8unorm`, `kR8` `r8unorm`, and `kRgba4` is `rgba8unorm`, each 4-bit
  channel `v` expanded to `v * 17` as it is written, while the CPU copy keeps
  the 4-bit texels. `kDepth` is only for render targets. Every format can be
  filtered (`CanFilter()`), `kDepth` through its sampled copy.
- **Mip levels:** a texture or texture array with mipmaps has each layer's mip
  levels generated on the CPU with `GenerateMipmaps()` (`gb/render/mipmaps.h`)
  from the whole layer each time it is written, as Vulkan does from its host
  buffer, so painting a texture each frame regenerates every layer painted. A
  volume texture has no mip levels. Sizes and tile sizes are validated as
  Vulkan validates them (a tile size dividing the size, and powers of two for
  mipmaps).
- **Samplers** are cached by options, as Vulkan's are: linear or nearest
  filtering, with a linear mip filter for mipmaps; `repeat`, `mirror-repeat`,
  or `clamp-to-edge`; and anisotropy 16 where every filter is linear (filtered
  and mipmapped), and otherwise 1, as WebGPU allows nothing else. They leave
  `lodMaxClamp` at its default, and are cached without the tile size: Vulkan's
  `maxLod` always ends at the texture's last mip level, which a WebGPU view
  holds no more than.

### Bindings

Each `BindingSet` is a bind group (`kView` 0, `kMaterial` 1, `kInstance` 2),
within WebGPU's limit of 4. A binding's WGSL numbers depend only on its own
index `n`, so every shader of a pipeline agrees, whatever else each declares,
and the backend computes the same numbers from a `Binding`'s index alone
(`GetWgslBinding()`):

| Binding | WGSL bindings | Layout entry |
|---|---|---|
| `kConstants` at `n` | `2n` | uniform buffer |
| `kStorageBuffer` at `n` | `2n` | read-only storage buffer |
| `kTexture` at `n` | `2n`, `2n + 1` | `float` 2D texture, `filtering` sampler |
| `kTextureArray` at `n` | `2n`, `2n + 1` | `float` 2D array texture, `filtering` sampler |
| `kVolumeTexture` at `n` | `2n`, `2n + 1` | `float` 3D texture, `filtering` sampler |

- Every texture binding is `float` with a `filtering` sampler, which a nearest
  sampler also fits, so a layout never depends on what is bound.
- `WebGpuBindingDataFactory` makes one set's bind group layout, visible in the
  stages of each binding's `shader_types`; a view's bindings are visible in
  both stages, as every pipeline on its binding layout shares them and a
  material's shaders may read one in a stage the layout didn't name. Each
  binding data takes a slot in one of the factory's uniform buffers, aligned to
  `minUniformBufferOffsetAlignment` (256), with as many slots as fit
  `maxUniformBufferBindingSize` (64 KiB), holding all its constants bindings.
  Its bind group's entries are at its slot's offset, so it needs no dynamic
  offset. A slot never moves, and a factory with no free slot adds a buffer
  rather than growing one, so constants never make a bind group again.
- `WebGpuBindingData` writes constants to a CPU copy and marks them, written
  into its slot as the frame ends. Its one bind group is made when it is first
  drawn, and again when a texture or storage buffer binding is set to another
  resource, or a render target bound in it is resized (each target has a
  version that counts its textures being replaced). A draw made before such a
  change in the same frame draws with what was bound when it was made. A
  binding with nothing set binds its `DefaultBindings` resource; drawn when the
  render system has no defaults (before it sets them, or after it clears
  them), the draw is skipped, with an error logged once. A texture or render
  target bound to binding data must outlive it while it is drawn, as on
  Vulkan.
- Limits, each failing the layout or pipeline with an error before WebGPU sees
  it: a binding index above 499 (`kMaxWebGpuBindingIndex`, as WebGPU numbers a
  group's bindings below 1000), constants larger than
  `maxUniformBufferBindingSize`, and more constants, storage buffer, or texture
  bindings in a stage, across a pipeline's three sets, than the device's
  `maxUniformBuffersPerShaderStage` (12 by default),
  `maxStorageBuffersPerShaderStage` (8), or the smaller of
  `maxSampledTexturesPerShaderStage` and `maxSamplersPerShaderStage` (16),
  which `WebGpuRenderPipeline` counts. Binding data is made on the main thread
  only.

**Brittleness:** the numbering is computed in two places, the CMake script and
`GetWgslBinding()`, which must agree. `gb_wgsl_bindings_test` and
`webgpu_format_test.cc` each state it, and render-check's shaders exercise
every binding type through the script.

### Pipelines

`WebGpuRenderPipeline` keeps what `CreatePipeline()` was given, and holds a
`wgpu::RenderPipeline` for each kind of pass it draws in (`WebGpuPassKind`:
the color format or none, the depth format or none, whether depth is
read-only, and the sample count), as WebGPU bakes those into a pipeline, as
`VulkanRenderPipeline` keeps one per pass layout. The frame's kind is made as
the pipeline is created; any other the first time it draws there. A read-only
depth pass needs its own, as WebGPU refuses a pipeline that writes depth
there.
- From `MaterialConfig`: depth compare and write from `DepthMode` and
  `DepthTest` (never writing in a read-only depth pass); cull mode; blend
  states as Vulkan's; the color write mask from the color channels; and depth
  bias, its constant rounded to an integer, as WebGPU's is.
- Front faces are counter-clockwise (`CCW`), as on Vulkan: the converted
  shader's y flip makes up for WebGPU's y-up clip space, so a triangle's
  winding on the screen is as on Vulkan. render-check draws nothing culled
  (the backlog's *render-check checks face culling*); block-world's frames,
  drawn with `kBack` and `kFront`, match Linux's.
- Vertex attributes come from `VertexType`, packed one after another as
  Vulkan packs them, each `ShaderValue` to its `VertexFormat`. Every attribute
  needs a format, even one the shader doesn't read. WebGPU needs each
  attribute's offset to be a multiple of 4 (or of its size, if smaller), and
  the vertex's size a multiple of 4, so a vertex type packed otherwise fails
  with WebGPU's message. gb_imgui's, render-check's, and block-world's vertex
  types pack to whole 4-byte values.
- A pass without a color target has no color targets in its pipelines, and
  WebGPU accepts a fragment shader that writes color there.
- Creating a pipeline, its layout, or shader code is wrapped in a validation
  error scope, waited for, so a failure returns null with the browser's
  message rather than a later uncaptured error. This happens once per pipeline
  and kind of pass, and the wait returns to the browser (see the backlog's
  *Pipelines created before their first draw*).

### Frames

```
BeginFrame:  read the canvas's size; if it changed, configure the canvas and
             make the frame's textures again; false if it has no size.
EndFrame:    write what is pending (buffers, textures, binding data, render
             targets' clears, mesh pools).
             Encode each pass, in order, each followed by its depth copy, then
             the frame: 4-sample color (sRGB) and depth, resolved into the
             frame texture (1 sample, sRGB).
             Copy the frame texture into the canvas's current texture.
             (EndFrameAndReadImage: also copy it into a buffer to map.)
             Submit, destroy what waited for the frame's end, and wait for the
             oldest frame while more than two are in flight.
             (EndFrameAndReadImage: map the buffer, wait, make the Image.)
```

- **Color.** The canvas is configured as `rgba8unorm`, which every browser
  takes (Windows prefers `bgra8unorm`, which costs Chrome a conversion it does
  anyway for presentation), opaque, with `RenderAttachment | CopyDst` usage.
  The frame is drawn into a multisampled `rgba8unorm-srgb` texture, resolved
  into the frame texture, also `rgba8unorm-srgb` (with `CopySrc` usage), which
  is copied into the canvas byte for byte, as WebGPU copies between formats
  that differ only in sRGB. Shaders write linear color, which the sRGB targets
  encode, the clear color is each channel over 255 as Vulkan takes it
  (`GetWebGpuClearColor()`), and `kRgba8Srgb` textures are read decoded, so
  the bytes are Vulkan's. Resolving straight into an sRGB view of the canvas's
  texture doesn't work: on SwiftShader the canvas got the linear values. The
  copy costs one frame-sized copy a frame.
- **The canvas's texture** is taken in `EndFrame()`, just before it is copied
  into, and never kept: in Chromium, the canvas has a new, transparent texture
  after every return to the browser, whether it waited for an animation frame
  or only yielded. Every frame is drawn whole into the frame texture, so this
  changes nothing, and a piloted run shows whichever frame was last copied when
  the browser draws the page. If the canvas has no texture to give, the error
  is logged and the next frame configures the canvas again.
- **Reading a frame** copies the frame texture (not the canvas's) into a
  `MapRead` buffer in the same submission, rows 256-byte aligned as copies
  need, then waits for its map. Alpha is set opaque, as Vulkan's read back is.
- **Resize:** a change in the canvas's size configures the canvas again and
  makes the frame's textures again, and render targets that follow the frame
  resize then, as `RenderSystem` already does. `GetFrameDimensions()` is
  guarded by a mutex, as Vulkan's is.
- **Draws** are gathered as `Draw()` is called, each a `FrameDraw` holding the
  pipeline, bind groups, and buffers it draws with, kept by pass (null for the
  frame) and then view order, and encoded as the frame ends in the same order.
  A draw list's commands become draws as it is drawn, as a mesh's do. Each draw
  sets only the pipeline, scissor, bind groups, and buffers that differ from
  the draw before it, as each call reaches JavaScript. Scissors are set as
  Vulkan's are and reset at each draw list's end; a scissor beyond the frame
  is clipped to it (`GetWebGpuScissor()`), as WebGPU fails one, where Vulkan
  clips it. A draw whose pipeline or bind group can't be made (which is
  logged) draws nothing.
- **Frames in flight:** at most two (`kMaxFramesInFlight`), as Vulkan's
  backend keeps. Each frame's end keeps the future of
  `Queue::OnSubmittedWorkDone()`, and while more than two are outstanding,
  waits for the oldest. A wait that times out is logged and its future
  dropped, as the next frame's wait covers it. A page the browser paces never
  waits, as each frame is drawn before the next animation frame; a piloted
  page only yields between frames, and without the bound submits faster than
  SwiftShader draws, until a read back after about 300 frames times out.

**Brittleness:** taking the canvas's texture anywhere but `EndFrame()` would
break in a piloted run, which yields between frames. It is taken in one
function, which says why.

### Passes, render targets, and depth

WebGPU can neither sample a `depth32float` texture through a `float` binding
(only `depth` or `unfilterable-float`, which take a different sampler and WGSL
type than naga writes for GLSL's `sampler2D`), nor resolve depth. So a depth
target is two textures:
- its depth texture, `depth32float`, which passes draw into, and
- its *sampled copy*, `r32float` (filterable with `float32-filterable`; where
  the device lacks it, `r16float`, filterable everywhere, but holding about 3
  decimal digits), which bindings sample.

`WebGpuDepthCopy` writes the copy with a pass of its own after each pass that
writes the depth target: one triangle over the target, whose fragment shader
loads each pixel's depth (`textureLoad`) and writes it to the copy. For a
multisampled pass, the same pass is the depth resolve: it loads each pixel's
first sample of the multisampled depth, as `RenderPassConfig` says a resolve
does, and writes it both to the depth target (`frag_depth`) and to its copy.
Its two WGSL shaders are strings in `webgpu_depth_copy.cc`.
- `CanFilter(kDepth)` is true, so depth targets created with filtered sampler
  options work as on Vulkan.
- `DepthUse::kReadOnly`: the pass attaches the depth texture read-only (with a
  `depthClearValue` all the same, which the browser requires), and bindings
  sample its copy, which holds the same depth, so there is no hazard.
- A target sampled before the pass that draws it holds last frame's depth, as
  its copy is last frame's.
- Cost: one frame-sized, single-sampled pass for each pass that writes a depth
  target, each frame.

`WebGpuPass` keeps its config, and draws into its targets' own textures, or for
a multisampled pass into 4-sample color and depth textures of the targets'
size, made again when they resize, which it resolves from: color with
`resolveTarget`, and depth with the depth copy. Color clears to the pass's
clear color unless it keeps it, and depth clears to 1, loads (`kKeep`), or is
read-only. A multisampled pass always clears its targets (as
`RenderPassConfig` requires), discards its multisampled color after the
resolve, and stores its multisampled depth for the depth copy that follows.
Passes are encoded in the order `BeginFrame()` gave them, then the frame, all
in one command encoder, so a later pass samples what an earlier one drew in the
same frame.

`WebGpuRenderTarget` is a texture without a CPU copy, with `RenderAttachment |
TextureBinding` usage, in its color format or as a depth target as above, with
an ordinary sampler. A new or resized target is cleared as the next frame ends,
before any pass: color to transparent black, and depth (and its copy) to the
far plane. Resizing replaces its textures, which its version counts.

**Brittleness:** the copy must follow every write of a depth texture. Only
`WebGpuPass::Encode()` writes one, and adds the copy itself; a render target's
clear writes both textures.

The frame is encoded beside the passes rather than as one of them:
`DoEndFrame()` sets up its 4-sample color and depth and the resolve as
`WebGpuPass::Encode()` does for a multisampled pass, and its draws are kept
under a null pass (the backlog's *The WebGPU frame as a pass*).

### Mesh pools and indirect draws

- `WebGpuMeshPoolBuffers` holds a vertex and an index buffer (`uint16` or
  `uint32`), with `CopySrc` usage. `WriteMesh()` copies the data into a pending
  list, written as the next frame ends, so a write is never more than a frame
  late, as on Vulkan. Its indices are also kept on the CPU, for the bytes
  around a 16-bit write; its vertices must be a whole number of 4-byte words,
  which every pipeline's vertices already are, or the pool fails to create.
- `Grow()` makes larger buffers as the frame ends, and copies the old contents
  in on the GPU with a command buffer of its own, submitted before the pool's
  writes: the queue orders writes and submissions as they are made, and a copy
  in the frame's own commands would land after the writes, overwriting them.
- A draw holds the pool's `Buffers`, read as the frame is encoded, so a draw
  made before the pool grows in the same frame reads the grown buffers, which
  hold what was written after the growth. A pool destroyed in a frame writes
  its pending growth and writes as it is destroyed, and can still be drawn in
  that frame. As on Vulkan, a draw list that sets a pool and then vertices of
  its own keeps the pool's indices.
- Writes and growth are thread-safe, under the pool's own mutex; WebGPU is used
  only on the main thread, as the frame ends, and a pool is destroyed there. A
  pool registers itself with the backend as it is created, and unregisters as
  it is destroyed, as Vulkan's do.
- Reuse tickets are the number of frames ended (`GetFramesEnded()`): space
  freed while frame `N` is built can be written again once frame `N` is
  submitted, as later writes are ordered after it. While no frame ends (a
  canvas with no size), freed space isn't reused, and the pool grows instead.
- `DrawCommand::kIndirect` is one `DrawIndexedIndirect()` for each `MeshDraw`,
  at the storage buffer's value size apart (20 bytes). With
  `indirect-first-instance`, which the backend requires, each draw's first
  instance is its own, as `gl_InstanceIndex` needs. Draws past the end of the
  storage buffer are skipped with an error, as WebGPU would fail the whole
  frame for them.

### The gaps

What WebGPU lacks, and what the backend does:

| Gap | Backend |
|---|---|
| Clamp to border | Creating the texture fails, naming `kClampEdge` |
| Wireframe (`RasterMode::kLine`) | Creating the pipeline fails |
| 3-channel 8 and 16-bit vertex values | Creating the pipeline fails |
| `kRgba4` | Expanded to `rgba8unorm` for the GPU |
| Many indirect draws in one call | One call each, which draws the same |
| Multisampling other than 1 or 4 | Always 4 |
| Sampling or resolving depth | A sampled copy, written by a pass |
| `indirect-first-instance` missing | Creating the backend fails |

Nothing in Game Bits needs the three that fail, each a backlog item: *Clamp to
border on the web*, *Wireframe on the web*, and *Three-channel narrow vertex
values on the web*. Multi-draw is *Multi-draw on the web*.

gb_imgui created its font atlas with `kClampBorder` and a transparent border.
Its texture coordinates are always within the atlas (each glyph's rectangle,
and the white texel, with the atlas's padding around them), and it samples
without filtering, so no sample reaches the border, and it now clamps to the
edge on every platform, which draws exactly the same pixels.

### Shader conversion

A web build of `gb_embed_shader` (`CMake/GameBitsTargetCommands.cmake`) runs
these steps in its one custom command, and embeds `<out>.wgsl` with
`gb_embed_data`, as the SPIR-V is embedded elsewhere:

```
glslc -Werror -MD -MF <out>.wgsl.d -MT <out>.wgsl -o <out>.spv <in>
spirv-opt --split-combined-image-sampler <out>.spv -o <out>.split.spv
naga --validate 0 <out>.split.spv <out>.raw.wgsl
cmake -DINPUT=<out>.raw.wgsl -DOUTPUT=<out>.bound.wgsl \
  -P CMake/GameBitsWgslBindings.cmake
naga <out>.bound.wgsl <out>.wgsl
```

- `spirv-opt` is found beside `glslc` in the Vulkan SDK, and `naga` on the
  `PATH`. A web build without one fails to configure where a shader is
  embedded, with a message naming the install script.
- `-MT` names the WGSL as the depfile's target, so a shader is converted again
  when a file it `#include`s changes, as it is compiled again elsewhere. A
  native build's command, and its SPIR-V, are as they were.
- WGSL gives a texture and its sampler a binding each, where GLSL's combined
  image sampler is one. `spirv-opt --resolve-binding-conflicts` can't number
  them as the backend needs: it numbers by what each shader declares, so
  render-check's `pass_mist.frag` (only binding 1) and `pass_water.frag`
  (bindings 0 and 1) would put `world_depth` at different numbers. Instead,
  naga converts without validation, which leaves a texture and its sampler on
  one binding; `GameBitsWgslBindings.cmake`, a short CMake script, renumbers
  each `@binding(n)` by the type of the `var` that follows it (`sampler` or
  `sampler_comparison` to `2n + 1`, anything else to `2n`), failing on a
  binding with no `var` or a binding array; and naga reads the result back,
  validating it, and writes it again (which, unlike validating alone, prints
  nothing). The conversion needs no tool beyond those.
- Entry points are `main`, which the backend's pipelines name.

**Brittleness:** the renumbering reads naga's WGSL text, so a naga that writes
bindings differently breaks it. naga is pinned (`NAGA_VERSION`), the second
naga validates the result, `gb_wgsl_bindings_test` checks the script on naga's
shapes, and a mismatch between a shader and the backend's layout is a pipeline
error in the first page run.

### gb_imgui

gb_imgui's shaders are behind `imgui_shaders.h`, with the pasted SPIR-V in
`gen_imgui_shaders.cc` (every platform but the web) and the WGSL in
`web_imgui_shaders.cc`, which `src/gb/imgui/CMakeLists.txt` picks as platform
files. The WGSL is converted by the steps above from
`assets/shaders/imgui_shader.vert` and `.frag` (the sources of the pasted
SPIR-V) and pasted in as raw string literals, with a comment giving the
commands, so gb_imgui needs no tools to build (the backlog's *ImGui shaders
compiled by the build*). The pasted SPIR-V and `glslc`'s output for those
sources differ only in a generator version, a struct's name, and the order of
decorations, so the WGSL is the same shader. gb_imgui's whole layer numbers
don't notice that a converted shader truncates an array layer.

### render-check

`RenderCheckBackend` (`examples/render-check/render_check_backend.h`) is what
render-check uses of a backend beyond `RenderBackend`: the flags
`SDL_CreateWindow()` needs, creating the backend for the window, passing the
`RenderBackend` on for `RenderSystem` to own, initializing ImGui's SDL support,
taking the SDL events the game reads, the GPU memory figure and its label,
multi-draw, and `CanUpdateDrawnStaticTextures()`. Its `CMakeLists.txt` picks
the implementation and its libraries with `if (EMSCRIPTEN)`, as Game Bits'
modules pick platform files, and embeds the same shaders, as WGSL in a web
build. The shared code names no backend, and has no `#ifdef`; a Vulkan-only
call in it would fail to compile in the web build.
- `vulkan_render_check_backend.cc`: `SdlVulkanWindow`, and the message system
  and `ThreadMessageDispatcher` that carry window events to it (which
  `OnEvent()` sends), `VulkanBackend` with validation on,
  `ImGui_ImplSDL2_InitForVulkan()`, VMA's total, multi-draw where the device
  has it, and `CanUpdateDrawnStaticTextures()` false.
- `webgpu_render_check_backend.cc`: `WebGpuBackend`, no window flags,
  `ImGui_ImplSDL2_InitForOpenGL(window, nullptr)`, `GetAllocatedBytes()` as
  "GPU memory (backend's count)", no multi-draw, and
  `CanUpdateDrawnStaticTextures()` true. `OnEvent()` does nothing, as the
  backend follows the canvas itself. Game Bits' ImGui (1.84) has no
  `InitForOther()`, and its `InitForOpenGL()` does the same setup, ignoring the
  GL context, where `InitForVulkan()` fails without SDL's Vulkan support, which
  a web build doesn't have (the backlog's *ImGui update*).

block-world picks its backend the same way, with `BlockWorldBackend` (*Web
demos*), and the backlog's *A render backend for an SDL window* would share
what the two have in common.

### Tools and CI

- `tools/install-vulkan-sdk.sh` extracts `spirv-opt` with the rest of the
  SDK's parts Game Bits uses, so every machine with Game Bits' Vulkan SDK has
  it.
- `tools/install-naga.sh <dir> <version>` runs `cargo install naga-cli
  --version <version> --locked --root <dir>` (about three minutes), and says
  to put `<dir>/bin` on the `PATH`. The version is 30.0.2, `NAGA_VERSION` in
  `cmake.yml` and `pages.yml`, and named in CLAUDE.md.
- `.github/actions/naga` installs it, cached by runner OS, version, and the
  script's hash, as `.github/actions/vulkan-sdk` does, and puts it on the
  `PATH`. GitHub's Ubuntu runners have `cargo`.
- `build-render-check-web` installs the Linux packages (for `xvfb-run`), the
  Vulkan SDK (for `glslc` and `spirv-opt`), naga, the Emscripten SDK, and
  Playwright, builds render-check for the web in Release, runs each of its
  scripts as a page with `tools/run-program.sh --timeout-secs 240` (about three
  times `mesh_pools.txt`'s time on a runner), every script even after one
  fails, and uploads `out/run/render_check` as the `render-check-web-frames`
  artifact. Its timeout is 45 minutes, enough for all seven to reach theirs.
  `build-block-world-web` and the Pages workflow install the same tools
  (*Web demos*).
- The cloud environment (`game-bits`) installs the Vulkan SDK with
  `spirv-opt`, and the Emscripten SDK; a session without naga installs it as
  CLAUDE.md says.

### Measured

On SwiftShader, in headless Chromium with the flags `tools/run-page.js` uses:
- At 1280 by 800, frame time is almost all 4-sample work: 10 quads take 0.18 s
  a frame, with or without the copy into the canvas, and 0.02 s with the frame
  drawn with 1 sample. render-check's passes section, with its multisampled
  world pass, takes about 0.38 s a frame, and 0.21 s single-sampled: each
  frame-sized 4-sample pass (its clear, draws, and resolve) costs about 0.17 s,
  and each depth copy little.
- render-check's seven scripts, in Release, take from start to exit, in a cloud
  session and on a CI runner:

  | Script | Frames | Session | Runner |
  |---|---|---|---|
  | `gui.txt` | 138 | 53 s | 39 s |
  | `instances.txt` | 84 | 33 s | 23 s |
  | `mesh_pools.txt` | 265 | 90 s | 73 s |
  | `passes.txt` | 136 | 46 s | 35 s |
  | `scene.txt` | 92 | 33 s | 25 s |
  | `texture_arrays.txt` | 84 | 31 s | 24 s |
  | `textures.txt` | 91 | 32 s | 26 s |

  That is about 0.3 s a frame in a session and 0.25 s on a runner, after about
  6 s of starting up: `mesh_pools.txt` runs past `run-program.sh`'s 60 s
  default. The same scripts take 3 to 10 s each on Linux, on lavapipe.
  Building render-check for the web took a runner 4.1 minutes, and
  `build-render-check-web` 9.5 minutes in all.
- `instances.txt`'s GPU bytes stay level (47.75 MB) as it recreates every
  instance each frame, as Linux's do. Creating and destroying a hundred
  64 KiB textures and storage buffers a frame for 300 frames took
  `GetAllocatedBytes()` from 65,548 to 13,172,748 within a frame and back, with
  no WebGPU errors.

### Confirmed

On SwiftShader in headless Chromium 158:
- Its limits: 4 bind groups, 8 dynamic uniform buffers per pipeline layout, 10
  storage buffers and 16 sampled textures and samplers per stage, 256-byte
  uniform and storage offset alignment, 64 KiB uniform bindings, 1 GiB storage
  bindings and buffers, 8192 2D and 2048 3D texture sizes, 256 array layers,
  and 1000 bindings per group. It has `indirect-first-instance` and
  `float32-filterable`, but not `multi-draw-indirect`. The canvas's preferred
  format is `rgba8unorm`.
- The clear color (32, 32, 48) reads back as (99, 99, 120), and a shader's
  (0.5, 0.25, 0) as (188, 137, 0): the sRGB encoding Vulkan's swap chain gives.
  Resolving into an sRGB view of the canvas's texture gave (32, 32, 48) and
  (128, 64, 0), the encoding lost, though drawing into that view without
  multisampling did encode.
- Every frame's canvas texture is new and transparent black, after a
  `MessageChannel` yield as after an animation frame, whether or not the frame
  before it was read back.
- A page whose program returned while holding the device, queue, surface,
  adapter, and instance never exited; releasing them first, it exited with its
  code.
- Validation error scopes, waited for, report a bad shader and a bad pipeline
  at creation. A depth-only pipeline whose shader writes color is valid; a
  color pipeline whose shader writes no color is valid only with a write mask
  of none (a material with no color channels). A `depth32float` texture in a
  `float` texture binding is refused, as is a pipeline that writes depth in a
  read-only depth pass, and a read-only depth attachment with
  `depthClearValue` unset (NaN) is a page error. Binding number 1000 is
  refused.
- In a page opened with `canvas=fixed`, as `tools/run-page.js` opens one,
  `SDL_SetWindowSize()` (the pilot's `resize`) resizes the canvas, and the
  next frame draws at the new size.
- Against render-check's Linux frames on lavapipe: the blend modes, unset
  bindings, and storage buffers match pixel for pixel; the quad grid and
  volume textures to within 1 in a channel, as SwiftShader's and lavapipe's
  sRGB encoding of the same float differ by 1; mip levels to within 1, apart
  from a 2 px stripe in the sRGB format texture, where the two filter between
  levels differently; and the passes section, multisampled and not, apart
  from quads' edges, which the two cover differently even single-sampled, and
  a few contours of the water's ripples (about 1,100 of the world's 76,800
  pixels differ by more than 8). gb_imgui's text, colors, and scissor
  clipping match to within 8 in a channel.
- Dawn's bindings link into a test program run under Node, which has no
  WebGPU, as nothing touches WebGPU until it is called. They need C++20
  (`std::type_identity`).

### Building blocks

- `WebGpuBackend`, for any program that draws in a page, and
  `RenderCheckBackend` (with block-world's `BlockWorldBackend`) as the pattern
  for a program that picks its backend by platform.
- `gb_embed_shader`'s web conversion and `GameBitsWgslBindings.cmake`, which
  give any project's GLSL shaders to WebGPU unchanged.
- `GetWgslBinding()`, for WGSL shaders written by hand.
- `WebGpuPendingWrite` and `DestroyAfterFrame()`, the pattern for anything new
  in the backend that writes to the GPU or holds GPU objects.
- `WebGpuDepthCopy`, for sampling or resolving depth where the API can't.
- `tools/install-naga.sh` and `.github/actions/naga`.

## Checks

- `gb_render_webgpu_test` (`webgpu_format_test.cc`, under Node, in both web
  builds): texture formats and texel sizes, `kRgba4` expansion, every vertex
  format and the 3-channel ones that have none, `GetWgslBinding()`,
  `WebGpuPendingBytes`, scissors clipped to the frame, and the clear color.
  Nothing else can be unit tested without WebGPU.
- `gb_wgsl_bindings_test` (ctest, on every platform, as it needs only CMake):
  runs `GameBitsWgslBindings.cmake` on WGSL in naga's shapes (every binding
  type, in several sets, a `var` on the binding's line or the next, and a
  shader with none), and checks that it fails on a binding with no `var` and
  on a binding array.
- `gb_imgui_test` checks that the font atlas clamps to its edge.
- render-check's seven scripts, run as a page (see
  [render-check in a page](#render-check-in-a-page)), in sessions and in
  `build-render-check-web`: any WebGPU error, or a check whose result isn't as
  the page expects, fails the run, and the saved frames are compared with the
  Linux frames of the same name. block-world's `walk.txt` runs as a page too
  (*Web demos*).
