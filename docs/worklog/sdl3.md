# SDL3

Game Bits moves from SDL 2 (2.32.10) to SDL 3 (3.4.22, the latest release),
where SDL's development is now. SDL 2 only gets fixes. Every library that uses
SDL (`gb_sdl`, `gb_pilot_sdl`, `gb_render_vulkan_sdl`, and `gb_imgui_sdl`)
moves, and so do the programs that call SDL directly (block-world,
render-check, and `templates/sdl`). The move also makes programs on Windows
DPI aware, as SDL 3 is by default, so a second change has the programs and
ImGui follow the display's scale.

The move can't be split by library. SDL 2 and SDL 3 export the same function
names (`SDL_Init()`, `SDL_CreateWindow()`, ...), so one program can't link
both, and every program links all four libraries. CI builds the examples and
templates on `main`, so they move in the same change too. CL1 is therefore one
PR, written as a commit per library in dependency order, so it can be reviewed
a library at a time.

## Behavior

- **CMake:** programs link `sdl3` in place of `sdl2`. `sdl2_main` is gone: the
  file that defines `main()` includes `<SDL3/SDL_main.h>`, which does what
  `SDL2main` did (`WinMain` on Windows), and declares a plain
  `int main(int argc, char* argv[])`, without `SDLMAIN_DECLSPEC`.
- **Headers:** `#include "SDL.h"` becomes `#include "SDL3/SDL.h"` (and
  `SDL3/SDL_main.h`, `SDL3/SDL_vulkan.h`). The `SDL3/` prefix is SDL 3's own
  include layout.
- **gb_sdl:** `SdlToGLog()` keeps its name and meaning, with SDL 3's log
  priorities (`SDL_LOG_PRIORITY_TRACE` logs as `VLOG(2)`) and categories
  (`SDL_LOG_CATEGORY_GPU`). Programs install it with
  `SDL_SetLogOutputFunction()`.
- **gb_pilot_sdl:** `PilotSdl` behaves as it does now, with SDL 3's events
  (see its design below). A `resize` step waits for the window to take its
  size (`SDL_SyncWindow()`), as SDL 3 resizes asynchronously on some systems
  (X11, Wayland).
- **gb_render_vulkan_sdl:** `SdlVulkanWindow` behaves as it does now, and
  recreates the swapchain on SDL 3's window events
  (`SDL_EVENT_WINDOW_PIXEL_SIZE_CHANGED` among them).
- **gb_imgui_sdl:** ImGui's `imgui_impl_sdl3` backend, in place of
  `imgui_impl_sdl2`: programs call `ImGui_ImplSDL3_*()`.
- **Windows display scale:** SDL 3 makes a process per-monitor DPI aware
  (`SDL_HINT_WINDOWS_DPI_AWARENESS` defaults to `permonitorv2`), so a window's
  size and every coordinate are in physical pixels. At 100% nothing changes. On
  a display scaled above that, windows after CL1 are sharp but smaller than
  now, as Windows no longer scales them up. CL2 scales them (and ImGui) by the
  display's content scale. It also makes a pilot's mouse positions match a
  frame's pixels at any scale.
- **The web:** nothing visible changes. SDL 3 still builds from the submodule
  with Emscripten, and its window is still the page's `#canvas`.
- **Removed:** the `_m_prefetch` workaround for clang-cl in the root
  `CMakeLists.txt`, as SDL 3.4's `SDL_endian.h` defines it only where clang has
  no builtin.

This breaks every project that calls SDL directly, or links `sdl2` or
`sdl2_main`: each needs a follow-up of its own, which CL1's PR says.

## Design

### Names

- `sdl3`: the CMake target, an alias of SDL's `SDL3-static`. Versioned as
  SDL's own targets are (`SDL3::SDL3`), so a project still written for SDL 2
  fails at configure, naming the missing `sdl2`, rather than with a wall of
  compile errors. A version-free `sdl` was considered and set aside for that
  reason.
- `GetWindowContentScale()` (CL2, `gb_sdl`): the scale a window's content
  should be drawn at. "Content scale" is SDL 3's term
  (`SDL_GetDisplayContentScale()`). "Display scale" would collide with SDL's
  `SDL_GetWindowDisplayScale()`, which also includes the pixel density (2.0 on
  a Retina Mac without any scaling). "DPI" isn't what it returns.
- `ImGuiInstance::SetContentScale()` (CL2, `gb_imgui`): the same term.

### Build

The `third_party/SDL` submodule moves to `release-3.4.22`, at the same path, so
nothing about how it is initialized changes (it stays `shallow = true`). The SDL
section of the root `CMakeLists.txt`:
- Sets `SDL_STATIC` on and `SDL_SHARED` off explicitly, and turns off
  `SDL_TEST_LIBRARY` and `SDL_EXAMPLES`.
