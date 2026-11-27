# Abyssal Engine — README

## Architecture

Full description (layers, frame walkthrough, surface lifecycle, memory model,
headless/determinism, GLFW-free gate): [docs/architecture.md](../docs/architecture.md).

The engine is a passive library (`libabyssal_engine`) driven frame by frame by a
host. The PC host is `platform/glfw`; an Android host is not in this tree. The engine
has no window, no main loop, no engine thread, no clock, no platform dependency and
**no file IO**. The host passes a monotonic `now_ns`, a batch of normalized events,
and (at create) the application’s shader descriptions (stage + SPIR-V + entry point).
The app owns the shader **code** and describes their **pipeline layout** (push constant
ranges, descriptor set layouts), their **vertex input** (vertex buffer bindings +
attributes) and the **pipeline states** (topology, rasterization, depth test, blending,
multisampling), grouped with the colour **attachments** in one **graphics pipeline
description**; the engine owns the **pipeline** built from it and can create / destroy
more pipelines from descriptions at run time (API version 8).

## Frame API summary (verified against `src/api/engine.h`)

The public API is `engine/src/api/engine.h`, installed as
`<prefix>/include/abyssal_engine/engine.h` (with `core/return_codes.h` and `core/*_exceptions.h`).
`ABYSSAL_ENGINE_API_VERSION` is **8**.

| Function | Purpose |
|---|---|
| `abyssal_engine_config_init(config)` | Zeroes the config and sets `api_version`. A 0 in `sim_step_ns`, `max_steps_per_frame` or `max_pending_events` means the default (16 666 667 ns, 5, 256). `graphics_pipeline` all zero: no shaders (headless only unless filled by the host), empty layout, no vertex input, default states, one swapchain colour attachment; `max_graphics_pipelines` / `graphics_pipeline_bytes` 0 (no run-time pipeline). |
| `abyssal_engine_query_memory(config)` | Pure: returns the block `size` and `alignment`, including room for settings strings, the **copy of `config.graphics_pipeline`** (shader array, SPIR-V words, entry points, layout ranges / set layouts / bindings, vertex bindings / attributes, blend array, colour formats) and `max_graphics_pipelines` slots of `graphics_pipeline_bytes`. No allocation, no OS or Vulkan call. Size 0 if the config or the pipeline description is invalid. |
| `abyssal_engine_create(host, config, memory, out)` | Carves the host-provided block. No allocation, no Vulkan call, **no file IO**. Validates and **copies** `config.graphics_pipeline` into the block (host may free its buffers immediately after). Pipeline objects are built later from the copy at the first `ABYSSAL_EV_SURFACE_CREATED`. Invalid description / missing stage / no shaders with a surface host → `GRAPHICS_SHADER_EXCEPTION`; declared but unsupported stage (shader or layout stage mask) → `GRAPHICS_SHADER_STAGE_UNSUPPORTED_EXCEPTION`; invalid layout → `GRAPHICS_PIPELINE_LAYOUT_EXCEPTION`; invalid vertex input → `GRAPHICS_VERTEX_INPUT_EXCEPTION`; invalid attachments → `GRAPHICS_PIPELINE_ATTACHMENT_EXCEPTION`; invalid pipeline state → `GRAPHICS_PIPELINE_STATE_EXCEPTION`, declared but unsupported state → `GRAPHICS_PIPELINE_STATE_UNSUPPORTED_EXCEPTION`. |
| `abyssal_engine_graphics_pipeline_size(desc)` | Pure: bytes the copy of a pipeline description needs (minimum `graphics_pipeline_bytes`); 0 if invalid. |
| `abyssal_engine_create_graphics_pipeline(engine, desc, out)` | Validates and copies `desc` into a free slot (no allocation), builds it at once when a surface exists (else with the next swapchain); handle with generation. `GRAPHICS_PIPELINE_CAPACITY_EXCEPTION` when no slot / too large. Built and rebuilt on format change, **not drawn** yet (no draw API). |
| `abyssal_engine_destroy_graphics_pipeline(engine, handle)` | Device idle, then `VkPipeline` before its layout; slot freed. Stale / unknown handle → `GRAPHICS_PIPELINE_HANDLE_EXCEPTION`. |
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

