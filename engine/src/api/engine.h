/**
 * @file    engine.h
 * @brief   Public contract of libabyssal_engine (the only engine API).
 *
 * @details Installed as <prefix>/include/abyssal_engine/engine.h together with
 *          core/return_codes.h and the core X-macro exception tables.
 *          Consumers compile with `pkg-config --cflags abyssal_engine` and
 *          write `#include <abyssal_engine/engine.h>`.
 *
 *          The engine is a passive library: no window, no main loop, no
 *          thread, no clock, no platform dependency (no window toolkit, no NDK)
 *          and no game: the application owns its simulation and draws through
 *          its own pipelines. Two ways to drive a frame, ONE implementation:
 *            - application-driven (the base): the application calls the frame
 *              primitives frame_begin -> (its fixed steps) -> frame_acquire ->
 *              pass_begin / cmd_* / pass_end -> frame_end itself;
 *            - engine-driven: the platform loop calls abyssal_engine_frame()
 *              once per displayed frame, which is written with those public
 *              primitives only and calls the callbacks of config.app
 *              (update once per fixed step, render when the frame is not
 *              skipped).
 *          The engine keeps the deterministic fixed-timestep scheduler (number
 *          of steps, interpolation factor, input batching), the surface
 *          lifecycle and the presentation; the host never presents after it.
 *
 *          Status vocabulary = AbyssalReturnCode (core/return_codes.h and the
 *          *_exceptions.h X-macro tables).
 *
 *          Threading contract: the ENGINE THREAD is the thread that calls
 *          abyssal_engine_create. Every function of an instance runs on it,
 *          the app callbacks included (they are called from inside the call
 *          that triggers them). No function locks. Each function below is
 *          tagged [engine thread] (any engine state allowed by its
 *          documentation), [engine thread, outside a pass] (creation
 *          functions) or [in a pass] (cmd_*); destruction functions are
 *          [engine thread, any state] (deferred destruction). With
 *          settings.debug and host.thread_id set, every entry point compares
 *          the calling thread with the engine thread and refuses a call from
 *          another one with ENGINE_THREAD_EXCEPTION (no check otherwise: zero
 *          cost). The steady-state frame path does not allocate.
 *
 *          Memory: every host byte of the engine state (central state, copies
 *          of descriptions, pools of run-time objects) is obtained from the
 *          host allocator of abyssal_engine_config.allocator (default: the C
 *          library, aligned). Allocations happen only on the creation path
 *          (create, create_*, update_buffer of a STATIC buffer, surface
 *          events), never per frame; destroy_* never allocates. GPU memory
 *          (buffers, staging) comes from the engine's own GPU allocator: few
 *          large device allocations sub-allocated per resource; none per frame
 *          in steady state. Every byte is counted per use (HOST, GPU, STAGING,
 *          AUDIO) by the memory policy of config.memory: FREE (default: counted,
 *          never refused) or CONTROLLED (budgets per category and in total,
 *          explicit refusals with MEMORY_BUDGET_EXCEEDED_EXCEPTION and a
 *          refusal detail, reclaimer callbacks, forced infrastructure
 *          allocations counted and reported); see "Memory policy" below.
 *
 *          GPU lifetime: a destroyed object is released (Vulkan objects, copy,
 *          slot) only once the GPU finished every frame that may use it
 *          (deferred destruction by frame serial, at most
 *          retire_per_frame = 64 per frame_begin, the rest later, never
 *          dropped). A full device wait happens ONLY for a swapchain
 *          recreation (resize, out of date / suboptimal), a surface loss
 *          and abyssal_engine_destroy.
 *
 * @par Français
 *          Contrat public de libabyssal_engine : bibliothèque passive, sans
 *          jeu. Mode piloté par l'application (primitives de frame) et mode
 *          piloté par l'engine (abyssal_engine_frame + callbacks), le second
 *          écrit uniquement avec les primitives publiques du premier.
 *          L'engine garde l'ordonnanceur à pas fixe, la surface et la
 *          présentation ; un seul thread engine (vérifié en debug).
 *
 * @note    Abyssal Engine
 */

#ifndef _INC_ABYSSAL_ENGINE_H_
#define _INC_ABYSSAL_ENGINE_H_

#include <stddef.h>
#include <stdint.h>

#include "core/return_codes.h"

#ifdef __cplusplus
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
 *  ABYSSAL_ENGINE_DEBUG_SYNC. */
#define ABYSSAL_ENGINE_API_VERSION 15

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

/* ------------------------------------------------------------------ */
/* Shaders (supplied by the application)                               */
/* ------------------------------------------------------------------ */

/** First word of every SPIR-V module. */
#define ABYSSAL_SPIRV_MAGIC 0x07230203u

/** Smallest valid SPIR-V module: the 5-word header. */
#define ABYSSAL_SPIRV_MIN_SIZE 20u

/**
 * Pipeline stage of a shader. Every stage of the Vulkan graphics and compute
 * pipelines is declared so that descriptions do not change when a stage
 * becomes supported. Supported today: VERTEX and FRAGMENT (the graphics
 * pipeline). COMPUTE, GEOMETRY, TESSELLATION_CONTROL and
 * TESSELLATION_EVALUATION are rejected with
 * GRAPHICS_SHADER_STAGE_UNSUPPORTED_EXCEPTION (no compute pipeline yet; the
 * geometry/tessellation device features are not enabled).
 */
typedef enum abyssal_engine_shader_stage
{
	ABYSSAL_SHADER_STAGE_VERTEX = 0,
	ABYSSAL_SHADER_STAGE_FRAGMENT,
	ABYSSAL_SHADER_STAGE_COMPUTE,
	ABYSSAL_SHADER_STAGE_GEOMETRY,
	ABYSSAL_SHADER_STAGE_TESSELLATION_CONTROL,
	ABYSSAL_SHADER_STAGE_TESSELLATION_EVALUATION,
	ABYSSAL_SHADER_STAGE_COUNT                    /**< Number of stages, not a stage. */
} abyssal_engine_shader_stage;

/** Most shaders in one config: one per stage (a stage may appear only once). */
#define ABYSSAL_ENGINE_MAX_SHADERS ((uint32_t)ABYSSAL_SHADER_STAGE_COUNT)

/** Size limit of a shader entry point name, terminating NUL included. */
#define ABYSSAL_SHADER_ENTRY_POINT_MAX 64u

/**
 * One shader supplied by the application: stage, SPIR-V module in memory
 * (already compiled: the engine has no GLSL compiler and does no file IO) and
 * entry point. The host loads the bytes (PC: platform helper; Android:
 * AAssetManager). The engine COPIES the description, the words and the entry
 * point string into its own memory with the pipeline description, so the
 * host may free all of them as soon as the call returns.
 *
 * Valid description:
 *   - stage < ABYSSAL_SHADER_STAGE_COUNT and supported (see above);
 *   - code != NULL, size_bytes >= ABYSSAL_SPIRV_MIN_SIZE, size_bytes % 4 == 0,
 *     code[0] == ABYSSAL_SPIRV_MAGIC (host byte order);
 *   - entry_point != NULL, not empty, shorter than ABYSSAL_SHADER_ENTRY_POINT_MAX,
 *     and declared by an OpEntryPoint of the module for the execution model of
 *     the stage (no default name; checked at create because a wrong name is
 *     invalid usage the driver may not survive).
 */
typedef struct abyssal_engine_shader_desc
{
	abyssal_engine_shader_stage stage;  /**< Pipeline stage of the module. */
	const uint32_t* code;               /**< SPIR-V words (4-byte aligned). */
	size_t size_bytes;                  /**< Size of code in bytes. */
	const char* entry_point;            /**< Entry point name, e.g. "main". */
} abyssal_engine_shader_desc;

/*
 * Shader set of a graphics pipeline (abyssal_engine_graphics_pipeline_desc.shaders,
 * .shader_count). The application owns the shader CODE; the engine owns the
 * Vulkan objects (VkShaderModule, layout, render pass, pipeline object, rebuilt
 * on device/swapchain recreation). Order of the array is free: at most
 * ABYSSAL_ENGINE_MAX_SHADERS valid descriptions, each stage at most once, and a
 * VERTEX plus a FRAGMENT shader (the graphics pipeline needs both).
 *
 * INTERFACE CONTRACT of a pipeline the application draws (the engine records
 * only the commands the application gives, see "Command encoder" below):
 *   - entry points: those given in the descriptions;
 *   - pipeline layout: the one described in its layout (see "Pipeline
 *     layout" below); push-constant VALUES come only from
 *     abyssal_engine_cmd_push_constants (the engine pushes nothing itself);
 *   - vertex input: the one described in its vertex_input (see "Vertex
 *     input" below). Its vertex buffers are bound with
 *     abyssal_engine_cmd_bind_vertex_buffers (API v11); a draw that reads an
 *     unbound binding or past the end of a bound buffer is refused
 *     (GRAPHICS_VERTEX_BINDING_EXCEPTION). A pipeline WITHOUT attribute needs
 *     no buffer (positions from gl_VertexIndex / gl_InstanceIndex);
 *   - descriptor sets: binding sets (abyssal_engine_create_binding_set, API
 *     v13) bound with abyssal_engine_cmd_bind_binding_set; a draw needs every
 *     non-empty set of the layout bound;
 *   - one colour attachment (location 0) in the swapchain format, no
 *     depth/stencil attachment, 1 sample;
 *   - topology, rasterization, depth test, blending and multisampling: the
 *     states described in its state (see "Pipeline states" below);
 *   - dynamic viewport and scissor: set to the whole target by
 *     abyssal_engine_pass_begin, changed with abyssal_engine_cmd_set_viewport /
 *     abyssal_engine_cmd_set_scissor.
 */

/* ------------------------------------------------------------------ */
/* Pipeline layout (described by the application)                      */
/* ------------------------------------------------------------------ */

/** Bit of a shader stage in a stage mask (push constant ranges, bindings). */
#define ABYSSAL_SHADER_STAGE_BIT(stage) (1u << (uint32_t)(stage))

/** Push constant bytes a layout may use: offset + size <= this (128 = the
 *  maxPushConstantsSize every Vulkan device supports). */
#define ABYSSAL_ENGINE_MAX_PUSH_CONSTANT_BYTES 128u

/** Most push constant ranges in a layout: one per stage (a stage may appear
 *  in one range only). */
#define ABYSSAL_ENGINE_MAX_PUSH_CONSTANT_RANGES ABYSSAL_ENGINE_MAX_SHADERS

/** Most descriptor set layouts in a layout (4 = the maxBoundDescriptorSets
 *  every Vulkan device supports). Set n of the shaders = set_layouts[n]. */
#define ABYSSAL_ENGINE_MAX_DESCRIPTOR_SETS 4u

/** Binding numbers of a set are < this, hence at most this many bindings per set. */
#define ABYSSAL_ENGINE_MAX_SET_BINDINGS 16u

/** Resource type of a descriptor binding. */
typedef enum abyssal_engine_descriptor_type
{
	ABYSSAL_DESCRIPTOR_UNIFORM_BUFFER = 0,  /**< GLSL `uniform Block { ... }`. */
	ABYSSAL_DESCRIPTOR_STORAGE_BUFFER,      /**< GLSL `buffer Block { ... }`. */
	ABYSSAL_DESCRIPTOR_SAMPLED_IMAGE,       /**< GLSL `texture2D` (separate image). */
	ABYSSAL_DESCRIPTOR_SAMPLER,             /**< GLSL `sampler` (separate sampler). */
	ABYSSAL_DESCRIPTOR_STORAGE_IMAGE,       /**< GLSL `image2D` (declared: no binding set can name one yet). */
	ABYSSAL_DESCRIPTOR_UNIFORM_BUFFER_DYNAMIC,  /**< GLSL `uniform Block { ... }` read at a dynamic offset given by
	                                               abyssal_engine_cmd_bind_binding_set (transient ring, DYNAMIC
	                                               buffers) (API v13). */
	ABYSSAL_DESCRIPTOR_COMBINED_IMAGE_SAMPLER, /**< GLSL `sampler2D` (texture + sampler in one descriptor) (API v13). */
	ABYSSAL_DESCRIPTOR_TYPE_COUNT           /**< Number of types, not a type. */
} abyssal_engine_descriptor_type;

/** Push constant bytes [offset, offset + size) visible to the stages of stage_flags. */
typedef struct abyssal_engine_push_constant_range
{
	uint32_t stage_flags;  /**< ABYSSAL_SHADER_STAGE_BIT(...) mask, not 0. */
	uint32_t offset;       /**< Multiple of 4. */
	uint32_t size;         /**< Multiple of 4, > 0, offset + size <= ABYSSAL_ENGINE_MAX_PUSH_CONSTANT_BYTES. */
} abyssal_engine_push_constant_range;

/** One binding of a descriptor set layout (GLSL `layout(set = s, binding = b)`). */
typedef struct abyssal_engine_descriptor_binding
{
	uint32_t binding;                     /**< < ABYSSAL_ENGINE_MAX_SET_BINDINGS, unique in its set. */
	abyssal_engine_descriptor_type type;  /**< Resource type. */
	uint32_t count;                       /**< Array size in the shader, >= 1. */
	uint32_t stage_flags;                 /**< ABYSSAL_SHADER_STAGE_BIT(...) mask of the stages that use it, not 0. */
} abyssal_engine_descriptor_binding;

/** Layout of one descriptor set: binding_count bindings in any order (0 = empty set). */
typedef struct abyssal_engine_descriptor_set_layout_desc
{
	const abyssal_engine_descriptor_binding* bindings;
	uint32_t binding_count;
} abyssal_engine_descriptor_set_layout_desc;

/**
 * Pipeline layout of the graphics pipeline: what the shaders read outside
 * their vertex input. The application describes it in the pipeline
 * description; the engine validates and COPIES it (arrays included) with that
 * description and translates it to Vulkan (VkDescriptorSetLayout per set +
 * VkPipelineLayout, one per pipeline) when the pipeline is built. All zero =
 * empty layout: no push constant, no set.
 *
 * Valid layout (GRAPHICS_PIPELINE_LAYOUT_EXCEPTION otherwise):
 *   - arrays not NULL when their count is > 0;
 *   - push_constant_range_count <= ABYSSAL_ENGINE_MAX_PUSH_CONSTANT_RANGES;
 *     each range: stage_flags != 0 and only stage bits, offset and size
 *     multiples of 4, size > 0, offset + size <= ABYSSAL_ENGINE_MAX_PUSH_CONSTANT_BYTES;
 *     no stage in two ranges (byte ranges of different stages may overlap);
 *   - set_layout_count <= ABYSSAL_ENGINE_MAX_DESCRIPTOR_SETS;
 *     each set: binding_count <= ABYSSAL_ENGINE_MAX_SET_BINDINGS; each
 *     binding: binding < ABYSSAL_ENGINE_MAX_SET_BINDINGS and unique in the
 *     set, type < ABYSSAL_DESCRIPTOR_TYPE_COUNT, count >= 1, stage_flags != 0
 *     and only stage bits.
 * A stage bit of a declared but unsupported stage (COMPUTE, GEOMETRY,
 * TESSELLATION_*) gives GRAPHICS_SHADER_STAGE_UNSUPPORTED_EXCEPTION.
 * Descriptor counts above the limits of the picked GPU (descriptors per stage
 * and type, resources per stage, descriptors per layout and type) fail the
 * build of the pipeline with GRAPHICS_PIPELINE_LAYOUT_LIMIT_EXCEPTION.
 */
typedef struct abyssal_engine_pipeline_layout_desc
{
	const abyssal_engine_push_constant_range* push_constant_ranges;
	uint32_t push_constant_range_count;
	const abyssal_engine_descriptor_set_layout_desc* set_layouts;
	uint32_t set_layout_count;
} abyssal_engine_pipeline_layout_desc;

/* ------------------------------------------------------------------ */
/* Vertex input (described by the application)                         */
/* ------------------------------------------------------------------ */

/** Binding indices are < this, hence at most this many vertex buffer
 *  bindings (16 = the maxVertexInputBindings every Vulkan device supports). */
#define ABYSSAL_ENGINE_MAX_VERTEX_BINDINGS 16u

/** Attribute locations are < this, hence at most this many vertex attributes
 *  (16 = the maxVertexInputAttributes every Vulkan device supports). */
#define ABYSSAL_ENGINE_MAX_VERTEX_ATTRIBUTES 16u

/**
 * Format of one vertex attribute in its vertex buffer (GLSL input type in
 * parentheses). Every format below is one Vulkan requires for vertex buffers
 * on every device, so no device query is needed.
 */
typedef enum abyssal_engine_vertex_format
{
	ABYSSAL_VERTEX_FORMAT_FLOAT32 = 0,   /**< 1 x 32-bit float, 4 bytes (float). */
	ABYSSAL_VERTEX_FORMAT_FLOAT32X2,     /**< 2 x 32-bit float, 8 bytes (vec2). */
	ABYSSAL_VERTEX_FORMAT_FLOAT32X3,     /**< 3 x 32-bit float, 12 bytes (vec3). */
	ABYSSAL_VERTEX_FORMAT_FLOAT32X4,     /**< 4 x 32-bit float, 16 bytes (vec4). */
	ABYSSAL_VERTEX_FORMAT_UINT32,        /**< 1 x 32-bit unsigned int, 4 bytes (uint). */
	ABYSSAL_VERTEX_FORMAT_UINT32X2,      /**< 2 x 32-bit unsigned int, 8 bytes (uvec2). */
	ABYSSAL_VERTEX_FORMAT_UINT32X3,      /**< 3 x 32-bit unsigned int, 12 bytes (uvec3). */
	ABYSSAL_VERTEX_FORMAT_UINT32X4,      /**< 4 x 32-bit unsigned int, 16 bytes (uvec4). */
	ABYSSAL_VERTEX_FORMAT_SINT32,        /**< 1 x 32-bit signed int, 4 bytes (int). */
	ABYSSAL_VERTEX_FORMAT_SINT32X2,      /**< 2 x 32-bit signed int, 8 bytes (ivec2). */
	ABYSSAL_VERTEX_FORMAT_SINT32X3,      /**< 3 x 32-bit signed int, 12 bytes (ivec3). */
	ABYSSAL_VERTEX_FORMAT_SINT32X4,      /**< 4 x 32-bit signed int, 16 bytes (ivec4). */
	ABYSSAL_VERTEX_FORMAT_UNORM8X4,      /**< 4 x 8-bit unsigned normalized to [0, 1], 4 bytes (vec4), e.g. an RGBA colour. */
	ABYSSAL_VERTEX_FORMAT_COUNT          /**< Number of formats, not a format. */
} abyssal_engine_vertex_format;

/** How often a vertex buffer binding advances to its next element. */
typedef enum abyssal_engine_vertex_input_rate
{
	ABYSSAL_VERTEX_INPUT_RATE_VERTEX = 0,  /**< One element per vertex. */
	ABYSSAL_VERTEX_INPUT_RATE_INSTANCE,    /**< One element per instance. */
	ABYSSAL_VERTEX_INPUT_RATE_COUNT        /**< Number of rates, not a rate. */
} abyssal_engine_vertex_input_rate;

/** One vertex buffer binding: elements of stride bytes read at input_rate. */
typedef struct abyssal_engine_vertex_binding_desc
{
	uint32_t binding;                             /**< < ABYSSAL_ENGINE_MAX_VERTEX_BINDINGS, unique. */
	uint32_t stride;                              /**< Bytes between two consecutive elements. */
	abyssal_engine_vertex_input_rate input_rate;  /**< Per vertex or per instance. */
} abyssal_engine_vertex_binding_desc;

/** One vertex attribute (GLSL `layout(location = l) in ...`) read from a binding. */
typedef struct abyssal_engine_vertex_attribute_desc
{
	uint32_t location;                    /**< < ABYSSAL_ENGINE_MAX_VERTEX_ATTRIBUTES, unique. */
	uint32_t binding;                     /**< A binding of the same vertex input. */
	abyssal_engine_vertex_format format;  /**< Format of the attribute in the buffer. */
	uint32_t offset;                      /**< Byte offset inside an element of the binding. */
} abyssal_engine_vertex_attribute_desc;

