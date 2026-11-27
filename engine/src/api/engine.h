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
 *          thread, no clock, no platform dependency (no window toolkit, no NDK). The
 *          host (platform layer) calls abyssal_engine_frame() once per
 *          displayed frame with a monotonic time and a batch of normalized
 *          events. Simulation (fixed timestep), rendering and presentation
 *          happen inside that call; the host never presents after it.
 *
 *          Status vocabulary = AbyssalReturnCode (core/return_codes.h and the
 *          *_exceptions.h X-macro tables).
 *
 *          Threading: every function of an engine instance must be called
 *          from the same thread (the one that delivers the surface events and
 *          owns the graphics context). No function locks; the normal frame
 *          path does not allocate.
 *
 *          Memory: every host byte of the engine state (central state, copies
 *          of descriptions, pools of run-time objects) is obtained from the
 *          host allocator of abyssal_engine_config.allocator (default: the C
 *          library, aligned). Allocations happen only on the creation path
 *          (create, create_* / destroy_*, surface events), never per frame.
 *
 * @par Français
 *          Contrat public de libabyssal_engine : bibliothèque passive appelée
 *          frame par frame par la plateforme (temps monotone + événements
 *          normalisés) ; simulation à pas fixe, rendu et présentation dans
 *          abyssal_engine_frame().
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
 *  Vulkan 1.1 required (GRAPHICS_VULKAN_VERSION_EXCEPTION)). */
#define ABYSSAL_ENGINE_API_VERSION 9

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

/** Render data produced by one simulation step (opaque, POD, fixed size). */
typedef struct abyssal_engine_render_extract abyssal_engine_render_extract;

/* ------------------------------------------------------------------ */
/* Configuration                                                       */
/* ------------------------------------------------------------------ */

/**
 * Runtime settings (former config_t, same fields, docs/engine-contract.md §3).
 * Filled by the host (PC runtime: INI file + command line, defaults < INI < CLI).
 * The engine copies the strings into its own memory at create time.
 */
typedef struct abyssal_engine_settings
{
	char* version;                 /**< [app] version, display only. */
	int debug;                     /**< [app] debug: Vulkan validation layers + debug report. */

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
 * on device/swapchain recreation). Order of the array is free.
 *
 * shader_count == 0 = no shaders: allowed only for config.graphics_pipeline
 * of a headless host (host.vk_create_surface == NULL). Otherwise: at most
 * ABYSSAL_ENGINE_MAX_SHADERS valid descriptions, each stage at most once,
 * and a VERTEX plus a FRAGMENT shader (the graphics pipeline needs both).
 *
 * INTERFACE CONTRACT of the pipeline the engine draws, config.graphics_pipeline
 * (intermediate state: the draw call and push-constant values are still fixed
 * by the engine; pipelines created with abyssal_engine_create_graphics_pipeline
 * are built but not drawn until the application can record draws):
 *   - entry points: those given in the descriptions;
 *   - pipeline layout: the one described in its layout
 *     (see "Pipeline layout" below);
 *   - vertex input: the one described in its vertex_input
 *     (see "Vertex input" below). The engine binds no vertex buffer yet:
 *     with NO attribute (empty vertex input, the default) the vertex shader
 *     produces the positions from gl_VertexIndex and the engine draws 3
 *     vertices, 1 instance, once per rendered frame (one triangle with the
 *     default topology TRIANGLE_LIST); with at least one attribute the pipeline is built with
 *     that vertex input but the engine records NO draw (the render pass only
 *     clears), since reading unbound vertex buffers is undefined;
 *   - push-constant VALUES: when the layout has a range with the VERTEX stage
 *     covering bytes [0, 8), the engine pushes before the draw
 *       layout(push_constant) uniform Push { float angle; float aspect; };
 *     angle = interpolated simulation angle in radians, aspect = swapchain
 *     width / height (1 when the height is 0); nothing is pushed otherwise;
 *   - no descriptor set is allocated or bound (only their LAYOUTS exist):
 *     shaders must not statically use a descriptor binding yet;
 *   - one colour attachment (location 0) in the swapchain format, cleared
 *     with the simulation clear colour, no depth/stencil attachment, 1 sample;
 *   - topology, rasterization, depth test, blending and multisampling: the
 *     states described in its state (see "Pipeline
 *     states" below; all zero = triangle list, fill, back-face culling, front
 *     face CLOCKWISE in Vulkan framebuffer space (Y down), no depth test, no
 *     blending, 1 sample);
 *   - dynamic viewport and scissor = whole swapchain extent.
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
	ABYSSAL_DESCRIPTOR_STORAGE_IMAGE,       /**< GLSL `image2D`. */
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
 *   - while the engine pushes its 8 bytes (VERTEX range covering [0, 8), see
 *     the interface contract above), every range overlapping [0, 8) covers
 *     it entirely (the push must be valid for all the stages that see it);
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
 * scissor are not described: they stay dynamic, one each, set by the engine
 * to the whole swapchain extent.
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

