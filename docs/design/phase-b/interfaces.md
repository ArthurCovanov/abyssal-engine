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

# Phase B1 — Interfaces: engine / renderer / platform

Companion of `audit.md`. Exact signatures are in the draft headers (not built):

| Draft | Target file | Visibility |
|---|---|---|
| `draft/engine.h` | `engine/src/api/engine.h` -> installed `include/abyssal_engine/engine.h` | public (the only engine contract) |
| `draft/engine_exceptions.h` | `engine/src/core/engine_exceptions.h` (+ 1 line in `return_codes.h`) | public (installed with `return_codes.h`) |
| `draft/engine_core.h` | split into `core/`, `events/`, `simulation/`, `memory/` (list in the header) | internal |
| `draft/renderer.h` | `engine/src/rendering/renderer.h`, implemented by `rendering/vulkan/vulkan_renderer.c` | internal |
| `draft/platform_glfw.h` | `platform/glfw/src/api/platform_glfw.h` -> installed `include/abyssal_platform_glfw/platform_glfw.h` | public (PC runtime) |

The drafts were checked with `gcc -std=c11 -Wall -Wextra -fsyntax-only` (with the
current `core/*.h`), `sizeof(abyssal_engine_event) == 32`.

## 1. Modules and responsibilities

```
app (apps/01_*, platform/glfw/demo)     owns main(), CLI of the game, launcher flow, THE LOOP
   |  platform_glfw.h
platform/glfw (libabyssal_platform_glfw) window, VkSurfaceKHR creation, GLFW events -> engine events,
   |                                     monotonic clock, INI/CLI/--list-gpus (PC contract)
   |  engine.h  (host table + events + frame)
engine (libabyssal_engine, no GLFW)      api/      thin public entry points, argument checks
                                         core/     engine struct, frame orchestration, timing, return codes
                                         events/   pending input queue, input state
                                         simulation/ SimState, sim_step, RenderExtract building
                                         memory/   single-block layout
                                         rendering/ renderer.h boundary, vulkan/ backend, gpu/ selection
                                         audio/ resources/ threads_manager: kept, not wired in v0
```

Dependency rule (checked in B5): `engine/` includes neither GLFW nor NDK headers,
links neither; `platform/*` -> `engine`; `launcher` -> nothing.

## 2. Key decisions (proposed; ⚑ = needs the user's OK, see §9)

1. **⚑ Engine owns VkInstance/VkDevice/swapchain; platform owns the native window and creates the VkSurfaceKHR** through the host bridge
   `vk_instance_extensions[] + vk_create_surface(user, VkInstance, &VkSurfaceKHR)`.
   Why, given the code: instance creation (app info, API 1.3, validation layers,
   debug report, extension assembly — ~450 lines of `vulkan_renderer.c`) depends
   on engine settings (`debug`, GPU selection) and is shared with `--list-gpus`;
   only two things are window-system specific: the WSI extension names and the
   `vkCreate*SurfaceKHR` call — exactly the bridge. On Android the window (and
   thus the surface) is lost/recreated while instance and device survive: the
   engine keeps them across `EV_SURFACE_DESTROYED`. Headless = no extension, no
   callback, no Vulkan call at all. The mission rule "the platform owns the
   context" is respected for the window-bound part (surface). Rejected
   alternative: platform creates the VkInstance and passes it in -> the platform
   must know validation/debug policy, two copies of instance code (PC/Android),
   `list_gpus` needs a platform instance, and `engine.h` must expose Vulkan types.
   The bridge uses `void*`/`uint64_t` so `engine.h` does not include `vulkan.h`
   (`uint64_t` is the size of `VkSurfaceKHR` on 32 and 64 bit; static asserts in
   the renderer). The engine destroys the surface (pure Vulkan call) when it
   processes `EV_SURFACE_DESTROYED` -> no second callback.
2. **⚑ `present` is optional and NULL for Vulkan.** Vulkan presentation is
   `vkQueuePresentKHR`, which needs the swapchain the renderer owns; it runs
   inside `abyssal_engine_frame` (mission rule kept: nothing to call after the
   frame). `glfwSwapBuffers` is invalid on a `GLFW_NO_API` window. `host.present`
   stays as the frame-boundary hook for a GL/EGL backend; no `platform_glfw_present`.
3. **Status = `AbyssalReturnCode`** (`typedef AbyssalReturnCode abyssal_engine_status`).
   `return_codes.h` + the `*_exceptions.h` tables become installed public
   headers; new rows only appended (`ENGINE_EXCEPTIONS`, last), so existing
   values do not move. Internal functions keep returning `AbyssalReturnInfo`
   (code + file + line); the engine stores the last one (`abyssal_engine_last_error`).
   The platform reuses `WINDOW_LAYER_*`. Process exit codes 0/1/2 become an app
   concern (`abyssal_platform_glfw_main`).
