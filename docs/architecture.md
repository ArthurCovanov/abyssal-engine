# Architecture — Abyssal Engine

> **Engine API v16 (DESIGN-0003 steps S1 to S8, then Mission 0007).** The frame primitives are from step S2 (API v10).
> The engine is a library without game: no
> simulation, no built-in drawing. The application drives each frame with the primitives
> `frame_begin` → its fixed steps → `frame_acquire` → passes (`pass_begin`, `cmd_*`,
> `pass_end`) → `frame_end`, or gives callbacks (`config.app`) that `abyssal_engine_frame`
> runs with the same primitives. Frame state machine: `core/frame/engine_frame.c`; command
> encoder: `rendering/cmd/command_encoder.c`; backend frame functions in `renderer.h`
> (`renderer_frame_wait/_acquire`, `renderer_pass_begin/_end`, `renderer_cmd_*`,
> `renderer_frame_end`). The former `simulation/` (SimState, render extracts) is now
> application code and a test fixture (`engine/tst/fixture/`). Contract:
> [engine-contract.md §8.12](engine-contract.md). The API v9 design (SimState,
> render extracts, `renderer_render`, the drawn `config.graphics_pipeline`) is
> removed; those concepts are application code or superseded by the frame primitives.
>
> **Français** : depuis l'API v10 le moteur n'a plus de simulation ni de dessin intégré ;
> l'application pilote la frame (primitives) ou fournit des callbacks exécutés par
> `abyssal_engine_frame` sur les mêmes primitives.

Describes the code as implemented in this repository (phase B, B1–B5). Every
file, function, target and number cited here was checked against the sources
or measured. Android (nested repository `platform/android`, §4.1) and the launcher
are separate repositories (§10).

## 1. Layers and host boundary

```
 +------------------------------------------------------------------+
 | APP   platform/glfw/demo/main.c or a game                       |
 |       owns GLSL sources + compiled SPIR-V paths                 |
 |       abyssal_platform_glfw_run_app(desc, app callbacks) — or:  |
 |       glfw init, fill_host, create(config.app), run, destroy    |
 |       app: init (load_shaders, create_graphics_pipeline),       |
 |       update (fixed step), render (passes, cmd_*), shutdown     |
 +----------------------------+-------------------------------------+
                              |
 +----------------------------v-------------------------------------+
 | PLATFORM  platform/glfw   (libabyssal_platform_glfw)             |
 |   GLFW window · GLFW callbacks -> abyssal_engine_event ring      |
 |   monotonic now_ns · INI + CLI · run loop · Vulkan surface bridge|
 |   file / shader loading helpers, file source for assets (S8)     |
 +------+------------------------------------------------^---------+
        | abyssal_engine_frame(now_ns, events[], n)       |
        | (one call per displayed frame)                  | engine_host callbacks
        v                                                 | (called BY the engine)
 +------+-------------------------------------------------+---------+
 | ENGINE  engine/   (libabyssal_engine)  no GLFW, no NDK, no clock |
 |         no file IO, no OS access beyond what host callbacks do   |
 |                                                                  |
 |  api/         engine.c            public entry points, checks    |
 |  core/        engine_core.c       private struct, events, app    |
 |               timing.c            fixed-timestep scheduler       |
 |               frame/engine_frame.c  frame state machine (v10)    |
 |  events/      event_queue.c       pending input queue            |
 |  memory/      allocator.c         host allocator hook + default  |
 |               memory_accounting.c per-category byte accounting   |
 |               arena.c             carves the central state       |
 |  resources/core/resource_pool.c   generic slot pool, 64-bit ids  |
 |  resources/manager, registry      resource manager, path registry|
 |                                   (asset layer, S8: sync loads)  |
 |  core/engine_assets.c             asset layer: path -> asset     |
 |  resources/assets/*               PNG/Ogg codec (PC build only), |
 |                                   raw ATEX/AMSH formats          |
 |  rendering/   renderer.h          internal renderer boundary     |
 |               cmd/command_encoder.c  validate + translate cmds   |
 |               vulkan/vulkan_renderer.c + vulkan/renderer/*.c     |
 |                                          the only backend        |
 |               (pipelines created by the application)             |
 +----------------------------------+-------------------------------+
                                    | Vulkan calls (rendering/vulkan/ only)
                                    v
                VkInstance · VkDevice · VkSurfaceKHR · VkSwapchainKHR
```

### Who owns what

| Layer | Owns |
|---|---|
| **App** (demo or game) | Shader **code**: tracked GLSL under `src/shaders/` (or `demo/shaders/` for the platform demo), build-time compile to `res/shaders/*.spv` (generated, gitignored), choice of vertex/fragment paths passed to the platform. |
| **Platform** (`platform/glfw`) | Window, Vulkan surface bridge (`vk_create_surface`), event loop, monotonic clock, INI + CLI (`docs/engine-contract.md`), and **file/shader loading helpers** (`abyssal_platform_glfw_read_file` / `load_shaders`), and the asset file source (`abyssal_platform_glfw_file_source`, S8). No gameplay, no pipeline construction. |
| **Engine** (`engine/`) | The fixed-timestep scheduler, the surface lifecycle and the presentation (`vkQueuePresentKHR` inside the frame), plus the **graphics pipelines** built from the app's SPIR-V: `VkShaderModule`, the pipeline layout described by the app (set layouts + push constant ranges), the vertex input and the fixed-function states described by the app, render pass, pipeline object; rebuilt when surface/swapchain recreation requires it. **The engine no longer simulates nor draws by itself** — simulation and render extracts are application code. No file IO of its own (assets are read through the host file source of `config.assets`, S8), no GLSL compiler, no direct OS access. |

The platform fills `abyssal_engine_host` once (`abyssal_platform_glfw_fill_host`);
the engine copies it at `abyssal_engine_create`:

```
abyssal_engine_host (api/engine/config.h, via api/engine.h)
  user                     passed back to every callback
  present                  NULL for Vulkan: the renderer presents inside the frame.
                           Hook for a GL/EGL backend, called once per rendered frame.
  log                      NULL = stdout (INFO/DEBUG) / stderr (WARNING/ERROR)
  vk_instance_extensions   + vk_instance_extension_count (GLFW: glfwGetRequiredInstanceExtensions)
  vk_create_surface        called by the engine on each SURFACE_CREATED
                           (GLFW: glfwCreateWindowSurface). NULL/0 everywhere = headless.
```

There is no `host.read_file`: the engine never opens files itself. Asset files go through the
file source of `config.assets` (read + release, called synchronously by `abyssal_engine_load_asset`,
§5.1). The host loads SPIR-V
(PC: `abyssal_platform_glfw_load_shaders`; Android uses `AAssetManager`) and
passes one `abyssal_engine_shader_desc` per shader (stage, SPIR-V, entry point) in the
`abyssal_engine_graphics_pipeline_desc` (layout, vertex input, states, attachments) the
application gives to `abyssal_engine_create_graphics_pipeline` (API v10: typically in its
`init` callback); the engine **copies** the whole description (words and entry points
included) into the engine central state so the host may free its buffers immediately
after create. `abyssal_engine_create_graphics_pipeline` does the same for run-time
pipelines (one pool slot + one exact-size copy per pipeline, allocated on demand through
the host allocator, API v9).

Dependency rule: `engine/` includes and links neither GLFW nor NDK headers
(enforced, §8). `platform/*` depends on `engine`, never the reverse.

## 2. Module responsibilities

