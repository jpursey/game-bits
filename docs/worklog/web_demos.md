# Web demos

render-check and block-world run in a browser for anyone, without building
anything:
- **GitHub Pages:** a workflow builds both for the web in Release on each push
  to `main`, and publishes them at `https://jpursey.github.io/game-bits/`, with
  a page listing them. README.md links to it.
- **Claude artifacts:** `tools/package-artifact.sh` gathers a page and the
  files beside it into a folder that a session publishes with the Artifact
  tool, to share by its link.

Each demo's page is what a visitor needs: a title, a loading message while
its files download, the canvas filling the browser window, and a plain message
where the browser can't run it. Both demos' pilot scripts run in headless
Chromium in CI, as render-check's do on Linux.

Block-world gets there in steps that start now, before the WebGPU backend is
finished: its shaders are compiled by the build, as render-check's are, and it
builds, runs, and is checked on Linux, natively (Vulkan on lavapipe), in CI.
Then it picks its backend per platform, as render-check does after *WebGPU
render backend*'s CL8a, and builds for the web with its assets packed by
*Files on the web*'s `gb_pack_assets()`. [Web
support](../designs/web_support.md) is the design for the whole project; this
is its last feature, and its Done is this feature's.

On Windows, block-world draws exactly as before, from shaders built into it
rather than `.spv` files a script made; render-check doesn't change.

## Behavior

- **On the web:** `render_check.html` and `block_world.html` are built for the
  web like any page, with block-world's `block_world.data` beside it holding
  its fonts and textures. Both are ordinary Game Bits pages: their pilot
  scripts run in `tools/run-program.sh`, and a visitor plays them by hand.
- **Block-world everywhere:**
  - Its shaders (`block.vert`, `block.frag`, `block_pool.vert`) move to
    `examples/block-world/shaders/` and are built into it with
    `gb_embed_shader()`, as render-check's are. A fresh checkout builds and
    runs it with no other step, on every platform.
    `assets/shaders/build-shaders.bat` is no longer needed for it.
  - It builds and runs on Linux, natively, with Vulkan, and CI runs its
    scripts there on lavapipe.
- **The page around a program** (`CMake/GameBitsShell.html`), for every page:
  - Its title is the program's name in words (`block_world` is "Block
    World").
  - A message shows what is loading (the program, then a page's packed
    assets, with their progress) until `main()` starts.
  - The canvas fills the browser window, so SDL's window is the window's size
    and follows it. A tool that needs the program's own window size adds
    `canvas=fixed` to the address, which `tools/run-page.js` does, so pilot
    scripts' `resize` steps work as now.
  - Where the browser lacks JSPI, a message says the page needs a browser that
    has it (Chrome 137, Firefox 153, Safari 27, or later), instead of a
    failure in the console.
  - If the program stops with an error, the last lines it logged are shown
    over the canvas, so a visitor sees "no WebGPU" (logged by the backend)
    rather than a still canvas.
  - The canvas takes focus when the page loads and when it is clicked, and
    right-clicking it opens no menu, as block-world turns the camera with the
    right button.
- **`tools/package-artifact.sh <page.html> <out-dir>`** copies a page and its
  `.js`, `.wasm`, and `.data` into `<out-dir>`, checks they fit an artifact
  (the page and its `.js` at most 16 MB, its `.wasm` and `.data` at most 15
  MB), and refuses a build with threads, which an artifact can't run. It
  prints what to publish.

## Design

### Names

- *Web demos* is the feature's name; "demo" is a page published for people to
  play, of an example that already exists. "Showcase" and "gallery" say less
  about what a visitor does.
- `tools/package-artifact.sh`, beside `tools/run-program.sh`. "Package" is
  what it does; "export" would read as converting the program, and "publish"
  as doing the publishing, which the Artifact tool does.
- `.github/workflows/pages.yml`, as GitHub names the feature, beside
  `cmake.yml`.
- `examples/web-demos/index.html` is the page listing the demos on Pages. It
  is an example of how the demos are found, not a program, so it is beside
  them rather than in `CMake/`.
- `canvas=fixed` in a page's address keeps the canvas at the window size the
  program asks for. `size=program` and `resize=0` say less about what is
  fixed.
- block-world's backend choice follows render-check's: `BlockWorldBackend`,
  with `vulkan_block_world_backend.cc` and `webgpu_block_world_backend.cc`.

### Block-world on Linux

Built on Linux with clang, as CI builds render-check
(`-DCMAKE_BUILD_TYPE=Release -DCMAKE_C_COMPILER=clang
-DCMAKE_CXX_COMPILER=clang++`), block-world compiled and linked with no errors
and no warnings, with `-Werror` on, as it is today: nothing in it is
Windows-only. With its three shaders compiled to `assets/shaders/*.spv` by
hand (what `build-shaders.bat` does on Windows), both scripts passed on
lavapipe under `tools/run-program.sh`: `walk.txt` in 33 s, and
`chunk_pool.txt` in 465 s (647 frames). Its frames show the world, the GUI, and
the camera as on Windows, at about 440 ms of CPU a frame for about a million
triangles.

So *Block-world on Linux* is what falls out of compiling its shaders in the
build: CL1 does that, and CL2 adds it to CI and the docs.

### Block-world's shaders

```
# examples/block-world/CMakeLists.txt
gb_embed_shader(block_world shaders/block.vert shaders/block_vert.h
  kBlockVertexShader)
gb_embed_shader(block_world shaders/block.frag shaders/block_frag.h
  kBlockFragmentShader)
gb_embed_shader(block_world shaders/block_pool.vert shaders/block_pool_vert.h
  kBlockPoolVertexShader)
```