**Graphics pipeline description (API v8):** `abyssal_engine_graphics_pipeline_desc` = `shaders` /
`shader_count`, `layout`, `vertex_input`, `state`, `attachments` (colour formats; only
`ABYSSAL_COLOR_FORMAT_SWAPCHAIN`, at most 1). `config.graphics_pipeline` is the pipeline drawn
each frame; run-time pipelines use the same validation order (shaders → layout → vertex input →
attachments → states), the same copy and the same Vulkan build code. Capacities and lifetimes:
[docs/engine-contract.md §8.9](../docs/engine-contract.md).

**Shaders (API v4):** `graphics_pipeline.shaders` points to `shader_count` `abyssal_engine_shader_desc`
(`stage`, `code`, `size_bytes`, `entry_point`). Stages: VERTEX, FRAGMENT, COMPUTE, GEOMETRY,
TESSELLATION_CONTROL, TESSELLATION_EVALUATION; only VERTEX and FRAGMENT are supported, the
others are rejected (`GRAPHICS_SHADER_STAGE_UNSUPPORTED_EXCEPTION`). Valid code: non-NULL,
≥ 20 bytes, multiple of 4, SPIR-V magic `0x07230203`; entry point mandatory (< 64 bytes) and declared by an `OpEntryPoint` of the module for that stage.
Each stage once, VERTEX + FRAGMENT required; `shader_count` 0 only for headless. Rules in
detail: [docs/engine-contract.md §8.2](../docs/engine-contract.md). Canonical pipeline shape:
"INTERFACE CONTRACT of the graphics pipeline" in `engine.h` (no vertex buffers, `gl_VertexIndex`,
3 vertices / one triangle, push constant values `{float angle; float aspect;}` when the layout
declares them, one colour attachment, dynamic viewport/scissor, cull back / front face
clockwise). A module rejected by the driver at surface create → `GRAPHICS_SHADER_EXCEPTION`.

**Pipeline layout (API v5):** `graphics_pipeline.layout` = `push_constant_ranges` (stage mask
`ABYSSAL_SHADER_STAGE_BIT(...)`, offset, size; at most 6, bytes [0, 128), multiples of 4, a stage
in one range only) + `set_layouts` (at most 4; each with `bindings`: number < 16 and unique,
type `ABYSSAL_DESCRIPTOR_{UNIFORM_BUFFER,STORAGE_BUFFER,SAMPLED_IMAGE,SAMPLER,STORAGE_IMAGE}`,
count ≥ 1, stage mask). Translated when the pipeline is built to `VkDescriptorSetLayout`s + its
`VkPipelineLayout`; descriptor counts above the GPU limits → `GRAPHICS_PIPELINE_LAYOUT_LIMIT_EXCEPTION`
(first `SURFACE_CREATED` for the drawn pipeline). The engine pushes its 8 bytes only if a VERTEX range covers
[0, 8) (typical app: one range `{VERTEX, 0, 8}`). No descriptor set is allocated or bound yet.
Rules: [docs/engine-contract.md §8.6](../docs/engine-contract.md).

**Vertex input (API v6):** `graphics_pipeline.vertex_input` = `bindings` (`binding` < 16 and unique,
`stride`, `input_rate` `ABYSSAL_VERTEX_INPUT_RATE_{VERTEX,INSTANCE}`) + `attributes` (`location`
< 16 and unique, `binding` = a declared binding, `format` `ABYSSAL_VERTEX_FORMAT_*`: 32-bit
float / uint / sint x1-4 or `UNORM8X4`, `offset` + format size <= stride). All zero = no vertex
input (`gl_VertexIndex`). Translated to the pipeline vertex input state; strides / offsets above
the GPU limits → `GRAPHICS_VERTEX_INPUT_LIMIT_EXCEPTION` when the pipeline is built. No vertex
buffer is bound yet: a pipeline with attributes is built but not drawn. Rules:
[docs/engine-contract.md §8.7](../docs/engine-contract.md).

