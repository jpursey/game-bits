# Web platform

Game Bits builds for the web, as a third platform beside Windows and Linux: its
libraries compile to 32-bit WebAssembly with Emscripten, and their unit tests,
and any command line program, run under Node, in a cloud session and in CI.
This is the foundation the rest of [Web support](../designs/web_support.md) is
built on: *Programs in the browser* makes a windowed program a page, *WebGPU
render backend* draws in it, *Files on the web* packs its assets, and *Web
demos* publishes render-check and block-world. Each of those has a worklog of
its own, and the design has the decisions they all share.

On Windows and Linux nothing changed in behavior, apart from the new
`SupportsThreads()`, death tests written as `EXPECT_DEATH_IF_SUPPORTED`, tests
registered with `add_test(NAME ... COMMAND ...)`, and `Queue`'s buckets aligned
for their elements.

## Behavior

- `emcmake cmake` configures a web build of Game Bits, or of a project built on
  it, with the Emscripten SDK that `tools/install-emsdk.sh` installs (7.0.1,
  CI's `EMSDK_VERSION`). It is built and tested with the same commands as any
  other build. A project needs nothing web-specific in its CMake.
- A web build is either without threads, the default, or with them
  (`-DGB_WEB_THREADS=ON`). One build can't be both, so each is a build tree of
  its own (`out/build/web-Debug` and `out/build/web-threads-Debug`). A build
  without threads runs anywhere, including inside a Claude artifact. A build
  with threads tests code that uses threads as WebAssembly, under Node, but in
  a browser it would only run on a page served with cross-origin isolation
  headers, so no page is built or checked with them (the backlog's *Threads in
  the browser*).
- Every library builds for the web except `gb_render_vulkan`,
  `gb_render_vulkan_sdl`, `gb_job`, and `gb_profile`. There is no Vulkan in a
  browser, the job system needs fibers, and the profiler the x86 timestamp
  counter (`cpu_ticks.h`, which is left out of `gb_thread` with it). No other
  library or example uses `gb_job` or `gb_profile` (the backlog's *Jobs on the
  web* and *Profiles on the web*). Only a web build has `gb_render_webgpu`
  (*WebGPU render backend*).
- `ctest` runs each test program under Node. Tests that need what the web
  doesn't have are skipped there: death tests, the tests that need a file name
  that isn't UTF-8, and in a build without threads, the tests that start
  threads (about 60).
- Each test, and each executable but a windowed one (`gb_add_win_executable`),
  is a program for Node: `<name>.js` beside its `<name>.wasm`, run as
  `"$EMSDK_NODE" <name>.js <args>`, with the machine's own files, environment,
  and arguments, so a command line program works as it does on any platform.
  `templates/cli` builds and runs this way as it is. A windowed program is a
  page instead (*Programs in the browser*).
- `SupportsThreads()` (`gb/thread/thread.h`) says whether threads can be
  created, as `SupportsFibers()` does for fibers. It is false only in a web
  build without threads, where `CreateThread()` logs an error and returns
  null, and `GetMaxConcurrency()` is 1.
- What the web does less of than Windows, as Linux does: there are no fibers,
  threads aren't named or pinned, their cycles aren't counted, and the
  process's memory isn't reported (`GetProcessMemoryBytes()` is empty).
- Local files work under Node as on Linux, permissions included, apart from
  names: Node passes every name through a JavaScript string, and gives a byte
  that isn't UTF-8 as U+FFFD, both in names it lists and names it creates. So
  the web has no name that can't be converted, and a name another program made
  that isn't UTF-8 is listed with U+FFFD in it, which doesn't open it.
- The local time zone comes from the C library's `localtime_r()`, which takes
  its offset from JavaScript's `Date`, as Windows takes it from the OS. Under
  Node, `absl::LocalTimeZone()` would find the machine's zone too (from `TZ`
  or `/etc/localtime`), but in a browser, with neither, it is UTC.