| Module (directory) | Main files | Responsibility |
|---|---|---|
| api | `engine/src/api/engine.h`, `engine/` domain headers, `engine.c` | Public contract (applications include the installed `abyssal_engine/engine.h` umbrella). Argument, thread and state checks, then delegation: `abyssal_engine_create`, `_destroy`, `_config_init`, `_handle_events`, `_frame_begin`, `_frame_acquire`, `_frame_extent`, `_pass_begin`, `_pass_end`, `_cmd_bind_pipeline`, `_cmd_push_constants`, `_cmd_set_viewport`, `_cmd_set_scissor`, `_cmd_draw`, `_frame_end`, `_frame` (engine-driven, written with the primitives only), `_step`, `_request_quit`, `_create_graphics_pipeline`, `_destroy_graphics_pipeline`, `_graphics_pipeline_status`, `_list_gpus`, `_version`, `_status_string`, `_last_error`, `_get_device_lost` (API v16). Assets (API v15, §5.1): `_load_asset`, `_retain_asset`, `_release_asset`, `_asset_texture` / `_asset_mesh` / `_asset_audio` / `_asset_bytes`, `_get_asset_stats`, `_unload_unused_assets`, `_set_asset_cache_limit`. API version 10: `config.app` (callbacks), `host.thread_id`; removed `config.graphics_pipeline`, `_render`, `_state_hash`, `_render_extract_size`. |
| core | `core/engine_core.{h,c}` | Private `struct abyssal_engine`; central state carving (`engine_memory_carve`: one allocation from the host allocator); pipeline store of the pipelines; event processing (`engine_process_events`); `engine_core_destroy`; `engine_fail`, `engine_log`. The frame itself is `core/frame/engine_frame.c`. |
| core | `core/engine_tuning.{h,c}` | `engine_tuning`: the internal tunable defaults (initial values only, never a structural limit; DESIGN-0003 A.5). Today `pool_chunk_slots` (64), `retire_per_frame` (64, deferred destructions released per `frame_begin`), `asset_cache_max_bytes` (64 MiB, the asset cache limit, S8) and the GPU allocator start values (S4: block target 256 MiB on heaps ≥ 1 GiB else heap/8, first block target/8, dedicated threshold target/2, BAR heap ≥ 256 MiB used ≤ 80 %, allocation-count soft limit 90 %, 1 empty block kept per pool, 16 range nodes per new block). |
| core | `core/timing.{h,c}` | Integer-ns fixed-timestep accumulator (`engine_timing_init`, `engine_update_timing`). The engine never reads a clock. |
| core | `core/return_codes.{h,c}`, `core/exceptions/*_exceptions.h` | Status vocabulary (`AbyssalReturnCode`, X-macro tables), shared with the platform. `GRAPHICS_SHADER_EXCEPTION` is the last row of `ENGINE_EXCEPTIONS`; `core/exceptions/graphics_description_exceptions.h` (aggregated last, after `RESOURCES_EXCEPTIONS`) holds `GRAPHICS_SHADER_STAGE_UNSUPPORTED_EXCEPTION`, `GRAPHICS_PIPELINE_LAYOUT_EXCEPTION`, `GRAPHICS_PIPELINE_LAYOUT_LIMIT_EXCEPTION`, `GRAPHICS_VERTEX_INPUT_EXCEPTION`, `GRAPHICS_VERTEX_INPUT_LIMIT_EXCEPTION`, `GRAPHICS_PIPELINE_STATE_EXCEPTION`, `GRAPHICS_PIPELINE_STATE_UNSUPPORTED_EXCEPTION`, `GRAPHICS_PIPELINE_ATTACHMENT_EXCEPTION`, `GRAPHICS_PIPELINE_CAPACITY_EXCEPTION` (no longer returned since API v9, row kept so later values do not move), `GRAPHICS_PIPELINE_HANDLE_EXCEPTION`, `GRAPHICS_VULKAN_VERSION_EXCEPTION` (API v9). |
| events | `events/event_queue.{h,c}` | Fixed-capacity pending input queue (`engine_event_queue_*`), `engine_event_is_input`. Storage is inside the engine block. |
| frame | `core/frame/engine_frame.{h,c}` | Frame state machine of the v10 primitives (IDLE, UPDATING, ACQUIRED, RECORDING), skip reasons, first error of the frame, default pass, stats; feeds the frame serials and runs the bounded retirement at `frame_begin`. |
| core | `core/engine_buffers.{h,c}` | Buffers through the central resource lifecycle (S4): validate → slot → driver size → reserve GPU/STAGING → allocate + bind → commit, symmetric rollback; buffers created before the device (CPU copy, GPU part created with the surface, FAILED state); STATIC uploads recorded at the head of the frame (or submitted alone on frames without image); DYNAMIC copies synchronised at `frame_begin`; retire handlers BUFFER / UPLOAD; leak report at teardown. |
| frame | `core/frame/frame_serial.{h,c}` | GPU frame serials (S3, DESIGN-0003 A.4): recording / submitted / per-slot / completed (monotonic); a frame without submit completes with the previous one. Pure bookkeeping, no Vulkan (test 035). |
| command encoder | `rendering/cmd/command_encoder.{h,c}` | `abyssal_engine_cmd`: O(1) validation against the bound pipeline (handle, built, push ranges, viewport, scissor, draw) and immediate translation through `renderer_cmd_*`; first error of the pass kept. |
| memory | `memory/allocator.{h,c}` | The single host allocation point: `engine_memory` (host allocator + accounting), `engine_memory_alloc/free`; the engine default allocator (C library, aligned) is the only engine code calling `malloc`/`free` (allow-listed by `check_frame_alloc.sh`). |
| memory | `memory/memory_accounting.{h,c}` | Per-category byte accounting (HOST, GPU, STAGING, AUDIO: pending, current, peak, allocations, failures); policy FREE (every request accepted, budgets in S5). Since S4, GPU = driver sizes of live buffers, STAGING = live staging buffers (the LOGICAL side; the physical side is the GPU allocator's). |
| memory | `memory/arena.{h,c}` | Linear arena (`engine_arena_init/push/copy/string/used`, `size_t` overflow detected while measuring). Never calls `malloc`. |
| resources | `resources/core/resource_pool.{h,c}` | Generic pool of fixed-size slots grown by blocks that never move (directory doubled by copy, no reallocate); 64-bit ids = generation (high 32, from 1) + index (low 32), id 0 never valid; FIFO reuse; a slot whose generation would wrap is retired; allocation only in `resource_pool_acquire`. `resource_pool_defer` / `_reclaim`: the handle dies at destroy, the slot is reused only after the deferred release. |
| resources | `resources/core/retire_queue.{h,c}` | Deferred destruction queue (S3): intrusive `retire_link` stored in each resource's slot record (push never allocates, never fails), FIFO = serial order, release by completed serial with a per-call bound, one handler per resource kind (graphics pipelines, buffers, uploads), flush at teardown. No Vulkan, no allocation. |
| core | `core/engine_textures.{h,c}` | Textures and samplers through the central lifecycle (S6): validate → slot → image prepared (driver size) → reserve GPU → memory + view → commit, symmetric rollback; created before the device: CPU copy (STAGING) + GPU estimate, materialized with the surface; uploads (staging per upload) recorded at the head of the frame after the buffer uploads; retire handlers TEXTURE / TEXTURE_UPLOAD / SAMPLER; every destroy moves `destroy_epoch`. S7: swapchain-sized render targets (`size_mode` SWAPCHAIN) are rebuilt by `engine_textures_follow_swapchain` when the swapchain extent changes (device idle, old image released at once, binding sets rewritten in place). |
| core | `core/engine_bindings.{h,c}` | Binding sets (S6): set layout cache references (pipelines hold one per set), extensible descriptor pool list (`engine_descriptor_pools`), descriptor writes, updatable sets (old descriptor set retired), ring users rewritten on growth; retire handlers BINDING_SET / BINDING_SET_RETIREE. |
| core | `core/engine_transient.{h,c}` | Transient uniform ring (S6, A.3): one TRANSIENT buffer of one segment per frame in flight, reserved at create, created with the device, segment reset at `frame_begin` (step 6), growth there after a refusal (the only frame-path allocation), retire handler TRANSIENT_RING. |
| rendering | `rendering/texture/{texture_store,sampler_store}.{h,c}` | Texture / sampler tables (S6): pool slots (resolved description, state, logical bytes, retire link) + backend parts; texture upload records (COPY with a staging backend part, or INITIALIZE) in a FIFO. CPU side only. |
| rendering | `rendering/binding/{set_layout_cache,binding_set_store,descriptor_pool_plan,transient_ring}.{h,c}` | Set layouts keyed by content and reference-counted, binding set table (entries copied, ring users list, retirees), pool capacity arithmetic, ring arithmetic (alignment, refusal whole, growth plan, retry timer). Pure. |
| rendering | `rendering/description/{texture,sampler,binding_set}_description.{h,c}` | Pure validation of texture / sampler descriptions, regions, device capabilities, binding set entries and dynamic offsets. |
| rendering | `rendering/vulkan/vulkan_{texture,binding}.{h,c}` | `VkImage` + view + memory from the GPU allocator, uploads with barriers and the blit mip chain, `VkSampler`; `VkDescriptorSetLayout` on demand, `VkDescriptorPool` (FREE_DESCRIPTOR_SET), descriptor sets and writes, `vkCmdBindDescriptorSets` with dynamic offsets. Pipeline layouts borrow the cached set layouts. |
| rendering | `rendering/buffer/buffer_store.{h,c}` | Buffer table (S4): pool slots = `buffer_entry` (size, usage, rate, state, logical bytes, retire link, DYNAMIC stale ranges) + backend `renderer_buffer`; upload records (one host allocation with the staging backend part) in a FIFO; dirty DYNAMIC list. CPU side only, no Vulkan. |
| rendering | `rendering/description/buffer_description.{h,c}` | Pure validation of buffer descriptions and update ranges, index sizes. |
| rendering | `rendering/gpu_memory/gpu_alloc.{h,c}` | The engine GPU memory allocator (S4a, pure C, VMA principles without its code) behind the `gpu_memory_backend` seam: memory type choice per intent, pools per (type, category, kind), blocks of variable size, best fit + O(1) coalescing, dedicated allocations, `maxMemoryAllocationCount` awareness, physical metrics. Free never allocates. Tested with a simulated backend (037). |
| rendering | `rendering/vulkan/vulkan_gpu_memory.{h,c}` | Vulkan backend of the seam: memory properties (1.1 `vkGetPhysicalDeviceProperties2` + maintenance3), `vkAllocateMemory` (+ 1.1 dedicated info), persistent map, free; test-only OOM injection. One allocator per device, destroyed before the device. |
| rendering | `rendering/vulkan/vulkan_buffer.{h,c}` | `VkBuffer` per kind (STATIC / DYNAMIC × frames in flight / STAGING), driver requirements (1.1 `vkGetBufferMemoryRequirements2` + dedicated), memory from the GPU allocator, bind, release. |
| rendering | `rendering/renderer.h` | Internal boundary: `renderer_*` functions, `renderer_desc`, `renderer_frame_result`. Receives extracts and sizes only: never `SimState`, never a window type. |
| rendering | `rendering/description/shader_description.{h,c}` | Pure, backend-neutral validation of the app shader descriptions (`shader_desc_check`, `shader_set_check`, `shader_check_status`). No Vulkan, no allocation. |
| rendering | `rendering/description/pipeline_layout_description.{h,c}` | Pure validation of the app pipeline layout (`pipeline_layout_desc_check`), check against backend-neutral GPU descriptor limits (`pipeline_layout_check_limits`), stages of the engine push (`pipeline_layout_engine_push_stages`). No Vulkan, no allocation. |
| rendering | `rendering/description/vertex_input_description.{h,c}` | Pure validation of the app vertex input (`vertex_input_desc_check`), check against backend-neutral GPU vertex input limits (`vertex_input_check_limits`), byte size of each engine vertex format (`vertex_format_size`). No Vulkan, no allocation. |
| rendering | `rendering/description/pipeline_state_description.{h,c}` | Pure validation of the app pipeline states (`pipeline_state_desc_check`: invalid vs declared-but-unsupported results, `pipeline_state_check_status`). No Vulkan, no allocation, no GPU limit. |
| rendering | `rendering/description/graphics_pipeline_description.{h,c}` | Pure validation of a whole pipeline description in the documented order (shaders, layout, vertex input, attachments, states) and its deep copy into an arena (`graphics_pipeline_desc_copy`, the same code measures). No Vulkan, no allocation. |
| rendering | `rendering/pipeline/pipeline_store.{h,c}` | Run-time pipelines in a resource pool: each slot = `pipeline_entry` (description copy at its exact size, one allocation) + the backend part (`renderer_pipeline_size()` bytes); handles = pool ids. Every pipeline lives in the store (API v10). No Vulkan. |
| rendering | `rendering/vulkan/vulkan_version.{h,c}` | Pure Vulkan 1.1 negotiation: instance `apiVersion` = min(loader, 1.1), effective device version = min(instance, device), refusals below 1.1, required device extension check (test 031). |
| rendering | `rendering/vulkan/vulkan_graphics_pipeline.{h,c}` | The single Vulkan build path of a pipeline: GPU-limit checks, set layouts + pipeline layout, shader modules (destroyed after the build), translated vertex input and states, `VkPipeline`; destroy = pipeline then layout. |
| rendering | `rendering/vulkan/vulkan_renderer.{h,c}` | Vulkan backend state (`VulkanDatas`, `struct renderer`) and lifecycle entry points (setup, init, create/resize/destroy resources, shutdown). Split by concern in Mission 0005 under `rendering/vulkan/renderer/`: `renderer_instance.c` (layers, version negotiation, instance, debug report, GPU list), `renderer_device.c` (GPU choice, device, queues, pool, fences, device wait), `renderer_swapchain.c` (swapchain, views, framebuffers, per-image sync, estimate), `renderer_pipelines.c` (pipeline registration/build), `renderer_frame.c` (frame path and its error policy, `docs/design/frame-error-policy.md`), `renderer_commands.c` (commands, buffers, uploads, test hooks); shared declarations in `renderer_internal.h` (cross-file helpers prefixed `vkr_`). The swapchain render pass is in `vulkan_rendering.c` (S7). |
| rendering | `rendering/vulkan/vulkan_rendering.{h,c}` | The only module that knows the classic `VkRenderPass` (S7, DESIGN-0003 3.7): the swapchain pass (infrastructure SWAPCHAIN_PASS), a cache of render passes (key: formats, load/store ops, layouts) and framebuffers (key: render pass, views, extent) for application passes, the compatible render passes of pipelines (formats only), and the barriers of render targets (layout tracked per target image). Cache storage: HOST category, refusable; created on the first use of a target combination in `pass_begin`. A switch to dynamic rendering would replace this file only. |
| rendering | `rendering/description/pass_description.{h,c}` | Pure validation of application pass descriptions (targets, sizes, load/store, colour and depth formats) and the 64-bit pass / pipeline attachment signature compared at `cmd_bind_pipeline` (S7). No Vulkan, no allocation. |
| rendering | `rendering/vulkan/vulkan_shader.{h,c}` | Vulkan translation of the descriptions: one `VkShaderModule` + `VkPipelineShaderStageCreateInfo` per description (stage bit, entry point), destroyed after pipeline creation; stage masks to `VkShaderStageFlags`. |
| rendering | `rendering/vulkan/vulkan_pipeline_layout.{h,c}` | Vulkan translation of the layout: one `VkDescriptorSetLayout` per set + the `VkPipelineLayout` (fixed arrays, no allocation), GPU limits from `VkPhysicalDeviceLimits`. Device level. |
| rendering | `rendering/vulkan/vulkan_vertex_input.{h,c}` | Vulkan translation of the vertex input: `VkVertexInputBindingDescription` / `VkVertexInputAttributeDescription` fixed arrays + `VkPipelineVertexInputStateCreateInfo`, engine vertex format to `VkFormat`, GPU limits from `VkPhysicalDeviceLimits`. Pure (no Vulkan call), tested without a GPU (test 024). |
| rendering | `rendering/vulkan/vulkan_pipeline_state.{h,c}` | Vulkan translation of the pipeline states: input assembly, rasterization, multisample, depth/stencil and colour blend states (fixed arrays, empty blend array = default state per colour attachment). Pure (no Vulkan call), tested without a GPU (test 026). |
| rendering | `rendering/gpu/gpu_selection.{h,c}` | Pure GPU id/name parsing and selection (`gpuSelection*`). |
| core | `core/engine_assets.{h,c}` | Asset layer (S8, API v15, §5.1): one resource manager per engine instance, created at `abyssal_engine_create` only when `config.assets.source.read` is set. Loads by path (synchronous), creates textures / buffers through the public creation calls, asset-owned flag, reference counts, cache bounded by `cache_max_bytes`, `engine_assets_reclaim` (step 1 of the refusal sequence). |
| resources | `resources/manager/{resource_manager,resource_manager_internal}.{h,c}`, `resources/registry/asset_registry.{h,c}`, `resources/fs/file_system.h` | The resource manager (slot table, path index, loaders, cache, deps) and the path registry, used by the asset layer only. Slots grow on demand by chunks of 32 (`RES_CHUNK_SLOTS`), the path index starts at 64 and doubles (`RES_INDEX_INITIAL`); `max_resources` / `max_assets` are maximums (0 = hard maximum). |
| resources | `resources/assets/asset_formats.{h,c}` | Raw engine texture (`ATEX`) and mesh (`AMSH`) files, 32-byte little-endian headers, version 1: byte-by-byte reads, exact size checks, index range check. Pure, on every platform. |
| resources | `resources/assets/asset_codecs.c` (PC library) / `asset_codecs_none.c` (other builds) | The codec of the build (chosen by the build file, not by `#ifdef`): PNG via libpng and Ogg Vorbis via vorbisfile in `asset_codecs.c`; `asset_codecs_none.c` refuses PNG and Ogg with `ASSET_UNSUPPORTED_EXCEPTION`. No new dependency. |
| core | `core/engine_audio.{h,c}` | Owner side of the audio mixer (Mission 0009, API v16 additive, engine-contract §8.21): `abyssal_engine_audio_open` (one AUDIO allocation: owner slot table + render stream), voices (play / stop / pause / setters / state / stats), asset pinning (one asset reference per voice until the render side acknowledged its end), voice stealing, reclaim of acknowledged slots at every audio call and at `frame_begin`. Never allocates after open. |
| audio | `audio/audio_mixer.{h,c}` | Render side of the mixer: `abyssal_engine_audio_render` (the only engine function called on a host audio thread), lock-free per-slot mailboxes (C11 atomics, release / acquire), integer mix (Q16 gains, 32.32 positions, linear interpolation, saturation). No allocation, no lock, no system call (`check_frame_alloc.sh` rule 7). The device is either engine-owned (`audio/device/`, below) or the host's (manual stream, `abyssal_engine_audio_open`). |
| audio/device | `audio/device/audio_device.{h,c}`, `vendor/miniaudio.h` | Engine-owned playback device (Mission 0010): private seam open / start / stop_and_drain / close over miniaudio 0.11.26 (one translation unit, no public type); lock-free pull gate, bounded arena in AUDIO for miniaudio's allocations, quarantine when the backend never confirms its stop (engine-contract §8.22). Used by `platform/glfw` (WASAPI) and `platform/android` (AAudio). |
| not in the frame | `core/threads_manager.{h,c}` | Compiled into the library, not called by `abyssal_engine_frame`: no engine thread. |
| not in the frame | `resources/*` (manager, registry, loaders) | Not called by `abyssal_engine_frame`: only `abyssal_engine_load_asset` (and the asset calls) reach them (S8). Shader files are still read by the platform; the SHADER asset type (S8) validates SPIR-V the same way. |
| platform api | `platform/glfw/src/api/platform_glfw.{h,c}` | Public PC runtime API: config, `init`/`shutdown`, `fill_host`, `poll_events`, `push_event`, `now_ns`, `get_drawable_size`, `run` (the loop), `load_settings`/`free_settings`, `read_file`/`free_file`, `load_shaders`/`free_shaders`, `print_gpus`, `main(app)`. |
| platform resources | `src/resources/file_loader.c` | Whole-file read (aligned for SPIR-V) and load of N SPIR-V files (`abyssal_platform_glfw_shader_file`: stage, path, entry point) into `abyssal_engine_shader_desc` arrays. `abyssal_platform_glfw_file_source` (S8): the `read` / `release` pair of `config.assets.source`, paths relative to the current directory; `run_app` installs it (`glfw_main.c`). |
| platform window | `src/window/glfw_window.{h,c}`, `glfw_surface.{h,c}` | Window creation and destruction; WSI bridge (`glfw_surface_instance_extensions`, `glfw_surface_create`). |
| platform input | `src/input/glfw_input.{h,c}` | GLFW callbacks and gamepad diffing into a fixed event ring; GLFW key -> HID table; sticky QUIT (`quit_pending`). |
| platform config | `src/config/config.{h,c}`, `cli.{h,c}` | Defaults < INI < CLI -> `abyssal_engine_settings`; usage text; `CLI_EXIT_USAGE` = 2. |
| platform runtime | `src/runtime/glfw_main.c` | `abyssal_platform_glfw_run_app(argc, argv, desc, app)`: CLI, `--help`, `--list-gpus`, chdir, settings, window, engine create with `config.app` (app->init loads its shaders and creates its pipelines), loop, teardown. |
| platform demo | `demo/main.c`, `demo/shaders/*` | Entry that fills `abyssal_platform_glfw_app_desc` (title) and passes its callbacks to `abyssal_platform_glfw_run_app`. Owns GLSL under `demo/shaders/`; build compiles to `platform/glfw/res/shaders/*.spv`. |

## 3. Frame walkthrough

Engine API v10: the application drives the frame with the primitives (application-driven
mode) or `abyssal_engine_frame(engine, now_ns, events, event_count, stats, stats_size)` drives it with
the same primitives and the `config.app` callbacks (engine-driven mode, `api/engine.c`).
Since API v16 (Mission 0008) every engine-filled caller-owned struct (frame info / stats, memory and
asset statistics, mesh / audio accessors, GPU list) comes with the caller's `sizeof`: the public entry
checks it before any state change and copies only the accepted prefix (`core/engine_abi.h`,
engine-contract §8.20).
Every primitive first checks the engine (live, thread in debug, state of the frame state
machine in `core/frame/engine_frame.c`); a call out of sequence returns
`ENGINE_STATE_EXCEPTION` with no effect.

```
frame_begin(now_ns, events, n, info, info_size)          IDLE -> UPDATING
  1. engine_process_events, in order:
       SURFACE_CREATED(w,h)   store size; surface_changed = 1; headless -> INVALID_PARAMETER
                              renderer_init (instance) if needed; renderer_create_resources
                              (swapchain; registered pipelines built; deferred failures kept)
       SURFACE_RESIZED(w,h)   store size; surface_changed = 1; renderer_resize
       SURFACE_DESTROYED      surface_changed = 1; renderer_destroy_resources
       QUIT                   quit_requested = 1
       KEY/MOUSE/GAMEPAD      pending input queue (full -> events_dropped)
     errors recorded (the first one is returned by frame_end)
  2. engine_update_timing(now_ns) -> info.steps (0..max), first_step_index, step_ns, alpha;
     info.inputs = the pending batch, for the FIRST step only (released at frame_end
     when at least one step ran; a 0-step frame keeps them)
  3. renderer_frame_wait (in-flight fence of the frame slot; other slots read without
     blocking) -> completed serial; retire queue: at most retire_per_frame entries whose
     serial is complete are released (Vulkan objects, copy, slot)
[application: info.steps fixed steps]  (engine-driven: app->update per step)
frame_acquire(&frame, &skip)                             UPDATING -> ACQUIRED
     headless -> SKIP_HEADLESS; no swapchain -> SKIP_NO_SURFACE; 0x0 -> SKIP_MINIMIZED;
     renderer_frame_acquire: OUT_OF_DATE -> swapchain recreated, SKIP_SWAPCHAIN_RECREATED;
     error -> SKIP_ERROR (status kept); else RENDERED (image acquired, command buffer of the
     frame slot begun)
[RENDERED only: passes]  (engine-driven: app->render(frame, alpha))
  pass_begin(frame, desc, &cmd)  renderer_pass_begin: desc NULL = swapchain cleared to opaque black; else colour targets
                                 (texture {0} = swapchain, or RENDER_TARGET textures) + depth target (RENDER_TARGET);
                                 pass_description checks, GPU maxColorAttachments (GRAPHICS_PASS_EXCEPTION);
                                 render pass + framebuffer from the cache (created on first use); barriers: each
                                 target to its attachment layout from its last use; viewport + scissor = target size
  cmd_bind_pipeline / cmd_push_constants / cmd_set_viewport / cmd_set_scissor / cmd_draw
                                 command_encoder: O(1) checks, renderer_cmd_* at once;
                                 first error kept, later commands of the pass ignored
  pass_end(cmd)                  renderer_pass_end: every SAMPLED colour target -> SHADER_READ_ONLY_OPTIMAL;
                                 returns the first error (command error, or GRAPHICS_PASS_INCOMPATIBLE_EXCEPTION)
frame_end(stats, stats_size)                             any open state -> IDLE
     open pass closed (misuse reported); no pass of the frame wrote the swapchain image -> black default pass;
     renderer_frame_end: end command buffer, submit (serial of the slot recorded), vkQueuePresentKHR; SUBOPTIMAL /
     OUT_OF_DATE after present -> swapchain rebuilt (stats.surface_changed = 1);
     host.present(user) if rendered and set; deferred pipeline build failure reported
     once (stats.pipeline_failure, failed_pipeline); stats filled (skip_reason, passes,
     commands, command_error, steps, ...); returns the first error of the frame
```

Application passes (S7, API v14): a pass is targets + commands. `abyssal_engine_pass_desc`
holds `colors` (at most one swapchain image, texture {0}; otherwise RENDER_TARGET textures of a
colour format; at most ABYSSAL_ENGINE_MAX_COLOR_ATTACHMENTS = 8, and the GPU `maxColorAttachments`
is checked at `pass_begin` and at pipeline build) and an optional `depth` target (RENDER_TARGET
texture of a depth format). All targets have the same size. Load CLEAR / KEEP / DONT_CARE; store
KEEP / DONT_CARE. A swapchain target loaded with KEEP keeps its contents only when an earlier pass of
the same frame wrote it (otherwise undefined).

- Synchronisation: the backend tracks the layout of each target image at record time. No render
  graph: the order of passes is the application's. A binding set naming a target of the open pass
  cannot be bound in it (GRAPHICS_PASS_TARGET_SAMPLED_EXCEPTION).
- Compatibility: a 64-bit signature (colour count, depth format, sample count, colour formats) is
  computed from the pipeline attachments at creation and from the pass targets at `pass_begin`
  (`rendering/description/pass_description.c`). `cmd_bind_pipeline` compares the two integers and
  keeps GRAPHICS_PASS_INCOMPATIBLE_EXCEPTION as the first error of the pass. ABYSSAL_FORMAT_SWAPCHAIN
  in a pipeline matches only the swapchain image, never a render target of the same Vulkan format.
- Destruction: a render target goes through the retire queue like any texture (handle stale at once,
  image and cached framebuffers released when the serial completes, no device wait).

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

Frames in flight and swapchain images: two frame slots each own a command buffer, an acquire semaphore and a fence; a swapchain usually has 3 images, each with a render-finished semaphore. Before reusing an acquired image, the renderer waits only for the submit that last rendered to it: each successful submit gets a serial (`rendering/sync/submit_serials.h`, unit test `tst/057_test_submit_serials.c`), the image stores it, and the wait uses the fence of the slot that made the submit, only while that serial is incomplete. A new swapchain starts with serial 0 on every image; a device wait completes all serials. The former per-image fence handle (`imagesInFlight`) was re-submitted by the previous frame, so frame N+1 waited for frame N and frames did not overlap; test 058 measured 0 of 40 overlapping submits on Intel before the fix, 40 of 40 after.

## 4. Surface lifecycle

The platform owns the window and sends surface events carrying the drawable size
in pixels. The engine owns the Vulkan objects. Object groups (`rendering/renderer.h`):

- INSTANCE — `renderer_init`: `VkInstance`, plus the debug report when `debug=1`
  and `VK_LAYER_KHRONOS_validation` is installed (missing layer = warning, validation off).
- DEVICE — first `renderer_create_resources`: physical device pick, `VkDevice` and queues,
  command pool (`RESET_COMMAND_BUFFER`), 2 frame slots (frames in flight: primary command
  buffer, acquire semaphore and fence each, fence created signaled), pipeline layout from the copied app description (descriptor counts
  checked against the GPU limits first; set layouts, then `VkPipelineLayout`). Kept until
  `renderer_shutdown` (destroyed after the pipeline: pipeline layout, then set layouts); then the
  copied app vertex input is checked against the GPU vertex input limits.
- RENDER PASS + PIPELINE — the swapchain render pass (S7: `vulkan_rendering.c`, the only file with classic render pass code) and the pipeline are built with the first swapchain; the pipeline from the SPIR-V words copied at
  create; not destroyed with the swapchain; rebuilt only when the swapchain format changes;
  destroyed with the device. A module the driver rejects maps to `GRAPHICS_SHADER_EXCEPTION`.
- SURFACE — `VkSurfaceKHR` from `host.vk_create_surface` on every `renderer_create_resources`;
  destroyed by `renderer_destroy_resources`.
- SWAPCHAIN — swapchain (old one passed as `oldSwapchain`), image views, framebuffers,
  one render-finished semaphore per swapchain image (command buffers are per frame slot
  since S3, so a swapchain rebuild frees none).

| Situation | Platform sends | Engine does | Observable |
|---|---|---|---|
| First start | `SURFACE_CREATED(w,h)` (queued by `abyssal_platform_glfw_init`) | `renderer_init` once; `renderer_create_resources`: surface, DEVICE, render pass/pipeline from app SPIR-V, SWAPCHAIN | `surface_changed = 1`; `has_surface = 1` |
| Created at 0x0 | `SURFACE_CREATED(0,0)` | surface and DEVICE built; swapchain **deferred** (`SWAPCHAIN_DEFERRED`), not built | `has_surface = 0`; no render until a non-zero resize |
| Resize | `SURFACE_RESIZED(w,h)` | size stored; if the renderer is initialized, `renderer_resize`: `vkDeviceWaitIdle`, SWAPCHAIN rebuilt (only when device and surface exist). Viewport and scissor are dynamic: no pipeline rebuild | `surface_changed = 1` |
| Minimize | `SURFACE_RESIZED(0,0)` | size stored, all GPU objects kept, no render (frame skipped, `SKIP_MINIMIZED`) | `surface_changed = 1`, `rendered = 0`, frame excluded from perf |
| Restore after deferral | `SURFACE_RESIZED(w,h)`, non-zero | `renderer_resize` builds the deferred swapchain | `surface_changed = 1` |
| Out of date during render | (renderer-internal) | acquire `VK_ERROR_OUT_OF_DATE_KHR`: device idle, SWAPCHAIN rebuilt, frame skipped. `VK_SUBOPTIMAL_KHR` on acquire, or `VK_SUBOPTIMAL_KHR` / `VK_ERROR_OUT_OF_DATE_KHR` on present: rebuilt after the frame. Done inside `renderer_frame_end`, not through `renderer_resize` | `swapchain_recreated` -> `surface_changed = 1`; `rendered = 0` on the acquire-OUT_OF_DATE path only |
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

### 4.1 Android host (`platform/android`, nested repository)

The Android runtime is C (NDK) in `platform/android/src`: `android_bridge.c` (`android_main`,
lifecycle, frame loop), `android_surface.c` (Vulkan surface), `android_input.c` (input mapping),
`android_assets.c` (SPIR-V from APK assets). Kotlin is a thin `GameActivity` subclass that only
loads `libabyssal_android.so`: no JNI method, no rendering in Kotlin. The engine sources are
compiled unmodified by `platform/android/CMakeLists.txt` with the NDK (without `core/threads_manager.c` and `resources/`, which the frame path does not use). The audio side (`audio/audio_mixer.c`, `core/engine_audio.c` and the engine-owned device adapter `audio/device/audio_device.c`, Mission 0010: miniaudio selects AAudio, else OpenSL ES) **is** compiled into the Android library and verified on a phone by a native adb test (`platform/android/tst/run_device_tests.sh`), but `android_bridge.c` does not open audio yet.

**Vulkan, not EGL.** The mission text mentions GameActivity *and EGL*; the backend is Vulkan, and
the renderer presents with `vkQueuePresentKHR` inside `abyssal_engine_frame`, so an EGL context
would not be connected to anything. The Android host passes
`vk_instance_extensions = {VK_KHR_surface, VK_KHR_android_surface}`,
`vk_create_surface` = `vkCreateAndroidSurfaceKHR` on the current `ANativeWindow`,
`present = NULL`, and `log` -> logcat. Shaders: SPIR-V compiled at build time from the app's GLSL
(NDK `glslc`), read with `AAssetManager`, passed to `abyssal_engine_create_graphics_pipeline` by the application (`abyssal_android_app` callbacks, API v10).

| Android (native_app_glue) | Android host sends / does |
|---|---|
| `android_main` start | `abyssal_engine_create` (CPU only) |
| `APP_CMD_INIT_WINDOW` | `SURFACE_CREATED(w,h)` from `ANativeWindow_getWidth/Height` |
| `APP_CMD_TERM_WINDOW` | `SURFACE_DESTROYED`, delivered by an immediate `abyssal_engine_frame` inside the command handler: the engine destroys the swapchain and `VkSurfaceKHR` before the `ANativeWindow` goes away |
| `APP_CMD_WINDOW_RESIZED` / `CONTENT_RECT_CHANGED` / `CONFIG_CHANGED`, and a per-iteration size check | `SURFACE_RESIZED(w,h)` when the size changed |
| `APP_CMD_PAUSE` / `APP_CMD_RESUME` | frames stop / restart; the engine is kept (DEVICE kept, as in the table above) |
| Back key | `QUIT` -> `stats.quit_requested` -> `GameActivity_finish`; `abyssal_engine_destroy` when `android_main` returns |

The `android_main` thread owns the loop (`ALooper_pollOnce`, input, `clock_gettime(CLOCK_MONOTONIC)`,
one `abyssal_engine_frame` per iteration) and is the only thread calling the engine.

## 5. Memory model

| Phase | Allocation | Notes |
|---|---|---|
| `abyssal_engine_create(host, config, out)` | ONE host allocation (the central state, measured by the same carving code with base = NULL), plus the asset layer's resource manager when `config.assets.source.read` is set (§5.1); no Vulkan; no file IO | carves the central state; **copies** the settings strings into it; validates `api_version`, `max_pending_events` and the allocator; `renderer_setup` only zeroes the state |
| `abyssal_engine_frame` normal path | none | recording and submit reuse the command pool and sync objects |
| `abyssal_engine_create_graphics_pipeline` | a block of pool slots when none is free (and the doubled directory), one exact-size copy | validated first; on failure nothing is kept (`MEMORY_ALLOCATION_EXCEPTION`) |
| `abyssal_engine_pass_begin`, first use of a target combination (S7) | pass cache entries (render pass + framebuffer), HOST category | documented creation-path exception; a refusal (`MEMORY_BUDGET_EXCEEDED_EXCEPTION` / `MEMORY_ALLOCATION_EXCEPTION`) records nothing; reused afterwards without allocation |
| `abyssal_engine_load_asset` (S8) | the manager's blocks and path index, the CPU payloads (decoded pixels, mesh bytes, PCM in AUDIO, SPIR-V and raw bytes; HOST, AUDIO for PCM), and the textures / buffers it creates (GPU, STAGING) | creation path only, refused by the budget like any creation (cache eviction, then reclaimers, §5.1); a cache hit reuses the loaded entry (no read, no decode); the typed accessors and `abyssal_engine_get_asset_stats` allocate nothing |
| `abyssal_engine_destroy_graphics_pipeline` / `abyssal_engine_destroy` | releases only | destroy releases the pipelines still alive (leak warnings), the pool, then the central state |
| surface events; OUT_OF_DATE / SUBOPTIMAL recreation | yes, in `rendering/vulkan/renderer/*.c` | `malloc`/`calloc` sites on init/create/resize/destroy/recreate paths, all checked with rollback since Mission 0005; `renderer_frame_end`'s record/submit/present path has none. |

Create refuses an invalid config (NULL, bad `api_version`, `max_pending_events`, a
half-set allocator, or a size above `SIZE_MAX`)
before allocating. The host frees its shader buffers right after a successful create
(the engine kept copies). Every host byte goes through `config.allocator` (default: C
library, aligned) and is counted per category (`memory/memory_accounting.h`).

Central state layout, carved in this order (`engine_memory_carve`; each piece zeroed):

```
[ struct abyssal_engine ]     magic, state, host copy, config copy,
                              host allocator + accounting, tunables, state size,
                              last_error, timing, pending-queue header, pipeline store header,
                              pointer to the renderer, frame state machine, application
                              callbacks (copy of config.app), drawable size, quit flag
[ struct renderer ]           VulkanDatas + desc + list of the registered renderer_pipeline
                              (size = renderer_state_size())
[ pending events ]            max_pending_events x 32-byte abyssal_engine_event
[ strings ]                   settings.version, settings.gpu (copied)
```

Outside the central state (allocated on demand, API v9): the pipeline pool blocks
(`pool_chunk_slots` slots of `pipeline_entry` + `renderer_pipeline` each, never moved), its
block directory, and one exact-size deep copy per run-time pipeline. Since S4 (API v11): the
buffer pool blocks (`buffer_entry` + `renderer_buffer`), one copy per buffer debug name, a CPU
copy per buffer created before the device (freed when its GPU part exists), one record per
pending upload, and the GPU allocator metadata (pools, blocks, range nodes), all HOST category.

GPU memory (S4): every `VkDeviceMemory` comes from the engine GPU allocator
(`rendering/gpu_memory/gpu_alloc.c`). Logical bytes (driver sizes of live buffers / staging)
are accounted in GPU / STAGING; the allocator keeps the physical side (committed blocks,
used ranges). Creation, STATIC update and destroy are creation-path operations; DYNAMIC
updates, binds, draws, upload recording and the retirement never allocate (host or GPU).

Textures, binding sets and the transient ring (S6, API v13, details in `docs/engine-contract.md`
§8.16): init order buffers → textures / samplers → binding sets → ring; at device arrival the
GPU parts are created in that order (binding sets last: they name the others and the ring);
teardown in reverse (binding sets, then textures / samplers, ring, buffers) before the device.
`frame_begin` adds step 6 (ring segment reset, deferred growth); texture uploads follow the
buffer uploads at the head of the frame.

Render targets and passes (S7, API v14): a render target is a texture and is budgeted as a normal
GPU reservation, with no exemption for application targets (DESIGN-0003 A.1). A swapchain-sized
target (`size_mode` SWAPCHAIN) that is refused or fails is left without image (state FAILED, with
the status); it is retried at the next extent change. The pass cache (render passes and framebuffers
in `vulkan_rendering.c`) is HOST memory, refusable, and is created on the first use of a target
combination in `pass_begin` (documented creation-path exception, like a swapchain recreation); later
uses allocate nothing. Framebuffers are released with the views they use and everything is destroyed
with the device.

Memory policy (S5, API v12, details in `docs/engine-contract.md` §8.15): `config.memory` selects
FREE (default: everything counted, nothing refused by the engine) or CONTROLLED (budgets per
category HOST / GPU / STAGING / AUDIO and in total, on LOGICAL sizes known before any
allocation). The pure policy is `memory/memory_accounting.{h,c}` (reserve refused or accepted,
commit, cancel, release, overrun episodes); the closed list of infrastructure allocations that
are never refused but always counted is `memory/memory_infra.h` (CORE_STATE = the central
state, SWAPCHAIN = estimated swapchain images; FRAME_CONTEXT and SWAPCHAIN_PASS count 0 bytes
today), reached only through `engine_memory_alloc_infra` / `engine_memory_account_infra`
from the callers whitelisted by `tst/check_frame_alloc.sh`. `core/engine_memory_control.{h,c}`
holds what needs the engine: the refusal sequence of the public creation calls (rollback →
cached assets evicted (S8, §5.1) → application reclaimers → release of the deferred destructions after a device wait → one retry → final
`MEMORY_BUDGET_EXCEEDED_EXCEPTION` with its detail), the overrun logs (once per episode), the
public statistics (logical per category with `pending_release` from the retire queue, physical
device memory apart) and the teardown balance check per category. Budget checks, reports and
statistics never allocate (frame path).

- Alignment: `_Alignof(max_align_t)` (16 on this build) for every engine allocation.
- The measuring pass and the carving pass run the same code: sizes and offsets cannot diverge.
- `abyssal_engine_destroy` releases everything through the allocator, the central state last.

There is no `resources_dir` and no engine-owned shader path string: shaders are
in-memory descriptions only (API v4); the pipeline layout (API v5), the vertex input (API v6) and the pipeline states (API v7) are in-memory descriptions too,
grouped in one graphics pipeline description since API v8.

Pipelines (API v9, kept in v10): every pipeline is created by the application with
`abyssal_engine_create_graphics_pipeline` and lives in the pipeline store
(pool slot = entry + `renderer_pipeline`, copy allocated at its exact size). There is
no `config.graphics_pipeline` drawn pipeline (removed in API v10): each pipeline the
app draws is one of these run-time pipelines. The renderer keeps every registered
`renderer_pipeline`. Vulkan lifetimes: each pipeline is built with the render pass
(first swapchain, or at once when created later), rebuilt from its copy when the
swapchain format or the device changes (the handle stays valid), destroyed
pipeline-then-layout before the render pass and the device (`docs/engine-contract.md`
§8.9).

### 5.1 Asset layer (S8, API v15)

Position. The asset layer (`core/engine_assets.{h,c}`) sits above the resource lifecycle: it is a
client of the existing resource manager (`resources/manager`, `resources/registry`, the loaders). It
does not own GPU objects: textures and buffers are created through the same internal calls as the
public `create_texture` / `create_buffer` (SAMPLED texture with initial data, STATIC vertex / index
buffers), so validation, budgets, the refusal sequence, deferred destruction and statistics are the
ones of §4 to §5. One resource manager per engine instance, created at `abyssal_engine_create` only
when `config.assets.source.read` is set (read and release go together; otherwise
`INVALID_PARAMETER_EXCEPTION`). Without a source, `abyssal_engine_load_asset` returns
`ENGINE_STATE_EXCEPTION` and the statistics are zero.

Data flow of a load (`abyssal_engine_load_asset(engine, type, path, &asset)`, engine thread, state
IDLE or UPDATING, never ACQUIRED or RECORDING):

```
path check   non empty, <= ABYSSAL_ASSET_PATH_MAX (255) bytes, no "..", relative to the source root
registry     path declared once with its type (PROD mode): one path keeps one type
manager      RES_SYNC request, dedup by path: an existing entry gives a new reference
read         config.assets.source.read(path) -> bytes (synchronous, on the engine thread)
decode       TEXTURE: engine raw "ATEX" (asset_formats) or PNG (asset_codecs)
             MESH:    engine raw "AMSH" (asset_formats)
             SHADER:  SPIR-V, checked by the existing loader, host copy (4-aligned)
             AUDIO:   Ogg Vorbis (asset_codecs) -> 16-bit PCM, counted in AUDIO
             DATA:    the raw bytes
finalize     TEXTURE: create_texture (SAMPLED, initial data; RGBA8_SRGB + mip chain from PNG)
             MESH:    create_buffer STATIC vertex (+ index); asset-owned flag set
release      the read buffer goes back through config.assets.source.release
handle       asset id, reference count 1; a failed load is not kept (the next load reads again)
```

- Typed accessors (`asset_texture`, `asset_mesh`, `asset_audio`, `asset_bytes`) and
  `get_asset_stats` allocate nothing. An asset-owned texture or buffer cannot be destroyed with the
  public `destroy_texture` / `destroy_buffer` (`ENGINE_STATE_EXCEPTION`): the asset layer owns it.
- Path rules, types and the status list are in `engine/src/api/engine/assets.h` (included by `engine.h`).
  Raw file headers: "ATEX" and "AMSH", 32 bytes, little-endian, version 1; parsed byte by byte with
  exact size and index range checks, on every platform.

Cache and ownership:

- After the last release an asset is cached: its resources stay alive and a new load reuses them
  without a read. The cache is bounded by `cache_max_bytes` (default 64 MiB from
  `engine_tuning.asset_cache_max_bytes`; `ABYSSAL_MEMORY_UNLIMITED` = no limit; 0 = evict at once),
  counted as CPU and GPU bytes together. Oldest released entries are evicted first; the bound is
  enforced on every release and on every change of the limit (`set_asset_cache_limit`).
- Referenced assets and application resources (render targets included) are never evicted.
  `unload_unused_assets` evicts every cached asset.
- At `abyssal_engine_destroy`, assets still referenced are listed (one WARNING per asset, with its
  path and reference count), then destroyed with the cached ones.

Budget eviction in the refusal sequence (CONTROLLED policy, §5):

1. rollback of the refused creation;
2. cached assets are evicted, oldest first, until the refused category (or the total) has the
   missing bytes (`engine_assets_reclaim`, called first by `call_reclaimers`);
3. the application reclaimers run;
4. deferred destructions are released after a device wait, one retry, then
   `MEMORY_BUDGET_EXCEEDED_EXCEPTION`.

The same eviction runs when `set_memory_budget` lowers a budget below the current use. The FREE
policy never evicts for a budget. A load refused by the budget therefore fails with
`MEMORY_BUDGET_EXCEEDED_EXCEPTION` only after the cache has been emptied as far as needed.

Codec selection (chosen by the build file, not by `#ifdef`):

- `engine/CMakeLists.txt` lists `src/resources/assets/asset_codecs.c` with the PC library loaders:
  PNG through libpng (RGBA8_SRGB, full mip chain) and Ogg Vorbis through vorbisfile (16-bit PCM).
  `asset_codecs_none.c` is listed with the frame-test sources instead: PNG and Ogg return
  `ASSET_UNSUPPORTED_EXCEPTION`. `engine/bld/Makefile_engine` follows the same split
  (`asset_codecs.o` in the loader objects; `ASSET_CODECS_NONE_OBJ` apart).
- Android (nested repository, not in this tree): per the S8 facts it builds with `asset_codecs_none.c`
  (no PNG / Ogg there). No new dependency is added for S8.

Platform file sources (`config.assets.source`, the host side of "the engine does no file IO"):

- GLFW: `abyssal_platform_glfw_file_source` (`platform/glfw/src/resources/file_loader.c`). Paths are
  relative to the current directory; `abyssal_platform_glfw_run_app` installs it automatically
  (`glfw_main.c`). Apps that call `abyssal_engine_create` themselves set `config.assets.source`.
- Android: `android_assets_file_source` reads from the APK `assets/` through `AAssetManager`, installed
  by the bridge (nested repository, not verified in this tree).
- The callbacks run on the engine thread, synchronously, inside `load_asset`. They are never called on
  the frame path. No async loader thread exists in S8: loads are synchronous; no hot reload.

Memory: every bookkeeping structure and CPU payload goes through the engine host allocator (16-byte
header with size, category and magic "ABLK"; categories HOST and AUDIO for PCM), counted like §5.
Nothing is preallocated: the resource manager's slot table grows by chunks of 32 slots (slots never
move), its path index starts at 64 and doubles; the asset registry grows on demand. `max_resources`
and `max_assets` are maxima (0 = hard maximum), not preallocated sizes.

