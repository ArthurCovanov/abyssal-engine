# Abyssal Engine

Vulkan game engine written in C, with a software audio mixer and an engine-owned audio device
(vendored miniaudio behind a private seam; the host may still pull the mixer itself). The engine is built as a passive
library, `libabyssal_engine`, that a host drives frame by frame. The PC host is
`platform/glfw` (`libabyssal_platform_glfw` + demo `bin/main.exe`): window,
surface, INI/CLI, main loop, and file/shader loading. The engine itself has no
window toolkit dependency and does **no file IO** of its own (asset files come through the host file source, API v15). The application owns the
shader code (one shader description per SPIR-V module: stage, code, entry point)
and describes its graphics pipelines (`abyssal_engine_graphics_pipeline_desc`:
shaders, pipeline layout = push constant ranges + descriptor set layouts, vertex
input = vertex buffer bindings + attributes, pipeline states = topology,
rasterization, depth test, blending, multisampling, colour attachments) created with
`abyssal_engine_create_graphics_pipeline`; the engine owns the Vulkan pipelines. Since
engine API v10 the engine has **no simulation and draws nothing by itself**: the
application runs its simulation on the engine's fixed-step scheduler and records its
draws (frame primitives + command encoder, or callbacks run by `abyssal_engine_frame`). The GTK launcher is a
separate project (`launcher/`, its own git repository) that only talks to the
engine through the contract in
[docs/engine-contract.md](docs/engine-contract.md).

> **Français** : moteur de jeu en C (Vulkan, mélangeur audio logiciel ; périphérique audio ouvert par le moteur via miniaudio), livré sous forme de
> bibliothèque passive `libabyssal_engine` (API publique `engine.h`, boucle frame
> par frame). L'hôte PC est `platform/glfw` (démo `bin/main.exe`). Les shaders
> appartiennent à l'app ; le moteur construit le pipeline. Le lanceur GTK est un
> projet séparé ; le contrat est
> [docs/engine-contract.md](docs/engine-contract.md).

## Repository layout

```
engine/            core library: src/ (api/engine.{c,h}, core/, audio/,
                   rendering/{vulkan,gpu}/, resources/), tst/, etc/,
                   lib/, bld/, Makefile, build_win.sh, CMakeLists.txt
                   (no engine shaders; no share data install)
platform/glfw/     PC runtime: libabyssal_platform_glfw + demo/main.c
                   (window, surface, input, config/cli, file_loader, glfw_main)
                   demo/shaders/ (GLSL) -> res/shaders/*.spv (generated)
platform/android/  Android runtime (nested git repository, Gradle + NDK)
launcher/          GTK4 launcher (nested git repository)
docs/              architecture.md, engine-contract.md, CONVENTIONS.md,
                   audit-globals-and-jumps.md, design/phase-b/ (historical B1 drafts)
Makefile, CMakeLists.txt  top-level dispatchers (engine, platform/glfw, launcher)
```

CMake (alongside the Makefiles): `cmake -S . -B build -G Ninja && cmake --build build && ctest --test-dir build`.
See [docs/CONVENTIONS.md](docs/CONVENTIONS.md).

## Library: `libabyssal_engine`

Games and hosts link the engine as a library. The public header is
`engine/src/api/engine.h` (installed as
`<prefix>/include/abyssal_engine/engine.h`, with `core/return_codes.h` and
`core/exceptions/*_exceptions.h` under `include/abyssal_engine/core/exceptions/`). Consumers write
`#include <abyssal_engine/engine.h>`.

Produced by `./build_win.sh lib` in `engine/` (also the default build):

```
lib/libabyssal_engine.a           static library
lib/libabyssal_engine.dll         dynamic library
lib/libabyssal_engine.dll.a       import library for the DLL
lib/pkgconfig/abyssal_engine.pc   pkg-config file
```

Frame API sketch (PC host = `libabyssal_platform_glfw`):

