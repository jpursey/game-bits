# Files on the web

A program names the files it reads at run time, its assets, in its CMake with
`gb_pack_assets()`. In a web build, a page gets them packed in one file beside
it (`<name>.data`), which it fetches before `main()` and puts in its file
system, which is in memory. From then on they are ordinary files: every read in
`gb_file` (and so in `gb_resource`, `gb_image`, and ImGui's fonts, which read
through it) returns at once, without threads, as it does elsewhere. On Windows
and Linux, and for a program for Node in a web build, the command only checks
that each named path is there, and the program reads its assets where they
are.

It is for any windowed program built as a page (see *Programs in the
browser*) that reads files: `templates/sdl`, which reads one at startup so
that every CI run of its page checks its assets, and block-world, whose page
*Web demos* publishes. Nothing in `gb_file` or `gb_resource` changed for it.
[Web support](../designs/web_support.md) is the design for the whole project,
with its scope and the decisions every feature shares.

## Behavior

### Naming a program's assets

```
gb_pack_assets(<target> <folder> <path>...)
```

- `<folder>` is the folder the program finds its assets in, relative to the
  current source directory or absolute (such as `"${GB_DIR}/assets"`, so a
  project can name assets that are in Game Bits).
- Each `<path>` is a file or folder in `<folder>`, relative to it. A folder
  packs everything in it.
- It is called after the target is defined, and may be called again for the
  same target, with more paths or other folders. Packing the same folder twice
  is allowed; two different folders of the same name are an error, as they
  would be the same folder in a page.
- On every platform, configuring fails, with a message naming the problem, for
  a target that isn't defined, no paths, a folder that isn't there, a path
  that isn't there, an absolute path, a path with `..` (backslashes are read as
  `/`, so `..\other` fails everywhere), a folder named `dev`, `home`, `proc`,
  `tmp` (which Emscripten's file system already has at its root), or `pilot`
  (which `tools/run-page.js` uses). So a mistake is found on Windows and Linux
  too, not only in a web build.
- Everywhere but a page, that is all it does.

### In a page

- The named files are packed into `<name>.data` in `GB_BIN_DIR`, beside
  `<name>.html`, `.js`, and `.wasm`, when the page is linked. The page is
  linked again whenever a packed file changes, or a file is added to or removed
  from a packed folder. A build with no change does nothing.
- The page fetches `<name>.data` from beside itself (relative to the page's
  address) before `main()`, and `main()` starts once it has arrived and its
  files are made. While it downloads, the page's loading message shows
  Emscripten's progress ("Downloading data... (n/total)"), which *Web demos*
  added.
- Each packed file is at `/<folder's name>/<path>` in the page's file system.
  The page's current folder and its own folder (`SDL_GetBasePath()`) are both
  `/`.
- Packed files can be written, renamed, and deleted, like any file in a page,
  until the page closes. Keeping what a page writes is the backlog's *Saved
  files on the web*.
- If `<name>.data` can't be fetched (such as a page copied or published
  without it), `main()` never starts. The page shows "<title> could not start"
  and the error over its canvas, the console shows the error, and the shell
  sets `gbExit` to its message (such as "Error: 404: .../name.data"), so
  `tools/run-program.sh` fails the run at once, as for an abort.
- A tool's `gbFiles` (the files a tool writes before `main()`, such as a pilot
  script in `/pilot`) still reach a page that packs assets, but can't name a
  packed file: the package's step then fails, and the program doesn't start.
- Names with `@` and spaces in them (`at@name.txt`, `with space`) are packed
  and read back by their names.

### Finding the assets folder

Programs find their assets folder by name, so it is found on every platform
with no code of their own for the web:

| Run | Current folder | Own folder (`SDL_GetBasePath()`) | Assets |
|---|---|---|---|
| On Windows or Linux | where it is run (for `tools/run-program.sh` and `run-program.ps1`, the caller's folder unless given another) | `GB_BIN_DIR` | where they are on disk |
| As a page | `/` | `/` | `/<folder's name>` |

There are two ways in use, each of which works in a page, as the folder above
`/` is `/` itself, so the search ends there:
- **From the program's own folder** (`templates/sdl`): the folder named
  `assets` in `SDL_GetBasePath()` or the nearest folder above it. This finds
  the right folder wherever the program is run from, including from Game Bits'
  root, which has an `assets` folder of its own (as CI runs the template).
  Projects made from the template start with it.
- **From the current folder** (block-world): the same search from the current
  folder, so it works when run from the project's root or from `GB_BIN_DIR`,
  and finds the wrong folder if a folder above that has an `assets` folder of
  its own.

A program that opens its assets relative to its executable's path some other
way, or reads a file it didn't name in `gb_pack_assets()`, works on Windows and
Linux and fails only in a page. It is found the first time the page runs, which
is why CI runs each program's page with a script.

### Sizes and limits

- Configuring warns if a page's assets are more than 15 MB in all (15,000,000
  bytes), as a Claude artifact takes no binary file over that beside its page.
  The page still builds, and works from any web server, such as GitHub Pages.
  `tools/package-artifact.sh` refuses a `.data` over 15 MB. Splitting the
  package so a page in an artifact can have more is the backlog's *Asset
  packages over 15 MB*.