## 6. Headless and determinism

The engine has no simulation (API v10, Q3): it provides the fixed-timestep scheduler
(`core/timing.c`) and hands each step to the application (`info.steps` in the
application-driven mode, `app->update(step)` in the engine-driven mode, with the pending
inputs on the first step of the frame). The former demo simulation (integer angle of a
quarter turn per second, Right/Left speed, Space pause, Enter colour, Escape quit, FNV-1a
state hash) is application code (`triangle_scene.c` in the demo and the apps, Android
`demo/android_demo_app.c`) and a test fixture (`engine/tst/fixture/test_simulation.c`,
`fixture_sim_step` / `fixture_sim_hash`) used by tests 013, 014, 015, 016 and 034.

Replay and determinism:
- `abyssal_engine_step(engine, events, n)` runs one step (the same
  `engine_process_events` as a frame, then `app->update`, without timing or render).
  Same binary, same machine and same event log give the same state hash. Cross-platform
  bit-identity is not required (mission §8).
- Headless lifecycle, determinism and frame-path allocation are covered by
  `tst/011`–`016` (see §9).

Headless mode:
- A host without `vk_create_surface` is headless: `SURFACE_CREATED` is rejected with
  `INVALID_PARAMETER_EXCEPTION` (the engine stays usable), `present` is NULL, frames only
  simulate (`rendered = 0`). No Vulkan function is called, not even at
  destroy. No shaders (`shader_count == 0`) is allowed only
  for a headless host; a windowed host must supply a VERTEX and a FRAGMENT
  description or create fails with `GRAPHICS_SHADER_EXCEPTION`.

