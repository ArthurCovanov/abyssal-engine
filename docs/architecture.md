# Architecture — Abyssal Engine

Describes the code as implemented in this repository (phase B, B1–B5). Every
file, function, target and number cited here was checked against the sources
or measured. Android and the launcher are not part of this tree (§10).

## 1. Layers and host boundary

```
 +------------------------------------------------------------------+
 | APP   platform/glfw/demo/main.c or a game                       |
 |       abyssal_platform_glfw_main()  — or, explicitly:           |
 |       glfw init, fill_host, abyssal_engine_create, run, destroy |
 +----------------------------+-------------------------------------+
                              |
 +----------------------------v-------------------------------------+
 | PLATFORM  platform/glfw   (libabyssal_platform_glfw)             |
 |   GLFW window · GLFW callbacks -> abyssal_engine_event ring      |
 |   monotonic now_ns · INI + CLI · run loop · Vulkan surface bridge|
 +------+------------------------------------------------^---------+
        | abyssal_engine_frame(now_ns, events[], n)       |
        | (one call per displayed frame)                  | engine_host callbacks
        v                                                 | (called BY the engine)
 +------+-------------------------------------------------+---------+
 | ENGINE  engine/   (libabyssal_engine)  no GLFW, no NDK, no clock |
 |                                                                  |
 |  api/         engine.c            public entry points, checks    |
 |  core/        engine_core.c       private struct, frame steps    |
 |               timing.c            fixed-timestep accumulator     |
 |  events/      event_queue.c       pending input queue            |
 |  simulation/  sim_state.c         SimState, sim_step (POD)       |
 |               render_extract.c    SimState -> RenderExtract      |
 |  memory/      arena.c             carves the host memory block   |
 |  rendering/   renderer.h          internal renderer boundary     |
 |               vulkan/vulkan_renderer.c   the only backend        |
 +----------------------------------+-------------------------------+
                                    | Vulkan calls (this file only)
                                    v
                VkInstance · VkDevice · VkSurfaceKHR · VkSwapchainKHR
```

The platform fills `abyssal_engine_host` once (`abyssal_platform_glfw_fill_host`);
the engine copies it at `abyssal_engine_create`:

```
abyssal_engine_host (api/engine.h)
  user                     passed back to every callback
  present                  NULL for Vulkan: the renderer presents inside the frame.
                           Hook for a GL/EGL backend, called once per rendered frame.
  log                      NULL = stdout (INFO/DEBUG) / stderr (WARNING/ERROR)
  read_file                declared, NOT called in v0 (shaders are read with fopen)
  vk_instance_extensions   + vk_instance_extension_count (GLFW: glfwGetRequiredInstanceExtensions)
  vk_create_surface        called by the engine on each SURFACE_CREATED
                           (GLFW: glfwCreateWindowSurface). NULL/0 everywhere = headless.
```

Dependency rule: `engine/` includes and links neither GLFW nor NDK headers
(enforced, §8). `platform/*` depends on `engine`, never the reverse.

## 2. Module responsibilities