- `absl::Now()` moves once a millisecond on the web, as it reads `Date.now()`.
  `PreciseSleepFor()` ends only once `absl::Now()` says its time has passed,
  and `PreciseSleepUntil()` never spins, as it couldn't wake any closer to a
  clock that coarse. In a build without threads, Emscripten's own sleep spins
  on `performance.now()`, so a sleep there keeps the core busy, under Node and
  in a page alike (the backlog's *Frame limits in a browser* says what that
  does to `Game`'s frame limit).
- CI builds and tests both web builds on every run (`build-web` and
  `build-web-threads`).
- CLAUDE.md's Web and Cloud sessions sections, and README.md's Emscripten and
  Building for the web, give the commands.

## Structure

### Names

- `web_` is the prefix for files that are the web's own, beside `win_`,
  `posix_`, `linux_`, and `gen_`. It names the platform, as the others do,
  where `wasm_` would name the processor and `emscripten_` the toolchain.
  workflow.md's C++ style lists it.
- `GB_WEB_THREADS` is the CMake option for a build with threads.
- `SupportsThreads()` follows `SupportsFibers()` in `gb/thread/fiber.h`.
- `GB_SKIP_WITHOUT_THREADS()` is the line that skips a test where there are no
  threads. `GB_REQUIRE_THREADS()` would read as if it failed the test, and a
  `GB_THREADED_TEST()` in place of `TEST()` would need a form for each of
  GoogleTest's (`TEST_F`, `TEST_P`).

### Emscripten SDK

`tools/install-emsdk.sh <dir> <version>` clones Emscripten's `emsdk`
repository into `<dir>` and has it install and activate `<version>`: the
compiler, its tools, and the Node it runs programs with (24.19 for 7.0.1),
about 1.6 GB. Run again on an existing `<dir>`, it updates the checkout and
installs the version beside the others. Each shell sources
`<dir>/emsdk_env.sh`, as it does the Vulkan SDK's `setup-env.sh`. That puts
`emcmake` on the `PATH` and sets `EMSDK_NODE` to the SDK's Node, but puts that
Node on the `PATH` only where there is no `node` already. So `node` can be
another Node, while `emcmake` gives CMake the SDK's as the emulator `ctest`
runs tests with, and the docs run a program with `"$EMSDK_NODE"`, the same Node
as `ctest`'s.

The `game-bits` cloud environment installs it in `/opt/emsdk`. Emscripten
compiles the system libraries a build needs into its own cache inside the SDK,
which is root's there, so a session configures and builds a web tree as root,
and only runs its tests as an ordinary user. A web build is only checked on
Linux. Emscripten also runs on Windows, where its own instructions install it,
but nothing here checks that.

### Build

`emcmake cmake` sets CMake's toolchain file, which defines `EMSCRIPTEN`. The
root `CMakeLists.txt` and `CMake/GameBitsTargetCommands.cmake` do the rest:
- With `GB_WEB_THREADS`, everything is compiled and linked with `-pthread`,
  third-party code included, as code compiled without it can't link with code
  compiled with it. `gb_set_target_properties` passes it on from Game Bits'
  libraries, so a project's own targets that use them get it too.
- Abseil's headers use Emscripten's old version macros, which Emscripten 7
  deprecates, and warnings are errors, so `-Wno-deprecated-pragma` is on for
  everything a web build compiles, third-party code included, and Game Bits'
  libraries pass it on. Abseil's own targets turn the warning back on, so
  `gb_web_no_deprecated_pragma()` adds it to them again after their own
  options. Without it, about 550 warnings fill each web build's log. It goes
  with the backlog's *Abseil, GoogleTest, and re2 update*.
- `gb_external_libraries()` defines no `Vulkan` target, whether or not
  `VULKAN_SDK` is set, so the Vulkan libraries are left out as they are on
  Linux without the SDK. `src/gb/CMakeLists.txt` leaves out `gb_job` and
  `gb_profile`, and `src/gb/thread/CMakeLists.txt` the `cpu_ticks` files and
  their tests.
- `gb_set_web_executable_properties()` gives every web executable, a program
  for Node or a page, what both need: it exits with `main()`'s result
  (`-sEXIT_RUNTIME=1`), its memory grows (`-sALLOW_MEMORY_GROWTH=1`, with
  Emscripten's warning that this slows JavaScript's access with threads
  silenced, as programs spend their time in wasm), and its stacks are 1 MiB
  (`-sSTACK_SIZE=1MB`), for `main()` and each thread, as `std::thread` takes no
  size. Emscripten's default is 64 KiB. 1 MiB is Windows' default and the
  smaller of the other platforms', so code that fits there fits here.
- `gb_set_web_program_properties()` makes an executable a program for Node: it
  uses the machine's own files and environment (`-sNODERAWFS=1`), and with
  threads `main()` runs on a thread of its own (`-sPROXY_TO_PTHREAD`), so it can
  start threads and wait for them as on any platform. `gb_set_target_properties`
  uses it for every executable but a windowed one, and `gb_add_test` for every
  test.
- `gb_add_test` registers its test as `add_test(NAME ... COMMAND ...)`, naming
  the target, which CMake runs through the toolchain's emulator (Node) when
  cross-compiling. The older form named a file, which a web build doesn't
  have. In a web build it also sets `SDL_VIDEODRIVER=dummy` for the test (see
  [Tests](#tests)).
- FlatBuffers' `flatc` is built for the web too, as a program for Node, and the
  build runs it under Node, where it reads and writes the machine's files.

Every third-party library builds for the web as it is: Abseil, RE2,
GoogleTest, FlatBuffers, glm, libccd, and SDL2.

### Platform files

The build picks each of these in its module's `CMakeLists.txt`, as for every
platform:
- `gb_base`: `web_local_time.cc` (the zone's current offset from
  `localtime_r()`, as a fixed zone), `web_sleep.cc` (below), and
  `web_frame_wait.cc` (*Programs in the browser*), with `gen_aligned_memory.cc`,
  `gen_process_memory.cc`, and `gen_stdio_file.cc`. `local_time_test.cc`
  checks against `std::chrono::current_zone()`, which Emscripten's standard
  library doesn't have, so a web build has `web_local_time_test.cc`, which
  checks the offset against JavaScript's `Date`, and that it follows `Date`
  rather than the `TZ` variable.
- `gb_file`: `web_platform_file.cc`, whose `GetNonUtf8Name()` is empty, so the
  two tests that need such a name (`CreateWithNonUtf8RootPath` and
  `ListSkipsNonUtf8Names`) are skipped. The rest is `gen_platform_file.cc`, as
  on Linux.
- `gb_thread`: `gen_cpu_topology.cc` and `gen_fiber.cc`, as on Linux, and
  `gen_thread.cc` (on `std::thread`) in a build with threads, or
  `web_thread.cc` without them (below).
- `gb_imgui`: `web_imgui_shaders.cc` (*WebGPU render backend*).

`AllocAligned()` (`gen_aligned_memory.cc`, every platform but Windows) uses
`std::malloc()` for any alignment up to `std::max_align_t`'s, as Emscripten's
`std::aligned_alloc()` returns null for an alignment that isn't a multiple of
a pointer's.

`web_sleep.cc`: `absl::Now()` reads `CLOCK_REALTIME`, which is `Date.now()`, in
whole milliseconds made nanoseconds in a double, so each reading is also off by
up to about 128 ns. `absl::SleepFor()` wakes by `performance.now()`, to the
microsecond. So a sleep of 1 ms that lasted 1.08 ms by `performance.now()`
often read as 999.936 us by `absl::Now()`. `PreciseSleepFor()` sleeps on in
100 us steps until `absl::Now()` says the time has passed, for at most 2 ms, in
case the clock was set back, so a browser that coarsened `Date.now()` beyond
2 ms could still make a sleep read short.

### Threads

```
// Returns true if threads can be created. This is false only in a web build
// without threads, where CreateThread() logs an error and returns null.
bool SupportsThreads();
```

- `web_thread.cc` has only the program's own thread, which `CreateThread()`
  didn't create, so there is never a `Thread` to act on: `CreateThread()`
  logs an error and returns null, `GetMaxConcurrency()` is 1, and nothing can
  be pinned. `GetCpuTopology()` has one core that can't be pinned, and
  `PlaceThreads()` places unpinned threads, as on any platform that can't pin
  them.
- Code that can't work without a thread says so when it is created, with a
  `CHECK` on `SupportsThreads()`, rather than failing inside the standard
  library: `ThreadMessageDispatcher` and `gb_test`'s `ThreadTester`.
  Nothing else a web build builds starts a thread outside its tests.
  `PollingMessageDispatcher`, which both examples use, needs none.
- A mutex or a condition variable works in a build without threads, as there
  is nothing to wait for.
- A test that starts a thread, directly or through the code it tests, begins
  with `GB_SKIP_WITHOUT_THREADS();` (`gb/test/thread_tester.h`), which skips it
  where `SupportsThreads()` is false; a fixture whose every test does may put
  it in `SetUp()` (CLAUDE.md's Conventions). `gb_test` depends on `gb_thread`
  for that, both in tier 0. A test that starts a thread without the line stops
  at a `CHECK`, or aborts in the standard library ("thread constructor
  failed") if it makes a `std::thread` itself, so a missing one is found the
  first time CI runs it in a build without threads.

**Brittleness:** a program that starts a thread works on every other platform
and fails in a web build without threads. The `CHECK`s make that failure name
its cause, and CI catches it in Game Bits itself, but a project only finds out
by building for the web.

### 32 bits

Pointers and `size_t` are 32 bits. `Queue` allocates each bucket's elements
directly after its `Bucket`, whose alignment was a pointer's, which is less
than a `uint64_t` element needs there (`gb_render`'s `MeshPool` failed its
`static_assert`). `Bucket` takes its elements' alignment, where that is more,
and is allocated with `AllocAligned()` where that is more than `std::malloc()`
gives.

### Tests

GoogleTest has no death tests on Emscripten, and defines `EXPECT_DEATH` only
where it does. Its `EXPECT_DEATH_IF_SUPPORTED` runs a death test where there
are death tests and skips it elsewhere, so every death test uses it.
`EXPECT_DEBUG_DEATH` has no such form, so `pilot_test.cc`'s are compiled only
where `GTEST_HAS_DEATH_TEST` is defined, and `sdl_glog_test.cc`'s, which also
check what a release build logs, split on `NDEBUG`. CLAUDE.md's Conventions
say how.

SDL's web video driver needs a browser, so a test that resizes a window fails
under Node (`screen is not defined`, in two of `gb_pilot_sdl_test`'s). SDL's
dummy video driver serves them: `gb_add_test` sets `SDL_VIDEODRIVER=dummy` for
every test in a web build, which a Node program sees in its environment, and
every SDL test passes. A test that resizes a window needs it set by hand when
run directly. SDL's real web driver is checked by running pages (*Programs in
the browser*, and the backlog's *SDL tests in the browser*).

### CI

`.github/actions/emsdk` installs the SDK at the workflow's `EMSDK_VERSION`
with `tools/install-emsdk.sh`, caches it by version and the script's hash
(saved straight after the install, before a build adds Emscripten's compiled
libraries to it), and sets the job's later steps up as `emsdk_env.sh` would.
`build-web` and `build-web-threads`, one matrix job, build Game Bits in Debug
without threads and with them, and run `ctest`, as the runner's ordinary user.
The runner already has CMake, Ninja, and an older Node on its `PATH`, so the
jobs install nothing else, and `ctest` uses the SDK's Node all the same. The
Pages workflow and the other web jobs use the same action (*Programs in the
browser*, *Web demos*).

### Confirmed

- Configuring a web tree takes about 3 minutes, mostly Emscripten compiling
  CMake's feature checks, and a full build (about 850 steps) 3 to 5 more on 4
  cores, for each of the two builds. A CI web job takes about 8 minutes on
  GitHub's 4-core runner. Installing the SDK takes about 15 seconds cold,
  saving it to the cache included (463 MB compressed), and about 5 from the
  cache.
- `templates/cli` builds for the web with and without threads, configured with
  `emcmake cmake` and `GB_DIR`, with no change of its own. Its first build in
  each tree is a full build of Game Bits' libraries (about 715 steps, about 2
  minutes on 4 cores). Under Node (the SDK's 24.19 and a container's 22.23
  alike) a program prints, reads files by absolute and relative paths, sees
  the environment, and exits with the same code as the Linux build. Both web
  trees write to the template's one `bin/`, so each build replaces the
  other's program.
- `gb_parse_test`, whose stack use is deepest, passes with 64 KiB stacks and
  overflows at 16 KiB, in `ParserProgramTest.SelfParse`.
- `CommonProtocolTest.ReadOnlyFile` passes as an ordinary user, in both web
  builds, and fails as root, as on Linux: Node and Emscripten set and report
  permissions as Linux does.
- Abseil says "Symbolization unavailable" once in every test program, as the
  pinned copy needs an Emscripten option that was removed in 4.0.14. It is
  harmless (the backlog's *Abseil, GoogleTest, and re2 update*).
- `gb_file_test` isn't safe to run as several processes at once, on any
  platform, as its temporary folders' names repeat (the backlog's *Unique
  temporary folders in file tests*). As an ordinary user, two of its tests
  leave a read-only folder in the temp folder, on Linux too (*Temp roots with
  read-only folders deleted*).

### Building blocks

- `SupportsThreads()` and `GB_SKIP_WITHOUT_THREADS()`, for code and tests that
  must also work where there are no threads.
- `gb_set_web_executable_properties()` and `gb_set_web_program_properties()`,
  which `gb_set_target_properties` and `gb_add_test` apply, so a project's own
  programs and tests run under Node with no CMake of their own.
- `tools/install-emsdk.sh` and `.github/actions/emsdk`, for any machine or CI
  job that builds Game Bits, or a project on it, for the web.
- The `web_` and `gen_` platform files, for the next thing that differs on the
  web.

## Checks

- Unit tests, which run in every build, the web's two included:
  - `gb_thread_test`: `web_thread_test.cc` checks, in a build without threads,
    that `SupportsThreads()` is false, `CreateThread()` logs an error and
    returns null, and `GetMaxConcurrency()` is 1. In every build,
    `ThreadTest.SupportsThreadsWhereCreateThreadWorks` checks that
    `SupportsThreads()` is true exactly where `CreateThread()` makes a thread.
  - `gb_base_test`: `web_local_time_test.cc`; `sleep_test.cc`, which checks
    sleeps against `absl::Now()` (on several threads at once where there are
    threads); and `AllocatorTest.SystemAllocatorAligns`, for alignments from 1
    to 256.
  - `gb_container_test`: a queue of elements aligned to more than a pointer
    holds them at their alignment.
  - `gb_file_test` and `gb_cli_test`: local files under Node, run as an
    ordinary user.
  - `gb_sdl_test` and `gb_pilot_sdl_test`: under Node with SDL's dummy driver.
- CI's `build-web` and `build-web-threads` build everything and run every test
  program, with and without threads, on every run, as CLAUDE.md's Checks say a
  Linux session does for any change a web build compiles.
- `templates/cli`, built for the web and run under Node, by hand.
