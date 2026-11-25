# Abyssal Engine — README

## Architecture

Pointer to the full architecture description: [docs/architecture.md](../docs/architecture.md).

The engine is a passive library (`libabyssal_engine`) driven frame-by-frame by a host
platform (PC: `platform/glfw`; Android: NDK bridge). No window, no main loop, no
thread, no clock, no platform dependency inside the engine itself.

## Frame API summary (verified against `engine.h`)

The public API is defined in `engine/src/api/engine.h` and installed as
`<prefix>/include/abyssal_engine/engine.h`. Key functions:

| Function | Purpose |
|---|---|
| `abyssal_engine_query_memory(config)` | Pure function: returns required bytes + alignment. No OS/Vulkan call. |
| `abyssal_engine_create(host, config, memory, out)` | Carve the host-provided memory block (arena). No allocation, no Vulkan, no file read. |
| `abyssal_engine_frame(engine, now_ns, events, event_count, stats)` | **One frame**: process events (surface lifecycle, quit, input → pending queue) → fixed-timestep update (`engine_update_timing`) → 0..max_steps `engine_core_step` (pointer swap + `sim_step` + `engine_build_render_extract`) → render once with alpha (`engine_core_render`) → optional `host.present`. Zero allocation on the normal path. |
| `abyssal_engine_step(engine, events, event_count, extract_out)` | Process events then run **one** simulation step deterministic. Bit-identical replay via `abyssal_engine_state_hash`. |
| `abyssal_engine_render(engine, previous, current, alpha)` | Render previous/current interpolated with alpha. No-op without a surface / minimized. Calls `host.present` if set. |
| `abyssal_engine_destroy(engine)` | Release GPU objects (device, surface, instance) via `renderer_shutdown`. Invalidate engine magic. |
| `abyssal_engine_state_hash(engine)` | 64-bit FNV-1a hash of the simulation state bytes (determinism check). |
| `abyssal_engine_last_error(engine)` | Last failure info (`AbyssalReturnInfo`). |
| `abyssal_engine_config_init(config)` | Initialize config with defaults (step_ns, max_steps, max_pending_events). |
| `abyssal_engine_status_string(status)` | Human-readable status string. |
| `abyssal_engine_list_gpus(gpus, capacity, count)` | Enumerate Vulkan physical devices (no surface). |
| `abyssal_engine_version(void)` | Returns `"1.0.0"`. |

**Threading:** every function must be called from the same caller thread (the host thread that owns the graphics context). No engine-internal threads.

**Headless:** host with no Vulkan bridge: `SURFACE_CREATED` rejected (`INVALID_PARAMETER_EXCEPTION`), `present` NULL; frames only simulate (`rendered = 0`).

**Memory:** the entire engine state (struct, renderer state, SimState, two RenderExtracts, pending events, config strings) lives in a single arena-carved block provided by the host. `abyssal_engine_frame` performs **zero allocation** on the normal path. Allocations only occur during surface init/resize/destroy in the renderer.

## Usage

```c
#include <abyssal_engine/engine.h>
#include <abyssal_platform_glfw/platform_glfw.h>
#include <stdlib.h>

int main(void) {
    abyssal_engine_settings settings;
    abyssal_engine_config config;
    abyssal_engine_memory_req req;
    abyssal_engine_memory memory;
    abyssal_engine_host host = {0};
    abyssal_engine *engine = NULL;
    abyssal_platform_glfw *platform = NULL;
    abyssal_platform_glfw_run_options run = {0};

    abyssal_platform_glfw_load_settings(NULL, 0, NULL, &settings);
    abyssal_engine_config_init(&config);
    config.settings = settings;

    req = abyssal_engine_query_memory(&config);
    memory.base = malloc(req.size);
    memory.size = req.size;

    /* host.vk_* filled by the platform layer for a real window */
    int st = abyssal_engine_create(&host, &config, &memory, &engine);
    if (st == RETURN_SUCCESS) {
        run.max_frames = 0;  /* run until quit */
        abyssal_platform_glfw_run(platform, engine, &run, NULL);
        abyssal_engine_destroy(engine);
        abyssal_platform_glfw_shutdown(platform);
    }
    free(memory.base);
    return st == RETURN_SUCCESS ? 0 : 1;
}
```

Linking: `pkg-config --cflags --libs abyssal_engine`. The static library
`libabyssal_engine.a` requires the C++ runtime (`Libs.private` needs `-lstdc++`).
At runtime, `libabyssal_engine.dll` must be next to the executable (or in `PATH`),
together with its dependencies (vulkan-utils, c-utils, sqlite, inih).

See `docs/architecture.md` for the full frame walkthrough, surface lifecycle,
memory model, headless/determinism, and threading details.