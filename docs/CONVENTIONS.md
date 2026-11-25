# Conventions — layout, naming, build

Scope: the Abyssal workspace (`AbyssalEngine/`) and this repository. Phase A
(layout only) applied these rules to the file and folder names and to the build
files; code-level renaming is left for later phases.

## 1. Workspace layout

```
AbyssalEngine/                    workspace root (NOT a git repo)
├── apps/<NN>_<Name>/             games (one git repo each)
├── abyssal-engine/               this repo
│   ├── engine/                   core engine library (no platform code)
│   │   ├── src/                  sources + headers side by side (include root), see section 3
│   │   ├── tst/  res/  etc/  lib/  bld/
│   │   ├── Makefile  build_win.sh  CMakeLists.txt
│   ├── platform/
│   │   ├── glfw/                 PC runtime: src/ (platform layer), demo/ (demo entry point), CMakeLists.txt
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
third_party directory, prefix `C:/msys64/usr/local`, or `make third-party` at the
workspace root). No repository vendors a copy of them (no `enc/`, `e_libs/`).
Android uses the NDK headers (Vulkan) and Gradle prefab packages.

Dependency rules: `engine` depends on no platform; `platform/*` depend on
`engine`; `launcher` depends on neither and talks to the engine only through
`docs/engine-contract.md` (config file + command line).

## 2. Git repositories

One repo per component (no monorepo). `launcher/` and `platform/android/` are
**independent nested repositories** (their own `.git`, full history kept), listed
in this repo's `.gitignore`. Run git commands inside the directory of the repo
you change. Branches: `agent/<profile>/<topic>`; never work on `main`/`master`.

## 3. Module directory names

Every C module uses the same short names:

| Dir        | Content |
|------------|---------|
| `src/`     | sources **and their headers** (each `.h` next to its `.c`), one sub-folder per responsibility; `src/` is the only include root (`-I src`), includes are written `"<area>/<file>.h"`; `src/main.c` only for an executable entry point |
| `tst/`     | tests: plain C tests `0NN_test_<subject>.c` with NN >= 10 (engine 011, 012; platform/glfw 010, 020), built by `unit_tests` and registered in `ctest`; Catch2 suite tests `00N_test_<subject>.cpp` with N < 10 (engine 000-006); scratch output in `tst/out/` (ignored) |
| `bld/`     | Makefile fragments `Makefile_<section>` |
| `res/`     | runtime resources; `etc/` runtime configuration (`config.ini`) |
| `obj/` `bin/` `lib/` | build outputs (ignored, except tracked runtime DLLs in `lib/dll/`) |
| `docs/`    | documentation |

No separate `include/` directory. A **public** header (the one installed for
consumers) lives in `src/api/` next to its `.c`. Install rules:

* `engine/src/api/engine.h` -> `<prefix>/include/abyssal_engine/engine.h`, plus
  `core/return_codes.h` and `core/*_exceptions.h` under
  `<prefix>/include/abyssal_engine/core/`
* `platform/glfw/src/api/platform_glfw.h` ->
  `<prefix>/include/abyssal_platform_glfw/platform_glfw.h`
* `launcher/src/api/launcher_api.h` ->
  `<prefix>/include/abyssal_launcher/abyssal_launcher_api.h` (launcher unchanged)

In-tree includes: inside the engine, `"api/engine.h"` (and `"core/..."`);
platform code includes `"engine.h"` with include dirs `engine/src` +
`engine/src/api`. Consumers of the installed layout write
`#include <abyssal_engine/engine.h>` (pkg-config
`Cflags: -I${prefix}/include -I${prefix}/include/abyssal_engine`).

Exception: `libs/c_utils` and `libs/vulkan_utils` keep `inc/` (frozen).

Source trees (headers beside sources):

```
engine/src/
├── api/              public API: engine.{c,h} (installed as abyssal_engine/engine.h)
├── core/             engine_core, timing, threads_manager, return_codes + *_exceptions.h
│                     (incl. engine_exceptions.h)
├── events/           event_queue (pending input)
├── simulation/       sim_state, render_extract
├── memory/           arena (linear arena over the host block)
├── audio/            audio_engine (OpenAL)
├── rendering/
│   ├── renderer.h
│   ├── vulkan/       vulkan_renderer
│   ├── gpu/          gpu_selection (pure GPU id parsing/selection)
│   └── shaders/      GLSL sources (compiled to res/shaders/*.spv)
└── resources/        resources_manager, resources_loader, png loader
platform/glfw/
├── src/
│   ├── api/          platform_glfw.{c,h}
│   ├── window/       glfw_window, glfw_surface
│   ├── input/        glfw_input
│   ├── config/       config + cli (INI/CLI -> abyssal_engine_settings)
│   └── runtime/      glfw_main (abyssal_platform_glfw_main)
├── demo/main.c       generic demo entry point
└── tst/              010_test_config_cli, 020_test_glfw_input, ...
platform/android/src/
├── bridge/           main.cpp (GameActivity android_main, GLES path, not built)
├── rendering/        renderer, shader, model (GLES path, not built)
│   └── vulkan/       vulkan_renderer.{c,h} (built: JNI + Vulkan)
├── assets/           texture_asset
└── util/             android_out (log stream), utility
launcher/src/
├── api/              public API: launcher_api.{c,h} (installed as abyssal_launcher/abyssal_launcher_api.h)
├── core/             engine_spawn, gpu_list, ini_file, launcher_state, paths, theme
├── ui/               app (GtkApplication), main_window, configuration_window,
│                     about_window, center_window + launcher_ui.h umbrella header
├── resources/        launcher.gresource.xml, *.ui, default.css
├── locales/          <lang>.po launcher translations (domain abyssal_launcher)
└── main.c            launcher executable entry point
```

`simulation/`, `memory/`, `events/` hold the phase B code (simulation state and render
extracts, memory arena, pending input queue).

## 4. File naming

- `snake_case` for every C/C++ file and folder.
- No `abyssal_` (or other project/brand) prefix in **file or folder names**: the
  repository already says which project it is. The name states the
  responsibility, so a file title is clear on its own: `audio_engine.c`,
  `vulkan_renderer.c`, `main_window.c`, `configuration_window.c`.
- Public API sources are `src/api/<module>.{c,h}` for the engine and platform
  (`engine`, `platform_glfw`); the launcher keeps `launcher_api`. Only the
  *installed* path is namespaced (`include/abyssal_engine/engine.h`,
  `include/abyssal_platform_glfw/platform_glfw.h`,
  `include/abyssal_launcher/abyssal_launcher_api.h`).
- The rule covers file names only: library names (`libabyssal_engine`),
  pkg-config names, executable names, installed include paths and code symbols
  (functions, types, macros) keep their `abyssal_`/`Abyssal` prefix.
- One responsibility per file; error codes stay in `return_codes.h` and the
  `*_exceptions.h` X-macro tables.
- Generated files never go into the source tree with CMake (build tree only).

## 5. Build files

Each module has **both** a `Makefile` (+ `bld/Makefile_*`, + `build_win.sh` for
MSYS2 UCRT64) and a `CMakeLists.txt`. They must list the same sources and flags.

- Makefile: `MODE=debug|release`, dirs `SDIR IDIR ODIR TDIR LDIR`, targets
  `all build rebuild clean install uninstall`, tests via `unit_tests` / `check`.
- CMake: one independent target per artefact, prefixed with the module name
  (`abyssal_engine`, `abyssal_glfw_demo`, `abyssal_launcher*`); default build
  type Debug; tests registered with `add_test` (run `ctest`).
- `abyssal_engine` never includes or links GLFW (checked by
  `tst/check_glfw_free.sh`); `platform/glfw` does.
- Locally installed libraries are found under `ABYSSAL_LOCAL_PREFIX`
  (default `C:/msys64/usr/local`), the same prefix as `build_win.sh` / `make install`.

```
(cd engine && ./build_win.sh && ./build_win.sh unit_tests && ./build_win.sh install)
(cd platform/glfw && ./build_win.sh && ./build_win.sh unit_tests && ./build_win.sh install)
(cd launcher && ./build_win.sh && ./build_win.sh check && ./build_win.sh install)
cmake -S . -B build -G Ninja && cmake --build build && ctest --test-dir build
```