/**
 * Vertex input of the graphics pipeline: how the vertex shader inputs are
 * read from vertex buffers. The application describes its own vertex layout
 * (positions, normals, UVs, colours, per-instance data...); the engine knows
 * no vertex structure. The engine validates and COPIES it (arrays included)
 * with the pipeline description and translates it to Vulkan
 * (VkPipelineVertexInputStateCreateInfo) when the pipeline is built.
 * All zero = empty vertex input: no binding, no attribute, the
 * vertex shader uses gl_VertexIndex / gl_InstanceIndex only.
 *
 * Valid vertex input (GRAPHICS_VERTEX_INPUT_EXCEPTION otherwise):
 *   - arrays not NULL when their count is > 0;
 *   - binding_count <= ABYSSAL_ENGINE_MAX_VERTEX_BINDINGS; each binding:
 *     binding < ABYSSAL_ENGINE_MAX_VERTEX_BINDINGS and unique,
 *     input_rate < ABYSSAL_VERTEX_INPUT_RATE_COUNT;
 *   - attribute_count <= ABYSSAL_ENGINE_MAX_VERTEX_ATTRIBUTES; each attribute:
 *     location < ABYSSAL_ENGINE_MAX_VERTEX_ATTRIBUTES and unique,
 *     format < ABYSSAL_VERTEX_FORMAT_COUNT, binding = the binding number of
 *     one of bindings (so attributes without bindings are rejected),
 *     offset + size of the format <= stride of that binding.
 * A binding no attribute reads is allowed. Strides above the
 * maxVertexInputBindingStride or offsets above the maxVertexInputAttributeOffset
 * of the picked GPU (and, on a non-conformant driver, bindings or locations
 * above its maxVertexInputBindings / maxVertexInputAttributes) fail the build
 * of the pipeline with GRAPHICS_VERTEX_INPUT_LIMIT_EXCEPTION.
 * Matching the vertex shader inputs (locations, GLSL types) is the
 * application's responsibility: the engine does not read the SPIR-V
 * interface (the Vulkan validation layer reports mismatches with --debug).
 */
typedef struct abyssal_engine_vertex_input_desc
{
	const abyssal_engine_vertex_binding_desc* bindings;
	uint32_t binding_count;
	const abyssal_engine_vertex_attribute_desc* attributes;
	uint32_t attribute_count;
} abyssal_engine_vertex_input_desc;

/* ------------------------------------------------------------------ */
/* Pipeline states (described by the application)                      */
/* ------------------------------------------------------------------ */

/*
 * Fixed-function states of the graphics pipeline. Every enum below has its
 * DEFAULT as value 0, so an all-zero abyssal_engine_pipeline_state_desc
 * (config_init) reproduces the pipeline of API v6: triangle list, fill,
 * back-face culling, front face clockwise, rasterization on, no depth test,
 * no blending with every colour channel written, 1 sample. Viewport and
 * scissor are not described: they stay dynamic, one each, set to the whole
 * target by abyssal_engine_pass_begin (abyssal_engine_cmd_set_viewport /
 * abyssal_engine_cmd_set_scissor change them).
 */

/** How the vertices of a draw are assembled into primitives. */
typedef enum abyssal_engine_primitive_topology
{
	ABYSSAL_PRIMITIVE_TOPOLOGY_TRIANGLE_LIST = 0,  /**< Default: every 3 vertices one triangle. */
	ABYSSAL_PRIMITIVE_TOPOLOGY_TRIANGLE_STRIP,     /**< Each vertex after the 2nd adds a triangle. */
	ABYSSAL_PRIMITIVE_TOPOLOGY_LINE_LIST,          /**< Every 2 vertices one line. */
	ABYSSAL_PRIMITIVE_TOPOLOGY_LINE_STRIP,         /**< Each vertex after the 1st adds a line. */
	ABYSSAL_PRIMITIVE_TOPOLOGY_POINT_LIST,         /**< One point per vertex (the vertex shader must write gl_PointSize). */
	ABYSSAL_PRIMITIVE_TOPOLOGY_COUNT               /**< Number of topologies, not a topology. */
} abyssal_engine_primitive_topology;

/** How polygons are rasterized. LINE and POINT are declared but rejected
 *  (GRAPHICS_PIPELINE_STATE_UNSUPPORTED_EXCEPTION): they need the
 *  fillModeNonSolid device feature, which the engine does not enable. */
typedef enum abyssal_engine_polygon_mode
{
	ABYSSAL_POLYGON_MODE_FILL = 0,  /**< Default: filled polygons. */
	ABYSSAL_POLYGON_MODE_LINE,      /**< Edges only (declared, not supported yet). */
	ABYSSAL_POLYGON_MODE_POINT,     /**< Vertices only (declared, not supported yet). */
	ABYSSAL_POLYGON_MODE_COUNT      /**< Number of modes, not a mode. */
} abyssal_engine_polygon_mode;

/** Which triangles are discarded by facing. Value 0 is BACK (the default). */
typedef enum abyssal_engine_cull_mode
{
	ABYSSAL_CULL_MODE_BACK = 0,        /**< Default: back-facing triangles are discarded. */
	ABYSSAL_CULL_MODE_NONE,            /**< No culling. */
	ABYSSAL_CULL_MODE_FRONT,           /**< Front-facing triangles are discarded. */
	ABYSSAL_CULL_MODE_FRONT_AND_BACK,  /**< Every triangle is discarded (lines and points are kept). */
	ABYSSAL_CULL_MODE_COUNT            /**< Number of modes, not a mode. */
} abyssal_engine_cull_mode;

/** Winding of a front-facing triangle in Vulkan framebuffer space (Y down). */
typedef enum abyssal_engine_front_face
{
	ABYSSAL_FRONT_FACE_CLOCKWISE = 0,      /**< Default. */
	ABYSSAL_FRONT_FACE_COUNTER_CLOCKWISE,
	ABYSSAL_FRONT_FACE_COUNT               /**< Number of windings, not a winding. */
} abyssal_engine_front_face;

/** Rasterization state. Line width is 1 (wide lines are a device feature
 *  the engine does not enable); no depth clamp, no depth bias (meaningful
 *  only with a depth attachment, which the renderer does not have yet). */
typedef struct abyssal_engine_rasterization_state
{
	abyssal_engine_polygon_mode polygon_mode;  /**< Default FILL. */
	abyssal_engine_cull_mode cull_mode;        /**< Default BACK. */
	abyssal_engine_front_face front_face;      /**< Default CLOCKWISE. */
	uint32_t rasterizer_discard;               /**< 0 (default) = rasterize; 1 = primitives discarded before rasterization:
	                                                declared but rejected (such a pipeline has no fragment stage,
	                                                while the shader set requires a FRAGMENT shader). */
} abyssal_engine_rasterization_state;

/** Comparison of a depth test. Value 0 is LESS (the usual depth test). */
typedef enum abyssal_engine_compare_op
{
	ABYSSAL_COMPARE_OP_LESS = 0,          /**< Default. */
	ABYSSAL_COMPARE_OP_LESS_OR_EQUAL,
	ABYSSAL_COMPARE_OP_EQUAL,
	ABYSSAL_COMPARE_OP_GREATER,
	ABYSSAL_COMPARE_OP_GREATER_OR_EQUAL,
	ABYSSAL_COMPARE_OP_NOT_EQUAL,
	ABYSSAL_COMPARE_OP_ALWAYS,
	ABYSSAL_COMPARE_OP_NEVER,
	ABYSSAL_COMPARE_OP_COUNT              /**< Number of operations, not an operation. */
} abyssal_engine_compare_op;

/** Depth test state (API v14). test_enable = 1 needs a pipeline depth
 *  attachment (abyssal_engine_pipeline_attachments_desc.depth_format), else
 *  GRAPHICS_PIPELINE_STATE_EXCEPTION. No stencil state yet (the stencil
 *  aspect of D24_UNORM_S8_UINT is cleared by a pass and otherwise unused). */
typedef struct abyssal_engine_depth_state
{
	uint32_t test_enable;                  /**< 0 (default) or 1; 1 needs a depth attachment in the pipeline. */
	uint32_t write_enable;                 /**< 0 (default) or 1; 1 needs test_enable = 1. */
	abyssal_engine_compare_op compare_op;  /**< Used when test_enable = 1; default LESS. */
} abyssal_engine_depth_state;

/** Factor of a blend equation term. No constant-colour factors (no blend
 *  constants) and no dual-source factors (device feature not enabled). */
typedef enum abyssal_engine_blend_factor
{
	ABYSSAL_BLEND_FACTOR_ZERO = 0,
	ABYSSAL_BLEND_FACTOR_ONE,
	ABYSSAL_BLEND_FACTOR_SRC_COLOR,
	ABYSSAL_BLEND_FACTOR_ONE_MINUS_SRC_COLOR,
	ABYSSAL_BLEND_FACTOR_DST_COLOR,
	ABYSSAL_BLEND_FACTOR_ONE_MINUS_DST_COLOR,
	ABYSSAL_BLEND_FACTOR_SRC_ALPHA,
	ABYSSAL_BLEND_FACTOR_ONE_MINUS_SRC_ALPHA,
	ABYSSAL_BLEND_FACTOR_DST_ALPHA,
	ABYSSAL_BLEND_FACTOR_ONE_MINUS_DST_ALPHA,
	ABYSSAL_BLEND_FACTOR_SRC_ALPHA_SATURATE,
	ABYSSAL_BLEND_FACTOR_COUNT                 /**< Number of factors, not a factor. */
} abyssal_engine_blend_factor;

/** Operation combining the two blend terms. */
typedef enum abyssal_engine_blend_op
{
	ABYSSAL_BLEND_OP_ADD = 0,           /**< src * src_factor + dst * dst_factor. */
	ABYSSAL_BLEND_OP_SUBTRACT,          /**< src * src_factor - dst * dst_factor. */
	ABYSSAL_BLEND_OP_REVERSE_SUBTRACT,  /**< dst * dst_factor - src * src_factor. */
	ABYSSAL_BLEND_OP_MIN,               /**< min(src, dst), factors ignored. */
	ABYSSAL_BLEND_OP_MAX,               /**< max(src, dst), factors ignored. */
	ABYSSAL_BLEND_OP_COUNT              /**< Number of operations, not an operation. */
} abyssal_engine_blend_op;

/** Colour channels written to a colour attachment (color_write_mask bits). */
#define ABYSSAL_COLOR_WRITE_R   0x1u
#define ABYSSAL_COLOR_WRITE_G   0x2u
#define ABYSSAL_COLOR_WRITE_B   0x4u
#define ABYSSAL_COLOR_WRITE_A   0x8u
#define ABYSSAL_COLOR_WRITE_ALL 0xFu

/**
 * Blending and write mask of ONE colour attachment. Given explicitly, every
 * field counts (no default inside an explicit state: color_write_mask 0
 * writes nothing); the default state (no blending, ABYSSAL_COLOR_WRITE_ALL)
 * is what an empty color_blend_attachments array gives. The factors and
 * operations are used only when blend_enable = 1. Typical alpha blending:
 * colour SRC_ALPHA / ONE_MINUS_SRC_ALPHA / ADD, alpha ONE / ZERO / ADD.
 */
typedef struct abyssal_engine_color_blend_attachment_state
{
	uint32_t blend_enable;                         /**< 0 = colour written as output by the fragment shader; 1 = blended. */
	abyssal_engine_blend_factor src_color_factor;
	abyssal_engine_blend_factor dst_color_factor;
	abyssal_engine_blend_op color_op;
	abyssal_engine_blend_factor src_alpha_factor;
	abyssal_engine_blend_factor dst_alpha_factor;
	abyssal_engine_blend_op alpha_op;
	uint32_t color_write_mask;                     /**< ABYSSAL_COLOR_WRITE_* bits (0 = no channel written). */
} abyssal_engine_color_blend_attachment_state;

/** Multisampling. The renderer draws into the 1-sample swapchain image:
 *  sample counts 2, 4, 8, 16, 32 and 64 are declared but rejected
 *  (GRAPHICS_PIPELINE_STATE_UNSUPPORTED_EXCEPTION) until multisampled
 *  colour attachments exist. */
typedef struct abyssal_engine_multisample_state
{
	uint32_t sample_count;  /**< 0 (default) or 1 = one sample per pixel. */
} abyssal_engine_multisample_state;

/**
 * Fixed-function states of a graphics pipeline. The engine validates and
 * COPIES them (blend array included) with the pipeline description and
 * translates them to Vulkan when the pipeline is built. All zero = the
 * defaults listed above.
 *
 * Valid states (GRAPHICS_PIPELINE_STATE_EXCEPTION otherwise), checked in
 * this order: topology < ABYSSAL_PRIMITIVE_TOPOLOGY_COUNT; polygon_mode,
 * cull_mode, front_face below their COUNT, rasterizer_discard 0 or 1;
 * depth test_enable and write_enable 0 or 1, write_enable only with
 * test_enable, compare_op < ABYSSAL_COMPARE_OP_COUNT; color_blend_attachments
 * not NULL when its count is > 0, count 0 (default state for every colour
 * attachment) or the number of colour attachments of the pipeline,
 * each state with blend_enable 0 or 1, factors and operations below their
 * COUNT, color_write_mask without bits above ABYSSAL_COLOR_WRITE_ALL;
 * multisample sample_count 0, 1, 2, 4, 8, 16, 32 or 64.
 * depth test_enable = 1 only when the pipeline has a depth attachment.
 * Declared but not supported yet (GRAPHICS_PIPELINE_STATE_UNSUPPORTED_EXCEPTION,
 * reported where the rule is met in the order above): polygon_mode LINE or
 * POINT, rasterizer_discard = 1, sample_count above 1 (render targets have
 * one sample).
 */
typedef struct abyssal_engine_pipeline_state_desc
{
	abyssal_engine_primitive_topology topology;      /**< Default TRIANGLE_LIST. */
	abyssal_engine_rasterization_state rasterization;
	abyssal_engine_depth_state depth;
	const abyssal_engine_color_blend_attachment_state* color_blend_attachments; /**< One per colour attachment, or NULL. */
	uint32_t color_blend_attachment_count;           /**< 0 = default state (no blending, all channels) for every colour attachment. */
	abyssal_engine_multisample_state multisample;
} abyssal_engine_pipeline_state_desc;

/* ------------------------------------------------------------------ */
/* Graphics pipelines (described by the application)                   */
/* ------------------------------------------------------------------ */

/**
 * Pixel format of a texture and of a pipeline attachment. Value 0 is the
 * presentation format chosen by the engine (ABYSSAL_FORMAT_SWAPCHAIN):
 * attachments only, never a texture format. Texel bytes in parentheses. The
 * depth formats are render target formats only (usage RENDER_TARGET without
 * SAMPLED). Every format is checked against the picked GPU when the texture
 * is created on the device (sampled image feature, colour / depth attachment
 * feature for render targets, linear filtering and blit features for
 * generated mips). Depth: D16_UNORM is a depth attachment on every Vulkan
 * GPU; D24_UNORM_S8_UINT is missing on some GPUs. Since API v14 this enum
 * also types the pipeline attachments.
 */
typedef enum abyssal_engine_format
{
	ABYSSAL_FORMAT_SWAPCHAIN = 0,       /**< Presentation format (attachments only). */
	ABYSSAL_FORMAT_RGBA8_UNORM,         /**< 4 x 8-bit normalized (4). */
	ABYSSAL_FORMAT_RGBA8_SRGB,          /**< 4 x 8-bit sRGB colour + linear alpha (4). */
	ABYSSAL_FORMAT_RGBA16_FLOAT,        /**< 4 x 16-bit float (8). */
	ABYSSAL_FORMAT_R32_FLOAT,           /**< 1 x 32-bit float (4). */
	ABYSSAL_FORMAT_D32_FLOAT,           /**< Depth 32-bit float (render targets only). */
	ABYSSAL_FORMAT_D24_UNORM_S8_UINT,   /**< Depth 24 + stencil 8 (render targets only). */
	ABYSSAL_FORMAT_D16_UNORM,           /**< Depth 16-bit (render targets only). */
	ABYSSAL_FORMAT_R8_UNORM,            /**< 1 x 8-bit normalized (1). */
	ABYSSAL_FORMAT_RG8_UNORM,           /**< 2 x 8-bit normalized (2). */
	ABYSSAL_FORMAT_BGRA8_UNORM,         /**< 4 x 8-bit normalized, blue first (4). */
	ABYSSAL_FORMAT_BGRA8_SRGB,          /**< 4 x 8-bit sRGB, blue first (4). */
	ABYSSAL_FORMAT_RGBA32_FLOAT,        /**< 4 x 32-bit float (16). */
	ABYSSAL_FORMAT_COUNT                /**< Number of formats, not a format. */
} abyssal_engine_format;

/** Most colour attachments a pipeline or a pass may declare (structural
 *  limit of the descriptions). The GPU limit maxColorAttachments (at least 4
 *  on every Vulkan device) is checked apart: a pass above it is refused
 *  (GRAPHICS_PASS_EXCEPTION), a pipeline above it fails its build
 *  (GRAPHICS_PIPELINE_ATTACHMENT_EXCEPTION). */
#define ABYSSAL_ENGINE_MAX_COLOR_ATTACHMENTS 8u

/** abyssal_engine_pipeline_attachments_desc.depth_format and
 *  abyssal_engine_texture_desc formats: value 0 in a DEPTH field means "no
 *  depth attachment" (the swapchain is never a depth format). */
#define ABYSSAL_FORMAT_NONE ABYSSAL_FORMAT_SWAPCHAIN

/** Deprecated (API v8-v13 names of the attachment format, kept so older
 *  sources compile): use abyssal_engine_format / ABYSSAL_FORMAT_SWAPCHAIN. */
typedef abyssal_engine_format abyssal_engine_color_format;
#define ABYSSAL_COLOR_FORMAT_SWAPCHAIN ABYSSAL_FORMAT_SWAPCHAIN

/**
 * Attachments a pipeline renders to (render pass compatibility, API v14):
 * the formats of the targets of the passes it is drawn in, in
 * abyssal_engine_format (see "Textures" below; ABYSSAL_FORMAT_SWAPCHAIN = the
 * presentation format, the pipeline being rebuilt when it changes). All zero
 * = one swapchain colour attachment, no depth (the default pass).
 * color_attachment_count 0 with a depth_format = a depth-only pipeline (no
 * colour output). A pipeline can be bound only in a pass whose targets have
 * EXACTLY these formats, in this order, with the same depth format (or none)
 * and one sample (GRAPHICS_PASS_INCOMPATIBLE_EXCEPTION otherwise: a render
 * target texture whose Vulkan format equals the swapchain one still differs
 * from ABYSSAL_FORMAT_SWAPCHAIN).
 * Valid (GRAPHICS_PIPELINE_ATTACHMENT_EXCEPTION otherwise): color_formats not
 * NULL when color_attachment_count > 0, count <= ABYSSAL_ENGINE_MAX_COLOR_ATTACHMENTS,
 * each colour format < ABYSSAL_FORMAT_COUNT and not a depth format,
 * depth_format ABYSSAL_FORMAT_NONE or a depth format.
 */
typedef struct abyssal_engine_pipeline_attachments_desc
{
	const abyssal_engine_format* color_formats;  /**< One per colour attachment (fragment output location). */
	uint32_t color_attachment_count;             /**< 0 = one SWAPCHAIN colour attachment (none when depth_format is set). */
	abyssal_engine_format depth_format;          /**< ABYSSAL_FORMAT_NONE (0) = no depth attachment, else D32_FLOAT,
	                                                  D24_UNORM_S8_UINT or D16_UNORM. */
} abyssal_engine_pipeline_attachments_desc;

/**
 * Complete description of a graphics pipeline: the shaders and everything
 * Vulkan needs to build the pipeline object from them, given to
 * abyssal_engine_create_graphics_pipeline. The engine validates it, COPIES
 * it (every array, SPIR-V word and string) into one allocation of its exact size, so the host may free its buffers as soon as
 * the call returns, and builds the Vulkan objects from the copy (pipeline layout,
 * shader modules, pipeline), again whenever the device or the swapchain
 * format changes. All zero except shaders = the default pipeline (empty
 * layout, no vertex input, default states, one swapchain colour attachment).
 *
 * Validation order (first broken rule reported): shader set, layout, vertex
 * input, attachments, states (with the blend array checked against the
 * colour attachment count).
 */
