> **STATUS: historical design draft (stage B1).** Superseded by
> [`docs/architecture.md`](../../architecture.md) and
> [`engine/src/api/engine.h`](../../../engine/src/api/engine.h) (API **v3**).
> Do not treat this file as the current contract.
>
> **Known differences from the code as implemented:**
>
> - **API version**: draft assumed `ABYSSAL_ENGINE_API_VERSION` **2**; the public header is **3**.
> - **`resources_dir` removed**: draft `abyssal_engine_config.resources_dir` (shaders as `<dir>/shaders/<name>.spv`) is gone. Config carries in-memory **`shaders`** (`abyssal_engine_shaders` / `abyssal_engine_shader_blob`).
> - **`host.read_file` removed**: the engine does **no file IO**. The host loads SPIR-V before create (PC: `abyssal_platform_glfw_load_shaders` / `abyssal_platform_glfw_read_file`; Android: `android_assets.c` + `AAssetManager`) and passes blobs in `config.shaders`.
> - **Shader ownership**: apps (and the platform demo) own tracked GLSL and build-time `.spv`; the engine owns only the **pipeline** built from copied SPIR-V words. No engine `rendering/shaders/`, no `share/abyssal_engine` data install, no GLSL compiler in the engine.
> - **When shaders are consumed**: create **copies** blob words into the host memory block; the GPU pipeline is built from those copies at the first `ABYSSAL_EV_SURFACE_CREATED` (draft: load via `read_file` at surface create).
> - **`GRAPHICS_SHADER_EXCEPTION`**: appended at the end of `ENGINE_EXCEPTIONS` in `core/engine_exceptions.h` for missing/invalid SPIR-V or driver reject (draft exception table lacked it).
> - **Public header path** (draft intent kept): `engine/src/api/engine.h` installed as `<prefix>/include/abyssal_engine/engine.h` (plus `core/return_codes.h` and `core/*_exceptions.h`).
> - **Android = Vulkan, not EGL**: nested `platform/android` drives the same `engine.h` API (`android_bridge.c`, `android_surface.c` = `vkCreateAndroidSurfaceKHR`, `android_input.c`, `android_assets.c`); Kotlin is a thin `GameActivity` host only.
> - **Internal layout names**: memory carving is `memory/arena.{c,h}` (not draft `memory/memory_layout`); no separate `events/input_state` module — input state lives in `simulation/sim_state`.
> - **Platform API surface**: beyond the draft, PC exposes `load_shaders`/`free_shaders`, `read_file`/`free_file`, `run`, and `main(app)` with app-owned shader paths.
> - **`stats.has_surface`**: implemented as the renderer’s **swapchain-ready** flag (0 after `SURFACE_CREATED(0,0)` even if a surface object exists), not merely “a surface is attached”.
> - Authoritative docs: [`docs/architecture.md`](../../architecture.md), [`docs/engine-contract.md`](../../engine-contract.md) §8, [`docs/CONVENTIONS.md`](../../CONVENTIONS.md) (SPIR-V policy + coding rules).

# Phase B1 — Migration map (stages B2 to B5)

Old element -> new home. "mv" = `git mv`, code unchanged except includes.
Each stage ends with the workspace recipe (skill `abyssal-workspace-verify`):
engine build + unit tests + install, launcher check, app build + `--max-frames`,
CMake/ctest. Suggested owner in brackets (devL = architecture/integration).

## B2 — GLFW extraction + new public API skeleton

Goal: `libabyssal_engine` has no GLFW include/flag/symbol; the app/demo own the
loop through `platform_glfw`; behaviour on screen unchanged (static triangle).

