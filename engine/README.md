# Abyssal Engine — README

## Architecture

Full description (layers, frame walkthrough, surface lifecycle, memory model,
headless/determinism, GLFW-free gate): [docs/architecture.md](../docs/architecture.md).

The engine is a passive library (`libabyssal_engine`) driven frame by frame by a
host. The PC host is `platform/glfw`; an Android host is not in this tree. The engine
has no window, no main loop, no engine thread, no clock and no platform dependency.
The host passes a monotonic `now_ns` and a batch of normalized events to each frame.

## Frame API summary (verified against `src/api/engine.h`)

The public API is `engine/src/api/engine.h`, installed as
`<prefix>/include/abyssal_engine/engine.h` (with `core/return_codes.h` and `core/*_exceptions.h`).

| Function | Purpose |
|---|---|
| `abyssal_engine_config_init(config)` | Zeroes the config and sets `api_version`. A 0 in `sim_step_ns`, `max_steps_per_frame` or `max_pending_events` means the default (16 666 667 ns, 5, 256). |
| `abyssal_engine_query_memory(config)` | Pure: returns the block `size` and `alignment`. No allocation, no OS or Vulkan call. |
| `abyssal_engine_create(host, config, memory, out)` | Carves the host-provided block. No allocation, no Vulkan call, no file read. Shaders are read at the first `ABYSSAL_EV_SURFACE_CREATED`. |
| `abyssal_engine_frame(engine, now_ns, events, event_count, stats)` | One frame: surface, quit and input events; fixed timestep (0..`max_steps_per_frame` steps); one render with `alpha`; `host.present` if a frame was rendered. `stats` may be NULL. Zero allocation on the normal path. |
| `abyssal_engine_step(engine, events, event_count, extract_out)` | Processes events, runs exactly one simulation step, copies the render extract (may be NULL). Deterministic for the same binary, machine and call sequence. |
| `abyssal_engine_render(engine, previous, current, alpha)` | Renders `previous`/`current` interpolated with `alpha`. No-op without a surface or when minimized. |
| `abyssal_engine_state_hash(engine)` | 64-bit FNV-1a of the simulation state (replay and determinism checks). |
| `abyssal_engine_destroy(engine)` | Releases the GPU objects (`renderer_shutdown`) and invalidates the engine. Call it while the native window still exists. The host frees the block afterwards. |
| `abyssal_engine_last_error(engine)` | Last failure (`AbyssalReturnInfo`: code, file, line, message). |
| `abyssal_engine_status_string(status)` | Static description of a status code. |
| `abyssal_engine_list_gpus(gpus, capacity, count)` | Enumerates the Vulkan physical devices (plain instance, no surface). |
| `abyssal_engine_version()` | Library version string, `"1.0.0"`. |
| `abyssal_engine_render_extract_size(engine)` | Size of one render extract, for allocating buffers used with `step`/`render`. |

**Threading:** every function of an engine instance must be called from the same thread
(the host thread that delivers the surface events and owns the graphics context).

**Headless:** a host with no Vulkan bridge (`vk_create_surface` NULL) gets
`INVALID_PARAMETER_EXCEPTION` from `SURFACE_CREATED`; `present` stays NULL; frames only simulate (`rendered = 0`).

**Memory:** the whole engine state (struct, renderer state, sim state, two render extracts,
pending events, config strings) lives in one block provided by the host. On the normal frame
path there is no allocation. Allocations happen only in the renderer's init, create, resize,
destroy and OUT_OF_DATE/SUBOPTIMAL recreation paths.

## Usage (PC host)

```c
#include <stdlib.h>
#include <abyssal_engine/engine.h>
#include <abyssal_platform_glfw/platform_glfw.h>

int main(void)
{
    abyssal_engine_settings settings;
    abyssal_engine_config config;
    abyssal_engine_memory_req req;
    abyssal_engine_memory memory;
    abyssal_engine_host host;
    abyssal_engine* engine = NULL;
    abyssal_platform_glfw_config pcfg;
    abyssal_platform_glfw* platform = NULL;
    abyssal_platform_glfw_run_options run = { 0 };
    abyssal_engine_status st;

    st = abyssal_platform_glfw_load_settings(NULL, 0, NULL, &settings);  /* defaults < etc/config.ini */
    if(RETURN_SUCCESS != st)
        return 1;
    abyssal_engine_config_init(&config);
    config.settings = settings;

    abyssal_platform_glfw_config_init(&pcfg);
    st = abyssal_platform_glfw_init(&pcfg, &platform);   /* window; first poll = SURFACE_CREATED */
    if(RETURN_SUCCESS != st)
        return 1;
    abyssal_platform_glfw_fill_host(platform, &host);    /* WSI extensions + vk_create_surface */

    req = abyssal_engine_query_memory(&config);
    memory.base = malloc(req.size);
    memory.size = req.size;
    st = abyssal_engine_create(&host, &config, &memory, &engine);
    if(RETURN_SUCCESS == st)
    {
        st = abyssal_platform_glfw_run(platform, engine, &run, NULL);  /* max_frames 0 = until quit */
        abyssal_engine_destroy(engine);                  /* before the window goes */
    }
    abyssal_platform_glfw_shutdown(platform);
    abyssal_platform_glfw_free_settings(&settings);      /* the engine copied the strings */
    free(memory.base);
    return (RETURN_SUCCESS == st) ? 0 : 1;
}
```

`abyssal_platform_glfw_run` is the platform's loop: `poll_events`, then
`abyssal_engine_frame`, until quit, `max_frames` or an error. The application does not
call a present function after the frame: the engine presents.

## Linking

`pkg-config --cflags --libs abyssal_engine` (the `.pc` is generated by `engine/Makefile`;
`Requires.private` lists vulkan, openal, vorbisfile, vorbis, ogg, cairo, freetype2, libpng and zlib).
The static library needs the C++ runtime: `Libs.private` contains `-lstdc++`.
The dynamic library `libabyssal_engine.dll` (or `.so`) links c_utils, vulkan_utils, sqlite and inih
statically (`-Wl,-Bstatic` in `engine/Makefile`). It needs the system Vulkan loader and the other
libraries it lists, next to the executable or in `PATH`.

## Build and tests

- `make -C engine` builds `lib/libabyssal_engine.a`, the DLL and `lib/pkgconfig/abyssal_engine.pc`.
- `make -C engine unit_tests` runs the gpu selection and API tests, then `check_glfw_free`.
- `make -C engine check_glfw_free` runs the GLFW-free gate on the static library.
- CMake: `cmake -S engine -B build && ctest --test-dir build` (tests `abyssal_engine_unit_tests`,
  `abyssal_engine_api_tests`, `abyssal_engine_glfw_free`).