- Turns off the subsystems Game Bits doesn't use: audio and render as now, and
  SDL 3's new GPU, camera, dialog, and tray. Joystick stays on, as ImGui's
  backend reads gamepads.
- Defines `sdl3` as an alias of `SDL3-static`, and drops `sdl2`, `sdl2_main`,
  and the `_m_prefetch` workaround.
- SDL 3 leaves out its install and uninstall targets itself when it isn't the
  top project, so `SDL2_DISABLE_UNINSTALL` has no replacement.

### gb_sdl

`SdlToGLog()` changes only in SDL 3's names and its new priority and category.

### gb_pilot_sdl

`PilotSdl` keeps its design. What changes with SDL 3:
- **Events:** SDL 3's event types (`SDL_EVENT_KEY_DOWN`, ...). Window events
  are top-level types, so the focus and mouse-crossing events it drops are
  `SDL_EVENT_WINDOW_FOCUS_GAINED`, `..._FOCUS_LOST`, `..._MOUSE_ENTER`, and
  `..._MOUSE_LEAVE`. The user input it drops adds SDL 3's pen events,
  `SDL_EVENT_FINGER_CANCELED`, and `SDL_EVENT_TEXT_EDITING_CANDIDATES`, and
  loses SDL 2's gesture events, which SDL 3 removed. Its event filter returns
  `bool`. Mouse positions are `float`, from the pilot's whole pixels.
  Timestamps are nanoseconds (`SDL_GetTicksNS()`).
- **Text:** a text event's text is a `const char*` in SDL 3, rather than a
  fixed array, so long text no longer splits into several events. SDL frees
  only text it allocated itself, so `PilotSdl` owns the text of each event it
  adds, for as long as it exists. Its destructor drops its own text events
  still queued, as it already takes the queue apart and puts it back, so no
  queued event outlives its text.
- **Keyboard state:** as in SDL 2, SDL 3 sets its keyboard state before the
  event filter runs, so `PilotSdl` still restores the pilot's keys when it
  drops a real key event. `SDL_GetKeyboardState()` returns `const bool*` into
  SDL's writable state, which it overwrites as now. SDL 3 also tracks which
  device holds each key, which it doesn't expose, so a real key pressed while
  the pilot holds it is dropped by SDL without an event, which leaves the
  pilot's state as it is.
- **Resize:** `SDL_SetWindowSize()` is followed by `SDL_SyncWindow()`, so the
  window has its size (or has refused it) when `PilotSdl` checks it.

### gb_render_vulkan_sdl

`SdlVulkanWindow` uses SDL 3's Vulkan calls (`SDL_Vulkan_GetInstanceExtensions()`
returns its own array, `SDL_Vulkan_CreateSurface()` takes an allocator), and
the window's size in pixels comes from `SDL_GetWindowSizeInPixels()`, as SDL 3
removed `SDL_Vulkan_GetDrawableSize()`.

### gb_imgui_sdl

Builds `imgui_impl_sdl3.cpp` from the ImGui submodule (v1.93.1, which has it),
in place of `imgui_impl_sdl2.cpp`.

### Programs

