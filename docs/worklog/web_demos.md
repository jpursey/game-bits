# Web demos

render-check and block-world run in a browser for anyone, with nothing to
build:
- **GitHub Pages:** a workflow builds both for the web in Release on each push
  to `main`, and publishes them at https://jpursey.github.io/game-bits/, with
  an index page listing them and the SDL template. README.md's "Try it in a
  browser" links to them.
- **Claude artifacts:** `tools/package-artifact.sh` gathers a page and the
  files beside it into a folder that a session publishes with the Artifact
  tool, to share by its link.

Every page is made for a visitor: a title, a message while its files load, the
canvas filling the browser window, and a plain message where the browser can't
run it or the program stops with an error. Both demos' pilot scripts run in
headless Chromium in CI.

To get there, block-world's shaders are compiled by the build, as
render-check's are, block-world builds and runs on Linux, natively (and in CI,
on lavapipe), and it picks its render backend per platform, as render-check
does. On Windows it draws as before. This is the last feature of [Web
support](../designs/web_support.md), whose Done is this feature's.

## Behavior

- **On the web:** `render_check.html` and `block_world.html` are pages like
  any other Game Bits page (*Programs in the browser*), drawn with
  `WebGpuBackend` (*WebGPU render backend*). `block_world.data` beside
  block-world's page holds the files it reads (*Files on the web*). Their
  pilot scripts run with `tools/run-program.sh`, and a visitor plays them by
  hand.
- **Block-world everywhere:**
  - Its shaders are built into it with `gb_embed_shader()`, so a fresh
    checkout builds and runs it with no other step, on every platform.
  - It builds with clang and runs on Linux, with Vulkan, and CI runs its
    `walk.txt` there on lavapipe.