| Module (directory) | Main files | Responsibility |
|---|---|---|
| api | `engine/src/api/engine.h`, `engine.c` | Public contract (the only engine header installed). Argument and state checks, then delegation: `abyssal_engine_query_memory`, `_create`, `_frame`, `_destroy`, `_step`, `_render`, `_state_hash`, `_list_gpus`, `_version`, `_config_init`, `_status_string`, `_last_error`, `_render_extract_size`. |
| core | `core/engine_core.{h,c}` | Private `struct abyssal_engine`; memory carving (`engine_memory_carve`); event processing (`engine_process_events`); steps and frame (`engine_core_step`, `engine_core_render`, `engine_core_frame`); `engine_core_destroy`; `engine_fail`, `engine_log`. |
| core | `core/timing.{h,c}` | Integer-ns fixed-timestep accumulator (`engine_timing_init`, `engine_update_timing`). The engine never reads a clock. |
| core | `core/return_codes.{h,c}`, `core/*_exceptions.h` | Status vocabulary (`AbyssalReturnCode`, X-macro tables), shared with the platform. |
| events | `events/event_queue.{h,c}` | Fixed-capacity pending input queue (`engine_event_queue_*`), `engine_event_is_input`. Storage is inside the engine block. |
| simulation | `simulation/sim_state.{h,c}` | `engine_sim_state` (POD), `sim_step` (applies input events, advances the demo rotation), `sim_state_hash` (FNV-1a). |
| simulation | `simulation/render_extract.{h,c}` | `abyssal_engine_render_extract` (POD), `engine_build_render_extract`, `render_extract_angle_radians` (interpolation). |
| memory | `memory/arena.{h,c}` | Linear arena (`engine_arena_init/push/used`). Never calls `malloc`. |
| rendering | `rendering/renderer.h` | Internal boundary: `renderer_*` functions, `renderer_desc`, `renderer_frame_result`. Receives extracts and sizes only: never `SimState`, never a window type. |
| rendering | `rendering/vulkan/vulkan_renderer.{h,c}` | Vulkan backend: instance, debug report, device, surface, swapchain, render pass and pipeline, command recording, synchronisation. |
| rendering | `rendering/gpu/gpu_selection.{h,c}` | Pure GPU id/name parsing and selection (`gpuSelection*`). |
| rendering | `rendering/shaders/*.vert`, `*.frag` | GLSL sources, compiled to `res/shaders/triangle.vert.spv` and `base.frag.spv`. |
| not in the frame | `audio/audio_engine.{h,c}`, `resources/*`, `core/threads_manager.{h,c}` | Compiled into the library, not called by `abyssal_engine_frame` in v0 (no audio, no resource loading, no engine thread). |
| platform api | `platform/glfw/src/api/platform_glfw.{h,c}` | Public PC runtime API: config, `init`/`shutdown`, `fill_host`, `poll_events`, `push_event`, `now_ns`, `get_drawable_size`, `run` (the loop), `load_settings`/`free_settings`, `print_gpus`, `main`. |
| platform window | `src/window/glfw_window.{h,c}`, `glfw_surface.{h,c}` | Window creation and destruction; WSI bridge (`glfw_surface_instance_extensions`, `glfw_surface_create`). |
| platform input | `src/input/glfw_input.{h,c}` | GLFW callbacks and gamepad diffing into a fixed event ring; GLFW key -> HID table; sticky QUIT (`quit_pending`). |
| platform config | `src/config/config.{h,c}`, `cli.{h,c}` | Defaults < INI < CLI -> `abyssal_engine_settings`; usage text; `CLI_EXIT_USAGE` = 2. |
| platform runtime | `src/runtime/glfw_main.c` | `abyssal_platform_glfw_main`: CLI, `--help`, `--list-gpus`, chdir, settings, window, engine create, loop, teardown. |

## 3. Frame walkthrough

`abyssal_engine_frame(engine, now_ns, events, event_count, stats)` is the frame
entry point. The host calls it once per displayed frame. `stats` may be NULL.

