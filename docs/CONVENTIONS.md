# Conventions — layout, naming, build

Scope: the Abyssal workspace (`AbyssalEngine/`) and this repository. Phase A
(layout only) applied these rules to the file and folder names and to the build
files; code-level renaming is left for later phases.

## 1. Workspace layout

```
AbyssalEngine/                    workspace root (NOT a git repo)
├── apps/<NN>_<Name>/             games (one git repo each)
│   ├── src/shaders/              tracked GLSL (*.vert, *.frag)
│   ├── res/shaders/              generated *.spv (gitignored; glslangValidator)
│   └── bld/Makefile_shaders      app shader compile rules
├── abyssal-engine/               this repo
│   ├── engine/                   core engine library (no platform code, no shaders)
│   │   ├── src/                  sources + headers side by side (include root), see section 3
│   │   ├── tst/  res/  etc/  lib/  bld/
│   │   ├── Makefile  build_win.sh  CMakeLists.txt
│   ├── platform/
│   │   ├── glfw/                 PC runtime: src/ (platform layer), demo/ (demo entry + GLSL),
│   │   │                         res/shaders/*.spv (generated), CMakeLists.txt
│   │   └── android/              Android runtime: src/ (C/C++), java/ (Kotlin glue), CMakeLists.txt + Gradle project
│   ├── launcher/                 GTK4 launcher, independent of the engine
│   ├── docs/                     contract between modules (engine-contract.md), this file
│   ├── Makefile  CMakeLists.txt  top-level dispatchers
├── libs/<name>/                  reusable internal C libraries (c_utils, vulkan_utils)
├── third_party/                  external code that we build/install (catch2, inih-r61, sqlite)
├── tools/                        game creation tools; tools/archive/ = obsolete files kept for reference
├── Makefile  CMakeLists.txt      workspace-level entry points
```

External dependencies: system libraries (GLFW, Vulkan, OpenAL, cairo...) come
from MSYS2 through pkg-config; catch2, inih and sqlite live in the workspace
`third_party/` and are consumed **installed** (`make install` in each
third_party directory, into the MSYS2 `/usr/local` prefix, or `make third-party` at the
workspace root). No repository vendors a copy of them (no `enc/`, `e_libs/`).
**Exception (Mission 0010, user decision):** `engine/src/audio/device/vendor/miniaudio.h` (single header, MIT-0 /
Unlicense, pinned version, upstream hashes and local patches in `engine/src/audio/device/README.md`, unmodified
`LICENSE` kept next to it), compiled only by `audio_device.c`. Any other vendored library needs a user decision.
Android uses the NDK headers (Vulkan) and Gradle prefab packages.
**glslangValidator** (MSYS2 package `mingw-w64-ucrt-x86_64-glslang`) is required
to compile app and platform-demo GLSL to SPIR-V.

Dependency rules: `engine` depends on no platform; `platform/*` depend on
`engine`; `launcher` depends on neither and talks to the engine only through
`docs/engine-contract.md` (config file + command line). Shader **code** belongs
to the app (or platform demo); the engine only consumes shader descriptions
(stage + SPIR-V + entry point) at create.

## 2. Git repositories

One repo per component (no monorepo). `launcher/` and `platform/android/` are
**independent nested repositories** (their own `.git`, full history kept), listed
in this repo's `.gitignore`. Run git commands inside the directory of the repo
you change. Branches: `agent/<profile>/<topic>`; never work on `main`/`master`.

**Line endings (all eight workspace repos, Mission 0006).** Own text files are UTF-8 with **LF in
the repository and in the working tree**; `.bat`/`.cmd` are CRLF in the working tree (cmd.exe), LF in
the index; binaries (`dll`, `so`, `a`, `exe`, `spv`, `png`, `ogg`, `otf`, `ttf`, `mo`, `jar`,
`keystore`...) are `binary`. Each repo's `.gitattributes` enforces it (`* text=auto eol=lf` + explicit
lists), so `core.autocrlf` no longer changes what is checked out for these files. Exceptions, stored
exactly as committed (`-text`): vendored third-party trees (`enc/**`, `src/e_libs/**` in the libs/apps)
and generated `graphify-out/**` (documentalist scope). Recommended setting, per clone:
`git config core.autocrlf false` (local config, never the global one): the attributes already decide,
and `false` keeps the eight repos consistent (some had `true`, some `false`) and avoids the "LF will be
replaced by CRLF" warnings on any path a future `.gitattributes` edit forgets. Check a repo with `git ls-files --eol`:
`i/crlf` must only appear on `-text` paths, and `w/crlf` only on `.bat`/`.cmd` and `-text` paths. An
old checkout keeps CRLF on disk for files the normalization did not rewrite (a CRLF shell script then
breaks bash): first prove the file has no content change (`git diff --ignore-cr-at-eol --exit-code`
returns 0), then delete it and `git checkout -- <file>` to rewrite it with LF. `git add -u` only hides
the noise from `git status` and leaves CRLF on disk.

