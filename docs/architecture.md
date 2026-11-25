# Architecture — Abyssal Engine (Phase B3/B4)

<a name="schema"/>
## (a) ASCII architecture schema

The system has three principal layers (plus the app). Dependency arrows point from callee to caller; data flows upward.

```
[APP]                     [PLATFORM-GLFW]                  [ENGINE CORE]
  |                           |                              |
  | abyssal_platform_glfw_run()                              |
  |   poll_events()  ---->       engine_process_events()       |
  |   now_ns()  ---->            engine_update_timing()        |
  |   abyssal_engine_frame() --->                            |
  |                             engine_core_step()             |
  |                             engine_core_render()         |
  |                             renderer_render()            |
  |                             vkQueuePresentKHR()          |
  |                             host.present() (opt.)        |
  |                                 ^                      |
  |                      engine_host.vk_create_surface()   |
  |                      engine_host.vk_instance_extensions|
  |                                 |                      |
[ENGINE CORE]                                                       |
  | engine_create()                                                 |
  | engine_frame()                                                  |
  | engine_step()                                                   |
  | engine_render()                                                 |
  | engine_destroy()                                                |
  | query_memory()                                                  |
  | state_hash()                                                    |
  |---------------------------------------------------------------->|
  |                          [RENDERING / VULKAN]                   |
  |                          renderer_setup()/init/create_resources/ |
  |                          renderer_resize()                       |
  |                          renderer_destroy_resources()            |
  |                          renderer_render() (acquire+record+submit+present)|
  |                          dynamic viewport/scissor                  |
  |                          push constant (interpolated angle)         |
  |                          fence instead of vkQueueWaitIdle            |
  |                                 ^                              |
  |                         VkSurfaceKHR (host bridge)               |
  |                                 |                              |
  |                        VkInstance (created once)                |
```

**What crosses each boundary:**

| Boundary | From | To | Data |
|---|---|---|---|
| **app <-> platform** | `abyssal_platform_glfw_run()` | engine | `events` (abyssal_engine_event*), `now_ns` (uint64_t), `host` (abyssal_engine_host) |
| **platform <-> engine host** | `abyssal_platform_glfw_fill_host()` | engine | `vk_instance_extensions` (const char* const*), `vk_instance_extension_count` (uint32_t), `vk_create_surface` callback, `present` callback, `log`, `read_file`, `user` |
| **engine <-> rendering** | `engine_core_frame()` / `engine_core_render()` | renderer | `previous`/`current` render extracts, `alpha` (float), `drawable_width/height`, `host` (via engine->renderer->desc.host) |
| **rendering <-> Vulkan** | `renderer_render()` | Vulkan API | `VkInstance`, `VkDevice`, `VkQueue`, `VkSwapchainKHR`, `VkCommandBuffer`, `VkFence` — all owned by the renderer; surface created via `vkCreate*SurfaceKHR` bridge |

<a name="responsibilities"/>
## (b) Module responsibility table (real directories)

| Module | Real directory | Responsibility |
|---|---|---|
| **api** | `engine/src/api/` | Public API: `engine.h`, `config_t`/`config.c`, `memory` layout, `events` POD, `render_extract`, `step`/`render` impl, `state_hash` |
| **core** | `engine/src/core/` | Engine struct, timing (`engine_timing`/`engine_update_timing`), pending event queue (`engine_event_queue`), `engine_process_events`, `engine_core_step`, `engine_core_render`, `engine_core_frame`, `engine_memory_carve`, `engine_core_destroy` |
| **events** | `engine/src/events/` | Pending input event queue (`engine_event_queue`), `engine_event_is_input`, 32-byte `abyssal_engine_event` POD |
| **simulation** | `engine/src/simulation/` | `engine_sim_state` (POD, fixed-point angle, deterministic `sim_step`), `engine_build_render_extract` |
| **memory** | `engine/src/memory/` | Linear arena (`engine_arena`) for block carving, `engine_query_memory`, `engine_memory_carve` |
| **rendering** | `engine/src/rendering/` | `renderer.h` boundary, `renderer_desc`, `renderer_setup`/`init`/`create_resources`/`resize`/`destroy_resources`/`render`/`shutdown`, `renderer_state_size`, GPU selection |
| **platform/glfw/src/api** | `platform/glfw/src/api/` | `platform_glfw.h`, `fill_host`, `poll_events`, `now_ns`, `get_drawable_size`, config+CLI parsing, `--list-gpus` |
| **platform/glfw/src/window** | `platform/glfw/src/window/` | GLFW window management, `vk_create_surface` callback (`glfwCreateWindowSurface`) |
| **platform/glfw/src/input** | `platform/glfw/src/input/` | Event ring, GLFW callbacks -> normalized `abyssal_engine_event`, gamepad diffing |
| **platform/glfw/src/config** | `platform/glfw/src/config/` | `config_t`/`cli` parsing, INI/CLI -> `abyssal_engine_settings`, `--list-gpus` formatting |
| **platform/glfw/src/runtime** | `platform/glfw/src/runtime/` | `glfw_main` (`abyssal_platform_glfw_main`), main loop, `--surface-cycle`, `--resize-test`, `--stats` |
| **launcher** | `launcher/` | Independent repo; talks to engine only through `docs/engine-contract.md` (config + CLI). No GLFW, no platform types. |