**Pipeline states (API v7):** `graphics_pipeline.state` = `topology` (triangle list/strip, line
list/strip, point list), `rasterization` (polygon mode, cull mode, front face, rasterizer
discard), `depth` (test, write, compare op), `color_blend_attachments` (one state per colour
attachment: blend enable, factors, operations, write mask; empty = no blending, RGBA) and
`multisample.sample_count`. Every enum has its default as value 0: all zero = the API v6
pipeline (triangle list, fill, cull back, clockwise, no depth test, no blending, 1 sample).
Declared but rejected (`GRAPHICS_PIPELINE_STATE_UNSUPPORTED_EXCEPTION`): polygon modes LINE /
POINT, rasterizer discard, depth test (no depth attachment yet), sample counts above 1. Rules:
[docs/engine-contract.md §8.8](../docs/engine-contract.md). Intermediate state
and remaining limitations: [docs/engine-contract.md §8.5](../docs/engine-contract.md).

**Threading:** every function of an engine instance must be called from the same thread
(the host thread that delivers the surface events and owns the graphics context).

**Headless:** a host with no Vulkan bridge (`vk_create_surface` NULL) gets
`INVALID_PARAMETER_EXCEPTION` from `SURFACE_CREATED`; `present` stays NULL; frames only simulate (`rendered = 0`). No shaders (`shader_count` 0) is allowed only in that mode.

**Memory:** the whole engine state (struct, renderer state, sim state, two render extracts,
pending events, config strings, **copied pipeline descriptions and the run-time pipeline slots**) lives in one block provided by the host. On the normal frame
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
    const abyssal_platform_glfw_shader_file files[] = {
        { ABYSSAL_SHADER_STAGE_VERTEX, "res/shaders/triangle.vert.spv", "main" },
        { ABYSSAL_SHADER_STAGE_FRAGMENT, "res/shaders/base.frag.spv", "main" }
    };
    abyssal_engine_shader_desc shaders[2];
    const abyssal_engine_push_constant_range push = { ABYSSAL_SHADER_STAGE_BIT(ABYSSAL_SHADER_STAGE_VERTEX), 0, 8 };

    st = abyssal_platform_glfw_load_settings(NULL, 0, NULL, &settings);  /* defaults < etc/config.ini */
    if(RETURN_SUCCESS != st)
        return 1;
    abyssal_engine_config_init(&config);
    config.settings = settings;
    st = abyssal_platform_glfw_load_shaders(files, 2, shaders);   /* one description per file */
    if(RETURN_SUCCESS != st)
        return 1;
    config.graphics_pipeline.shaders = shaders;
    config.graphics_pipeline.shader_count = 2;
    config.graphics_pipeline.layout.push_constant_ranges = &push;   /* { VERTEX bit, 0, 8 } */
    config.graphics_pipeline.layout.push_constant_range_count = 1;

    abyssal_platform_glfw_config_init(&pcfg);
    st = abyssal_platform_glfw_init(&pcfg, &platform);   /* window; first poll = SURFACE_CREATED */
    if(RETURN_SUCCESS != st)
        return 1;
    abyssal_platform_glfw_fill_host(platform, &host);    /* WSI extensions + vk_create_surface */

    req = abyssal_engine_query_memory(&config);
    memory.base = malloc(req.size);
    memory.size = req.size;
    st = abyssal_engine_create(&host, &config, &memory, &engine);
    abyssal_platform_glfw_free_shaders(shaders, 2);      /* engine kept a copy */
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
a shader file table (`abyssal_platform_glfw_shader_file`: stage, path, entry point) in
`abyssal_platform_glfw_app`. Building that demo needs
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
