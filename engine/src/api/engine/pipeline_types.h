#ifndef ABYSSAL_ENGINE_API_PIPELINE_TYPES_H
#define ABYSSAL_ENGINE_API_PIPELINE_TYPES_H

#include "core.h"

#if defined(__cplusplus) && !defined(_INC_ABYSSAL_ENGINE_H_)
extern "C"
{
#endif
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

#if defined(__cplusplus) && !defined(_INC_ABYSSAL_ENGINE_H_)
}
#endif

#endif /* ABYSSAL_ENGINE_API_PIPELINE_TYPES_H */