4. **⚑ Public symbols keep the `abyssal_` prefix** (CONVENTIONS §4: code symbols keep
   it; a static lib exporting `engine_create`/`engine_frame` would collide easily).
   Mission names map 1:1: `engine_frame` -> `abyssal_engine_frame`,
   `EV_SURFACE_CREATED` -> `ABYSSAL_EV_SURFACE_CREATED`, `platform_glfw_init` ->
   `abyssal_platform_glfw_init`. Types are snake_case like `config_t`/`cli_options_t`.
   Internal functions keep the mission names (`engine_process_events`,
   `engine_update_timing`, `engine_build_render_extract`, `renderer_*`);
   file-local helpers of `vulkan_renderer.c` become `static`.
5. **⚑ Header layout**: no `engine/include/` directory (CONVENTIONS §3: headers beside
   sources, public ones in `src/api/`). `src/api/engine_api.{c,h}` is renamed
   (`git mv`) to `src/api/engine.{c,h}` and installed as
   `include/abyssal_engine/engine.h`, with `core/return_codes.h` and
   `core/*_exceptions.h` under `include/abyssal_engine/core/`. pkg-config
   `Cflags: -I${prefix}/include -I${prefix}/include/abyssal_engine`; consumers
   write `#include <abyssal_engine/engine.h>`. CONVENTIONS §3/§4 updated in B2
   (`abyssal_engine_api.h` is no longer a frozen name since the API changes anyway).
6. **⚑ Settings stay `config_t` fields, parsed by the platform.** `config_t` becomes
   the public `abyssal_engine_settings` (same 9 fields, same names); `config.c` /
   `cli.c` move unchanged to `platform/glfw/src/config/` with
   `typedef abyssal_engine_settings config_t;`. `--list-gpus` printing,
   `--help`, chdir to `<game>/`, `--config` resolution move to
   `abyssal_platform_glfw_main` / `load_settings`. The enumeration itself stays in
   the engine (`abyssal_engine_list_gpus`, stateless, reuses the renderer instance
   code; the launcher-in-process flow of the app needs it).
7. **Sequencing**: the new API replaces the old one in **B2** (GLFW cannot leave
   the engine while the engine owns the loop; a temporary callback API would be
   throw-away work). B2 ships the final `engine.h` signatures with a minimal
   implementation (surface events + quit + existing `drawFrame`); B3 fills
   timing/simulation/extracts; B4 the renderer lifecycle.

## 3. Public contract summary (`draft/engine.h`)

```c
typedef AbyssalReturnCode abyssal_engine_status;
abyssal_engine_memory_req abyssal_engine_query_memory(const abyssal_engine_config* config);
abyssal_engine_status abyssal_engine_create(const abyssal_engine_host* host, const abyssal_engine_config* config,
                                            const abyssal_engine_memory* memory, abyssal_engine** out);
abyssal_engine_status abyssal_engine_frame(abyssal_engine* engine, uint64_t now_ns,
                                           const abyssal_engine_event* events, uint32_t event_count,
                                           abyssal_engine_frame_stats* stats);
void                  abyssal_engine_destroy(abyssal_engine* engine);
/* advanced */
size_t                abyssal_engine_render_extract_size(const abyssal_engine* engine);
abyssal_engine_status abyssal_engine_step(abyssal_engine* engine, const abyssal_engine_event* events,
                                          uint32_t event_count, abyssal_engine_render_extract* extract_out);
abyssal_engine_status abyssal_engine_render(abyssal_engine* engine, const abyssal_engine_render_extract* previous,
                                            const abyssal_engine_render_extract* current, float alpha);
/* utilities */
void abyssal_engine_config_init(abyssal_engine_config*);   const char* abyssal_engine_status_string(abyssal_engine_status);
AbyssalReturnInfo abyssal_engine_last_error(const abyssal_engine*);
abyssal_engine_status abyssal_engine_list_gpus(abyssal_engine_gpu*, size_t capacity, size_t* count);
const char* abyssal_engine_version(void);
```

Adaptations of the mission examples: `create` returns a status and writes
`*out` (project convention, errors carry a return code); `step`/`render` return
a status; `void*` extracts became the opaque `abyssal_engine_render_extract*`
(size from `abyssal_engine_render_extract_size`).

`abyssal_engine_host` (minimal): `user`, `present` (opt.), `log` (opt., needed
for Android logcat, NULL = stdout/stderr), `read_file` (opt., needed for Android
APK assets, NULL = stdio), `vk_instance_extensions/count`, `vk_create_surface`.
Called a bounded number of times: `present` once per rendered frame, `read_file`
and `vk_create_surface` only in surface frames, `log` on warnings/errors.