- A Claude artifact serves only standard web media types, and refuses
  `application/octet-stream`. It takes a `.data` as `application/wasm`, which
  `tools/package-artifact.sh` gives it; the package's loader fetches the bytes
  whatever their type.
- GitHub Pages serves a `.data` as `application/octet-stream`, and gzips it
  once it is big enough: block-world's 340,892 byte `.data` is sent as 243,522
  bytes, and the template's 65 byte one uncompressed.
- block-world packs only the files it reads, three fonts and
  `textures/block.png`, with the fonts' licenses: 340,892 bytes. The whole
  `fonts` and `textures` folders would be 2,665,844, mostly fonts it doesn't
  use.

## Structure

### gb_pack_assets

`gb_pack_assets()` is in `CMake/GameBitsTargetCommands.cmake`, beside
`gb_embed_data()` and `gb_embed_shader()`, so every project that uses Game
Bits' CMake commands has it. Its comment there is its reference. The name says
what a web build does with the files (verb, then what, as its neighbors do);
`gb_add_assets()` would read as creating a target, as the `gb_add_*` commands
do. "Assets" is what README.md, block-world (`asset:`), and the `assets/`
folder already call them; "package" is Emscripten's word for `<name>.data`
(its file packager's), used only for that file.

- It checks its arguments on every platform, then returns unless the target is
  a page, which it tells by the `.html` suffix `gb_set_web_page_properties()`
  gives a windowed executable in a web build.
- For a page, it adds one link option for each path,
  `--preload-file <folder>/<path>@/<name>/<path>`, with each `@` in either
  written `@@`, as Emscripten reads `@` as the separator. Emscripten's linker
  runs its file packager on them, which writes `<name>.data` (the files' bytes,
  one after another) and puts the code that fetches it in `<name>.js` (6.5 KB
  of it). That code adds a step to `Module.preRun` that waits for the fetch and
  makes each file, and holds `main()` back until it is done (Emscripten's run
  dependencies). The files are views of the fetched bytes, in JavaScript's
  memory rather than the program's, until a read copies them in.
- Every packed file is in the target's `LINK_DEPENDS`, so changing one relinks
  the page. A packed folder's files are found with `file(GLOB_RECURSE ...
  CONFIGURE_DEPENDS)`, so Ninja checks for new or removed files on each build.
  Removing a file, or adding one older than the page (`cp -p`), changes no
  file the page depends on, so it also keeps a list of the packed files in the
  build tree (`<target>_packed_assets.txt`), written only when it changes,
  which the page depends on too.
- The total is summed with `file(SIZE)` as it configures, which is exactly the
  size of `<name>.data`, as the packager adds nothing between files. Paths
  that overlap (a folder and a file in it, or a folder named twice) are counted
  once, as they are packed once. The warning comes from the call that takes
  the total over 15 MB.
- It doesn't need threads, and works the same in a build with them: the fetch
  is the browser's, before `main()`, and every read after it is from memory.

### The shell

`CMake/GameBitsShell.html`, the page around every program (see *Programs in
the browser*), works with a package:
- Its `Module.preRun` is a list, with its own step (writing a tool's `gbFiles`)
  in it, as the package's loader adds its step with `Module.preRun.push()`; a
  function there would fail with "is not a function" and leave the packed
  files out. The shell's step runs first, then the package's.
- The package's loader fetches it with nothing to catch a failure, so a failed
  fetch is a promise rejection nothing handles. Until `onRuntimeInitialized`,
  just before `main()`, the shell takes any unhandled rejection as the
  program's end (nothing else in a page's start leaves one), sets `gbExit` to
  its message, and shows it over the canvas. After that, rejections are left to
  the browser.

### Why --preload-file

Four ways for files to be in a page's file system before `main()` were tried
with scratch pages:
- **`--preload-file` (used).** The `.wasm` doesn't grow, the files are in
  JavaScript's memory until read, and the page and its package are separate
  files, each held to an artifact's 15 MB on its own. It needs nothing beyond
  the Emscripten SDK.
- **`--embed-file`** builds the files into the `.wasm`, which grows by their
  size and counts them against its own 15 MB in an artifact, and keeps them in
  the program's memory for as long as it runs. It loads no faster.
- **Emscripten's file packager, run by the build** as a custom command, with
  its loader given to the page with `--pre-js`, does what `--preload-file`
  does with more to keep. It is what *Asset packages over 15 MB* needs, to
  make several packages for one page.
- **Fetching each file in the shell's `preRun`**, from a list the build writes,
  would be Game Bits' own loader doing what the packager does, with one request
  for each file, and an artifact takes at most 255 files in a publish.

Emscripten can also pack with LZ4 (`--lz4`), keeping the bytes compressed in
memory and decompressing each read. Nothing needs it: GitHub Pages compresses
the `.data` on the wire, and a texture already compressed gains nothing.

### gb_file and gb_resource

Nothing changed. A page's file system is Emscripten's in-memory one, which
`std::filesystem` and the C library reach directly, so `LocalFileProtocol`
lists, reads, queries, and writes packed files as it does any file, and a
protocol from `CreateOsRoot()` (as in `CreateCliFileSystem()`) opens
`assets/...` relative to `/`. `ResourceSystem` and `LoadImage()` read through
`FileSystem`, and ImGui's fonts through `ImFileOpen()`, which opens them in the
context's `FileSystem`, so each reads a packed file at once.

### Programs

- **`templates/sdl`** has `assets/welcome.txt`, packed with
  `gb_pack_assets(sdl_template "${CURRENT_DIR}/assets" welcome.txt)` in its
  `src/CMakeLists.txt`. `SdlTemplate::InitAssets()`, in `src/main.cc`, finds
  the `assets` folder from `SDL_GetBasePath()` (`FindFolderAbove()`), registers
  it as the `asset` protocol of a `FileSystem` the game keeps, reads
  `asset:/welcome.txt`, and logs it; `Init()` fails if it can't, so the
  program exits with an error. That `FileSystem` is the game's own, not the
  one in its context, which `main()` made for the command line's paths, so a
  game gives it to the systems that read its files. `templates/README.md`'s
  Assets section tells a project how to name its own, and to serve and publish
  `<name>.data` with the page.
- **block-world** reads its fonts (through ImGui) and `textures/block.png`
  from Game Bits' `assets` folder, which `BlockWorld::InitFileSystem()` finds
  from its current folder, and packs just those files and the fonts' licenses
  (see [Sizes and limits](#sizes-and-limits)). Its shaders are embedded with
  `gb_embed_shader()` (*Web demos*), so it packs none. It writes its ImGui
  layout to `game:/block-world-ui.ini`, which in a page is in memory.
- **render-check** reads no files: its shaders are embedded. It doesn't call
  `gb_pack_assets()`.

### Confirmed

Measured with scratch pages built with Emscripten 7.0.1 at `-O2`, served from
the local disk by Playwright in headless Chromium 158, so the times are the
browser's own work (on a network, fetching the bytes is most of it, the same
for every form):

| Packed | `.wasm` | `.data` | `main()` started (ms after the page opened) | Every file read |
|---|---|---|---|---|
| Nothing | 40,215 | | 94 to 121 | |
| `--preload-file`, 2.7 MB (30 files) | 40,215 | 2,665,844 | 146 to 176 | 4.3 to 7.2 ms |
| `--preload-file`, 16.6 MB | 40,215 | 16,565,666 | 556 to 707 | 6.1 to 7.3 ms |
| `--embed-file`, 2.7 MB | 2,705,056 | | 171 to 199 | 3.6 to 7.0 ms |
| `--embed-file`, 16.6 MB | 16,605,063 | | 581 to 619 | 5.3 to 6.2 ms |

- A Debug page packing 2.7 MB, through `LocalFileProtocol`, listed all 30
  files, read each with the size `GetPathInfo()` gave, loaded a PNG with
  `LoadImage()`, and wrote a new file, in 37 to 56 ms in all. Touching a packed
  file relinked it in 0.9 s.
- A page with a 15,500,000 byte package warns as it configures, builds, and
  runs, its loading message counting up to "(15500000/15500000)".
- A page whose `.data` is missing ends its `tools/run-program.sh` run in about
  a second, with the 404 in its log.
- A Claude artifact of the template's page, with its `.data` as
  `application/wasm`, runs in Chrome and logs the packed welcome text; one of
  block-world's took its 340,892 byte `.data` the same way (*Web demos*).

### Building blocks

- `gb_pack_assets()`, for any program in Game Bits or a project built on it
  that reads files at run time.
- `templates/sdl`'s `FindFolderAbove()` and `InitAssets()`, the way to find an
  assets folder that works however a program is run, on every platform. It is
  a copy in each program for now; the backlog's *Assets folder found by
  gb_file* would make it one function.
- The shell's `gbExit` on a page that can't start, which `tools/run-page.js`
  (and so `tools/run-program.sh` and CI) reports at once rather than at a
  timeout.

## Checks

- Every CI run of the template's page checks its assets: `build-web-template`
  runs it in headless Chromium (as built in Debug, and packaged with
  `tools/package-artifact.sh` in Release) and checks its log for the welcome
  text. `build-templates-linux` does the same for the Linux build, run from
  Game Bits' root, which checks it finds its own `assets` folder, not Game
  Bits'.
- `build-block-world-web` runs block-world's page, with its packed fonts and
  texture, as built and as packaged (*Web demos*), and the Pages workflow
  publishes each page with its `.data`.
- `gb_pack_assets()`'s own checks (each configure error above, relinking on a
  change, the warning over 15 MB) have no automated test: they were checked by
  hand, with scratch projects, on Linux and in web builds with and without
  threads.
