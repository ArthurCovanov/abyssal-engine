> **STATUS: historical design draft (stage B1).** Snapshot of the **pre-phase-B** tree and the B1 split plan. Superseded by
> [`docs/architecture.md`](../../architecture.md) and
> [`engine/src/api/engine.h`](../../../engine/src/api/engine.h) (API **v3**).
> Do not treat this file as a description of the current code.
>
> **Known differences from the code as implemented (post B2–B5 + shaders-to-app):**
>
> - The call graph here (`abyssal_engine_main` / `create`+`run`, window layer **inside** `libabyssal_engine`, GLFW in the engine) is gone. The engine is a passive frame API; `platform/glfw` owns the window, loop, INI/CLI, and file helpers.
> - **API version 3**: no `resources_dir`, no engine-side shader path, no `host.read_file`. Host supplies **`config.shaders`** blobs; create copies them; pipeline from copies at first `SURFACE_CREATED`.
> - **Shaders owned by apps / platform demo** (GLSL tracked, `.spv` generated at build with **glslangValidator** / Android **glslc**); engine installs **no** shader data.
> - **`GRAPHICS_SHADER_EXCEPTION`** exists for invalid/missing SPIR-V (not in the B1 draft exception list alone as the sole shader path — see current `engine_exceptions.h`).
> - Public header is `engine/src/api/engine.h` → `abyssal_engine/engine.h` (old `engine_api.h` / create-run API removed).
> - **Android** is a nested Vulkan host of the same API (not the JNI/EGL fork described as “out of scope” here); see `platform/android/README.md` and architecture §4.1.
> - Renderer lifecycle, fixed timestep, events, headless tests, and GLFW-free gate match [`docs/architecture.md`](../../architecture.md), not the “static triangle / no resize” baseline above.
> - Authoritative docs: [`docs/architecture.md`](../../architecture.md), [`docs/engine-contract.md`](../../engine-contract.md), [`docs/CONVENTIONS.md`](../../CONVENTIONS.md).

# Phase B1 — Audit of the current engine (platform / engine / renderer split)

Baseline: `abyssal-engine` @ `f335fe5` (branch `agent/iago/phase-b`), nested repos
`launcher/` and `platform/android/` and app `apps/01_Abysm_Labyrinth_of_Despair`
read only. Everything below was checked in the code (grep + reading), not taken
from the older `../../../docs/audits/AUDIT-20261125.md` (paths and file names in it are obsolete).

Line counts: `engine/src` 6 187 lines C/H (of which `rendering/vulkan/vulkan_renderer.c`
2 330), `platform/glfw` 495, tests 361.

## 1. Current call graph (who does what)

```
platform/glfw/demo/main.c  main() -> abyssal_engine_main(argc, argv)            [engine/src/api/engine_api.c]
  cli_parse, --help, --list-gpus (abyssalListGpus: own VkInstance), chdir <game>/
  abyssal_engine_create(options)        calloc handle, cli_parse again, chdir base_dir, shadersDir
    abyssalEngineCreation               vtables of 5 subsystems copied by value (core/engine_core.c)
    preInitialize
      audioEngine.initialize(NULL)      stub
      windowLayer.preInitialize         glfwInit()                               <- GLFW, in the engine lib
      graphicEngine.preinitialize       createInstance (extensions = glfwGetRequiredInstanceExtensions)
                                        + setupDebugCallback; both return codes IGNORED
  abyssal_engine_run -> start
      load_settings (defaults < INI < CLI) -> config_t -> GpuSelection        (AFTER the VkInstance exists)
      initialize
        windowLayer.initialize          fullscreen GLFWwindow on primary monitor (non resizable)
        windowLayer.createSurface       glfwCreateWindowSurface(vulkanDatas->instance, window, &vulkanDatas->surface)
        graphicEngine.initialize        pick GPU, device, swapchain, views, render pass, pipeline (reads .spv),
                                        framebuffers, command pool, command buffers PRE-RECORDED, semaphores
      run
        audioEngine.run                 stub
        graphicEngine.run               drawFrame once
        windowLayer.run                 MAIN LOOP: while(!glfwWindowShouldClose){ glfwPollEvents(); drawFrame(); maxFrames }
      shutdown                          stub (skipped, with clean, when run fails)
      clean: audio.clean (stub) -> graphics cleanup (device ... surface, debug cb, instance) -> glfwDestroyWindow + glfwTerminate
  abyssal_engine_destroy                free handle
```

