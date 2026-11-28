# Programs in the browser

A windowed program built on Game Bits (`gb_add_win_executable`) builds for the
web as a page: `<name>.html`, beside its `<name>.js` and `<name>.wasm`. Opened
in a browser, SDL's window is the page's canvas, the program gets keyboard and
mouse input from it, and its game loop runs as the blocking loop it is on every
platform, returning to the browser once a frame. A session or CI runs a page in
headless Chromium with `tools/run-program.sh`, as it runs a program on Linux:
with arguments and a pilot script, and the program's log, exit code, and saved
files brought back out.

This is for anyone making a Game Bits program run in a browser, and for
sessions and CI checking one without a display or a GPU. The later features of
[Web support](../designs/web_support.md) build on it: *WebGPU render backend*
draws into the canvas, *Files on the web* packs a page's assets beside it, and
*Web demos* made the page what a visitor needs and publishes the examples.
Programs in a browser are built and checked without threads only (see the
backlog's *Threads in the browser*).

On Windows and Linux, `Game`'s loops call the frame wait, which does nothing
there, and `templates/sdl` is a `Game` that takes the pilot flags and quits on
Escape.

## Behavior

- In a web build, `gb_add_win_executable` makes a page in `GB_BIN_DIR`, from
  Game Bits' shell page, `CMake/GameBitsShell.html`. `gb_add_executable` and
  tests stay programs for Node.
- A page's arguments come from its address: each `arg` in the query string is
  one argument, in order, so `sdl_template.html?arg=--pilot&arg=/in/s.txt` runs
  it with `--pilot /in/s.txt`. `argv[0]` is the program's name, taken from its
  `<name>.js`, so it is right whatever the page is called (such as
  `index.html` in a Claude artifact).
- A program's file system is in memory, and is gone when the page closes. It
  holds the assets the program packs (`gb_pack_assets`, *Files on the web*) and
  any files a tool gives the page before `main()`, and nothing else.
- Its stdout goes to the browser's console as messages, and its stderr (the
  log) as errors.
- `WaitForNextFrame()` (`gb/base/frame_wait.h`) waits, in a page, until the
  browser's next animation frame. That is when the page's input is delivered
  and what was drawn is shown, and it paces frames to the display. It returns
  whether it waited. Elsewhere, including under Node, it returns false at
  once. `YieldBetweenFrames()` returns to the browser once without waiting for
  the display, and elsewhere does nothing.
- `Game`'s loop calls `WaitForNextFrame()` as each frame begins. In a page,
  the display paces frames, and `kKeyMaxFps` doesn't apply. A piloted `Game`
  calls `YieldBetweenFrames()` after each frame, so a script runs as fast as
  the program can, as it does elsewhere. A program with a loop of its own calls
  one of them each frame, or its page freezes.
- When `main()` returns, `exit()` is called, or the program crashes or fails a
  `CHECK`, the page stops, and its canvas stays as it was last drawn. If it
  stops with an exit code other than 0, aborts, or can't start, the last lines
  of its stderr are shown over the canvas.