| Old | New | Notes |
|---|---|---|
| `platform/glfw/src/window/window_layer.{c,h}` | mv -> `platform/glfw/src/window/glfw_window.{c,h}` | keep `initGlfwWindow`, `initGlfw`, focus/state logs; drop the vtable, `AbyssalGraphicDatas`, `NEED_G_DEFINITION`; add windowed/resizable option [devS] |
| `window_layer.c: createSurface` | `platform/glfw/src/window/glfw_surface.c` = `vk_create_surface` callback | `glfwCreateWindowSurface(instance, window, NULL, (VkSurfaceKHR*)out)` [devS] |
| `window_layer.c: abyssalWindowLayerRun` (loop, maxFrames) | removed; loop in `abyssal_platform_glfw_main` and app `main.c` | `--max-frames` handled by the loop owner |
| — | `platform/glfw/src/input/glfw_input.{c,h}` | key/mouse/scroll/framebuffer/iconify/close callbacks -> event ring; GLFW key -> HID table; gamepad diff [dev1, table + unit test] |
| `engine/src/config/{config,cli}.{c,h}` | mv -> `platform/glfw/src/config/` | `config.h` no longer includes `engine_core.h`; `typedef abyssal_engine_settings config_t;` `main_datas_t` moves here [dev2] |
| `engine_api.c: abyssal_engine_main`, `executable_directory`, `chdir_to_game_root`, `join_path`, argv `--config` filtering | `platform/glfw/src/runtime/glfw_main.c` (`abyssal_platform_glfw_main`) | same exit codes, same output [devS] |
| `engine_core.c: abyssalListGpus` (print) + `engine_api.c: abyssal_engine_list_gpus` | `renderer_list_gpus` (engine) + `abyssal_platform_glfw_print_gpus` (format) | one Vulkan enumeration instead of two [devL] |
| `engine/src/api/engine_api.{c,h}` | mv -> `engine/src/api/engine.{c,h}` with the final `engine.h` signatures | B2 implementation: query/create (block), frame = surface events + QUIT + `drawFrame`; step/render return `ENGINE_STATE_EXCEPTION` until B3 [devL] |
| `engine_core.{c,h}`: `AbyssalEngine` vtable, `AbyssalDatas.windowDatas`, `preInitialize/start/initialize/run/shutdown/clean`, `config_t`, `main_datas_t`, include of `window_layer.h` | `engine_core.{c,h}`: private `struct abyssal_engine` + `engine_process_events` | lifecycle mapped: preInitialize+initialize -> first `SURFACE_CREATED`; run -> frame; clean -> destroy [devL] |
| `vulkan_renderer.c: getRequiredCreateInfoExtensions` (`glfwGetRequiredInstanceExtensions`) | same function, copies `host->vk_instance_extensions` (+ debug report) | include of `window/window_layer.h` removed [devL] |
| `vulkan_renderer.h: NEED_L_DEFINITION` block (`enableValidationLayers`) | moved into `vulkan_renderer.c` | build flags `NEED_L/G_DEFINITION` removed |
| `engine/CMakeLists.txt`, `Makefile`, `bld/Makefile_engine` | engine targets without GLFW (no `ABYSSAL_GLFW`, no `-I ../platform/glfw/src`, no `glfw3` in libs/`Requires.private`); `bin/main` no longer built by the engine Makefile | install: `engine.h` + `core/return_codes.h` + `core/*_exceptions.h`; pkg-config Cflags §2.5 [dev3] |
| `platform/glfw/CMakeLists.txt` | targets `abyssal_platform_glfw` (STATIC) + `abyssal_glfw_demo`; new `Makefile`, `bld/`, `build_win.sh` (CONVENTIONS §5: both build systems) | installs lib + `platform_glfw.h` + `abyssal_platform_glfw.pc` [dev3] |
| `platform/glfw/demo/main.c` | `return abyssal_platform_glfw_main(argc, argv);` | |
| `engine/tst/011_test_api.c` | rewritten: headless create/frame/destroy, query_memory, too-small block, NULL args, quit flag, `status_string` | links engine only (no GLFW) [dev1] |
| `engine/tst/010_test_config_cli.c` | config/cli part -> `platform/glfw/tst/010_test_config_cli.c`; gpu_selection part -> `engine/tst/012_test_gpu_selection.c` | [dev2] |
| app `main.c`, `Makefile` | port (section "App" below) | app repo, same stage |
| `docs/CONVENTIONS.md`, `README.md` | §1 exception "window_layer compiled into the engine" removed; §3 trees + public header rule; build commands | [devL] |

Acceptance: `grep -rniE 'glfw' engine/src engine/CMakeLists.txt engine/Makefile engine/bld` has no code hit;
`nm -g libabyssal_engine.a | grep -i glfw` empty; `main.exe --list-gpus` output identical to the pre-B2 binary;
demo and app run `--max-frames 3`; ctest green.

## B3 — Core: events, fixed timestep, SimState/RenderExtract, memory block

| Old | New |
|---|---|
| none (no timing) | `core/timing.{c,h}` `engine_update_timing` [dev1 + `tst/013_test_timing.c`: 0/1/N steps, clamp, alpha, non-monotonic now] |
| none | `events/event_queue.{c,h}`, `events/input_state.{c,h}` [dev2 + tests] |
| none | `simulation/sim_state.{c,h}` (`sim_step`), `simulation/render_extract.{c,h}` (`engine_build_render_extract`) [devL] |
| `engine_api.c` calloc'd handle | `memory/memory_layout.{c,h}`; engine in the host block [devL] |
| `return_codes.c` name mismatch, `#undef RETURN` typo | fixed; `abyssal_engine_status_string`; `core/engine_exceptions.h` appended [dev3] |
| B2 frame | full frame sequence (interfaces.md §7), `abyssal_engine_step/render` implemented |
| `docs/engine-contract.md` §8 (library mode) | rewritten for the frame API; §1-7 unchanged (now implemented by platform/glfw) |

Tests added: `014_test_determinism.c` (same event log twice through `abyssal_engine_step`, `memcmp` of the sim state via a debug accessor or a hash exported for tests),
`015_test_frame_alloc.c` (link with `-Wl,--wrap=malloc,--wrap=calloc,--wrap=realloc,--wrap=free`, 1 000 headless frames with input -> 0 calls).
Renderer still draws the static triangle (extract ignored until B4).

## B4 — Renderer lifecycle and GPU resource recreation