typedef struct abyssal_engine_graphics_pipeline_desc
{
	const abyssal_engine_shader_desc* shaders;    /**< shader_count descriptions (see "Shaders" above). */
	uint32_t shader_count;                        /**< VERTEX + FRAGMENT required. */
	abyssal_engine_pipeline_layout_desc layout;   /**< Zero = empty layout. */
	abyssal_engine_vertex_input_desc vertex_input; /**< Zero = no vertex input (gl_VertexIndex). */
	abyssal_engine_pipeline_state_desc state;     /**< Zero = default states. */
	abyssal_engine_pipeline_attachments_desc attachments; /**< Zero = one swapchain colour attachment. */
} abyssal_engine_graphics_pipeline_desc;

/** Handle of a pipeline created with abyssal_engine_create_graphics_pipeline:
 *  slot index (low 32 bits) and slot generation (high 32 bits, never 0), so
 *  id 0 is never a valid handle. Stale handles (destroyed pipeline, slot
 *  reused) are detected: a handle value is never given twice (a slot whose
 *  generation would wrap after 2^32 - 1 destroys is retired, i.e. never
 *  reused). Pipelines have no count limit other than memory. */
typedef struct abyssal_engine_graphics_pipeline
{
	uint64_t id;
} abyssal_engine_graphics_pipeline;

/* ------------------------------------------------------------------ */
/* Host allocator                                                      */
/* ------------------------------------------------------------------ */

/**
 * Allocator through which the engine obtains EVERY host byte it owns: its
 * central state (one allocation made by abyssal_engine_create, freed by
 * abyssal_engine_destroy), the copies of the descriptions, the pools of
 * run-time objects (grown by blocks, never moved: there is no reallocate).
 * Called only from engine functions, on the engine thread, on the creation
 * path (never during a steady-state frame).
 *
 * allocate and release both NULL (abyssal_engine_config_init) = the engine
 * default (C library, aligned). Otherwise both must be set
 * (INVALID_PARAMETER_EXCEPTION). allocate returns size bytes aligned on
 * alignment (a power of two), or NULL on failure (the engine call then fails
 * with MEMORY_ALLOCATION_EXCEPTION and keeps nothing). release receives the
 * pointer with the size and alignment given to allocate, so an arena or a
 * counter needs no per-allocation header; it is never called with NULL.
 * Every allocation is released when abyssal_engine_destroy returns.
 */
typedef struct abyssal_engine_allocator
{
	void* user;  /**< Passed back to both callbacks. */
	void* (*allocate)(void* user, size_t size, size_t alignment);
	void (*release)(void* user, void* pointer, size_t size, size_t alignment);
} abyssal_engine_allocator;

/* ------------------------------------------------------------------ */
/* Memory policy, budgets, statistics (API v12)                        */
/* ------------------------------------------------------------------ */

/**
 * Use of the memory the engine counts. Each byte is counted in exactly one
 * category (no double counting). Sizes are LOGICAL: what a resource needs
 * (host: the size asked to the allocator; GPU / STAGING: the size the driver
 * requires for the resource, padding included, x frames in flight for a
 * DYNAMIC buffer), known BEFORE the allocation, so a budget is checked
 * before anything is allocated. The physical device memory the engine GPU
 * allocator took from the driver (blocks) is reported apart
 * (abyssal_engine_memory_stats.physical) and never compared with a budget.
 */
typedef enum abyssal_engine_memory_category
{
	ABYSSAL_MEMORY_HOST = 0,  /**< Engine CPU memory: central state, description copies, pools, GPU allocator metadata. */
	ABYSSAL_MEMORY_GPU,       /**< Device memory of persistent resources (buffers, textures) + the swapchain images (estimated). */
	ABYSSAL_MEMORY_STAGING,   /**< Transient: upload staging, CPU copies waiting for the device, the transient uniform ring. */
	ABYSSAL_MEMORY_AUDIO,     /**< Audio data (always 0: audio is not wired yet). */
	ABYSSAL_MEMORY_CATEGORY_COUNT
} abyssal_engine_memory_category;

/** A budget without ceiling (0 means the same). */
#define ABYSSAL_MEMORY_UNLIMITED UINT64_MAX

/** Bit of the total in over_budget_mask (bit k = category k). */
#define ABYSSAL_MEMORY_TOTAL_BIT (1u << ABYSSAL_MEMORY_CATEGORY_COUNT)

/** Memory policy of an instance (config.memory.policy). */
typedef enum abyssal_engine_memory_policy
{
	ABYSSAL_MEMORY_POLICY_FREE = 0,  /**< Default: everything is counted, nothing is refused by the engine; a
	                                      failure can only come from the host allocator or the driver. */
	ABYSSAL_MEMORY_POLICY_CONTROLLED /**< Budgets enforced: a request that would exceed one is refused before
	                                      anything is allocated (MEMORY_BUDGET_EXCEEDED_EXCEPTION). */
} abyssal_engine_memory_policy;

/**
 * Memory policy of abyssal_engine_config.memory (all zero = FREE, no budget).
 * CONTROLLED: a request is refused when
 *   current + pending + requested > budget[category]   (category with a ceiling), or
 *   sum over the categories of (current + pending) + requested > total_budget.
 * Exactly reaching a ceiling is accepted, one byte more is refused. A budget
 * of 0 or ABYSSAL_MEMORY_UNLIMITED is "no ceiling" (the category is still
 * counted, and still limited by total_budget). total_budget sums the LOGICAL
 * sizes of every category: on unified memory (integrated / mobile GPU) it is
 * the way to cap the shared RAM. Budgets can be changed at run time
 * (abyssal_engine_set_memory_budget / _set_memory_total_budget). In FREE the
 * values are stored and reported but never enforced.
 */
typedef struct abyssal_engine_memory_config
{
	abyssal_engine_memory_policy policy;
	uint64_t budget[ABYSSAL_MEMORY_CATEGORY_COUNT]; /**< Bytes per category; 0 or UNLIMITED = no ceiling. */
	uint64_t total_budget;                          /**< Bytes of all categories; 0 or UNLIMITED = no ceiling. */
} abyssal_engine_memory_config;

/**
 * Infrastructure allocations (CLOSED list, DESIGN-0003 A.1): what the engine
 * needs to exist and present an image, sized only by the device and the
 * surface. They are NEVER refused by the budgets but always counted
 * (infra_current); when one makes a category or the total exceed its budget
 * the overrun is reported: over_budget_mask of the frame stats, the
 * overrun_episodes counters, one WARNING log line when the episode starts and
 * one INFO line when it ends (never one per frame). Every other allocation,
 * the application's render targets included, is refusable.
 */
typedef enum abyssal_engine_memory_infra
{
	ABYSSAL_MEMORY_INFRA_NONE = 0,       /**< Not infrastructure (or: the episode was started by a lowered budget). */
	ABYSSAL_MEMORY_INFRA_CORE_STATE,     /**< Central state of abyssal_engine_create (HOST). */
	ABYSSAL_MEMORY_INFRA_FRAME_CONTEXT,  /**< Command pool, per frame slot command buffer / fence / semaphore (0 bytes:
	                                          Vulkan objects without engine memory). */
	ABYSSAL_MEMORY_INFRA_SWAPCHAIN,      /**< Swapchain images: GPU, ESTIMATED width x height x texel size x images
	                                          (owned by the presentation engine, invisible otherwise). */
	ABYSSAL_MEMORY_INFRA_SWAPCHAIN_PASS  /**< Render pass and framebuffers of the default pass (0 bytes). */
} abyssal_engine_memory_infra;

/** Why the last memory request failed (abyssal_engine_memory_failure.reason). */
typedef enum abyssal_engine_memory_failure_reason
{
	ABYSSAL_MEMORY_FAILURE_NONE = 0,        /**< No failure since create. */
	ABYSSAL_MEMORY_FAILURE_BUDGET,          /**< Refused by the budget of `category` (MEMORY_BUDGET_EXCEEDED_EXCEPTION). */
	ABYSSAL_MEMORY_FAILURE_TOTAL_BUDGET,    /**< Refused by total_budget (MEMORY_BUDGET_EXCEEDED_EXCEPTION). */
	ABYSSAL_MEMORY_FAILURE_HOST_ALLOCATOR,  /**< config.allocator returned NULL (MEMORY_ALLOCATION_EXCEPTION). */
	ABYSSAL_MEMORY_FAILURE_GPU_DRIVER       /**< Driver out of memory or allocation count limit (GPU_OUT_OF_MEMORY_EXCEPTION). */
} abyssal_engine_memory_failure_reason;

/** Detail of the last refused or failed memory request (abyssal_engine_last_memory_failure). */
typedef struct abyssal_engine_memory_failure
{
	abyssal_engine_memory_failure_reason reason;
	abyssal_engine_memory_category category; /**< Category of the request. */
	uint64_t requested;          /**< Logical bytes requested. */
	uint64_t used;               /**< BUDGET: current + pending of the category; TOTAL_BUDGET: of all categories;
	                                  allocator / driver failures: current of the category. */
	uint64_t budget;             /**< The ceiling that refused (0 for allocator / driver failures). */
	uint8_t infra_over_budget;   /**< That ceiling is exceeded by infrastructure allocations alone: nothing of
	                                  that category (or nothing at all for the total) can be created until the
	                                  budget is raised. */
	uint64_t sequence;           /**< Failures recorded since create, this one included: changes on every new one. */
} abyssal_engine_memory_failure;

/** Counters of one category (bytes, except the counts). */
typedef struct abyssal_engine_memory_category_stats
{
	uint64_t current;           /**< Logical bytes held now (pending_release and infra_current included). */
	uint64_t peak;              /**< Highest current (since create or abyssal_engine_reset_memory_peaks). */
	uint64_t budget;            /**< Current ceiling (0 or UNLIMITED = none; enforced only by CONTROLLED). */
	uint64_t pending_release;   /**< Destroyed resources waiting for the GPU (deferred destruction), in current. */
	uint64_t infra_current;     /**< Held by infrastructure allocations, in current. */
	uint64_t infra_peak;        /**< Highest infra_current. */
	uint64_t allocations;       /**< Successful allocations since create. */
	uint64_t refusals;          /**< Requests refused by the policy (returned MEMORY_BUDGET_EXCEEDED_EXCEPTION). */
	uint64_t failures;          /**< Allocations the host allocator or the driver failed. */
	uint64_t overrun_episodes;  /**< Times current went above the budget (forced allocation or lowered budget). */
} abyssal_engine_memory_category_stats;

/** Physical device memory of one category (GPU allocator blocks: diagnostics, never budgeted). */
typedef struct abyssal_engine_memory_physical_stats
{
	uint64_t committed;         /**< Bytes of the live device allocations (blocks + dedicated). */
	uint64_t committed_peak;
	uint64_t used;              /**< Bytes of them sub-allocated to live resources (committed - used = slack). */
	uint64_t used_peak;
	uint32_t block_count;       /**< Live sub-allocated blocks. */
	uint32_t dedicated_count;   /**< Live dedicated allocations. */
} abyssal_engine_memory_physical_stats;

/** Run-time object kinds counted in abyssal_engine_memory_stats.live (diagnostics, never a quota). */
typedef enum abyssal_engine_resource_kind
{
	ABYSSAL_RESOURCE_GRAPHICS_PIPELINE = 0,
	ABYSSAL_RESOURCE_BUFFER,
	ABYSSAL_RESOURCE_TEXTURE,       /**< API v13. */
	ABYSSAL_RESOURCE_SAMPLER,       /**< API v13. */
	ABYSSAL_RESOURCE_BINDING_SET,   /**< API v13. */
	ABYSSAL_RESOURCE_KIND_COUNT
} abyssal_engine_resource_kind;

/** Memory statistics of an instance (abyssal_engine_get_memory_stats). */
typedef struct abyssal_engine_memory_stats
{
	abyssal_engine_memory_policy policy;
	abyssal_engine_memory_category_stats category[ABYSSAL_MEMORY_CATEGORY_COUNT];
	uint64_t total_current;           /**< Sum of category[].current. */
	uint64_t total_peak;              /**< Highest total_current. */
	uint64_t total_budget;            /**< 0 or UNLIMITED = none. */
	uint64_t total_refusals;          /**< Refusals caused by total_budget (also counted in their category). */
	uint64_t total_overrun_episodes;  /**< Times total_current went above total_budget. */
	uint32_t over_budget_mask;        /**< Now: bit k = category k above its budget, ABYSSAL_MEMORY_TOTAL_BIT = the total. */
	abyssal_engine_memory_infra last_overrun_infra; /**< Infrastructure allocation that started the last episode
	                                                     (NONE: a lowered budget, or no episode yet). */
	abyssal_engine_memory_physical_stats physical[ABYSSAL_MEMORY_CATEGORY_COUNT]; /**< GPU and STAGING; others 0. */
	uint32_t device_memory_allocations;      /**< Live driver allocations (0 without device). */
	uint32_t device_memory_allocation_limit; /**< maxMemoryAllocationCount (0 without device). */
	uint8_t unified_memory;           /**< Integrated GPU: device-local memory is the system RAM (total_budget matters). */
	uint32_t live[ABYSSAL_RESOURCE_KIND_COUNT]; /**< Live objects per kind (destroyed ones excluded). */
	uint32_t set_layouts;              /**< Distinct set layouts in the cache (shared by content, API v13). */
	uint32_t descriptor_pools;         /**< Descriptor pools alive (extensible, API v13). */
	uint32_t descriptor_sets;          /**< Descriptor sets allocated (binding sets + sets waiting for the GPU). */
	uint64_t transient_segment_bytes;  /**< Bytes of one transient ring segment (0 without ring). */
	uint32_t transient_segments;       /**< Segments of the ring (one per frame in flight; 0 without ring). */
	uint64_t transient_grow_count;     /**< Ring growths since create (abyssal_engine_reserve_transient included). */
	uint64_t transient_high_water;     /**< Highest ring bytes one frame used since create (alignment included; the frame in
	                                        progress counts): size config.transient_ring_bytes or reserve_transient with it
	                                        so the ring never grows during play (DESIGN-0003 A.3). */
} abyssal_engine_memory_stats;

/**
 * Reclaimer: called by the engine, on the engine thread, from inside a
 * creation call that the CONTROLLED policy is about to refuse, BEFORE the
 * refusal is final (DESIGN-0003 Q10). need describes the refused request. It
 * may release memory: destroy resources (abyssal_engine_destroy_*), lower its
 * caches, or raise budgets. It must not destroy the engine; a creation it
 * makes is never itself rescued by reclaimers (no recursion).
 */
typedef void (*abyssal_engine_memory_reclaimer)(void* user, abyssal_engine* engine,
                                                const abyssal_engine_memory_failure* need);

/* ------------------------------------------------------------------ */
/* Events (POD, timestamped, 32 bytes)                                 */
/* ------------------------------------------------------------------ */

typedef enum abyssal_engine_event_type
{
	ABYSSAL_EV_NONE = 0,

	/* Surface lifecycle: frame level, never seen by the simulation */
	ABYSSAL_EV_SURFACE_CREATED,      /**< Native window usable; vk_create_surface may be called. data.surface */
	ABYSSAL_EV_SURFACE_DESTROYED,    /**< Native window about to go: GPU surface objects released in this call. */
	ABYSSAL_EV_SURFACE_RESIZED,      /**< Drawable size changed (0x0 = minimized, nothing rendered). data.surface */

	ABYSSAL_EV_QUIT,                 /**< Close request (window close, back button...). */

	/* Input: queued, applied at the next simulation step */
	ABYSSAL_EV_KEY_DOWN,             /**< data.key */
	ABYSSAL_EV_KEY_UP,               /**< data.key */
	ABYSSAL_EV_MOUSE_MOVE,           /**< data.mouse_move */
	ABYSSAL_EV_MOUSE_BUTTON_DOWN,    /**< data.mouse_button */
	ABYSSAL_EV_MOUSE_BUTTON_UP,      /**< data.mouse_button */
	ABYSSAL_EV_MOUSE_WHEEL,          /**< data.wheel */
	ABYSSAL_EV_GAMEPAD_CONNECTED,    /**< device = slot */
	ABYSSAL_EV_GAMEPAD_DISCONNECTED, /**< device = slot */
	ABYSSAL_EV_GAMEPAD_BUTTON_DOWN,  /**< data.gamepad_button */
	ABYSSAL_EV_GAMEPAD_BUTTON_UP,    /**< data.gamepad_button */
	ABYSSAL_EV_GAMEPAD_AXIS          /**< data.gamepad_axis */
} abyssal_engine_event_type;

/** Key codes are USB HID usages (page 0x07), platform neutral. */
#define ABYSSAL_KEY_A           0x04u  /**< Letters: ABYSSAL_KEY_A + n for a..z. */
#define ABYSSAL_KEY_1           0x1Eu  /**< Digits 1..9: ABYSSAL_KEY_1 + n (n = 0..8). */
#define ABYSSAL_KEY_0           0x27u
#define ABYSSAL_KEY_ENTER       0x28u
#define ABYSSAL_KEY_ESCAPE      0x29u
#define ABYSSAL_KEY_BACKSPACE   0x2Au
#define ABYSSAL_KEY_TAB         0x2Bu
#define ABYSSAL_KEY_SPACE       0x2Cu
#define ABYSSAL_KEY_F1          0x3Au  /**< F1..F12: ABYSSAL_KEY_F1 + n (n = 0..11). */
#define ABYSSAL_KEY_RIGHT       0x4Fu
#define ABYSSAL_KEY_LEFT        0x50u
#define ABYSSAL_KEY_DOWN        0x51u
#define ABYSSAL_KEY_UP          0x52u
#define ABYSSAL_KEY_LEFT_CTRL   0xE0u
#define ABYSSAL_KEY_LEFT_SHIFT  0xE1u
#define ABYSSAL_KEY_LEFT_ALT    0xE2u
#define ABYSSAL_KEY_RIGHT_CTRL  0xE4u
#define ABYSSAL_KEY_RIGHT_SHIFT 0xE5u
#define ABYSSAL_KEY_RIGHT_ALT   0xE6u
#define ABYSSAL_KEY_COUNT       256u   /**< Every key code is < ABYSSAL_KEY_COUNT. */

#define ABYSSAL_MOD_SHIFT   0x1u
#define ABYSSAL_MOD_CTRL    0x2u
#define ABYSSAL_MOD_ALT     0x4u
#define ABYSSAL_MOD_SUPER   0x8u

#define ABYSSAL_MOUSE_LEFT   0u
#define ABYSSAL_MOUSE_RIGHT  1u
#define ABYSSAL_MOUSE_MIDDLE 2u

/** Number of gamepad slots (event.device of gamepad events is < this). */
#define ABYSSAL_PAD_SLOTS 4u

/** Gamepad layout = standard (SDL / desktop toolkits / Android) layout. */
typedef enum
{
	ABYSSAL_PAD_A, ABYSSAL_PAD_B, ABYSSAL_PAD_X, ABYSSAL_PAD_Y,
	ABYSSAL_PAD_LEFT_BUMPER, ABYSSAL_PAD_RIGHT_BUMPER,
	ABYSSAL_PAD_BACK, ABYSSAL_PAD_START, ABYSSAL_PAD_GUIDE,
	ABYSSAL_PAD_LEFT_THUMB, ABYSSAL_PAD_RIGHT_THUMB,
	ABYSSAL_PAD_DPAD_UP, ABYSSAL_PAD_DPAD_RIGHT, ABYSSAL_PAD_DPAD_DOWN, ABYSSAL_PAD_DPAD_LEFT,
	ABYSSAL_PAD_BUTTON_COUNT
} abyssal_engine_pad_button;

typedef enum
{
	ABYSSAL_PAD_AXIS_LEFT_X, ABYSSAL_PAD_AXIS_LEFT_Y,
	ABYSSAL_PAD_AXIS_RIGHT_X, ABYSSAL_PAD_AXIS_RIGHT_Y,
	ABYSSAL_PAD_AXIS_LEFT_TRIGGER, ABYSSAL_PAD_AXIS_RIGHT_TRIGGER,
	ABYSSAL_PAD_AXIS_COUNT
} abyssal_engine_pad_axis;

typedef struct abyssal_engine_event
{
	uint64_t timestamp_ns;   /**< Same monotonic clock as now_ns (ordering/diagnostics only). */
	uint32_t type;           /**< abyssal_engine_event_type. */
	uint32_t device;         /**< 0 for keyboard/mouse/surface; gamepad slot otherwise. */
	union
	{
		struct { uint32_t width_px; uint32_t height_px; } surface;     /**< Drawable size in pixels. */
		struct { uint32_t key; uint32_t mods; uint32_t repeat; } key;  /**< HID usage, ABYSSAL_MOD_*. */
		struct { float x; float y; } mouse_move;                       /**< Drawable pixels, top-left origin. */
		struct { uint32_t button; uint32_t mods; float x; float y; } mouse_button;
		struct { float dx; float dy; } wheel;
		struct { uint32_t button; } gamepad_button;                    /**< abyssal_engine_pad_button. */
		struct { uint32_t axis; float value; } gamepad_axis;           /**< [-1, 1]. */
	} data;
} abyssal_engine_event;