`abyssal_engine_event`: 32-byte POD `{timestamp_ns, type, device, union}`;
surface events carry drawable `width_px/height_px`; keys are USB HID usages
(platform-neutral, Android maps `AKEYCODE_*` to the same table); gamepad uses
the standard layout (GLFW = SDL = Android).

`abyssal_engine_frame_stats`: `frame_index, frame_dt_ns, steps, steps_dropped,
alpha, events_received, events_dropped, rendered, has_surface,
surface_changed` (exclude from perf), `quit_requested`. The engine never reads
the clock, so CPU/GPU durations are measured by the host around the call.

## 4. Platform API summary (`draft/platform_glfw.h`)

`config_init / init / shutdown / fill_host / poll_events(platform, events, capacity, *count) / now_ns / get_drawable_size`
+ PC contract helpers `load_settings / free_settings / print_gpus / main`.
GLFW callbacks (key, mouse, scroll, framebuffer size, iconify, close) push into
a fixed ring allocated once at init; `poll_events` drains it (no allocation);
gamepads are polled with `glfwGetGamepadState` and diffed into events.
New window options (platform side, not engine settings): fullscreen (default,
current behaviour) / windowed + resizable (needed to test resize).

## 5. Internal API summary (`draft/engine_core.h`, `draft/renderer.h`)

