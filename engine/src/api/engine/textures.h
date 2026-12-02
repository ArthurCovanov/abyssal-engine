#ifndef ABYSSAL_ENGINE_API_TEXTURES_H
#define ABYSSAL_ENGINE_API_TEXTURES_H

#include "pipeline_types.h"

#if defined(__cplusplus) && !defined(_INC_ABYSSAL_ENGINE_H_)
extern "C"
{
#endif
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

#if defined(__cplusplus) && !defined(_INC_ABYSSAL_ENGINE_H_)
}
#endif

#endif /* ABYSSAL_ENGINE_API_TEXTURES_H */
