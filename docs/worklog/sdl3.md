# SDL3

Game Bits uses SDL 3 (3.4.22), where SDL's development is now, in place of
SDL 2 (2.32.10), which only gets fixes. Every library that uses SDL
(`gb_sdl`, `gb_pilot_sdl`, `gb_render_vulkan_sdl`, and `gb_imgui_sdl`) moved,
and so did the programs that call SDL directly (block-world, render-check, and
`templates/sdl`). SDL 3 makes programs on Windows DPI aware, so programs and
ImGui now follow the display's scale.

The move couldn't be split by library. SDL 2 and SDL 3 export the same function
names (`SDL_Init()`, `SDL_CreateWindow()`, ...), so one program can't link both,
and every program links all four libraries. It went in as one change, written
as a commit per library, and the display scale as a second.

This breaks every project that calls SDL directly, or links `sdl2` or
`sdl2_main`. Each needs a follow-up of its own (see Behavior).

## Behavior

- **CMake:** programs link `sdl3`, an alias of SDL's `SDL3-static`, in place of
  `sdl2`. The name keeps SDL's version, as SDL's own targets do, so a project
  still written for SDL 2 fails at configure, naming the missing `sdl2`.
  `sdl2_main` is gone: the file that defines `main()` includes
  `<SDL3/SDL_main.h>`, which does what `SDL2main` did (`WinMain` on Windows),
  and declares a plain `int main(int argc, char* argv[])`.
- **Headers:** SDL 3's own layout, `#include "SDL3/SDL.h"` (and
  `SDL3/SDL_main.h`, `SDL3/SDL_vulkan.h`).
- **Results:** SDL 3 returns `bool` (`true` on success) from most calls that
  returned an `int` (0 on success) in SDL 2. `if (SDL_Init(...) != 0)` still
  compiles, and now fails on success, so a project moving to SDL 3 reviews
  every checked SDL result. README.md's SDL section says so.
- **gb_sdl:** `SdlToGLog()` takes SDL 3's priorities and categories
  (`SDL_LOG_PRIORITY_TRACE` logs as `VLOG(2)`, and `SDL_LOG_CATEGORY_GPU` as
  "SDL(gpu)"). Programs install it with `SDL_SetLogOutputFunction()`.
  `GetWindowContentScale()` (`gb/sdl/sdl_window.h`) is new: see Display scale.
- **gb_pilot_sdl:** `PilotSdl` gives a program the pilot's input as SDL 3's
  events, and keeps the user's real input out, as before. Text arrives as one
  event however long it is. A `resize` step waits for the window to take its
  size (`SDL_SyncWindow()`), as SDL 3 resizes asynchronously on some systems
  (X11, Wayland).
- **gb_render_vulkan_sdl:** `SdlVulkanWindow` recreates the swapchain on SDL
  3's window events (`SDL_EVENT_WINDOW_PIXEL_SIZE_CHANGED` among them), and
  takes the window's size in pixels from `SDL_GetWindowSizeInPixels()`.
- **gb_imgui_sdl:** ImGui's `imgui_impl_sdl3` backend: programs call
  `ImGui_ImplSDL3_*()`. `ImGuiInstance::SetContentScale()` is new: see Display
  scale.
- **The web:** nothing visible changed. SDL 3 builds from the submodule with
  Emscripten, with and without threads, and its window is the page's
  `#canvas`. ctest runs web tests with `SDL_VIDEO_DRIVER=dummy`, SDL 3's name
  for the hint. A page's `arg` parameters still reach `main()`: SDL 3's
  `main()` on Emscripten only copies `SDL_` address parameters to the
  environment. When the browser ends pointer lock, SDL 3 still stays in
  relative mouse mode (the backlog's *Relative mouse mode ends with pointer
  lock*), so the page's shell still releases buttons held on the canvas.
- **Removed:** the `_m_prefetch` workaround for clang-cl in the root
  `CMakeLists.txt`, as SDL 3.4's `SDL_endian.h` defines it only where clang has
  no builtin.

### Display scale