## 3. Module directory names

Every C module uses the same short names:

| Dir        | Content |
|------------|---------|
| `src/`     | sources **and their headers** (each `.h` next to its `.c`), one sub-folder per responsibility; `src/` is the only include root (`-I src`), includes are written `"<area>/<file>.h"`; `src/main.c` only for an executable entry point |
| `tst/`     | tests: plain C tests `0NN_test_<subject>.c` with NN >= 10 (engine 011–059; platform/glfw 010–058), built by `unit_tests` and registered in `ctest`; Catch2 suite tests `00N_test_<subject>.cpp` with N < 10 (engine 000-006); scratch output in `tst/out/` (ignored) |
| `bld/`     | Makefile fragments `Makefile_<section>` (apps may have `Makefile_shaders`; the engine no longer has one) |
| `res/`     | runtime resources; `etc/` runtime configuration (`config.ini`). App/demo `res/shaders/*.spv` are **generated**, not tracked |
| `obj/` `bin/` `lib/` | build outputs (ignored, except tracked runtime DLLs in `lib/dll/`) |
| `docs/`    | documentation |

No separate `include/` directory. A **public** header (the one installed for
consumers) lives in `src/api/` next to its `.c`. Install rules (engine installs
**no data**; there is no `share/abyssal_engine`):

* `engine/src/api/engine.h` -> `<prefix>/include/abyssal_engine/engine.h`, plus
  `core/return_codes.h` under `<prefix>/include/abyssal_engine/core/` and
  `core/exceptions/*_exceptions.h` under `<prefix>/include/abyssal_engine/core/exceptions/`
* `platform/glfw/src/api/platform_glfw.h` ->
  `<prefix>/include/abyssal_platform_glfw/platform_glfw.h`
* libraries under `<prefix>/lib/`, pkg-config under `<prefix>/lib/pkgconfig/`
* install **deletes** a stale `<prefix>/share/abyssal_engine` tree if one remains
  from older engine versions that shipped default `.spv` files
* `launcher/src/api/launcher_api.h` ->
  `<prefix>/include/abyssal_launcher/abyssal_launcher_api.h` (launcher unchanged)

In-tree includes: inside the engine, `"api/engine.h"` (and `"core/..."`);
platform code includes `"engine.h"` with include dirs `engine/src` +
`engine/src/api`. Consumers of the installed layout write
`#include <abyssal_engine/engine.h>` (pkg-config
`Cflags: -I${prefix}/include -I${prefix}/include/abyssal_engine`).

Exception: `libs/c_utils` and `libs/vulkan_utils` keep `inc/` (frozen).

### Where shaders live

| Owner | Tracked GLSL | Generated SPIR-V | Build |
|---|---|---|---|
| Game app (`apps/<NN>_…`) | `src/shaders/*.vert`, `*.frag` | `res/shaders/*.spv` (gitignored) | app `bld/Makefile_shaders` / glslangValidator |
| Platform demo | `platform/glfw/demo/shaders/*` | `platform/glfw/res/shaders/*.spv` (gitignored) | platform Makefile `shaders` target / CMake `abyssal_glfw_demo_shaders` |
| Engine | **none** (removed) | **none** | engine does not compile or install shaders |