/* ------------------------------------------------------------------ */
/* Host services                                                       */
/* ------------------------------------------------------------------ */

typedef enum
{
	ABYSSAL_LOG_DEBUG, ABYSSAL_LOG_INFO, ABYSSAL_LOG_WARNING, ABYSSAL_LOG_ERROR
} abyssal_engine_log_level;

/**
 * Services the engine needs from the platform. Copied by value at create;
 * every pointer must stay valid until abyssal_engine_destroy returns.
 * Called only from engine functions, on the calling thread, a bounded
 * number of times per frame (never per entity).
 */
typedef struct abyssal_engine_host
{
	void* user;  /**< Passed back to every callback. */

	/** Frame boundary, called once per rendered frame after the GPU submit.
	 *  NULL = no-op. Vulkan hosts leave it NULL (the renderer presents with
	 *  vkQueuePresentKHR inside abyssal_engine_frame); a GL/EGL host would
	 *  swap buffers here. */
	void (*present)(void* user);

	/** Diagnostics sink. NULL = stdout (INFO/DEBUG) / stderr (WARNING/ERROR). */
	void (*log)(void* user, abyssal_engine_log_level level, const char* message);

	/* Vulkan surface bridge. All zero/NULL = headless (no Vulkan call at all). */
	const char* const* vk_instance_extensions;  /**< WSI surface extensions required by the window system (e.g. VK_KHR_surface + VK_KHR_win32_surface / VK_KHR_android_surface). */
	uint32_t vk_instance_extension_count;
	/** Create the VkSurfaceKHR of the current native window.
	 *  vk_instance is a VkInstance, *vk_surface receives a VkSurfaceKHR
	 *  (kept as void* / uint64_t so this header does not need vulkan.h).
	 *  The engine destroys the surface (vkDestroySurfaceKHR) when it
	 *  processes ABYSSAL_EV_SURFACE_DESTROYED or in abyssal_engine_destroy. */
	abyssal_engine_status (*vk_create_surface)(void* user, void* vk_instance, uint64_t* vk_surface);

	/** Identifier of the calling thread (e.g. GetCurrentThreadId, gettid).
	 *  NULL = no thread check. With settings.debug, called at create (the
	 *  engine thread) and at every entry point: another value refuses the call
	 *  with ENGINE_THREAD_EXCEPTION. Never called without settings.debug. */
	uint64_t (*thread_id)(void* user);
} abyssal_engine_host;

/* ------------------------------------------------------------------ */
/* Engine-driven mode: application callbacks                           */
/* ------------------------------------------------------------------ */

/** One fixed simulation step, given to abyssal_engine_app.update. */
typedef struct abyssal_engine_step_info
{
	uint64_t index;                      /**< 0-based number of this step since create (frames and abyssal_engine_step). */
	uint64_t step_ns;                    /**< Fixed step duration (config.sim_step_ns resolved). */
	const abyssal_engine_event* inputs;  /**< Input events applied by this step (only the first step of a frame has
	                                          some), valid during the call; NULL when input_count is 0. */
	uint32_t input_count;
} abyssal_engine_step_info;

/**
 * Callbacks of an application driven by the engine (config.app). Every
 * callback is optional (NULL = nothing to do) and is called on the engine
 * thread from inside the engine call that triggers it:
 *   - init: at the end of abyssal_engine_create, once the instance is
 *     complete (create the pipelines, load what the application needs). A
 *     failure makes create fail with that status: init must then undo its own
 *     work (shutdown is not called); objects it created are destroyed by the
 *     engine (one WARNING each);
 *   - update: once per fixed step, from abyssal_engine_frame (0 ..
 *     max_steps_per_frame times) and from abyssal_engine_step;
 *   - render: once per abyssal_engine_frame whose frame is not skipped
 *     (ABYSSAL_FRAME_RENDERED), with the acquired frame and the
 *     interpolation factor alpha in [0, 1); it opens its passes itself
 *     (abyssal_engine_pass_begin(frame, NULL, &cmd) ... pass_end);
 *   - shutdown: at the start of abyssal_engine_destroy when init succeeded
 *     (destroy what init created).
 * The application-driven mode uses no callback: config.app NULL.
 */
typedef struct abyssal_engine_app
{
	void* user;  /**< Passed back to every callback. */
	abyssal_engine_status (*init)(void* user, abyssal_engine* engine);
	void (*update)(void* user, abyssal_engine* engine, const abyssal_engine_step_info* step);
	void (*render)(void* user, abyssal_engine* engine, abyssal_engine_acquired_frame* frame, float alpha);
	void (*shutdown)(void* user, abyssal_engine* engine);
} abyssal_engine_app;

/** Growth policy of the transient uniform ring (config.transient_growth). */
typedef enum abyssal_engine_transient_growth
{
	ABYSSAL_TRANSIENT_GROWTH_AUTO = 0,  /**< Default: a refused request makes the ring grow at the next frame_begin
	                                        (the only allocation of the frame path, documented exception). */
	ABYSSAL_TRANSIENT_GROWTH_NONE,      /**< Fixed size: requests that do not fit are refused, nothing ever grows on
	                                        the frame path (abyssal_engine_reserve_transient still works). */
	ABYSSAL_TRANSIENT_GROWTH_COUNT      /**< Number of policies, not a policy. */
} abyssal_engine_transient_growth;

/* ------------------------------------------------------------------ */
/* Asset source and cache (API v15, see "Assets" below)                */
/* ------------------------------------------------------------------ */

/**
 * Where the asset layer reads its files. Provided by the host: the engine does
 * no file IO (the PC platform reads files relative to the game directory, the
 * Android platform reads APK assets). Copied at create; user and the callbacks
 * must stay valid until abyssal_engine_destroy returns. Called on the engine
 * thread, only from abyssal_engine_load_asset (never on the frame path).
 */
typedef struct abyssal_engine_file_source
{
	void* user;  /**< Passed back to both callbacks. */
	/** Read the whole file at path (the path given to abyssal_engine_load_asset).
	 *  On success *data and *size are set (*data may be NULL when *size is 0)
	 *  and *data is later given to release. A missing file returns
	 *  FILE_NOT_FOUND_EXCEPTION; any other error status is passed through to
	 *  the caller of load_asset. NULL = no source: no asset layer. */
	abyssal_engine_status (*read)(void* user, const char* path, void** data, size_t* size);
	/** Release a buffer returned by read (data may be NULL). Required with read. */
	void (*release)(void* user, void* data, size_t size);
} abyssal_engine_file_source;

/** Asset layer settings (abyssal_engine_config.assets). All zero = no asset
 *  layer: load_asset returns ENGINE_STATE_EXCEPTION. */
typedef struct abyssal_engine_asset_config
{
	abyssal_engine_file_source source;  /**< read NULL = no asset layer; read without release: create returns
	                                         INVALID_PARAMETER_EXCEPTION. */
	uint64_t cache_max_bytes;           /**< Assets without reference are kept for reuse up to this many bytes (the
	                                         bytes counted for them, every category); the oldest released leave first.
	                                         0 = the engine default (64 MiB, a tunable starting value),
	                                         ABYSSAL_MEMORY_UNLIMITED = no limit. Changed at run time with
	                                         abyssal_engine_set_asset_cache_limit. */
} abyssal_engine_asset_config;

typedef struct abyssal_engine_config
{
	uint32_t api_version;              /**< Must be ABYSSAL_ENGINE_API_VERSION. */
	abyssal_engine_settings settings;  /**< Resolved settings. */
	abyssal_engine_allocator allocator; /**< Host allocator; all zero = engine default. */
	const abyssal_engine_app* app;     /**< Engine-driven callbacks, copied at create; NULL = none (application-driven). */
	uint64_t sim_step_ns;              /**< Fixed timestep; 0 = 16 666 667 (60 Hz). */
	uint32_t max_steps_per_frame;      /**< Catch-up clamp; 0 = 5. */
	uint32_t max_pending_events;       /**< Input events kept until the next step; 0 = 256, at most 65536. */
	abyssal_engine_memory_config memory; /**< Memory policy and budgets; all zero = FREE, no budget (API v12). */
	/* Transient uniform ring (API v13): ONE host-visible buffer of one segment per frame in flight, reserved by
	   create in the STAGING category like any resource (refusable: create returns
	   MEMORY_BUDGET_EXCEEDED_EXCEPTION, no exemption), created on the device with the first surface. */
	uint64_t transient_ring_bytes;      /**< Initial bytes per segment; 0 = the engine default (1 MiB, a tunable
	                                         starting value). Rounded up to 256. Above 2^31 bytes: create returns
	                                         INVALID_PARAMETER_EXCEPTION. */
	uint64_t transient_ring_max_bytes;  /**< Growth ceiling per segment, rounded up to 256; 0 = 2^31 bytes (the
	                                         largest: dynamic offsets are 32-bit). An initial size above the ceiling
	                                         is clamped to it. The budgets limit the growth too. Above 2^31 bytes:
	                                         create returns INVALID_PARAMETER_EXCEPTION. */
	abyssal_engine_transient_growth transient_growth; /**< AUTO (default) or NONE; any other value: create returns
	                                                       INVALID_PARAMETER_EXCEPTION. */
	abyssal_engine_asset_config assets; /**< Asset layer (API v15): host file source and cache limit; all zero = none. */
} abyssal_engine_config;

/** Fill config with the defaults above (api_version set, strings NULL,
 *  default allocator, no app callbacks, FREE memory policy without budget,
 *  default transient ring with automatic growth). */
void abyssal_engine_config_init(abyssal_engine_config* config);

/* ------------------------------------------------------------------ */
/* Frames: information, skip reasons, statistics                       */
/* ------------------------------------------------------------------ */

/** Why nothing will be rendered in a frame (abyssal_engine_frame_acquire,
 *  abyssal_engine_frame_stats.skip_reason). A skipped frame still runs its
 *  fixed steps and still ends with abyssal_engine_frame_end. */
typedef enum abyssal_engine_frame_skip
{
	ABYSSAL_FRAME_RENDERED = 0,              /**< Not skipped: an image is acquired, passes may be recorded. */
	ABYSSAL_FRAME_SKIP_NO_SURFACE,           /**< No surface/swapchain (before SURFACE_CREATED, after SURFACE_DESTROYED,
	                                              or after a swapchain failure). */
	ABYSSAL_FRAME_SKIP_MINIMIZED,            /**< Drawable size 0x0. */
	ABYSSAL_FRAME_SKIP_SWAPCHAIN_RECREATED,  /**< The swapchain was out of date and has been recreated in this frame. */
	ABYSSAL_FRAME_SKIP_HEADLESS,             /**< Headless host (host.vk_create_surface NULL): never renders. */
	ABYSSAL_FRAME_SKIP_ERROR,                /**< frame_acquire failed (its status is also returned by frame_end). */
	ABYSSAL_FRAME_SKIP_NOT_ACQUIRED          /**< frame_end without frame_acquire (the application chose not to render). */
} abyssal_engine_frame_skip;

/** What abyssal_engine_frame_begin computed for this frame. */
typedef struct abyssal_engine_frame_info
{
	uint64_t frame_index;        /**< 0-based count of opened frames. */
	uint64_t frame_dt_ns;        /**< now_ns - previous now_ns (0 on the first frame or if time went back). */
	uint64_t step_ns;            /**< Fixed step duration. */
	uint64_t first_step_index;   /**< abyssal_engine_step_info.index of the first step of this frame. */
	uint32_t steps;              /**< Fixed steps to simulate now (0..max_steps_per_frame). */
	uint32_t steps_dropped;      /**< Steps discarded by the catch-up clamp. */
	float alpha;                 /**< Interpolation factor for the render, [0, 1). */
	const abyssal_engine_event* inputs; /**< Input events of the FIRST step (NULL when steps == 0: they stay queued
	                                         for the next frame); valid until frame_end. */
	uint32_t input_count;
	uint32_t events_received;    /**< event_count of frame_begin. */
	uint32_t events_dropped;     /**< Input events lost (pending queue full), handle_events calls included. */
	uint8_t surface_changed;     /**< A surface event was processed since the previous frame. */
	uint8_t quit_requested;      /**< EV_QUIT received or abyssal_engine_request_quit called (sticky). */
	abyssal_engine_status transient_status; /**< Growth of the transient ring needed by a refusal of an earlier
	                                             frame and not done yet: MEMORY_BUDGET_EXCEEDED_EXCEPTION,
	                                             GPU_OUT_OF_MEMORY_EXCEPTION, MEMORY_ALLOCATION_EXCEPTION or
	                                             TRANSIENT_RING_EXHAUSTED_EXCEPTION (ceiling reached; with growth NONE,
	                                             on the frame that follows a refusal only);
	                                             RETURN_SUCCESS otherwise (never a frame error) (API v13). */
} abyssal_engine_frame_info;

/** Statistics of one frame, filled by abyssal_engine_frame_end (and
 *  abyssal_engine_frame). Identical in both modes for the same events, times
 *  and commands. */
typedef struct abyssal_engine_frame_stats
{
	uint64_t frame_index;      /**< Same as abyssal_engine_frame_info.frame_index. */
	uint64_t frame_dt_ns;      /**< now_ns - previous now_ns (0 on the first frame or if time went back). */
	uint32_t steps;            /**< Simulation steps of this frame (0..max_steps_per_frame). */
	uint32_t steps_dropped;    /**< Steps discarded by the catch-up clamp. */
	float alpha;               /**< Interpolation factor given to the render, [0, 1). */
	uint32_t events_received;  /**< event_count of frame_begin. */
	uint32_t events_dropped;   /**< Input events lost (pending queue full). */
	uint32_t skip_reason;      /**< abyssal_engine_frame_skip: ABYSSAL_FRAME_RENDERED when an image was acquired. */
	uint32_t passes;           /**< Passes recorded (the default clear pass frame_end adds included). */
	uint32_t commands;         /**< cmd_* calls of the frame, refused ones included. */
	abyssal_engine_status command_error; /**< First command error of the frame (RETURN_SUCCESS if none). */
	uint32_t command_error_index;        /**< 0-based index of that command among the frame's cmd_* calls. */
	abyssal_engine_status pipeline_failure; /**< Build status of a run-time pipeline whose later build failed in this
	                                             frame (reported once, never a frame error), RETURN_SUCCESS if none. */
	abyssal_engine_graphics_pipeline failed_pipeline; /**< Handle of that pipeline ({0} if none). */
	uint8_t rendered;          /**< An image was submitted and presented. */
	uint8_t has_surface;       /**< A presentable swapchain exists after this frame (0 headless, before
	                                SURFACE_CREATED, after SURFACE_DESTROYED, or while minimized
	                                when the surface was (re)created at 0x0). */
	uint8_t surface_changed;   /**< Surface created/destroyed/resized or swapchain recreated since the
	                                previous frame: exclude it from performance statistics. */
	uint8_t quit_requested;    /**< EV_QUIT received or abyssal_engine_request_quit called: the host stops. */
	uint32_t over_budget_mask; /**< CONTROLLED policy, at frame_end: bit k = memory category k above its budget,
	                                ABYSSAL_MEMORY_TOTAL_BIT = the total (set on every frame while it lasts). */
	uint64_t transient_used;   /**< Bytes of the transient ring allocated by this frame (alignment included) (API v13). */
	uint64_t transient_refused; /**< Bytes of the requests refused because the segment was full. */
	uint8_t transient_grew;    /**< The ring grew at the frame_begin of this frame. */
} abyssal_engine_frame_stats;

/* ------------------------------------------------------------------ */
/* Lifecycle                                                           */
/* ------------------------------------------------------------------ */

/**
 * [engine thread: the calling thread becomes the engine thread]
 * Prepare CPU state only: no Vulkan call, no file IO. ONE allocation from
 * config.allocator holds the central state with the copies of the settings
 * strings; the allocator is kept for every later allocation of the instance.
 * Then config.app->init runs (when set). On success *out points to the state.
 * Vulkan objects are created at the first ABYSSAL_EV_SURFACE_CREATED (a
 * Vulkan loader or GPU below Vulkan 1.1 fails that event with
 * GRAPHICS_VULKAN_VERSION_EXCEPTION).
 * Errors: NULL_POINTER_EXCEPTION, INVALID_PARAMETER_EXCEPTION (api_version,
 * max_pending_events > 65536, allocator with only one callback set, state
 * size overflow, extension count without names), MEMORY_ALLOCATION_EXCEPTION
 * (the allocator returned NULL; nothing is kept), or the status of a failed
 * app->init (the instance is then destroyed, nothing is kept).
 */
abyssal_engine_status abyssal_engine_create(const abyssal_engine_host* host,
                                            const abyssal_engine_config* config,
                                            abyssal_engine** out);

/**
 * [engine thread, any state] config.app->shutdown (when init succeeded),
 * then wait for the device, release every destroyed object still waiting for
 * the GPU, destroy the pipelines still alive (one WARNING log line each: a
 * leak of the application), release every GPU object (swapchain, surface,
 * device, instance), then release every host allocation through
 * config.allocator, the central state last. A frame left open is abandoned
 * (nothing presented). Call it while the native window still exists. The
 * engine pointer is invalid afterwards (like a freed pointer). NULL is a no-op.
 * With the debug thread check, a call from another thread is refused (nothing
 * is released, abyssal_engine_last_error = ENGINE_THREAD_EXCEPTION, ERROR log).
 */
void abyssal_engine_destroy(abyssal_engine* engine);

/** File/line/code of the last failure of this instance (code RETURN_SUCCESS if none). */
AbyssalReturnInfo abyssal_engine_last_error(const abyssal_engine* engine);

/* ------------------------------------------------------------------ */
/* Graphics pipeline management                                        */
/* ------------------------------------------------------------------ */

/**
 * [engine thread, outside an acquired frame: IDLE, or inside the update
 * phase of a frame]
 * Create a graphics pipeline from desc: validate (shader set with VERTEX +
 * FRAGMENT, layout, vertex input, attachments, states, in that order), take a
 * slot of the pipeline pool (grown on demand by one block of slots through
 * config.allocator), COPY desc into one allocation of its exact size (the
 * host may free its buffers on return) and, when the device and the
 * swapchain render pass exist, build its Vulkan objects now; otherwise they
 * are built with the next swapchain. Pipelines are rebuilt from their copy
 * when the device or the swapchain format changes: the handle stays valid.
 * A build made after this call returned (next swapchain, rebuild) that fails
 * never affects the surface, the swapchain or the other pipelines: it is
 * reported once in abyssal_engine_frame_stats.pipeline_failure /
 * failed_pipeline of the frame that built it (also in
 * abyssal_engine_last_error and the log), never as a frame error; the
 * pipeline stays unbuilt (never retried, abyssal_engine_graphics_pipeline_status
 * returns the build status, binding it is a GRAPHICS_PIPELINE_UNBUILT_EXCEPTION
 * command error) until the app destroys it. Not on the frame path.
 * Errors: NULL_POINTER_EXCEPTION, ENGINE_STATE_EXCEPTION (during an acquired
 * frame), ENGINE_THREAD_EXCEPTION, the description statuses
 * (GRAPHICS_SHADER_*, GRAPHICS_PIPELINE_LAYOUT_EXCEPTION,
 * GRAPHICS_VERTEX_INPUT_EXCEPTION, GRAPHICS_PIPELINE_ATTACHMENT_EXCEPTION,
 * GRAPHICS_PIPELINE_STATE_*), MEMORY_BUDGET_EXCEEDED_EXCEPTION (CONTROLLED
 * policy: the HOST bytes of the copy or of a block of slots refused by the
 * HOST or total budget, after the reclaimers), MEMORY_ALLOCATION_EXCEPTION
 * (the allocator returned NULL for a block of slots or for the copy), and the build
 * statuses (GRAPHICS_SHADER_EXCEPTION for a module the driver rejects,
 * GRAPHICS_PIPELINE_LAYOUT_LIMIT_EXCEPTION, GRAPHICS_VERTEX_INPUT_LIMIT_EXCEPTION,
 * GRAPHICS_INIT_EXCEPTION). On error *out is { 0 } and nothing is kept.
 */