```
abyssal_engine_frame  (api/engine.c)
  a. checks: engine live (magic, not destroyed); events != NULL when count > 0;
     stats zeroed (a local struct when stats == NULL)
  b. engine_core_frame  (core/engine_core.c)
     1. frame_index++, events_received = count
     2. engine_process_events, in order:
          SURFACE_CREATED(w,h)   store size; surface_changed = 1
                                 no vk_create_surface -> INVALID_PARAMETER (headless)
                                 renderer_init if not yet done (instance)
                                 renderer_create_resources(w,h)
          SURFACE_RESIZED(w,h)   store size; surface_changed = 1
                                 if renderer initialized: renderer_resize(w,h)
          SURFACE_DESTROYED      surface_changed = 1; renderer_destroy_resources
          QUIT                   quit_requested = 1
          KEY/MOUSE/GAMEPAD      engine_event_queue_push; full -> stats.events_dropped++
          NONE / unknown         ignored
        Errors are recorded (first one returned); processing continues.
     3. engine_update_timing(now_ns)                          (core/timing.c)
     4. for i < timing.steps: engine_core_step
          swap previous <-> current (pointers, no copy)
          sim_step(pending batch): the whole pending batch goes to the first
              step; later steps of the same frame get an empty batch
          clear pending; engine_build_render_extract(sim -> current)
     5. engine_core_render(previous, current, alpha)
          no swapchain (renderer_has_surface == 0) or drawable 0x0 -> no-op
          else renderer_render:
            wait in-flight fence[frame]; acquire image; reset fence
            wait imagesInFlight[image]; reset command buffer; record:
              clear colour from current extract; dynamic viewport/scissor;
              push constants {angle = interpolated, aspect}; draw triangle
            submit (wait imageAvailable[frame], signal renderFinished[image], fence)
            vkQueuePresentKHR
            OUT_OF_DATE / SUBOPTIMAL: swapchain rebuilt (§4), stats.surface_changed = 1
          if rendered and host.present != NULL: host.present(user)
     6. stats.has_surface = renderer_has_surface()     (swapchain ready)
        stats.quit_requested = quit_requested || sim.exit_requested
        return the first error of steps 2 and 5
```

`engine_update_timing` (integer nanoseconds):

```
first call, or now_ns < last now_ns:  re-base; steps = 0; alpha = 0
otherwise:  frame_dt = now_ns - last; last = now_ns; accumulator += frame_dt
            steps = accumulator / step_ns
            accumulator -= steps * step_ns            (ALL whole steps are removed)
            if steps > max_steps: steps_dropped = steps - max_steps; steps = max_steps
            alpha = (float)(accumulator / step_ns); if alpha >= 1.0f -> 0.99999994f
```

Defaults when a config field is 0 (`core/engine_core.h`): `sim_step_ns` 16 666 667
(60 Hz), `max_steps_per_frame` 5, `max_pending_events` 256.

### Numeric example — 60 Hz step, 144 Hz display

Step = 16 666 667 ns. A 144 Hz display delivers a frame every 6 944 444 ns.
Start from a clean engine: frame 1 re-bases the clock. Values follow the
integer algorithm above (computed with a Python mirror of `timing.c`).

| Frame | dt (ns) | accumulator before steps | steps | steps_dropped | remainder (ns) | alpha |
|---|---|---|---|---|---|---|
| 1 | 0 (re-base) | 0 | 0 | 0 | 0 | 0.000 |
| 2 | 6 944 444 | 6 944 444 | 0 | 0 | 6 944 444 | 0.417 |
| 3 | 6 944 444 | 13 888 888 | 0 | 0 | 13 888 888 | 0.833 |
| 4 | 6 944 444 | 20 833 332 | 1 | 0 | 4 166 665 | 0.250 |
| 5 | 6 944 444 | 11 111 109 | 0 | 0 | 11 111 109 | 0.667 |
| 6 | 6 944 444 | 18 055 553 | 1 | 0 | 1 388 886 | 0.083 |
| 7 | 6 944 444 | 8 333 330 | 0 | 0 | 8 333 330 | 0.500 |
| 8 | 6 944 444 | 15 277 774 | 0 | 0 | 15 277 774 | 0.917 |
| 9 | 6 944 444 | 22 222 218 | 1 | 0 | 5 555 551 | 0.333 |

Frames 2–9 (8 frames, 55 555 552 ns) run 3 steps (55 555 552 / 16 666 667 = 3.33).
Alpha is the remainder over one step, always in [0, 1): the render interpolates
`previous -> current` with it.