```c
#include <abyssal_engine/engine.h>
#include <abyssal_platform_glfw/platform_glfw.h>

int main(int argc, char** argv)
{
	/* The application: init creates its pipeline (load_shaders + create_graphics_pipeline),
	   update runs one fixed step, render records a pass (bind, push constants, draw),
	   shutdown destroys the pipeline. See platform/glfw/demo/triangle_scene.c. */
	triangle_scene scene;
	abyssal_engine_app app;
	abyssal_platform_glfw_app_desc desc = { "My game" };
	triangle_scene_app(&scene, "res/shaders/triangle.vert.spv", "res/shaders/base.frag.spv", 0, &app);
	/* CLI, settings, window, engine (config.app = app), loop, teardown */
	return abyssal_platform_glfw_run_app(argc, argv, &desc, &app);
}
```

Core calls: `abyssal_engine_create` (no Vulkan call, no file IO; ONE allocation through the
host allocator; then `app->init`, which loads the SPIR-V and calls
`abyssal_engine_create_graphics_pipeline`, the engine copying the description) → loop
`poll_events` + `abyssal_engine_frame(now_ns, events)` (events, `app->update` per fixed step,
image acquired, `app->render` records the passes, submit + present; pipelines built at the
first `ABYSSAL_EV_SURFACE_CREATED`) → `abyssal_engine_destroy` (`app->shutdown`) before
platform shutdown. Application-driven hosts call the frame primitives themselves
(`frame_begin`, steps, `frame_acquire`, passes, `frame_end`). GPU list:
`abyssal_engine_list_gpus` / `abyssal_platform_glfw_print_gpus`.

The frame API (two modes, state machine, skipped frames, command encoder rules, thread
contract) is in [docs/engine-contract.md](docs/engine-contract.md) §8.12; the pipeline
interface in `engine.h` and §8.3; the shader description rules in §8.2, the pipeline layout
rules in §8.6, the vertex input rules in §8.7, the pipeline state rules in §8.8, the pipeline
description and create/destroy API in §8.9.