| Old (`vulkan_renderer.c`) | New entry point (`rendering/renderer.h`) |
|---|---|
| `abyssalGraphicEnginePreInitialize` (createInstance, setupDebugCallback; results ignored) | `renderer_setup` (no Vulkan) + `renderer_init` (instance, debug; errors returned) |
| `abyssalGraphicEngineInitialize` (pick .. semaphores) | `renderer_create_resources`: surface via host, device-level once (pick, device, pool, sync), swapchain-level every time |
| — (never recreated) | `renderer_resize`, `renderer_destroy_resources` (swapchain, views, framebuffers, command buffers, surface) |
| `drawFrame` (results ignored, `vkQueueWaitIdle`, pre-recorded buffers) | `renderer_render`: check acquire/present results, recreate on OUT_OF_DATE/SUBOPTIMAL, per-frame recording (clear color + push-constant angle interpolated), fence instead of queue idle |
| `cleanup` | `renderer_shutdown` (calls destroy_resources first) |
| `chooseSwapExtent` `WIDTH/HEIGHT` fallback | drawable size from the last surface event |
| static viewport in `createGraphicsPipeline` | dynamic viewport/scissor (no pipeline rebuild on resize) |
| `shaders/triangle.vert` | push constant (angle) |
| validation from `NDEBUG` | from `settings.debug` (D10) |
| ~70 global helpers | `static` |

Owner: devL (cross-cutting, high risk), devS for the shader/push-constant part.
Platform: `--surface-cycle N` debug option in `glfw_main` (send DESTROYED then CREATED every N frames) [dev1].

## B5 — PC validation

| Check | How |
|---|---|
| window open/close | demo and app: close button -> `QUIT` -> exit 0; `--max-frames 300` |
| rendering | `stats.rendered` count == frames minus surface frames; triangle rotation visible (manual) |
| resize | `--windowed --resizable`; scripted `glfwSetWindowSize` in a `--resize-test` debug option; frames flagged `surface_changed`; minimize = no render, no error |
| input | headless test injects KEY/PAD events -> expected sim changes; manual: arrows/space/ESC |
| GPU resource recreation | `--surface-cycle 60 --max-frames 600`, validation layers on (`--debug`): no validation error, no leak report |
| headless | ctest `abyssal_engine_api_tests`, `013`-`015` (no window, no Vulkan) |
| minimal triangle | demo `--max-frames N` + stats summary printed by `glfw_main` |
| GLFW-free engine | ctest script: `grep -rniE '(#include *<GLFW|glfw[A-Z])' engine/src` and `nm` of `libabyssal_engine.a` must be empty |
| launcher contract | `main.exe --list-gpus` / `--help` / bad option exit codes unchanged; launcher `check` |
| allocations | `015` + a debug counter in the demo over 1 000 rendered frames |

## App (`apps/01_Abysm_Labyrinth_of_Despair/src/main.c`, 357 lines)

Kept: its own argument parsing (`--no-launcher`, `--max-frames`, `--config`, engine
overrides collected into `engine_argv`), `game_root`, `absolute_path`,
`run_launcher` (uses `abyssal_engine_list_gpus`, unchanged signature apart from
the status type) and `abyssal_engine_print_gpus` -> `abyssal_platform_glfw_print_gpus`.

Replaced (`abyssal_engine_options_init/create/run/destroy`, ~25 lines) by:

```c
abyssal_engine_settings settings;
if(RETURN_SUCCESS != abyssal_platform_glfw_load_settings(validated, engine_argc, engine_argv, &settings)) return 2;
abyssal_engine_config ecfg; abyssal_engine_config_init(&ecfg); ecfg.settings = settings; ecfg.resources_dir = "res";
abyssal_platform_glfw_config pcfg; abyssal_platform_glfw_config_init(&pcfg); pcfg.title = ABYSM_TITLE;
abyssal_platform_glfw* platform; abyssal_platform_glfw_init(&pcfg, &platform);
abyssal_engine_host host; abyssal_platform_glfw_fill_host(platform, &host);
abyssal_engine_memory_req req = abyssal_engine_query_memory(&ecfg);
abyssal_engine_memory memory = { malloc(req.size), req.size };
abyssal_engine* engine; abyssal_engine_create(&host, &ecfg, &memory, &engine);
/* loop: poll_events -> abyssal_engine_frame(now_ns) until quit_requested / max_frames */
abyssal_engine_destroy(engine); abyssal_platform_glfw_shutdown(platform);
free(memory.base); abyssal_platform_glfw_free_settings(&settings);
```

Build: link `abyssal_platform_glfw` + `glfw3` in addition to `abyssal_engine`;
includes `<abyssal_engine/engine.h>`, `<abyssal_platform_glfw/platform_glfw.h>`,
`<abyssal_launcher_api.h>` (launcher unchanged). Error paths keep returning 0/1/2.

## Not migrated in phase B (kept as is)

`audio/` (stubs + `playSword`), `core/threads_manager`, `resources/` (stubs, png
loader): compiled, not called by the frame. `launcher/`: untouched.
`platform/android/`: untouched; its future port (`android_bridge.c`,
`android_surface.c` = `vkCreateAndroidSurfaceKHR` callback, `android_input.c`,
logcat `log`, AAssetManager `read_file`) needs no engine change.
