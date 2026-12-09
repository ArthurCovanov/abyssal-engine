# Abyssal Engine — README

## Architecture

Full description (layers, frame walkthrough, surface lifecycle, memory model,
headless/determinism, GLFW-free gate): <a href="../docs/architecture.md">docs/architecture.md</a>.

The engine is a passive library (`libabyssal_engine`) driven frame by frame by a
host. The PC host is `platform/glfw`; an Android host is not in this tree. The engine
has no window, no main loop, no engine thread, no clock, no platform dependency and
**no file IO** of its own (asset files come through the host's file source, `config.assets`, API v15).
**Vulkan version:** the Vulkan backend targets Vulkan 1.1 as a minimum (instance
`apiVersion = min(loader, 1.1)`; the device uses the Vulkan 1.1 core only). No Vulkan 1.3
features are required. The host passes a monotonic `now_ns`, a batch of normalized events,
and the application's callbacks or calls (API version 10: the engine has **no simulation
and draws nothing by itself**). The app owns its simulation, its shader **code** and
describes **graphics pipelines** (shaders, **pipeline layout**, **vertex input**,
**pipeline states**, colour **attachments**) that the engine builds and owns
(`abyssal_engine_create_graphics_pipeline`); the app records its draws through the command
encoder, either driving the frame itself (frame primitives) or through callbacks run by
`abyssal_engine_frame` (`config.app`), both modes sharing one implementation.

## Frame API summary (verified against `src/api/engine.h`)

The public API is `engine/src/api/engine.h`, installed as
`<prefix>/include/abyssal_engine/engine.h` (with `core/return_codes.h` and `core/exceptions/*_exceptions.h`).
`ABYSSAL_ENGINE_API_VERSION` is **16** (library without game: frame primitives, command encoder, engine-driven callbacks, see <a href="../docs/engine-contract.md">docs/engine-contract.md §8.12</a>; since v11 vertex / index buffers on the engine GPU memory allocator, <a href="../docs/engine-contract.md">§8.14</a>; since v12 the memory policy `config.memory`: FREE or CONTROLLED budgets per category and in total, explicit refusals, reclaimers, memory statistics, <a href="../docs/engine-contract.md">§8.15</a>; since v13 textures, samplers, binding sets with a set layout cache and extensible descriptor pools, and the transient uniform ring, <a href="../docs/engine-contract.md">§8.16</a>; since v14 render targets and application-defined passes, see <a href="#render-targets-and-passes-api-v14">Render targets and passes (API v14)</a>; since v15 the asset layer, see <a href="#assets-api-v15">Assets (API v15)</a>; since v16 `abyssal_engine_get_device_lost` and the accounting anomaly counters of the memory statistics (Mission 0007), <a href="../docs/engine-contract.md">§8.19</a>; Mission 0008 added the size negotiation of the nine engine-filled getters (trailing `uint32_t` size, `_v16` link names, not additive), <a href="../docs/engine-contract.md">§8.20</a>).