/** Depth test state. The renderer has no depth attachment yet: test_enable
 *  (and therefore write_enable) is declared but rejected with
 *  GRAPHICS_PIPELINE_STATE_UNSUPPORTED_EXCEPTION. No stencil state yet. */
typedef struct abyssal_engine_depth_state
{
	uint32_t test_enable;                  /**< 0 (default) or 1; 1 needs a depth attachment (not supported yet). */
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
 * Declared but not supported yet (GRAPHICS_PIPELINE_STATE_UNSUPPORTED_EXCEPTION,
 * reported where the rule is met in the order above): polygon_mode LINE or
 * POINT, rasterizer_discard = 1, depth test_enable = 1, sample_count above 1.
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

/** Most colour attachments a graphics pipeline may declare. Today the only
 *  render target is the swapchain image, hence 1 (raised when render targets
 *  become describable). */
#define ABYSSAL_ENGINE_MAX_COLOR_ATTACHMENTS 1u

/** Format of a colour attachment of a pipeline. */
typedef enum abyssal_engine_color_format
{
	ABYSSAL_COLOR_FORMAT_SWAPCHAIN = 0,  /**< Default: the presentation surface format, chosen by the engine;
	                                          the pipeline is rebuilt when it changes. */
	ABYSSAL_COLOR_FORMAT_COUNT           /**< Number of formats, not a format. */
} abyssal_engine_color_format;

/**
 * Attachments a pipeline renders to (render pass compatibility). Today the
 * swapchain image is the only render target: color_attachment_count 0 means
 * one ABYSSAL_COLOR_FORMAT_SWAPCHAIN attachment, the only accepted layout
 * (no depth/stencil attachment, 1 sample).
 * Valid (GRAPHICS_PIPELINE_ATTACHMENT_EXCEPTION otherwise): color_formats not
 * NULL when color_attachment_count > 0, count <= ABYSSAL_ENGINE_MAX_COLOR_ATTACHMENTS,
 * each format < ABYSSAL_COLOR_FORMAT_COUNT.
 */
typedef struct abyssal_engine_pipeline_attachments_desc
{
	const abyssal_engine_color_format* color_formats;  /**< One per colour attachment (fragment output location). */
	uint32_t color_attachment_count;                    /**< 0 = one SWAPCHAIN colour attachment. */
} abyssal_engine_pipeline_attachments_desc;

/**
 * Complete description of a graphics pipeline: the shaders and everything
 * Vulkan needs to build the pipeline object from them. Used for the pipeline
 * the engine draws (abyssal_engine_config.graphics_pipeline) and for the
 * pipelines created with abyssal_engine_create_graphics_pipeline. The engine
 * validates it, COPIES it (every array, SPIR-V word and string) into one
 * allocation of its exact size, so the host may free its buffers as soon as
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
	uint32_t shader_count;                        /**< VERTEX + FRAGMENT required (0 only in the config of a headless host). */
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

typedef struct abyssal_engine_config
{
	uint32_t api_version;              /**< Must be ABYSSAL_ENGINE_API_VERSION. */
	abyssal_engine_settings settings;  /**< Resolved settings. */
	abyssal_engine_allocator allocator; /**< Host allocator; all zero = engine default. */
	abyssal_engine_graphics_pipeline_desc graphics_pipeline; /**< Pipeline the engine draws each frame, copied at create;
	                                     shader_count 0 = none (headless host only). */
	uint64_t sim_step_ns;              /**< Fixed timestep; 0 = 16 666 667 (60 Hz). */
	uint32_t max_steps_per_frame;      /**< Catch-up clamp; 0 = 5. */
	uint32_t max_pending_events;       /**< Input events kept until the next step; 0 = 256, at most 65536. */
} abyssal_engine_config;

/** Fill config with the defaults above (api_version set, strings NULL,
 *  default allocator, graphics_pipeline all zero: no shaders, empty layout,
 *  no vertex input, default states, one swapchain colour attachment). */
void abyssal_engine_config_init(abyssal_engine_config* config);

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
} abyssal_engine_host;

/* ------------------------------------------------------------------ */
/* Frame statistics                                                    */
/* ------------------------------------------------------------------ */