Rationale: one source of truth (GLSL); no stale committed `.spv` in the engine.
The host loads SPIR-V (PC: `abyssal_platform_glfw_load_shaders`; Android:
`AAssetManager`) and passes one `abyssal_engine_shader_desc` per SPIR-V module
in the description given to `abyssal_engine_create_graphics_pipeline` (the
application's `init` callback, engine API v10).
See §6 for the full SPIR-V build policy (tools, missing-tool behaviour, gitignore).

Source trees (headers beside sources):

```
engine/src/
├── api/              public API: engine.{c,h} (installed as abyssal_engine/engine.h)
├── core/             engine_core, timing, threads_manager, return_codes, engine_buffers (S4), engine_assets (S8, asset layer), engine_audio (mixer owner side)
│   ├── exceptions/   *_exceptions.h X-macro status tables (engine_exceptions.h,
│   │                 graphics_description_exceptions.h, frame_exceptions.h,
│   │                 gpu_resource_exceptions.h: aggregated last, in that order)
│   └── frame/        engine_frame (frame state machine of the v10 primitives)
├── events/           event_queue (pending input)
├── memory/           allocator (host allocator hook + default), memory_accounting, arena (carves the central state)
├── audio/            audio_mixer (render side of the software mixer: no device, no lock, no allocation)
├── rendering/
│   ├── renderer.h
│   ├── cmd/          command_encoder (validates and translates each command, no list)
│   ├── description/  shader_description, pipeline_layout_description, vertex_input_description,
│   │                 pipeline_state_description, graphics_pipeline_description, buffer_description
│   │                 (pure validation of the app descriptions, deep copy of a pipeline description)
│   ├── pipeline/     pipeline_store (run-time pipelines in a resource pool, 64-bit handles)
│   ├── buffer/       buffer_store (run-time buffers in a resource pool, upload records, DYNAMIC dirty list)
│   ├── texture/      texture_store, sampler_store (run-time textures / samplers in resource pools, upload records)
│   ├── binding/      set_layout_cache (set layouts shared by content), binding_set_store, descriptor_pool_plan
│   │                 (pool capacity arithmetic), transient_ring (ring arithmetic)
│   ├── gpu_memory/   gpu_alloc (engine GPU memory allocator, pure, behind the gpu_memory_backend seam)
│   ├── vulkan/       vulkan_renderer (state + lifecycle; renderer/: instance, device, swapchain, pipelines, frame, commands), vulkan_rendering (the only classic VkRenderPass code: swapchain pass, pass and framebuffer cache, barriers), vulkan_graphics_pipeline
│   │                 (the single build path of a pipeline), vulkan_shader (modules + stages),
│   │                 vulkan_pipeline_layout (set layouts + pipeline layout), vulkan_vertex_input
│   │                 (pure translation of the vertex input state), vulkan_pipeline_state (pure
│   │                 translation of the fixed-function states), vulkan_gpu_memory (backend of the GPU
│   │                 allocator), vulkan_buffer (VkBuffer + memory per buffer kind)
│   └── gpu/          gpu_selection (pure GPU id parsing/selection)
└── resources/        resource manager (internal, synchronous; Phase 3 CPU loaders)
    ├── resource_types.h   shared vocabulary (ids, types, states, flags, allocator, log sink)
    ├── fs/                file_system.h (file access vtable), posix_file_system (reference stdio + dirent impl)
    ├── registry/          asset_registry (declare/lookup, manifest, DEV scan)
    ├── manager/           resource_manager (+ resource_cache, resource_deps, resource_manager_internal.h)
    ├── loader/            resource_loader.h (vtable + payloads), loader_text, loader_data (portable)
    │   ├── shader/        loader_shader, spirv_module (portable, no library)
    │   ├── font/          loader_font (FreeType)
    │   ├── png/           loader_image (libpng)
    │   ├── ogg/           loader_audio (vorbisfile)
    │   └── builtin/       resource_builtin_loaders (registers the six built-in loaders)
    ├── assets/            asset_formats (raw texture/mesh file parsers, content sniffing), asset_codecs (PC: PNG, Ogg) or asset_codecs_none (other builds), chosen by the build file
    └── placeholder/       resource_placeholders (per-type placeholder table)
platform/glfw/
├── src/
│   ├── api/          platform_glfw.{c,h}
│   ├── window/       glfw_window, glfw_surface
│   ├── input/        glfw_input
│   ├── config/       config + cli (INI/CLI -> abyssal_engine_settings)
│   ├── resources/    file_loader (read_file, load_shaders: N files -> shader descriptions)
│   └── runtime/      glfw_main (abyssal_platform_glfw_run_app)
├── demo/
│   ├── main.c        generic demo entry point (run_app + the scene callbacks)
│   ├── triangle_scene.c/.h  the demo application (simulation, pipeline, draws)
│   └── shaders/      GLSL owned by the demo
├── res/shaders/      generated *.spv (gitignored)
└── tst/              010_test_config_cli, 020_test_glfw_input, ...
platform/android/src/   (nested repo; Vulkan host of the same engine.h API)
├── android_bridge.c      android_main, lifecycle -> engine events, frame loop
├── android_surface.c/.h  VK_KHR_surface + android_surface, vkCreateAndroidSurfaceKHR
├── android_input.c/.h    key/pointer -> abyssal_engine_event (unit-tested on PC)
├── android_app.h         abyssal_android_app: the symbol the application provides (its engine callbacks)
├── android_assets.c/.h   SPIR-V from APK assets (AAssetManager) -> shader descriptions -> create_graphics_pipeline
└── android_stdio.c/.h    Debug: stdout/stderr -> logcat
launcher/src/
├── api/              public API: launcher_api.{c,h} (installed as abyssal_launcher/abyssal_launcher_api.h)
├── core/             engine_spawn, gpu_list, ini_file, launcher_state, paths, theme
├── ui/               app (GtkApplication), main_window, configuration_window,
│                     about_window, center_window + launcher_ui.h umbrella header
├── resources/        launcher.gresource.xml, *.ui, default.css
├── locales/          <lang>.po launcher translations (domain abyssal_launcher)
└── main.c            launcher executable entry point
```

`memory/`, `events/` hold the phase B code (memory arena, pending input queue). The
former `simulation/` (demo simulation, render extracts) left the engine with API v10: it
is application code (apps, demos) and a test fixture (`engine/tst/fixture/`). The former `engine/src/rendering/shaders/`
tree and `engine/bld/Makefile_shaders` were removed with API v3.

## 4. File naming

- `snake_case` for every C/C++ file and folder.
- No `abyssal_` (or other project/brand) prefix in **file or folder names**: the
  repository already says which project it is. The name states the
  responsibility, so a file title is clear on its own: `audio_mixer.c`,
  `vulkan_renderer.c`, `main_window.c`, `configuration_window.c`.
- Public API sources are `src/api/<module>.{c,h}` for the engine and platform
  (`engine`, `platform_glfw`); the launcher keeps `launcher_api`. Only the
  *installed* path is namespaced (`include/abyssal_engine/engine.h`,
  `include/abyssal_platform_glfw/platform_glfw.h`,
  `include/abyssal_launcher/abyssal_launcher_api.h`).
- The rule covers file names only: library names (`libabyssal_engine`),
  pkg-config names, executable names, installed include paths and code symbols
  (functions, types, macros) keep the `abyssal_`/`Abyssal` prefix ONLY when application-visible (installed headers: `abyssal_engine_*`, `abyssal_platform_glfw_*`, `abyssal_launcher_*`); engine-internal symbols use short module names without the project prefix (`engine_arena_push`, `renderer_render`, `resource_request`).
- One responsibility per file; error codes stay in `return_codes.h` and the
  `*_exceptions.h` X-macro tables.
- Generated files never go into the source tree with CMake (build tree only).
  Generated `*.spv` stay under `res/shaders/` (gitignored), never committed.

## 5. Build files

Each module has **both** a `Makefile` (+ `bld/Makefile_*`, + `build_win.sh` for
MSYS2 UCRT64) and a `CMakeLists.txt`. They must list the same sources and flags.

- Makefile: `MODE=debug|release`, dirs `SDIR IDIR ODIR TDIR LDIR`, targets
  `all build rebuild clean install uninstall`, tests via `unit_tests` / `check`.
- CMake: one independent target per artefact, prefixed with the module name
  (`abyssal_engine`, `abyssal_glfw_demo`, `abyssal_glfw_demo_shaders`,
  `abyssal_launcher*`); default build type Debug; tests registered with
  `add_test` (run `ctest`).
- `abyssal_engine` never includes or links GLFW (checked by
  `tst/check_glfw_free.sh`); `platform/glfw` does.
- Locally installed libraries are found under `ABYSSAL_LOCAL_PREFIX`
  (default derived, never a literal: env `ABYSSAL_LOCAL_PREFIX`, else `cygpath -m /usr/local`, else
  `<msys root>/usr/local` next to the compiler, else `CMAKE_INSTALL_PREFIX`), the same prefix as
  `build_win.sh` / `make install`.

```
(cd engine && ./build_win.sh && ./build_win.sh unit_tests && ./build_win.sh install)
(cd platform/glfw && ./build_win.sh && ./build_win.sh unit_tests && ./build_win.sh install)
(cd launcher && ./build_win.sh && ./build_win.sh check && ./build_win.sh install)
cmake -S . -B build -G Ninja && cmake --build build && ctest --test-dir build
```

**Quality Gate: Debug AND Release, one versioned script.** Optimisation changes what the tests observe
(a Release-only failure once hid in test 016), so the gate runs both configurations, warnings as errors,
GPU tests with the validation layer. Run it from the repository root (any bash, see below):

```
engine/tst/run_gate.sh                       # or: make -C engine gate
GATE_REQUIRE_GPU=1 GATE_UBSAN=1 GATE_HARDENING=1 GATE_LAUNCHER=1 engine/tst/run_gate.sh   # full gate
GATE_LANES="cmake-release checks" engine/tst/run_gate.sh                   # a subset
engine/tst/run_gate.sh GATE_REQUIRE_GPU=1 GATE_UBSAN=1                    # settings as arguments
ABYSSAL_STEAM_AUDIO_LIBRARY_DIR=<sdk>/lib/windows-x64 GATE_REQUIRE_GPU=1 ... engine/tst/run_gate.sh   # with the Steam Audio SDK lane
```

`NAME=VALUE` arguments (`GATE_*`, `ABYSSAL_*`, `VK_*`, `VULKAN_*`, `MSYS2_ROOT` only) are exported exactly
like the variables; anything else is refused (exit 2).

Lanes, in order, stopping at the first failure:

| Lane | What |
|---|---|
| `cmake-debug` / `cmake-release` | `cmake -DCMAKE_BUILD_TYPE=Debug` / `Release`, `-DABYSSAL_WERROR=ON`, full build + `ctest -V` |
| `make-debug` / `make-release` | engine `clean clean_all_tests`, then `MODE=debug` / `release`, `WERROR=1`, lib + `unit_tests` |
| `checks` | `tst/check_glfw_free.sh` + `tst/check_frame_alloc.sh` + `tst/check_validation_filter.sh` (fixture self-test of the validation-message scanner) + `tst/check_gate_rules.sh` (self-test of `tst/gate_rules.sh`: optional-SDK skip verdicts, `NAME=VALUE` arguments, stripped-environment refusal end to end on Windows) + `tst/check_helper_copy.sh` (byte-exact launcher, apps/00 and apps/01 copies of `msys2_env.sh`; SKIP per missing checkout, `ABYSSAL_LAUNCHER_DIR` / `ABYSSAL_APPS_DIR`) |
| `ubsan` (`GATE_UBSAN=1`) | CMake Debug `-DABYSSAL_SANITIZE=ubsan` (trap mode) + ctest |
| `cmake-hardening` / `make-hardening` (`GATE_HARDENING=1`) | CMake Release `-DABYSSAL_SANITIZE=hardening` + ctest; Makefile `MODE=release SANITIZE=hardening WERROR=1` lib + `unit_tests` |
| `launcher` (`GATE_LAUNCHER=1`) | launcher Makefile `clean`, `build`, `check` (unit tests against the stub engine), 0 warnings; `GATE_LAUNCHER=1` also builds and tests the nested launcher in the CMake lanes (`-DABYSSAL_BUILD_LAUNCHER=ON`, OFF otherwise so the engine gate does not need gtk4) |

Build lanes assert **0 compiler warnings** and report test skips. CMake lanes scan `ctest -V` and
fresh engine/GLFW test captures with `tst/gate_validation_scan.awk`: a message is the `validation layer:`
line plus its detail lines (hints, `The Vulkan spec states: ... VUID-...`, object lists); in a capture the
complete message must match the allow-list of its negative-control test (summary, allowed detail lines and
exactly the pinned VUID), so the same summary with another VUID fails the lane. CTest shows only the summary
line: it is accepted only when the capture of the same negative control was scanned too. The counts are
messages, not unique callbacks (CTest may also print an excerpt from a capture). Makefile lanes run engine tests only: any `validation layer:` line in the `unit_tests`
output or its captured logs fails the lane.

With `GATE_REQUIRE_GPU=1`, the gate uses the Vulkan loader before running any lane (including on
Linux) to create an instance with `VK_LAYER_KHRONOS_validation` and enumerate physical devices.
This uses the existing Vulkan build dependencies, not `vulkaninfo`. The test lanes still fail on
skips (e.g. no window system or usable test device). Two skips are allowed (rules in
`tst/gate_rules.sh`, self-tested by `tst/check_gate_rules.sh`); the gate reports them but does not fail:

- platform-only: the known Win32-only engine fault test (`059`) on non-Windows hosts;
- optional SDK: the Steam Audio test `071` (`abyssal_engine_steam_audio_tests`, CMake lanes only, the
  Makefile lanes do not build it) exits 77 when the Steam Audio library is absent. The skip is allowed
  only when no library directory was configured (`ABYSSAL_STEAM_AUDIO_LIBRARY_DIR` neither exported nor in
  the CMake cache) and 071 printed its `library absent` line; the summary then says `Steam Audio SDK lane
  (071) SKIPPED - SDK absent ... the real-SDK cases did NOT run`, also on the `GATE: PASS` line. With a
  configured directory 071 is required: a skip, a missing library or a failure fails the gate. A gate
  that must cover the real SDK exports `ABYSSAL_STEAM_AUDIO_LIBRARY_DIR=<sdk>/lib/windows-x64`.

The script ends with a summary table (counts, durations) and `GATE: PASS` / `GATE: FAIL - <lane>:
<reason>`, exit code 0 / 1 (2: environment error). Build trees and logs go to `build-gate/`
(`GATE_OUT`, gitignored by `build-*/`); `GATE_KEEP_BUILD=1` reuses the CMake trees and `GATE_JOBS=N`
sets the parallelism. On MSYS2, `VK_ADD_LAYER_PATH` defaults to `$MSYSTEM_PREFIX/bin` when the layer
manifest is there; the loader resolves the layer on all platforms.

CMake Release is `-O3 -DNDEBUG`, Makefile `MODE=release` is `-O2 -DNDEBUG`. The Makefile shares
`obj/` between modes: `clean` before switching mode (the gate does). `unit_tests` also runs
`check_glfw_free` and `check_frame_alloc`.

**Windows shells (MSYS2 UCRT64 only).** `engine/build_win.sh`, `engine/tst/run_gate.sh`,
`platform/glfw/build_win.sh`, `platform/glfw/tst/run_gpu_set.sh` and `launcher/build_win.sh` source
`engine/bld/msys2_env.sh`. The launcher is an independent repository that must build alone, so it keeps
a verbatim copy in `launcher/bld/` instead of reaching into the engine tree; the gate `checks` lane
(`engine/tst/check_helper_copy.sh`, launcher found at `<engine repo>/launcher` or `ABYSSAL_LAUNCHER_DIR`)
fails when the two copies differ: edit the engine file, then copy it. Git for Windows' bash has its own `cygpath` but no UCRT64 toolchain nor MSYS2
`/usr/local`: a build started there used to go on silently and miss `vulkan_utils.h`. Now:

- genuine MSYS2 UCRT64 shell (`MSYSTEM=UCRT64`, `MSYSTEM_PREFIX` set, `/usr/bin/pacman` present,
  `gcc` and `pkg-config` from `$MSYSTEM_PREFIX/bin`): runs as is (a missing toolchain is reported with
  the `pacman -S` line to run);
- any other bash on Windows (Git Bash, MSYS2 MSYS/MINGW64...): re-executes the script with its arguments
  in `<msys2>/usr/bin/bash.exe -lc` with `MSYSTEM=UCRT64`, same working directory. The MSYS2 root is
  derived, never written: `MSYS2_ROOT`, else the shell's own root when it is MSYS2, else the parent chain
  of `pacman`/`gcc` (`command -v`, `where.exe`), else the parent chain of the script and of the current
  directory. The two msys runtimes do not share the environment: only `GATE_*`, `ABYSSAL_*`, `VK_*`,
  `VULKAN_*` and `MSYS2_ROOT` are forwarded (never `MSYS2_ARG_CONV_EXCL` / `MSYS_NO_PATHCONV`);
- stripped environment (`run_gate.sh` only): an MSYS2 program started from Git Bash (for instance
  `<msys2>/usr/bin/bash.exe engine/tst/run_gate.sh`, or MSYS2's `/usr/bin` first in `PATH`) receives
  only `PATH`, `HOME`, `MSYSTEM`, `TERM` and the Windows system directories, so every `GATE_*` export is
  lost before the script starts and it would run its 5 default lanes and print PASS. The gate detects the
  hop (no `COMSPEC` and no `USERPROFILE`, which Windows always defines, outside its own re-execution) and
  refuses (exit 2, `REFUSED - stripped environment`) unless the settings are passed as `NAME=VALUE`
  arguments. The summary prints the `GATE_*` settings it actually received;
- no MSYS2 found: exit 2 with the fix (open the MSYS2 UCRT64 shell, or set `MSYS2_ROOT`);
- Linux and other systems: unchanged, native tools, no re-exec.

**Allocation-counting tests (`-Wl,--wrap=malloc,...`).** The test source that defines the `__wrap_*`
interposers must be compiled with `-fno-builtin-malloc -fno-builtin-calloc -fno-builtin-realloc
-fno-builtin-free` (CMake `abyssal_engine_wrap_allocator(<target> <test source>)`, Makefile
`$(B3_WRAP_CFLAGS)` on the test object, `$(B3_WRAP_LDFLAGS)` on the link). As builtins, GCC assumes
these calls do not touch the test's counters and, at `-O2`/`-O3`, folds a check like
`counter == before + 1` to false. Only the test source gets the flags: engine sources keep their
production code generation, so the zero-allocation gates measure the code that ships.

## 6. SPIR-V build policy (canonical)

`.spv` files are **build products**, never source of truth and **never committed**.

| Item | Rule |
|---|---|
| Source of truth | Tracked **GLSL** (`.vert`, `.frag`) owned by the **app** or the **platform demo** |
| Output | `res/shaders/<name>.spv` (PC apps/demo) or generated APK `assets/shaders/<name>.spv` (Android) |
| Engine | Does **not** compile, ship, or install shaders; consumes app-described graphics pipeline descriptions only (`abyssal_engine_create_graphics_pipeline`: shaders (v4), `layout` (v5), `vertex_input` (v6), `state` (v7), `attachments` (v8); `config.graphics_pipeline` removed in v10) |
| PC tool | **`glslangValidator`** (MSYS2: `mingw-w64-ucrt-x86_64-glslang`) |
| Android tool | NDK **`glslc`** (`shader-tools/<host>/glslc`, `--target-env=vulkan1.0`) |
| Interface | App shaders must match the "INTERFACE CONTRACT of the graphics pipeline" in `engine/src/api/engine.h`; each description names its stage and entry point (no default); the pipeline description's `layout` must declare every push constant block and descriptor binding the shaders use and its `vertex_input` one attribute per vertex shader input location with a matching type, and a vertex shader that writes `gl_PointSize` when `state.topology` is `ABYSSAL_PRIMITIVE_TOPOLOGY_POINT_LIST` (not checked by the engine: SPIR-V is not reflected) |

### How the tool is found (PC)

- **Makefile** (`platform/glfw/Makefile`, app `bld/Makefile_shaders`): `GLSLANG ?= glslangValidator` — resolved from `PATH` (override with `make GLSANG=/path/to/glslangValidator`).
- **CMake** (`platform/glfw/CMakeLists.txt`): `find_program(ABYSSAL_GLSLANG glslangValidator)`; custom commands use that path when found.

### Recipe (PC)

```
glslangValidator -V <glsl> -o <out>.spv
```

Examples: `platform/glfw/demo/shaders/triangle.vert` → `platform/glfw/res/shaders/triangle.vert.spv`; app `src/shaders/*` → `res/shaders/*.spv`.

### When the tool is missing (observed, not changed)

- **Makefile**: the recipe runs `$(GLSLANG) -V ...`. If the binary is not on `PATH`, Make fails with the shell’s normal “command not found” / recipe error on that line — **no dedicated Abyssal message**.
- **CMake**: configure prints only a **STATUS** line: `glslangValidator not found: demo shaders not built (bin/main will exit 1)` and **continues**; the demo target is still built without `.spv`, so a later run fails when loading shaders (exit 1). This is easy to miss at configure time.

Gitignore: `platform/glfw/res/shaders/` in this repo; apps use `**/*.spv`. Do not force-add generated SPIR-V.

At runtime the host loads bytes (PC: `abyssal_platform_glfw_load_shaders`; Android: `android_assets.c`) as one shader description per module (`desc.shaders` / `shader_count` of `abyssal_engine_create_graphics_pipeline`, called by the application, typically in its `init` callback); the engine **copies** the pipeline description, words and entry points included (one exact-size allocation per pipeline), so the host frees its buffers right after.

### Cross-links

- Architecture ownership table: [architecture.md](architecture.md) §1
- Library contract: [engine-contract.md](engine-contract.md) §8
- Phase B drafts (historical API v2 `resources_dir` / `read_file`): [design/phase-b/](design/phase-b/)

## 7. Coding rules

Standing rules for our own C/C++ (engine, platform, launcher, apps, libs) — production and tests:

1. **No `goto`.** Prefer early returns and status codes; one cleanup helper per owned resource, safe on zero/partial init (`if (status != OK) { cleanup(&ctx); return status; }`).
2. **No mutable global / file-scope state**, and no non-const `static` locals used as hidden mutable state. Allowed: `static const` tables, X-macro tables, `#define`, `static` functions. Callbacks that need data take a `void*` user pointer.
3. **Status vocabulary** is `AbyssalReturnCode` / `abyssal_engine_status` from `core/return_codes.h` and the `*_exceptions.h` X-macro tables (`RETURN_SUCCESS` and the exception enumerators). Do not invent parallel error enums on the frame path.
4. **Accepted exceptions** (platform/framework forced state, wrap-malloc test gate, Catch2/GObject generated statics, process-wide C locale/fds) are listed and confined in [audit-globals-and-jumps.md](audit-globals-and-jumps.md) (X1–X6 and X8; X7, a C++ shim, was withdrawn). New exceptions need an in-place comment and an audit row.
5. **Classic render pass code only in `rendering/vulkan/vulkan_rendering.c`** (S7): the `VkRenderPass`, framebuffer and render target barrier code of the Vulkan backend lives there alone; a dynamic rendering switch replaces that file only.
6. **Engine raw file formats are little-endian and parsed byte by byte** (S8, `resources/assets/asset_formats.c`: the `ATEX` texture and `AMSH` mesh headers, 32 bytes, version 1). Every field is read from unsigned bytes with shifts, never by casting the buffer to a struct; the file size is checked exactly against the header and the declared sizes before any payload is read, and index values are range-checked against the vertex count. The same parser runs on every platform.
7. **Codecs are selected by the build file, never by `#ifdef`**: `CMakeLists.txt` and `bld/Makefile_engine` compile either `resources/assets/asset_codecs.c` (PC: libpng, vorbisfile) or `asset_codecs_none.c` (Android and the fake-renderer frame tests: PNG and Ogg refused with `ASSET_UNSUPPORTED_EXCEPTION`). The source files contain no codec `#ifdef`; a new codec is a new file in both build systems.
8. **Tables grow on demand: no preallocated capacity.** Slot tables, registries and hash indexes start small and grow (chunks whose entries never move, indexes rebuilt at double size before half full). Configured sizes such as `max_resources`, `max_assets` or a registry `capacity` are **maximums**; 0 means the hard maximum of the module, not a default size. **Exception:** the audio voice table (`max_voices`, `abyssal_engine_audio_open`) is fixed at open because the real-time render thread cannot follow a growing table; `max_voices` is a CPU bound of the audio thread, not a default size (see `engine-contract.md` §8.21).
9. **Tunables are starting values, never structural limits.** Every default lives in `core/engine_tuning.{h,c}` (see `architecture.md` §2). S8 added `asset_cache_max_bytes` (start 64 MiB): the cache limit used when `config.assets.cache_max_bytes` is 0, and changed at run time by `abyssal_engine_set_asset_cache_limit`. A new tunable follows the same rule: a default that can be measured and changed without changing a structure.

### Grep gate (`goto`)

The audit gate used in-repo (see [audit-globals-and-jumps.md](audit-globals-and-jumps.md)):

```
grep -rnwE goto
```

(over the scanned first-party trees; must be empty outside design drafts / third_party). Method note in the same audit also records `grep -rnw goto` as the initial scan form. There is no separate committed shell script solely for this gate; the keyword form is the documented check.

### Compiler warnings and opt-in instrumentation (Mission 0005)

Engine code and engine tests build with **0 warnings** under
`-Wall -Wextra -Wshadow -Wconversion -Wsign-conversion -Wformat=2 -Wundef -Wvla -Wpointer-arith
-Wcast-qual -Wwrite-strings` (+ `-Wstrict-prototypes -Wmissing-prototypes` for C), the same list in
`engine/Makefile` (`WARN_COMMON`, `WARN_C`), `engine/CMakeLists.txt` (`ABYSSAL_ENGINE_WARNINGS`) and
`platform/android/CMakeLists.txt` (engine target). Fix a warning at its cause: no blind cast, no
`#pragma` suppression. `WERROR=1` (Makefile) / `-DABYSSAL_WERROR=ON` (CMake) make them errors: the
Quality Gate builds that way. Installed libraries are included with `-isystem` (`build_win.sh`) so
their headers stay outside the set. Opt-in instrumentation, only the configurations verified on
MSYS2 UCRT64 (`docs/design/sanitizers.md`): `SANITIZE=ubsan` / `-DABYSSAL_SANITIZE=ubsan` (UBSan in
trap mode, Debug) and `SANITIZE=hardening` / `-DABYSSAL_SANITIZE=hardening` (fortify + stack
protector + CET, Release).

## 8. Languages

User decision (2026-11-27, DESIGN-0003 A.6):

1. Everything in this repository is **C**: engine, backend, allocator, platform code (GLFW,
   Android), internal tools. The engine is a C engine. **Exception:** Catch2 tests stay C++
   (`.cpp`, `engine/tst/000–006`). One further documented exception (user decision):
   `engine/tst/032_test_cxx_headers.cpp` is C++ but not Catch2; it exists only to prove point 4
   (a C++ consumer compiles and links).
2. The personal libraries `libs/c_utils` and `libs/vulkan_utils` are C too; C++ libraries may be
   added next to them later.
3. Applications, developer-side tools and anything close to the application layer are written in
   **C++** from now on. Existing apps 00/01 stay as they are (no rewrite or migration): the rule
   governs new work.
4. Public engine headers (`engine.h`, `core/return_codes.h`, `core/exceptions/*_exceptions.h`) stay valid C
   usable from C++: declarations inside `#ifdef __cplusplus extern "C" { ... }` guards
   (checked by test 032).

Existing C++ in the build (`LANGUAGES C CXX`, `LINKER_LANGUAGE CXX` links) is left as is.
`launcher/` is C too (user decision, 2026-11-27).

### Memory ownership rule

Memory for **resources** (anything the application or the renderer creates and destroys through
the engine API: pipelines, buffers, images, ...) is allocated and released only through the
engine allocator (`memory/allocator.c`, hook and accounting). A module may still allocate
dynamically for its **own internal operation** (setup lists, scratch tables, ...) with plain
libc calls: this is allowed, provided it never happens on the frame path (checked by
`check_frame_alloc.sh` and test 016) and never owns a resource.

The one documented exception of the frame path (DESIGN-0003 A.3, S6): the growth of the
transient uniform ring at `frame_begin` after a frame refused a request
(`core/engine_transient.c`, only `create_buffer` reaches the allocator; whitelisted by
`check_frame_alloc.sh`). Ring allocations themselves, binding set binds and texture upload
recording never allocate. The documented first-use allocation of `pass_begin` (S7): the render pass and framebuffer cache entries of a new target combination (`rendering/vulkan/vulkan_rendering.c`, hook `grow`, whitelisted by `check_frame_alloc.sh` rule 6); a known combination allocates nothing.

The asset layer (S8, `core/engine_assets.c`, one per engine instance) follows the same rule. Its bookkeeping and CPU payloads go through the engine host allocator via a 16-byte header bridge (size, category, magic), in the HOST and AUDIO categories. Its textures and buffers carry an asset-owned flag: the public `destroy_texture` / `destroy_buffer` refuse them (`ENGINE_STATE_EXCEPTION`); the asset is released by its `release_asset` references and the cache. The accessors (`asset_texture`, `asset_mesh`, `asset_audio`, `asset_bytes`, `get_asset_stats`) allocate nothing, and `load_asset` is refused inside an acquired frame.

Memory policy (S5): every resource request is refusable by the budgets. Only the closed
infrastructure list of `memory/memory_infra.h` (CORE_STATE, FRAME_CONTEXT, SWAPCHAIN,
SWAPCHAIN_PASS) may use the forced functions `engine_memory_alloc_infra` /
`engine_memory_account_infra`; their callers are a whitelist in `check_frame_alloc.sh` (rule 4),
and a new entry needs a revision of DESIGN-0003 (A.1). Budget checks, overrun reports and memory
statistics never allocate (rule 3), so they may run on the frame path. New statuses are only
appended at the end of the last exception table (`core/exceptions/gpu_resource_exceptions.h`).