Catch-up clamp, isolated 100 ms frame (accumulator 0 before):
100 000 000 / 16 666 667 = 5 whole steps, remainder 16 666 665. No clamp (5 ≤ 5):
`steps_dropped = 0`, `alpha = 0.99999988`.

Catch-up clamp, 1.005 s hitch (accumulator 0 before):
1 005 000 000 / 16 666 667 = 60 whole steps. Run 5, `steps_dropped = 55`,
remainder 4 999 980 (all 60 steps leave the accumulator), `alpha = 0.2999988 ≈ 0.300`.
The dropped time is discarded: no catch-up spiral.

## 4. Surface lifecycle

The platform owns the window and sends surface events carrying the drawable size
in pixels. The engine owns the Vulkan objects. Object groups (`rendering/renderer.h`):

- INSTANCE — `renderer_init`: `VkInstance`, plus the debug report when `debug=1`
  and `VK_LAYER_KHRONOS_validation` is installed (missing layer = warning, validation off).
- DEVICE — first `renderer_create_resources`: physical device pick, `VkDevice` and queues,
  command pool (`RESET_COMMAND_BUFFER`), 2 frames in flight (acquire semaphore and fence,
  fence created signaled), pipeline layout with push constants. Kept until `renderer_shutdown`.
- RENDER PASS + PIPELINE — built with the first swapchain; not destroyed with the swapchain;
  rebuilt only when the swapchain format changes; destroyed with the device.
- SURFACE — `VkSurfaceKHR` from `host.vk_create_surface` on every `renderer_create_resources`;
  destroyed by `renderer_destroy_resources`.
- SWAPCHAIN — swapchain (old one passed as `oldSwapchain`), image views, framebuffers,
  one command buffer and one render-finished semaphore per swapchain image.

| Situation | Platform sends | Engine does | Observable |
|---|---|---|---|
| First start | `SURFACE_CREATED(w,h)` (queued by `abyssal_platform_glfw_init`) | `renderer_init` once; `renderer_create_resources`: surface, DEVICE, render pass/pipeline, SWAPCHAIN | `surface_changed = 1`; `has_surface = 1` |
| Created at 0x0 | `SURFACE_CREATED(0,0)` | surface and DEVICE built; swapchain **deferred** (`SWAPCHAIN_DEFERRED`), not built | `has_surface = 0`; no render until a non-zero resize |
| Resize | `SURFACE_RESIZED(w,h)` | size stored; if the renderer is initialized, `renderer_resize`: `vkDeviceWaitIdle`, SWAPCHAIN rebuilt (only when device and surface exist). Viewport and scissor are dynamic: no pipeline rebuild | `surface_changed = 1` |
| Minimize | `SURFACE_RESIZED(0,0)` | size stored, all GPU objects kept, no render (`engine_core_render` returns early) | `surface_changed = 1`, `rendered = 0`, frame excluded from perf |
| Restore after deferral | `SURFACE_RESIZED(w,h)`, non-zero | `renderer_resize` builds the deferred swapchain | `surface_changed = 1` |
| Out of date during render | (renderer-internal) | acquire `VK_ERROR_OUT_OF_DATE_KHR`: device idle, SWAPCHAIN rebuilt, frame skipped. `VK_SUBOPTIMAL_KHR` on acquire, or `VK_SUBOPTIMAL_KHR` / `VK_ERROR_OUT_OF_DATE_KHR` on present: rebuilt after the frame. Done inside `renderer_render`, not through `renderer_resize` | `swapchain_recreated` -> `surface_changed = 1`; `rendered = 0` on the acquire-OUT_OF_DATE path only |
| Destroy surface | `SURFACE_DESTROYED` | `vkDeviceWaitIdle`; SWAPCHAIN objects and `VkSurfaceKHR` destroyed. DEVICE, render pass/pipeline and instance **kept** | `surface_changed = 1`; `has_surface = 0` |
| Re-create surface | `SURFACE_CREATED(w,h)` | any leftover swapchain destroyed; new surface via the callback; `renderer_init` **not** called again; the kept device checks present support; SWAPCHAIN rebuilt | `surface_changed = 1` |
| Close | `QUIT` | `quit_requested = 1`. The host stops calling the frame, then `abyssal_engine_destroy` -> `renderer_shutdown` (surface, SWAPCHAIN, DEVICE objects, debug callback, instance), then platform shutdown | `stats.quit_requested = 1` |
| `--surface-cycle N` (debug) | every N frames the platform queues `SURFACE_DESTROYED` then `SURFACE_CREATED(drawable size)` | the two rows above, same instance and device | `surface_changed = 1` on those frames |
| Headless (no bridge) | `SURFACE_CREATED` | rejected with `INVALID_PARAMETER_EXCEPTION`; no Vulkan call | `rendered = 0`; `has_surface = 0` |