## 7. Threading

- No engine thread. The caller's thread owns the engine: every `abyssal_engine_*` call on an
  instance must come from that thread, the one that delivers the surface events. No function locks.
  With `settings.debug` and `host.thread_id`, every entry point (`abyssal_engine_destroy` included)
  refuses another thread with `ENGINE_THREAD_EXCEPTION`.
- GLFW callbacks run inside `glfwPollEvents`, on the same thread (`glfw_input.h`).
- The normal frame path does not allocate. Host callbacks are bounded: `present` once per
  rendered frame, `vk_create_surface` only on surface create.
- Audio (Missions 0009, 0010): `abyssal_engine_audio_render` is the ONE engine function that runs on another
  thread, one thread at a time: the host's pump thread on the manual path, or the device thread of the
  engine-owned miniaudio device (WASAPI on PC, AAudio on Android), whose data callback only admits one pull
  through a lock-free gate and calls `render`. It touches only the mixer stream (no engine state), never locks,
  never allocates. Owner and renderer communicate through per-slot mailboxes (release / acquire,
  engine-contract §8.21); `stop_and_drain` guarantees no pull in flight before anything is freed (§8.22).
  miniaudio's own threads (device, reroute) are library threads, outside rule 7 (documented exception).
  `threads_manager` is not wired.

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
- Further plain C tests: `tst/013_test_core.c`, `014_test_determinism.c`, `015_test_headless.c`,
  `016_test_frame_alloc.c`.