| Function | Purpose |
|---|---|
| `abyssal_engine_config_init(config)` | Zeroes the config and sets `api_version`. A 0 in `sim_step_ns`, `max_steps_per_frame` or `max_pending_events` means the default (16 666 667 ns, 5, 256). `app` NULL (application-driven); `allocator` all zero (engine default allocator: C library, aligned). |
| `abyssal_engine_create(host, config, out)` | Validates, then ONE allocation from `config.allocator` (the central state). No Vulkan call, **no file IO**. Copies the settings strings and `config.app` (by value). Then calls `app->init` (it typically creates the application's pipelines); if init fails, create fails, nothing is kept and `shutdown` is not called. Allocator failure → `MEMORY_ALLOCATION_EXCEPTION`; allocator with one callback only → `INVALID_PARAMETER_EXCEPTION`. |
| `abyssal_engine_destroy(engine)` | Calls `app->shutdown`, destroys the pipelines, buffers, binding sets, textures and samplers still alive (one leak WARNING each, with the debug name), then the assets (cached ones, and the still referenced ones listed by one WARNING each), releases the GPU objects (GPU allocator before the device) then every host allocation, the central state last. Call it while the native window still exists. |
| `abyssal_engine_create_graphics_pipeline(engine, desc, out)` | Validates (shaders → layout → vertex input → attachments → states), takes a pool slot and copies `desc` at its exact size; builds it at once when a swapchain exists (else with the next one); 64-bit handle (generation << 32 \| slot). Refused during an acquired frame. |
| `abyssal_engine_destroy_graphics_pipeline(engine, handle)` / `_graphics_pipeline_status` | Destroy, deferred: handle invalid at once, Vulkan objects + copy + slot released once the GPU finished the frames that may use it (no device wait, no allocation, allowed in a pass; contract §8.13) / status of a pipeline (`GRAPHICS_SHADER_EXCEPTION`-family after a failed deferred build). Stale handle → `GRAPHICS_PIPELINE_HANDLE_EXCEPTION`. |
| `abyssal_engine_handle_events(engine, events, n)` | Surface / quit / input events outside a frame (no step, no rendering). |
| `abyssal_engine_frame_begin(engine, now_ns, events, n, info, sizeof *info)` | Opens a frame: events, scheduler (`info.steps`, `first_step_index`, `step_ns`, `inputs` for the first step, `alpha`, `quit_requested`). |
| `abyssal_engine_frame_acquire(engine, &frame, &skip)` | Waits for the frame slot and acquires the image; `skip` = `ABYSSAL_FRAME_RENDERED` or the explicit skip reason (no surface, minimized, swapchain recreated, headless, error). |
| `abyssal_engine_frame_extent(frame, &w, &h)` | Size of the acquired image. |
| `abyssal_engine_pass_begin(frame, pass, &cmd)` / `abyssal_engine_pass_end(cmd)` | Opens / closes a pass on the swapchain image (`pass` NULL = clear to opaque black); `pass_end` returns the first command error of the pass. |
| `abyssal_engine_create_buffer(engine, desc, out)` / `_destroy_buffer` / `_update_buffer` / `_buffer_status` | API v11 buffers (VERTEX / INDEX usage, STATIC or DYNAMIC): central lifecycle with rollback, memory from the engine GPU allocator, STATIC data copied at the head of the next frame, DYNAMIC written into the copy of the current frame slot (no allocation), destroy deferred like pipelines. Contract §8.14. |
| `abyssal_engine_create_texture(engine, desc, out)` / `_destroy_texture` / `_update_texture` / `_texture_status` | API v13 2D textures (sampled colour formats, optional initial data, mip chain optionally generated by the GPU): same central lifecycle, budgets and deferred destroy as buffers; image memory from the engine GPU allocator; initial data and updates staged and copied at the head of the next recorded frame. Contract §8.16. |
| `abyssal_engine_create_sampler(engine, desc, out)` / `_destroy_sampler` / `_sampler_status` | API v13 samplers (filters, address modes, LOD range and bias, anisotropy clamped to the device limit, refused when the device has none). |
| `abyssal_engine_create_binding_set(engine, desc, out)` / `_update_binding_set` / `_destroy_binding_set` / `_binding_set_status` | API v13 binding sets: resources bound to a set layout (explicit, or a set of a live pipeline); set layouts shared by content (cache), descriptor sets taken from an extensible list of pools; `buffer {0}` on a UNIFORM_BUFFER_DYNAMIC descriptor names the transient ring; an update of an `updatable` set retires the old descriptor set by serial. |
| `abyssal_engine_reserve_transient(engine, bytes_per_segment)` | API v13 transient uniform ring (one segment per frame in flight): grows it now, IDLE only; otherwise the ring grows at the next `frame_begin` after a refused request (the only documented frame-path allocation), within its ceiling and the STAGING budget. |
| `abyssal_engine_cmd_bind_pipeline` / `_push_constants` / `_set_viewport` / `_set_scissor` / `_draw` / `_bind_vertex_buffers` / `_bind_index_buffer` / `_draw_indexed` / `_bind_binding_set` / `_transient_alloc` / `_transient_uniform` | Commands, validated in O(1) and translated at once (no list, no allocation); draws are checked against the pipeline vertex input, the bound buffer ranges and (API v13) the binding sets the pipeline layout needs (compatible layout, live resources, dynamic offsets aligned and in range); a transient request that does not fit the ring segment is refused whole (`TRANSIENT_RING_EXHAUSTED_EXCEPTION`); the first error of a pass is kept, the following commands of that pass have no effect. |
| `abyssal_engine_frame_end(engine, stats, sizeof *stats)` | ALWAYS called: default pass if none, submit, present, statistics (`skip_reason`, `passes`, `commands`, `command_error`, `pipeline_failure` / `failed_pipeline`, `steps`, ...). Returns the first error of the frame. |
| `abyssal_engine_frame(engine, now_ns, events, n, stats, sizeof *stats)` | Engine-driven frame, written with the primitives above only: begin, `app->update` per step, acquire, `app->render` when not skipped, end. |
| `abyssal_engine_step(engine, events, n)` | One fixed step (`app->update`) outside a frame (replay, tests). |
| `abyssal_engine_request_quit(engine)` | Sticky quit request, reported in `info` / `stats.quit_requested`. |
| `abyssal_engine_last_error(engine)` | Last failure (`AbyssalReturnInfo`: code, file, line, message). |
| `abyssal_engine_get_device_lost(engine, &lost)` | API v16: 1 once the renderer is LOST (sticky: device lost, hung GPU, 3 consecutive frame failures, 15 acquires without an image); frame calls then return `GRAPHICS_DEVICE_LOST_EXCEPTION`, recovery = destroy + create. Engine thread, never allocates. Contract §8.19. |
| `abyssal_engine_status_string(status)` | Static description of a status code. |
| `abyssal_engine_list_gpus(gpus, sizeof gpus[0], capacity, count)` | Enumerates the Vulkan physical devices (plain instance, no surface). |
| `abyssal_engine_version()` | Library version string, `"1.0.0"`. |
| `abyssal_engine_get_memory_stats` / `_reset_memory_peaks` / `_set_memory_budget` / `_set_memory_total_budget` / `_last_memory_failure` / `_add_memory_reclaimer` / `_remove_memory_reclaimer` | API v12 memory policy (`config.memory`): logical bytes per category (HOST, GPU, STAGING, AUDIO) with peaks, `pending_release`, infrastructure part and refusal counters, physical device memory apart; budgets changed at run time (never frees); detail of the last refusal; reclaimer callbacks asked to release memory before a refusal is final; since API v16 the accounting anomaly counters `over_release_count` / `_bytes` and `retire_underflow_count` / `_bytes` (always 0 in a correct engine). Contract §8.15, §8.19. |
|| `abyssal_engine_load_asset(engine, type, path, out)` / `_retain_asset` / `_release_asset` | API v15 asset layer (`config.assets`): load a file of the host file source by path as a TEXTURE, MESH, SHADER, AUDIO or DATA asset; the same path is the same asset (one more reference, no second read); synchronous, refused inside an acquired frame. See <a href="#assets-api-v15">Assets (API v15)</a>. |
|| `abyssal_engine_asset_texture` / `_asset_mesh` / `_asset_audio` / `_asset_bytes` | API v15 typed accessors on a held asset (no allocation). |
|| `abyssal_engine_get_asset_stats` / `_unload_unused_assets` / `_set_asset_cache_limit` | API v15 asset statistics, eviction of every cached (unreferenced) asset, cache limit changed at run time. |

**Output struct sizes (API v16, Mission 0008):** every getter that fills a caller-owned struct takes the caller's `sizeof` of it as a `uint32_t` right after the pointer: `get_memory_stats`, `last_memory_failure`, `frame_begin` (info), `frame_end` / `frame` (stats), `get_asset_stats`, `asset_mesh`, `asset_audio`, `list_gpus` (element size, also the array stride). A size `>=` the engine's struct receives the engine's struct (the caller's tail untouched), a published snapshot receives exactly that prefix (none below v16), anything else (0, 1..3, inside or between fields, a pre-v16 layout) is `INVALID_PARAMETER_EXCEPTION` with nothing written. These nine functions are exported as `<name>_v16`, so an object built against an earlier header fails to link instead of being overwritten. Details: `docs/engine-contract.md` §8.20.

