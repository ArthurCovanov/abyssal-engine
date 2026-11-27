# Abyssal Engine

Vulkan/OpenAL game engine written in C. The engine is built as a passive
library, `libabyssal_engine`, that a host drives frame by frame. The PC host is
`platform/glfw` (`libabyssal_platform_glfw` + demo `bin/main.exe`): window,
surface, INI/CLI, main loop, and file/shader loading. The engine itself has no
window toolkit dependency and does **no file IO**. The application owns the
shader code (one shader description per SPIR-V module: stage, code, entry point)
and describes the whole graphics pipeline in one
`abyssal_engine_graphics_pipeline_desc` (`abyssal_engine_config.graphics_pipeline`:
shaders, pipeline layout = push constant ranges + descriptor set layouts, vertex
input = vertex buffer bindings + attributes, pipeline states = topology,
rasterization, depth test, blending, multisampling, colour attachments); the engine
owns the Vulkan pipeline built from it, and more pipelines can be created / destroyed
at run time from descriptions (`abyssal_engine_create_graphics_pipeline`, API version 8). The GTK launcher is a
separate project (`launcher/`, its own git repository) that only talks to the
engine through the contract in
[docs/engine-contract.md](docs/engine-contract.md).

> **Français** : moteur de jeu en C (Vulkan/OpenAL), livré sous forme de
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
`core/*_exceptions.h` under `include/abyssal_engine/core/`). Consumers write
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
#include <stdlib.h>

int main(void)
{
	abyssal_engine_settings settings;
	abyssal_engine_config config;
	abyssal_engine_memory_req req;
	abyssal_engine_memory memory;
	abyssal_engine_host host = {0};
	abyssal_engine *engine = NULL;
	abyssal_platform_glfw *platform = NULL;
	abyssal_platform_glfw_run_options run = {0};
	abyssal_engine_status st;
	const abyssal_platform_glfw_shader_file files[] = {
		{ ABYSSAL_SHADER_STAGE_VERTEX, "res/shaders/triangle.vert.spv", "main" },
		{ ABYSSAL_SHADER_STAGE_FRAGMENT, "res/shaders/base.frag.spv", "main" },
	};
	abyssal_engine_shader_desc shaders[2];
	const abyssal_engine_push_constant_range push = { ABYSSAL_SHADER_STAGE_BIT(ABYSSAL_SHADER_STAGE_VERTEX), 0, 8 };

	abyssal_platform_glfw_load_settings(NULL, 0, NULL, &settings); /* defaults < INI < CLI */
	abyssal_engine_config_init(&config);
	config.settings = settings;
	/* App-owned SPIR-V (compiled next to the game under res/shaders/) */
	st = abyssal_platform_glfw_load_shaders(files, 2, shaders);
	if (st != RETURN_SUCCESS)
		return 1;
	config.graphics_pipeline.shaders = shaders;
	config.graphics_pipeline.shader_count = 2;
	config.graphics_pipeline.layout.push_constant_ranges = &push; /* { VERTEX bit, 0, 8 } */
	config.graphics_pipeline.layout.push_constant_range_count = 1;

	req = abyssal_engine_query_memory(&config);
	memory.base = malloc(req.size);
	memory.size = req.size;

	/* host.vk_* filled by the platform layer for a real window */
	st = abyssal_engine_create(&host, &config, &memory, &engine);
	abyssal_platform_glfw_free_shaders(shaders, 2); /* engine kept a copy */
	if (st == RETURN_SUCCESS) {
		/* platform init omitted: see platform_glfw.h */
		abyssal_platform_glfw_run(platform, engine, &run, NULL);
		abyssal_engine_destroy(engine);
		abyssal_platform_glfw_shutdown(platform);
	}
	free(memory.base);
	return st == RETURN_SUCCESS ? 0 : 1;
}
```

Core calls: load SPIR-V → `abyssal_engine_query_memory` (pure; size includes
shader copies) → host-allocated block → `abyssal_engine_create` (no Vulkan call,
no allocation, no file IO; validates and **copies** the pipeline description
into the block: stage, SPIR-V magic/size, entry point, VERTEX + FRAGMENT, layout,
vertex input, attachments, states) → free host
shader buffers → loop `poll_events` +
`abyssal_engine_frame(now_ns, events)` (pipeline built from the copies at the
first `ABYSSAL_EV_SURFACE_CREATED`; render + present inside; a module the driver
rejects → `GRAPHICS_SHADER_EXCEPTION`) → `abyssal_engine_destroy` before
platform shutdown. GPU list: `abyssal_engine_list_gpus` /
`abyssal_platform_glfw_print_gpus`.

The graphics pipeline interface (one triangle, `gl_VertexIndex`, push constant
values `{angle, aspect}`, …) is documented in `engine.h` and summarised in
[docs/engine-contract.md](docs/engine-contract.md) §8.3; the shader description
rules are in §8.2, the pipeline layout rules in §8.6, the vertex input rules in §8.7, the pipeline state
rules in §8.8, the pipeline description and create/destroy API in §8.9
and the remaining limitations
of this intermediate state in §8.5.

Linking: `pkg-config --cflags --libs abyssal_engine`. Link with `g++` (or
`-lstdc++`): `Libs.private` needs the C++ runtime for the static library. At run
time, `libabyssal_engine.dll` must be found next to the game executable (or in
`PATH`), together with the DLLs of its dependencies (see [Packaging](#packaging)).

## Usage: PC demo `platform/glfw/bin/main.exe`

`bin/main.exe` is built by `platform/glfw`. Its entry point is
`abyssal_platform_glfw_main(argc, argv, &app)` with
`abyssal_platform_glfw_app { title, shaders, shader_count }` (table of
`abyssal_platform_glfw_shader_file { stage, path, entry_point }`):
fullscreen GLFW window on the primary monitor, Vulkan triangle until closed.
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
  mingw-w64-ucrt-x86_64-openal \
  mingw-w64-ucrt-x86_64-libvorbis \
  mingw-w64-ucrt-x86_64-libogg \
  mingw-w64-ucrt-x86_64-cairo \
  mingw-w64-ucrt-x86_64-freetype \
  mingw-w64-ucrt-x86_64-pkgconf \
  mingw-w64-ucrt-x86_64-vulkan-validation-layers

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
* `include/abyssal_engine/engine.h` and `include/abyssal_engine/core/{return_codes.h,*_exceptions.h}`;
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