SDL 3 makes a process on Windows per-monitor DPI aware
(`SDL_HINT_WINDOWS_DPI_AWARENESS` defaults to `permonitorv2`), so a window's
size and every coordinate are in physical pixels, and Windows no longer scales
a window up on a display scaled above 100%. Programs scale themselves instead:
- render-check, block-world, and `templates/sdl` create their window hidden,
  size it by its display's content scale (rounded, and centered on that
  display), then show it, so it opens at its usual size on screen.
- render-check and block-world scale ImGui by the same scale, and again on
  `SDL_EVENT_WINDOW_DISPLAY_SCALE_CHANGED` (when the window moves to a display
  at another scale, or the user changes it), leaving the window's size alone.
- In a pilot run, programs use a scale of 1.0, so a script's window sizes,
  mouse positions, and saved frames are the same on every display. A pilot's
  mouse positions are the frame's pixels at any scale, as SDL 3's coordinates
  are physical pixels.
- A window a pilot hides is never shown, rather than shown and then hidden, so
  a hidden run never appears on the desktop.
- In a page, the scale is always 1.0, as the browser already scales a page's
  CSS pixels (see the backlog's *Sharp pages on high-DPI displays*). Under
  Xvfb it is 1.0 too, so CI's frames are as before.

## Structure

### Building SDL

`third_party/SDL` is at `release-3.4.22`, still `shallow = true`. The SDL
section of the root `CMakeLists.txt` builds it static only (`SDL_STATIC` on,
`SDL_SHARED` off), without its tests, examples, audio, renderer, GPU API,
camera, dialogs, or tray. Joystick stays, as ImGui's backend reads gamepads.
SDL 3 fails to configure on Linux when a windowing library it uses is missing,
and of those, only XTest isn't among the packages
`tools/install-linux-packages.sh` installs. SDL 3 uses it only to warp the
mouse, falling back to what SDL 2 did, so it is turned off (`SDL_X11_XTEST`)
rather than adding a package.

### PilotSdl

`PilotSdl` adds the pilot's input with `SDL_PeepEvents()`, which skips SDL's
event filter, and filters out the user's real input, now including SDL 3's
pen, pinch, `SDL_EVENT_FINGER_CANCELED`, and
`SDL_EVENT_TEXT_EDITING_CANDIDATES` events. What SDL 3 changed:
- **Text:** a text event's text is a `const char*`, and SDL frees only text it
  allocated itself, so `PilotSdl` owns the text of each event it adds, for as
  long as it exists. Its destructor drops its own text events still queued, so
  no queued event outlives its text.
- **Setting the filter:** SDL 3 runs a new filter over the events already
  queued, where SDL 2 flushed them, so `PilotSdl` takes the queue out and puts
  it back when it sets or restores the filter, and no event is filtered twice.
- **Keyboard state:** SDL 3 still sets its keyboard state before the filter
  sees a key event, so `PilotSdl` still restores the pilot's keys when it drops
  one. SDL 3 tracks which device holds each key, so a real key pressed while
  the pilot holds it is dropped by SDL itself, without an event.

### Display scale

- `GetWindowContentScale(SDL_Window*)` in `gb_sdl` returns
  `SDL_GetDisplayContentScale(SDL_GetDisplayForWindow(window))` (`gen_`), or
  1.0 if SDL can't tell, and always 1.0 in a web build (`web_`). "Content
  scale" is SDL 3's term; SDL's `SDL_GetWindowDisplayScale()` also includes the
  pixel density, which this leaves out.
- `ImGuiInstance::SetContentScale(float)` in `gb_imgui` replaces the instance's
  style with the style it had when it was created, scaled
  (`ImGuiStyle::ScaleAllSizes()`), so calls don't compound, and scales its
  fonts with `ImGuiStyle::FontScaleDpi`, which ImGui bakes at each size as it
  is needed, so text is sharp at any scale. It works on the instance's own
  context, whether or not it is the active one. A program that changes ImGui's
  style itself makes its change again after each call. `gb_imgui` knows
  nothing of SDL, so the program passes the scale.
- Each program writes out its own window creation (see the backlog's *A render
  backend for an SDL window*, which would give it once).