- Static frame-path allocation gate: `tst/check_frame_alloc.sh` (`make check_frame_alloc`,
  CTest `abyssal_engine_frame_alloc_check`).
- `abyssal_engine_glfw_free` = the gate of §8 (`tst/check_glfw_free.sh`).
- Catch2 suites `tst/000_test_main.cpp`, `001`, `003`–`005`: built by `make -C engine test`
  (Makefile only, not ported to CMake). The OpenAL experiments (`006_test_openal.cpp`, `al.c`, `al_vorbis.c`)
  were removed with the legacy audio module (Mission 0009).
- Audio (Mission 0009): `tst/061_test_audio_mixer.c` (render side alone, golden PCM, bit-exact hash),
  `tst/062_test_audio.c` (engine audio API on the fake renderer with the raw PCM test codec
  `tst/fixture/raw_audio_codec.c`, `--wrap` malloc, poisoning allocator, two-thread stress).

Platform (`make -C platform/glfw unit_tests`, or `ctest`):
- `abyssal_platform_glfw_config_tests` = `tst/010_test_config_cli.c`.
- `abyssal_platform_glfw_input_tests` = `tst/020_test_glfw_input.c`.
- `abyssal_platform_glfw_gpu_pipeline_tests` / `..._gpu_pipeline_negative_control` = `tst/030_test_gpu_pipelines.c`
  (window + Vulkan GPU, run next to the demo shaders; `SKIP_RETURN_CODE` 77 when no window
  system, GPU, shaders or, for the negative control, validation layer). Also run by
  `make -C platform/glfw unit_tests` (`gpu_tests`, logs in `tst/out/`).