**Dependency rule (checked in B5):** `engine/` includes neither GLFW nor NDK headers; links neither. `platform/*` -> `engine`; `launcher` -> nothing.

<a name="frame-walkthrough"/>
## (c) Step-by-step frame walkthrough

The function `abyssal_engine_frame(engine, now_ns, events, event_count, stats)` is the sole frame entry point. The host (platform) calls it once per displayed frame. Zero allocation occurs on the normal path.

```
1. host poll -> abyssal_engine_frame(e, now_ns, events, n, &stats)
   ──────────────────────────────────────────────────────────────
2. State check
   - if engine->state == ENGINE_STATE_DESTROYED -> RETURN(ENGINE_STATE_EXCEPTION)
   - if engine->state == ENGINE_STATE_READY -> first frame init

3. engine_process_events(engine, events, event_count, stats)
   - SURFACE_CREATED(w,h) -> if host.vk_create_surface:
       * if renderer not initialized: renderer_init() (VkInstance + debug)
       * renderer_create_resources(renderer, w, h) (surface + device + swapchain + sync + pipeline)
       * stats->surface_changed = 1
     - SURFACE_RESIZED(w,h) -> if renderer_has_surface: renderer_resize(renderer, w, h); stats->surface_changed = 1
     - SURFACE_DESTROYED -> renderer_destroy_resources(renderer); stats->surface_changed = 1
     - QUIT -> engine->quit_requested = 1
     - input events (KEY/MOUSE/GAMEPAD) -> engine_event_queue_push (overflow -> stats->events_dropped)
     - ABYSSAL_EV_NONE / unknown -> ignored

4. engine_update_timing(&engine->timing, now_ns, &timing)
   - First frame or clock went back: re-base, simulate nothing (0 steps), alpha ignored
   - Normal: frame_dt_ns = now_ns - last_now_ns; accumulator_ns += frame_dt_ns
   - steps = accumulator_ns / step_ns (integer division, exact ns)
   - Catch-up clamp: if steps > max_steps_per_frame:
       * steps_dropped = steps - max_steps_per_frame
       * steps = max_steps_per_frame
     else: steps_dropped = 0
   - accumulator_ns -= steps * step_ns
   - alpha = (float)(accumulator_ns / step_ns) clamped to [0, 1)
     (float rounding: if alpha >= 1.0f -> alpha = 0.99999994f)
   - stats->frame_dt_ns = frame_dt_ns; stats->steps = steps; stats->steps_dropped = steps_dropped; stats->alpha = alpha

5. N steps (0 .. max_steps_per_frame)
   - for i = 0; i < timing.steps; i++
       engine_core_step(engine)
     - Pointer swap (no copy): old `current` becomes `previous`, old `previous` becomes `current`
     - sim_step(sim, pending_events) — first step only; pending kept for next frame when N == 0
     - engine_build_render_extract(sim, current) — SimState -> RenderExtract (POD, fixed size)
     - engine_event_queue_clear(pending) — consumed after step

6. Render once with alpha
   - engine_core_render(engine, engine->previous, engine->current, timing.alpha, stats)
   - If no surface or drawable size is 0x0 (minimized): RETURN_SUCCESS no-op (rendered = 0)
   - renderer_render(renderer, previous, current, alpha, &result)
       * acquire next image from swapchain
       * record command buffer: clear colour from extract, draw triangle with push constant (interpolated angle)
       * submit to queue with VkFence (no vkQueueWaitIdle)
       * vkQueuePresentKHR(presentInfo)
       * If acquire/present result == OUT_OF_DATE or SUBOPTIMAL:
           - renderer_resize() is called internally; result->swapchain_recreated = 1
       * result->rendered = 1 if image submitted successfully
   - if result->rendered && engine->host.present != NULL:
       engine->host.present(engine->host.user) — optional host swap (e.g. GL/EGL); NULL on Vulkan
   - stats->rendered = result->rendered
   - if result->swapchain_recreated: stats->surface_changed = 1

7. Final stats
   - stats->has_surface = (uint8_t)renderer_has_surface(engine->renderer)
   - stats->quit_requested = (uint8_t)(engine->quit_requested || engine->sim->exit_requested)
   - Return first error status from steps 3 or 6

```