abyssal_engine_status abyssal_engine_create_graphics_pipeline(abyssal_engine* engine,
                                                              const abyssal_engine_graphics_pipeline_desc* desc,
                                                              abyssal_engine_graphics_pipeline* out);

/**
 * [engine thread, any state, even inside a pass] Destroy a pipeline created
 * with abyssal_engine_create_graphics_pipeline. DEFERRED: the handle is
 * invalid at once (status, bind and later commands of the current pass get
 * GRAPHICS_PIPELINE_HANDLE_EXCEPTION; commands already recorded stay valid),
 * while its Vulkan pipeline and layout, its copy and its slot are released
 * once the GPU finished every frame that may use it (at a later frame_begin,
 * or at once after a device wait: swapchain recreation, surface loss,
 * abyssal_engine_destroy). Never waits for the GPU, never allocates, never
 * fails for lack of memory. Errors: NULL_POINTER_EXCEPTION,
 * ENGINE_STATE_EXCEPTION (destroyed engine), ENGINE_THREAD_EXCEPTION,
 * GRAPHICS_PIPELINE_HANDLE_EXCEPTION (0, unknown or already destroyed).
 * Pipelines still alive are destroyed by abyssal_engine_destroy.
 */
abyssal_engine_status abyssal_engine_destroy_graphics_pipeline(abyssal_engine* engine,
                                                               abyssal_engine_graphics_pipeline pipeline);

/**
 * [engine thread] Usability of a pipeline: RETURN_SUCCESS when it is built
 * or will be built with the next swapchain, the status of its failed build
 * otherwise (GRAPHICS_SHADER_EXCEPTION, GRAPHICS_PIPELINE_LAYOUT_LIMIT_EXCEPTION,
 * GRAPHICS_VERTEX_INPUT_LIMIT_EXCEPTION, GRAPHICS_INIT_EXCEPTION),
 * GRAPHICS_PIPELINE_HANDLE_EXCEPTION for an invalid handle,
 * NULL_POINTER_EXCEPTION, ENGINE_THREAD_EXCEPTION. No allocation.
 */
abyssal_engine_status abyssal_engine_graphics_pipeline_status(const abyssal_engine* engine,
                                                              abyssal_engine_graphics_pipeline pipeline);

/* ------------------------------------------------------------------ */
/* Buffers (engine API v11)                                            */
/* ------------------------------------------------------------------ */

/** Handle of a buffer: slot index (low 32 bits) and slot generation (high 32
 *  bits, never 0), so id 0 is never valid; a destroyed handle is never valid
 *  again. No count limit other than memory. */
typedef struct abyssal_engine_buffer
{
	uint64_t id;
} abyssal_engine_buffer;

/* Usage bits of a buffer (what commands and binding sets may use it as). */
#define ABYSSAL_BUFFER_USAGE_VERTEX  0x1u  /**< Bound by abyssal_engine_cmd_bind_vertex_buffers. */
#define ABYSSAL_BUFFER_USAGE_INDEX   0x2u  /**< Bound by abyssal_engine_cmd_bind_index_buffer. */
#define ABYSSAL_BUFFER_USAGE_UNIFORM 0x4u  /**< Named by UNIFORM_BUFFER(_DYNAMIC) entries of binding sets (API v13). */
#define ABYSSAL_BUFFER_USAGE_STORAGE 0x8u  /**< Named by STORAGE_BUFFER entries of binding sets (API v13). */
/** Every usage bit known to this API version. */
#define ABYSSAL_BUFFER_USAGE_ALL (ABYSSAL_BUFFER_USAGE_VERTEX | ABYSSAL_BUFFER_USAGE_INDEX | ABYSSAL_BUFFER_USAGE_UNIFORM \
                                  | ABYSSAL_BUFFER_USAGE_STORAGE)

/** How often the application rewrites a buffer (selects its memory). */
typedef enum abyssal_engine_update_rate
{
	ABYSSAL_UPDATE_STATIC = 0,   /**< Initial data, rare updates: GPU memory filled by copies at the head
	                                  of a frame (staging), or directly on an integrated GPU. */
	ABYSSAL_UPDATE_DYNAMIC,      /**< Rewritten often (every frame): CPU-visible memory, one copy per
	                                  frame in flight, written directly; the engine keeps the copies equal. */
	ABYSSAL_UPDATE_RATE_COUNT    /**< Number of rates, not a rate. */
} abyssal_engine_update_rate;

/**
 * Description of a buffer (no Vulkan type). Valid description
 * (GRAPHICS_BUFFER_EXCEPTION otherwise): size > 0 (and small enough that the
 * copies of a DYNAMIC buffer fit 64-bit sizes), usage not 0 with known bits
 * only (ABYSSAL_BUFFER_USAGE_ALL), update_rate < ABYSSAL_UPDATE_RATE_COUNT.
 */
typedef struct abyssal_engine_buffer_desc
{
	uint64_t size;                           /**< Bytes. */
	uint32_t usage;                          /**< ABYSSAL_BUFFER_USAGE_* mask. */
	abyssal_engine_update_rate update_rate;  /**< STATIC or DYNAMIC. */
	const void* initial_data;                /**< Optional: size bytes copied at creation (the host may free
	                                              it on return). NULL: DYNAMIC contents are zero, STATIC
	                                              contents are undefined until updated. */
	const char* debug_name;                  /**< Optional, copied: named in the leak report at destroy. */
} abyssal_engine_buffer_desc;

/**
 * [engine thread, outside an acquired frame: IDLE, or inside the update
 * phase of a frame]
 * Create a buffer through the central resource lifecycle: validate, take a
 * slot of the buffer pool (grown on demand through config.allocator), then,
 * when the graphics device exists, create the GPU buffer, allocate its memory
 * from the engine GPU allocator (counted in the GPU category: the size the
 * driver requires, x frames in flight for DYNAMIC) and copy initial_data
 * (STATIC: staging copy recorded at the head of the next frame; DYNAMIC:
 * written into every copy). Before the first ABYSSAL_EV_SURFACE_CREATED (no
 * device yet, e.g. in app->init) the handle is returned at once and the data
 * is kept in a CPU copy (STAGING category); the GPU buffer is created with
 * the device: if that later creation fails, the buffer stays unusable
 * (abyssal_engine_buffer_status returns the failure, binding it is a
 * GRAPHICS_BUFFER_UNREADY_EXCEPTION command error, ERROR log) until destroyed.
 * Memory policy (CONTROLLED): the logical GPU size is checked against the
 * budgets BEFORE any GPU memory is allocated; without a device the buffer
 * reserves size x copies (copies = 2 for DYNAMIC, 1 for STATIC) in the GPU
 * category at once, replaced by the driver size when the device appears (if
 * that larger size is then refused, the buffer becomes unusable with
 * MEMORY_BUDGET_EXCEEDED_EXCEPTION as its status). A buffer as large as a
 * render target gets no exemption.
 * Errors: NULL_POINTER_EXCEPTION, ENGINE_STATE_EXCEPTION (during an acquired
 * frame), ENGINE_THREAD_EXCEPTION, GRAPHICS_BUFFER_EXCEPTION,
 * MEMORY_BUDGET_EXCEEDED_EXCEPTION (CONTROLLED policy, after the reclaimers:
 * detail in abyssal_engine_last_memory_failure), MEMORY_ALLOCATION_EXCEPTION
 * (host allocator), GPU_OUT_OF_MEMORY_EXCEPTION (driver out of memory or
 * allocation count limit). On error *out is { 0 } and nothing is kept (pool,
 * accounting and GPU allocator as before the call).
 */
abyssal_engine_status abyssal_engine_create_buffer(abyssal_engine* engine, const abyssal_engine_buffer_desc* desc,
                                                   abyssal_engine_buffer* out);

/**
 * [engine thread, any state, even inside a pass] Destroy a buffer. DEFERRED
 * like pipelines: the handle is invalid at once (later commands naming it, or
 * draws reading it while still bound in the current pass, get
 * RESOURCE_INVALID_HANDLE_EXCEPTION; commands already recorded stay valid);
 * its GPU buffer and memory are released once the GPU finished every frame
 * that may use it. A pending STATIC update of it is dropped. Never waits for
 * the GPU, never allocates. Errors: NULL_POINTER_EXCEPTION,
 * ENGINE_STATE_EXCEPTION (destroyed engine), ENGINE_THREAD_EXCEPTION,
 * RESOURCE_INVALID_HANDLE_EXCEPTION (0, unknown or already destroyed).
 * Buffers still alive at abyssal_engine_destroy are destroyed there (one
 * WARNING log line each, with the debug name: a leak of the application).
 */
abyssal_engine_status abyssal_engine_destroy_buffer(abyssal_engine* engine, abyssal_engine_buffer buffer);

/**
 * [engine thread] Write size bytes of data at offset into a buffer
 * (data not NULL: NULL_POINTER_EXCEPTION; size > 0 and offset + size <= the
 * buffer size: GRAPHICS_BUFFER_EXCEPTION).
 *   STATIC: [IDLE or update phase of a frame] the bytes are copied to a
 *   staging buffer now (creation path: allocates) and copied into the buffer
 *   at the head of the next recorded frame, before its passes: every draw
 *   recorded after this call sees them, draws of frames already submitted do
 *   not. Safe while earlier frames still read the buffer.
 *   DYNAMIC: [inside a frame, outside a pass: update phase or acquired frame]
 *   the bytes are written directly into the copy of the current frame slot
 *   (no allocation, no GPU wait); every draw of this frame sees them and the
 *   engine carries them to the other copies at their next frame_begin.
 * Before the graphics device exists both write the CPU copy (any state
 * allowed above). Errors: NULL_POINTER_EXCEPTION, ENGINE_STATE_EXCEPTION
 * (state not allowed above), ENGINE_THREAD_EXCEPTION,
 * RESOURCE_INVALID_HANDLE_EXCEPTION, GRAPHICS_BUFFER_EXCEPTION,
 * GRAPHICS_BUFFER_UNREADY_EXCEPTION (its creation on the device failed),
 * MEMORY_BUDGET_EXCEEDED_EXCEPTION (STATIC staging refused by the STAGING or
 * total budget, after the reclaimers), MEMORY_ALLOCATION_EXCEPTION,
 * GPU_OUT_OF_MEMORY_EXCEPTION (STATIC staging). On error nothing is written
 * and nothing is queued: the buffer keeps its previous contents.
 */
abyssal_engine_status abyssal_engine_update_buffer(abyssal_engine* engine, abyssal_engine_buffer buffer,
                                                   uint64_t offset, const void* data, uint64_t size);

/**
 * [engine thread] Usability of a buffer: RETURN_SUCCESS when its GPU buffer
 * exists or will be created with the device, the status of its failed
 * creation on the device otherwise (GPU_OUT_OF_MEMORY_EXCEPTION,
 * MEMORY_ALLOCATION_EXCEPTION), RESOURCE_INVALID_HANDLE_EXCEPTION for an
 * invalid handle, NULL_POINTER_EXCEPTION, ENGINE_THREAD_EXCEPTION. No allocation.
 */
abyssal_engine_status abyssal_engine_buffer_status(const abyssal_engine* engine, abyssal_engine_buffer buffer);

/* ------------------------------------------------------------------ */
/* Textures, samplers, binding sets (engine API v13)                   */
/* ------------------------------------------------------------------ */

/** Texture handle: slot index (low 32 bits) and slot generation (high 32
 *  bits, never 0), so id 0 is never a valid texture; a destroyed handle is
 *  never valid again. In a pass description, { 0 } names the swapchain image
 *  of the frame. No count limit other than memory. */
typedef struct abyssal_engine_texture
{
	uint64_t id;
} abyssal_engine_texture;

/** Sampler handle (index + generation, 0 never valid). */
typedef struct abyssal_engine_sampler
{
	uint64_t id;
} abyssal_engine_sampler;

/** Binding set handle (index + generation, 0 never valid). */
typedef struct abyssal_engine_binding_set
{
	uint64_t id;
} abyssal_engine_binding_set;

/* abyssal_engine_format (texture and attachment formats): see "Graphics pipelines" above. */

/* Usage bits of a texture. */
#define ABYSSAL_TEXTURE_USAGE_SAMPLED 0x1u        /**< Read by shaders through binding sets (SAMPLED_IMAGE, COMBINED_IMAGE_SAMPLER). */
#define ABYSSAL_TEXTURE_USAGE_RENDER_TARGET 0x2u  /**< Target of passes (API v14): colour target, or depth target for a
                                                       depth format. With SAMPLED a colour target can be read by later
                                                       passes (the engine transitions its layout at pass_begin /
                                                       pass_end). Its contents are written by passes only (no initial
                                                       data, no update_texture, one mip level). */
/** Every texture usage bit known to this API version. */
#define ABYSSAL_TEXTURE_USAGE_ALL (ABYSSAL_TEXTURE_USAGE_SAMPLED | ABYSSAL_TEXTURE_USAGE_RENDER_TARGET)

/** Size of a texture (API v14). Value 0 is FIXED. */
typedef enum abyssal_engine_texture_size_mode
{
	ABYSSAL_TEXTURE_SIZE_FIXED = 0,  /**< Default: width x height of the description. */
	ABYSSAL_TEXTURE_SIZE_SWAPCHAIN,  /**< Render targets only (width = height = 0 in the description): the extent of
	                                      the swapchain. Recreated by the engine when the swapchain is recreated
	                                      with another extent (the device is idle then; binding sets naming it are
	                                      rewritten; contents undefined after it). Its memory is reserved like any
	                                      other creation, never forced (DESIGN-0003 A.1): when the new size is
	                                      refused (MEMORY_BUDGET_EXCEEDED_EXCEPTION) or fails, the texture is left
	                                      WITHOUT image (abyssal_engine_texture_status returns the status, a pass
	                                      naming it is refused with it, a binding set naming it cannot be bound:
	                                      GRAPHICS_RESOURCE_UNREADY_EXCEPTION) until the next recreation of the
	                                      swapchain; the application may free memory and recreate it. Before a
	                                      swapchain exists it has no image either (status RETURN_SUCCESS: created
	                                      with the swapchain). */
	ABYSSAL_TEXTURE_SIZE_COUNT       /**< Number of modes, not a mode. */
} abyssal_engine_texture_size_mode;

/** abyssal_engine_texture_desc.mip_levels: the full chain down to 1x1
 *  (floor(log2(max(width, height))) + 1 levels). */
#define ABYSSAL_TEXTURE_MIP_FULL_CHAIN 0u

/**
 * Description of a 2D texture (no Vulkan type). Valid description
 * (GRAPHICS_TEXTURE_EXCEPTION otherwise), checked in this order: format <
 * ABYSSAL_FORMAT_COUNT and not ABYSSAL_FORMAT_SWAPCHAIN; size_mode <
 * ABYSSAL_TEXTURE_SIZE_COUNT; usage not 0 with known bits only; FIXED: width
 * and height in [1, the maxImageDimension2D of the GPU] (checked on the
 * device; 16384 is accepted by the pure checks, 4096 is what every Vulkan
 * device supports), SWAPCHAIN: usage with RENDER_TARGET and width = height =
 * 0; mip_levels ABYSSAL_TEXTURE_MIP_FULL_CHAIN or 1 .. the full chain;
 * generate_mips 0 or 1, 1 only with more than one level; a RENDER_TARGET
 * texture has mip_levels = 1, generate_mips = 0 and no initial_data.
 * Not supported (GRAPHICS_TEXTURE_UNSUPPORTED_EXCEPTION): a depth format
 * without RENDER_TARGET or with SAMPLED (depth targets cannot be sampled
 * yet). On the device (GRAPHICS_TEXTURE_UNSUPPORTED_EXCEPTION): a format the
 * GPU cannot sample (SAMPLED) or render to (RENDER_TARGET: colour or depth
 * attachment feature), generate_mips on a format without linear filtering or
 * blit support.
 */
typedef struct abyssal_engine_texture_desc
{
	abyssal_engine_format format;  /**< Pixel format. */
	uint32_t width;                /**< Pixels of level 0. */
	uint32_t height;               /**< Pixels of level 0. */
	uint32_t mip_levels;           /**< Levels (ABYSSAL_TEXTURE_MIP_FULL_CHAIN = all). Level n is max(1, size >> n). */
	uint32_t usage;                /**< ABYSSAL_TEXTURE_USAGE_* mask. */
	uint32_t generate_mips;        /**< 1 = levels 1.. are computed by the GPU (linear blits, each level from the
	                                    previous one) after every upload of level 0. 0 = each level holds what the
	                                    application uploads (undefined until then). */
	const void* initial_data;      /**< Optional: level 0, width x height texels, rows tightly packed (no padding),
	                                    copied at creation (the host may free it on return). NULL: contents
	                                    undefined until abyssal_engine_update_texture. */
	const char* debug_name;        /**< Optional, copied: named in the leak report at destroy. */
	abyssal_engine_texture_size_mode size_mode; /**< FIXED (default) or SWAPCHAIN (render targets, API v14). */
} abyssal_engine_texture_desc;

/** Part of one mip level written by abyssal_engine_update_texture. */
typedef struct abyssal_engine_texture_region
{
	uint32_t mip_level;  /**< Level written (< the level count). */
	uint32_t x, y;       /**< Top-left texel of the region in that level. */
	uint32_t width;      /**< Texels, > 0, x + width <= level width. */
	uint32_t height;     /**< Texels, > 0, y + height <= level height. */
} abyssal_engine_texture_region;

/**
 * [engine thread, outside an acquired frame: IDLE, or inside the update
 * phase of a frame]
 * Create a texture through the central resource lifecycle (as buffers):
 * validate, take a slot (pool grown on demand), then, when the graphics
 * device exists, check the format against the GPU, create the image (optimal
 * tiling, one sampled view of every level), allocate its memory from the
 * engine GPU allocator (GPU category: the size the driver requires, every
 * level and padding included, checked against the budgets BEFORE the memory
 * is allocated) and stage initial_data (STAGING category, released once the
 * copy is done): the copy, the mip generation and the transition to the
 * shader-read layout are recorded at the head of the next frame, before its
 * passes (a texture without initial_data gets the layout transition alone).
 * Before the first ABYSSAL_EV_SURFACE_CREATED (no device, e.g. in app->init)
 * the handle is returned at once: the GPU category reserves the uncompressed
 * size of every level (an estimate replaced by the driver size later) and the
 * data is kept in a CPU copy (STAGING); the image is created with the device
 * (a later failure leaves the texture unusable: abyssal_engine_texture_status
 * returns it, a binding set naming it fails, ERROR log).
 * Errors: NULL_POINTER_EXCEPTION, ENGINE_STATE_EXCEPTION, ENGINE_THREAD_EXCEPTION,
 * GRAPHICS_TEXTURE_EXCEPTION, GRAPHICS_TEXTURE_UNSUPPORTED_EXCEPTION,
 * MEMORY_BUDGET_EXCEEDED_EXCEPTION (after the reclaimers, detail in
 * abyssal_engine_last_memory_failure), MEMORY_ALLOCATION_EXCEPTION,
 * GPU_OUT_OF_MEMORY_EXCEPTION. On error *out is { 0 } and nothing is kept.
 */
abyssal_engine_status abyssal_engine_create_texture(abyssal_engine* engine, const abyssal_engine_texture_desc* desc,
                                                    abyssal_engine_texture* out);

/**
 * [engine thread, any state, even inside a pass] Destroy a texture. DEFERRED
 * like buffers: the handle is invalid at once (binding sets naming it can no
 * longer be bound: RESOURCE_INVALID_HANDLE_EXCEPTION; a binding set bound in
 * the current pass that names it makes the next draw fail the same way;
 * commands already recorded stay valid); its image, view and memory are
 * released once the GPU finished every frame that may use them. Its pending
 * uploads are dropped. Never waits, never allocates. Errors:
 * NULL_POINTER_EXCEPTION, ENGINE_STATE_EXCEPTION (destroyed engine),
 * ENGINE_THREAD_EXCEPTION, RESOURCE_INVALID_HANDLE_EXCEPTION. Textures still
 * alive at abyssal_engine_destroy are destroyed there (one WARNING each, with
 * the debug name).
 */
abyssal_engine_status abyssal_engine_destroy_texture(abyssal_engine* engine, abyssal_engine_texture texture);