The engine owns the window, the loop, the clock (none: no timing at all), the
settings files and the command line. There is no simulation, no input handling,
no event, no resize handling. Rendering = a static triangle.

## 2. Audit table (mission step 1)

| Fichier | Problème | Modification prévue |
|---|---|---|
| `platform/glfw/src/window/window_layer.h` | Includes `<GLFW/glfw3.h>`; `GlfwDatas{GLFWwindow*}`; vtable `AbyssalWindowLayer` whose `createSurface`/`run` take `AbyssalGraphicDatas*` and `AbyssalGraphicEngine*` (platform reaches into renderer internals via `NEED_G_DEFINITION`) | B2: replaced by `platform/glfw/src/window/glfw_window.h` (private) + public `platform/glfw/src/api/platform_glfw.h`; no engine-internal type crosses it, only `engine.h` types |
| `platform/glfw/src/window/window_layer.c` (365 l., 52 GLFW refs) | glfwInit, window creation, `glfwCreateWindowSurface` writing directly into `VulkanDatas.surface`, **the main loop** calling `graphicEngine->run`, `maxFrames`, glfwTerminate. Compiled INTO `libabyssal_engine` (TRANSITIONAL) | B2: window/state logging kept; surface creation becomes the `vk_create_surface` host callback; loop removed (the app/`platform_glfw_main` owns it); add input/resize callbacks -> `abyssal_engine_event`; built in a separate target `abyssal_platform_glfw` |
| `engine/src/core/engine_core.h` | `#include "window/window_layer.h"` => **every engine TU that includes it compiles against GLFW** (engine_core.c, engine_api.c, config.c via config.h, 010 test); `AbyssalWindowLayer windowLayer`/`AbyssalWindowDatas windowDatas` members; `config_t`, `main_datas_t` (CLI) defined here | B2: drop the include and the window members. B3: file rewritten as the private `struct abyssal_engine` + core internal API (draft `engine_core.h`); `config_t` becomes `abyssal_engine_settings` in `engine.h`; `main_datas_t` moves to platform/glfw |
| `engine/src/core/engine_core.c` | `preInitialize` calls `windowLayer.preInitialize` (glfwInit) before instance creation; `initialize` creates window + surface; `run` delegates to the GLFW loop; `clean` destroys the window; settings loaded after the VkInstance; run failure returns success and skips clean (leak); `abyssalListGpus` duplicates `abyssal_engine_list_gpus` | B2: remove window calls. B3: lifecycle replaced by create/frame/destroy (`core/engine_core.c`), list-gpus merged into one renderer function |
| `engine/src/rendering/vulkan/vulkan_renderer.c` | Includes `window/window_layer.h`; `getRequiredCreateInfoExtensions()` calls `glfwGetRequiredInstanceExtensions` (l.122-155); creates the `VkInstance` in `preinitialize` (before settings, before any surface); `drawFrame` ignores the results of acquire/present (no `VK_ERROR_OUT_OF_DATE_KHR` handling => resize impossible), `vkQueueWaitIdle` every frame, command buffers pre-recorded once (cannot show changing data), `WIDTH/HEIGHT` 1920x1080 fallback extent; unprefixed global symbols (`cleanup`, `drawFrame`, `createInstance`...) | B2: extensions come from `abyssal_engine_host.vk_instance_extensions` (+ debug-report ext added by the renderer). B4: split into `renderer_init/create_resources/resize/destroy_resources/render/shutdown` (draft `renderer.h`), per-frame recording from `RenderExtract`, OUT_OF_DATE -> swapchain recreate, extent from the surface event, dynamic viewport |
| `engine/src/rendering/vulkan/vulkan_renderer.h` | `NEED_L_DEFINITION` pulls `window/window_layer.h` and **defines** `const bool enableValidationLayers` in a header; `AbyssalGraphicEngine` vtable; `VulkanDatas` mixes instance/device/surface/swapchain state | B2: remove the window include, move `enableValidationLayers` into the .c (driven by `settings.debug` in B4). B4: `VulkanDatas` kept as the body of `struct renderer` (no rewrite) |
| `engine/src/api/engine_api.{c,h}` | Old public API create/run/destroy (+ `abyssal_engine_main`, options, CLI, chdir, config path) — **the engine owns the loop** (`run` blocks until the window closes) | B3: replaced (no concurrent API) by `src/api/engine.{c,h}` (draft `engine.h`); CLI/INI/chdir/`main` move to platform/glfw; `list_gpus`/`version` kept |
| `engine/src/config/{config,cli}.{c,h}` | Host concerns (INI file, command line, `--list-gpus`, paths) inside the engine; `config.h` includes `engine_core.h` (=> GLFW) | B2: moved unchanged (git mv) to `platform/glfw/src/config/`; `config_t` typedef'd to `abyssal_engine_settings` |
| `engine/CMakeLists.txt`, `engine/Makefile`, `bld/Makefile_engine` | Compile `window_layer.c` into the engine, add `platform/glfw/src` to the engine include path, GLFW cflags for the engine and the unit test; `.dll`/pkg-config link `glfw3`; engine Makefile builds `bin/main.exe` from `platform/glfw/demo/main.c` | B2: engine targets lose every GLFW flag; new targets `abyssal_platform_glfw` (lib) + `abyssal_glfw_demo` (exe) in `platform/glfw/{CMakeLists.txt,Makefile}`; `Requires.private` without glfw3 |
| `platform/glfw/CMakeLists.txt`, `demo/main.c` | Demo links the engine (which contains the platform) + GLFW | B2: links `abyssal_platform_glfw`; `main()` -> `abyssal_platform_glfw_main()` |
| `engine/tst/011_test_api.c` | Tests the old options/create/run API; links GLFW | B3: rewritten for the new API, **headless** (no GLFW, no Vulkan) |
| `engine/tst/010_test_config_cli.c` | Tests config/cli (moving to platform) + gpu_selection (staying) | B2: config/cli part moves to `platform/glfw/tst/010_test_config_cli.c`; gpu_selection part stays in `engine/tst/012_test_gpu_selection.c` |
| `apps/01_.../src/main.c` (357 l.) | Uses `abyssal_engine_create(options with argv/config)/run` (engine loop), `abyssal_engine_list_gpus`, `print_gpus` | B5: owns the loop through `platform_glfw` (section 4 of migration.md) |
| `platform/android/` (nested repo) | Own fork of `vulkan_renderer.c` driven from Kotlin through JNI (`VulkanRenderer.kt` -> `JNIEXPORT`), does not use `libabyssal_engine`; GameActivity/EGL path present but not built | Out of B1-B5 scope; later becomes `platform/android/src/android_{bridge,surface,input}.c` calling `abyssal_engine_*` (no JNI rendering) |
| `launcher/` (nested repo) | None: no GLFW, no engine link; talks to `bin/main.exe` through `docs/engine-contract.md` (`--list-gpus`, `--config`) | **Unchanged**, as long as `abyssal_platform_glfw_main` keeps the contract |