Invariants:
- `VkInstance` is created by the first `renderer_init`, destroyed only in `abyssal_engine_destroy`.
- DEVICE objects are created once and kept across `SURFACE_DESTROYED`.
- The engine destroys `VkSurfaceKHR` itself (no second callback). The surface must be gone
  before the native window is destroyed: `abyssal_engine_destroy` runs before platform shutdown.
- A failed create leaves the engine usable; a later `SURFACE_CREATED` retries.

## 5. Memory model

| Phase | Allocation | Notes |
|---|---|---|
| `abyssal_engine_query_memory(config)` | none | measure pass only (same carving code, base = NULL) |
| `abyssal_engine_create(host, config, memory, out)` | none; no Vulkan; no file read | carves the host block; `renderer_setup` only zeroes the state |
| `abyssal_engine_frame` normal path | none | recording and submit reuse the command pool and sync objects |
| surface events; OUT_OF_DATE / SUBOPTIMAL recreation | yes, in `vulkan_renderer.c` | 24 `malloc`/`calloc`/`realloc` sites, all on init/create/resize/destroy/recreate paths; `renderer_render`'s record/submit/present path has none. Kept as-is in v0. |

Measured: `engine/tst/011_test_api.c` prints `ok query_memory (size 9568, alignment 16)`
for the default config (`abyssal_engine_config_init`, no strings). The 9 568 bytes
include the renderer state (`renderer_state_size()`). The size grows with the settings
strings (the test checks it).

Block layout, carved in this order (`engine_memory_carve`; each piece zeroed):

```
[ struct abyssal_engine ]     magic, state, host copy, config copy, last_error,
                              timing, pending-queue header, pointers to the sim and extracts,
                              drawable size, quit flag, shaders_dir
[ struct renderer ]           VulkanDatas + desc (size = renderer_state_size())
[ engine_sim_state ]          tick, input state, angle, speed, colour index, flags
[ render extract A ]          abyssal_engine_render_extract (previous)
[ render extract B ]          abyssal_engine_render_extract (current)
[ pending events ]            max_pending_events x 32-byte abyssal_engine_event
[ strings ]                   settings.version, settings.gpu, resources_dir,
                              shaders_dir = "<resources_dir>/shaders"
```

- Alignment: `_Alignof(max_align_t)` (16 on this build), so `malloc` is enough.
- `query_memory` and `create` run the same carving code: sizes and offsets cannot diverge.
- `create` checks `memory->size` and the base alignment. The host frees the block after `abyssal_engine_destroy`.

## 6. Headless and determinism

Simulation (`sim_step`, `simulation/sim_state.c`):
- Applies the step's input events in order (keys by USB HID usage, mouse position and
  buttons, wheel in 16.16 fixed point, gamepad buttons, axes and connection). Then, unless
  paused, `angle_q32 += speed_q32_per_step` (unsigned wrap = one turn), then `tick++`.
- Angles are `uint32` fractions of a turn (2^32 = 360°). The default speed is a quarter turn
  per second scaled to one step. The evolving state has no floating-point accumulation.