### Numeric example — 60 Hz step, 144 Hz display, catch-up clamp

| Parameter | Value |
|---|---|
| `step_ns` (fixed timestep) | 16,666,667 ns ≈ 16.67 ms (60 Hz) |
| `max_steps_per_frame` | 5 (catch-up clamp) |
| Monitor refresh | 144 Hz → frame time ≈ 6.944 ms → `frame_dt_ns` = 6,944,444 ns |

**Frame 1** (monotonic clock start):
- `timing->started = 0` → re-base, 0 steps, `alpha = 0` (not used)
- `stats.steps = 0`, `stats.steps_dropped = 0`, `stats.alpha = 0`

**Frame 2** (6.944 ms later):
- `frame_dt_ns = 6,944,444`
- `accumulator_ns = 6,944,444`
- `steps = 6,944,444 / 16,666,667 = 0` (int division)
- `alpha = 6,944,444 / 16,666,667 ≈ 0.416`
- `stats.steps = 0`, `stats.steps_dropped = 0`, `stats.alpha ≈ 0.416`
- 0 simulation steps; render with alpha from idle state

**Frame 3** (another 6.944 ms):
- `frame_dt_ns = 6,944,444`
- `accumulator_ns = 6,944,444 + 6,944,444 = 13,888,888`
- `steps = 13,888,888 / 16,666,667 = 0` (still < 1 step)
- `alpha = 13,888,888 / 16,666,667 ≈ 0.833`
- `stats.steps = 0`, `stats.steps_dropped = 0`, `stats.alpha ≈ 0.833`

**Frame 4** (another 6.944 ms):
- `frame_dt_ns = 6,944,444`
- `accumulator_ns = 13,888,888 + 6,944,444 = 20,833,332`
- `steps = 20,833,332 / 16,666,667 = 1` (first full step)
- `alpha = (20,833,332 - 1 * 16,666,667) / 16,666,667 ≈ 0.250`
- `stats.steps = 1`, `stats.steps_dropped = 0`, `stats.alpha ≈ 0.250`
- 1 `engine_core_step`: swap pointers, `sim_step`, build `current` extract
- Render with alpha blending `previous -> current`

**Frame 5** (another 6.944 ms):
- `frame_dt_ns = 6,944,444`
- `accumulator_ns = (20,833,332 - 16,666,667) + 6,944,444 = 11,111,109`
  *(accumulator retained the remainder 4,166,665 + new frame_dt)*
  Actually: accumulator was 20,833,332 - 16,666,667 = 4,166,665 (remainder). Add 6,944,444 = 11,111,109.
- `steps = 11,111,109 / 16,666,667 = 0` 
  Wait, let me recompute. After frame 4, accumulator_ns = 4,166,665 (the remainder after 1 step). Then frame_dt = 6,944,444. New accumulator = 4,166,665 + 6,944,444 = 11,111,109.
- `steps = 11,111,109 / 16,666,667 = 0` (still less than 1 step)
- `alpha = 11,111,109 / 16,666,667 ≈ 0.667`
- `stats.steps = 0`, `stats.steps_dropped = 0`, `stats.alpha ≈ 0.667`

**Frame 6** (another 6.944 ms):
- accumulator = 11,111,109 + 6,944,444 = 18,055,553
- `steps = 18,055,553 / 16,666,667 = 1`
- `alpha = (18,055,553 - 16,666,667) / 16,666,667 ≈ 0.083`
- `stats.steps = 1`, `stats.steps_dropped = 0`, `stats.alpha ≈ 0.083`