## 3. Where `GLFWwindow*` circulates

Only `GlfwDatas.window` (inside `AbyssalWindowDatas`, inside `AbyssalDatas`, the
global engine context). Readers: `window_layer.c` only (create, show/focus,
`glfwCreateWindowSurface`, loop, destroy). The renderer never reads the window,
**but** the engine context embeds it and every engine TU sees the GLFW type
through `engine_core.h`. The renderer's only real GLFW call is
`glfwGetRequiredInstanceExtensions` (plus the implicit requirement that
`glfwInit` ran first). The other mentions in `vulkan_renderer.c` (l.554-560,
803-824, 1478, 2105, 2122, 2283) are comments.

## 4. Vulkan object ownership today

| Object | Created by (file: function) | When | Destroyed by |
|---|---|---|---|
| `VkInstance` (+ debug report callback) | vulkan_renderer.c: `createInstance`, `setupDebugCallback` | `preInitialize`, before settings and surface; extensions from GLFW | `cleanup` (last) |
| `VkSurfaceKHR` | window_layer.c: `createSurface` -> `glfwCreateWindowSurface`, written into `VulkanDatas.surface` | `initialize` | **renderer** `cleanup` (`vkDestroySurfaceKHR`) — creator and destroyer differ |
| physical device, `VkDevice`, queues | vulkan_renderer.c: `pickPhysicalDevice` (needs the surface for present support), `createLogicalDeviceWithQueues` | `initialize` | `cleanup` |
| swapchain, image views, render pass, pipeline, framebuffers | `createSwapChain` ... `createFramebuffers` | `initialize`, once (never recreated) | `cleanup` |
| command pool / buffers (pre-recorded), 2 semaphores | `createCommandPool`, `createCommandBuffers`, `createSemaphores` | `initialize` | `cleanup` |
| GLFW window | window_layer.c `initGlfw` | `initialize` | `abyssalWindowLayerClean` (after the renderer, correct order) |