- What SDL gives a program in a page (see [SDL in a page](#sdl-in-a-page)):
  - The canvas fills the browser window. A resizable window is the browser
    window's size and follows it, with SDL's window events. One that isn't
    keeps the size `SDL_CreateWindow` gives it, scaled to fit. With
    `canvas=fixed` in the address, the canvas is the window's own size, and
    `SDL_SetWindowSize` resizes it.
  - Keyboard, text, mouse motion, buttons, and the wheel arrive as events.
    The keyboard reaches the page only while it has focus: in an iframe (as a
    Claude artifact is), only once the user has clicked in it.
  - Relative mouse mode (`SDL_SetRelativeMouseMode`) locks the pointer at the
    next input event after it is turned on (a move, a click, or a key), as a
    browser allows a lock only from one.
  - `SDL_HideWindow` marks the window hidden, and drops its keyboard focus,
    but the canvas stays on the page.
  - `SDL_Delay` returns to the browser for at least 4 ms.
- `tools/run-program.sh --exe <dir>/<name>.html` runs a page, with the same
  options as for a program, in headless Chromium with WebGPU on SwiftShader,
  and saves the same files to `out/run/<name>/`. `--press-keys` presses real
  keys in a page instead of running a script.
- `templates/sdl`, on every platform, is a `Game` with the pilot flags, and
  Escape quits it. It builds for the web, and CI runs its page.
- README.md's "Programs in a browser" and CLAUDE.md's Web and Run an example
  sections give the commands and limits.

## Structure

### Names

- A "page" is what a browser opens, and a "program" is what Node runs.
  `gb_set_web_page_properties()` and `gb_set_web_program_properties()` make an
  executable one or the other. "App" would collide with SDL's app events, and
  "html" names only one of a page's files.
- `WaitForNextFrame()` says what the caller gets, not what a browser does
  ("WaitForDisplay"), and doesn't read as JavaScript's `await`.
  `YieldBetweenFrames()` says when it is called, and doesn't name one platform
  in shared code ("ReturnToBrowser").
- `CMake/GameBitsShell.html` is named for Emscripten's `--shell-file`, beside
  `CMake/GameBits.manifest`.
- `tools/run-program.sh` runs a page too, rather than a new script, as it
  takes the same options and saves the same files. Its browser half is
  `tools/run-page.js`. `--press-keys` presses real keys; `--keys` would read
  as the pilot's key steps.

### A page (CMake)

`gb_set_target_properties()` (`CMake/GameBitsTargetCommands.cmake`) makes an
executable a page if it is windowed (its `WIN32_EXECUTABLE` property, which
`add_executable(... WIN32 ...)` sets on every platform), and a program for Node
otherwise. So a project's own `add_executable(WIN32)` followed by
`gb_set_target_properties()` gets a page too. Nothing in Game Bits' own build
(`src/`) is windowed, so only examples, templates, and projects make pages.

`gb_set_web_page_properties()` links a page with:
- `SUFFIX .html` and `--shell-file`, which make Emscripten write the page from
  the shell, beside its `.js` and `.wasm`. The shell is first configured into
  a copy per page (`<name>_shell.html` in the target's build folder), with its
  `<title>` set to the target's name in words (`block_world` is "Block
  World"), so a browser, or a Claude artifact, has the title before any script
  runs. The copy is a link dependency, so a change to the shell relinks every
  page. The title is from *Web demos*.
- `-sJSPI`, so `main()` can wait for the browser (see
  [Frame wait](#frame-wait)). Only pages have it: Node 24 aborts loading a
  program linked with JSPI unless given `--experimental-wasm-jspi`.
- `-sENVIRONMENT=web`, without `-sNODERAWFS`, so its file system is in memory.
  With threads, Emscripten adds `worker` itself.
- `-sEXPORTED_RUNTIME_METHODS=FS`, so the shell can write files before
  `main()`, and a tool can read files back after it stops. A target that
  exports more methods lists `FS` among them, as Emscripten keeps only the
  last such flag.
- `-sEXIT_RUNTIME=1`, `-sALLOW_MEMORY_GROWTH=1`, and `-sSTACK_SIZE=1MB`, from
  `gb_set_web_executable_properties()`, which programs for Node share.

A web build with threads makes pages too, with `-pthread` as everything there
is, but without `-sPROXY_TO_PTHREAD`, as SDL's window must be on the browser's
main thread. Nothing checks them beyond linking.

Game Bits has no option for a project to give a page its own shell or link
options; a project that needs one changes the target after Game Bits' command.

### The shell

`CMake/GameBitsShell.html` is the whole page around the program, and its
header comment says what it gives a visitor and a tool. It has a canvas whose
id is `canvas` (which SDL's driver uses), a message over it, and Emscripten's
script tag inside a `<template>`, which the page's script adds to the page only
once it has set Emscripten's `Module`.

What a tool uses, which this feature made:
- `arguments`: every `arg` in the page's query string, in order
  (`URLSearchParams.getAll('arg')`). An address holds any text, encoded, so
  there is no quoting to get wrong.
- `preRun`: writes each file in `globalThis.gbFiles`, if a tool set it (a map
  from a path to its text or bytes), into the file system, creating its
  folders, before `main()`. It is a list, as the loader of the page's packed
  assets adds a step of its own (*Files on the web*). A tool can't give a file
  the page packs, as the program then fails to start.
- `onExit` and `onAbort`: set `globalThis.gbExit` to the exit code, or to the
  abort's message (a string), so a tool knows the program has stopped and
  how. A failed `CHECK` aborts with "native code called abort()", and the
  browser also reports a page error.
- stdout goes to `console.log` and stderr to `console.error`, so they stay
  apart.
- A tool reads files back after the program stops with `Module.FS`, from its
  own script. Once the runtime has exited, any error from the file system
  (such as listing a folder that isn't there) aborts the page, as Emscripten's
  error calls `strerror()` in a runtime that is gone. Reading files and
  folders that exist works, so a tool reads only what it knows is there.

What *Web demos* added, for a visitor (its worklog has the detail):
- The program's name, for `thisProgram` and `document.title`, is taken from
  the `src` of the script tag in the `<template>` (`<name>.js`), not from the
  page's own address, and the title is the name in words.
- A message says what is loading (Emscripten's `setStatus`, such as the
  `.data` download's progress) until `main()` starts, when
  `globalThis.gbStarted` becomes true. A promise left unhandled before then
  (a failed fetch of the `.data`) sets `gbExit` to its message and shows it.
- The canvas fills the browser window (`object-fit: contain`), unless the
  address has `canvas=fixed`, which `tools/run-page.js` always adds.
- In a browser without JSPI (`WebAssembly.Suspending`), a message names the
  browsers that have it (Chrome 137, Firefox 153, Safari 27), and the program
  isn't loaded.
- Stderr's last 20 lines are kept, and shown over the canvas when the program
  exits with a code other than 0, aborts, or can't start.
- The canvas takes the keyboard's focus when the program starts and when it is
  clicked, and right-clicking it opens no menu.
- When the browser ends pointer lock (on Escape), rather than the program,
  each mouse button still held on the canvas is released, at where it was
  pressed, so a program in relative mouse mode while a button is held leaves
  it as on a real release. The shell wraps `document.exitPointerLock` to tell
  the two apart. What remains is the backlog's *Relative mouse mode ends with
  pointer lock*.

### Frame wait

`gb/base/frame_wait.h`, in `gb_base` (tier 0), as `Game` and any loop of a
program's own need it, and it needs nothing else:
- `gen_frame_wait.cc`, for Windows and Linux: `WaitForNextFrame()` returns
  false, and `YieldBetweenFrames()` does nothing.
- `web_frame_wait.cc`: `WaitForNextFrame()` awaits `requestAnimationFrame`,
  and `YieldBetweenFrames()` awaits a message posted to a `MessageChannel`,
  each in an `EM_ASYNC_JS` function. They are called only where the program
  can wait: `emscripten_has_asyncify()` is nonzero (2 with `-sJSPI`, 0
  without), and `requestAnimationFrame` and `MessageChannel` exist (in a page,
  not under Node). Otherwise both return at once, as on other platforms.

An `EM_ASYNC_JS` function links without JSPI, and is only called where it can
be, so the wait is in `gb_base` itself, with nothing a page must add: a unit
test under Node links it and gets false, and only a page waits.

While `main()` waits, the browser runs its event handlers, including SDL's,
which queue events, call SDL's event filter (such as `PilotSdl`'s), and
return. They run only at the wait, so nothing else in the program sees them
mid-frame. A wait must be called from code that `main()` runs: called from a
callback the browser makes (such as SDL's event handlers), it traps.

A `MessageChannel` message arrives in the browser's next task, without the
4 ms that browsers clamp a nested `setTimeout(0)` (and so `SDL_Delay(0)`) to.
`scheduler.yield()` costs the same, but isn't in Safari.

**Brittleness:** a loop that calls neither function freezes its page: no input
arrives and nothing is shown. `Game`'s loops call them, so only a program with
its own loop must remember to, and it is found the first time it runs in a
browser.

### Game

`Game::GameLoop()` calls `WaitForNextFrame()` as each frame begins, and sleeps
until the frame is due (`Clock::SleepUntil`, for `kKeyMaxFps`) only if it
didn't wait. `Game::PilotLoop()` calls `YieldBetweenFrames()` after each
`EndFrame()`. The class comment and `kKeyMaxFps`'s say so.

- In a page, the display paces frames, and `kKeyMaxFps` doesn't apply. A sleep
  in a page without threads can't return to the browser, so it spins on the
  browser's main thread: with the limit also in force, a 60 Hz display ran at
  43 to 60 frames a second, with 9.5 to 16.7 ms of each frame spent spinning.
  Without it, the loop runs at the display's rate, as a browser game does, and
  `Update()`'s delta time follows. Limiting frames in whole display frames is
  the backlog's *Frame limits in a browser*.
- The pilot's loop doesn't wait for the display, as a piloted frame doesn't
  wait on real time anywhere. It yields so the page stays responsive: a
  piloted run in a browser a user is watching would otherwise freeze it until
  the script ended, and a long run would have Chromium offer to kill the page.
- On Windows and Linux nothing changes: `WaitForNextFrame()` returns false, so
  the limit runs as it did, with whatever `Clock` the context gives.

**Brittleness:** a page's frame rate depends on the display, which a program
that counts on 60 frames a second gets wrong. Every Game Bits program reads
its delta time.

### SDL in a page

The pinned SDL2's Emscripten video driver is used as it is. `sdl2_main` links
and does nothing there, as SDL doesn't rename `main()` on the web. Found in
headless Chromium 158, with Playwright's keyboard and mouse, and since by the
owner in Chrome on Windows:
- `SDL_CreateWindow` gives a canvas of the window's size, with keyboard and
  mouse focus. With the shell's canvas filling the browser window (from *Web
  demos*), SDL follows the canvas's CSS size for a resizable window, so the
  window is the browser window's size and gets `SDL_WINDOWEVENT_SIZE_CHANGED`
  as it changes. With `canvas=fixed` the canvas has no CSS size, so it is the
  window's own: `SDL_SetWindowSize(640, 360)` makes it 640x360 at once and
  queues the size event, so a pilot's `resize` step works as on Linux.
- Keys, text, mouse motion, buttons, and the wheel arrive, with positions in
  canvas pixels.
- In an iframe, keys reach the page only after a click in it. Before that they
  go to the page around it.
- `SDL_SetRelativeMouseMode(SDL_TRUE)` returns 0, and SDL asks for pointer
  lock at the next input event after it, whichever it is (a move, a click, or
  a key), as browsers require. So a program that turns it on when a button is
  pressed (as block-world's mouse look does) gets the lock with the first move
  after the press, not the press itself. Once locked, inside an iframe too,
  motion comes with relative movement.
  Playwright's mouse in pointer lock jumps (-200,-150, then back) where a real
  mouse wouldn't, so mouse look is only checked by hand.
- `SDL_HideWindow` clears `SDL_WINDOW_SHOWN` and SDL's keyboard focus (with
  SDL's hidden and focus lost events a frame later), but the canvas is still
  shown and keys still arrive. A pilot's `hide window` works, as `PilotSdl`
  gives its own input and drops the user's either way.
- `SDL_Delay` waits with `emscripten_sleep` where JSPI is linked, which
  returns to the browser: 4.2 ms for `SDL_Delay(1)`, and 4 ms for
  `SDL_Delay(0)`, as browsers clamp nested timers.
- `PilotSdl` and a pilot script work in a page: key, move, click, resize, run,
  and expect steps do what they do on Linux, and real keys pressed meanwhile
  are dropped.

Its limits, which no Game Bits program needs:
- Escape ends pointer lock in a browser, which a page can't stop, and a
  browser may keep the key from the page while it does, so a program that
  locks the pointer can't also quit on Escape.
- `SDL_WarpMouseInWindow` and `SDL_WarpMouseGlobal` do nothing.
- The window can't be hidden, moved, or made fullscreen except from a user's
  click or key press.
- A window that asks for high DPI (`SDL_WINDOW_ALLOW_HIGHDPI`) scales the
  canvas by the device pixel ratio. No Game Bits program asks for it (see the
  backlog's *Sharp pages on high-DPI displays*).

### Running a page

`tools/run-program.sh` runs a page when `--exe` names a `.html` file, with the
same options, through `tools/run-page.js`, which Node runs with Playwright:
- It opens the page in Chromium, headless, under `xvfb-run -a` (with the same
  1920x1080 screen as a program), at `http://localhost/<name>.html`, which
  Playwright answers itself with the files in the page's folder
  (`context.route()`), so no server or port is needed. They are sent with
  cross-origin isolation headers, which a page built with threads needs and
  one without doesn't notice.
- Chromium is started with the flags that give WebGPU a device on SwiftShader
  (`--enable-unsafe-webgpu --use-angle=swiftshader --enable-unsafe-swiftshader
  --ignore-gpu-blocklist --enable-gpu --enable-features=Vulkan
  --use-vulkan=swiftshader`), which *WebGPU render backend* draws with.
- The script is put in the page's file system at `/pilot/script.txt` through
  `gbFiles`, with an empty `/pilot/out/.keep` so the output folder exists
  however the program ends, and the page is given `--pilot /pilot/script.txt
  --pilot-output /pilot/out`, after `--arguments`, and `canvas=fixed`, in its
  address.
- Console messages go to `<out-dir>/stdout.txt`, and console errors and page
  errors to `stderr.txt`, so the log's summary is printed as it is for a
  program.
- It waits for `gbExit`. An exit code is the run's; an abort is a failure
  (code 134, as a program that aborts gets on Linux), with its message. Still
  running after `--timeout-secs`, counted from opening the page, the run fails
  with no stacks saved (the backlog's *Stacks of a hung page*).
- Once the program has stopped, or the run has timed out, every file in
  `/pilot/out` but `.keep` is copied to `<out-dir>` with `Module.FS`, one at a
  time, so frames saved before a hang or an abort still come back.
- `--press-keys "<key>..."` presses each key (by Playwright's names, such as
  `Escape`) with the real keyboard, a second after `main()` starts
  (`gbStarted`), as a Debug program can take a second or more to reach it. It
  runs the program without a script, as a pilot drops the user's input, and is
  for pages only. `--working-directory` is refused for a page, as a page's
  current folder is in its own file system.

`run-page.js` runs on whatever `node` is on the PATH (see the backlog's *A
pinned Node for pages and tools*), and finds Playwright with
`require('playwright')`. Cloud sessions have Playwright 1.63.0 and its
Chromium, found from any directory. CI installs the same version with
`.github/actions/playwright`, at `PLAYWRIGHT_VERSION`, set once in `cmake.yml`
(see [CI](#ci)). It runs Chromium's headless shell, which is what
`chromium.launch()` runs headless, and all CI installs, so a launch that needs
the full browser (a `channel`, or `headless: false`) needs the action to
install it too. Playwright is a dependency of CI and the tools only, which the
owner agreed to.

**Brittleness:** `run-page.js` and the shell agree on `gbFiles`, `gbStarted`,
`gbExit`, `canvas=fixed`, and `Module.FS` by name. Both are in Game Bits, and
the template's CI run fails if either changes alone.

### templates/sdl

The template is the smallest `Game` with an SDL window: render-check's
`main()` without drawing. Its `main()` runs a command line with the pilot flags
(`gb_cli`, `gb_pilot_script`), its `Game` makes the window (800x600,
resizable) and, with a pilot, a `PilotSdl` in `Init()`, and `Update()` reads
SDL's events, logging keys, clicks, and window sizes, and returning false on
`SDL_QUIT` or Escape. Its loop is `Game`'s, so it gets the frame wait. Since
*Files on the web*, it also reads `assets/welcome.txt` as it starts.

It is a `Game` because a pilot script is the only way to drive a page from a
session, and it was the only windowed program that built for the web until
the WebGPU backend: as a `Game` with a pilot, it checks the script, arguments,
exit codes, and the piloted loop in a browser in CI, and it starts a new
program the way render-check and block-world are built. It draws nothing, so
a `save` step fails. `templates/README.md` says how to build it for the web,
serve it, and run it with `tools/run-program.sh`.

### CI

In `.github/workflows/cmake.yml`:
- `build-templates`, a matrix job (`build-templates-windows` and
  `build-templates-linux`), builds `templates/cli` and `templates/sdl` in
  Release, each as its own project with `-DGB_DIR` set to the checkout. On
  Linux it also runs the sdl template with `run-program.sh --steps 'hide
  window; wait 30; key A; resize 640 360; wait 2'`, and checks its log has the
  welcome text.
- `build-web-template` builds `templates/sdl` for the web in Debug (with
  `.github/actions/emsdk` and `.github/actions/playwright`), and runs its page:
  a script of key, click, and resize steps that passes, a script that must fail
  (`expect error "none" 1`), and `--press-keys "A Escape"`, checking each log.
  Then (from *Web demos*) it builds the page in Release, packages it with
  `tools/package-artifact.sh`, and runs the packaged page with real key
  presses. It uploads every run's log as the `sdl-template-web` artifact, and
  prints them if a run fails.

`.github/actions/playwright` installs Playwright into a folder of its own
(`npm install playwright@<version>`), then `playwright install --with-deps
--only-shell chromium`, which also installs the libraries Chromium needs on the
runner, every run. The folder is cached by the version and the action's own
file, and the action sets `NODE_PATH` and `PLAYWRIGHT_BROWSERS_PATH` for the
job's later steps. A second run takes Playwright and its Chromium from the
cache. `build-render-check-web` and `build-block-world-web` (from *WebGPU render
backend* and *Web demos*) use the same action and tools.

### Confirmed

Measured in headless Chromium 158 (Playwright 1.63.0, Emscripten 7.0.1) on a
60 Hz display, which is all headless Chromium has:
- 300 calls to `WaitForNextFrame()` took 5.0 s (60.0 to 60.2 a second, each
  returning true). 2000 calls to `YieldBetweenFrames()` took 27 to 52 ms (13
  to 26 us each). Under Node, or in a page linked without JSPI, 300 calls
  returned false in 0.2 ms.
- A windowed `Game` with `kKeyMaxFps` at 60 ran at 60.1 frames a second, 17 to
  37 us a frame from the loop's read of the clock after the wait to the end of
  `Update()`, with no sleeps. With a `FakePilot`, 2000 piloted frames took 40
  to 46 ms. Yielding with `setTimeout(0)` or `SDL_Delay(0)` instead would take
  8.4 s for 2000 frames, and waiting for the display 33 s.
- `templates/sdl`'s Debug `.wasm` is 36 MB, over a Claude artifact's 15 MB a
  file; its Release page's `.js` is 163 KB and `.wasm` 1.3 MB (*Web demos*).
- The owner ran the template as a Claude artifact in Chrome on Windows: JSPI
  works in the artifact's frame, the canvas follows the frame's size, and keys
  reach it after a click.

A display faster than 60 Hz isn't checked. By the same loop, `Game` would run
at the display's rate there: 144 frames a second on a 144 Hz display.

### Building blocks

- `WaitForNextFrame()` and `YieldBetweenFrames()` (`gb/base/frame_wait.h`), for
  any loop that must run in a page.
- `gb_add_win_executable`, or any `WIN32` executable given
  `gb_set_target_properties()`, for a page, and `gb_set_web_page_properties()`
  for an executable made some other way.
- The shell's tool interface: arguments from `arg`, files in `gbFiles`,
  `gbStarted`, `gbExit`, `canvas=fixed`, and `Module.FS`.
- `tools/run-program.sh` (with `tools/run-page.js`), which runs any page with
  a pilot script or real key presses, and `.github/actions/playwright` for a CI
  job that does.
- `templates/sdl`, the starting point for a new program that runs natively and
  in a browser, with a pilot.

## Checks

- `frame_wait_test.cc`: `WaitForNextFrame()` returns false, and
  `YieldBetweenFrames()` returns, on Windows, Linux, and under Node (where
  `gb_base_test` links the JSPI functions without JSPI).
- `gb_game_test`'s loop tests, on every platform and under Node.
- `build-templates` builds both templates on Windows and Linux, and runs the
  sdl template with a script on Linux.
- `build-web-template` runs the template's page in headless Chromium: a
  passing script, a failing one, real key presses, and the packaged Release
  page.
- The web jobs of *WebGPU render backend* and *Web demos* run render-check's
  and block-world's scripts as pages, through the same tools.
- Mouse look in pointer lock is only checked by hand, in a real browser, as
  Playwright's mouse jumps there.
