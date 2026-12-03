#ifndef ABYSSAL_ENGINE_API_CORE_H
#define ABYSSAL_ENGINE_API_CORE_H

#ifndef _INC_ABYSSAL_ENGINE_H_
#include <stddef.h>
#include <stdint.h>

#include "core/return_codes.h"
#endif

#if defined(__cplusplus) && !defined(_INC_ABYSSAL_ENGINE_H_)
extern "C"
{
#endif

/** Bumped on every incompatible change of this header (1 = old create/run API,
 *  2 = frame API with resources_dir/read_file, 3 = shaders supplied by the app,
 *  4 = generic shader descriptions: stage + SPIR-V + entry point array,
 *  5 = pipeline layout described by the app: push constant ranges + descriptor
 *  set layouts, 6 = vertex input described by the app: vertex buffer bindings
 *  + vertex attributes, 7 = pipeline states described by the app: topology,
 *  rasterization, depth, blending, multisampling, 8 = unified graphics
 *  pipeline description + create/destroy API, config.graphics_pipeline,
 *  9 = host allocator (config.allocator) instead of the host memory block
 *  (query_memory and the memory argument of create removed), pipelines
 *  allocated on demand (max_graphics_pipelines, graphics_pipeline_bytes and
 *  abyssal_engine_graphics_pipeline_size removed), 64-bit pipeline handles,
 *  Vulkan 1.1 required (GRAPHICS_VULKAN_VERSION_EXCEPTION)), 10 = frame
 *  primitives (frame_begin / frame_acquire / pass_begin / pass_end /
 *  frame_end), command encoder (cmd_*), handle_events, engine-driven
 *  callbacks (config.app); the engine no longer simulates nor draws by itself
 *  (config.graphics_pipeline, render extracts, abyssal_engine_render and
 *  abyssal_engine_state_hash removed), host.thread_id, 11 = buffers
 *  (create / destroy / update_buffer, buffer_status, STATIC and DYNAMIC update
 *  rates) on the engine GPU memory allocator, vertex / index buffer binding and
 *  indexed draws (cmd_bind_vertex_buffers, cmd_bind_index_buffer,
 *  cmd_draw_indexed); a draw on a pipeline with vertex attributes is valid when
 *  its vertex buffers are bound; new statuses GPU_OUT_OF_MEMORY_EXCEPTION,
 *  GRAPHICS_BUFFER_EXCEPTION, GRAPHICS_BUFFER_UNREADY_EXCEPTION,
 *  GRAPHICS_VERTEX_BINDING_EXCEPTION (additive: v10 sources compile unchanged),
 *  12 = memory policy (config.memory: FREE or CONTROLLED budgets per category
 *  and in total), abyssal_engine_get_memory_stats / reset_memory_peaks /
 *  set_memory_budget / set_memory_total_budget / last_memory_failure,
 *  memory reclaimers (add / remove_memory_reclaimer),
 *  abyssal_engine_frame_stats.over_budget_mask, new status
 *  MEMORY_BUDGET_EXCEEDED_EXCEPTION (additive: v11 sources compile unchanged),
 *  13 = textures (create / destroy / update_texture, texture_status, formats,
 *  optional mip generation), samplers, binding sets (create / update /
 *  destroy, binding_set_status) with a set layout cache shared by content and
 *  extensible descriptor pools, descriptor types UNIFORM_BUFFER_DYNAMIC and
 *  COMBINED_IMAGE_SAMPLER, buffer usages UNIFORM and STORAGE, the transient
 *  uniform ring (config.transient_ring_*, reserve_transient,
 *  cmd_transient_alloc / cmd_transient_uniform), cmd_bind_binding_set with
 *  dynamic offsets, frame_info.transient_status, frame_stats.transient_*,
 *  memory_stats live kinds TEXTURE / SAMPLER / BINDING_SET and the descriptor
 *  counters; new statuses GRAPHICS_TEXTURE_EXCEPTION,
 *  GRAPHICS_TEXTURE_UNSUPPORTED_EXCEPTION, GRAPHICS_SAMPLER_EXCEPTION,
 *  GRAPHICS_BINDING_SET_EXCEPTION, GRAPHICS_BINDING_SET_INCOMPATIBLE_EXCEPTION,
 *  GRAPHICS_RESOURCE_UNREADY_EXCEPTION, TRANSIENT_RING_EXHAUSTED_EXCEPTION
 *  (additive: v12 sources compile unchanged; a draw now needs the non-empty
 *  sets of its pipeline layout bound), 14 = render targets and
 *  application-defined passes: texture usage ABYSSAL_TEXTURE_USAGE_RENDER_TARGET,
 *  depth formats for render targets, texture_desc.size_mode (render targets
 *  that follow the swapchain size), abyssal_engine_pass_desc with several
 *  colour targets (render target textures or the swapchain image), a typed
 *  depth target (abyssal_engine_depth_target) and every load / store
 *  operation, render targets sampled by later passes (layout transitions and
 *  barriers by the engine), pipeline attachments in abyssal_engine_format
 *  with depth_format, depth test, ABYSSAL_ENGINE_MAX_COLOR_ATTACHMENTS = 8
 *  (GPU limit checked); new statuses GRAPHICS_PASS_INCOMPATIBLE_EXCEPTION,
 *  GRAPHICS_PASS_TARGET_SAMPLED_EXCEPTION (additive: v13 sources compile
 *  unchanged, abyssal_engine_color_format / ABYSSAL_COLOR_FORMAT_SWAPCHAIN
 *  stay as deprecated aliases of abyssal_engine_format /
 *  ABYSSAL_FORMAT_SWAPCHAIN; ABYSSAL_COLOR_FORMAT_COUNT is gone), 15 = asset
 *  layer above the resource lifecycle (config.assets: host file source and
 *  cache limit; abyssal_engine_load_asset / retain_asset / release_asset,
 *  typed accessors asset_texture / asset_mesh / asset_audio / asset_bytes,
 *  get_asset_stats, unload_unused_assets, set_asset_cache_limit; asset types
 *  TEXTURE, MESH, SHADER, AUDIO, DATA; engine raw texture / mesh file headers;
 *  cached assets evicted first when the CONTROLLED policy refuses a
 *  creation); new status ASSET_UNSUPPORTED_EXCEPTION (additive: v14 sources
 *  compile unchanged). Review fixes, still 15 (additive): status
 *  GRAPHICS_SAMPLER_UNSUPPORTED_EXCEPTION (anisotropy without the device
 *  feature, was GRAPHICS_SAMPLER_EXCEPTION), settings.debug =
 *  ABYSSAL_ENGINE_DEBUG_SYNC. 16 = abyssal_engine_get_device_lost (sticky
 *  LOST state of the renderer) and the anomaly counters of the memory
 *  accounting in abyssal_engine_memory_stats (over_release_count / bytes,
 *  retire_underflow_count / bytes), and the size negotiation of every
 *  caller-owned struct the engine fills (Mission 0008): get_memory_stats,
 *  last_memory_failure, frame_begin, frame_end, frame, get_asset_stats,
 *  asset_mesh, asset_audio and list_gpus take the caller's sizeof of their
 *  output struct (uint32_t, after the pointer); a size that is neither
 *  >= sizeof(current struct) nor a published snapshot (none below v16) is
 *  INVALID_PARAMETER_EXCEPTION and nothing is written. NOT additive: v15
 *  sources must add that argument to those nine calls, and an object file
 *  built against an earlier header does not link (the _v16 link names
 *  below). Appending a field to a public struct is no
 *  longer "safe because appended at the end": a caller struct built against
 *  an older header is protected only by the size it passes
 *  (docs/engine-contract.md §8.20). Still 16, additive (Mission 0009): the
 *  audio mixer (engine/audio.h: audio_open / close / render / play / stop /
 *  stop_all / pause / resume / set_volume / set_pan / set_pitch /
 *  set_master_volume / voice_state / get_stats, play_desc_init), new types
 *  only; v16 sources and binaries are unchanged. */
#define ABYSSAL_ENGINE_API_VERSION 16

/**
 * Link names of the size-negotiated functions (API v16, Mission 0008). Their
 * signatures gained a size argument: an object file compiled against an
 * earlier header would call the same symbol without it, and the engine would
 * read a register left over by the caller as the size. Exporting them under a
 * new link name (name + _v16) turns such a stale object into a link error
 * (undefined reference) instead of a memory overwrite. Sources, function
 * pointers and C++ code use the documented names unchanged.
 */
#define abyssal_engine_get_memory_stats abyssal_engine_get_memory_stats_v16
/** Link name of abyssal_engine_last_memory_failure (see abyssal_engine_get_memory_stats). */
#define abyssal_engine_last_memory_failure abyssal_engine_last_memory_failure_v16
/** Link name of abyssal_engine_frame_begin (see abyssal_engine_get_memory_stats). */
#define abyssal_engine_frame_begin abyssal_engine_frame_begin_v16
/** Link name of abyssal_engine_frame_end (see abyssal_engine_get_memory_stats). */
#define abyssal_engine_frame_end abyssal_engine_frame_end_v16
/** Link name of abyssal_engine_frame (see abyssal_engine_get_memory_stats). */
#define abyssal_engine_frame abyssal_engine_frame_v16
/** Link name of abyssal_engine_get_asset_stats (see abyssal_engine_get_memory_stats). */
#define abyssal_engine_get_asset_stats abyssal_engine_get_asset_stats_v16
/** Link name of abyssal_engine_asset_mesh (see abyssal_engine_get_memory_stats). */
#define abyssal_engine_asset_mesh abyssal_engine_asset_mesh_v16
/** Link name of abyssal_engine_asset_audio (see abyssal_engine_get_memory_stats). */
#define abyssal_engine_asset_audio abyssal_engine_asset_audio_v16
/** Link name of abyssal_engine_list_gpus (see abyssal_engine_get_memory_stats). */
#define abyssal_engine_list_gpus abyssal_engine_list_gpus_v16

/* ------------------------------------------------------------------ */
/* Status                                                              */
/* ------------------------------------------------------------------ */

/**
 * Engine status = the engine return code enum. RETURN_SUCCESS (0) is success;
 * every other value is one of the X-macro exceptions (BASIC_, MANAGERS_,
 * LAYERS_, AUDIO_, GRAPHICS_, ENGINE_EXCEPTIONS).
 */
typedef AbyssalReturnCode abyssal_engine_status;

/** Static description of a status (abyssalReturnCodeToString), never NULL. */
const char* abyssal_engine_status_string(abyssal_engine_status status);

/* ------------------------------------------------------------------ */
/* Opaque types                                                        */
/* ------------------------------------------------------------------ */

typedef struct abyssal_engine abyssal_engine;

/** A frame whose swapchain image was acquired (abyssal_engine_frame_acquire):
 *  valid until abyssal_engine_frame_end. (Named apart from the function
 *  abyssal_engine_frame: C has one name space for types and functions.) */
typedef struct abyssal_engine_acquired_frame abyssal_engine_acquired_frame;

/** Command encoder of one pass (abyssal_engine_pass_begin): valid until
 *  abyssal_engine_pass_end. Its state (bound pipeline, first error) lives in
 *  the encoder, not in the engine. */
typedef struct abyssal_engine_cmd abyssal_engine_cmd;

/* ------------------------------------------------------------------ */
/* Configuration                                                       */
/* ------------------------------------------------------------------ */

/**
 * Runtime settings (former config_t, same fields, docs/engine-contract.md §3).
 * Filled by the host (PC runtime: INI file + command line, defaults < INI < CLI).
 * The engine copies the strings into its own memory at create time.
 */

/** settings.debug value that also enables the synchronization validation of
 *  VK_LAYER_KHRONOS_validation (VK_EXT_validation_features: hazards between
 *  commands and submissions, reported as "... hazard detected" messages), with
 *  its shader-access heuristic when the layer has VK_EXT_layer_settings (else
 *  buffers and images read by shaders through binding sets are not checked).
 *  Known layer limit: vertex data read through an index buffer is never
 *  checked. Much slower: tests and investigations only. A layer without
 *  VK_EXT_validation_features gives a warning and core validation only. */
#define ABYSSAL_ENGINE_DEBUG_SYNC 2

typedef struct abyssal_engine_settings
{
	char* version;                 /**< [app] version, display only. */
	int debug;                     /**< [app] debug: 0 off; 1 Vulkan validation layers + debug report;
	                                    ABYSSAL_ENGINE_DEBUG_SYNC (2) also the synchronization validation. */

	char* gpu;                     /**< [graphics] gpu name, used when !has_gpu_id. */
	int has_gpu_id;                /**< gpu_vendor_id/gpu_device_id are set. */
	uint32_t gpu_vendor_id;        /**< [graphics] gpu_id vendor. */
	uint32_t gpu_device_id;        /**< [graphics] gpu_id device. */
	int gpu_instance;              /**< [graphics] gpu_instance. */
	int gpu_calculation;           /**< [graphics] gpu_calculation (prefer GPU compute). */
	int available_gpu_calculation; /**< Kept from config_t (not computed yet). */
} abyssal_engine_settings;

#if defined(__cplusplus) && !defined(_INC_ABYSSAL_ENGINE_H_)
}
#endif

#endif /* ABYSSAL_ENGINE_API_CORE_H */
