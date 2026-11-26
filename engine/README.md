# Abyssal Engine — README

## Architecture

Full description (layers, frame walkthrough, surface lifecycle, memory model,
headless/determinism, GLFW-free gate): [docs/architecture.md](../docs/architecture.md).

The engine is a passive library (`libabyssal_engine`) driven frame by frame by a
host. The PC host is `platform/glfw`; an Android host is not in this tree. The engine
has no window, no main loop, no engine thread, no clock, no platform dependency and
**no file IO**. The host passes a monotonic `now_ns`, a batch of normalized events,
and (at create) the application’s SPIR-V blobs. The app owns the shader **code**;
the engine owns the **pipeline** built from those blobs (API version 3).

## Frame API summary (verified against `src/api/engine.h`)

The public API is `engine/src/api/engine.h`, installed as
`<prefix>/include/abyssal_engine/engine.h` (with `core/return_codes.h` and `core/*_exceptions.h`).
`ABYSSAL_ENGINE_API_VERSION` is **3**.

| Function | Purpose |
|---|---|
| `abyssal_engine_config_init(config)` | Zeroes the config and sets `api_version`. A 0 in `sim_step_ns`, `max_steps_per_frame` or `max_pending_events` means the default (16 666 667 ns, 5, 256). `shaders` left empty (headless only unless filled by the host). |
| `abyssal_engine_query_memory(config)` | Pure: returns the block `size` and `alignment`, including room for settings strings and **SPIR-V word copies**. No allocation, no OS or Vulkan call. Size 0 if the config/shaders are invalid. |
| `abyssal_engine_create(host, config, memory, out)` | Carves the host-provided block. No allocation, no Vulkan call, **no file IO**. Validates and **copies** `config.shaders` into the block (host may free its buffers immediately after). Pipeline objects are built later from those copies at the first `ABYSSAL_EV_SURFACE_CREATED`. Invalid SPIR-V / missing stages with a surface host → `GRAPHICS_SHADER_EXCEPTION`. |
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

**Shaders (API v3):** `config.shaders` holds vertex + fragment `abyssal_engine_shader_blob`
(`code`, `size_bytes`). Valid blob: non-NULL, ≥ 20 bytes, multiple of 4, SPIR-V magic
`0x07230203`. Both stages or none; none only for headless. Canonical pipeline shape:
`v0 SHADER INTERFACE CONTRACT` in `engine.h` (no vertex buffers, `gl_VertexIndex`,
3 vertices / one triangle, push constants `{float angle; float aspect;}`, one colour
attachment, dynamic viewport/scissor, cull back / front face clockwise). A module
rejected by the driver at surface create → `GRAPHICS_SHADER_EXCEPTION`.

**Threading:** every function of an engine instance must be called from the same thread
(the host thread that delivers the surface events and owns the graphics context).

**Headless:** a host with no Vulkan bridge (`vk_create_surface` NULL) gets
`INVALID_PARAMETER_EXCEPTION` from `SURFACE_CREATED`; `present` stays NULL; frames only simulate (`rendered = 0`). Empty shaders are allowed only in that mode.

**Memory:** the whole engine state (struct, renderer state, sim state, two render extracts,
pending events, config strings, **copied shader words**) lives in one block provided by the host. On the normal frame
path there is no allocation. Allocations happen only in the renderer's init, create, resize,
destroy and OUT_OF_DATE/SUBOPTIMAL recreation paths.

**Install:** headers + libraries + pkg-config only. No `share/abyssal_engine` data; install
removes a stale tree if present. The engine does not ship or compile shaders.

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
    st = abyssal_platform_glfw_load_shaders(
        "res/shaders/triangle.vert.spv",
        "res/shaders/base.frag.spv",
        &config.shaders);
    if(RETURN_SUCCESS != st)
        return 1;

    abyssal_platform_glfw_config_init(&pcfg);
    st = abyssal_platform_glfw_init(&pcfg, &platform);   /* window; first poll = SURFACE_CREATED */
    if(RETURN_SUCCESS != st)
        return 1;
    abyssal_platform_glfw_fill_host(platform, &host);    /* WSI extensions + vk_create_surface */

    req = abyssal_engine_query_memory(&config);
    memory.base = malloc(req.size);
    memory.size = req.size;
    st = abyssal_engine_create(&host, &config, &memory, &engine);
    abyssal_platform_glfw_free_shaders(&config.shaders); /* engine kept a copy */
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

For the bundled demo, prefer `abyssal_platform_glfw_main(argc, argv, &app)` with
shader paths in `abyssal_platform_glfw_app`. Building that demo needs
**glslangValidator** (`mingw-w64-ucrt-x86_64-glslang` on MSYS2) to compile
`platform/glfw/demo/shaders/*` into `platform/glfw/res/shaders/*.spv`.
Policy: [docs/CONVENTIONS.md §6](../docs/CONVENTIONS.md#6-spir-v-build-policy-canonical)  (`.spv` generated, not committed). Coding rules: [§7](../docs/CONVENTIONS.md#7-coding-rules).

## Linking

`pkg-config --cflags --libs abyssal_engine` (the `.pc` is generated by `engine/Makefile`;
`Requires.private` lists vulkan, openal, vorbisfile, vorbis, ogg, cairo, freetype2, libpng and zlib).
The static library needs the C++ runtime: `Libs.private` contains `-lstdc++`.
The dynamic library `libabyssal_engine.dll` (or `.so`) links c_utils, vulkan_utils, sqlite and inih
statically (`-Wl,-Bstatic` in `engine/Makefile`). It needs the system Vulkan loader and the other
libraries it lists, next to the executable or in `PATH`.

## Build and tests

- `make -C engine` builds `lib/libabyssal_engine.a`, the DLL and `lib/pkgconfig/abyssal_engine.pc`.
- `make -C engine unit_tests` runs the gpu selection and API tests, then `check_glfw_free`
  (and related plain C tests / `check_frame_alloc` as wired by the Makefile).
- `make -C engine check_glfw_free` runs the GLFW-free gate on the static library.
- CMake: `cmake -S engine -B build && ctest --test-dir build` (tests `abyssal_engine_unit_tests`,
  `abyssal_engine_api_tests`, `abyssal_engine_glfw_free`, frame-alloc check when registered).