block-world, render-check, and `templates/sdl` move to SDL 3's API, as do the
docs that show SDL code (`README.md`, `templates/README.md`, and the
`gb-context` skill's example `main()`).

**Brittleness:** SDL 3 returns `bool` from most calls that returned an `int`
error code in SDL 2, with the opposite meaning: `SDL_Init()` returns `true` on
success where SDL 2 returned 0. `if (SDL_Init(...) != 0)` still compiles, and
now fails on success. CL1 reviews every checked SDL result, and the PR says so,
for each project's follow-up.

### Windows display scale (CL2)

```
// gb/sdl/sdl_window.h
// Returns the scale `window`'s content should be drawn at: 1.0 at 100%, 1.5
// on a display scaled to 150%. Always 1.0 in a web build, where the browser
// scales the page itself.
float GetWindowContentScale(SDL_Window* window);

// gb/imgui/imgui_instance.h
// Scales ImGui's sizes and fonts by `scale`, from 1.0.
void SetContentScale(float scale);
```

- `GetWindowContentScale()` lives in `gb_sdl`, with a `web_` file that returns
  1.0 and a `gen_` file that returns
  `SDL_GetDisplayContentScale(SDL_GetDisplayForWindow(window))`. A page's canvas
  is in CSS pixels, which the browser already scales, so scaling again would
  draw everything twice as big. Sharp pages are the backlog's *Sharp pages on
  high-DPI displays*.
- `ImGuiInstance::SetContentScale()` scales ImGui's style sizes from the
  instance's base style (`ImGuiStyle::ScaleAllSizes()`, from a copy, so
  repeated calls don't compound) and its fonts (`ImGuiStyle::FontScaleDpi`).
  `gb_imgui` knows nothing of SDL, so the program passes the scale.
- Each program creates its window at its size times the scale of the display
  it opens on, and sets ImGui's scale. On `SDL_EVENT_WINDOW_DISPLAY_SCALE_CHANGED`
  (moved to another display, or the user's setting changed), it sets ImGui's
  scale again. It leaves the window's size alone then, as the user may have
  sized it.
- In a pilot run, programs use a scale of 1.0, so a script's window sizes,
  mouse positions, and saved frames are the same on every display.

**Brittleness:** a program that forgets to set the scale draws ImGui small on a
scaled display, which is visible at a glance, not wrong. The base style is
taken when the instance is created, and each call replaces the style with it,
scaled, so a program that changes ImGui's style afterwards makes its change
again after each call, which `SetContentScale()`'s comment says.

### To confirm

Checked while planning, in SDL 3.4.22's source:
- `SDL_PeepEvents()` with `SDL_ADDEVENT` skips the event filter, as in SDL 2
  (`SDL_events.h`), so `PilotSdl`'s events still reach the program.
- SDL 3 sets its keyboard state before pushing the event that the filter sees
  (`SDL_SendKeyboardKey()` in `SDL_keyboard.c`), as SDL 2 did.
- A text event's text is a `const char*`, and SDL ties only text it allocated
  itself to the event (`SDL_TransferTemporaryMemoryToEvent()`), so pushed text
  must outlive the event.
- `SDL_HINT_WINDOWS_DPI_AWARENESS` defaults to `permonitorv2`
  (`WIN_InitDPIAwareness()`).
- 3.4.22's `SDL_endian.h` defines `_m_prefetch` only where
  `!SDL_HAS_BUILTIN(_m_prefetch)`.
- `SDL_SetWindowSize()` is asynchronous on some systems, with
  `SDL_SyncWindow()` to wait for it.

For CL1 to check:
- SDL 3.4.22 builds with Emscripten 7.0.1, with and without threads, and the
  tests that resize a window pass with SDL's dummy video driver under Node.
- On Emscripten, `<SDL3/SDL_main.h>` supplies a `main()` of its own, which turns
  `SDL_` address parameters into environment variables and then calls the
  program's. Check that a page's `arg` parameters still reach `main()` (the
  template's CI run passes its script this way).
- SDL 3 handles the browser's pointer lock changes itself
  (`Emscripten_HandlePointerLockChange()`). Check whether it now leaves
  relative mouse mode when the browser ends the lock, which would settle the
  backlog's *Relative mouse mode ends with pointer lock*, and whether the
  page's shell still needs to release buttons held on the canvas. Update the
  backlog item either way.
- block-world's look (relative mouse mode while the right button is held,
  then warping back to where it started) works as now with
  `SDL_SetWindowRelativeMouseMode()`, on Linux and as a page.
- Every render-check and block-world script draws the same frames as before,
  on Linux and as a page, and the sdl template's CI runs pass.

Found in CL1:
- SDL 3.4.22 builds with Emscripten 7.0.1, with and without threads, and every
  test passes under Node in both, the window-resizing tests among them, with
  SDL's dummy video driver. SDL 3 spells the hint `SDL_VIDEO_DRIVER`, which
  ctest now sets (SDL 3 still reads `SDL_VIDEODRIVER` too).
- SDL 3's `main()` on Emscripten (`SDL_RunApp()`) only copies `SDL_` address
  parameters to the environment, and passes `argc` and `argv` through, so a
  page's `arg` parameters still reach `main()`: the template's script, passed
  that way, runs as a page.
- SDL 3 still stays in relative mouse mode when the browser ends pointer lock.
  It only notes the loss, so it asks for the lock again at the next click, and
  sends the cursor's position as motion until then. So the backlog's
  *Relative mouse mode ends with pointer lock* stands (updated for SDL 3), and
  the page's shell still releases buttons held on the canvas. SDL 3 still
  ignores the real release that follows, as it does any release of a button
  that isn't down.
- block-world's look works as before with `SDL_SetWindowRelativeMouseMode()`:
  a script that holds the right button and moves the mouse in play turns the
  camera, and draws the same frames as `main`, on Linux and as a page. A pilot
  page runs headless, so the browser's real pointer lock isn't exercised.
- Every render-check script and block-world's `walk.txt` draw the same frames
  as `main`, pixel for pixel, on Linux and as a page, other than block-world's
  measured CPU time per frame. The sdl template's CI steps pass on Linux and as
  a page, built and packaged.
- SDL 3 runs a new event filter over the events already queued, where SDL 2
  flushed them, so `PilotSdl` still takes the queue out and puts it back when
  it sets its filter, so no queued event is filtered twice.
- SDL 3 fails to configure on Linux when a windowing library it uses is
  missing. Of the packages `tools/install-linux-packages.sh` installs, only
  XTest's was, which SDL 3 uses only to warp the mouse, falling back to what
  SDL 2 did, so it is turned off (`SDL_X11_XTEST`) rather than adding a
  package.
- SDL 3 also has pinch gesture events, which `PilotSdl` drops as user input
  with the rest.

For CL2 to check: what `SDL_GetDisplayContentScale()` returns under Xvfb (1.0
is expected), so CI's frames don't change. The scaled display on Windows is
for the user to check by hand.

Found in CL2:
- Under Xvfb, `SDL_GetDisplayContentScale()` returns 1.0 for the window's
  display (with SDL's X11 driver, no `Xft.dpi` resource, and no scale in the
  environment), so CI's frames don't change even outside a pilot run.
- `FontScaleDpi` scales ImGui's fonts as they are drawn (ImGui 1.92 bakes each
  size as it is needed), so text is sharp at any scale, without reloading the
  fonts.
- `SetContentScale()` replaces the style with the base style, scaled, so a
  style change made after it is lost at the next call. A program that changes
  ImGui's style makes its change again after each call (none does).
- Each program creates its window hidden, sizes it for the display SDL put it
  on (rounded, and centered there), then shows it, so it doesn't open at one
  size and then grow. A window a pilot hides is never shown, rather than shown
  and then hidden, so it never appears on the desktop. Every render-check
  script and block-world's `walk.txt` draw the same frames as after CL1, pixel
  for pixel, on Linux and as a page, into a window that was never shown.

## CLs

### CL1 [x] build, sdl, pilot, render, imgui, examples, templates: Move to SDL 3

Depends on: nothing.

One PR, as a commit per part, in this order, so it can be reviewed a part at a
time (only the whole builds):
1. Build: the submodule to `release-3.4.22`, the root `CMakeLists.txt`, and
   `sdl3` in each library's and program's `CMakeLists.txt`.
2. `gb_sdl`.
3. `gb_pilot_sdl`, and its tests.
4. `gb_render_vulkan_sdl`.
5. `gb_imgui_sdl`.
6. render-check, block-world, and `templates/sdl`.
7. Docs: README.md (the SDL section, and what SDL does in a page), CLAUDE.md
   where it names SDL 2's targets, `templates/README.md`, and the `gb-context`
   skill's example (its description doesn't change, so projects' stubs don't
   either). The backlog's *Pilot polled mouse* says "SDL 2 has no way to set
   it", which becomes true of SDL 3 as it stands, or is updated if SDL 3 can.