/**
 * [engine thread, outside an acquired frame: IDLE or update phase]
 * Write texels into one mip level: region NULL = the whole level 0; data =
 * region width x height texels, rows tightly packed. The bytes are staged now
 * (STAGING, creation path: allocates) and copied at the head of the next
 * recorded frame (draws of frames already submitted do not see them); when
 * the texture generates its mips and level 0 is written, the chain is
 * regenerated after the copy. Before the device exists the bytes are kept in
 * a CPU copy and applied with the creation. Errors: NULL_POINTER_EXCEPTION
 * (data), ENGINE_STATE_EXCEPTION, ENGINE_THREAD_EXCEPTION,
 * RESOURCE_INVALID_HANDLE_EXCEPTION, GRAPHICS_TEXTURE_UNSUPPORTED_EXCEPTION
 * (a RENDER_TARGET texture: written by passes only), GRAPHICS_TEXTURE_EXCEPTION (region),
 * GRAPHICS_RESOURCE_UNREADY_EXCEPTION (its creation on the device failed),
 * MEMORY_BUDGET_EXCEEDED_EXCEPTION, MEMORY_ALLOCATION_EXCEPTION,
 * GPU_OUT_OF_MEMORY_EXCEPTION. On error nothing is queued.
 */
abyssal_engine_status abyssal_engine_update_texture(abyssal_engine* engine, abyssal_engine_texture texture,
                                                    const abyssal_engine_texture_region* region, const void* data);

/** [engine thread] Usability of a texture: RETURN_SUCCESS when its image
 *  exists or will be created with the device, the status of its failed
 *  creation on the device otherwise, RESOURCE_INVALID_HANDLE_EXCEPTION for an
 *  invalid handle, NULL_POINTER_EXCEPTION, ENGINE_THREAD_EXCEPTION. No allocation. */
abyssal_engine_status abyssal_engine_texture_status(const abyssal_engine* engine, abyssal_engine_texture texture);

/** Texel filter of a sampler. Value 0 is LINEAR. */
typedef enum abyssal_engine_filter
{
	ABYSSAL_FILTER_LINEAR = 0,  /**< Default: bilinear. */
	ABYSSAL_FILTER_NEAREST,     /**< Nearest texel. */
	ABYSSAL_FILTER_COUNT        /**< Number of filters, not a filter. */
} abyssal_engine_filter;

/** Filter between mip levels. Value 0 is LINEAR. */
typedef enum abyssal_engine_mipmap_mode
{
	ABYSSAL_MIPMAP_MODE_LINEAR = 0,  /**< Default: blend the two nearest levels. */
	ABYSSAL_MIPMAP_MODE_NEAREST,     /**< Nearest level. */
	ABYSSAL_MIPMAP_MODE_COUNT        /**< Number of modes, not a mode. */
} abyssal_engine_mipmap_mode;

/** Texture coordinates outside [0, 1]. Value 0 is REPEAT. No border colour mode. */
typedef enum abyssal_engine_address_mode
{
	ABYSSAL_ADDRESS_MODE_REPEAT = 0,       /**< Default: tiled. */
	ABYSSAL_ADDRESS_MODE_MIRRORED_REPEAT,  /**< Tiled, every other tile mirrored. */
	ABYSSAL_ADDRESS_MODE_CLAMP_TO_EDGE,    /**< Edge texels repeated. */
	ABYSSAL_ADDRESS_MODE_COUNT             /**< Number of modes, not a mode. */
} abyssal_engine_address_mode;

/**
 * Description of a sampler (how shaders read a texture). All zero = linear
 * filtering and mipmapping, repeat, no anisotropy, every level. Valid
 * description (GRAPHICS_SAMPLER_EXCEPTION otherwise): enums below their
 * COUNT; every float finite; max_anisotropy 0 or >= 1 (0 and 1 = off);
 * min_lod >= 0; max_lod 0 (= no upper clamp) or >= min_lod; |mip_lod_bias| <=
 * 2 (the maxSamplerLodBias every device supports). On the device: an
 * anisotropy above 1 needs the samplerAnisotropy feature (enabled only when
 * the GPU has it) and is clamped to its maxSamplerAnisotropy; without the
 * feature it is GRAPHICS_SAMPLER_UNSUPPORTED_EXCEPTION (the description itself
 * is valid).
 */
typedef struct abyssal_engine_sampler_desc
{
	abyssal_engine_filter mag_filter;        /**< Magnification. */
	abyssal_engine_filter min_filter;        /**< Minification. */
	abyssal_engine_mipmap_mode mipmap_mode;
	abyssal_engine_address_mode address_u;
	abyssal_engine_address_mode address_v;
	abyssal_engine_address_mode address_w;
	float max_anisotropy;                    /**< 0 or 1 = off; > 1 = anisotropic filtering. */
	float min_lod;                           /**< Lowest level used (>= 0). */
	float max_lod;                           /**< Highest level used; 0 = no clamp (every level). */
	float mip_lod_bias;                      /**< Added to the computed level, in [-2, 2]. */
	const char* debug_name;                  /**< Optional, copied: named in the leak report at destroy. */
} abyssal_engine_sampler_desc;

/**
 * [engine thread, outside an acquired frame] Create a sampler (lifecycle of
 * the buffers: slot, Vulkan object now or with the device; HOST memory only,
 * no GPU memory is counted for a sampler). Errors: NULL_POINTER_EXCEPTION,
 * ENGINE_STATE_EXCEPTION, ENGINE_THREAD_EXCEPTION, GRAPHICS_SAMPLER_EXCEPTION,
 * GRAPHICS_SAMPLER_UNSUPPORTED_EXCEPTION (max_anisotropy above 1 on a device
 * without samplerAnisotropy: checked here when the device exists, else when
 * it is created, then returned by abyssal_engine_sampler_status),
 * MEMORY_BUDGET_EXCEEDED_EXCEPTION, MEMORY_ALLOCATION_EXCEPTION,
 * GPU_OUT_OF_MEMORY_EXCEPTION. On error *out is { 0 } and nothing is kept.
 */
abyssal_engine_status abyssal_engine_create_sampler(abyssal_engine* engine, const abyssal_engine_sampler_desc* desc,
                                                    abyssal_engine_sampler* out);

/** [engine thread, any state] Destroy a sampler: deferred like textures (same
 *  rules and errors). Leaked samplers are destroyed by abyssal_engine_destroy
 *  (one WARNING each). */
abyssal_engine_status abyssal_engine_destroy_sampler(abyssal_engine* engine, abyssal_engine_sampler sampler);

/** [engine thread] Usability of a sampler (as abyssal_engine_texture_status). */
abyssal_engine_status abyssal_engine_sampler_status(const abyssal_engine* engine, abyssal_engine_sampler sampler);

/**
 * One descriptor of a binding set: array element array_element of binding
 * `binding` of the set layout. Which resource fields are read depends on the
 * descriptor type of the binding (the others must be { 0 } / 0):
 *   - UNIFORM_BUFFER, STORAGE_BUFFER: buffer (with ABYSSAL_BUFFER_USAGE_UNIFORM /
 *     _STORAGE, update rate STATIC), offset (multiple of the GPU
 *     min*BufferOffsetAlignment), range (> 0, offset + range <= buffer size,
 *     <= the GPU max*BufferRange);
 *   - UNIFORM_BUFFER_DYNAMIC: buffer as above (STATIC or DYNAMIC update rate:
 *     the engine adds the offset of the frame copy of a DYNAMIC buffer), or
 *     buffer { 0 } = THE TRANSIENT UNIFORM RING (offset must be 0); range =
 *     bytes the shader reads from each dynamic offset;
 *   - SAMPLED_IMAGE: texture (ABYSSAL_TEXTURE_USAGE_SAMPLED);
 *   - SAMPLER: sampler;
 *   - COMBINED_IMAGE_SAMPLER: texture and sampler.
 * STORAGE_IMAGE bindings are declared but not supported yet (no storage
 * texture): a layout with one cannot get a binding set
 * (GRAPHICS_BINDING_SET_EXCEPTION).
 */
typedef struct abyssal_engine_binding_set_entry
{
	uint32_t binding;                /**< Binding number of the layout. */
	uint32_t array_element;          /**< < the count of that binding. */
	abyssal_engine_buffer buffer;    /**< Buffer types ({ 0 } + UNIFORM_BUFFER_DYNAMIC = the transient ring). */
	uint64_t offset;                 /**< Buffer types: byte offset of the bound range. */
	uint64_t range;                  /**< Buffer types: bytes of the bound range. */
	abyssal_engine_texture texture;  /**< SAMPLED_IMAGE, COMBINED_IMAGE_SAMPLER. */
	abyssal_engine_sampler sampler;  /**< SAMPLER, COMBINED_IMAGE_SAMPLER. */
} abyssal_engine_binding_set_entry;

/**
 * Description of a binding set: the resources one descriptor set of a
 * pipeline layout gives to the shaders (= a Vulkan descriptor set, neutral
 * name). Its LAYOUT is either given explicitly (layout not NULL: pipeline
 * must be { 0 }) or taken from set set_index of the layout of a pipeline
 * (layout NULL: a live pipeline, set_index < its set_layout_count). The engine
 * keeps ONE set layout per distinct content (bindings compared after sorting
 * by binding number): equal layouts declared by several pipelines and binding
 * sets share it, so a binding set is compatible with every pipeline whose set
 * set_index has the same content (and, as Vulkan requires, the same push
 * constant ranges and lower sets when bound together).
 * Valid description (GRAPHICS_BINDING_SET_EXCEPTION otherwise): the layout is
 * valid (rules of abyssal_engine_pipeline_layout_desc for one set) and has no
 * STORAGE_IMAGE binding; entries not NULL when entry_count > 0; exactly one
 * entry per descriptor (binding, array_element) of the layout, in any order;
 * each entry valid for its type (abyssal_engine_binding_set_entry); updatable
 * 0 or 1. Handles that are not live give RESOURCE_INVALID_HANDLE_EXCEPTION;
 * a resource whose creation on the device failed gives
 * GRAPHICS_RESOURCE_UNREADY_EXCEPTION.
 */
typedef struct abyssal_engine_binding_set_desc
{
	const abyssal_engine_descriptor_set_layout_desc* layout; /**< Explicit layout, or NULL (layout of the pipeline set). */
	abyssal_engine_graphics_pipeline pipeline;  /**< With layout NULL: pipeline whose set set_index gives the layout. */
	uint32_t set_index;                         /**< With layout NULL: set number in that pipeline layout. */
	const abyssal_engine_binding_set_entry* entries; /**< One per descriptor of the layout. */
	uint32_t entry_count;
	uint32_t updatable;                         /**< 0 = immutable; 1 = abyssal_engine_update_binding_set allowed. */
	const char* debug_name;                     /**< Optional, copied: named in the leak report at destroy. */
} abyssal_engine_binding_set_desc;

/**
 * [engine thread, outside an acquired frame] Create a binding set: validate,
 * resolve its layout in the engine set layout cache (shared by content,
 * reference counted), take a slot, copy the entries (HOST) and, when the
 * device exists, allocate its descriptor set from the engine descriptor pools
 * (EXTENSIBLE: a new pool is created when none has room, there is no fixed
 * capacity; pools are reclaimed when empty, the engine keeps one empty pool)
 * and write the descriptors. Before the device exists the descriptor set is
 * written with the device. The set keeps NO reference on its resources:
 * destroying a buffer, texture or sampler it names makes the binding set
 * unusable (binding it fails with RESOURCE_INVALID_HANDLE_EXCEPTION) until it
 * is updated (updatable sets) or destroyed. Errors: NULL_POINTER_EXCEPTION,
 * ENGINE_STATE_EXCEPTION, ENGINE_THREAD_EXCEPTION,
 * GRAPHICS_BINDING_SET_EXCEPTION,
 * GRAPHICS_SHADER_STAGE_UNSUPPORTED_EXCEPTION (a stage of the layout the engine
 * cannot build yet), GRAPHICS_PIPELINE_HANDLE_EXCEPTION (layout
 * taken from an invalid pipeline), RESOURCE_INVALID_HANDLE_EXCEPTION,
 * GRAPHICS_RESOURCE_UNREADY_EXCEPTION, GRAPHICS_BUFFER_UNREADY_EXCEPTION,
 * MEMORY_BUDGET_EXCEEDED_EXCEPTION, MEMORY_ALLOCATION_EXCEPTION,
 * GPU_OUT_OF_MEMORY_EXCEPTION (descriptor pool or set allocation). On error
 * *out is { 0 } and nothing is kept.
 */
abyssal_engine_status abyssal_engine_create_binding_set(abyssal_engine* engine, const abyssal_engine_binding_set_desc* desc,
                                                        abyssal_engine_binding_set* out);

/**
 * [engine thread, outside an acquired frame] Replace EVERY entry of an
 * updatable binding set (same rules as the creation, entries for the same
 * layout). Frames in flight keep reading the previous descriptors: the engine
 * writes a new descriptor set (creation path) and retires the old one by
 * frame serial. Errors: those of abyssal_engine_create_binding_set, plus
 * RESOURCE_INVALID_HANDLE_EXCEPTION (set) and GRAPHICS_BINDING_SET_EXCEPTION
 * for an immutable set. On error the set keeps its previous entries.
 */
abyssal_engine_status abyssal_engine_update_binding_set(abyssal_engine* engine, abyssal_engine_binding_set set,
                                                        const abyssal_engine_binding_set_entry* entries, uint32_t entry_count);

/** [engine thread, any state] Destroy a binding set: deferred (its descriptor
 *  set is freed once the GPU finished with it), handle invalid at once, the
 *  set layout reference released. Errors and leak report as textures. */
abyssal_engine_status abyssal_engine_destroy_binding_set(abyssal_engine* engine, abyssal_engine_binding_set set);

/** [engine thread] Usability of a binding set: RETURN_SUCCESS when it can be
 *  bound, RESOURCE_INVALID_HANDLE_EXCEPTION (invalid handle, or a resource it
 *  names was destroyed), the status of its failed creation on the device
 *  otherwise, NULL_POINTER_EXCEPTION, ENGINE_THREAD_EXCEPTION. No allocation. */
abyssal_engine_status abyssal_engine_binding_set_status(const abyssal_engine* engine, abyssal_engine_binding_set set);

/**
 * [engine thread, IDLE] Make every segment of the transient uniform ring at
 * least bytes_per_segment bytes now (creation path: allocates, counted in
 * STAGING, refusable), so that no growth happens later in the frames (e.g.
 * when a level is loaded). Smaller or equal to the current size: no effect.
 * Before the device exists the reservation is counted and applied with the
 * device. Errors: NULL_POINTER_EXCEPTION, ENGINE_STATE_EXCEPTION (not IDLE),
 * ENGINE_THREAD_EXCEPTION, TRANSIENT_RING_EXHAUSTED_EXCEPTION (above
 * config.transient_ring_max_bytes), MEMORY_BUDGET_EXCEEDED_EXCEPTION,
 * MEMORY_ALLOCATION_EXCEPTION, GPU_OUT_OF_MEMORY_EXCEPTION (the previous ring
 * is kept).
 */
abyssal_engine_status abyssal_engine_reserve_transient(abyssal_engine* engine, uint64_t bytes_per_segment);

/* ------------------------------------------------------------------ */
/* Memory policy: statistics, budgets, refusals, reclaimers (API v12)  */
/* ------------------------------------------------------------------ */

/*
 * Refusal sequence of a creation call in the CONTROLLED policy
 * (create_graphics_pipeline, create_buffer, update_buffer of a STATIC buffer;
 * add_memory_reclaimer is refused at step 1 without the next steps):
 *   1. the request is refused before anything is allocated; the call rolls
 *      back whatever it had done (nothing kept);
 *   2. the reclaimers run once each, in registration order, with the detail;
 *   3. destroyed resources still waiting for the GPU are released: the engine
 *      waits for the device when any is queued (creation path only, never
 *      inside an acquired frame);
 *   4. the call is retried once; a second refusal is final:
 *      MEMORY_BUDGET_EXCEEDED_EXCEPTION, refusals + 1, detail kept for
 *      abyssal_engine_last_memory_failure, one WARNING log line.
 * Statistics after a final refusal equal the ones before the call except the
 * refusal counters, the failure detail and what the reclaimers released.
 * FREE never refuses (and never calls the reclaimers).
 */

/**
 * [engine thread, any state] Fill stats with the memory statistics of the
 * instance: logical bytes per category (current, peak, budget,
 * pending_release, infrastructure part, counters), totals, the over-budget
 * state and the physical device memory apart. Never allocates (usable on the
 * frame path). Errors: NULL_POINTER_EXCEPTION, ENGINE_STATE_EXCEPTION
 * (destroyed engine), ENGINE_THREAD_EXCEPTION.
 */
abyssal_engine_status abyssal_engine_get_memory_stats(const abyssal_engine* engine, abyssal_engine_memory_stats* stats);

/** [engine thread, any state] Every logical peak (categories, infrastructure,
 *  total) back to its current value. Errors as abyssal_engine_get_memory_stats. */
abyssal_engine_status abyssal_engine_reset_memory_peaks(abyssal_engine* engine);

/**
 * [engine thread, any state] Change the budget of a category at run time
 * (bytes; 0 or ABYSSAL_MEMORY_UNLIMITED = no ceiling). Lowering it below the
 * current use frees NOTHING by itself: existing resources stay, later
 * requests of that category are refused, the over-budget episode is reported
 * (overrun_episodes, over_budget_mask, WARNING) and the reclaimers are called
 * once with a detail whose requested is 0. Raising it accepts later requests
 * again. In FREE the value is stored and reported only.
 * Errors: NULL_POINTER_EXCEPTION, ENGINE_STATE_EXCEPTION, ENGINE_THREAD_EXCEPTION,
 * INVALID_PARAMETER_EXCEPTION (category >= ABYSSAL_MEMORY_CATEGORY_COUNT).
 */
abyssal_engine_status abyssal_engine_set_memory_budget(abyssal_engine* engine, abyssal_engine_memory_category category,
                                                       uint64_t bytes);

/** [engine thread, any state] Same as abyssal_engine_set_memory_budget for
 *  config.memory.total_budget (the sum of the logical bytes of all categories). */
abyssal_engine_status abyssal_engine_set_memory_total_budget(abyssal_engine* engine, uint64_t bytes);

/**
 * [engine thread, any state] Detail of the last refused (budget) or failed
 * (host allocator, driver) memory request of the instance: which category,
 * how many logical bytes were requested, how many were used, which ceiling
 * refused. reason ABYSSAL_MEMORY_FAILURE_NONE when there was none. sequence
 * changes on every new failure. Errors as abyssal_engine_get_memory_stats.
 */
abyssal_engine_status abyssal_engine_last_memory_failure(const abyssal_engine* engine,
                                                         abyssal_engine_memory_failure* failure);

/**
 * [engine thread, outside a pass] Register a reclaimer (see the refusal
 * sequence above). The same (reclaimer, user) pair twice is
 * INVALID_PARAMETER_EXCEPTION. Its record is HOST memory (counted, refusable).
 * Errors: NULL_POINTER_EXCEPTION (engine or reclaimer), ENGINE_STATE_EXCEPTION,
 * ENGINE_THREAD_EXCEPTION, INVALID_PARAMETER_EXCEPTION,
 * MEMORY_BUDGET_EXCEEDED_EXCEPTION, MEMORY_ALLOCATION_EXCEPTION.
 */
abyssal_engine_status abyssal_engine_add_memory_reclaimer(abyssal_engine* engine, abyssal_engine_memory_reclaimer reclaimer,
                                                          void* user);

/**
 * [engine thread, any state, a reclaimer included] Unregister the pair
 * (reclaimer, user); it is never called again. Never allocates.
 * Errors: NULL_POINTER_EXCEPTION, ENGINE_STATE_EXCEPTION, ENGINE_THREAD_EXCEPTION,
 * INVALID_PARAMETER_EXCEPTION (pair not registered).
 */
abyssal_engine_status abyssal_engine_remove_memory_reclaimer(abyssal_engine* engine,
                                                             abyssal_engine_memory_reclaimer reclaimer, void* user);

/* ------------------------------------------------------------------ */
/* Frame primitives (application-driven mode)                          */
/* ------------------------------------------------------------------ */