Removed in API v10: `config.graphics_pipeline`, `abyssal_engine_render`, `abyssal_engine_state_hash`,
`abyssal_engine_render_extract_size` and the render extracts; the engine pushes no constant and
draws nothing by itself. Thread contract: one engine thread, checked with `settings.debug` through
`host.thread_id` (`ENGINE_THREAD_EXCEPTION`).

**Graphics pipeline description (API v8):** `abyssal_engine_graphics_pipeline_desc` = `shaders` /
`shader_count`, `layout`, `vertex_input`, `state`, `attachments` (colour formats; only
`ABYSSAL_COLOR_FORMAT_SWAPCHAIN`, at most 1). Capacities and lifetimes:
<a href="../docs/engine-contract.md">docs/engine-contract.md §8.9</a>.

**Shaders (API v4):** `desc.shaders` points to `shader_count` `abyssal_engine_shader_desc`
(`stage`, `code`, `size_bytes`, `entry_point`). Stages: VERTEX, FRAGMENT, COMPUTE, GEOMETRY,
TESSELLATION_CONTROL, TESSELLATION_EVALUATION; only VERTEX and FRAGMENT are supported, the
others are rejected (`GRAPHICS_SHADER_STAGE_UNSUPPORTED_EXCEPTION`). Valid code: non-NULL,
≥ 20 bytes, multiple of 4, SPIR-V magic `0x07230203`; entry point mandatory (< 64 bytes) and declared by an `OpEntryPoint` of the module for that stage.
Each stage once, VERTEX + FRAGMENT required. Rules in detail:
<a href="../docs/engine-contract.md">docs/engine-contract.md §8.2</a>. Pipeline shape:
"INTERFACE CONTRACT of the graphics pipeline" in `engine.h` (no vertex buffer command yet:
drawable pipelines use `gl_VertexIndex`; push constant values come from the application).

