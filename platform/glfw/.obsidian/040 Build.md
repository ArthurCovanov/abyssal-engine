# Build — `platform/glfw`

## Deux chemins de build équivalents

| Outil | Fichier | Commande |
|-------|---------|----------|
| Makefile (MSYS2 / MinGW) | `Makefile` | `make` (ou `./build_win.sh <cible>`) |
| CMake | `CMakeLists.txt` | `cmake -S . -B bld && cmake --build bld` |

## Wrapper `build_win.sh`

`./build_win.sh` sur Windows/MSYS2 surcharge les variables du Makefile sans le modifier :

```
./build_win.sh                 # lib + démo shaders + bin/main.exe
./build_win.sh unit_tests
make smoke                     # besoin d'un affichage + GPU ; après le build de la démo
./build_win.sh gpu_tests       # tests GPU 030, 040, 041, 042, 050 (code 77 = skipped sans GPU)
```

Le wrapper force `MSYSTEM=UCRT64`, un `PATH` MSYS2 et des préfixes `PKG*` pointant vers `C:/msys64/usr/local` et les includes `c_utils`, `vulkan_utils`, `sqlite`, `inih`.

## Cibles Makefile principales

| Cible | Effet |
|-------|-------|
| `lib` | Construit `lib/libabyssal_platform_glfw.a` + le fichier `.pc` |
| `demo` | Construit la lib, les ressources (shaders + `etc/config.ini`) et `bin/main.exe` |
| `build` | `lib` + `demo` |
| `shaders` | Compile `demo/shaders/*` → `res/shaders/*.spv` (`GLSLANG ?= glslangValidator`) |
| `resources` | `shaders` + copie `etc/config.ini` depuis `engine/` si absent |
| `install` | Installe lib, en-tête `platform_glfw.h` et `.pc` sous `$(PREFIX)` |
| `smoke` | Lance `tst/smoke_pc.sh bin/main.exe` (affichage + GPU requis) |
| `unit_tests` | Tests unitaires (config CLI, input) |

## Cibles CMake

- `abyssal_platform_glfw` — bibliothèque statique (fenêtre, input, config, helpers main)
- `abyssal_glfw_demo` — exécutable démo (`OUTPUT_NAME main`, `bin/main`)
- `abyssal_glfw_demo_shaders` — custom target compilant les 6 shaders → `res/shaders/*.spv`
- `abyssal_platform_glfw_config_tests` / `_input_tests` — si les sources `tst/010…` / `tst/020…` existent
- `abyssal_platform_glfw_gpu_*_tests` — `030` pipelines, `040` lifecycle, `041` buffers, `042` memory budget, `050` textures, `052` passes (chacun avec un "negative control", `SKIP_RETURN_CODE 77`)
- `abyssal_platform_glfw_smoke` (option `ABYSSAL_PLATFORM_GLFW_SMOKE=ON`) — ctest PC via `tst/smoke_pc.sh`

## Shaders SPIR-V (appartenance : la démo, pas le moteur)

Les GLSL sont sous `demo/shaders/` : `triangle.vert`, `quad.vert`, `base.frag`, `textured.vert`, `textured.frag`. La build les compile en `res/shaders/<name>.spv` avec **glslangValidator** (Makefile : `GLSLANG ?= glslangValidator` ; CMake : `find_program(ABYSSAL_GLSLANG glslangValidator)`).

Les `.spv` générés sont **gitignoré**s (`platform/glfw/res/shaders/`) et **ne doivent pas être commités**.

Si `glslangValidator` est absent, la build réussit mais `bin/main` sortira en erreur 1 (shaders manquants).

## Dépendances de build

- `abyssal_engine` doit être construit en premier (`add_subdirectory(engine)` avant `platform/glfw` dans le CMake racine ; `ENGINE_DIR = ../../engine` dans le Makefile).
- GLFW (`pkg-config glfw3`), Vulkan, inih, sqlite, `c_utils`, `vulkan_utils`.
- Sous Windows : `gdi32` en lien.
- `abyssal_platform_glfw` lie en `PUBLIC` : `abyssal_engine`, `PkgConfig::ABYSSAL_GLFW`, `abyssal::inih`.

## Source

- `Makefile`, `CMakeLists.txt`, `build_win.sh`
- `docs/CONVENTIONS.md` §6 (politique SPIR-V canonique, outil manquant, Android `glslc`) — à la racine du projet