- Demo bindings: Right/Left (or D-pad) change the speed by a quarter of the default, clamped to
  ±4x; Space (or START) pauses; Enter (or A) cycles the clear colour; Escape (or BACK) sets
  `exit_requested`, which makes the frame report `quit_requested`.
- Depends only on `(sim_state, events of the step, step_ns)`. It never reads a clock or calls the host.
- `sim_state` is POD, zeroed with `memset` at init. `abyssal_engine_state_hash` = 64-bit FNV-1a over its bytes.

Replay and determinism:
- `abyssal_engine_step(engine, events, n, extract_out)` runs one step (the same
  `engine_process_events` and `engine_core_step` as a frame, without timing or render).
  Same binary, same machine and same event log give the same state hash. Cross-platform
  bit-identity is not required (mission §8).
- No determinism test file exists in the tree yet (the B3 draft name `014_test_determinism.c`
  is not present). The headless lifecycle and argument errors are covered by `tst/011_test_api.c`.

Headless mode:
- A host without `vk_create_surface` is headless: `SURFACE_CREATED` is rejected with
  `INVALID_PARAMETER_EXCEPTION` (the engine stays usable), `present` is NULL, frames only
  simulate (`rendered = 0`), and `abyssal_engine_render` is a no-op. No Vulkan function is
  called, not even at destroy.

## 7. Threading

- No engine thread. The caller's thread owns the engine: every `abyssal_engine_*` call on an
  instance must come from that thread, the one that delivers the surface events. No function locks.
- GLFW callbacks run inside `glfwPollEvents`, on the same thread (`glfw_input.h`).
- The normal frame path does not allocate. Host callbacks are bounded: `present` once per
  rendered frame, `vk_create_surface` only on surface create.
- Not wired in v0: `audio_engine` (OpenAL) and `threads_manager`. If audio is wired later,
  OpenAL Soft's internal mixer thread is a driver thread, not an engine thread.

## 8. GLFW-free enforcement

`engine/tst/check_glfw_free.sh <engine_dir> [lib.a]` runs three gates:

1. Sources: `grep -rniE 'glfw' engine/src` must find nothing. Comments count.
2. Build files: `engine/CMakeLists.txt`, `engine/Makefile` and `engine/bld/*` must not contain
   `glfw3`, `GLFW_`, `-lglfw` or `ABYSSAL_GLFW`. Path mentions under `platform/glfw` are allowed.
3. Archive (optional, when `lib.a` is given): `nm -A lib.a | grep -i glfw` must be empty
   (UCRT64 `nm` preferred).

It prints `GLFW-free check: OK` (exit 0), or the offenders and `GLFW-free check: FAIL` (exit 1).

How to run:
- `make -C engine check_glfw_free`: target of `engine/Makefile`. Depends on `lib/libabyssal_engine.a`,
  then runs the script on it.
- `make -C engine unit_tests` (`bld/Makefile_tests`): depends on `check_glfw_free`.
- CTest `abyssal_engine_glfw_free` (`engine/CMakeLists.txt`): registered when
  `ABYSSAL_ENGINE_BUILD_TESTS` is ON (default) and bash is found.

Engine public headers never include GLFW. The platform adds the GLFW include paths and link
flags; the engine never sees them.

## 9. Validation and tests

Engine (`make -C engine unit_tests`, or CMake + `ctest`):
- `abyssal_engine_unit_tests` = `tst/012_test_gpu_selection.c` (plain C, GPU id parsing and selection).
- `abyssal_engine_api_tests` = `tst/011_test_api.c` (plain C, links `libabyssal_engine` only, headless).
- `abyssal_engine_glfw_free` = the gate of §8.
- Catch2 suites `tst/000_test_main.cpp`, `001`, `003`–`005`: built by `make -C engine test`
  (Makefile only, not ported to CMake). `006_test_openal.cpp` is not in the Makefile.