- **The page around every program** (`CMake/GameBitsShell.html`, which
  *Programs in the browser* describes) is a page for a visitor:
  - Its title is the program's name in words (`block_world` is "Block
    World", `sdl_template` "Sdl Template"), both in the built page's
    `<title>` and set again by its script.
  - A message shows what is loading (Emscripten's status, such as a package's
    download progress) until `main()` starts.
  - The canvas fills the browser window, so a resizable SDL window is the
    window's size and follows it; one that isn't resizable is scaled to fit,
    keeping its shape. With `canvas=fixed` in the address, which
    `tools/run-page.js` always adds, the canvas keeps the size the program
    gives its window, so scripts' window sizes and `resize` steps are as on
    Linux.
  - Where the browser lacks JSPI, a message names the browsers that have it
    (Chrome 137, Firefox 153, Safari 27, or later), and the program isn't
    loaded.
  - If the program exits with a code other than 0, aborts, or can't start
    (such as a `.data` that can't be fetched), the last 20 lines of its stderr
    are shown over the canvas. So a browser without WebGPU shows the error
    the backend logs, rather than a still canvas. A page that draws nothing
    (such as `templates/sdl`'s) needs no WebGPU.
  - The canvas takes the keyboard's focus when `main()` starts and when it is
    clicked, as an iframe (a Claude artifact) needs, and right-clicking it
    opens no menu, as block-world looks around with the right button.
  - When the browser ends pointer lock itself (on Escape), each mouse button
    still held on the canvas is released, so block-world's look ends cleanly.
- **Mouse look in a page:** holding the right button in block-world turns the
  camera, in SDL's relative mouse mode, which locks the pointer:
  - A page can lock the pointer only at an input event after it is asked, so
    the lock comes with the first move after the press, not the press.
  - `SDL_WarpMouseGlobal()`, which puts the cursor back where the look began,
    does nothing in a page. The cursor shows again where it was, as the
    browser doesn't move it while locked.
  - Escape ends the look as releasing the button does, with the view left
    where the look left it and the keyboard still on the canvas.
    Block-world doesn't quit on Escape, so nothing else happens.
- **Claude artifacts:** `tools/package-artifact.sh <dir>/<name>.html
  <out-dir>` copies a page and the files it loads, checks that they fit an
  artifact and that the page has no threads, and prints the Artifact tool call
  that publishes them. It publishes nothing: whether a page is published, and
  shared, is the owner's call each time.

## Structure

### Block-world's shaders

`block.vert`, `block.frag`, and `block_pool.vert` are in
`examples/block-world/shaders/`, beside the code that uses them, and its
`CMakeLists.txt` embeds each with `gb_embed_shader()` (`kBlockVertexShader`,
`kBlockFragmentShader`, `kBlockPoolVertexShader`).
`WorldResources::InitGraphics()` passes their bytes to `CreateShaderCode()`.
They hold SPIR-V natively, and WGSL in a web build. Building block-world needs
`glslc`, as render-check does, which the Vulkan SDK has; `gb_embed_shader()`
compiles with `-Werror`, under which these compile.

`assets/shaders/` keeps only gb_imgui's two shaders and `build-shaders.bat`,
which only they need (the backlog's *ImGui shaders compiled by the build*).

`gb_embed_shader()`'s commands have depfiles, from `glslc`, with absolute
paths, which Ninja matches against its own paths only under CMake's policy
CMP0116 (CMake 3.20 and later). `GameBitsTargetCommands.cmake` sets it before
defining the function, as a function keeps the policies in effect where it is
defined. Without it, every shader is compiled again in every build.

`block.frag` samples its texture array with `roundEven()` of its layer, which
is interpolated from the vertices and can land just under a whole number. A
web build's WGSL truncates a float layer where Vulkan rounds it, so without
it, faces drew with the block below's texture on the web. It draws the same on
Vulkan. `gb_embed_shader()`'s comment and CLAUDE.md give the rule for every
shader, until the backlog's *Texture array layers rounded on the web* makes
the conversion round.

### Block-world's backend

`BlockWorldBackend` (`block_world_backend.h`) creates block-world's render
backend, as render-check's `RenderCheckBackend` does. It is all static, as
block-world needs nothing of a backend once it is made:
- `GetWindowFlags()`: the flags `SDL_CreateWindow()` needs:
  `SDL_WINDOW_VULKAN` for Vulkan, none for WebGPU.
- `Create(context)`: the backend, drawing into the context's `SDL_Window`.
  Vulkan's makes an `SdlVulkanWindow`, which takes the window's SDL events
  from the context's message system.
- `InitImGui(window)`: ImGui's SDL support for the backend. Game Bits' copy of
  ImGui has no `ImGui_ImplSDL2_InitForOther()`, so the WebGPU file calls
  `ImGui_ImplSDL2_InitForOpenGL(window, nullptr)`, which sets up the same
  thing (`InitForVulkan()` asserts that SDL has Vulkan, which a web build
  doesn't).

`vulkan_block_world_backend.cc` and `webgpu_block_world_backend.cc` implement
it, and block-world's `CMakeLists.txt` picks one with `if (EMSCRIPTEN)`, with
`gb_render_vulkan` and `gb_render_vulkan_sdl`, or `gb_render_webgpu`. The rest
of block-world names no backend. The backlog's *A render backend for an SDL
window* would give programs this once.

### Block-world in a page

Block-world needed nothing else to run in a page without threads:
- It uses no `gb_job` or threads: its messages go through a
  `PollingMessageDispatcher`, and it builds its chunks on the main thread.
- Its loop is `Game`'s, which waits for the browser's next frame in a page.
- It finds its `assets` folder by name from its current folder, `/` in a page,
  and writes ImGui's layout to `game:/block-world-ui.ini`, which is in memory
  there.

`gb_pack_assets(block_world "${GB_DIR}/assets" ...)` packs the files it reads
(three fonts and `textures/block.png`) and the fonts' licenses: 340,892 bytes,
where the whole `fonts` and `textures` folders, mostly font weights it doesn't
use, would be 2,665,844.

It draws with everything the WebGPU backend has to have: a texture array (its
blocks), a storage buffer read in a vertex shader (chunk positions), a mesh
pool drawn with indirect draws, depth, face culling, and ImGui. It was the
first program drawn with face culling, and showed that the backend culled
front faces; `WebGpuRenderPipeline`'s front faces are now counter-clockwise,
as Vulkan's are. Until the backlog's *render-check checks face culling*,
block-world's frames are what check culling on the web.

Its frames on SwiftShader match lavapipe's in world, textures, camera, and
GUI: about 12% of pixels differ by less than 16 of 255 (texture filtering),
and a few thousand by more, along the blocks' multisampled edges, the glyphs'
edges, and the timing text. With `CullMode::kFront` in place of the default,
the two draw the same back faces too.

### The page for a visitor

This feature made the shell *Programs in the browser* built into a page for a
visitor, rather than for tools alone. Each part is for every page, and only
the web:
- **Title:** `gb_set_web_page_properties()` configures a copy of the shell for
  each page (`<name>_shell.html` in its build folder) with `@GB_PAGE_TITLE@`
  in `<title>` set to the target's name in words, so a browser shows it, and a
  Claude artifact is named by it, before the script runs. The shell's script
  sets `document.title` again by the same rule from the name of its
  `<name>.js`. An edit to the shell configures again and relinks the page.
- **The program's name** (`thisProgram`, `main()`'s `argv[0]`) is also taken
  from its script, `<name>.js` in the `<template>` below, not the page's file
  name, which a Claude artifact makes `index.html`.
- **Loading:** `#gb-message` shows Emscripten's `Module.setStatus()` text, and
  is hidden at `onRuntimeInitialized`, just before `main()`. A `preRun` step
  would be too early, as a package's own step returns before its download
  ends.
- **Canvas size:** CSS sizes the canvas to the window (`100vw` by `100dvh`,
  `object-fit: contain`), which SDL's driver follows for a resizable window:
  the canvas's pixels, `SDL_GetWindowSize()`, and SDL's resize events follow
  the browser window. `canvas=fixed` adds the `gb-fixed` class, under which
  the canvas has no CSS size.
- **JSPI:** Emscripten's script tag (`{{{ SCRIPT }}}`) is in a `<template>`,
  which the shell copies into the page only if `WebAssembly.Suspending` is
  there. Leaving the tag in place doesn't work, as a Debug build's script
  asserts JSPI as it loads, and aborts.
- **Errors:** the shell's `printErr` keeps stderr's last 20 lines (still
  writing each to the console), and `onExit` with a code other than 0,
  `onAbort`, or an unhandled rejection before `main()` (a failed fetch of the
  `.data`) shows them over the canvas.
- **Input:** the canvas is focused at `onRuntimeInitialized` and on each
  press, and its `contextmenu` event is stopped.
- **Pointer lock:** the browser ends pointer lock itself on Escape, and SDL
  isn't told: it stays in relative mode, takes the next move (from where the
  cursor was when the lock began) as a jump, keeps the cursor hidden, and
  turns the view with each move after. SDL has no hint or event for it. So
  the shell keeps the buttons pressed on the canvas, with where each was
  pressed, and when a lock the page held ends without the program ending it
  (the shell wraps `document.exitPointerLock()` to tell them apart), it sends
  each held button a `mouseup` at its press, and focuses the canvas. SDL takes
  that as the release, and ignores the real one later. A program in relative
  mode with no button held still gets moves from the cursor until its next
  click, which the backlog's *Relative mouse mode ends with pointer lock*
  covers.
- **`gbStarted`** is set as `main()` is about to start. `tools/run-page.js`
  waits for it before counting the second `--press-keys` waits, so a key
  isn't lost to a Debug program still making its window, as it sometimes was
  when the second was counted from the page's `load` event.

`gbFiles`, `gbExit`, and `Module.FS`, which tools use, are as *Programs in the
browser* made them. A tool that opens a page without `canvas=fixed` gets the
viewport's size rather than the program's; `run-page.js` is the only one, and
adds it in one place.

### Claude artifacts

An artifact is a page published with the Artifact tool: an HTML file, plus
files beside it in its `files` map, each published at the path the page
references. What the tool does to a Game Bits page:
- It publishes the page as `index.html`, with the other files beside it at
  their own names, so the page's relative `<name>.js`, and the `.wasm` and
  `.data` fetched relative to it and to the page, are found.
- It wraps the page in a document skeleton of its own (`<!doctype html>`,
  `<html>`, a `<head>` with charset and viewport `<meta>`s and a `<style>`
  with a white 14px body and `[hidden]{display:none!important}`, and a
  `<body>`), with the whole shell kept byte for byte inside that `<body>`,
  its own `<head>`, `<title>`, `<style>`, and `<template>` included. A
  browser parses that leniently, and the page runs as it does on its own.
- The artifact is named by the page's `<title>` as published, which the build
  sets (see [The page for a visitor](#the-page-for-a-visitor)).
- It serves only the media types it lists, by extension (pages `.html`;
  scripts `.js`, `.mjs`, `.wasm`; data such as `.json` and `.txt`; images,
  fonts, media, and `.pdf`), and refuses `application/octet-stream`. So the
  `.data` is published as `application/wasm`, which changes nothing in the
  page, as the package loader `fetch()`es it as bytes whatever its type.
- It takes at most 16 MB for the page and each text file, and 15 MB for each
  binary file. Only a Release build's `.wasm` fits (`templates/sdl`'s Debug
  one is 36 MB).
- An artifact isn't cross-origin isolated, so a build with threads can't run
  there.
- It is in an iframe, so the keyboard reaches it only after a click, which the
  shell's focus on a press supports. JSPI, WebGPU, and pointer lock work
  there.
- It reads the files from the session's working directory or scratchpad.
- The artifact is private until the owner shares it. A session publishes one
  only with the owner's go-ahead. A session's permission check may refuse a
  publish when that go-ahead reached it only through another session; the
  session the owner told can publish.

`tools/package-artifact.sh <dir>/<name>.html <out-dir>`:
- Copies `<name>.html`, `<name>.js`, `<name>.wasm`, and `<name>.data` into
  `<out-dir>`, replacing any copies there. The `.data` is included only if the
  page's `.js` names it (its package loader does), so one left beside a page
  by an older build isn't packaged, and one the `.js` names that is missing
  fails. It refuses to package into the page's own folder.
- Fails, naming the file, if the page or its `.js` is over 16,000,000 bytes,
  or its `.wasm` or `.data` over 15,000,000 (taking the tool's "MB" as
  millions, the smaller reading).
- Fails if the page was built with threads: a build with threads starts them
  as workers, so its `.js` has `new Worker` (in Debug and in Release's
  minified code), which one without them never has.
- Prints each file with its size and media type (`text/html`,
  `text/javascript`, and `application/wasm` for the `.wasm` and `.data`), and
  the `file_path` and `files` map to publish them with, as JSON that holds for
  any folder name.

Its name says what it does: "export" would read as converting the program,
and "publish" as doing the publishing, which the Artifact tool does. The Pages
workflow uses it too, to gather each page into the site.

### GitHub Pages

`.github/workflows/pages.yml` builds the site and publishes it:
- It runs on each push to `main` that changes more than docs, and by hand
  (`workflow_dispatch`, which GitHub offers only for a workflow already on the
  default branch). One run at a time for each branch: on `main`, a newer push
  waits for a run still deploying rather than cutting it off; on another
  branch, a newer run replaces the older.
- `build`, on Ubuntu, installs the Vulkan SDK (for `glslc` and `spirv-opt`),
  `naga`, and the Emscripten SDK, with the CMake workflow's actions, at the
  same versions as it (`VULKAN_SDK_VERSION`, `NAGA_VERSION`,
  `EMSDK_VERSION`). It builds render-check, block-world, and `templates/sdl`
  for the web in Release, without threads (which Pages can't serve, as it
  can't send cross-origin isolation headers), each as its own project, and
  gathers each page with `tools/package-artifact.sh`, whose limits fit every
  page. It uploads the folder with `actions/upload-pages-artifact`.
- `deploy` publishes it with `actions/deploy-pages`, with the `pages: write`
  and `id-token: write` permissions they need, only on `main`, as the
  `github-pages` environment takes only the default branch. So a run on
  another branch builds and uploads the site, as the `github-pages`
  artifact, without publishing it. `actions/configure-pages`, which only
  static site generators need, isn't used.
- The repository's Settings, Pages, "Build and deployment" is set to "GitHub
  Actions". The repository is public, so Pages needs no paid plan.

The site is a folder:
- `index.html`, from `examples/web-demos/index.html` (beside the demos, as an
  example of how they are found, not a program): each demo with what it is
  and how to play it (block-world's controls, from `title_state.cc` and
  `play_state.cc`), the SDL template under "Start your own", as the program a
  new project starts from and the one page that runs without WebGPU, and what
  a browser needs. It loads nothing but itself, and works at phone width and
  in dark mode.
- `render-check/` (`render_check.html`, `.js`, `.wasm`), `block-world/`
  (`block_world.html`, `.js`, `.wasm`, `.data`), and `sdl-template/` (the same
  four for `sdl_template`).

GitHub Pages serves every file with HTTP/2 and `cache-control: max-age=600`.
A `.wasm` is `application/wasm` and gzipped, so the browser compiles it as it
streams; a `.js` is `application/javascript`, and a page `text/html`, both
gzipped. A `.data` is `application/octet-stream`, gzipped once it is big
enough to be worth it (block-world's is, the template's 65 bytes aren't).
As published:

| File | On the wire | Unpacked |
|---|---|---|
| `render_check.wasm` | 797,367 | 2,054,623 |
| `render_check.js` | 51,086 | 207,241 |
| `block_world.wasm` | 845,262 | 2,169,483 |
| `block_world.js` | 52,441 | 211,799 |
| `block_world.data` | 243,522 | 340,892 |
| each page (`.html`) | about 1,750 | about 3,900 |

So a visitor downloads about 0.85 MB for render-check and 1.1 MB for
block-world. The WebGPU backend and Dawn's bindings add about 100 KB to
block-world's `.wasm`, against `gb_render`'s test backend.

A cloud session checks the published site with Playwright, once
`jpursey.github.io` is among its environment's allowed hosts (it is in the
`game-bits` environment). `tools/run-program.sh` can't run a published page,
as `tools/run-page.js` serves the page from a local folder.

### CI

- `build-block-world-linux` builds block-world natively on Ubuntu (Release,
  clang), runs `walk.txt` on lavapipe with a 240 s timeout, and uploads its
  frames as `block-world-frames`.
- `build-block-world-web` builds block-world for the web (Release, with the
  Vulkan SDK, `naga`, the Emscripten SDK, and Playwright), and runs `walk.txt`
  as a page in headless Chromium on SwiftShader, first as built, then
  packaged with `tools/package-artifact.sh` and run from the package's folder,
  as an artifact or a web site takes it. Each run may take 240 s, and the job
  30 minutes. Their frames are uploaded as `block-world-web-frames`.
- `build-web-template` (*Programs in the browser*) also builds
  `templates/sdl` for the web in Release, packages it, and runs the packaged
  page from its own folder with `--press-keys "A Escape"`, checking that it
  read its packed `welcome.txt`, so a package holds everything its page
  needs.
- The Pages workflow builds both demos on each push to `main`, so one that no
  longer builds for the web is found there too.

`walk.txt` starts play and walks forward, drawing from the mesh pool
(block-world's default) at the starting view distance. Neither job runs
`chunk_pool.txt`, which also draws each chunk on its own (`I`) and at the
farthest view distance: it takes a runner over 15 minutes on lavapipe, and
far longer on SwiftShader (the backlog's *A lighter chunk pool script*). A
session whose change could affect the mesh pool or the view distance runs it
by hand.

### Confirmed

- Block-world builds with clang, natively and for the web, with no errors or
  warnings under `-Werror`.
- In a cloud session, on lavapipe, `walk.txt` takes 33 to 42 s and
  `chunk_pool.txt` 447 to 465 s (647 frames, about 0.7 s and 440 ms of CPU a
  frame for about a million triangles). On a GitHub runner, block-world builds
  natively in about 8 minutes, `walk.txt` takes 70 s, and `chunk_pool.txt`
  over 900 s.
- As a page on SwiftShader, in a cloud session, `walk.txt` takes 66 to 126 s
  and `chunk_pool.txt` 1,492 s (about three times lavapipe's). On a runner,
  block-world builds for the web in 3.7 to 6.2 minutes, `walk.txt` takes 66 to
  112 s as built and packaged alike, and `build-block-world-web` takes 7 to 11
  minutes. A packaged page's title and start frames are the same byte for
  byte as the page's as built.
- With the canvas sized by CSS, SDL's canvas and `SDL_GetWindowSize()` follow
  the viewport (1000x600, 1400x800, 640x480); with `canvas=fixed` the window
  keeps the program's 1280x720.
- Emscripten's "Downloading data... (n/total)" shows while a large package
  downloads slowly; from a local disk it arrives in one piece, and only the
  final count shows.
- `templates/sdl` as a private artifact, opened by the owner in Chrome on
  Windows, reads its packed asset, its canvas follows the artifact's frame as
  the browser is resized, and the mouse and (after a click) the keyboard reach
  it.
- Block-world as a private artifact runs at 60 frames a second in Chrome on
  Windows, on a low-end machine. A real Escape ends its look cleanly: the view
  doesn't jump, the keyboard stays on the canvas (W walks after it), and
  claude.ai's own page doesn't take the focus.
- On the published site, in headless Chromium on SwiftShader: the index has no
  sideways scroll at 390 px, its links open pages titled "Block World",
  "Render Check", and "Sdl Template", render-check draws every section, and
  block-world starts play from a key, draws about 1,270 chunks from its mesh
  pool in one draw call, and walks with W, at about 1.5 frames a second.
  Neither page logs an error.

### Building blocks

- `tools/package-artifact.sh`, for publishing any Game Bits page as a Claude
  artifact, or gathering it for any static web site.
- `.github/workflows/pages.yml`, whose build and deploy jobs a project built
  on Game Bits could copy to publish its own pages.
- The shell's visitor-facing parts (title, loading and error messages, canvas
  sizing and `canvas=fixed`, the JSPI check, focus, and pointer lock's end),
  which every page gets from `gb_set_web_page_properties()`.
- `BlockWorldBackend`, the second program's copy of the backend choice
  `RenderCheckBackend` makes (see the backlog's *A render backend for an SDL
  window*).
- `roundEven()` on a texture array layer, for any shader whose layer may not
  be a whole number.