**Pipeline layout (API v5):** `desc.layout` = `push_constant_ranges` (stage mask
`ABYSSAL_SHADER_STAGE_BIT(...)`, offset, size; at most 6, bytes [0, 128), multiples of 4, a stage
in one range only) + `set_layouts` (at most 4; each with `bindings`: number < 16 and unique,
type `ABYSSAL_DESCRIPTOR_{UNIFORM_BUFFER,STORAGE_BUFFER,SAMPLED_IMAGE,SAMPLER,STORAGE_IMAGE}`,
count ≥ 1, stage mask). Translated when the pipeline is built to `VkDescriptorSetLayout`s + its
`VkPipelineLayout`; descriptor counts above the GPU limits → `GRAPHICS_PIPELINE_LAYOUT_LIMIT_EXCEPTION`
(when the pipeline is built). The engine pushes nothing: push constant values come from
`abyssal_engine_cmd_push_constants` (typical app: one range `{VERTEX, 0, 8}`). No descriptor set is allocated or bound yet.
Rules: <a href="../docs/engine-contract.md">§8.6</a>.

**Vertex input (API v6):** `desc.vertex_input` = `bindings` (`binding` < 16 and unique,
`stride`, `input_rate` `ABYSSAL_VERTEX_INPUT_RATE_{VERTEX,INSTANCE}`) + `attributes` (`location`
< 16 and unique, `binding` = a declared binding, `format` `ABYSSAL_VERTEX_FORMAT_*`: 32-bit
float / uint / sint x1-4 or `UNORM8X4`, `offset` + format size <= stride). All zero = no vertex
input (`gl_VertexIndex`). Translated to the pipeline vertex input state; strides / offsets above
the GPU limits → `GRAPHICS_VERTEX_INPUT_LIMIT_EXCEPTION` when the pipeline is built. No vertex
buffer is bound yet: a pipeline with attributes is built but not drawn. Rules:
<a href="../docs/engine-contract.md">§8.7</a>.

**Pipeline states (API v7):** `desc.state` = `topology` (triangle list/strip, line
list/strip, point list), `rasterization` (polygon mode, cull mode, front face, rasterizer
discard), `depth` (test, write, compare op), `color_blend_attachments` (one state per colour
attachment: blend enable, factors, operations, write mask; empty = no blending, RGBA) and
`multisample.sample_count`. Every enum has its default as value 0: all zero = the API v6
pipeline (triangle list, fill, cull back, clockwise, no depth test, no blending, 1 sample).
Declared but rejected (`GRAPHICS_PIPELINE_STATE_UNSUPPORTED_EXCEPTION`): polygon modes LINE /
POINT, rasterizer discard, depth test (no depth attachment yet), sample counts above 1. Rules:
<a href="../docs/engine-contract.md">§8.8</a>. Intermediate state
and remaining limitations: <a href="../docs/engine-contract.md">§8.5</a>.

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

## Render targets and passes (API v14)

A pass is its targets plus the commands recorded in it: `abyssal_engine_pass_begin(frame, pass, &cmd)`
takes an `abyssal_engine_pass_desc` (`colors`, `color_count`, `depth`). There is no render pass,
subpass, layout or framebuffer concept in the API. A NULL description is the swapchain image cleared
to opaque black. Passes run in call order, one open at a time; `frame_end` adds the black clear pass
when the frame recorded none on the swapchain image.

- Colour targets (`abyssal_engine_color_target`): `texture` `{ 0 }` is the swapchain image of the
  frame, any other value a RENDER_TARGET texture of a colour format. Each has `load` and `store`
  (`abyssal_engine_load_op`: CLEAR with `clear[4]`, KEEP, DONT_CARE; `abyssal_engine_store_op`: KEEP,
  DONT_CARE). The swapchain target must be stored with KEEP, and a pass has at most one of them.