- `WorldResources::InitGraphics()` makes its shader code with
  `CreateShaderCode(kBlockVertexShader.GetBytes())` and so on, in place of
  `LoadShaderCode("asset:/shaders/block.vert.spv")`. In a web build the same
  names hold WGSL (*WebGPU render backend*'s CL1).
- The three GLSL files move from `assets/shaders/` to
  `examples/block-world/shaders/`, beside the code that uses them, as
  render-check's are. `assets/shaders/` keeps gb_imgui's two sources, whose
  SPIR-V is pasted into `gen_imgui_shaders.cc`, and `build-shaders.bat`, which
  only they then need. This is block-world's half of the backlog's
  *Block-world and ImGui shaders compiled by the build*, which this plan
  renames *ImGui shaders compiled by the build*, for the half that stays.
- On Windows the same SPIR-V is embedded that `build-shaders.bat` wrote
  (`glslc` with no options, where `gb_embed_shader()` adds `-Werror`, which
  these compile under), so it draws the same. Building it needs `glslc`, as
  render-check does, which every machine with the Vulkan SDK has.

### Block-world in a page

A scratch copy of block-world, with `VulkanBackend` swapped for `gb_render`'s
test backend (the one change it needed), built for the web in Release with
Emscripten 7.0.1 and its assets preloaded, ran `walk.txt`'s steps in headless
Chromium under `tools/run-program.sh`: title, then playing (the world built in
about a second), then walking, 213 frames, exiting with code 0. So in a web
build without threads it needs nothing it lacks:
- No `gb_job`, threads, or `ThreadMessageDispatcher`: its messages go through a
  `PollingMessageDispatcher`, and it builds its chunks on the main thread.
- Its loop is `Game`'s, which waits for the next frame in a page (*Programs in
  the browser*).
- It finds `assets` by name from its current folder, `/` in a page, and writes
  ImGui's layout to `game:/block-world-ui.ini`, in memory there (*Files on the
  web*).
- What is Vulkan's: `SdlVulkanWindow`, `VulkanBackend`, `SDL_WINDOW_VULKAN`,
  and `ImGui_ImplSDL2_InitForVulkan`, all in `BlockWorld::Init*()`.

What it draws with, which the WebGPU backend must have: a texture array (its
blocks), a storage buffer read in a vertex shader (chunk positions), a mesh
pool drawn with an indirect draw, depth, and ImGui. *WebGPU render backend*'s
CL5, CL6, and CL7 cover each, and CL8b's render-check draws each.

**Backend choice.** `BlockWorldBackend` (`block_world_backend.h`), as
render-check's `RenderCheckBackend`:

```
class BlockWorldBackend {
 public:
  // Flags for SDL_CreateWindow(): SDL_WINDOW_VULKAN for Vulkan, none for
  // WebGPU.
  static uint32_t GetWindowFlags();

  // Creates the backend for the platform, drawing into the context's
  // SDL_Window, taking what it needs from the game's context (Vulkan's
  // window takes its SDL events from the context's message system).
  static std::unique_ptr<gb::RenderBackend> Create(
      const gb::ValidatedContext& context);

  // Initializes ImGui's SDL support for the backend.
  static void InitImGui(SDL_Window* window);
};
```

All static, as block-world needs nothing of a backend after creating it (its
`render_backend_` member is unused, and goes). The two files are picked with
`if (EMSCRIPTEN)` in its `CMakeLists.txt`, with `gb_render_vulkan` and
`gb_render_vulkan_sdl` or `gb_render_webgpu`.
- ImGui's SDL backend in Game Bits' copy of ImGui has no `InitForOther()`. The
  WebGPU file uses `ImGui_ImplSDL2_InitForOpenGL(window, nullptr)`, which does
  the same (`InitForMetal()` does too), with a comment saying why. render-check
  needs the same in *WebGPU render backend*'s CL8b.
- `gb_pack_assets(block_world "${GB_DIR}/assets" ...)` packs the files it
  reads (three fonts and `textures/block.png`) and the fonts' licenses, as
  *Files on the web* plans. Its whole `fonts` and `textures` folders would be
  2,665,844 bytes, most of them fonts it doesn't use.