Assets (engine API v15): `abyssal_engine_load_asset` loads a file of the host file source (`config.assets.source`; on the PC `abyssal_platform_glfw_file_source`) by path as a texture, mesh, shader, audio or data asset, and `abyssal_engine_asset_texture` / `_mesh` / `_audio` / `_bytes` give access to it. The same path is the same asset (reference counted); after its last release it stays cached for reuse, up to `config.assets.cache_max_bytes`. Details: [engine/README.md, Assets (API v15)](engine/README.md#assets-api-v15).

Linking: `pkg-config --cflags --libs abyssal_engine`. Link with `g++` (or
`-lstdc++`): `Libs.private` needs the C++ runtime for the static library. At run
time, `libabyssal_engine.dll` must be found next to the game executable (or in
`PATH`), together with the DLLs of its dependencies (see [Packaging](#packaging)).

## Usage: PC demo `platform/glfw/bin/main.exe`

`bin/main.exe` is built by `platform/glfw`. Its entry point is
`abyssal_platform_glfw_run_app(argc, argv, &desc, &app)` with the demo's scene callbacks
(`platform/glfw/demo/triangle_scene.c`): fullscreen GLFW window on the primary monitor,
the application's rotating triangle until closed.
The demo owns GLSL under `platform/glfw/demo/shaders/`; the build compiles them
to `platform/glfw/res/shaders/*.spv` (**glslangValidator** required). From
`engine/`, `./launch.sh` / `launch.bat` forward to that demo.

```
bin/main.exe [--config <path>] [--gpu-id=VVVV:DDDD] [--gpu-instance=N] [--gpu=<name>]
             [--gpu-calculation=0|1] [--debug[=0|1]] [--list-gpus] [--help]
             [--max-frames N] [--windowed] [--resizable] [--surface-cycle N]
             [--resize-test] [--stats]
```

* Precedence: built-in defaults < config file (`etc/config.ini`) < command line.
* A missing config file is not an error (defaults are used); unknown keys are ignored.
* `--list-gpus` prints `<index>\t<vendor>\t<device>\t<name>` lines and exits.
* Missing shader files → process exit code 1.

```
(cd platform/glfw && ./build_win.sh && PATH=/c/msys64/ucrt64/bin:$PATH bin/main.exe)
```

See [docs/engine-contract.md](docs/engine-contract.md) for every key and option.

## Runtime layout

```
<game>/launcher.exe        optional standalone launcher (separate project)
<game>/bin/main.exe        engine demo or game executable (+ DLLs)
<game>/etc/config.ini      engine configuration
<game>/etc/launcher.ini    optional, launcher-only settings
<game>/res/...             resources (shaders under res/shaders/, launcher under res/launcher/)
```

With `bin/main.exe`, the PC runtime changes its working directory to `<game>/`
(parent of `bin/`).

# MSYS2 - UCRT64 (Windows)

## Requirement

pacman -Syu

pacman -S make mingw-w64-ucrt-x86_64-gcc mingw-w64-ucrt-x86_64-gdb mingw-w64-ucrt-x86_64-binutils pkg-config mingw-w64-ucrt-x86_64-glslang \
  mingw-w64-ucrt-x86_64-glfw \
  mingw-w64-ucrt-x86_64-vulkan-headers \
  mingw-w64-ucrt-x86_64-vulkan-loader \
  mingw-w64-ucrt-x86_64-libvorbis \
  mingw-w64-ucrt-x86_64-libogg \
  mingw-w64-ucrt-x86_64-cairo \
  mingw-w64-ucrt-x86_64-freetype \
  mingw-w64-ucrt-x86_64-pkgconf \
  mingw-w64-ucrt-x86_64-vulkan-validation-layers

No OpenAL package is needed by the engine, the platforms or the launcher since Mission 0010 (the engine opens the
audio device through the vendored miniaudio). `apps/00_Abyssal_Engine_Demo`'s Makefile still queries
`pkg-config openal` until its own cleanup: install `mingw-w64-ucrt-x86_64-openal` only to build that app.

`mingw-w64-ucrt-x86_64-glslang` provides **glslangValidator**, required to build
the platform demo shaders (and any game app shaders). Without it, the demo
`shaders` / `abyssal_glfw_demo_shaders` target fails.

Canonical policy (generated `.spv`, tools, missing-tool behaviour): [docs/CONVENTIONS.md §6](docs/CONVENTIONS.md#6-spir-v-build-policy-canonical). Coding rules (no goto / no mutable globals): [docs/CONVENTIONS.md §7](docs/CONVENTIONS.md#7-coding-rules).

The workspace `third_party/` libraries (inih, sqlite, catch2 for `./build_win.sh test`)
must be installed in `C:/msys64/usr/local`: `make third-party` from the workspace root
(or `make install` in each `third_party/<lib>`). No dependency is vendored in this repository.

## Build and test

```
(cd engine && ./build_win.sh)                 # libabyssal_engine only
(cd engine && ./build_win.sh unit_tests)      # gpu selection + API tests + GLFW-free check
(cd platform/glfw && ./build_win.sh)          # shaders + libabyssal_platform_glfw + bin/main.exe
(cd platform/glfw && ./build_win.sh unit_tests)
```

`build_win.sh` passes `PREFIX=C:/msys64/usr/local` and `PC_PREFIX=/usr/local`
to `make`. The `.pc` file therefore uses `prefix=/usr/local`.

## Install

```
(cd engine && ./build_win.sh install)
(cd platform/glfw && ./build_win.sh install)
```

Engine `install` copies to `C:/msys64/usr/local`:

* `lib/libabyssal_engine.a`, `.dll`, `.dll.a` to `lib/`;
* `include/abyssal_engine/engine.h`, `include/abyssal_engine/core/return_codes.h` and `include/abyssal_engine/core/exceptions/*_exceptions.h`;
* removes obsolete `include/abyssal_engine/abyssal_engine_api.h` if present;
* `abyssal_engine.pc` to `pkgconfig/`;
* **no** shader or other data under `share/` — install **removes** a stale
  `share/abyssal_engine` tree left by older versions that shipped default `.spv`.

## Packaging

ldd platform/glfw/bin/main.exe | grep -i '/ucrt64/' | awk '{print $3}' | sort -u | xargs -I{} cp -v {} platform/glfw/bin/

For a game that links the library, copy `lib/libabyssal_engine.dll` next to the
game executable and apply the same procedure to that executable. Ship the game's
own `res/shaders/*.spv` next to the executable layout (the engine does not
install default shaders).