- Several colour targets: up to `ABYSSAL_ENGINE_MAX_COLOR_ATTACHMENTS` (8), and no more than the GPU
  `maxColorAttachments` (checked by pass_begin). Fragment outputs are locations 0.. in array order.
- Depth target (`abyssal_engine_depth_target`, `depth` NULL = none): a RENDER_TARGET texture of a
  depth format, with `load`, `store`, `clear_depth` in [0, 1] and `clear_stencil` for CLEAR.
- Every target of a pass has the same size (the swapchain extent when it is one of them), and each
  texture is named once. A pass needs at least one target. Invalid passes are refused with
  GRAPHICS_PASS_EXCEPTION or the status of the target (see below).

Render target textures (`abyssal_engine_texture_desc`):

- Usage `ABYSSAL_TEXTURE_USAGE_RENDER_TARGET`, optionally with `ABYSSAL_TEXTURE_USAGE_SAMPLED`.
  Depth formats (`ABYSSAL_FORMAT_D32_FLOAT`, `D24_UNORM_S8_UINT`, `D16_UNORM`) are render target only:
  sampling them is GRAPHICS_TEXTURE_UNSUPPORTED_EXCEPTION.
- One mip level, `generate_mips` 0, no `initial_data`, no `abyssal_engine_update_texture`. Their
  contents are written by passes only.
- `size_mode` `ABYSSAL_TEXTURE_SIZE_SWAPCHAIN` (width = height = 0) follows the swapchain extent. The
  engine recreates it when the swapchain is recreated with another extent (device idle; binding sets
  naming it are rewritten; contents undefined afterwards). Its memory is reserved like any creation,
  never forced: when it is refused (MEMORY_BUDGET_EXCEEDED_EXCEPTION) or fails, the texture is left
  without image until the next swapchain recreation. `abyssal_engine_texture_status` returns the
  status, a pass naming it is refused with it, and a binding set naming it cannot be bound
  (GRAPHICS_RESOURCE_UNREADY_EXCEPTION). The application may free memory and recreate it.

Sampling a target in a later pass: with SAMPLED, a colour render target is read through a binding
set in a later pass. The engine moves each target to its attachment layout before the pass and to
the shader-read layout at `pass_end`. A binding set naming a target of the open pass cannot be bound
in that pass (GRAPHICS_PASS_TARGET_SAMPLED_EXCEPTION).

Pipelines and passes: `attachments` of a graphics pipeline (`abyssal_engine_pipeline_attachments_desc`:
`color_formats`, `color_attachment_count`, `depth_format`) gives the targets it renders to. All zero
is one swapchain colour attachment and no depth. A pipeline can be bound only in a pass whose targets
have exactly these formats, in this order, with the same depth format (or none) and one sample;
otherwise `abyssal_engine_cmd_bind_pipeline` is refused with GRAPHICS_PASS_INCOMPATIBLE_EXCEPTION. A
depth test needs a depth format in the pipeline attachments.

Errors: the first error of a pass is kept, the following commands of that pass have no effect, and
`abyssal_engine_pass_end` returns it. `abyssal_engine_frame_end` returns the first error of the frame
(also in the frame stats `command_error`).

Backend: `rendering/vulkan/vulkan_rendering.c` keeps a cache of render passes and framebuffers for
application passes (`vulkan_rendering.h`). The first use of a combination of targets creates its
render pass and framebuffer in HOST memory (refusable like any creation; a failed creation is
GRAPHICS_RENDER_EXCEPTION). Later frames reuse them without allocation, and the framebuffers that use
a released view are destroyed with it.

Rename in API v14 (source compatible): the attachment format type is `abyssal_engine_format`
(also the texture format) and its zero value `ABYSSAL_FORMAT_SWAPCHAIN`; `abyssal_engine_color_format`
and `ABYSSAL_COLOR_FORMAT_SWAPCHAIN` remain as deprecated aliases (`ABYSSAL_COLOR_FORMAT_COUNT` is gone).

## Assets (API v15)

The asset layer turns files of the host file source into engine resources. It sits above the resource lifecycle: a load reads the file, decodes it on the CPU and creates its resources with the same internal calls as the public API (`create_texture` with initial data, `create_buffer`), so validation, budgets, refusals, deferred destruction and statistics apply unchanged.