Presentation is `vkQueuePresentKHR` inside `drawFrame` (renderer). There is no
"swap buffers": with Vulkan and `GLFW_NO_API`, `glfwSwapBuffers` is invalid.

## 5. Main loop

`window_layer.c: abyssalWindowLayerRun` (`while(!glfwWindowShouldClose)`),
reached from `abyssal_engine_run` -> `start` -> `run`. It lives in the platform
file but is driven by the engine and calls the renderer vtable directly.

## 6. Dynamic allocations (code lines, comments excluded)

| File | malloc/calloc/realloc/strdup | free | Path |
|---|---|---|---|
| rendering/vulkan/vulkan_renderer.c | 26 malloc, 2 realloc (`pushBackSet`, `pushInStringArray`) | 32 | **init only**: extension/layer string arrays (11), Vulkan enumerations (6), queue create infos (2), debug callback handle (1), swapchain images/views/framebuffers/command buffers (4), SPIR-V file (1). `drawFrame`: **0** |
| api/engine_api.c | 2 malloc, 2 calloc, 1 strdup | 21 | create (handle, paths), list_gpus, main (argv filter) |
| core/engine_core.c | 1 malloc, 1 strdup | 2 | list-gpus, default config path |
| config/config.c | 3 strdup, 1 realloc (dead code in comment) | 3 | settings load |
| config/cli.c | 1 malloc, 1 strdup | 1 | absolute path |
| audio/audio_engine.c | 1 realloc | 1 | `playSword` OGG decode (never called) |
| resources/png.c | 2 malloc | 1 | `load_png_image` (never called) |
| window_layer.c, gpu_selection.c, threads_manager.c, resources_manager.c, return_codes.c | 0 | 0 | — |

Conclusion: the current per-frame path (`glfwPollEvents` + `drawFrame`) is
already allocation-free. All allocations are init/teardown; the ones of the
renderer become "surface (re)creation" allocations (allowed by the mission),
the others move to the platform or disappear (engine CPU state goes into the
host-provided `engine_memory` block).

## 7. Threading

- `core/threads_manager.c`: 4 stubs printing a line, **no thread is created**;
  vtable built by `abyssalEngineCreation`, never initialized or run.
- `audio/audio_engine.c`: initialize/run/shutdown/clean are stubs; `playSword`
  (OpenAL + `usleep` polling, blocking) is never called. No audio device is
  opened today, so OpenAL Soft's internal mixer thread is not started.
- No mutex anywhere. Every engine call runs on the main thread.

=> The "no engine-owned thread in v0" rule is already met; phase B keeps it.

## 8. Kept untouched (or moved without code change)

`core/return_codes.{c,h}` and the four `*_exceptions.h` X-macro tables (become the
public status vocabulary; only *additions* at the end of the enum),
`rendering/gpu/gpu_selection.{c,h}`, `resources/{resources_manager,resources_loader,png}`,
`audio/audio_engine.{c,h}`, `core/threads_manager.{c,h}` (kept, not wired in the
frame), `config/{config,cli}.{c,h}` (moved to platform/glfw by `git mv`, code
unchanged), shaders, the launcher, `libs/c_utils`, `libs/vulkan_utils`, the
Vulkan setup functions of `vulkan_renderer.c` (re-sequenced, not rewritten).

Note: `return_codes.h` lives in `engine/src/core/`, not in `libs/c_utils`.

## 9. Pre-existing defects that matter for phase B

1. `return_codes.h` declares `abyssalReturnCodeToString`, `return_codes.c` defines
   `abyssalErrorCodeToString` (link error for any caller) and `#undef RETURN`
   instead of `#undef EXCEPTION`. Fix in B3 (public `abyssal_engine_status_string` needs it).
2. `createInstance`/`setupDebugCallback` results ignored; `start()` returns success
   after a failed `run()` and skips `clean()` (leak + exit code 0 on runtime failure,
   contrary to the contract).
3. Validation layers are compile-time (`NDEBUG`), the `debug` setting is not used.
4. `available_gpu_calculation` is never computed (code commented out).
5. Swapchain never recreated, results of acquire/present ignored, `vkQueueWaitIdle`
   per frame, static command buffers: required changes for resize and for
   rendering anything from a `RenderExtract`.
6. Window is fullscreen and non-resizable: resize cannot be tested without a
   windowed option (B2 adds it on the platform side).
7. Global unprefixed symbols in a static library (`cleanup`, `drawFrame`,
   `createInstance`, `pushBackSet`...): collision risk for games; make them `static` in B4.