- `abyssal_platform_glfw_gpu_lifecycle_tests` / `..._gpu_lifecycle_negative_control` =
  `tst/040_test_gpu_lifecycle.c` (S3, hidden window, same skip rules): destroy in flight and in a
  pass without device wait, minimized frames, surface cycle, format change, teardown, `--debug`
  with 0 validation messages; the negative control releases in flight and must be reported.
- Deferred destruction without GPU (engine): `tst/035_test_retire_queue.c` (pure queue and
  serials) and `tst/036_test_deferred_destruction.c` (engine on the fake renderer).
- GPU memory and buffers (S4): `tst/037_test_gpu_alloc.c` (allocator on a simulated discrete /
  UMA / ReBAR backend with failure injection), `tst/038_test_buffers.c` (engine on the fake
  renderer: lifecycle, uploads, DYNAMIC copies, encoder validation, zero allocation);
  platform `abyssal_platform_glfw_gpu_buffer_tests` / `..._gpu_buffer_negative_control` =
  `tst/041_test_gpu_buffers.c` (indexed instanced quad with vertex attributes on a real GPU,
  demo shader `quad.vert`, same skip rules; §8.14 of `docs/engine-contract.md`).
- Controlled memory mode (S5, API v12): engine `abyssal_engine_memory_budget_tests` =
  `tst/039_test_memory_budget.c` (pure policy + engine on the fake renderer: exact boundaries per
  category and total, refusals with rollback and detail, forced infrastructure, reclaimers,
  failure injection, FREE equivalence, statistics, zero allocation over budget); platform
  `abyssal_platform_glfw_gpu_memory_budget_tests` = `tst/042_test_gpu_memory_budget.c` (real GPU,
  exit 77 skipped: tight GPU budget refusing a buffer while rendering continues, 1-byte budget
  overrun reported, 0 validation messages); §8.15 of `docs/engine-contract.md`.