Source: `src/core/engine_assets.{c,h}` (one asset layer per engine instance, no globals; a client of the resource manager, registry and loaders in `src/resources/`), `src/resources/assets/asset_formats.{c,h}` (raw file formats), `src/resources/assets/asset_codecs.c` (PC build: libpng, vorbisfile) and `src/resources/assets/asset_codecs_none.c` (Android and the fake-renderer frame tests).

- Source: `config.assets.source` with `read` and `release` set together (else INVALID_PARAMETER_EXCEPTION). The asset layer is created by `abyssal_engine_create` only when `read` is set. Without a source, `abyssal_engine_load_asset` returns ENGINE_STATE_EXCEPTION and the statistics are all zero.
- Types (`abyssal_engine_asset_type`): TEXTURE (the raw ATEX file in any sampled colour format, or PNG on the PC build, which gives RGBA8_SRGB with a full mip chain), MESH (the raw AMSH file: vertex buffer and optional index buffer), SHADER (SPIR-V checked by the existing loader, kept in host memory, 4-byte aligned), AUDIO (Ogg decoded to 16-bit PCM, PC build only), DATA (the raw bytes). PNG and Ogg are ASSET_UNSUPPORTED_EXCEPTION on builds without their codec, and so is any content not recognised for its type.
- Raw formats: `abyssal_engine_texture_file_header` (magic "ATEX") and `abyssal_engine_mesh_file_header` (magic "AMSH"), 32 bytes, little-endian, version 1. They are parsed byte by byte, with exact size and index range checks, on every platform.
- Key and references: the key is the path (non empty, at most 255 bytes, no "..", relative to the source root). `load_asset` and `retain_asset` add one reference, `release_asset` removes one. The same path returns the same asset without a second read. After its last release the asset is cached: its resources stay alive and a later load of that path reuses them.
- Cache: `config.assets.cache_max_bytes` (default 64 MiB; ABYSSAL_MEMORY_UNLIMITED = no limit; 0 = evict at once) bounds the CPU and GPU bytes of the cached assets together; the oldest released assets are evicted first. `abyssal_engine_set_asset_cache_limit` changes the limit, `abyssal_engine_unload_unused_assets` evicts every cached asset.
- Budgets: under the CONTROLLED policy, step 1 of the refusal sequence evicts cached assets (oldest first) until the refused category or total has the missing bytes, then the application reclaimers run; the same eviction happens when `abyssal_engine_set_memory_budget` lowers a budget below its use. Referenced assets and application resources (render targets included) are never evicted. The FREE policy never evicts for budgets.
- Ownership: the textures and buffers of an asset belong to it; `abyssal_engine_destroy_texture` / `_destroy_buffer` on them is ENGINE_STATE_EXCEPTION.
- Memory: bookkeeping and CPU payloads go through the host allocator (16-byte header: size, category, magic "ABLK"), in category HOST, and AUDIO for the PCM. Nothing is preallocated: the resource manager slot table grows by chunks of 32 slots and the asset registry grows on demand.
- Frame path: the accessors and `get_asset_stats` allocate nothing. `load_asset` is refused inside an acquired frame (ENGINE_STATE_EXCEPTION): load between frames or before the first one. Before the device exists, textures and buffers keep their CPU copy until the first surface, as for `create_*`.
- Thread: the engine thread only, like every `abyssal_engine_*` call. The file source callbacks run on that thread, synchronously, inside `load_asset`.
- Leaks: assets still referenced at `abyssal_engine_destroy` are listed, one WARNING each ("asset layer: resource '<path>' still referenced at shutdown (<n> reference(s))"), then destroyed with the cached ones.
- Platforms: PC `abyssal_platform_glfw_file_source` (paths relative to the current directory, the game directory under `run_app`; see <a href="../platform/glfw/README.md">platform/glfw/README.md</a>). Android `android_assets_file_source` (APK assets/, installed by the Android bridge; the Android host is a separate repository).
- Known limits (S8): loads are synchronous (no asynchronous or streamed loading); no mesh format besides the raw AMSH (no glTF / OBJ); PNG and Ogg only on the PC build; audio assets play through the audio mixer (Mission 0009, below); no hot reload; the cache limit counts CPU and GPU bytes together.

## Audio (Mission 0009, API v16 additive)

The engine owns a **software mixer**; the **host owns the audio device**. Declarations: `src/api/engine/audio.h`
(included by `engine.h`); contract: <a href="../docs/engine-contract.md">docs/engine-contract.md §8.21</a>.

