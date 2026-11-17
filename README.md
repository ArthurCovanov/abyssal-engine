# Abyssal Engine

Vulkan/GLFW/OpenAL game engine written in C. The engine is self-sufficient: it
runs without any launcher, from its config file and command-line arguments.
The GTK launcher is a separate project (`apps/tools/abyssal-launcher`) that only
talks to the engine through the contract in
[docs/engine-contract.md](docs/engine-contract.md).

> **Français** : moteur de jeu en C (Vulkan/GLFW/OpenAL), autonome. Il se lance
> sans lanceur, à partir de `etc/config.ini` et des arguments de ligne de
> commande (priorité : défauts < fichier < ligne de commande). Le lanceur GTK
> est un projet séparé ; le contrat entre les deux est
> [docs/engine-contract.md](docs/engine-contract.md).

## Usage

```
bin/main.exe [--config <path>] [--gpu-id=VVVV:DDDD] [--gpu-instance=N] [--gpu=<name>]
             [--gpu-calculation=0|1] [--lang=<code>] [--debug[=0|1]] [--list-gpus] [--help]
```

* Precedence: built-in defaults < config file (`etc/config.ini`) < command line.
* A missing config file is not an error (defaults are used); unknown keys are ignored.
* `--list-gpus` prints `<index>\t<vendor>\t<device>\t<name>` lines and exits.
* At start the engine prints `Using GPU: <name> (<vendor>:<device> instance N)`.

See [docs/engine-contract.md](docs/engine-contract.md) for every key and option.

## Runtime layout

```
<game>/launcher.exe        optional standalone launcher (separate project)
<game>/bin/main.exe        engine (+ DLLs)
<game>/etc/config.ini      engine configuration
<game>/etc/launcher.ini    optional, launcher-only settings
<game>/res/...             resources (launcher resources under res/launcher/)
```

The engine changes its working directory to `<game>/` (parent of `bin/`).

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

## Build and test

```
./build_win.sh rebuild      # Windows wrapper (MSYS2 UCRT64), overrides Makefile variables
./build_win.sh unit_tests   # config / CLI / GPU selection unit tests (no GPU needed)
```

## Packaging

ldd bin/main.exe | grep -i '/ucrt64/' | awk '{print $3}' | sort -u | xargs -I{} cp -v {} bin/