Platform (`make -C platform/glfw unit_tests`, or `ctest`):
- `abyssal_platform_glfw_config_tests` = `tst/010_test_config_cli.c`.
- `abyssal_platform_glfw_input_tests` = `tst/020_test_glfw_input.c`.

PC smoke (needs a display and a GPU):
- Build the demo first: `make -C platform/glfw demo` produces `bin/main.exe`. Then
  `make -C platform/glfw smoke` runs `tst/smoke_pc.sh bin/main.exe`; logs go to `tst/out/smoke`.
  Opt-in CTest `abyssal_platform_glfw_smoke`: `ABYSSAL_PLATFORM_GLFW_SMOKE=ON`.

| Scenario | Arguments (after `bin/main.exe`) | Pass criteria (from `smoke_pc.sh`) |
|---|---|---|
| S1 | `--windowed --max-frames 120 --stats` | exit 0; status 0; `rendered > 0` |
| S2 | `--windowed --resize-test --max-frames 200 --stats` | exit 0; status 0; `surface_frames >= 4` |
| S3 | `--windowed --surface-cycle 30 --max-frames 200 --stats` | exit 0; status 0; `surface_frames >= 6`; `rendered > 0` |
| S4 | `--debug --windowed --surface-cycle 30 --resize-test --max-frames 200 --stats` | exit 0; no validation error in the log; SKIP if the Khronos layer is missing |
| S5 | `--list-gpus` | exit 0; at least one GPU line, all matching the expected format |
| S6 | `--help` | exit 0 |
| S7 | `--bogus` | exit 2 (`CLI_EXIT_USAGE`) |

The `--stats` summary line is printed by `print_summary` (`platform_glfw.c`) as
`Run summary: frames=… rendered=… surface_frames=… … status=… quit=…`.

## 10. Not in this tree, known limits

- Android (`platform/android`): not present in this repository; the same engine API is meant to
  sit on an NDK bridge.
- Launcher: independent repository. It talks to the engine only through `docs/engine-contract.md`.
- `host.read_file`: declared, unused in v0. Shaders are read with `fopen` from `<resources_dir>/shaders`.
- `stats.has_surface` is the renderer's swapchain-ready flag, not "a surface exists": after
  `SURFACE_CREATED(0,0)` it is 0 although the surface exists.
- `vkQueueWaitIdle` is not used. `vkDeviceWaitIdle` remains on the rare paths: resize, destroy,
  OUT_OF_DATE / SUBOPTIMAL recreation, and shutdown.
- Only input events reach the simulation. Surface and quit events stay at frame level.

## 11. Files by responsibility

- Public: `engine/src/api/engine.{h,c}` (installed as `abyssal_engine/engine.h`); `platform/glfw/src/api/platform_glfw.{h,c}`.
- Frame and state: `engine/src/core/{engine_core,timing,return_codes}.{h,c}`, `core/*_exceptions.h`, `events/event_queue.{h,c}`, `simulation/{sim_state,render_extract}.{h,c}`, `memory/arena.{h,c}`.
- Rendering: `rendering/renderer.h`, `rendering/vulkan/vulkan_renderer.{h,c}`, `rendering/gpu/gpu_selection.{h,c}`, `rendering/shaders/*`.
- Not in the frame: `audio/audio_engine.{h,c}`, `core/threads_manager.{h,c}`, `resources/*`.
- Engine tests: `tst/011_test_api.c`, `tst/012_test_gpu_selection.c`, `tst/00[0-6]_*.cpp` (Catch2), `tst/al*.c`; gate `tst/check_glfw_free.sh`.
- Platform: `src/window/glfw_{window,surface}.{h,c}`, `src/input/glfw_input.{h,c}`, `src/config/{config,cli}.{h,c}`, `src/runtime/glfw_main.c`, `demo/main.c`; tests `tst/010_test_config_cli.c`, `tst/020_test_glfw_input.c`, `tst/smoke_pc.sh`.