/*
 * State machine of an instance: IDLE -> frame_begin -> UPDATING ->
 * frame_acquire -> ACQUIRED -> (pass_begin -> RECORDING -> pass_end ->
 * ACQUIRED)* -> frame_end -> IDLE. frame_acquire may be skipped
 * (UPDATING -> frame_end). A call out of sequence is refused with
 * ENGINE_STATE_EXCEPTION and has no effect (no GPU work). frame_end must be
 * called after EVERY successful frame_begin, rendered or not. The first
 * error of a frame (surface event, acquire, command, submit or present) is
 * kept and returned by frame_end; frame_begin and frame_acquire never leave
 * the frame unfinished. No call of this section allocates in steady state
 * (surface events and swapchain recreation are the documented exceptions).
 *
 * Typical application-driven loop:
 *
 *   for(;;) {
 *       abyssal_engine_frame_info fi;
 *       if(abyssal_engine_frame_begin(e, now_ns, events, n, &fi) != RETURN_SUCCESS) break;
 *       for(uint32_t s = 0; s < fi.steps; s++)
 *           game_step(&game, s == 0 ? fi.inputs : NULL, s == 0 ? fi.input_count : 0);
 *       abyssal_engine_acquired_frame* f; abyssal_engine_frame_skip skip;
 *       if(abyssal_engine_frame_acquire(e, &f, &skip) == RETURN_SUCCESS && skip == ABYSSAL_FRAME_RENDERED) {
 *           abyssal_engine_cmd* cmd;
 *           if(abyssal_engine_pass_begin(f, NULL, &cmd) == RETURN_SUCCESS) {
 *               abyssal_engine_cmd_bind_pipeline(cmd, game.pipeline);
 *               abyssal_engine_cmd_push_constants(cmd, ABYSSAL_SHADER_STAGE_BIT(ABYSSAL_SHADER_STAGE_VERTEX),
 *                                                 0, sizeof game.push, &game.push);
 *               abyssal_engine_cmd_draw(cmd, 3, 1, 0, 0);
 *               abyssal_engine_pass_end(cmd);
 *           }
 *       }
 *       abyssal_engine_frame_stats stats;
 *       if(abyssal_engine_frame_end(e, &stats) != RETURN_SUCCESS || fi.quit_requested) break;
 *   }
 */

/**
 * [engine thread, IDLE] Process events WITHOUT a frame: SURFACE_* -> surface
 * lifecycle (SURFACE_DESTROYED releases the swapchain and the VkSurfaceKHR
 * before returning: Android TERM_WINDOW), QUIT -> quit flag, input -> pending
 * queue of the next step. Same processing as frame_begin; the drops and the
 * surface change are reported by the next frame. Allocates only for surface
 * events. Errors: NULL_POINTER_EXCEPTION, ENGINE_STATE_EXCEPTION (inside a
 * frame), ENGINE_THREAD_EXCEPTION, the first error of an event (GRAPHICS_*,
 * INVALID_PARAMETER_EXCEPTION for SURFACE_CREATED on a headless host); the
 * other events are still processed.
 */
abyssal_engine_status abyssal_engine_handle_events(abyssal_engine* engine,
                                                   const abyssal_engine_event* events,
                                                   uint32_t event_count);

/**
 * [engine thread, IDLE] Open a frame: process the events (as
 * abyssal_engine_handle_events), advance the fixed timestep to now_ns
 * (0..max_steps_per_frame steps, interpolation factor), wait until the GPU
 * finished the previous use of this frame slot (when a device exists). info
 * (may be NULL) receives the result; the application simulates info->steps
 * steps, the inputs going to the first one.
 * Returns non-success ONLY when the frame is NOT opened (no frame_end then):
 * NULL_POINTER_EXCEPTION (events NULL with event_count > 0),
 * ENGINE_STATE_EXCEPTION (a frame is already open), ENGINE_THREAD_EXCEPTION.
 * An event or fence error opens the frame anyway and is returned by frame_end.
 */
abyssal_engine_status abyssal_engine_frame_begin(abyssal_engine* engine,
                                                 uint64_t now_ns,
                                                 const abyssal_engine_event* events,
                                                 uint32_t event_count,
                                                 abyssal_engine_frame_info* info);

/**
 * [engine thread, after frame_begin, at most once per frame] Acquire the next
 * swapchain image and begin recording, or report why the frame is skipped.
 * *skip receives the reason (ABYSSAL_FRAME_RENDERED = acquired); *frame the
 * acquired frame (valid until frame_end), NULL when skipped. Swapchain out of
 * date: recreated now (creation path), skip = SWAPCHAIN_RECREATED.
 * Errors: NULL_POINTER_EXCEPTION, ENGINE_STATE_EXCEPTION, ENGINE_THREAD_EXCEPTION
 * (nothing done); GRAPHICS_SURFACE_EXCEPTION, GRAPHICS_DEVICE_LOST_EXCEPTION,
 * GRAPHICS_RENDER_EXCEPTION or a swapchain recreation status (skip = ERROR;
 * also returned by frame_end).
 */
abyssal_engine_status abyssal_engine_frame_acquire(abyssal_engine* engine,
                                                   abyssal_engine_acquired_frame** frame,
                                                   abyssal_engine_frame_skip* skip);

/** [engine thread] Size in pixels of the acquired image (the default pass
 *  target), e.g. for an aspect ratio. 0x0 for NULL or a frame that ended. */
void abyssal_engine_frame_extent(const abyssal_engine_acquired_frame* frame, uint32_t* width_px, uint32_t* height_px);

/** What a pass does with a target before drawing. */
typedef enum abyssal_engine_load_op
{
	ABYSSAL_LOAD_CLEAR = 0,  /**< Cleared to the clear value. */
	ABYSSAL_LOAD_KEEP,       /**< Previous content kept (what earlier passes wrote; undefined for the swapchain
	                              image before the first pass of the frame, and for a new render target). */
	ABYSSAL_LOAD_DONT_CARE,  /**< Content undefined (every pixel will be drawn). */
	ABYSSAL_LOAD_COUNT       /**< Number of operations, not an operation. */
} abyssal_engine_load_op;

/** What a pass does with a target after drawing. */
typedef enum abyssal_engine_store_op
{
	ABYSSAL_STORE_KEEP = 0,  /**< Stored (required for the swapchain image, which is presented). */
	ABYSSAL_STORE_DONT_CARE, /**< Discarded after the pass (e.g. a depth buffer used by this pass only). */
	ABYSSAL_STORE_COUNT      /**< Number of operations, not an operation. */
} abyssal_engine_store_op;

/** One colour target of a pass. */
typedef struct abyssal_engine_color_target
{
	abyssal_engine_texture texture;  /**< { 0 } = the swapchain image of the frame; else a RENDER_TARGET texture of a
	                                      colour format. */
	abyssal_engine_load_op load;
	abyssal_engine_store_op store;
	float clear[4];                  /**< RGBA clear value when load == ABYSSAL_LOAD_CLEAR. */
} abyssal_engine_color_target;

/** Depth target of a pass (API v14). */
typedef struct abyssal_engine_depth_target
{
	abyssal_engine_texture texture;  /**< A RENDER_TARGET texture of a depth format (never { 0 }). */
	abyssal_engine_load_op load;     /**< Depth (and stencil) aspect. */
	abyssal_engine_store_op store;
	float clear_depth;               /**< In [0, 1] when load == ABYSSAL_LOAD_CLEAR (1 = far for a LESS test). */
	uint32_t clear_stencil;          /**< Stencil clear value (D24_UNORM_S8_UINT), low 8 bits used. */
} abyssal_engine_depth_target;

/**
 * Targets of a pass ("a pass" = targets + commands; no render pass, subpass,
 * layout or framebuffer concept). NULL pass description = the swapchain image
 * cleared to opaque black. Rules (GRAPHICS_PASS_EXCEPTION unless noted),
 * checked in this order by pass_begin:
 *   - color_count <= ABYSSAL_ENGINE_MAX_COLOR_ATTACHMENTS, colors not NULL
 *     when color_count > 0, at least one target (a colour or the depth);
 *   - each operation below its COUNT; clear_depth in [0, 1] when cleared;
 *   - at most one swapchain colour target ({ 0 }), stored with STORE_KEEP;
 *   - each named texture valid (RESOURCE_INVALID_HANDLE_EXCEPTION), with its
 *     image (GRAPHICS_RESOURCE_UNREADY_EXCEPTION, or the status that left a
 *     swapchain-sized target without image, e.g.
 *     MEMORY_BUDGET_EXCEEDED_EXCEPTION), usage RENDER_TARGET, a colour
 *     format for colours and a depth format for the depth, not named twice;
 *   - every target of the same size (the swapchain image size when it is
 *     one of them); color_count <= the GPU maxColorAttachments.
 * The engine moves each target to its attachment layout before the pass
 * (barrier after the earlier passes that wrote or sampled it) and, at
 * pass_end, every SAMPLED colour render target to the shader-read layout, so
 * a later pass can sample it through a binding set; a binding set naming a
 * target of the open pass cannot be bound in it
 * (GRAPHICS_PASS_TARGET_SAMPLED_EXCEPTION). Passes run in submission order.
 */
typedef struct abyssal_engine_pass_desc
{
	const abyssal_engine_color_target* colors;  /**< color_count targets (fragment output locations 0..). */
	uint32_t color_count;
	const abyssal_engine_depth_target* depth;   /**< NULL = no depth target. */
} abyssal_engine_pass_desc;

/**
 * [engine thread, acquired frame, no pass open] Begin a pass on frame
 * (pass NULL = swapchain image cleared to black) and give its command
 * encoder in *cmd (valid until pass_end). The viewport and the scissor are
 * set to the whole target. One pass at a time; several passes per frame are
 * allowed, recorded and executed in call order. frame_end records a black
 * clear pass when the frame recorded none on the swapchain image (the
 * acquired image must be presented). The first use of a new combination of
 * targets creates its backend objects (render pass, framebuffer: HOST
 * memory, refusable; documented creation-path exception like a swapchain
 * recreation); the following frames reuse them (no allocation).
 * Errors (nothing recorded, *cmd NULL): NULL_POINTER_EXCEPTION,
 * ENGINE_STATE_EXCEPTION (frame not acquired or already ended, pass already
 * open), ENGINE_THREAD_EXCEPTION, GRAPHICS_PASS_EXCEPTION and the target
 * statuses of abyssal_engine_pass_desc, MEMORY_BUDGET_EXCEEDED_EXCEPTION /
 * MEMORY_ALLOCATION_EXCEPTION (backend objects of a new combination),
 * GRAPHICS_RENDER_EXCEPTION (their creation failed).
 */
abyssal_engine_status abyssal_engine_pass_begin(abyssal_engine_acquired_frame* frame,
                                                const abyssal_engine_pass_desc* pass,
                                                abyssal_engine_cmd** cmd);

/**
 * [engine thread, open pass] End the pass. Returns the FIRST command error of
 * the pass (the following commands of the pass had no effect), RETURN_SUCCESS
 * when every command was valid; the error is also kept for frame_end and the
 * frame stats (command_error, command_error_index).
 * Errors: NULL_POINTER_EXCEPTION, ENGINE_STATE_EXCEPTION (pass not open),
 * ENGINE_THREAD_EXCEPTION.
 */
abyssal_engine_status abyssal_engine_pass_end(abyssal_engine_cmd* cmd);

/**
 * [engine thread, after frame_begin] Close the frame: when an image was
 * acquired, end the recording (closing a pass left open and adding the
 * default clear pass if none was recorded), submit, present (recreate the
 * swapchain when SUBOPTIMAL / OUT_OF_DATE); release the inputs of the frame
 * when it had steps; fill stats (may be NULL). Returns the FIRST error of the
 * frame: event or fence error of frame_begin, acquire error, command error,
 * ENGINE_STATE_EXCEPTION for a pass left open or a command out of a pass,
 * submit or present error; RETURN_SUCCESS otherwise (skipped frames
 * included). The engine stays usable after any of them (e.g. a later
 * SURFACE_CREATED retries). Refused without a frame: ENGINE_STATE_EXCEPTION,
 * NULL_POINTER_EXCEPTION, ENGINE_THREAD_EXCEPTION (stats untouched).
 */
abyssal_engine_status abyssal_engine_frame_end(abyssal_engine* engine, abyssal_engine_frame_stats* stats);

/* ------------------------------------------------------------------ */
/* Command encoder [in a pass]                                         */
/* ------------------------------------------------------------------ */

/*
 * Commands return nothing: each is validated (integer comparisons, no
 * allocation) then translated at once (no command list). The FIRST invalid
 * command of a pass is kept with its index and returned by pass_end and
 * frame_end; the following commands of that pass have no effect. A command on
 * an encoder whose pass ended (or NULL) has no effect and makes frame_end
 * return ENGINE_STATE_EXCEPTION (or sets abyssal_engine_last_error when no
 * frame is open). Statuses: GRAPHICS_PIPELINE_HANDLE_EXCEPTION (invalid
 * pipeline handle), GRAPHICS_PIPELINE_UNBUILT_EXCEPTION (its build failed),
 * RESOURCE_INVALID_HANDLE_EXCEPTION (invalid buffer handle, or a bound buffer
 * destroyed during the pass), GRAPHICS_BUFFER_UNREADY_EXCEPTION (buffer
 * without GPU storage), GRAPHICS_VERTEX_BINDING_EXCEPTION (vertex / index
 * buffer rules below), GRAPHICS_COMMAND_EXCEPTION (any other rule below),
 * ENGINE_THREAD_EXCEPTION. The bindings (pipeline, vertex and index buffers)
 * belong to the pass: a new pass starts with nothing bound.
 */

/** Bind a graphics pipeline for the next push constants and draws. Its
 *  attachments must match the targets of the pass (formats in order, depth
 *  format, one sample): GRAPHICS_PASS_INCOMPATIBLE_EXCEPTION otherwise, so
 *  no draw of the pass can use an incompatible pipeline. */
void abyssal_engine_cmd_bind_pipeline(abyssal_engine_cmd* cmd, abyssal_engine_graphics_pipeline pipeline);

/** Set push constant bytes [offset, offset + size) for the stages of
 *  stage_flags, read from data, with the layout of the bound pipeline.
 *  Rules (Vulkan's): a pipeline is bound; data not NULL; stage_flags not 0,
 *  only stage bits; offset and size multiples of 4, size > 0, offset + size
 *  <= ABYSSAL_ENGINE_MAX_PUSH_CONSTANT_BYTES; every byte is covered, for every
 *  stage of stage_flags, by a range of the layout with that stage; every
 *  range of the layout that overlaps the bytes has all its stages in
 *  stage_flags. */
void abyssal_engine_cmd_push_constants(abyssal_engine_cmd* cmd, uint32_t stage_flags,
                                       uint32_t offset, uint32_t size, const void* data);

/** Viewport (pixels, origin top-left, depth range [0, 1]): width and height
 *  > 0, every value finite. pass_begin sets it to the whole target. */
void abyssal_engine_cmd_set_viewport(abyssal_engine_cmd* cmd, float x, float y, float width, float height);

/** Scissor rectangle (pixels): x, y >= 0, x + width and y + height <= INT32_MAX.
 *  pass_begin sets it to the whole target. */
void abyssal_engine_cmd_set_scissor(abyssal_engine_cmd* cmd, int32_t x, int32_t y, uint32_t width, uint32_t height);

/** Draw vertex_count vertices x instance_count instances with the bound
 *  pipeline. Every vertex buffer binding of the pipeline that an attribute
 *  reads must be bound (abyssal_engine_cmd_bind_vertex_buffers) and hold the
 *  elements the draw reads: offset + (last element) x stride + the end of its
 *  last attribute <= buffer size, last element = first_vertex + vertex_count
 *  - 1 (per-vertex bindings) or first_instance + instance_count - 1
 *  (per-instance bindings); GRAPHICS_VERTEX_BINDING_EXCEPTION otherwise. A
 *  count of 0 records nothing and is valid. */
void abyssal_engine_cmd_draw(abyssal_engine_cmd* cmd, uint32_t vertex_count, uint32_t instance_count,
                             uint32_t first_vertex, uint32_t first_instance);

/** Index format of an index buffer. */
typedef enum abyssal_engine_index_type
{
	ABYSSAL_INDEX_TYPE_UINT16 = 0,   /**< 2-byte indices. */
	ABYSSAL_INDEX_TYPE_UINT32,       /**< 4-byte indices. */
	ABYSSAL_INDEX_TYPE_COUNT         /**< Number of index types, not a type. */
} abyssal_engine_index_type;

/** Bind buffers[i] at offsets[i] to vertex buffer binding first_binding + i,
 *  for i < count. Rules (GRAPHICS_VERTEX_BINDING_EXCEPTION): buffers and
 *  offsets not NULL, count > 0, first_binding + count <=
 *  ABYSSAL_ENGINE_MAX_VERTEX_BINDINGS, each buffer has
 *  ABYSSAL_BUFFER_USAGE_VERTEX and offset < its size; each handle valid
 *  (RESOURCE_INVALID_HANDLE_EXCEPTION) and ready
 *  (GRAPHICS_BUFFER_UNREADY_EXCEPTION). May be called before or after
 *  bind_pipeline; the ranges are checked by each draw. */
void abyssal_engine_cmd_bind_vertex_buffers(abyssal_engine_cmd* cmd, uint32_t first_binding, uint32_t count,
                                            const abyssal_engine_buffer* buffers, const uint64_t* offsets);

/** Bind an index buffer for cmd_draw_indexed. Rules
 *  (GRAPHICS_VERTEX_BINDING_EXCEPTION): ABYSSAL_BUFFER_USAGE_INDEX, type <
 *  ABYSSAL_INDEX_TYPE_COUNT, offset a multiple of the index size and < the
 *  buffer size; handle valid (RESOURCE_INVALID_HANDLE_EXCEPTION) and ready
 *  (GRAPHICS_BUFFER_UNREADY_EXCEPTION). */
void abyssal_engine_cmd_bind_index_buffer(abyssal_engine_cmd* cmd, abyssal_engine_buffer buffer, uint64_t offset,
                                          abyssal_engine_index_type type);

/** Indexed draw: index_count indices from first_index of the bound index
 *  buffer, x instance_count instances, vertex_offset added to each index.
 *  Rules: a pipeline and an index buffer are bound, offset + (first_index +
 *  index_count) x index size <= index buffer size; every vertex buffer
 *  binding read by an attribute is bound, holds at least one element, and
 *  per-instance bindings hold the instances drawn
 *  (GRAPHICS_VERTEX_BINDING_EXCEPTION). The index VALUES are not read by the
 *  engine: indices that address vertices beyond the bound vertex buffers are
 *  the application's responsibility (undefined results, robustBufferAccess
 *  is not enabled). A count of 0 records nothing and is valid. */
void abyssal_engine_cmd_draw_indexed(abyssal_engine_cmd* cmd, uint32_t index_count, uint32_t instance_count,
                                     uint32_t first_index, int32_t vertex_offset, uint32_t first_instance);

/** Bind a binding set to set number set_index for the next draws, with the
 *  layout of the bound pipeline. dynamic_offsets = one byte offset per
 *  dynamic descriptor of the set (UNIFORM_BUFFER_DYNAMIC), in binding number
 *  order then array element order; dynamic_offset_count = their number (0 and
 *  NULL allowed when the set has none). Rules: a pipeline is bound
 *  (GRAPHICS_COMMAND_EXCEPTION, or GRAPHICS_PIPELINE_HANDLE_EXCEPTION if
 *  it was destroyed); set_index < the set_layout_count of its
 *  layout and the set's layout = that set layout (same content,
 *  GRAPHICS_BINDING_SET_INCOMPATIBLE_EXCEPTION); the handle is valid and every
 *  resource it names is alive (RESOURCE_INVALID_HANDLE_EXCEPTION) and it was
 *  written on the device (GRAPHICS_RESOURCE_UNREADY_EXCEPTION); offsets: count
 *  exact, each a multiple of the GPU minUniformBufferOffsetAlignment, entry
 *  offset + dynamic offset + range <= the buffer size (ring: the ring size)
 *  (GRAPHICS_BINDING_SET_INCOMPATIBLE_EXCEPTION). Sets bound earlier stay
 *  bound unless Vulkan's layout compatibility rules disturb them (a lower set
 *  bound with a layout not compatible for it, or a higher set whose layout is
 *  not compatible with this one). A draw needs, for every non-empty set of the
 *  bound pipeline layout, a binding set bound with a layout compatible for that
 *  set (GRAPHICS_BINDING_SET_INCOMPATIBLE_EXCEPTION otherwise; a set whose
 *  resource was destroyed meanwhile: RESOURCE_INVALID_HANDLE_EXCEPTION). */