| Side | Calls | Thread |
|---|---|---|
| Host | `abyssal_engine_audio_open(engine, desc, &stream)` (rate of its device, voice limit; one AUDIO allocation), `abyssal_engine_audio_close` (or `abyssal_engine_destroy`) after its audio thread stopped | engine thread |
| Host audio thread | `abyssal_engine_audio_render(stream, int16_t* out, frames)`: interleaved stereo S16; no allocation, no lock, no wait, no engine state | one host thread at a time |
| Application | `abyssal_engine_audio_play(engine, asset, desc, &voice)` (one-shot / loop, volume, pan, pitch, priority, start paused), `stop`, `stop_all`, `pause`, `resume`, `set_volume`, `set_pan`, `set_pitch`, `set_master_volume`, `voice_state`, `get_stats` (size-negotiated) | engine thread |

- Engine-owned device (Mission 0010, engine-contract §8.22): `abyssal_engine_audio_open_device(engine, desc,
  ABYSSAL_AUDIO_BACKEND_SYSTEM | _NULL)`, `_device_suspend` / `_resume`, `_get_device_info` (size-negotiated);
  miniaudio 0.11.26 vendored in `src/audio/device/` (MIT-0 / Unlicense, one translation unit, no public type).
- Hosts: `platform/glfw` `abyssal_platform_glfw_audio_start` / `_stop` (engine-owned device; no device or
  `--no-audio` = manual stream + silent real-time pump), started by `run_app` after `abyssal_engine_create`;
  `platform/android`: the engine device selects AAudio (on-device adb test), `android_bridge.c` not wired yet. `app.init` runs before the host opens the
  mixer: start sounds from `update`.
- A voice pins its asset until the render side acknowledged its end: `release_asset` does not cut a sound and
  no eviction frees PCM that may still be read.
- Mix: integer (Q16 gains, 32.32 positions, linear interpolation), mono assets panned with the constant-power law,
  stereo ones with the balance law, saturation to int16; voice stealing by priority then age.
- Limits: whole-file decode (no streaming: a track costs frames x channels x 2 bytes of AUDIO), no 3D, effects or
  buses; Android has no Ogg codec (no playable asset there yet).

## Usage (PC host)

Engine-driven (the application gives callbacks; the platform owns the OS loop):

```c
#include <abyssal_engine/engine.h>
#include <abyssal_platform_glfw/platform_glfw.h>

typedef struct game { abyssal_engine_graphics_pipeline pipeline; uint32_t angle; } game;

static abyssal_engine_status game_init(void* user, abyssal_engine* engine)
{
    game* g = (game*)user;
    const abyssal_platform_glfw_shader_file files[] = {
        { ABYSSAL_SHADER_STAGE_VERTEX, "res/shaders/triangle.vert.spv", "main" },
        { ABYSSAL_SHADER_STAGE_FRAGMENT, "res/shaders/base.frag.spv", "main" }
    };
    const abyssal_engine_push_constant_range push = { ABYSSAL_SHADER_STAGE_BIT(ABYSSAL_SHADER_STAGE_VERTEX), 0, 8 };
    abyssal_engine_shader_desc shaders[2];
    abyssal_engine_graphics_pipeline_desc desc = { 0 };
    abyssal_engine_status st = abyssal_platform_glfw_load_shaders(files, 2, shaders);
    if(RETURN_SUCCESS != st)
        return st;
    desc.shaders = shaders;
    desc.shader_count = 2;
    desc.layout.push_constant_ranges = &push;
    desc.layout.push_constant_range_count = 1;
    st = abyssal_engine_create_graphics_pipeline(engine, &desc, &g->pipeline);
    abyssal_platform_glfw_free_shaders(shaders, 2);           /* the engine copied them */
    return st;
}

static void game_update(void* user, abyssal_engine* engine, const abyssal_engine_step_info* step)
{
    (void)engine; (void)step;
    ((game*)user)->angle += 1u << 24;                          /* one fixed step */
}

static void game_render(void* user, abyssal_engine* engine, abyssal_engine_acquired_frame* frame, float alpha)
{
    game* g = (game*)user;
    abyssal_engine_cmd* cmd = NULL;
    const float push[2] = { (float)g->angle * 1.4629181e-9f, 16.0f / 9.0f };
    (void)engine; (void)alpha;
    if(RETURN_SUCCESS != abyssal_engine_pass_begin(frame, NULL, &cmd))   /* clear to opaque black */
        return;
    abyssal_engine_cmd_bind_pipeline(cmd, g->pipeline);
    abyssal_engine_cmd_push_constants(cmd, ABYSSAL_SHADER_STAGE_BIT(ABYSSAL_SHADER_STAGE_VERTEX), 0, sizeof push, push);
    abyssal_engine_cmd_draw(cmd, 3, 1, 0, 0);
    abyssal_engine_pass_end(cmd);
}

int main(int argc, char** argv)
{
    game g = { { 0 }, 0 };
    abyssal_engine_app app = { &g, game_init, game_update, game_render, NULL };
    abyssal_platform_glfw_app_desc desc = { "My game" };
    return abyssal_platform_glfw_run_app(argc, argv, &desc, &app);   /* CLI, window, engine, loop: exit 0/1/2 */
}
```