**Frame 7** (another 6.944 ms):
- accumulator = (18,055,553 - 16,666,667) + 6,944,444 = 8,333,330 + 6,944,444 = 15,277,774
- `steps = 15,277,774 / 16,666,667 = 0`
- `alpha ≈ 0.917`

**Frame 8** (another 6.944 ms):
- accumulator = 15,277,774 + 6,944,444 = 22,222,218
- `steps = 22,222,218 / 16,666,667 = 1` (with remainder 5,555,551)
- `alpha = 5,555,551 / 16,666,667 ≈ 0.333`
- etc.

If the clock jumps forward fast (e.g. 100 ms in one frame):
- accumulator = 100,000,000 ns
- `steps = 100,000,000 / 16,666,667 = 6`, but `max_steps_per_frame = 5` → **clamp**: `steps = 5`, `steps_dropped = 6 - 5 = 1`
- `alpha = (100,000,000 - 5 * 16,666,667) / 16,666,667 = (100,000,000 - 83,333,335) / 16,666,667 ≈ 0.999`
- 5 simulation steps run, 1 dropped; the excess time is discarded (no spiral of death)

<a name="surface-lifecycle"/>
## (d) Surface lifecycle table

| Situation | Platform sends | Engine does | Status |
|---|---|---|---|
| **PC start** | `SURFACE_CREATED(w,h)` on first poll | `renderer_init()` (VkInstance + debug report) + `renderer_create_resources()` (physical device, VkDevice, queues, command pool, sync objects, pipeline layout, render pass/pipeline, swapchain, image views, framebuffers) | VkInstance created **once**; device-level objects **kept** across destroy; swapchain-level objects created here |
| **PC resize / restore** | `SURFACE_RESIZED(w,h)` | `renderer_resize()` — recreates swapchain-level objects (swapchain, image views, framebuffers, command buffers); dynamic viewport/scissor updated | `VK_ERROR_OUT_OF_DATE_KHR` or `VK_SUBOPTIMAL_KHR` handled internally; `stats->surface_changed = 1` |
| **PC minimize** | `SURFACE_RESIZED(0,0)` | Keep all GPU resources; **skip render** this frame; `stats->surface_changed = 1`; frame excluded from perf stats | `0x0` = minimized, nothing rendered |
| **PC close** | `QUIT` event | `engine->quit_requested = 1`; app calls `abyssal_engine_destroy()` (GPU teardown) then platform shutdown | Device/instance destroyed only in `abyssal_engine_destroy` |
| **Android APP_CMD_TERM_WINDOW** | `SURFACE_DESTROYED` inside frame command handler | `renderer_destroy_resources()` — destroys swapchain-level objects + `VkSurfaceKHR`; **device kept** (physical device, VkDevice, queues, command pool, sync objects, pipeline layout, render pass/pipeline) | Device-level objects survive; swapchain recreated on INIT_WINDOW |
| **Android APP_CMD_INIT_WINDOW** | `SURFACE_CREATED(w,h)` | `renderer_create_resources()` on the existing device — recreates swapchain-level objects only | No full re-creation of instance/device |
| **`--surface-cycle N`** (debug) | Every N frames: `SURFACE_DESTROYED` then `SURFACE_CREATED(w,h)` | Full lifecycle recreation: `renderer_destroy_resources()` then `renderer_init()` + `renderer_create_resources()` | Used for validation; no leak / validation errors expected |

**Key invariants:**
- `VkInstance` created at first `SURFACE_CREATED`, destroyed only in `abyssal_engine_destroy`
- Device-level objects (physical device, VkDevice, queues, command pool, sync objects, pipeline layout, render pass/pipeline) created **once** and **kept** across `SURFACE_DESTROYED`
- Swapchain-level objects (swapchain, image views, framebuffers, command buffers) + `VkSurfaceKHR` destroyed on `SURFACE_DESTROYED` and recreated on `SURFACE_CREATED`
- `SURFACE_RESIZED` and `VK_ERROR_OUT_OF_DATE_KHR`/`VK_SUBOPTIMAL_KHR` recreate the swapchain-level objects only
- `0x0` (minimized) = nothing rendered; `stats->surface_changed = 1`; excluded from performance statistics
- Dynamic viewport/scissor (no pipeline rebuild on resize)
- Per-frame command recording with push constant (interpolated angle from render extract) and extract clear colour
- Fence instead of `vkQueueWaitIdle` for present synchronization

<a name="memory-model"/>
## (e) Memory model