void abyssal_engine_cmd_bind_binding_set(abyssal_engine_cmd* cmd, uint32_t set_index, abyssal_engine_binding_set set,
                                         uint32_t dynamic_offset_count, const uint32_t* dynamic_offsets);

/** Allocate size bytes (> 0) of per-frame uniform data in the TRANSIENT
 *  UNIFORM RING: *data receives a CPU pointer valid until frame_end (write the
 *  uniform block there), *dynamic_offset the offset to give to
 *  abyssal_engine_cmd_bind_binding_set for a ring entry (buffer { 0 },
 *  UNIFORM_BUFFER_DYNAMIC). Aligned on minUniformBufferOffsetAlignment. No
 *  allocation, no GPU wait: the ring has one segment per frame in flight,
 *  reset by frame_begin once the GPU finished with it. A request that does
 *  not fit the rest of the segment is REFUSED WHOLE (never truncated): *data
 *  NULL, TRANSIENT_RING_EXHAUSTED_EXCEPTION as the command error (first error
 *  of the pass); the ring grows at the next frame_begin to hold what this
 *  frame asked (abyssal_engine_frame_info.transient_status reports a growth
 *  refused by the budget, the driver or config.transient_ring_max_bytes;
 *  retried every growth_retry_frames frames or after a budget change).
 *  data and dynamic_offset not NULL, size > 0 (GRAPHICS_COMMAND_EXCEPTION); no ring
 *  (no device, ring creation refused): TRANSIENT_RING_EXHAUSTED_EXCEPTION. */
void abyssal_engine_cmd_transient_alloc(abyssal_engine_cmd* cmd, uint32_t size, void** data, uint32_t* dynamic_offset);

/** abyssal_engine_cmd_transient_alloc then copy size bytes of data into the
 *  allocation ("push" a uniform block): *dynamic_offset receives its offset.
 *  Same rules and errors (data NULL: GRAPHICS_COMMAND_EXCEPTION). */
void abyssal_engine_cmd_transient_uniform(abyssal_engine_cmd* cmd, uint32_t size, const void* data, uint32_t* dynamic_offset);

/* ------------------------------------------------------------------ */
/* Assets (API v15)                                                    */
/* ------------------------------------------------------------------ */

/*
 * The asset layer turns files of the host file source (config.assets) into
 * engine resources. It sits ABOVE the resource lifecycle: a load reads the
 * file, decodes it on the CPU and creates its resources with the same calls as
 * the application (create_texture, create_buffer), so validation, budgets,
 * refusals, deferred destruction and statistics apply unchanged.
 *   - Key: the path. Loading a path already loaded, or still cached, returns
 *     the same handle with one more reference without reading the file again;
 *     another type for that path is RESOURCE_TYPE_EXCEPTION.
 *   - References: load_asset and retain_asset add one, release_asset removes
 *     one. After its last release a handle is invalid for the caller
 *     (RESOURCE_INVALID_HANDLE_EXCEPTION) and the asset enters the cache: its
 *     resources stay alive so that a later load of the same path reuses them.
 *     The cache keeps at most cache_max_bytes; beyond, the oldest released
 *     assets are evicted. Eviction destroys their resources like destroy_*:
 *     deferred until the GPU finished the frames that used them, never waits.
 *   - Budget-aware eviction: in the CONTROLLED policy, when a creation is
 *     refused (step 1 of the refusal sequence, application calls included),
 *     the engine first evicts cached assets, oldest first, until the refused
 *     category (or the total) got the missing bytes back or the cache is
 *     empty, then calls the application's reclaimers. Assets with references
 *     are never evicted; resources the application created itself (render
 *     targets included) are never touched by the asset layer.
 *   - Ownership: the textures and buffers of an asset belong to it: destroy_*
 *     on them is refused (ENGINE_STATE_EXCEPTION). They stay valid while the
 *     caller holds a reference.
 *   - Synchronous: load_asset returns once the resources exist (their GPU
 *     upload is recorded at the head of the next frame, as for
 *     create_texture). No background thread, no asynchronous loading.
 *   - Formats (multi-byte values little-endian):
 *       TEXTURE: PNG (8 / 16-bit, every colour type; builds with the PNG
 *         codec, i.e. the PC library) -> ABYSSAL_FORMAT_RGBA8_SRGB with the
 *         full mip chain generated by the GPU; or the engine raw texture
 *         format (abyssal_engine_texture_file_header) in any sampled colour
 *         format. Builds without a PNG codec: ASSET_UNSUPPORTED_EXCEPTION.
 *       MESH: the engine raw mesh format (abyssal_engine_mesh_file_header):
 *         one STATIC vertex buffer and, with indices, one STATIC index buffer.
 *       SHADER: a SPIR-V module, validated and kept in host memory (HOST):
 *         give abyssal_engine_asset_bytes to a shader description.
 *       AUDIO: Ogg Vorbis, 1 or 2 channels -> interleaved signed 16-bit PCM
 *         in host memory counted in the AUDIO category (builds with the
 *         Vorbis codec, i.e. the PC library; elsewhere
 *         ASSET_UNSUPPORTED_EXCEPTION). Nothing plays it yet.
 *       DATA: the bytes of the file as they are (HOST).
 *   - Memory: the bookkeeping of the layer and every CPU payload come from the
 *     host allocator (HOST, AUDIO for PCM), counted and refusable like any
 *     creation; nothing is preallocated.
 *   - Leaks: assets still referenced at abyssal_engine_destroy are listed (one
 *     WARNING each, with the path and the reference count) and destroyed with
 *     the cached ones.
 */

/** Asset handle: slot index (low 32 bits) and generation (high 32 bits,
 *  never 0); id 0 is never valid. */
typedef struct abyssal_engine_asset
{
	uint64_t id;
} abyssal_engine_asset;

/** What an asset becomes. */
typedef enum abyssal_engine_asset_type
{
	ABYSSAL_ASSET_NONE = 0,     /**< Not a type (refused). */
	ABYSSAL_ASSET_TEXTURE,      /**< A sampled texture (abyssal_engine_asset_texture). */
	ABYSSAL_ASSET_MESH,         /**< Vertex (+ index) buffers (abyssal_engine_asset_mesh). */
	ABYSSAL_ASSET_SHADER,       /**< A validated SPIR-V module in host memory (abyssal_engine_asset_bytes). */
	ABYSSAL_ASSET_AUDIO,        /**< Decoded 16-bit PCM in host memory (abyssal_engine_asset_audio). */
	ABYSSAL_ASSET_DATA,         /**< The raw bytes of the file (abyssal_engine_asset_bytes). */
	ABYSSAL_ASSET_TYPE_COUNT    /**< Number of values, not a type. */
} abyssal_engine_asset_type;

/** Longest asset path accepted by abyssal_engine_load_asset, in bytes
 *  (terminating NUL excluded). */
#define ABYSSAL_ASSET_PATH_MAX 255u

/** abyssal_engine_texture_file_header.magic: "ATEX" read as a little-endian uint32. */
#define ABYSSAL_ASSET_TEXTURE_MAGIC 0x58455441u
/** abyssal_engine_mesh_file_header.magic: "AMSH" read as a little-endian uint32. */
#define ABYSSAL_ASSET_MESH_MAGIC 0x48534D41u
/** Version of both raw file formats. */
#define ABYSSAL_ASSET_FILE_VERSION 1u

/**
 * Engine raw texture file: this 32-byte header, then the texels of level 0
 * (width x height texels of the format, rows tightly packed, top row first)
 * and nothing after. Checked at load (RESOURCE_DECODE_EXCEPTION otherwise):
 * magic, version, reserved zero, exact file size; the description rules of
 * abyssal_engine_create_texture apply (format: a colour format that can be
 * sampled, size, mip levels).
 */
typedef struct abyssal_engine_texture_file_header
{
	uint32_t magic;        /**< ABYSSAL_ASSET_TEXTURE_MAGIC. */
	uint32_t version;      /**< ABYSSAL_ASSET_FILE_VERSION. */
	uint32_t format;       /**< abyssal_engine_format of the texels (a colour format, not SWAPCHAIN). */
	uint32_t width;        /**< Texels of level 0. */
	uint32_t height;       /**< Texels of level 0. */
	uint32_t mip_levels;   /**< 1 = level 0 only; ABYSSAL_TEXTURE_MIP_FULL_CHAIN (0) or n > 1 = levels generated by
	                            the GPU from level 0. */
	uint32_t reserved[2];  /**< 0. */
} abyssal_engine_texture_file_header;

/**
 * Engine raw mesh file: this 32-byte header, then vertex_count x
 * vertex_stride bytes of vertices, then index_count indices of index_type,
 * and nothing after. Checked at load (RESOURCE_DECODE_EXCEPTION otherwise):
 * magic, version, reserved zero, vertex_stride and vertex_count > 0,
 * index_type < ABYSSAL_INDEX_TYPE_COUNT, every index < vertex_count, exact
 * file size. The application describes the vertex layout in its pipeline.
 */
typedef struct abyssal_engine_mesh_file_header
{
	uint32_t magic;          /**< ABYSSAL_ASSET_MESH_MAGIC. */
	uint32_t version;        /**< ABYSSAL_ASSET_FILE_VERSION. */
	uint32_t vertex_stride;  /**< Bytes per vertex. */
	uint32_t vertex_count;   /**< Vertices. */
	uint32_t index_count;    /**< Indices (0 = not indexed: no index buffer). */
	uint32_t index_type;     /**< abyssal_engine_index_type of the indices (0 when index_count is 0). */
	uint32_t reserved[2];    /**< 0. */
} abyssal_engine_mesh_file_header;

/** What a MESH asset holds (abyssal_engine_asset_mesh). */
typedef struct abyssal_engine_mesh_asset
{
	abyssal_engine_buffer vertex_buffer;  /**< STATIC, ABYSSAL_BUFFER_USAGE_VERTEX, vertex_count x vertex_stride bytes. */
	abyssal_engine_buffer index_buffer;   /**< STATIC, ABYSSAL_BUFFER_USAGE_INDEX; { 0 } when index_count is 0. */
	uint32_t vertex_stride;               /**< Bytes per vertex. */
	uint32_t vertex_count;                /**< Vertices. */
	uint32_t index_count;                 /**< Indices (0 = draw with abyssal_engine_cmd_draw). */
	abyssal_engine_index_type index_type; /**< Type of the indices. */
} abyssal_engine_mesh_asset;

/** What an AUDIO asset holds (abyssal_engine_asset_audio). */
typedef struct abyssal_engine_audio_asset
{
	uint32_t channels;       /**< 1 or 2. */
	uint32_t sample_rate;    /**< Hz. */
	uint64_t frames;         /**< Samples per channel. */
	const int16_t* samples;  /**< frames x channels interleaved samples (left first), host byte order. */
} abyssal_engine_audio_asset;

/** Counters of the asset layer (abyssal_engine_get_asset_stats). */
typedef struct abyssal_engine_asset_stats
{
	uint32_t referenced;        /**< Assets with at least one reference. */
	uint32_t cached;            /**< Assets without reference kept in the cache. */
	uint64_t cached_bytes;      /**< Bytes counted for the cached assets (every category). */
	uint64_t cache_max_bytes;   /**< Current cache limit (ABYSSAL_MEMORY_UNLIMITED = none). */
	uint64_t loads;             /**< Files read and turned into an asset since create. */
	uint64_t reuses;            /**< load_asset calls served without reading (already loaded or cached). */
	uint64_t failures;          /**< load_asset calls that failed. */
	uint64_t evictions;         /**< Cached assets destroyed (cache limit, budget eviction, unload_unused_assets). */
	uint64_t budget_evictions;  /**< Part of evictions made for a creation refused by the budgets. */
} abyssal_engine_asset_stats;

/**
 * [engine thread, outside an acquired frame: IDLE, or inside the update
 * phase of a frame] Load the asset of path as type (see "Assets" above): a
 * new reference to the existing asset of that path, or read + decode +
 * create. Errors: NULL_POINTER_EXCEPTION, ENGINE_STATE_EXCEPTION (no asset
 * layer, inside an acquired frame, destroyed engine), ENGINE_THREAD_EXCEPTION,
 * INVALID_PARAMETER_EXCEPTION (type, empty path or longer than
 * ABYSSAL_ASSET_PATH_MAX), RESOURCE_TYPE_EXCEPTION (path loaded with another
 * type), FILE_NOT_FOUND_EXCEPTION or the error of source.read,
 * RESOURCE_DECODE_EXCEPTION (corrupt, truncated or invalid content),
 * ASSET_UNSUPPORTED_EXCEPTION (no codec for that content in this build), the
 * errors of create_texture / create_buffer (GRAPHICS_TEXTURE_EXCEPTION,
 * GRAPHICS_TEXTURE_UNSUPPORTED_EXCEPTION, ...), MEMORY_BUDGET_EXCEEDED_EXCEPTION
 * (after the cache eviction and the reclaimers), MEMORY_ALLOCATION_EXCEPTION,
 * GPU_OUT_OF_MEMORY_EXCEPTION. On error *out is { 0 } and nothing is kept: a
 * failed load is not cached, the next load reads the file again.
 */
abyssal_engine_status abyssal_engine_load_asset(abyssal_engine* engine, abyssal_engine_asset_type type, const char* path,
                                                abyssal_engine_asset* out);

/** [engine thread, any state] One more reference. Never allocates. Errors:
 *  NULL_POINTER_EXCEPTION, ENGINE_STATE_EXCEPTION (destroyed engine),
 *  ENGINE_THREAD_EXCEPTION, RESOURCE_INVALID_HANDLE_EXCEPTION (invalid handle,
 *  or every reference already released), RESOURCE_REFCOUNT_EXCEPTION (count overflow). */
abyssal_engine_status abyssal_engine_retain_asset(abyssal_engine* engine, abyssal_engine_asset asset);

/** [engine thread, any state, even inside a pass] One reference less; at 0
 *  the asset enters the cache and the cache is trimmed to its limit (evicted
 *  resources are destroyed deferred: never waits, never allocates). Errors as
 *  abyssal_engine_retain_asset (no overflow). */
abyssal_engine_status abyssal_engine_release_asset(abyssal_engine* engine, abyssal_engine_asset asset);

/** [engine thread, any state] Texture of a TEXTURE asset (valid while a
 *  reference is held). Never allocates (usable on the frame path). Errors:
 *  NULL_POINTER_EXCEPTION, ENGINE_STATE_EXCEPTION, ENGINE_THREAD_EXCEPTION,
 *  RESOURCE_INVALID_HANDLE_EXCEPTION, RESOURCE_TYPE_EXCEPTION (another type).
 *  On error *out is { 0 }. */
abyssal_engine_status abyssal_engine_asset_texture(const abyssal_engine* engine, abyssal_engine_asset asset,
                                                   abyssal_engine_texture* out);

/** [engine thread, any state] Buffers and counts of a MESH asset. Same rules
 *  and errors as abyssal_engine_asset_texture; on error *out is zeroed. */
abyssal_engine_status abyssal_engine_asset_mesh(const abyssal_engine* engine, abyssal_engine_asset asset,
                                                abyssal_engine_mesh_asset* out);

/** [engine thread, any state] PCM of an AUDIO asset (samples valid while a
 *  reference is held). Same rules and errors as abyssal_engine_asset_texture;
 *  on error *out is zeroed. */
abyssal_engine_status abyssal_engine_asset_audio(const abyssal_engine* engine, abyssal_engine_asset asset,
                                                 abyssal_engine_audio_asset* out);

/** [engine thread, any state] Bytes of a SHADER asset (SPIR-V words in host
 *  byte order, 4-byte aligned, size a multiple of 4) or of a DATA asset (the
 *  file), valid while a reference is held. Same rules and errors as
 *  abyssal_engine_asset_texture; on error *data is NULL and *size 0. */
abyssal_engine_status abyssal_engine_asset_bytes(const abyssal_engine* engine, abyssal_engine_asset asset,
                                                 const void** data, uint64_t* size);

/** [engine thread, any state] Counters of the asset layer (all zero without
 *  one). Never allocates. Errors: NULL_POINTER_EXCEPTION,
 *  ENGINE_STATE_EXCEPTION (destroyed engine), ENGINE_THREAD_EXCEPTION. */
abyssal_engine_status abyssal_engine_get_asset_stats(const abyssal_engine* engine, abyssal_engine_asset_stats* stats);

/** [engine thread, any state] Evict every cached asset now (deferred
 *  destruction of their resources). count (may be NULL) receives how many.
 *  Errors: NULL_POINTER_EXCEPTION (engine), ENGINE_STATE_EXCEPTION (no asset
 *  layer, destroyed engine), ENGINE_THREAD_EXCEPTION. */
abyssal_engine_status abyssal_engine_unload_unused_assets(abyssal_engine* engine, uint32_t* count);

/** [engine thread, any state] Change the cache limit (bytes; 0 = keep no
 *  asset without reference, ABYSSAL_MEMORY_UNLIMITED = no limit) and evict
 *  what is over it now. Errors as abyssal_engine_unload_unused_assets. */
abyssal_engine_status abyssal_engine_set_asset_cache_limit(abyssal_engine* engine, uint64_t bytes);

/* ------------------------------------------------------------------ */
/* Engine-driven mode (built on the primitives above)                  */
/* ------------------------------------------------------------------ */

/**
 * [engine thread, IDLE] One complete frame driven by the engine, written with
 * the public primitives only: frame_begin(now_ns, events) ; config.app->update
 * once per fixed step (inputs to the first one) ; frame_acquire ;
 * config.app->render when the frame is not skipped ; frame_end(stats).
 * Same results as the same sequence in application-driven mode (stats
 * included). stats may be NULL. Returns the status of frame_begin when it
 * refuses to open the frame, the status of frame_end otherwise (first error
 * of the frame; skipped frames are not errors).
 */
abyssal_engine_status abyssal_engine_frame(abyssal_engine* engine,
                                           uint64_t now_ns,
                                           const abyssal_engine_event* events,
                                           uint32_t event_count,
                                           abyssal_engine_frame_stats* stats);

/**
 * [engine thread, IDLE] Process events (as handle_events), then run exactly
 * ONE fixed step: config.app->update with the pending inputs (then released),
 * without touching the frame clock (replays, tests, tools). Returns the first
 * event error (the step runs anyway), NULL_POINTER_EXCEPTION,
 * ENGINE_STATE_EXCEPTION (inside a frame), ENGINE_THREAD_EXCEPTION.
 */
abyssal_engine_status abyssal_engine_step(abyssal_engine* engine,
                                          const abyssal_engine_event* events,
                                          uint32_t event_count);

/** [engine thread] Ask the host to stop: quit_requested is set in the info and
 *  stats of the current (or next) frame and stays set. The engine itself keeps
 *  working. NULL is a no-op. */
void abyssal_engine_request_quit(abyssal_engine* engine);

/* ------------------------------------------------------------------ */
/* Stateless utilities                                                 */
/* ------------------------------------------------------------------ */

#define ABYSSAL_ENGINE_GPU_NAME_SIZE 256

typedef struct abyssal_engine_gpu
{
	uint32_t vendor_id;                          /**< VkPhysicalDeviceProperties::vendorID. */
	uint32_t device_id;                          /**< VkPhysicalDeviceProperties::deviceID. */
	char name[ABYSSAL_ENGINE_GPU_NAME_SIZE];     /**< deviceName (UTF-8). */
} abyssal_engine_gpu;

/** Enumerate the Vulkan physical devices (plain instance, no surface), in
 *  enumeration order; *count = total even when > capacity. Every device is
 *  listed, including those below Vulkan 1.1 that the engine refuses to use.
 *  Errors: NULL_POINTER_EXCEPTION (count NULL, or gpus NULL with capacity > 0),
 *  GRAPHICS_VULKAN_VERSION_EXCEPTION (Vulkan loader below 1.1),
 *  GRAPHICS_INIT_EXCEPTION (Vulkan unavailable). */
abyssal_engine_status abyssal_engine_list_gpus(abyssal_engine_gpu* gpus, size_t capacity, size_t* count);

/** Library version string ("1.0.0"). */
const char* abyssal_engine_version(void);

#ifdef __cplusplus
}
#endif

#endif /* _INC_ABYSSAL_ENGINE_H_ */
