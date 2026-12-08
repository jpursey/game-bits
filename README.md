# Game Bits

This is a collection of libraries used to make games... or really anything else.
This is an unapologetically opinionated "framework", which one day hopes to
grow up into a full featured Game Engine geared at hobbyist game programmers.

To jump right in and start building and using Game Bits, see the
[Getting started](#getting-started) section.

## Try it in a browser

Two of its examples run in a browser, at
https://jpursey.github.io/game-bits/:
- [Block World](https://jpursey.github.io/game-bits/block-world/block_world.html),
  a world of blocks to walk around in and build with.
- [RenderCheck](https://jpursey.github.io/game-bits/render-check/render_check.html),
  a panel of checks on the renderer.

They need a browser with WebGPU and JavaScript Promise Integration, such as
Chrome or Edge 137, Firefox 153 (on Windows and macOS), or Safari 27, or
later, and a keyboard and mouse. The site's page lists the controls, and
[Programs in a browser](#programs-in-a-browser) says how they are built.

# Overview

This is the personal game engine for myself (John Pursey), which I use on my own
games. I more than welcome feedback, bug reports, feature requests. pull
requests, and am happy to directly help those who want to use it for their own
projects. However, I make no guarantees about long term interface stability,
will prioritize feature requests for my own games first, and am liable to
nitpick quite a bit on pull requests if they don't conform to the style and
design of Game Bits overall.

Why is this open source then? Well for one, I am happy to share and if it is
useful or interesting to family and friends, that's great. If someone else out
there finds this at all useful or interesting, then even better!

## Design principles

Game Bits libraries are developed with the following high level design
principles:

*  *Modern C++:* At this point, C++ is the dominant language for most game
   engines (if not necessarily games). Using C++ hopefully makes it useful to
   many who may be interested in it for game development. However, the main
   reason C++ was chosen is it is my dominant programming language, and it is an
   outlet for me to explore interesting C++ and game engine design patterns.
   Game Bits is generally an early adopter of new C++ revisions once compiler
   support becomes widespread.

*  *Platform independent:* Game Bits is developed on Windows and also builds on
   Linux and for the web, and everything is built with cross-platform support
   in mind. All dependencies on libraries other than the standard C/C++
   library are relegated to platform specific implementations of a generic
   interface.

*  *Multithreaded:* Game Bits libraries are designed with explicit thread
   guarantees, and most are intended to be used in multithreaded contexts.
   "system" classes (those that manage resources for a specific module) are
   thread-safe after initial initialization, and classes/libraries which are
   intrinsically intended for broad use across threads treat thread-safety as
   a primary design consideration.

*  *Bug resistant:* Game Bits libraries are well tested (unit tests are near
   universal), and the APIs have well defined pre/post conditions and provide
   clear lifetime semantics which are supported by smart pointers and similar
   RAII classes.

*  *Fast enough:* Game Bits code is explicitly designed to be used for games,
   including games with high computing and resource demands. To that end, Game
   Bits code is not needlessly slow and algorithmic optimization is important.
   Systems where performance are critical to the design are further tuned and
   optimized (for instance, the JobSystem). However, performance is not the
   primary goal at the cost of being too tightly coupled, inflexible and/or
   error prone.

*  *Modular:* In a perfect world, every library would have no required
   dependencies on any other module, allowing people to only take the bits they
   want and replace or ignore the bits they don't. This was the original goal
   (hence Game *Bits*). However, in practice this results in an explosion of
   interfaces and abstractions which hurts both understandability and
   performance. Instead, library dependencies are managed in multiple tiers:
   Dependencies on lower level tier libraries are unrestricted, dependencies
   within a tier are minimized, and dependencies on higher level tiers are
   forbidden. Ultimately, this is a long-winded way to say it is a framework --
   but one where dependency management is a primary design consideration. See
   [Libraries](#libraries) for a break down of the libraries by tier.

*  *Google dependent:* While not really a "principle" per-se, Game Bits uses
   other Google open source libraries when they could be applied. In other
   words, if Google has an open source library for a domain useful to Game Bits,
   that will be preferred over other options. This is both to reduce cognitive
   load for myself (being a Google engineer as my day job), and to explore the
   libraries in a different context.

## Libraries

Game Bits libraries are divided in various tiers, with dependencies flowing from
the higher level tiers to the lower level tiers. Optional integrations between
tiers or with external libraries (like SDL or Vulkan) are implemented as
sub-libraries (organized as subdirectories).

*  *Tier 0:* These are foundational libraries that define universal utility
   classes, cross-cutting funtionality common to all code, third-party wrappers
   and OS-level platform abstraction.
   *  [`gb_base`](src/gb/base): Every other library depends on base (even in
      tier 0). It contains utility types and classes universal across Game Bits.
      It also includes fundamental interfaces (like `Allocator`) that are
      extended by other tier 0 libraries.
   *  [`gb_alloc`](src/gb/alloc): Custom allocator algorithms and
      implementations that can be used with any code using the `gb_base`
      allocator interface.
   *  [`gb_container`](src/gb/container): Additional game-oriented containers
      and container algorithms that go beyond basic STL-equivalent containers.
   *  [`gb_file`](src/gb/file): This is a file system abstraction that allows
      multiple custom backend implementations simultaneously without dependent
      code needing to know about it. Currently, a fully in-memory file system
      and local file system are supported. A custom IFF-style chunk file format
      is also provided.
   *  [`gb_thread`](src/gb/thread): Low level threading API providing additional
      functionality over the standard library (thread names, core pinning,
      fibers, etc.)
   *  [`gb_test`](src/gb/test): Test-only utilities to support unit testing and
      benchmarking code.
   *  [`gb_sdl`](src/gb/sdl): Extension library when using SDL.
   *  [`stb`](src/stb): Family of libraries that convert the header-only
      [STB](https://github.com/nothings/stb) libraries into actual libraries.
      Libraries are made on an as-needed basis. Currently, the following
      libraries are available: `stb_image`, `stb_image_resize` (from its own
      [repository](https://github.com/nothings/stb_image_resize)),
      `stb_image_write`, and `stb_perlin`.

*  *Tier 1:* These are lower level game components that can generally be taken
   individually. Dependencies between them are minimized, but not forbidden
   (`gb_config` is built on `gb_parse`).
   *  [`gb_cli`](src/gb/cli): This library defines a program's command line as
      constant data (its commands, flags, positional arguments, and their
      help), parses it into the values given for the command it names, and
      runs that command or writes its help. Paths given on the command line
      are validated and opened in a `gb_file` file system.
   *  [`gb_collide`](src/gb/collide): This library defines collision shapes and
      the intersection tests between them, implemented in terms of libccd.
   *  [`gb_config`](src/gb/config): This library defines a general purpose
      hierarchical configuration value type, along with a reader and writer for
      a text configuration format built on `gb_parse`.
   *  [`gb_game`](src/gb/game): This library defines the game "main" and a
      hierarchical game state machine system.
   *  [`gb_image`](src/gb/image): This library defines general purpose image
      loading and processing.
   *  [`gb_job`](src/gb/job): This library defines a generic "job" system for
      running tasks asynchronously.
   *  [`gb_message`](src/gb/message): This library defines a typed message
      system that supports both publish/subscribe style messages and direct
      endpoint-to-endpoint message passing. It also supports both top-down and
      bottom-up message handling for stack based endpoints (as in a UI system or
      hierarchical state machine). Only in-process messages are currently
      supported.
   *  [`gb_parse`](src/gb/parse): This library defines general purpose text
      parsing code for use with custom asset file syntax, game scripting languages,
      or similar use cases. It supports a general-purpose-but-opinionated
      lexer and source file / error reporting helpers.
   *  [`gb_pilot`](src/gb/pilot): This library defines the interface through
      which a program is driven frame by frame (as by a script), without a
      user: the input it gets each frame, the commands and conditions the
      program names, the GUI items it can press, and the frames it saves.
      `StepPilot` drives a program through a list of steps given to it in
      code, and there is a fake for testing code that takes part.
      *  [`gb_pilot_sdl`](src/gb/pilot/sdl): Library that gives an SDL
         program the pilot's input, as SDL events and keyboard state, and
         keeps the user's real keyboard and mouse from reaching it.
   *  [`gb_profile`](src/gb/profile): A profiler cheap enough to leave on all
      the time in a realtime program. It times scopes in the program and calls
      out to other systems (each charged only for its own time), and records
      counters and values describing the workload.
   *  [`gb_resource`](src/gb/resource): This library defines a generic resource
      system for referencing, retrieving, sharing, and managing the lifecycle
      and dependencies of typed resources. This also supports optional reading
      and writing of general purpose resource files as a chunk file. It supports
      embedding dependent resources in the same file (for instance, a "level"
      resource file could contain all dependent assets directly in the same
      file).

*  *Tier 2:* These are high level libraries that combine functionality across
   Game Bits to provide more complex services commonly needed across games.
   Dependencies within this tier are still minimized, but cross dependencies are
   allowed and so are more common.
   *  [`gb_render`](src/gb/render): Graphics API independent interface to
      support basic rendering, with resource system integration. It reads
      back the frames a pilot saves.
      *  [`gb_render_vulkan`](src/gb/render/vulkan): An implementation of the
         `gb_render` system in terms of Vulkan.
         *  [`gb_render_vulkan_sdl`](src/gb/render/vulkan/sdl): Library that
            implements `gb_render_vulkan` dependencies when using SDL.
      *  [`gb_render_webgpu`](src/gb/render/webgpu): An implementation of the
         `gb_render` system in terms of WebGPU, for a page in a browser. Only
         a web build has it.
      *  [`gb_render_testing`](src/gb/render): Test-only render backend and
         `RenderTest` fixture, for tests of `gb_render` and the libraries that
         draw with it.
   *  [`gb_imgui`](src/gb/imgui): Implementation of
      [Dear ImGui](https://github.com/ocornut/imgui/wiki) that is built in
      terms of the `gb_render` library. It supports context switching, texture
      resource support, font loading, and a rendering implementation.
      *  [`gb_imgui_sdl`](src/gb/imgui/sdl): Library that implements SDL
         integration with the `gb_imgui` implementation.
   *  [`gb_pilot_script`](src/gb/pilot/script): Reads pilot scripts, text
      files of one step per line, into the steps a `StepPilot` runs, and
      creates the pilot from a program's `gb_cli` command line, saving its
      frames as PNGs.

# Getting started

While Game Bits code is designed to be cross platform, it is mainly developed
and maintained on Windows with VS Code and clang-cl, building with CMake and the
Ninja generator. It also builds and passes its tests on Linux with clang, and
the RenderCheck and BlockWorld examples and the templates build and run there
too. On Linux, it also builds for the web with Emscripten, where its
tests and command line programs run under Node (see
[Building for the web](#building-for-the-web)). CMake 3.15 or later is
required, or 3.25 to use the presets in [CMakePresets.json](CMakePresets.json).
On Windows, programs using Game Bits require Windows 10 version 1903 or later,
and older versions are not supported.

Game Bits works only in UTF-8 (of which ASCII is a part): every `char` string
it takes or returns, including paths and command line arguments, is UTF-8.
Every executable that uses Game Bits must be defined with its CMake commands
(see [GameBitsTargetCommands.cmake](CMake/GameBitsTargetCommands.cmake)). On
Windows, they embed a manifest that makes the process's code page UTF-8, so
`main()`'s arguments are UTF-8. This requires Windows 10 version 1903 or later.
A DLL runs with its host program's code page instead, so beyond `main()`'s
arguments, Game Bits code doesn't rely on the code page, and converts to and
from UTF-16 when it calls Windows.

## Dependencies

Game Bits stores most of its library dependencies in the third_party directory.
All of these dependencies are referenced in via git submodules, and so must be
updated after cloning, or whenever the dependent libraries are updated.

``` 
git submodule update --init --recursive
```

Alternatively, you may maintain your own third party directory by defining the
GB_THIRD_PARTY_DIR in CMake projects that use Game Bits. The caveat being that
it must be a strict superset of what Game Bits requires. See the
`CMakeLists.txt` files in the [templates](templates) directory for more on
this.

### SDL

SDL is an optional dependency of Game Bits, provided as a platform abstraction
layer implementation. There are no direct dependencies on SDL from any Game
Bits library, except those that implement required platform abstraction
interfaces in terms of SDL as a convenience.

SDL 3 is a submodule in `third_party/SDL`, built from source as a static
library for windowing and input (its audio, its own renderer and GPU API, and
its camera, dialogs, and tray are left out), so programs need no SDL DLL beside
them. On Linux, it needs the system's windowing headers to open windows (see
[CLAUDE.md](CLAUDE.md) for the packages). CMake files that use Game Bits can
link to it directly with the `sdl3` library target. The file that defines
`main()` includes `SDL3/SDL_main.h`, which does what SDL needs before `main()`
(such as `WinMain` on Windows), and declares a plain
`int main(int argc, char* argv[])`.

SDL 3 returns `bool` (`true` on success) from most of the calls that returned
an `int` error code (0 on success) in SDL 2, so a check written for SDL 2,
such as `if (SDL_Init(SDL_INIT_VIDEO) != 0)`, still compiles, and fails on
success.

SDL 3 makes a program on Windows aware of each display's scale, so a window's
size and every coordinate are in the display's pixels: on a display scaled to
150%, a window is two thirds of the size it had with SDL 2, and sharp. To keep
its size, a program creates its window at its size times
`gb::GetWindowContentScale()` (`gb/sdl/sdl_window.h`), and scales ImGui with
`ImGuiInstance::SetContentScale()`, again on
`SDL_EVENT_WINDOW_DISPLAY_SCALE_CHANGED`. render-check, block-world, and
`templates/sdl` do so. In a pilot run they use a scale of 1.0, so a script's
sizes, mouse positions, and saved frames are the same on every display.

### Vulkan

If you are not using Game Bits for 3D graphics (specifically the render
library), Vulkan is not required. Otherwise, the
[Vulkan SDK](https://vulkan.lunarg.com/sdk/home) must be installed separately.
The renderer requests the Vulkan 1.2 API, and needs a device that supports it,
so any reasonably current driver will do. The SDK should be the version CI
builds with (`VULKAN_SDK_VERSION` in
[.github/workflows/cmake.yml](.github/workflows/cmake.yml)), or newer.

Game Bits finds the SDK through the `VULKAN_SDK` environment variable, and
leaves out its Vulkan libraries where it isn't set. On Windows, the SDK's
installer sets it (such as `VULKAN_SDK=C:\VulkanSDK\1.4.363.1`). On Linux,
[tools/install-vulkan-sdk.sh](tools/install-vulkan-sdk.sh) installs the parts
of the SDK Game Bits uses, and sourcing its `setup-env.sh` sets it, in each
shell (see [CLAUDE.md](CLAUDE.md)). Linux distributions package Vulkan too, but
older than Game Bits needs.

Vulkan may be linked to by depending on the `Vulkan` library target in CMake
files that use Game Bits and have Vulkan installed.

A program can compile its GLSL shaders in its build, and build them into
itself, with `gb_embed_shader` (see
[CMake/GameBitsTargetCommands.cmake](CMake/GameBitsTargetCommands.cmake)), as
RenderCheck and BlockWorld do. It compiles them with `glslc` from the Vulkan
SDK, which only a program that calls it needs.

### Emscripten

If you are not building for the web, Emscripten is not required. Otherwise, the
[Emscripten SDK](https://emscripten.org/docs/getting_started/downloads.html)
must be installed separately, on Linux (Emscripten also runs on Windows, but
only Linux is checked). The SDK should be the version CI builds and tests with
(`EMSDK_VERSION` in [.github/workflows/cmake.yml](.github/workflows/cmake.yml)),
as Emscripten's releases change what it compiles.

[tools/install-emsdk.sh](tools/install-emsdk.sh) installs it, with the Node it
runs programs and tests with (about 1.6 GB in all), and sourcing its
`emsdk_env.sh` sets up its environment, in each shell (see
[Building for the web](#building-for-the-web)). That puts `emcmake` on the PATH,
and sets `EMSDK_NODE` to the SDK's Node, which is also put on the PATH where
there is no `node` there already.

## Building

Game Bits can be built directly from its own CMakeLists.txt file, or more
commonly as part of another CMake driven application project. Either way, the
build uses CMake with the Ninja generator and, on Windows, LLVM's clang-cl with
MSVC's libraries (MSVC's own compiler is supported too). On Linux it uses clang
(see [CLAUDE.md](CLAUDE.md) for the commands), and for the web, Emscripten
(see [Building for the web](#building-for-the-web)).

If you have your own project (as is most likely), you can start from one of the
[templates](templates) sub-directories: copy it to a new location, and define
the `GB_DIR` environment variable to refer to the root `game-bits` folder. See
documentation in the template directories for more on configuring a dependent
project.

### Windows tools

On Windows, Game Bits is built with clang-cl from [LLVM](https://llvm.org),
which uses MSVC's C++ libraries and the Windows SDK. Those come from the Build
Tools for Visual Studio 2026, which have no IDE. Install:
- The Build Tools for Visual Studio 2026, with the "Desktop development with
  C++" workload (`Microsoft.VisualStudio.Workload.VCTools` and its recommended
  components, which include the Windows SDK).
- LLVM, with its `bin` directory on the PATH (`winget install LLVM.LLVM`). It
  must be a version MSVC's standard library accepts, which is clang 22 or later
  for the Build Tools 2026 (MSVC 14.52); an older one fails every compile with
  STL1000.
- CMake 3.25 or later, for [CMakePresets.json](CMakePresets.json), and Ninja.
- The Vulkan SDK (see [Vulkan](#vulkan)).
- clang-format 19.1.5, the version the source is formatted with, which is
  older than LLVM's (see [CLAUDE.md](CLAUDE.md)).

MSVC's own compiler (cl.exe) builds Game Bits too, as CI checks.

### Using VS Code

[CMakePresets.json](CMakePresets.json) defines the build configurations, for
VS Code's CMake Tools extension and the command line alike. Each builds in
`out/build/<preset>`, and only those for the machine's OS are listed:
- Windows: `x64-Debug` and `x64-Release` with clang-cl, and `msvc-Debug` and
  `msvc-Release` with MSVC's compiler. CMake Tools sets up the Build Tools'
  developer environment for these itself.
- Linux: `linux-clang-Debug` and `linux-clang-RelWithDebInfo` with clang.

The release configurations are `RelWithDebInfo` builds, which Game Bits builds
with Release's inlining. Every configuration writes the `compile_commands.json`
that clangd reads, in its build directory. The examples and templates have the
same presets. When making your own project from a template, change the copy as
desired for your project.

CMake Tools builds, runs, debugs, and tests from its CMake panel and the status
bar. [.vscode/settings.json](.vscode/settings.json) gives it three projects:
Game Bits itself, with its unit tests, RenderCheck, and BlockWorld. Choose which
one is active with the edit icon on Project Status's Folder entry, and configure
it with the icon on its Configure entry, choosing a preset the first time. The
Project Outline lists each project once it is configured. The unit tests run
from the Test entry, or from the Testing view once they are built (until then,
it fails to find their programs). A Debug build's programs find the debug CRT
in System32, where the Build Tools install it, so they run and debug from VS
Code as they are (see [CLAUDE.md](CLAUDE.md) for a machine without it there).

VS Code offers to install the extensions this needs, which
[.vscode/extensions.json](.vscode/extensions.json) lists by their IDs:
- CMake Tools (`ms-vscode.cmake-tools`).
- Microsoft's C/C++ (`ms-vscode.cpptools`), whose debuggers CMake Tools debugs
  with: cppvsdbg on Windows, and gdb on Linux. Where a debug configuration asks
  for one that isn't installed, VS Code's offer to install it searches the
  Marketplace by name, and can find others' extensions that use it instead.
- clangd (`llvm-vs-code-extensions.vscode-clangd`), for code completion and
  errors, from the `compile_commands.json` each preset writes. CMake Tools
  copies the active project's to the checkout's root, where clangd finds it, so
  clangd follows the project and preset chosen in the CMake panel. A file opened
  before its project was configured keeps flags clangd guessed for it, which can
  show errors the build doesn't have, until clangd restarts ("clangd: Restart
  language server"). C/C++'s own IntelliSense is turned off. clangd itself comes from LLVM, on Windows (see
  [Windows tools](#windows-tools)), and from Ubuntu's `clangd` package in the
  devcontainer.

### Building in a devcontainer

[.devcontainer](.devcontainer) defines an Ubuntu 24.04 container with
everything a Linux build needs, including the Vulkan SDK. It can be opened as a
GitHub Codespace (Code > Codespaces), or with Visual Studio Code's Dev
Containers extension on an x86_64 machine (the Vulkan SDK isn't built for ARM
Linux). The submodules are checked out when it is created, and
the Vulkan SDK's environment is set up, so the Linux commands in
[CLAUDE.md](CLAUDE.md) work as they are, without sourcing its `setup-env.sh`.
`GB_DIR` is set to the checkout, and `CC` and `CXX` to clang, so the templates,
and a project made from one that is cloned beside it in `/workspaces`, build
against it without further setup.

It also runs a light desktop, viewed in the browser. Open the forwarded
"Desktop" port (6080) from the Ports panel, choose Connect, and enter the
password `vscode`. The desktop is 1920x1080, so in a smaller browser window,
set noVNC's Scaling mode (in its settings) to Local scaling. A program run from
the container's terminal appears there, and takes the mouse and keyboard from
the browser. Build in VS Code's terminal rather than the desktop's own, which
runs programs but lacks the build environment (the desktop is started through
sudo, which clears it). It renders on the CPU, with Mesa's lavapipe driver,
which suits programs of ImGui's weight such as RenderCheck, but is far too slow
for BlockWorld.

In VS Code, CMake Tools works as described in [Using VS Code](#using-vs-code),
with the `linux-clang-Debug` and `linux-clang-RelWithDebInfo` presets, which
build in the same directories as the commands in [CLAUDE.md](CLAUDE.md). Its
extensions install in the background after the window first opens, so the CMake
panel appears a minute or so later. A program run or debugged from VS Code
appears on the desktop, as from the terminal.

### Building from the command line

On Windows, the same build can be driven from a shell that has the Build Tools'
x64 developer environment set up (via `vcvars64.bat`, or `Enter-VsDevShell` in
PowerShell). It uses the same presets, so VS Code and the command line share
their build directories:

```
cmake --preset x64-Debug
cmake --build out/build/x64-Debug
ctest --test-dir out/build/x64-Debug --output-on-failure
```

Debug test binaries link the non-redistributable debug CRT, which the Build
Tools install in System32, so they run with nothing added to the PATH. See
[CLAUDE.md](CLAUDE.md) for a machine without it there, and the rest of the
command line build, test, and formatting commands.

### Building for the web

On Linux, Game Bits also builds for the web with Emscripten, compiled to
WebAssembly. The Emscripten SDK (see [Emscripten](#emscripten)) is installed
once, and each shell that builds or runs a web build sources its
`emsdk_env.sh`:

```
tools/install-emsdk.sh ~/emsdk 7.0.1
source ~/emsdk/emsdk_env.sh
```

`emcmake` configures a build with Emscripten's toolchain, which is then built
and tested with the same commands as any other build:

```
emcmake cmake -G Ninja -DCMAKE_BUILD_TYPE=Debug -S . -B out/build/web-Debug
cmake --build out/build/web-Debug
ctest --test-dir out/build/web-Debug --output-on-failure
```

A web build is one of two kinds, and one build can't be both:
- Without threads, the default. This runs anywhere, including on a page served
  without any special headers, but a program can't start a thread
  (`SupportsThreads()` in [gb/thread/thread.h](src/gb/thread/thread.h) is
  false), and the tests that start one are skipped.
- With threads (`-DGB_WEB_THREADS=ON`, in a build tree of its own, such as
  `out/build/web-threads-Debug`). This tests code that uses threads as
  WebAssembly, but in a browser it only runs on a page served with
  cross-origin isolation headers.

A web build leaves out the libraries the web can't support: `gb_render_vulkan`
and `gb_render_vulkan_sdl`, as there is no Vulkan in a browser, `gb_job`, which
needs fibers, and `gb_profile`, which needs the x86 timestamp counter. Tests
that need what the web doesn't have, such as death tests, are skipped there.

Each test, and each program defined with `gb_add_executable`, is a program for
Node: `<name>.js` beside its `<name>.wasm`, which runs under Node with the
machine's own files, environment, and command line, as on any other platform.
`ctest` runs each test that way, with the SDK's Node (`EMSDK_NODE`), and a
program is run the same way:

```
"$EMSDK_NODE" out/build/web-Debug/src/gb/parse/gb_parse_test.js --gtest_filter=LexerTest.*
```

As on Linux, run the tests as an ordinary user, not as root. The
[cli template](templates/cli) builds for the web the same way (see
[templates/README.md](templates/README.md#building-for-the-web)).

#### Programs in a browser

A windowed program (`gb_add_win_executable`, or any executable that
`add_executable(... WIN32 ...)` makes and `gb_set_target_properties()` sets
up) is a page for a browser instead: `<name>.html` beside its `<name>.js` and
`<name>.wasm`, in `GB_BIN_DIR`, made from Game Bits' own page around it,
[CMake/GameBitsShell.html](CMake/GameBitsShell.html). SDL's window is the
page's canvas. A browser opens a page from a web server, not a `file:` address,
and any static server will do, such as Python's, from the page's folder:

```
cd templates/sdl/bin
python3 -m http.server 8000
```

Then open `http://localhost:8000/sdl_template.html`. A page in a web build with
threads also needs its server to send cross-origin isolation headers, which
Python's doesn't.

- **Arguments:** each `arg` in the page's address is one of `main()`'s
  arguments, in order, so `sdl_template.html?arg=--pilot&arg=/in/s.txt` runs it
  with `--pilot /in/s.txt`.
- **Output:** stdout goes to the browser's console as messages, and stderr (the
  log) as errors.
- **Files:** the page's file system is in memory, and is gone when the page
  closes. It starts with the assets the program packs with `gb_pack_assets`
  (see [CLAUDE.md](CLAUDE.md)'s Build system), in `<name>.data` beside the page,
  and nothing else.
- **Exit:** when `main()` returns, `exit()` is called, or the program crashes,
  the page stops, and its canvas stays as it was last drawn. If it stops with
  an error (an exit code other than 0, or a crash), or can't start, the last
  lines of its stderr are shown over the canvas.
- **The page:** its title is the program's name in words (`sdl_template` is
  "Sdl Template"), and a message says what is loading until `main()` starts.
  A browser without JSPI gets a message naming the browsers that have it
  instead of the program. The canvas takes the keyboard's focus when `main()`
  starts and when it is clicked, and right-clicking it opens no menu.
- **Frames:** `main()` runs as the blocking loop it is on every platform, and
  returns to the browser once a frame, which is when the page's input arrives
  and what was drawn is shown. `Game`'s loop does this itself: in a page, it
  waits for the browser's next animation frame, so the display paces frames,
  and `Game::kKeyMaxFps` doesn't apply. A program with a loop of its own calls
  `WaitForNextFrame()` or `YieldBetweenFrames()`
  ([gb/base/frame_wait.h](src/gb/base/frame_wait.h)) each frame, or the page
  freezes.

The [sdl template](templates/sdl) is such a program (see
[templates/README.md](templates/README.md#building-for-the-web)).
`tools/run-program.sh` runs a page in headless Chromium, with a pilot script or
real key presses, as it runs a program on Linux (see "Run an example" in
[CLAUDE.md](CLAUDE.md)). It needs Playwright and its Chromium where Node finds
them, as cloud sessions have, and as CI installs them
([.github/actions/playwright](.github/actions/playwright/action.yml)).

What SDL does in a page:
- The canvas fills the browser window. A resizable window
  (`SDL_WINDOW_RESIZABLE`) is the browser window's size and follows it, with
  SDL's window events; one that isn't keeps the size `SDL_CreateWindow` gives
  it, scaled to fit the browser window. With `canvas=fixed` in the page's
  address (`sdl_template.html?canvas=fixed`), the canvas is the window's own
  size instead, and `SDL_SetWindowSize` resizes it, as `tools/run-program.sh`
  needs for a script's window size and `resize` steps, so it always adds it.
- Keyboard, text, mouse motion, buttons, and the wheel arrive as events. The
  keyboard reaches the page only while it has focus: in an iframe, only once
  the user has clicked in it.
- Relative mouse mode (`SDL_SetWindowRelativeMouseMode`) locks the pointer at
  the next click or key press, as a browser allows it only then.
- `SDL_HideWindow` marks the window hidden, but the canvas stays on the page.
- `SDL_Delay` returns to the browser for at least 4 ms.

Its limits:
- Escape leaves pointer lock, which a page can't stop, and a browser may keep
  the key from the page while it does, so a program that locks the pointer
  can't also quit on Escape. When the browser ends the lock (not the
  program), the page releases every mouse button held on the canvas, so a
  program in relative mode while a button is held leaves it as on a real
  release. A program in relative mode with no button held gets motion from
  the cursor until its next click locks the pointer again.
- `SDL_WarpMouseInWindow` isn't supported.
- The window can't be hidden, moved, or made fullscreen except from a user's
  click or key press.
- High-DPI windows (`SDL_WINDOW_HIGH_PIXEL_DENSITY`) scale the canvas by the
  device pixel ratio, which nothing checks.

A page draws with WebGPU, through `gb_render_webgpu`'s `WebGpuBackend`, as
render-check and block-world do (see
[Web support](docs/designs/web_support.md)).

### Running the BlockWorld example

The BlockWorld example is a voxel-style example that uses most of the Game Bits
libraries and is a full example of how the different pieces can fit together.
It is a separate CMake project, which pulls in Game Bits itself, so it is built
either as a project in VS Code (see [Using VS Code](#using-vs-code)), or from the
command line:

```
cmake --preset x64-Debug -S examples/block-world
cmake --build examples/block-world/out/build/x64-Debug
```

The resulting executable is written to `bin/block_world.exe`. Its shaders are
compiled by the build and built into it, with `glslc` from the Vulkan SDK. It
reads its fonts and textures from the `assets` folder, which it finds in or
above the folder it is run from.

It starts at the title, or in the state `--state` names (`--state PlayState`
starts playing straight away). It also runs pilot scripts, such as
[examples/block-world/scripts/walk.txt](examples/block-world/scripts/walk.txt),
which walks forward and saves frames before and after:

```
.\tools\run-program.ps1 -Exe bin\block_world.exe -Script examples\block-world\scripts\walk.txt
```

On Linux, it builds with clang, in a shell with the Vulkan SDK's environment
set up (see [CLAUDE.md](CLAUDE.md)), and is written to `bin/block_world`. Its
scripts run with [tools/run-program.sh](tools/run-program.sh), drawing with
Mesa's lavapipe driver where there is no GPU. `chunk_pool.txt` draws a large
world, which takes about 8 minutes on lavapipe, so it needs a longer timeout.
CI runs only `walk.txt`, as `chunk_pool.txt` takes a CI runner over 15 minutes:

```
cmake -G Ninja -DCMAKE_BUILD_TYPE=Release -DCMAKE_C_COMPILER=clang -DCMAKE_CXX_COMPILER=clang++ -S examples/block-world -B examples/block-world/out/build/linux-clang-Release
cmake --build examples/block-world/out/build/linux-clang-Release
tools/run-program.sh --exe bin/block_world --script examples/block-world/scripts/chunk_pool.txt --timeout-secs 900
```

It also builds for the web, on Linux, as a page that draws with the WebGPU
backend: `bin/block_world.html`, beside its `.js`, `.wasm`, and `.data`, which
holds the fonts and textures it reads, packed from the `assets` folder. Its
shaders are converted to WGSL in the build, which needs the Vulkan SDK's
environment and `naga` on the PATH (see [CLAUDE.md](CLAUDE.md)), as well as
the Emscripten SDK's:

```
emcmake cmake -G Ninja -DCMAKE_BUILD_TYPE=Release -S examples/block-world -B examples/block-world/out/build/web-Release
cmake --build examples/block-world/out/build/web-Release
```

A browser with WebGPU and JSPI (such as a recent Chrome) opens it from a web
server (see [Programs in a browser](#programs-in-a-browser)), and its scripts
run in headless Chromium with [tools/run-program.sh](tools/run-program.sh),
which draws with SwiftShader where there is no GPU. That is slower than
lavapipe, so even `walk.txt` needs a longer timeout:

```
tools/run-program.sh --exe bin/block_world.html --script examples/block-world/scripts/walk.txt --timeout-secs 600
```

In a page, holding the right button to look around locks the pointer (the
browser grants it on the next mouse move), and Escape ends the look as
releasing the button does.

### Running the RenderCheck example

The RenderCheck example exercises the render backend by hand: window resizing,
binding data churn, bindings left unset, texture and texture array updates
while they are drawn, and GUI meshes up to and past their vertex limit, with
memory use and any logged errors (including the Vulkan validation layer's)
shown on screen. It is built the same way as BlockWorld, and enables
validation in every build, so a release build, which runs faster, is enough:

```
cmake --preset x64-Release -S examples/render-check
cmake --build examples/render-check/out/build/x64-Release
```

The resulting executable is written to `bin/render_check.exe`. Its shaders are
compiled in the build and built into it, so it needs no assets.

On Linux, it builds with clang, in a shell with the Vulkan SDK's environment
set up (see [CLAUDE.md](CLAUDE.md)), and is written to `bin/render_check`:

```
cmake --preset linux-clang-RelWithDebInfo -S examples/render-check
cmake --build examples/render-check/out/build/linux-clang-RelWithDebInfo
```

Where there is no GPU, Mesa's lavapipe driver renders it on the CPU, and where
there is no display, it runs in a virtual X server, such as `xvfb-run -a -s
'-screen 0 1920x1080x24' bin/render_check`.

The same checks can run without a user, from scripts in
[examples/render-check/scripts](examples/render-check/scripts), one for each
part of the panel. Each presses the panel's buttons and check boxes by their
labels and saves frames before and after, and a check whose result isn't as
expected fails the run. They are run with
[tools/run-program.ps1](tools/run-program.ps1):

```
.\tools\run-program.ps1 -Exe bin\render_check.exe -Script examples\render-check\scripts\textures.txt
```

The frames are saved to `out\run\render_check\`. On Linux, they are run with
[tools/run-program.sh](tools/run-program.sh), which runs the program in a
virtual X server of its own:

```
tools/run-program.sh --exe bin/render_check --script examples/render-check/scripts/textures.txt
```

It also builds for the web, on Linux, as a page that draws with the WebGPU
backend: `bin/render_check.html`, beside its `.js` and `.wasm`. Its shaders
are converted to WGSL in the build, which needs the Vulkan SDK's environment
and `naga` on the PATH (see [CLAUDE.md](CLAUDE.md)), as well as the Emscripten
SDK's:

```
emcmake cmake -G Ninja -DCMAKE_BUILD_TYPE=Release -S examples/render-check -B examples/render-check/out/build/web-Release
cmake --build examples/render-check/out/build/web-Release
```

A browser with WebGPU and JSPI (such as a recent Chrome) opens it from a web
server (see [Programs in a browser](#programs-in-a-browser)), and its scripts
run in headless Chromium with [tools/run-program.sh](tools/run-program.sh),
which draws with SwiftShader where there is no GPU:

```
tools/run-program.sh --exe bin/render_check.html --script examples/render-check/scripts/textures.txt --timeout-secs 300
```

SwiftShader is slow (about 0.3 s a frame), so a script needs a longer
`--timeout-secs` than the 60 s default.

The page draws what the program draws on Windows and Linux, apart from what
differs between the backends: its GPU memory figure is the backend's own count
of its buffers and textures, it has no multi-draw, and updating part of a
texture already drawn succeeds, which the checks that do so expect there. A
browser has no measure of the process's memory, so that line reads "not
available".

## Using Game Bits CMake commands

Game Bits has its own funny way of defining CMake targets and tests via various
`gb_*` target commands. All of the Game Bits examples and templates make use of
these to define their own targets, and you are of course welcome to for your
own projects as well. Here is a quick rundown of what they do and how to use
them.

There are four target types defined, where `Target` is the desired target
name. *Note: All Game Bits targets are prefixed with `gb_`. Your targets should
not use this prefix.*

1. `gb_add_library(Target)`: Adds a standard statically linked library of the
   given name.
2. `gb_add_shared_library(Target)`: Adds a dynamically linked library of the
   given name, which is written to the `bin/` output directory.
3. `gb_add_executable(Target)`: Adds a non-windowed executable
   target (aka a command line interface).
4. `gb_add_win_executable(Target)`: Adds a windowed executable target
   (aka there is no console component).

All of them ultimately call the CMake functions `add_library` or `add_executable`,
and then configure them according to other variables prefixed with the name of
the target. If used, these variables *must* be defined before calling
`gb_add_*`.

| Variable Name        | Description |
| -------------------- | --- |
| `VS_FOLDER`          | Set to the visual studio folder the targets in this directory and all subdirectories should be in. |
| `Target_SOURCE`      | Source files to build for the target. This should include headers and implementation files. |
| `Target_FBS`         | FlatBuffer schema files for this target. These are compiled with flatc and the corresponding generated headers are made available to this Target |
| `Target_DEPS`        | Target dependencies. Dependencies are any other CMake target defined in the project. These should always be libraries. Changing a source in a dependency results in this target rebuilding. Dependencies are always linked to the target. |
| `Target_LIBS`        | External libraries for this target. This is for external dependencies (aka Vulkan, or any other externally built library). |
| `Target_DEFINES`     | Additional preprocessor defines for this target. |
| `Target_INCLUDES`    | Additional include directories for this target. |
| `Target_TEST_SOURCE` | Source files to build unit tests. If this is defined, then an additional `Target_test` target will be built that implicitly depends on `Target` and links in Google Test libraries and corresponding `main` function. All test targets are put under a `Test` subfolder in Visual Studio. |
| `Target_TEST_FBS`    | FlatBuffer schema files to build for unit tests |
| `Target_TEST_DEPS`   | Additional unit test target dependencies |
| `Target_TEST_LIBS`   | Additional external libraries for this unit test target |

For the full details, see [CMake/GameBitsTargetCommands.cmake](CMake/GameBitsTargetCommands.cmake).