| Phase | Allocation | Location |
|---|---|---|
| `abyssal_engine_query_memory(config)` | Measures block size, **no allocation** | Host calls `malloc()` of computed size only |
| `abyssal_engine_create(host, config, memory)` | **Zero allocation**, no Vulkan, no file read | Carves the host-provided block via linear arena |
| `abyssal_engine_frame()` (normal path) | **Zero allocation** | Per-frame command recording reuses existing Vulkan command pool |
| Allowed allocation points (flag `surface_changed`) | `renderer_init`, `renderer_create_resources`, `renderer_resize`, `renderer_destroy_resources` | The 26 existing `malloc()` in `vulkan_renderer.c` (enumerations, swapchain image arrays, SPIR-V buffer) remain as-is in v0; replacing with fixed arrays/arena is possible later |

**Block layout (arena-carved, zeroed at create):**

```
[ abyssal_engine struct ]           (magic, state, host copy, config copy, last_error,
                                    timing, pending queue, sim, previous extract, current extract,
                                    drawable_width/height, shaders_dir)
[ renderer state ]                  (VulkanDatas: VkInstance, VkDevice, queues,
                                    command pool, sync objects, pipeline layout,
                                    render pass/pipeline — kept across surface destroy)
[ SimState ]                        (engine_sim_state: tick, input_state, angle_q32,
                                    speed_q32, color_index, paused, exit_requested)
[ 2 × RenderExtract ]               (abyssal_engine_render_extract: tick, angle_q32, reserved, clear_color[4])
[ Pending events ]                  (max_pending_events × abyssal_engine_event, 32 bytes each)
[ String copies ]                   (config.settings.version, gpu, resources_dir, shaders_dir)
```

- **Alignment:** `alignof(max_align_t)` — `malloc()` is sufficient for the host.
- **Expected total:** < 16 KiB (before renderer state; with renderer state it depends on Vulkan datas size).
- The same carving code runs twice: once with `base == NULL` to measure (`query_memory`), and once on the real block (`create`). Sizes and offsets **cannot diverge**.

<a name="headless"/>
## (f) Headless + determinism

- `sim_step(sim, events, n)` depends **only** on `(sim_state, events of that step, step_ns)`. It never reads `now_ns`, timestamps (order only), or host services.
- **Replay:** the list of event batches per step, driven through `abyssal_engine_step`. Same binary + same machine + same event log → bit-identical simulation state.
- `sim_state` is **POD** (plain old data), zeroed once with `memset` at init, and updated only by `sim_step`. Two runs can be compared with `memcmp` (test in B3: `014_test_determinism.c`).
- Angles are **fixed-point** unsigned 32-bit fractions of a turn (`angle_q32`, 2^32 = 360°, wraps). No floating-point accumulation in the evolving state.

**Headless mode:**
- Host with **no** Vulkan bridge: `SURFACE_CREATED` is rejected (`INVALID_PARAMETER_EXCEPTION`, engine still usable).
- `present` is `NULL`; frames only simulate (`rendered = 0`).
- `state_hash()` returns a 64-bit FNV-1a hash of the simulation state bytes for replay / determinism checks.

<a name="threading"/>
## (g) Threading

- **No engine thread.** The caller thread (the host/platform loop) owns the engine context.
- Every function of an engine instance must be called from the same thread (the one that delivers the surface events and owns the graphics context).
- No function locks; the normal frame path does not allocate.
- Audio in v0 is not wired in the frame; OpenAL Soft's internal mixer thread is a driver thread, accepted as "not an engine thread."

<a name="glfw-free"/>
## (h) GLFW-free rule

- **Check:** `engine/tst/check_glfw_free.sh` scans `engine/src/` for `#include <GLFW>` or `glfw*` symbols in the built library.
- **Command:** `make check_glfw_free` runs the script; `ctest abyssal_engine_glfw_free` is the CTest filter name.
- **Acceptance:** `nm -g libabyssal_engine.a | grep -i glfw` must be empty; no code hit for GLFW in `engine/src/`.
- **Rules (CONVENTIONS §5):** `engine/` never includes or links GLFW (`ABYSSAL_GLFW` flag, `-I ../platform/glfw/src`, `glfw3` in libs/`Requires.private`). `platform/glfw` does.

---

*Status:* B4 renderer parts = **phase B4, in progress** — the lead will finalize swapchain recreation, fence usage, and dynamic viewport/scissor details. All other sections reflect the implemented B3 state.