- Textures, binding sets, transient ring (S6, API v13): engine 043 / 044 / 045 / 046 / 047 (pure:
  descriptions, binding rules, ring arithmetic, pool plan, CPU stores), 048 (engine on the fake
  renderer with failure injection, encoder binding rules and set disturbance), 033 (S6 frame path zero allocation, ring growth the only
  frame-path allocation); platform `abyssal_platform_glfw_gpu_texture_tests` /
  `..._gpu_texture_negative_control` = `tst/050_test_gpu_textures.c` (textured quad with read-back,
  demo shaders `textured.vert` / `textured.frag`, ring growth, budgets, destroy in flight); §8.16.
- Render targets and passes (S7, API v14): engine `tst/049_test_pass_description.c` (pure pass
  descriptions, target rules, signatures), `tst/051_test_s7_passes.c` (engine on the fake renderer:
  offscreen pass sampled by a swapchain pass, compatibility, sampled-target guard, MRT + depth,
  swapchain-sized targets, failure injection with rollback, budget refusals, destroy in flight),
  033 (zero allocation in both modes, now with an offscreen pass sampled by the swapchain pass),
  016 (frame path with render targets alive); `check_frame_alloc.sh` rule 6 (`vulkan_rendering.c`
  libc-free, pass cache growth `grow` the only hook caller); platform
  `platform/glfw/tst/052_test_gpu_passes.c` (real GPU: render to texture read back, LOAD_KEEP, depth
  test, two colour targets, pipeline / pass mismatch, 200-frame steady state with driver allocations,
  host calls and render pass / framebuffer creations flat, swapchain-sized colour and depth targets
  following a window resize, budget refusal, destroy in flight, 0 validation messages, and a negative
  control with `retire_immediately`).
- Assets (S8, API v15): engine `tst/053_test_asset_formats.c` (pure parsers of the ATEX / AMSH
  headers), `tst/054_test_assets.c` (engine on the fake renderer with the real PNG and Ogg codecs:
  raw and PNG textures, dedup by path, ownership, contract errors, meshes, shader / data / audio,
  references and cache, budget eviction before the reclaimers, failure injection sweeps with
  rollback); 017 / 018 / 019 updated for on-demand growth; 016 and 033 zero-allocation gates cover the
  accessors (`check_frame_alloc.sh` scans them); platform `platform/glfw/tst/055_test_gpu_assets.c`
  (real GPU: shaders, mesh and textures loaded by path, drawn, read back, budget eviction on the
  device, destroy in flight, leak listing, negative control; 0 validation messages).

PC smoke (needs a display and a GPU):
- Build the demo first: `make -C platform/glfw demo` (compiles demo GLSL →
  `res/shaders/*.spv` with **glslangValidator**, then `bin/main.exe`). Then
  `make -C platform/glfw smoke` runs `tst/smoke_pc.sh bin/main.exe`; logs go to `tst/out/smoke`.
  Opt-in CTest `abyssal_platform_glfw_smoke`: `ABYSSAL_PLATFORM_GLFW_SMOKE=ON`.
- Smoke S1–S7 run against the **platform demo** only; engine/platform tests never depend on
  a separate game app.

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

### GPU tests on several GPUs

- The platform GPU tests (030, 040, 041, 042, 050, 052, 055, 056, 058) select the GPU through `platform/glfw/tst/gpu_test_select.h`: environment variable `ABYSSAL_TEST_GPU_ID=VVVV:DDDD` (or `VVVV:DDDD/N`, hex vendorID:deviceID, optional gpu_instance N), else the first line of `abyssal_test_gpu.txt` in the working directory, else the engine default (first suitable device).
- The engine prints `Using GPU: <name> (<vendor>:<device> instance <N>)` on stdout, which the tests write to their `--log` file; that line tells which device really ran, since the engine falls back to the first suitable device when the requested one is absent.
- `platform/glfw/tst/run_gpu_set.sh <label> [VVVV:DDDD]`, run from `platform/glfw` after `./build_win.sh gpu_tests`, runs every GPU test in its modes (normal, `--negative-control`; 056 also `--negative-control --no-sync`; 058 normal), writes logs to `tst/out/gpuset_<label>/`, prints a table `TEST | MODE | RESULT | RC | SECONDS | VALMSG | DEVICE`, exits 1 on any failure and warns on a device mismatch.
- On this PC, Intel(R) Graphics (`8086:7d67`, integrated) and NVIDIA RTX PRO 1000 Blackwell Generation Laptop GPU (`10de:2db8`, discrete) each pass the whole set: 17 of 17.
- Test 058 calibrates a GPU-bound load (full-window instanced quads doubled until a frame takes more than 25 ms), then asserts that at least half of the submits are issued while the previous frame is still running on the GPU, that no swapchain image wait blocks, and 0 validation messages (synchronization validation when available).

## 10. Not in this tree, known limits

- Android (`platform/android`): separate nested repository (ignored here); its runtime drives the
  same `engine.h` API with no engine change (§4.1, `platform/android/README.md`).
- No swapchain pre-rotation: the renderer passes `currentTransform` as `preTransform` and sizes
  the swapchain from `currentExtent`, but rotates neither the extent nor the clip space. On
  Android, after a rotation to landscape, the image keeps the panel's native (portrait) size and
  is stretched to the window (seen on the emulator). Fixing it needs a renderer change plus a
  shader-contract change (rotation applied after the aspect correction).
- Launcher: independent repository. It talks to the engine only through `docs/engine-contract.md`.
- Shader descriptions (API v4: stage + SPIR-V + entry point per shader), the pipeline layout
  (API v5: push constant ranges + descriptor set layouts), the vertex input (API v6: vertex buffer
  bindings + attributes) and the fixed-function states (API v7: topology, rasterization, depth,
  blending, multisampling) are described by the app, grouped since API v8 in one pipeline description
  from which the engine builds every pipeline (`abyssal_engine_create_graphics_pipeline`); since
  API v10 the application draws them (bind, push constants, viewport, scissor, draw through the
  command encoder; the engine pushes and draws nothing). Still limited (not a material system):
  vertex and index buffers since API v11 (S4, `docs/engine-contract.md` §8.14), uniform and storage buffers, textures, samplers and binding sets since API v13 (S6, §8.16), passes since S7 (swapchain image or render targets, §3 and below). Canonical text:
  the "INTERFACE CONTRACT of a pipeline" comment in `engine/src/api/engine/pipeline_types.h`;
  frame API: `docs/engine-contract.md` §8.12.
- Render targets (S7, API v14): the depth formats D32_FLOAT, D24_UNORM_S8_UINT and D16_UNORM are
  render-target only (no sampling of depth targets); no stencil state; one sample (no MSAA); no
  render graph (the application orders the passes); no `abyssal_engine_resize_texture`: swapchain-sized
  targets follow the swapchain automatically, fixed-size targets are destroyed and recreated by the
  application. Render targets have one mip and no initial data.
- `stats.has_surface` is the renderer's swapchain-ready flag, not "a surface exists": after
  `SURFACE_CREATED(0,0)` it is 0 although the surface exists.
- `vkQueueWaitIdle` is not used. `vkDeviceWaitIdle` remains ONLY on the rare paths (S3): swapchain
  recreation (resize, OUT_OF_DATE / SUBOPTIMAL), surface loss (`SURFACE_DESTROYED`,
  `VK_ERROR_SURFACE_LOST_KHR`), device recreation, engine destruction, and the refusal sequence of a creation (S5, only when deferred destructions are pending). Destroying a pipeline
  no longer waits: it goes through the retire queue (`docs/engine-contract.md` §8.13); every
  device wait is counted (`renderer_idle_count`) and releases the queue without bound.
- Assets (S8, API v15, §5.1): loads are synchronous only (no async or streaming, no hot reload). No
  mesh format beyond the raw AMSH (no glTF / OBJ: a parser would be needed, none is added). PNG and
  Ogg only in the PC build (`asset_codecs_none.c` elsewhere). Audio assets are decoded but nothing
  plays them (no audio backend in the frame API). Textures from PNG are always RGBA8_SRGB with a full
  mip chain. The cache limit counts CPU and GPU bytes together.
- Only input events reach the application's fixed steps (the engine only computes them via its scheduler). Surface and quit events stay at frame level.
- The engine installs **no data** (no `share/abyssal_engine`); install removes a stale tree if present.

## 11. Files by responsibility

