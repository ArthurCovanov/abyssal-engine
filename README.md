# Abyssal Engine

Vulkan/GLFW/OpenAL game engine written in C. The engine is built as a library,
`libabyssal_engine`, that games link against, and it ships a generic demo
executable, `bin/main.exe`, built on top of that library. The engine is
self-sufficient: it runs without any launcher, from its config file and
command-line arguments. The GTK launcher is a separate project
(`launcher/`, its own git repository) that only talks to the engine through the
contract in [docs/engine-contract.md](docs/engine-contract.md).

> **Français** : moteur de jeu en C (Vulkan/GLFW/OpenAL), livré sous forme de
> bibliothèque `libabyssal_engine` (API publique `abyssal_engine_api.h`) et d'un
> exécutable de démonstration générique `bin/main.exe`. Il se lance sans lanceur,
> à partir de `etc/config.ini` et des arguments de ligne de commande (priorité :
> défauts < fichier < ligne de commande). Le lanceur GTK est un projet séparé ;
> le contrat entre les deux est [docs/engine-contract.md](docs/engine-contract.md).

## Repository layout

```
engine/            core engine: src/ (headers next to sources: api/ public API,
                   core/, config/, audio/, rendering/, resources/), tst/, res/, etc/, lib/,
                   bld/, Makefile, build_win.sh, CMakeLists.txt  (build commands below run here)
platform/glfw/     PC runtime: demo entry point demo/main.c, GLFW window layer src/window/
                   (still built into the engine library until the GLFW extraction of phase B)
platform/android/  Android runtime (nested git repository, Gradle + NDK)
launcher/          GTK4 launcher (nested git repository)
docs/              engine-contract.md, CONVENTIONS.md
Makefile, CMakeLists.txt  top-level dispatchers
```

CMake (alongside the Makefiles): `cmake -S . -B build -G Ninja && cmake --build build && ctest --test-dir build`.
See [docs/CONVENTIONS.md](docs/CONVENTIONS.md).

## Library: `libabyssal_engine`

Games link the engine as a library. The public API is a single header,
`engine/src/api/engine_api.h` (installed as
`<prefix>/include/abyssal_engine/abyssal_engine_api.h`), and uses an opaque handle: the
engine internals stay private.

Produced by `./build_win.sh lib` in `engine/` (also part of the default build):

```
lib/libabyssal_engine.a           static library
lib/libabyssal_engine.dll         dynamic library
lib/libabyssal_engine.dll.a       import library for the DLL
lib/pkgconfig/abyssal_engine.pc   pkg-config file
```

Public functions (see the header for the full documentation):

| Function | Role |
|----------|------|
| `abyssal_engine_options_init()` | Set every option to its default. |
| `abyssal_engine_create()` | Parse overrides, `chdir` to `base_dir`, early initialisation (audio, GLFW, Vulkan instance). No window yet. |
| `abyssal_engine_run()` | Load settings, select the GPU, open the window, render until closed (or `max_frames`), release. Once per handle. |
| `abyssal_engine_destroy()` | Free the handle (`NULL` accepted). |
| `abyssal_engine_list_gpus()` | Enumerate GPUs into a caller array, without a window. |
| `abyssal_engine_print_gpus()` | Print the GPU list in the `--list-gpus` format. |
| `abyssal_engine_main()` | Whole `main.exe` behaviour (command line, `--help`, `--list-gpus`, working directory, run). |
| `abyssal_engine_version()` | Library version string. |

Options (`AbyssalEngineOptions`):

* `base_dir`: game root; the engine changes the working directory to it. `NULL` keeps the current directory.
* `config_path`: config file (`etc/config.ini` under `base_dir` when `NULL`). A missing file is not an error.
* `resources_dir`: engine resources, must contain `shaders/triangle.vert.spv` and `shaders/base.frag.spv`. `NULL` means `res` under `base_dir`. The caller provides these files; the engine does not impose a location.
* `argc` / `argv`: optional command-line overrides, same syntax as `main.exe` (`argv[0]` skipped). `--help` and `--list-gpus` are refused there.
* `max_frames`: stop after N frames (`0` = until the window is closed).

Return codes are the `main.exe` exit codes: `ABYSSAL_ENGINE_OK` (0),
`ABYSSAL_ENGINE_FAILURE` (1), `ABYSSAL_ENGINE_USAGE` (2). Call every function
from the main thread (GLFW requirement).

Minimal game `main`:

```c
#include <abyssal_engine_api.h>   /* with pkg-config Cflags; otherwise abyssal_engine/abyssal_engine_api.h with -I<prefix>/include */

int main(void)
{
	AbyssalEngineOptions options;
	AbyssalEngineHandle *engine = NULL;
	int status;

	abyssal_engine_options_init(&options);
	options.base_dir      = "C:/Games/MyGame";  /* holds etc/ and res/ */
	options.config_path   = "etc/config.ini";
	options.resources_dir = "res";              /* res/shaders/*.spv */

	status = abyssal_engine_create(&options, &engine);
	if (ABYSSAL_ENGINE_OK == status)
		status = abyssal_engine_run(engine);    /* returns when the window closes */
	abyssal_engine_destroy(engine);
	return status;
}
```

Linking: `pkg-config --cflags --libs abyssal_engine` gives the flags. Link with
`g++` (or add `-lstdc++`): the `Libs.private` of the `.pc` file requires the C++
runtime for the static library. At run time, `libabyssal_engine.dll` must be
found next to the game executable (or in `PATH`), together with the DLLs of its
dependencies (see [Packaging](#packaging)).

## Usage: standalone demo `bin/main.exe`

`bin/main.exe` is the generic demo of the engine. Its `main` only calls
`abyssal_engine_main()`: it opens a fullscreen GLFW window on the primary monitor
(1920x1080) and draws an RGB Vulkan triangle until the window is closed. It contains
no game-specific asset: game assets belong to the games (`apps/*`), not to the engine.

```
bin/main.exe [--config <path>] [--gpu-id=VVVV:DDDD] [--gpu-instance=N] [--gpu=<name>]
             [--gpu-calculation=0|1] [--lang=<code>] [--debug[=0|1]] [--list-gpus] [--help]
```

* Precedence: built-in defaults < config file (`etc/config.ini`) < command line.
* A missing config file is not an error (defaults are used); unknown keys are ignored.
* `--list-gpus` prints `<index>\t<vendor>\t<device>\t<name>` lines and exits.
* At start the engine prints `Using GPU: <name> (<vendor>:<device> instance N)`.

Run the demo (MSYS2 UCRT64 runtime DLLs on `PATH`):

```
./build_win.sh && PATH=/c/msys64/ucrt64/bin:$PATH bin/main.exe
PATH=/c/msys64/ucrt64/bin:$PATH bin/main.exe --list-gpus
```

See [docs/engine-contract.md](docs/engine-contract.md) for every key and option.

## Runtime layout

```
<game>/launcher.exe        optional standalone launcher (separate project)
<game>/bin/main.exe        engine demo or game executable (+ DLLs)
<game>/etc/config.ini      engine configuration
<game>/etc/launcher.ini    optional, launcher-only settings
<game>/res/...             resources (launcher resources under res/launcher/)
```

With `bin/main.exe`, the engine changes its working directory to `<game>/` (parent of `bin/`).
A game that uses the library sets its own `base_dir` and `resources_dir` (see
[Library](#library-libabyssal_engine)).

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

The workspace `third_party/` libraries (inih, sqlite, catch2 for `./build_win.sh test`)
must be installed in `C:/msys64/usr/local`: `make third-party` from the workspace root
(or `make install` in each `third_party/<lib>`). No dependency is vendored in this repository.

## Build and test

From `engine/`:

```
./build_win.sh              # default target: lib + bin/main.exe
./build_win.sh lib          # libabyssal_engine (.a, .dll, .dll.a, .pc) only
./build_win.sh rebuild      # clean + default build (overrides Makefile variables)
./build_win.sh unit_tests   # config / CLI / GPU selection tests + public API tests (no GPU or window needed)
```

`build_win.sh` passes `PREFIX=C:/msys64/usr/local` and `PC_PREFIX=/usr/local`
to `make`. The `.pc` file therefore uses `prefix=/usr/local`.

## Install

```
./build_win.sh install      # library, public header, .pc file and default shaders
./build_win.sh uninstall    # removes what install copied
./build_win.sh reinstall    # uninstall + install
```

`install` copies to `C:/msys64/usr/local`:

* `lib/libabyssal_engine.a`, `libabyssal_engine.dll`, `libabyssal_engine.dll.a` to `lib/`;
* only the public header `src/api/engine_api.h`, as `include/abyssal_engine/abyssal_engine_api.h`
  (installed name unchanged);
* `abyssal_engine.pc` to `pkgconfig/`;
* the generic default shaders `res/shaders/*.spv` to `share/abyssal_engine/res/shaders/`.

## Packaging

ldd bin/main.exe | grep -i '/ucrt64/' | awk '{print $3}' | sort -u | xargs -I{} cp -v {} bin/

For a game that links the library, copy `lib/libabyssal_engine.dll` next to the
game executable and apply the same procedure to that executable.