Application-driven: the host calls the primitives itself each frame (`abyssal_engine_frame_begin`,
its fixed steps, `abyssal_engine_frame_acquire`, passes when `skip == ABYSSAL_FRAME_RENDERED`,
then `abyssal_engine_frame_end` ALWAYS); see the example in the header comment of the frame
section of `engine.h` and <a href="../docs/engine-contract.md">docs/engine-contract.md §8.12</a>. Both
modes share one implementation (`abyssal_engine_frame` is written with the primitives only).

`abyssal_platform_glfw_run` is the platform's loop: `poll_events`, then
`abyssal_engine_frame`, until quit, `max_frames` or a frame status that is not
`RETURN_SUCCESS` (a deferred pipeline build failure is reported once in the stats and
does not stop it). The application does not call a present function: the engine presents.
Building the bundled demo needs
**glslangValidator** (`mingw-w64-ucrt-x86_64-glslang` on MSYS2) to compile
`platform/glfw/demo/shaders/*` into `platform/glfw/res/shaders/*.spv`.
Policy: [docs/CONVENTIONS.md §6](../docs/CONVENTIONS.md#6-spir-v-build-policy-canonical)  (`.spv` generated, not committed). Coding rules: [§7](../docs/CONVENTIONS.md#7-coding-rules).

## Linking

`pkg-config --cflags --libs abyssal_engine` (the `.pc` is generated by `engine/Makefile`;
`Requires.private` lists vulkan, vorbisfile, vorbis, ogg, cairo, freetype2, libpng and zlib; no OpenAL: since Mission 0010
the engine opens the audio device itself through the vendored miniaudio, which loads the OS audio APIs at run time
(Windows: nothing to link; Linux, unverified: miniaudio also needs `-lpthread -ldl -lm`, not yet in the `.pc`).
The static library needs the C++ runtime: `Libs.private` contains `-lstdc++`.
The dynamic library `libabyssal_engine.dll` (or `.so`) links c_utils, vulkan_utils, sqlite and inih
statically (`-Wl,-Bstatic` in `engine/Makefile`). It needs the system Vulkan loader and the other
libraries it lists, next to the executable or in `PATH`.

## Build and tests

- `make -C engine` builds `lib/libabyssal_engine.a`, the DLL and `lib/pkgconfig/abyssal_engine.pc`.
- `make -C engine unit_tests` runs the gpu selection and API tests, then `check_glfw_free`
  (and related plain C tests / `check_frame_alloc` as wired by the Makefile), including
  037 (GPU allocator on a simulated backend) and 038 (buffers on the fake renderer).
  The S8 tests are in it too: 053 (asset formats, pure) and 054 (assets on the fake renderer with the real PNG / Ogg codecs). 054 reads its Ogg fixture from `res/audio/sounds`, so run it from `engine/`.
- `make -C engine check_glfw_free` runs the GLFW-free gate on the static library.
- CMake: `cmake -S engine -B build && ctest --test-dir build` (tests `abyssal_engine_unit_tests`,
  `abyssal_engine_api_tests`, `abyssal_engine_glfw_free`, frame-alloc check when registered), and
  the S7 tests 049 (pure pass descriptions and pipeline / pass signatures) and 051 (S7 passes on the
  fake renderer) when registered, and the S8 tests 053 (`abyssal_engine_asset_formats_tests`) and 054 (`abyssal_engine_assets_tests`, working directory `engine/`) when registered.

## Graphe des dépendances internes

Le fichier [<a href="graph.md">graph.md</a>] présente les dépendances entre les modules **de ce
dossier uniquement** (code sur lequel on travaille). Les bibliothèques externes
(Vulkan, Catch2, …) n'y sont pas graphées : elles constituent la limite d'interface
du backend Vulkan (`rendering/vulkan/`) et des tests.