- Public: `engine/src/api/engine.h` (installed umbrella: `abyssal_engine/engine.h`),
  `engine/src/api/engine/*.h` (installed under `abyssal_engine/engine/`),
  `engine/src/api/engine.c` (implementation); `platform/glfw/src/api/platform_glfw.{h,c}`.
- Frame and state: `engine/src/core/{engine_core,timing,return_codes}.{h,c}`, `core/exceptions/*_exceptions.h`, `core/frame/{engine_frame,frame_serial}.{h,c}`, `resources/core/{resource_pool,retire_queue}.{h,c}`, `rendering/cmd/command_encoder.{h,c}`, `events/event_queue.{h,c}`, `memory/arena.{h,c}`.
- Rendering: `rendering/renderer.h`, `rendering/description/{shader_description,pipeline_layout_description,vertex_input_description,pipeline_state_description,graphics_pipeline_description,pass_description}.{h,c}`, `rendering/pipeline/pipeline_store.{h,c}`, `rendering/vulkan/{vulkan_renderer,vulkan_rendering,vulkan_shader,vulkan_pipeline_layout,vulkan_vertex_input,vulkan_pipeline_state,vulkan_graphics_pipeline,vulkan_version}.{h,c}`, `rendering/gpu/gpu_selection.{h,c}`. No engine `rendering/shaders/` directory (removed with API v3).
- Audio (Mission 0009): `engine/src/api/engine/audio.h` (public), `core/engine_audio.{h,c}` (owner side), `audio/audio_mixer.{h,c}` (render side); engine-owned device (Mission 0010) `audio/device/audio_device.{h,c}` + `audio/device/vendor/miniaudio.h` (one folder to replace the device library); platform `platform/glfw/src/runtime/audio_session.c` (owned device or manual discard pump); tests `tst/061`-`066` (066: unconfirmed stop / quarantine), `platform/android/tst/030_test_android_audio_device.c` (on the phone through adb).
- Not in the frame: `core/threads_manager.{h,c}`; `resources/*` only through the asset calls (S8, §5.1).
- Assets (S8): `engine/src/core/engine_assets.{h,c}`, `resources/assets/asset_formats.{h,c}`, `asset_codecs.{h,c}`, `asset_codecs_none.c`, `resources/manager/*`, `resources/registry/asset_registry.{h,c}`; platform `platform/glfw/src/resources/file_loader.c` (file source); tests `tst/053_test_asset_formats.c`, `tst/054_test_assets.c`, `platform/glfw/tst/055_test_gpu_assets.c`.
- Engine tests: `tst/011_test_api.c` … `016_test_frame_alloc.c`, `tst/012_test_gpu_selection.c`, `tst/021_test_shader_description.c`, `tst/022_test_pipeline_layout_description.c`, `tst/023_test_vertex_input_description.c`, `tst/024_test_vulkan_vertex_input.c`, `tst/025_test_pipeline_state_description.c`, `tst/026_test_vulkan_pipeline_state.c`, `tst/027_test_graphics_pipeline_description.c`, `tst/049_test_pass_description.c`, `tst/051_test_s7_passes.c`,
  `tst/061_test_audio_mixer.c`, `tst/062_test_audio.c`, Catch2 `tst/00[0-5]_*.cpp`; gates `tst/check_glfw_free.sh`, `tst/check_frame_alloc.sh`.
- Platform: `src/window/glfw_{window,surface}.{h,c}`, `src/input/glfw_input.{h,c}`, `src/config/{config,cli}.{h,c}`, `src/runtime/glfw_main.c`, `src/resources/file_loader.c`, `demo/main.c`, `demo/shaders/*`; tests `tst/010_test_config_cli.c`, `tst/020_test_glfw_input.c`, `tst/030_test_gpu_pipelines.c` (run-time pipelines on a real GPU + validation negative control; exit 77 = skipped without window system / Vulkan GPU), `tst/052_test_gpu_passes.c` (S7 render targets and passes on a real GPU), `tst/smoke_pc.sh`.

## Mission-0003 summary

Mission 0003 (DESIGN-0003, phases 6 to 8) takes the engine from the API v9 pipeline design to
frame primitives, a robust GPU lifecycle, a memory policy, GPU resources, render targets and passes,
and an asset layer. Every step is additive: sources written for one API version compile unchanged
with the next (`docs/engine-contract.md` §8).

Steps (what each one delivered; section references are to this file):

- S1 (API v9): memory foundation. Host allocator hook with the default allocator and per-category
  accounting (FREE policy), a generic resource pool with 64-bit ids, run-time pipelines moved into a
  pool, central state carved through the allocator (§2, §5).
- S2 (API v10): frame primitives (`frame_begin`, `frame_acquire`, `pass_begin` / `pass_end`,
  `frame_end`), the command encoder, `abyssal_engine_frame` with `config.app` callbacks,
  `handle_events`, `run_app`. The simulation left the engine: it is application code and a test
  fixture (§3, §6).
- S3 (API v10, no bump): GPU frame serials, the retire queue (pipeline destruction without a device
  wait), command buffers per frame in flight, the thread contract checked in debug, skip reasons (§4,
  §8.13 of the contract).
- S4 (API v11): the engine GPU memory allocator (pure logic, then the Vulkan backend), STATIC and
  DYNAMIC buffers, uploads at the head of the frame, vertex and index binding, indexed draws, GPU and
  STAGING accounting (§2, §5).
- S5 (API v12): controlled memory mode: budgets per category and in total, `set_memory_budget`,
  explicit refusals with detail, application reclaimers, public statistics (§5).
- S6 (API v13): textures, samplers, binding sets (set layout cache, extensible descriptor pools), the
  transient uniform ring (§2, §5).
- S7 (API v14): render targets and application passes (colour, depth, several colour targets),
  render pass and framebuffer cache, barriers, pipeline / pass compatibility signature,
  swapchain-sized targets that follow the swapchain (§3, §5, §10).
- S8 (API v15): asset layer: `abyssal_engine_load_asset` by path (texture, mesh, shader, audio, data),
  reference counts and cache bounded by `cache_max_bytes`, budget eviction before the application
  reclaimers, codecs chosen by build, the GLFW and Android file sources, raw ATEX / AMSH formats
  (§5.1).

API versions reached: 9 (S1), 10 (S2, kept by S3), 11 (S4), 12 (S5), 13 (S6), 14 (S7), 15 (S8), 16 (Mission 0007 device_lost + anomaly counters; Mission 0008 size negotiation of the nine getters, not additive).
The current engine API version is `ABYSSAL_ENGINE_API_VERSION` 16 (`engine/src/api/engine/core.h`, included by `engine.h`).

Mission 0007 (solid base, additive within v16): `abyssal_engine_get_device_lost` (sticky LOST state of the renderer)
and the accounting anomaly counters in `abyssal_engine_memory_stats` (engine-contract §8.19); teardown of a LOST
renderer without any Vulkan destroy / free / wait call when its device is not idle within one bound (the device is
abandoned, host memory still released: `vkr_settleLostDevice`, `vulkan_destroy_device`,
`vulkan_gpu_memory_abandon`; `docs/design/frame-error-policy.md`); one in-memory `VkPipelineCache` per device
(creation failure = no cache). Decision recorded: the `vkr_*` symbols of the static library stay visible (no
`-fvisibility=hidden`, no `ld -r` + `objcopy` pass): the `vkr_` prefix is the namespace of the backend's
cross-file helpers, as in other C Vulkan libraries; hiding them would cost build complexity for no reported clash.

Mission 0008 (API v16 size negotiation, NOT additive — engine-contract §8.20): the nine getters that fill a
caller-owned struct (`abyssal_engine_get_memory_stats`, `abyssal_engine_last_memory_failure`, `abyssal_engine_frame_begin`,
`abyssal_engine_frame_end`, `abyssal_engine_frame`, `abyssal_engine_get_asset_stats`, `abyssal_engine_asset_mesh`,
`abyssal_engine_asset_audio`, `abyssal_engine_list_gpus`) take a trailing `uint32_t` size (the caller's `sizeof` of
the output struct); a size that is neither `>= sizeof(current struct)` nor a published snapshot is refused with
`INVALID_PARAMETER_EXCEPTION` and nothing is written. They are exported as `<name>_v16` through object-like macros in
`engine/src/api/engine/core.h`: a stale object file compiled against an earlier header fails to link instead of being
silently overwritten. The `_v16` link suffix is the compatibility mechanism — there is no v17 rename (decision D1).
`engine_abi_out_size()` / `ENGINE_ABI_OUT_SIZE` (engine/src/core/engine_abi.h) implement the rule; the _Static_asserts
freeze the nested layouts and the v16 sizes on 64-bit targets (all shipped ABIs).

Open limits (the S8 limits, then the limits already documented above; §10 has the full list):

- Frame path allocations: the normal frame path allocates nothing (tests 016 and 033). The
  allocations that remain are the first use of a target combination in `pass_begin` (render pass and
  framebuffer cache, S7, §5), the growth of the transient uniform ring after a refusal at
  `frame_begin` (S6, §2), and the swapchain recreation paths (§5). The render pass and framebuffer
  creation at first use is therefore not the only frame-path allocation.
- Assets (S8): synchronous loads only (no streaming, no async loader, no hot reload); no mesh format
  beyond the raw AMSH (no glTF / OBJ); PNG and Ogg only in the PC build (so no playable audio asset on
  Android until a codec exists there); PNG textures are always RGBA8_SRGB with a full mip
  chain; the cache limit counts CPU and GPU bytes together.
- Passes and targets (S7): no render graph (the application orders the passes); one sample (no MSAA);
  depth targets cannot be sampled; no stencil state; no `abyssal_engine_resize_texture` (fixed-size
  targets are recreated by the application).
- Audio (Mission 0009): whole-file decode (a track costs frames x channels x 2 bytes of AUDIO while
  loaded; streaming is a follow-up, engine-contract §8.21); no 3D / effects / buses; the Android
  backend is source only (unbuilt, unverified) and not wired into `android_bridge.c`.
- Engine and platform (§10): no swapchain pre-rotation; `threads_manager` is not
  wired into the frame; device waits remain on the rare paths listed in §10; only input events reach
  the fixed steps; the engine installs no data; the launcher and Android are separate repositories.
