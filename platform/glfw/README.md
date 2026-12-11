# platform/glfw — PC runtime

PC host for `libabyssal_engine`: GLFW window, Vulkan WSI surface bridge, input,
monotonic clock, INI/CLI (`docs/engine-contract.md`), run loop, and file/shader
loading helpers. The engine library itself does no file IO and has no GLFW
dependency.

## Build

```
./build_win.sh                 # lib + demo shaders + bin/main.exe
./build_win.sh unit_tests
make smoke                     # needs display + GPU; after demo build
./build_win.sh gpu_tests       # GPU tests 030, 040, 041, 042, 050, 052, 055 (exit 77 = skipped without GPU)
```

## SPIR-V (demo)

The **demo** owns GLSL under `demo/shaders/`. Build compiles them to
`res/shaders/*.spv` with **glslangValidator** (`GLSLANG ?= glslangValidator` in
the Makefile; CMake `find_program(ABYSSAL_GLSLANG glslangValidator)`).

Generated `.spv` are gitignored (`platform/glfw/res/shaders/`) and **must not**
be committed. Canonical policy, missing-tool behaviour, and Android `glslc`
notes: [docs/CONVENTIONS.md §6](../../docs/CONVENTIONS.md#6-spir-v-build-policy-canonical).

At run time the APPLICATION reads its shaders (engine API v10): in its `init` callback
(run inside `abyssal_engine_create`) `abyssal_platform_glfw_load_shaders(files, count, shaders)`
reads each `abyssal_platform_glfw_shader_file` (stage, `.spv` path, entry point) into one
`abyssal_engine_shader_desc`, the descriptions go to `abyssal_engine_create_graphics_pipeline`
(which copies them) and `abyssal_platform_glfw_free_shaders(shaders, count)` frees the buffers.
The demo (`demo/main.c` + `demo/triangle_scene.c`) is such an application: one VERTEX push
constant range of 8 bytes (`angle`, `aspect` of `triangle.vert`, pushed by its `render`
callback), no descriptor set, no vertex input (`gl_VertexIndex`), default states, one
swapchain colour attachment; `update` runs its fixed-step simulation (arrows: speed, Space:
pause, Enter: colour, Escape: quit); `render` records one pass (clear, bind, push, draw 3).
`demo/shaders/quad.vert` (vertex attributes: position + colour per vertex, offset per instance)
is used by the GPU buffer tests `tst/041_test_gpu_buffers.c` (engine API v11: buffers, indexed
instanced draw) and `tst/042_test_gpu_memory_budget.c` (engine API v12: controlled memory mode,
a tight GPU budget refusing a buffer while the quad keeps rendering), not by the demo.
`demo/shaders/textured.vert` / `textured.frag` (set 0: binding 0 = per-draw uniform block from the
transient ring, binding 1 = combined image sampler) are used by `tst/050_test_gpu_textures.c`
(engine API v13), not by the demo.

GPU test `tst/055_test_gpu_assets.c` (S8, engine API v15): shaders, a mesh and textures loaded by path through the file source, drawn and read back, budget eviction on the device, destroy in flight, leak listing. A normal run expects 0 validation messages. `--negative-control` needs `VK_LAYER_KHRONOS_validation` (exit 77 without it) and expects the validation layer to report a texture evicted while in flight. Its asset files are written in `tst/out/` under make (gitignored) and in the build directory under CTest.

The asset layer (engine API v15) reads its files through the PC file source `abyssal_platform_glfw_file_source(&source)` (`src/api/platform_glfw.h`, `src/resources/file_loader.c`): its read callback is `abyssal_platform_glfw_read_file`, with paths relative to the current directory (the game directory under `run_app`); an empty file is EMPTY_DATAS_EXCEPTION. `abyssal_platform_glfw_run_app` installs it in `config.assets.source` itself; a host that creates the engine on its own fills `config.assets.source` with it. The application loads its textures, meshes, shaders (SPIR-V), audio and data by path with `abyssal_engine_load_asset` (see [engine/README.md, Assets (API v15)](../../engine/README.md#assets-api-v15)).

Entry points: `abyssal_platform_glfw_run_app(argc, argv, &desc, &app)` (whole executable in
engine-driven mode: CLI, `--help`, `--list-gpus`, chdir `<game>/`, settings, window, engine
with `config.app`, loop, teardown; exit codes 0 / 1 / 2) or, lower level,
`abyssal_platform_glfw_init` / `fill_host` (`host.thread_id` included) / `run` / `shutdown`.
`abyssal_platform_glfw_run` stops on the first frame status that is not `RETURN_SUCCESS`;
skipped frames and a deferred pipeline build failure (one warning, `pipeline_failures` in
the summary) do not stop it. An application-driven host calls `poll_events` and the engine
frame primitives itself.

## Runtime window mode

Applications that own a platform handle can bind their own shortcut and call
`abyssal_platform_glfw_request_fullscreen_toggle(platform)` on the GLFW main
thread. For F4, handle non-repeated key-down with HID `ABYSSAL_KEY_F1 + 3u`.
The platform does not bind a key. The next eligible poll applies the coalesced
request; unfocused or minimized windows wait until focused and restored. It
keeps the same window and Vulkan surface and lets framebuffer resize events
update the swapchain. The last windowed position and size are restored when
available. The first exit from fullscreen uses the configured windowed size
(default 1280×720) centered and fitted to the monitor work area. Positioning
is subject to window-system support.

Headless check: `./build_win.sh window_mode_tests`. To run the scripted window
and Vulkan test from a configured/built CMake tree on MSYS2 UCRT64:

```sh
VK_ADD_LAYER_PATH=$(cygpath -w /ucrt64/bin) ctest --test-dir build -V -R gpu_window_mode
```

The test takes focus and exercises both launch modes, repeated toggles, and a
request while minimized. It checks resize delivery, window geometry and that
Vulkan renders again without replacing the surface. It does not check visual
appearance or application key routing. Exit 77 means no window system or GPU.

## Audio (Mission 0010)

The platform requests playback with `abyssal_platform_glfw_audio_start()`.
The engine opens the system endpoint and drives its mixer through miniaudio.
When device initialization fails, or `--no-audio` / `config.silent` is set,
the platform opens the manual mixer and discards PCM on a clocked worker.
Silent mode advances voices without opening a playback device.

On the owner thread, call `abyssal_platform_glfw_audio_stop()` before engine
teardown. This drains the engine-owned callbacks or joins the manual worker.
The mixer stays open for the application shutdown callback.

`--stats` reports the endpoint name, client sample rate and mixer frames rendered.
The session API retains the old queue and underrun fields for compatibility;
they return zero because the platform no longer measures them.

## Public API

`src/api/platform_glfw.h` (installé en tant que
`abyssal_platform_glfw/platform_glfw.h`). Architecture:
[docs/architecture.md](../../docs/architecture.md). Coding rules:
[docs/CONVENTIONS.md §7](../../docs/CONVENTIONS.md#7-coding-rules).

## Graphe des dépendances internes

Le fichier [`graph.md`](graph.md) présente les dépendances entre les modules **de ce
dossier uniquement**. Les bibliothèques externes (GLFW, Vulkan) n'y sont
pas graphées : elles constituent la limite d'interface du runtime PC.