typedef struct abyssal_engine_frame_stats
{
	uint64_t frame_index;      /**< 0-based count of abyssal_engine_frame calls. */
	uint64_t frame_dt_ns;      /**< now_ns - previous now_ns (0 on the first frame or if time went back). */
	uint32_t steps;            /**< Simulation steps run in this frame (0..max_steps_per_frame). */
	uint32_t steps_dropped;    /**< Steps discarded by the catch-up clamp. */
	float alpha;               /**< Interpolation factor used by the render, [0, 1). */
	uint32_t events_received;  /**< event_count of this call. */
	uint32_t events_dropped;   /**< Input events lost (pending queue full). */
	uint8_t rendered;          /**< A frame was submitted (0: headless, no surface, minimized). */
	uint8_t has_surface;       /**< A presentable swapchain exists after this frame (0 headless, before
	                                SURFACE_CREATED, after SURFACE_DESTROYED, or while minimized
	                                when the surface was (re)created at 0x0). */
	uint8_t surface_changed;   /**< Surface created/destroyed/resized or swapchain recreated
	                                in this frame: exclude it from performance statistics. */
	uint8_t quit_requested;    /**< EV_QUIT received or the game asked to exit: the host stops calling frame. */
} abyssal_engine_frame_stats;

/* ------------------------------------------------------------------ */
/* Lifecycle                                                           */
/* ------------------------------------------------------------------ */

/**
 * Prepare CPU state only: no Vulkan call, no file IO. ONE allocation from
 * config.allocator holds the central state with the copies of the settings
 * strings and of config.graphics_pipeline; the allocator is kept for every
 * later allocation of the instance. On success *out points to that state.
 * The Vulkan objects of the pipeline are built from the copy at
 * the first ABYSSAL_EV_SURFACE_CREATED (a shader module the driver rejects
 * fails that frame with GRAPHICS_SHADER_EXCEPTION, a layout above the GPU
 * limits with GRAPHICS_PIPELINE_LAYOUT_LIMIT_EXCEPTION, a vertex input above
 * them with GRAPHICS_VERTEX_INPUT_LIMIT_EXCEPTION, a Vulkan loader or GPU
 * below Vulkan 1.1 with GRAPHICS_VULKAN_VERSION_EXCEPTION).
 * Errors (config.graphics_pipeline rules in the documented order):
 * NULL_POINTER_EXCEPTION, GRAPHICS_SHADER_STAGE_UNSUPPORTED_EXCEPTION
 * (a declared stage the engine cannot build yet, in a shader description or
 * in a stage mask of the layout), GRAPHICS_SHADER_EXCEPTION
 * (any other shader set rule: shaders NULL with shader_count > 0, too many,
 * unknown or repeated stage, invalid SPIR-V, missing / empty / too long entry
 * point or one the module does not declare for the stage, VERTEX or FRAGMENT
 * missing, or no shaders with host.vk_create_surface set),
 * GRAPHICS_PIPELINE_LAYOUT_EXCEPTION (any other pipeline layout rule, checked
 * after the shader set), GRAPHICS_VERTEX_INPUT_EXCEPTION (any vertex input
 * rule, checked after the pipeline layout), GRAPHICS_PIPELINE_ATTACHMENT_EXCEPTION
 * (attachment rules, checked after the vertex input),
 * GRAPHICS_PIPELINE_STATE_UNSUPPORTED_EXCEPTION (a declared state the engine
 * cannot build yet) and GRAPHICS_PIPELINE_STATE_EXCEPTION (any other pipeline
 * state rule), checked last, INVALID_PARAMETER_EXCEPTION (api_version,
 * max_pending_events > 65536, allocator with only one callback set, state
 * size overflow, extension count without names),
 * MEMORY_ALLOCATION_EXCEPTION (the allocator returned NULL; nothing is kept).
 */
abyssal_engine_status abyssal_engine_create(const abyssal_engine_host* host,
                                            const abyssal_engine_config* config,
                                            abyssal_engine** out);

/**
 * One frame: process events (surface lifecycle, quit, input queue), advance
 * the fixed timestep (0..max_steps_per_frame steps), interpolate, render once,
 * host->present. Zero allocation unless a surface event is processed.
 * stats may be NULL. Errors: GRAPHICS_* (the frame is not rendered; the
 * engine stays usable, e.g. a later SURFACE_CREATED retries),
 * ENGINE_STATE_EXCEPTION (call after destroy). Exception: the build status
 * of a run-time pipeline that failed to build during this frame (see
 * abyssal_engine_create_graphics_pipeline) is returned once while the frame
 * is rendered normally.
 */
abyssal_engine_status abyssal_engine_frame(abyssal_engine* engine,
                                           uint64_t now_ns,
                                           const abyssal_engine_event* events,
                                           uint32_t event_count,
                                           abyssal_engine_frame_stats* stats);

/**
 * Release every GPU object (swapchain, surface, device, instance), destroy
 * the pipelines still alive (one WARNING log line each: a leak of the
 * application), then release every host allocation through config.allocator,
 * the central state last. Call it while the native window still exists. The
 * engine pointer is invalid afterwards (like a freed pointer). NULL is a no-op.
 */
void abyssal_engine_destroy(abyssal_engine* engine);