| Function | Role |
|---|---|
| `engine_process_events(e, events, n, stats)` | SURFACE_CREATED -> (`renderer_init` once) + `renderer_create_resources`; SURFACE_RESIZED -> `renderer_resize`; SURFACE_DESTROYED -> `renderer_destroy_resources`; QUIT -> flag; input -> pending queue |
| `engine_update_timing(timing, now_ns, result)` | integer-ns accumulator, `steps <= max_steps`, excess dropped (`steps_dropped`), `alpha = acc / step` |
| `engine_core_step(e, extract_out)` | swap previous/current pointers; `sim_step(sim, pending)`; `engine_build_render_extract(sim, current)`; clear pending |
| `sim_step(sim, events, n, step_ns)` | `input_state_apply` then deterministic update (no clock, no host call) |
| `engine_build_render_extract(sim, out)` | SimState -> RenderExtract (the renderer's only input) |
| `renderer_setup/init/create_resources/resize/destroy_resources/render/shutdown/list_gpus` | see lifetimes in `renderer.h` |

SimState vs RenderExtract: `sim_state` (tick, input_state, demo state) is read
and written only by `simulation/`; the renderer includes `renderer.h` which only
knows `abyssal_engine_render_extract`. Two extract buffers live in the engine,
`previous`/`current` are pointers swapped at each step (no copy); the renderer
interpolates `previous -> current` with `alpha`.

## 6. Memory model

- `abyssal_engine_query_memory(config)` = aligned sum of `struct abyssal_engine`
  (sim state + 2 extracts + timing + host/config copies) + `renderer_state_size()`
  (the `VulkanDatas` struct) + `max_pending_events * 32` + copies of the setting
  strings. Expected order: < 16 KiB. Alignment `alignof(max_align_t)`: the host
  can use `malloc`. Same function (`engine_memory_layout_compute`) used by
  `create` to carve the block: numbers cannot diverge.
- `abyssal_engine_create`: no allocation, no Vulkan, no file read.
- `abyssal_engine_frame`, normal path: **zero allocation** (the current
  `drawFrame` already is; per-frame command recording in B4 reuses the pool).
- Allowed allocation points (all flagged `surface_changed`): `renderer_init`,
  `renderer_create_resources`, `renderer_resize`, `renderer_destroy_resources` —
  i.e. the 26 existing `malloc` of `vulkan_renderer.c` (enumerations,
  swapchain image arrays, SPIR-V buffer) stay as they are in v0. Replacing them
  with fixed arrays/arena is possible later, not required by the mission.
- Removed from the engine: handle `calloc`, path `strdup/malloc` (api, core),
  config/cli strings (go to the platform with their files).

## 7. Frame sequence

```
host loop:  poll_events(events) ; now = now_ns()
abyssal_engine_frame(e, now, events, n, &stats)
  1. state check (FAILED/DESTROYED -> ENGINE_STATE_EXCEPTION)
  2. engine_process_events      surface lifecycle (may create/destroy GPU objects: surface_changed=1),
                                QUIT, input -> pending (overflow -> events_dropped)
  3. engine_update_timing       -> steps (0..max_steps), steps_dropped, alpha
  4. steps x engine_core_step   swap(prev,cur); sim_step(pending on the 1st step, none after); build(cur)
                                (0 steps: pending input kept for the next frame)
  5. if surface && size != 0x0: renderer_render(prev, cur, alpha)   acquire, record, submit, vkQueuePresentKHR
                                (OUT_OF_DATE/SUBOPTIMAL -> renderer_resize, surface_changed=1)
                                host.present(user) if not NULL
  6. stats.quit_requested = QUIT received || sim.exit_requested
host: stop when status != RETURN_SUCCESS or stats.quit_requested; abyssal_engine_destroy; platform shutdown
```

Surface lifecycle:

| Situation | Platform sends | Engine does |
|---|---|---|
| PC start | `SURFACE_CREATED(w,h)` on first poll | `renderer_init` (instance) + `create_resources` (surface via callback, device, swapchain...) |
| PC resize / restore | `SURFACE_RESIZED(w,h)` | `renderer_resize` |
| PC minimize | `SURFACE_RESIZED(0,0)` | keep resources, skip render |
| PC close | `QUIT` | `quit_requested=1`; app calls `destroy` (GPU teardown) then platform shutdown |
| Android `APP_CMD_TERM_WINDOW` | `SURFACE_DESTROYED` in a frame call **inside the command handler** | `renderer_destroy_resources` (swapchain + surface), device kept |
| Android `APP_CMD_INIT_WINDOW` | `SURFACE_CREATED(w,h)` | `create_resources` on the existing device |

Android needs nothing more in `engine_host` than GLFW does, except the two
optional services `log` and `read_file`.

## 8. Determinism and headless

- `sim_step` depends only on `(sim_state, events of that step, step_ns)`; it
  never reads `now_ns`, timestamps (order only) or host services. Replay = the
  list of event batches per step, driven through `abyssal_engine_step`.
  `sim_state` is POD, zeroed with `memset` at init, so two runs can be compared
  with `memcmp` (test in B3).
- Headless: host with no Vulkan bridge; `SURFACE_CREATED` is then rejected
  (`INVALID_PARAMETER_EXCEPTION`, engine still usable); `present` NULL; frames
  only simulate (`rendered = 0`).

## 9. Decisions for the user (with recommendation)

| # | Question | Recommendation |
|---|---|---|
| D1 | Who owns `VkInstance`? | Engine; platform gives WSI extensions + creates the surface (§2.1). |
| D2 | `present()` with Vulkan | Optional hook, NULL on PC/Android Vulkan; the renderer presents (`vkQueuePresentKHR`) inside `engine_frame`. |
| D3 | Public symbol names | `abyssal_` prefix (`abyssal_engine_frame`, `ABYSSAL_EV_*`) per CONVENTIONS §4. |
| D4 | Public header | `engine/src/api/engine.h` -> `include/abyssal_engine/engine.h` (+ return codes), no `engine/include/`. |
| D5 | INI / CLI / `--list-gpus` | `platform/glfw` (PC runtime) now; extract to a small shared lib only if Android must read `config.ini`. Enumeration stays in the engine. |
| D6 | Optional host services `log`, `read_file` | Keep both (Android logcat and APK assets); NULL on PC. |
| D7 | Audio / threads in v0 | Not wired in the frame, files kept unchanged; no engine thread. When audio is wired, OpenAL Soft's internal mixer thread is a driver thread, accepted as "not an engine thread". |
| D8 | Old API (`create/run/main`, options) | Removed in B2 together with the demo/app/test port (no compatibility shim). |
| D9 | Game logic | v0 SimState = demo state (rotating triangle driven by input). How a game plugs its simulation is a later design (no speculative hook now). |
| D10 | `debug` setting | Now known before instance creation: drives validation layers (was compile-time `NDEBUG`); missing layers -> warning, not failure. |

## 10. Risks

| Risk | Mitigation |
|---|---|
| B2 breaks the app/demo/tests (API replaced) | Port demo, app `main.c`, 011 in the same stage; run the workspace recipe (abyssal-workspace-verify) before integration |
| `glfwGetRequiredInstanceExtensions` strings die at `glfwTerminate` | Contract: `abyssal_engine_destroy` before platform shutdown (documented in both headers) |
| Vulkan handles through `void*`/`uint64_t` | Static asserts in `vulkan_renderer.c`; single call site |
| Swapchain recreation never exercised so far (acquire/present results ignored) | B4 handles `OUT_OF_DATE/SUBOPTIMAL`; B5 `--surface-cycle N` and resize tests |
| vsync (FIFO) blocks inside `engine_frame` | Expected (host thread); stats exclude nothing for it; measured by the host |
| `vkQueueWaitIdle` per frame | Kept in B2/B3, replaced by a fence in B4 (no behaviour change) |
| Input lost when a frame runs 0 steps | Pending queue carried over; overflow counted in `events_dropped` |
| Global unprefixed symbols in a static lib | B4 makes `vulkan_renderer.c` helpers `static` |
| Launcher contract (`main.exe --list-gpus`, `--config`) | `abyssal_platform_glfw_main` keeps it; B5 diffs `--list-gpus` output before/after |