The PR says it moves a submodule (so the user runs
`git submodule update --init -- third_party/SDL` in the main checkout after
pulling) and that it breaks each project that calls SDL directly.

**Verify**
- Standard checks (see CLAUDE.md), including both web builds.
- `gb_pilot_sdl_test`'s tests pass as they are, changed only for SDL 3's names
  and types, plus a test that long text arrives as one event and a test that
  destroying a `PilotSdl` drops its text events still queued.
- Every render-check script, and block-world's `walk.txt`, on Linux and as a
  page, draw the same frames as on `main` (compared image by image), and the
  sdl template runs with a pilot script on Linux and as a page.
- The *To confirm* items for CL1, with findings recorded here.
- CI: a `workflow_dispatch` run of the CMake workflow on the branch (the
  Windows builds and every example and template job), and of the Pages
  workflow.
- Left to the user: running render-check and block-world on Windows, by hand
  and with a script, at 100% display scale.

### CL2 [x] sdl, imgui, examples, templates: Follow the display's scale

Depends on: CL1.

- `gb_sdl`: `GetWindowContentScale()` in `sdl_window.h`, with `web_` and `gen_`
  files.
- `gb_imgui`: `ImGuiInstance::SetContentScale()`.
- render-check, block-world, and `templates/sdl`: create the window at the
  scaled size, set ImGui's scale (block-world and render-check), follow
  `SDL_EVENT_WINDOW_DISPLAY_SCALE_CHANGED`, and use 1.0 in a pilot run.
- Backlog: *Pilot clicks on a scaled display* comes out, as SDL 3's
  coordinates on Windows are the frame's pixels.

**Verify**
- Standard checks.
- Unit tests: `SetContentScale()` scales the style's sizes and font scale, and
  calling it twice doesn't compound; `GetWindowContentScale()` returns 1.0 in a
  web build.
- render-check's and block-world's scripts draw the same frames as after CL1.
- Left to the user: on Windows at a display scale above 100%, render-check
  and block-world open at their usual size on screen, with ImGui at its usual
  size and sharp, and follow the window to a display at another scale; a
  render-check script that clicks by label still clicks its items.