/** File/line/code of the last failure of this instance (code RETURN_SUCCESS if none). */
AbyssalReturnInfo abyssal_engine_last_error(const abyssal_engine* engine);

/* ------------------------------------------------------------------ */
/* Graphics pipeline management                                        */
/* ------------------------------------------------------------------ */

/**
 * Create a graphics pipeline from desc: validate (same rules and order as
 * config.graphics_pipeline; shader_count 0 is invalid), take a slot of the
 * pipeline pool (grown on demand by one block of slots through
 * config.allocator), COPY desc into one allocation of its exact size (the
 * host may free its buffers on return) and, when the device and the
 * swapchain render pass exist, build
 * its Vulkan objects now; otherwise they are built with the next swapchain.
 * Pipelines are rebuilt from their copy when the device or the swapchain
 * format changes: the handle stays valid. A build made after this call
 * returned (next swapchain, rebuild) that fails never affects the surface,
 * the swapchain or the other pipelines: the abyssal_engine_frame that built
 * it returns the build status once (also in abyssal_engine_last_error; the
 * log names the handle), the frame is rendered, and the pipeline stays
 * unbuilt (never retried) until the app destroys it (the handle stays valid
 * for destroy).
 * They are not drawn yet (no draw command API). Not on the frame path.
 * Errors: NULL_POINTER_EXCEPTION, ENGINE_STATE_EXCEPTION, the description
 * statuses (GRAPHICS_SHADER_*, GRAPHICS_PIPELINE_LAYOUT_EXCEPTION,
 * GRAPHICS_VERTEX_INPUT_EXCEPTION, GRAPHICS_PIPELINE_ATTACHMENT_EXCEPTION,
 * GRAPHICS_PIPELINE_STATE_*), MEMORY_ALLOCATION_EXCEPTION (the allocator
 * returned NULL for a block of slots or for the copy), and the build
 * statuses (GRAPHICS_SHADER_EXCEPTION for a module the driver rejects,
 * GRAPHICS_PIPELINE_LAYOUT_LIMIT_EXCEPTION, GRAPHICS_VERTEX_INPUT_LIMIT_EXCEPTION,
 * GRAPHICS_INIT_EXCEPTION). On error *out is { 0 } and nothing is kept.
 */
abyssal_engine_status abyssal_engine_create_graphics_pipeline(abyssal_engine* engine,
                                                              const abyssal_engine_graphics_pipeline_desc* desc,
                                                              abyssal_engine_graphics_pipeline* out);

/**
 * Destroy a pipeline created with abyssal_engine_create_graphics_pipeline:
 * waits until the GPU is idle, destroys its Vulkan pipeline then its layout
 * (shader modules live only during a build), releases its copy and frees its
 * slot (never allocates). Not on the
 * frame path. Errors: NULL_POINTER_EXCEPTION, ENGINE_STATE_EXCEPTION,
 * GRAPHICS_PIPELINE_HANDLE_EXCEPTION (0, unknown or already destroyed).
 * Pipelines still alive are destroyed by abyssal_engine_destroy.
 */
abyssal_engine_status abyssal_engine_destroy_graphics_pipeline(abyssal_engine* engine,
                                                               abyssal_engine_graphics_pipeline pipeline);

/* ------------------------------------------------------------------ */
/* Advanced: drive simulation and rendering separately                  */
/* (tests, replays, tools). abyssal_engine_frame is built on them.      */
/* ------------------------------------------------------------------ */

/** Size of one render extract (to allocate extract buffers for step/render). */
size_t abyssal_engine_render_extract_size(const abyssal_engine* engine);

/**
 * Process events (same rules as frame), then run exactly ONE simulation step
 * applying the input events, and copy the resulting render data to
 * extract_out (may be NULL; abyssal_engine_render_extract_size() bytes).
 * Does not touch the frame clock (replays, tests, tools). Deterministic: same
 * binary + same machine + same sequence of step calls => bit-identical
 * simulation state (see abyssal_engine_state_hash).
 */
abyssal_engine_status abyssal_engine_step(abyssal_engine* engine,
                                          const abyssal_engine_event* events,
                                          uint32_t event_count,
                                          abyssal_engine_render_extract* extract_out);

/**
 * Render previous/current interpolated with alpha in [0, 1], then host->present.
 * No-op (RETURN_SUCCESS) without a surface (headless) or when minimized.
 */
abyssal_engine_status abyssal_engine_render(abyssal_engine* engine,
                                            const abyssal_engine_render_extract* previous,
                                            const abyssal_engine_render_extract* current,
                                            float alpha);

/**
 * 64-bit FNV-1a hash of the simulation state (replay / determinism checks):
 * equal hashes after the same event log on the same binary and machine.
 */
uint64_t abyssal_engine_state_hash(const abyssal_engine* engine);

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