**Mouse look in a page.** Holding the right button turns the camera, with
`SDL_SetRelativeMouseMode()`, which in a page locks the pointer at the next
input event after it is asked (*Programs in the browser*'s SDL findings):
- The right button's own press is the event that asks, so the lock comes with
  the first movement after it, not the press.
- `SDL_WarpMouseGlobal()`, which puts the cursor back where the drag started,
  does nothing in a page. The cursor reappears where the lock left it, which
  is where it was, as the browser doesn't move it while locked.
- Escape leaves pointer lock, as the browser requires; block-world doesn't
  quit on Escape, so nothing else happens.
- The page's context menu would open on the right button, so the shell stops
  it (see [The page](#the-page)).

None of these can be checked headless (Playwright's mouse in pointer lock
jumps), so they are left to the owner in a real browser.

### The page

`CMake/GameBitsShell.html` is the page around every program in a web build.
Each change below is for every page, and only on the web:
- **Title:** `thisProgram` with each `_` a space and each word capitalized.
- **Loading:** a line of text over a dark background, from Emscripten's
  `Module.setStatus()`, which it calls with what is loading ("Downloading
  data... (1200000/2665844)" while a package downloads), and hidden at
  `onRuntimeInitialized`, just before `main()` starts. (A `preRun` step is
  too early: the package's own step returns before its download ends.)
- **Canvas size:** by default, CSS sizes the canvas to the window (`100vw` by
  `100vh`), which SDL's driver follows for a resizable window: the canvas's
  pixels, `SDL_GetWindowSize()`, and SDL's resize events follow the browser
  window. With `canvas=fixed` in the address, the canvas has no CSS size, and
  keeps the size the program gives its window, as every page does today.
  `tools/run-page.js` always adds it, so a script's window size and `resize`
  steps are as on Linux.
- **JSPI:** the program's script tag (Emscripten's `{{{ SCRIPT }}}`) is in a
  `<template>`, which the shell copies into the page only if
  `WebAssembly.Suspending` is there. Without it, the message names the
  browsers that have it, and the program isn't loaded.
- **Errors:** the shell keeps the last 20 lines of stderr (its `printErr`,
  which still writes each to the console). When the program exits with a
  code other than 0, aborts, or can't start (such as a `.data` that can't be
  fetched), it shows them over the canvas.
  WebGPU is the backend's to check: it logs that there is no adapter, which
  then shows. A page without drawing (such as `templates/sdl`) needs no
  WebGPU.
- **Input:** the canvas is focused when `main()` starts and on each click, so
  keys reach it, as they must in an iframe (a Claude artifact) after a click.
  Its `contextmenu` event is stopped.

`gbFiles`, `gbExit`, and `Module.FS`, which tools use, don't change. The
shell also sets `gbStarted` as `main()` is about to start, which
`tools/run-page.js` waits for before it counts the second `--press-keys`
waits: counted from the page's `load` event, as it was, the second ran out
about when a Debug program's window was made (about 1.0 to 1.2 s after
`load`, with either shell), so a key was sometimes lost (1 run in 8 with the
old shell, up to 7 in 8 with this one). Counted from `main()`, 12 runs in 12
passed.

**Brittleness:** a tool that opens a page without `canvas=fixed` gets the
viewport's size instead of the program's. `run-page.js` is the only one, and
it adds it in one place.

### GitHub Pages

`.github/workflows/pages.yml`:
- Runs on each push to `main` that changes more than docs, and by hand
  (`workflow_dispatch`). One run at a time for each branch: on `main`, a
  newer push waits for a run still deploying rather than cutting it off, as
  GitHub advises for Pages; on another branch, a newer run replaces the
  older.
- Two jobs on Ubuntu. `build`: the Vulkan SDK (`glslc`, `spirv-opt`), `naga`
  (*WebGPU render backend*'s `.github/actions/naga`), and the Emscripten SDK
  (`.github/actions/emsdk`); then render-check and block-world, each built for
  the web in Release as its own project (as CI builds them natively), and
  gathered with `tools/package-artifact.sh`. `deploy`: publishes it, only on
  `main`, as the `github-pages` environment takes only the default branch, so
  a branch's run proves the build without publishing.
- The site is a folder: `index.html` (from `examples/web-demos/index.html`),
  `render-check/` (`render_check.html`, `.js`, `.wasm`), `block-world/`
  (`block_world.html`, `.js`, `.wasm`, `.data`), and `sdl-template/` (the
  same four for `templates/sdl`). It is uploaded with
  `actions/upload-pages-artifact` and published with `actions/deploy-pages`,
  with the `pages: write` and `id-token: write` permissions they need.
- `examples/web-demos/index.html` lists each demo with a line on what it is
  and how to play it (block-world: WASD to walk, hold the right button and
  move to look, left click to add a block, a right click to remove one), and
  what a browser needs. Below them, the SDL template is listed as the
  starting point for a new project: it is the program a visitor would copy
  to make their own, and the one page that runs without WebGPU.
- GitHub Pages serves `.wasm` as `application/wasm` and compresses it, which a
  `.wasm` needs to compile while it downloads. Block-world's Release `.wasm`
  is 2.1 MB, 0.8 MB compressed (see [Sizes](#sizes)).

What the owner does once: in the repository's Settings, Pages, set "Build and
deployment" to "GitHub Actions". The repository is public, so Pages needs no
paid plan. Until then the workflow would fail at its deploy step, so CL6
started only once the owner had done it, which they have.

CL6a builds this with the one page there is before the demos:
`templates/sdl`'s, in `sdl-template/`, with no Vulkan SDK or `naga`. It
uses `actions/upload-pages-artifact@v5` and `actions/deploy-pages@v5`, the
newest majors when it was written, pinned by major as the CMake workflow
pins its actions; `actions/configure-pages`,
which only static site generators need, is left out. CL6b adds the demos.

README.md gains a "Try it in a browser" section near the top, with the
site's address, the two links, and what a browser needs (JSPI and WebGPU, as
the index lists). The controls are only on the index, beside the links a
visitor follows.

### Claude artifacts

An artifact is a page published with the Artifact tool: an HTML file, plus
files beside it given in its `files` map, each published at the path the page
references. So a Game Bits page is published as it is: the page as the
artifact's file, and its `.js`, `.wasm`, and `.data` as files beside it.

`tools/package-artifact.sh <dir>/<name>.html <out-dir>`:
- Copies `<name>.html`, `<name>.js`, `<name>.wasm`, and `<name>.data` into
  `<out-dir>`, replacing any copies there. `.data` is included only if the
  page's `.js` names it (its package loader does), so a `.data` left beside a
  page by an older build isn't packaged, and one the `.js` names but that is
  missing fails.
- Fails, naming the file, if the page or its `.js` is over 16 MB, or its
  `.wasm` or `.data` over 15 MB: the Artifact tool takes 16 MB for the page
  and each text file, and 15 MB for each binary file. A Debug `.wasm` doesn't
  fit (`templates/sdl`'s is 36 MB), so an artifact is a Release build.
- Fails if the page was built with threads, which an artifact can't run, as
  it isn't cross-origin isolated. A build with threads starts them as
  workers, so its `.js` has `new Worker` (in Debug and in Release's minified
  code), which one without them never has.
- Prints the files with their sizes and media types, and the Artifact tool's
  `files` map to publish them with: each published at its own name beside the
  page, with `contentType` set: `text/javascript` and `application/wasm`
  for the `.js` and `.wasm`, and `application/wasm` for the `.data` too. The
  tool serves only the types it lists, by extension, and refused
  `application/octet-stream`; the package loader `fetch()`es the `.data` as
  bytes whatever its type, so publishing it as the one binary type the tool
  serves for a page's scripts changes nothing in the page.
- Publishes nothing.

A session then publishes it with the Artifact tool: the page as `file_path`,
and the other files in `files`, each with its media type. The files must be in
the session's working directory or scratchpad, where the tool reads them
from. It is private until the owner shares it, so publishing one is the
owner's call each time, and the CL that adds the script publishes one only
with the owner's go-ahead (through the orchestrator).

What the Artifact tool's description says it does, and what in a Game Bits
page might not survive it, for a first test publish to look for:
- **The page is wrapped in a document skeleton at publish time.** The shell
  is a whole document of its own (`<!doctype html>`, `<html>`, `<head>` with
  its `<title>`, `<style>`, and viewport `<meta>`). Wrapped, it may end up
  inside another document's `<body>`. A browser parses that leniently: a
  scratch page whose whole shell was put inside another page's `<body>` still
  ran, styled, and set its title (the shell sets `document.title` itself).
  What the tool does exactly is the test's to find out.
- **The `<template>` holding Emscripten's script tag.** The shell adds the
  program's script to the page from a `<template>` only where JSPI is. If the
  tool strips or rewrites `<template>` or `<script>` elements, the program
  never loads, and the loading message stays.
- **Files fetched by relative path.** The page's script is `<name>.js`
  beside it; Emscripten finds `<name>.wasm` relative to the script's own
  address, but the package loader fetches `<name>.data` relative to the
  page's. If the tool serves the page's document from somewhere other than
  its files (such as an iframe's `srcdoc`), the `.data` fetch, or all three,
  could miss: `.js` and `.data` resolve against the page's address.
- **External scripts only from a few CDNs, everything else inline or as
  published files.** A Game Bits page loads only its own files, published
  beside it, so this should hold, but it is the rule that decides whether
  files beside a page load at all.
- **Standard web media types only.** Found: the tool refused the `.data` as
  `application/octet-stream`, listing what it serves by extension (pages
  `.html`; scripts `.js` `.mjs` `.wasm`; data such as `.json` and `.txt`;
  images, fonts, media, and `.pdf`). It took the `.data` as
  `application/wasm`.
- **JSPI and keyboard focus in the artifact's frame.** An artifact is in an
  iframe: keys reach it only after a click, which the shell's focus on click
  supports, and the design's findings say JSPI works there.

### Sizes

Measured with the scratch copy of block-world above (Release, `-O3` as CMake's
Release gives, Emscripten 7.0.1), with the test backend in place of a render
backend:

| File | Bytes | Compressed (gzip -9) |
|---|---|---|
| `block_world.html` | 751 | |
| `block_world.js` | 163,595 | 41,085 |
| `block_world.wasm` | 2,068,980 | 798,002 |
| `block_world.data` (fonts and textures) | 2,665,844 | about 1.7 MB |

The WebGPU backend and Dawn's bindings add to the `.wasm` what they are: the
whole experiment page of *WebGPU render backend*, with the bindings, was
201 KB at `-O1`, so the backend should add well under 1 MB. render-check
links the same libraries with more of its own code and no assets, so its
`.wasm` should be 2 to 3 MB. Both are far under an artifact's 15 MB a file;
CL3b and *WebGPU render backend*'s CL8b measure them.

Block-world with the WebGPU backend (CL3b, Release, Emscripten 7.0.1):

| File | Bytes | Compressed (gzip -9) |
|---|---|---|
| `block_world.html` | 3,088 | 1,492 |
| `block_world.js` | 211,748 | 51,794 |
| `block_world.wasm` | 2,168,224 | 837,206 |
| `block_world.data` (the files it reads, and the fonts' licenses) | 340,892 | 244,727 |

The backend and Dawn's bindings add about 100 KB to the `.wasm`, against the
test backend. The `.data` is an eighth of the whole `fonts` and `textures`
folders, which are mostly font weights block-world doesn't use.

### Checks

- **CI:** *WebGPU render backend*'s CL9 runs render-check's seven scripts in
  headless Chromium. This feature adds, beside it:
  - `build-block-world-linux`: block-world natively on Ubuntu (Release,
    clang), `walk.txt` on lavapipe with a 4 minute timeout, its frames
    uploaded. `chunk_pool.txt` isn't run there: a runner draws on lavapipe
    about half as fast as a cloud session, so it takes over 15 minutes (see
    [To confirm](#to-confirm)), which would make this the slowest job in CI
    by far. A session whose change could affect the mesh pool or the view
    distance runs it by hand, until the backlog's *A lighter chunk pool
    script* makes it fast enough to come back to CI.
  - `build-block-world-web`: block-world for the web (Release), and `walk.txt`
    in headless Chromium, as built and as packaged for an artifact, its frames
    uploaded. Only `walk.txt` runs there, as natively: `chunk_pool.txt` would
    take far longer on SwiftShader than on lavapipe. So CI checks both builds
    with `walk.txt` alone, which starts play and walks forward, drawing from
    the mesh pool (block-world's default) at the starting view distance.
    Drawing each chunk on its own (`I`), and a larger view distance, are only
    checked by a session's run of `chunk_pool.txt`.
  - The Pages workflow builds both demos on each push to `main`, so one that
    no longer builds for the web is found there too.
- **Left for the owner, by hand** (sessions and CI have neither a GPU nor
  Windows' browsers):
  - Both demos on Pages and as an artifact, in Chrome on a real GPU: that they
    load, draw as in CI's frames, and how fast.
  - Block-world's mouse look in a page: pointer lock with the right button,
    and the cursor after it.
  - Block-world on Windows after CL1 (its shaders built in) and CL3a (its
    backend chosen per platform), as CLAUDE.md always leaves to the owner.

### To confirm

Checked in this plan's experiments, on Linux in a cloud session:
- Block-world builds with clang, natively in Release, with no errors or
  warnings, and draws on lavapipe with both scripts passing (times above).
  (CL1, CL2)
- On a GitHub runner (CL2's first CI run), block-world builds in 8.1 minutes,
  `walk.txt` passes in 70 s (42 s in a cloud session), and `chunk_pool.txt`
  is still running at 900 s, with 4 of its 5 frames saved (447 to 465 s in a
  cloud session). With both scripts, the job took about 25 minutes, against
  about 15 for the slowest other job (`build-windows-release`). (CL2)
- Block-world compiles for the web in Release with only its backend swapped,
  and its pilot steps pass in headless Chromium with a non-drawing backend:
  so nothing but the backend and its assets stand in its way. (CL3b)
- The sizes above. (CL3b, CL5)
- With the canvas's CSS size set to the window, SDL's canvas followed the
  viewport (1000x600, 1400x800, 640x480), with no errors; without it, it kept
  the program's 1280x720. (CL4)
- Game Bits' copy of ImGui has no `ImGui_ImplSDL2_InitForOther()`. (CL3b)
- Block-world draws with the WebGPU backend in headless Chromium, on
  SwiftShader. Its frames match lavapipe's in world, textures, camera, and
  GUI: 12% of the pixels differ by less than 16 of 255 (texture filtering),
  and a few thousand by more, along the blocks' multisampled edges, the
  glyphs' edges, and the timing text. `walk.txt` takes 66 to 106 s, and
  `chunk_pool.txt` 1,492 s (about 25 minutes, three times lavapipe's; 1,908 s
  beside a native run). The page packaged by `tools/package-artifact.sh`
  passes `walk.txt` too, with the same frames. With
  `CullMode::kFront` in place of the default, the two draw the same back
  faces. (CL3b)
- On GitHub runners (CL7's two CI runs), block-world builds for the web in
  3.7 and 6.2 minutes, and `walk.txt` passes as a page in 67 and 112 s as
  built, and in 66 and 106 s packaged with `tools/package-artifact.sh` (126 s
  each in a cloud session). The job took 6.7 and 10.7 minutes. Each page run may take 240 s (`--timeout-secs`),
  and the job 30 minutes. The same commands in a cloud session save frames
  that draw the world and GUI as CL3b's do, with the title and start frames
  the same byte for byte as built and packaged (the walked frame differs in
  its timing text). The CI run's frames weren't compared: a cloud session
  can't download a run's artifacts. (CL7)

Not checked:
- A `resize` step with the canvas sized by CSS (CL4 keeps tools on
  `canvas=fixed`, so none needs it).

Found with one private test artifact of `templates/sdl` (Release, without
threads, with its packed `welcome.txt`), published with the owner's go-ahead
as [this artifact](https://claude.ai/artifact/5Jh8d7k6NVKaXAeseDpWE2) from
`tools/package-artifact.sh`'s folder (CL5), and read back with the tool:
- The tool refused the first publish for the `.data` as
  `application/octet-stream`, and took it as `application/wasm`, which the
  script now prints. The `.js` (`text/javascript`, 163,452 bytes) and
  `.wasm` (`application/wasm`, 1,332,417 bytes) were taken as given.
- The page is published as `index.html`, with the other three files beside
  it at their own names, so the page's relative `sdl_template.js` (and the
  `.wasm` and `.data` it fetches relative to it and to the page) resolve to
  them.
- The page is wrapped: the tool puts its own `<!doctype html>`, `<html>`,
  `<head>` (charset and viewport `<meta>`, and a `<style>` with a white
  14px body and `[hidden]{display:none!important}`) and `<body>` around the
  whole of the shell, which is kept byte for byte inside that `<body>`, its
  own `<!doctype>`, `<html>`, `<head>`, `<title>`, and `<style>` included.
  The `<template>` holding Emscripten's script tag is kept. The shell's
  `<title>` names the artifact ("Game Bits"), not the publish's title.
- As the page is `index.html`, the shell's name for the program, taken from
  the page's file name, was "index": its title became "Index" and `argv[0]`
  `index`. CL5 takes the name from Emscripten's script tag in the
  `<template>` (`sdl_template.js`) instead. The template's page, at its own
  name and as a copy named `index.html` beside its files, in Debug and
  Release, has the title "SDL Template" and `argv[0]` `sdl_template` both
  ways, and passes `tools/run-program.sh`'s script, failing script, and
  `--press-keys` runs. (The published test artifact still has the shell from
  before the fix.)
- Checked by the owner, who opened the artifact (its first publish, before
  the shell's name fix) in Chrome on Windows: it runs in the artifact's
  frame. Its console showed the packed welcome text (so JSPI, and the `.wasm`
  and `.data` fetches, work there), "Window size: 1920x866", then
  "1365x866" after they resized the browser (the canvas follows the frame),
  "Mouse button 1 down at 751,436", and "Key down" for A, S, and D after a
  click (the keyboard reaches the canvas once it has been clicked). Every log
  line shows as an error in the console, as stderr goes to `console.error`,
  which the backlog's *A page's log lines by severity* covers.

Block-world (CL3b) is published as one private
[artifact](https://claude.ai/artifact/KMD6bwiyJpMNFEEgF3RTYK), not shared or
pinned, with the owner's go-ahead, from the orchestrator's session (the CL3b
session's permission check refused the publish, as the go-ahead reached it
only through the orchestrator):
- Built from CL3b's branch (062bdce), Release, without threads, and packaged
  by `tools/package-artifact.sh`: `block_world.html` 3,088 bytes
  (`text/html`), `.js` 211,952 (`text/javascript`), `.wasm` 2,173,253 and
  `.data` 340,892 (both `application/wasm`). The tool took all four on the
  first call, with no warnings. The packaged page passed `walk.txt` from the
  package's folder first.
- The packaged copy's static `<title>`, "Game Bits", was made "Block World"
  by hand, as the page's own `<title>` names the artifact.
- Checked by the owner, who opened it on a real GPU: it runs at 60 frames a
  second, with no issues, on a low-end machine.
- Found by the owner, trying mouse look (Chrome on Windows): holding the
  right button locks the pointer, but Escape doesn't end the look cleanly.
  The first Escape snaps the view back to where it was when the button was
  pressed, while the cursor stays hidden and moving the mouse still turns
  the view; another Escape does nothing until the button is released and
  pressed again. CL3c fixes it.

Checked on the published site, https://jpursey.github.io/game-bits/, after
CL6a's first deploy (Pages run
[46165633368](https://github.com/jpursey/game-bits/actions/runs/46165633368),
for 876a623), from a cloud session with `jpursey.github.io` allowed, in
headless Chromium 158 at 390x800:
- Every file is served with HTTP/2 and `cache-control: max-age=600`. The
  `.wasm` is `application/wasm`, gzipped (509,969 bytes on the wire for
  1,332,417), so the browser compiles it as it streams. The `.js` is
  `application/javascript`, gzipped (41,677 for 163,452), and the pages are
  `text/html`, gzipped. The `.data` is `application/octet-stream`, not
  compressed (65 bytes), and loads with a 200.
- The index has its title, "Game Bits in a browser", with no sideways
  scroll. Its link opens `sdl-template/sdl_template.html`, titled "SDL
  Template". The page logged its packed welcome text and "Window size:
  390x800" (the canvas follows the viewport). After a click in the
  window, it logged "Mouse button 1 down at 100,100" and "Key down: A"
  for real key presses, and Escape ended it with exit code 0.
- `tools/run-program.sh` can't run a published page: `tools/run-page.js`
  serves the page from a local folder. A short Playwright script did the
  same steps.

Checked on the published site after CL6b's first deploy (Pages run
[46180980217](https://github.com/jpursey/game-bits/actions/runs/46180980217),
for ff0dca0), from a cloud session, in headless Chromium 158 on SwiftShader
under `xvfb-run`, at 1280x720:
- The demos are at
  https://jpursey.github.io/game-bits/block-world/block_world.html and
  https://jpursey.github.io/game-bits/render-check/render_check.html.
- Every file is served with HTTP/2, a 200, and `cache-control: max-age=600`,
  and every one is gzipped, the `.data` too:

  | File | Media type | On the wire | Unpacked |
  |---|---|---|---|
  | `render_check.wasm` | `application/wasm` | 797,367 | 2,054,623 |
  | `render_check.js` | `application/javascript` | 51,086 | 207,241 |
  | `block_world.wasm` | `application/wasm` | 845,262 | 2,169,483 |
  | `block_world.js` | `application/javascript` | 52,441 | 211,799 |
  | `block_world.data` | `application/octet-stream` | 243,522 | 340,892 |
  | each page (`.html`) | `text/html` | about 1,750 | |

  So a visitor downloads about 0.85 MB for render-check and 1.1 MB for
  block-world. The SDL template's `.data` (65 bytes) was sent uncompressed,
  presumably as too small to be worth it.
- The index has no sideways scroll at 390 px, and its three links open
  pages titled "Block World", "Render Check", and "Sdl Template", each
  titled so before its script runs.
- render-check draws its panel and every section beside it, as in CI's
  frames. Ticking "Recreate every instance each frame" starts that check:
  after about 30 frames, "Created: 9216", "Failed: 0", and the grid's
  colors shifted.
- block-world draws its title screen. A key starts play: the world drawn
  from the mesh pool (one draw call, about 1,270 chunks), its windows, and
  the block bar. Holding W for four seconds walks forward (the camera's
  position moves from 10 to 82 along its second axis).
- Neither page logged an error or a page error. On SwiftShader, block-world
  ran at about 1.5 frames a second; the owner's check in Chrome on a real
  GPU is what says how fast it is.

Settled by CL4, with `templates/sdl` (Debug) and scratch pages, in headless
Chromium 158:
- The title ("Sdl Template", "Big"), the loading message until `main()`, and
  Emscripten's "Downloading data... (15500000/15500000)" for a 15.5 MB
  package served a second and a half late; served from the local disk, it
  arrived in one chunk, so only the final count showed.
- The canvas, and `SDL_GetWindowSize()`, followed the viewport (1000x600,
  then 1400x800), and with `canvas=fixed` kept the program's 1280x720.
- The canvas had the focus at `main()` and after a click, and a right click's
  `contextmenu` was stopped.
- An exit with code 2 (a bad flag) showed "Sdl Template stopped with exit
  code 2." and the flag's error from stderr; an exit with code 1 showed its
  heading; an exit with code 0 showed nothing.
- With `WebAssembly.Suspending` removed, the JSPI message showed, and the
  program's script never ran. Leaving the script tag in place and giving
  Emscripten an `instantiateWasm` that never finishes doesn't work: a Debug
  build's script asserts JSPI as it loads, and aborts.
- `tools/run-program.sh` on pages, as before: a script's steps (with the
  window 1280x720 and a `resize` to 640x360), a failing step (exit 1), an
  abort (134), a timeout, `--press-keys Escape` (exit 0), a missing `.data`
  (134, at once), packed files, `gbFiles`, and a file written to
  `/pilot/out` coming back.


## CLs

CL1 and CL2 can start now, in order. CL4 can start once *Files on the web*'s
CL1 has merged, and runs beside the rest. CL3a can be done at any time; CL3b
waits for it and *WebGPU render backend*'s CL8b. CL5 was built after CL4, with
the pages there were, and packaging the demos is in CL3b's Verify. CL6a was
built after CL5, with the page there is, and CL6b and CL7 wait for CL3b and
*WebGPU render backend*'s CL9.

### CL1 [x] examples: block-world's shaders compiled by the build

Depends on: nothing.

- `examples/block-world/shaders/`: `block.vert`, `block.frag`, and
  `block_pool.vert`, moved from `assets/shaders/`.
- `examples/block-world/CMakeLists.txt`: `gb_embed_shader()` for each, as in
  [Block-world's shaders](#block-worlds-shaders).
- `world_resources.cc`: shader code from the embedded data.
- README.md's "Running the BlockWorld example": no shader step.
- `docs/backlog.md`: *ImGui shaders compiled by the build* no longer depends
  on *Web demos* (its block-world half is done).
- A change to block-world on Windows: the same shaders, built in.

**Verify**
- Standard checks don't build block-world; it is built on Linux as in
  [Block-world on Linux](#block-world-on-linux).
- Linux: before this CL, with the `.spv` files compiled by hand, and after,
  from a checkout with none, `walk.txt` and `chunk_pool.txt` pass and save
  frames that are byte for byte the same, apart from the timing text (FPS
  and CPU per frame), which a second run of the same build shows varies on
  its own.
- A `workflow_dispatch` run passes, with `build-block-world` building it on
  Windows.

### CL2 [x] CI: block-world on Linux

Depends on: CL1.

- `cmake.yml`: `build-block-world-linux`, as in [Checks](#checks), running
  `walk.txt` only and uploading `block-world-frames`.
- CLAUDE.md and README.md: block-world builds and runs on Linux, and how; the
  Cloud sessions job list, and why CI leaves `chunk_pool.txt` out.
- `docs/backlog.md`: *Block-world on Linux* comes out (this is it), and *A
  lighter chunk pool script* goes in.

**Verify**
- A `workflow_dispatch` run passes, with the new job's artifact holding
  `walk.txt`'s frames, which match a cloud session's run of it, and the job
  no slower than the Windows jobs.

### CL3a [x] examples: block-world chooses its backend

Depends on: nothing.

- `BlockWorldBackend` (`block_world_backend.h`) and
  `vulkan_block_world_backend.cc`, as in
  [Block-world in a page](#block-world-in-a-page); `block_world.cc` and
  `block_world.h` lose their Vulkan names (and the unused `render_backend_`).
- block-world's `CMakeLists.txt` picks the backend's file and libraries with
  `if (EMSCRIPTEN)`, failing to configure for the web until CL3b adds its
  file.
- A change to block-world on Windows: its backend is created through
  `BlockWorldBackend`, as before.

**Verify**
- Standard checks. Linux: both scripts pass, with frames byte for byte as
  before, apart from the timing text. Windows: `build-block-world` in a
  `workflow_dispatch` run.

### CL3b [x] examples: block-world in the browser

Depends on: CL1, CL3a, *WebGPU render backend* CL7, *Files on the web* CL1.

- `webgpu_block_world_backend.cc`, as in
  [Block-world in a page](#block-world-in-a-page), and block-world's
  `CMakeLists.txt` picking it and `gb_render_webgpu` in a web build.
- `gb_pack_assets()` for its fonts and textures.
- README.md: building block-world for the web.
- Two fixes its frames found, as the first thing drawn with face culling and
  with an interpolated texture array layer:
  - `WebGpuRenderPipeline`'s front faces are counter-clockwise, as Vulkan's.
    Block-world's frames check culling until the backlog's *render-check
    checks face culling*.
  - `block.frag` rounds its layer, which a web build truncates (the backlog's
    *Texture array layers rounded on the web*).

**Verify**
- Standard checks.
- Web: block-world builds in Release; `walk.txt` passes with
  `tools/run-program.sh`, and its frames match the Linux frames (the same
  world, GUI, and camera, differing in multisampled edges and timing text).
  `chunk_pool.txt` passes too, run once with a long timeout, and its time is
  recorded.
- Sizes of the Release `.wasm` and `.data`, against [Sizes](#sizes).
- `tools/package-artifact.sh` (CL5) packages block-world from its Release
  web build, and the packaged page passes `walk.txt` run from the package's
  folder. (render-check's page is packaged in *WebGPU render backend*'s CL8b.)
- With the owner's go-ahead (asked through the orchestrator), the session
  publishes block-world as a private artifact, and reports what the Artifact
  tool took (see [Claude artifacts](#claude-artifacts)). The owner opens it
  and plays it.

### CL3c [x] build: pointer lock ends cleanly in a page

Depends on: CL3b.

The owner found that Escape didn't end block-world's mouse look in its
artifact (see [Claude artifacts](#claude-artifacts)). The browser ends pointer
lock itself on Escape, but SDL stays in relative mode, takes the next mouse
move (from where the cursor was when the lock began) as a jump back, keeps
the cursor hidden, and turns the view with each move after. SDL has no hint
or event for it.
- `CMake/GameBitsShell.html` keeps the mouse buttons pressed on the canvas.
  When the browser ends a pointer lock the page held (not when the program
  ends it, which goes through `document.exitPointerLock()`, which the shell
  wraps), it releases each one still held, with a `mouseup` at its press, and
  focuses the canvas. A program in relative
  mode while a button is held (block-world's look) leaves it as on a real
  release, which SDL then ignores as a repeat.
- README.md's "Programs in a browser": what Escape does to pointer lock, and
  what a program in relative mode without a held button gets.

**Verify**
- Standard checks.
- A Playwright script drives block-world's page in Chromium (headed, under
  `xvfb-run`, as headless doesn't composite the canvas into its
  screenshots): play, hold the right button and move (the pointer locks),
  end the lock as Escape does (the native `exitPointerLock()`, past the
  shell's wrapper), move from
  where the press was, then W, then a new look. Before: the view jumps back
  to where the look began, moves still turn it, and the cursor stays hidden.
  After: the view stays where the look left it, moves don't turn it, the
  cursor shows, W walks without a click, and the next press locks and looks
  again. A look the program ends (by releasing the right button, with the
  left one still held) releases nothing more.
- Checked by the owner in block-world's artifact, republished from CL3c's
  branch (at 6a6396b, before the shell stopped releasing buttons when the
  program ends the lock), in Chrome on Windows: Escape ends the look with no
  snap, W walks after it, and claude.ai's top bar no longer takes the focus on
  Escape while the cursor is hidden.

### CL4 [x] build: the page for a visitor

Depends on: *Files on the web* CL1.

- `CMake/GameBitsShell.html`, as in [The page](#the-page), with its comment.
- `tools/run-page.js`: `canvas=fixed` in every page's address, and
  `--press-keys` counts its second from `main()` (the shell's `gbStarted`).
- CLAUDE.md's Web section: what a page shows a visitor, and `canvas=fixed`.
- Web only: nothing changes on Windows or Linux.

**Verify**
- Web: `templates/sdl`'s CI run and render-check's scripts pass as before.
- A scratch page with packed assets, opened with a Playwright snippet: the
  title, the loading message with its progress while `.data` downloads, then
  none; the canvas follows the viewport as it is resized; with
  `canvas=fixed`, it keeps the program's size; an exit with code 1 shows the
  last lines of stderr; a right click opens no menu.
- The JSPI message, with the page's script replaced by one where
  `WebAssembly.Suspending` is undefined.

### CL5 [x] tools: Claude artifacts

Depends on: CL4. Packaging and publishing the demos themselves are in CL3b's
Verify, as they need its builds.

- `tools/package-artifact.sh`, as in [Claude artifacts](#claude-artifacts).
- `CMake/GameBitsShell.html`: the program's name, for the title and
  `argv[0]`, comes from its script (`<name>.js`), not the page's file name,
  which an artifact makes `index.html`.
- CI: `build-web-template` also builds `templates/sdl` for the web in
  Release, packages it, and runs the packaged page from its own folder with
  `--press-keys "A Escape"`, so a package holds everything its page needs.
- CLAUDE.md's Web section: packaging and publishing an artifact.

**Verify**
- `templates/sdl`'s Release page packages: before it packed an asset (3,014
  byte page, 159,662 byte `.js`, 1,317,764 byte `.wasm`, no `.data`), and
  since *Files on the web* CL2 (163,452 byte `.js`, 1,332,417 byte `.wasm`,
  and its 65 byte `.data`). The packaged page passes a script with a key, a
  click, and a resize, and `--press-keys "A Escape"`, run from the package's
  folder, and logs the text of its packed `welcome.txt`. Its Debug page
  fails, naming its 36 MB `.wasm`.
- It refuses to package into the page's own folder, and prints a `files` map
  that is valid JSON for a folder whose name has quotes.
- A scratch page with packed assets packages with its `.data`, in Debug and
  in Release, and runs from the package. A `.data` left beside a page whose
  `.js` doesn't load it isn't packaged; a missing one that it loads fails.
- It fails, naming the file, on a 15,500,000 byte `.data`, and on a build
  with threads, in Debug and Release.
- A packaged page put inside another page's `<body>` (a guess at the
  Artifact tool's document skeleton) still runs and sets its title.
- With the owner's go-ahead, one private test artifact of `templates/sdl`
  was published from the package, and read back: what the tool took, and how
  it changed the page, are in [To confirm](#to-confirm). Whether it runs
  there is the owner's to check by opening it.

### CL6a [x] CI: GitHub Pages, with the page there is

Depends on: CL4, CL5. The owner turns Pages on first (see
[GitHub Pages](#github-pages)), which they have.

- `.github/workflows/pages.yml`, as in [GitHub Pages](#github-pages), but
  building what exists: `templates/sdl` for the web in Release without
  threads, as its own project, into the site as `sdl-template/`. No Vulkan
  SDK or `naga` yet.
- Two jobs: `build` makes the site folder and uploads it, on any trigger;
  `deploy` publishes it, only on `main`, as the `github-pages` environment
  takes only the default branch.
- `examples/web-demos/index.html`: the site's index, listing the template's
  page for what it is, what a browser needs, and that the demos are coming.
- CLAUDE.md's CI paragraph: the Pages workflow.

**Verify**
- A run of the Pages workflow on the PR's branch: `build` passes and `deploy`
  is skipped, and the uploaded site's files are as listed. GitHub dispatches
  only a workflow already on the default branch, so this was run
  [46162452374](https://github.com/jpursey/game-bits/actions/runs/46162452374),
  started by a temporary push trigger for the branch, since removed. The
  artifact's storage host is blocked in a cloud session, so its contents
  were checked from the job's file listing and a local build of the same
  folder.
- The site folder, built locally, served by a plain static server under a
  path (as Pages serves a project site): `index.html` and the template's
  page open in headless Chromium, the page passes `tools/run-program.sh`'s
  runs from the site's layout, and its packed text is logged.
- After merge, the push to `main` publishes the site; a session opens it
  with Playwright where the network allows, and reports how the `.wasm` and
  `.data` are served.

### CL6b [x] CI: the demos on GitHub Pages

Depends on: CL3b, CL6a, *WebGPU render backend* CL8b and CL9
(which bring `naga` to CI).

- `.github/workflows/pages.yml` builds render-check and block-world too,
  with the Vulkan SDK and `naga` at the CMake workflow's versions, and
  gathers them into `render-check/` and `block-world/`.
- The index lists the two demos, with block-world's controls (checked
  against `play_state.cc` and `title_state.cc`), then the SDL template under
  "Start your own", and what a browser needs, as in
  [GitHub Pages](#github-pages).
- README.md's "Try it in a browser", near the top.
- Each page is built with the program's name in words as its static
  `<title>` ("block_world" is "Block World"), rather than the shell's "Game
  Bits": `gb_set_web_page_properties` configures a copy of the shell for each
  page, with the rule the shell's script uses at run time. A Claude artifact
  is named by the page's `<title>` as published, and a browser shows it
  before the script runs.

**Verify**
- The site folder, built locally as the workflow builds it, served under
  `/game-bits/`: the index, each demo, and the template open in headless
  Chromium (under `xvfb-run`, as `tools/run-program.sh` runs it), and each
  demo draws its first frames with no errors. render-check's `scene.txt` and
  block-world's `walk.txt` pass from the site's folders with
  `tools/run-program.sh`.
- Each page built in the tree (render-check, block-world, and the SDL
  template) has its program's name as its static title, and still runs. An
  edit to the shell configures again and relinks the page.
- Both web builds of the tree, without threads and with them, and their
  tests.
- A `workflow_dispatch` run of the Pages workflow on the PR's branch: `build`
  passes and `deploy` is skipped.
- After merge, the push to `main` publishes the site. A session opens the
  published `index.html` and both demos with Playwright in headless Chromium,
  checks that each draws its first frames with no errors, and records what is
  served and how big.

### CL7 [x] CI: block-world in a headless browser

Depends on: CL3b, *WebGPU render backend* CL9.

- `cmake.yml`: `build-block-world-web`, as in [Checks](#checks), uploading
  `block-world-web-frames`. It runs `walk.txt` only, as CL2's native job
  does; CL2 found `chunk_pool.txt` too slow for a runner even on lavapipe,
  so it stays out of this job too.
  It runs `walk.txt` as built, then packaged with `tools/package-artifact.sh`
  from the package's folder, as an artifact or a web site takes it.
- CLAUDE.md's Cloud sessions lists the job.

**Verify**
- A `workflow_dispatch` run passes, with the new job's frames matching
  CL3b's.
