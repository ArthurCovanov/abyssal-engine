/**
 * @file    fake_renderer.h
 * @brief   TEST FIXTURE: headless implementation of rendering/renderer.h that
 *          "renders" without a GPU and records every backend call as text.
 *
 * @details Linked INSTEAD of the rendering/vulkan objects by the frame tests (033 state
 *          machine / fault injection / allocation gate, 034 mode
 *          equivalence): the engine core, the frame orchestrator and the
 *          command encoder run unmodified, so passes and commands are tested
 *          without a GPU. The fake reaches its test control block through
 *          the host: host.user must point to a fake_gpu (or be NULL, then
 *          nothing is traced and no fault is injected); host.vk_create_surface
 *          must be set for a surface host (any callback, e.g.
 *          fake_gpu_create_surface). The trace is built without stdio and
 *          without allocation (zero-allocation tests stay valid).
 *
 * @par Français
 *          Fixture de test : renderer sans GPU qui trace chaque appel du
 *          backend (texte) et injecte des fautes ; lié à la place du backend
 *          Vulkan par les tests de frame.
 *
 * @note    Abyssal Engine
 */

#ifndef _INC_FAKE_RENDERER_H_
#define _INC_FAKE_RENDERER_H_

#include <stddef.h>
#include <stdint.h>

#include "api/engine.h"

#define FAKE_TRACE_SIZE 65536u

/** Test control block of the fake renderer (host.user). Zero = no fault. */
typedef struct fake_gpu
{
	char trace[FAKE_TRACE_SIZE];       /**< One line per backend call, '\n' separated, NUL terminated. */
	size_t trace_length;
	uint32_t trace_overflow;           /**< Lines lost because the buffer was full. */

	/* Fault injection (each counter is decremented when used) */
	uint32_t fail_init;                /**< renderer_init fails with GRAPHICS_INIT_EXCEPTION. */
	uint32_t fail_builds;              /**< The next N pipeline builds fail (GRAPHICS_SHADER_EXCEPTION). */
	uint32_t acquire_out_of_date;      /**< The next N acquires report OUT_OF_DATE (swapchain recreated). */
	uint32_t acquire_suboptimal;       /**< The next N acquires report SUBOPTIMAL (recreated after present). */
	AbyssalReturnCode acquire_error;   /**< Next acquire fails with this status (one shot). */
	AbyssalReturnCode present_error;   /**< Next present fails with this status (one shot). */
	AbyssalReturnCode fence_error;     /**< Next frame wait fails with this status (one shot). */
	AbyssalReturnCode submit_error;    /**< Next submit fails with this status (one shot): nothing submitted,
	                                        the frame slot does not advance (as the Vulkan backend). */

	/* Simulated GPU progress: a submit stays pending on its frame slot until the slot fence is
	   waited (renderer_frame_wait of that slot) or read signalled (other slots, non-blocking) */
	uint32_t hold_fences;              /**< Non-zero: the non-blocking reads of the OTHER slots report busy. */

	/* Buffers (engine API v11) */
	uint8_t uma;                       /**< Integrated GPU: STATIC buffers are host visible (no staging). */
	uint32_t fail_buffer_prepares;     /**< The next N renderer_buffer_prepare fail (GPU_OUT_OF_MEMORY_EXCEPTION). */
	uint32_t fail_buffer_binds;        /**< The next N renderer_buffer_bind_memory fail (GPU_OUT_OF_MEMORY_EXCEPTION)... */
	uint32_t fail_buffer_binds_after;  /**< ...after this many binds succeeded first (0 = at once). */
	AbyssalReturnCode upload_begin_error; /**< Next renderer_upload_begin fails with this status (one shot). */
	uint32_t buffers_live;             /**< Bound buffers not released (staging included). */
	uint32_t buffers_prepared;         /**< Prepared buffers not released (bound or not). */
	uint64_t buffer_bytes_live;        /**< Their logical bytes. */
	uint64_t buffer_bytes_peak;        /**< Highest buffer_bytes_live (physical peak of the counters). */

	/* Memory policy (engine API v12) */
	uint64_t swapchain_bytes;          /**< GPU bytes the fake swapchain counts as infrastructure (0 without one). */
	uint64_t driver_allocations;       /**< Successful binds (renderer_get_gpu_memory_counters). */
	uint32_t uploads;                  /**< Copies recorded. */
	uint32_t upload_submits;           /**< Submits of uploads alone. */
	uint32_t indexed_draws;            /**< renderer_cmd_draw_indexed calls. */

	/* S6: Textures, samplers, set layouts, descriptor pools, binding sets */
	uint32_t max_texture_dimension;      /**< Override for renderer_get_device_caps (0 = default 4096). */
	abyssal_engine_format unsupported_format; /**< Format reported as having 0 features in caps. */
	abyssal_engine_format no_blit_format;    /**< Format losing BLIT/FILTER features. */
	uint32_t no_anisotropy;              /**< Sampler anisotropy disabled in caps when non-zero. */
	uint32_t uniform_alignment;          /**< min_uniform_offset_alignment override (0 = 256). */

	uint32_t fail_texture_prepares;      /**< Next N renderer_texture_prepare fail (GPU_OUT_OF_MEMORY_EXCEPTION). */
	uint32_t fail_texture_binds;         /**< Next N renderer_texture_bind_memory fail (GPU_OUT_OF_MEMORY_EXCEPTION). */
	uint32_t textures_live;              /**< Bound textures not released. */
	uint32_t textures_prepared;          /**< Prepared textures not released. */
	uint32_t texture_prepare_calls;      /**< Successful renderer_texture_prepare calls (cumulative). */
	uint64_t texture_bytes_live;         /**< Logical bytes of live textures. */
	uint32_t texture_uploads;            /**< renderer_cmd_texture_upload calls. */
	uint32_t texture_initializes;        /**< renderer_cmd_texture_initialize calls. */

	uint32_t fail_sampler_creates;       /**< Next N renderer_sampler_create fail (GPU_OUT_OF_MEMORY_EXCEPTION). */
	uint32_t samplers_live;              /**< Live samplers. */
	float last_sampler_anisotropy;       /**< Last anisotropy passed to renderer_sampler_create. */

	uint32_t fail_set_layouts;           /**< Next N renderer_set_layout_ensure fail (GPU_OUT_OF_MEMORY_EXCEPTION). */
	uint32_t set_layouts_created;        /**< Vulkan objects created for set layouts. */
	uint32_t set_layouts_live;           /**< Live set layouts. */

	uint32_t fail_descriptor_pools;      /**< Next N descriptor pool creations fail (GPU_OUT_OF_MEMORY_EXCEPTION). */
	uint32_t descriptor_pools_created;   /**< Pools created. */
	uint32_t descriptor_pools_live;      /**< Live pools. */

	uint32_t fail_binding_set_allocs;    /**< Next N binding set allocations fail (GPU_OUT_OF_MEMORY_EXCEPTION). */
	uint32_t binding_sets_live;          /**< Live binding sets. */
	uint32_t descriptor_writes;          /**< Descriptors written across all sets. */
	uint32_t binding_set_binds;          /**< renderer_cmd_bind_binding_set calls. */
	uint32_t last_bind_set_index;        /**< Last bound set index. */
	const struct renderer_binding_set* last_bind_set; /**< Last bound set pointer. */
	uint32_t last_dynamic_offset_count;  /**< Last bound dynamic offset count. */
	uint32_t last_dynamic_offsets[16];   /**< Last bound dynamic offsets. */

	/* S7: render targets and application passes (API v14) */
	uint32_t max_color_attachments;      /**< maxColorAttachments override (0 = 8). */
	abyssal_engine_format no_attachment_format; /**< Format losing its COLOR/DEPTH_ATTACHMENT feature. */
	uint32_t fail_pass_begins;           /**< Next N renderer_pass_begin_targets fail (GPU_OUT_OF_MEMORY_EXCEPTION:
	                                          framebuffer / render pass creation refused). */
	uint32_t target_passes;              /**< Successful renderer_pass_begin_targets. */
	uint32_t pass_combinations;          /**< Distinct target combinations seen (stands for the render pass cache). */
	uint32_t last_target_count;          /**< Colour targets of the last application pass. */
	uint32_t last_target_width;          /**< Size of the last application pass. */
	uint32_t last_target_height;
	uint8_t last_has_depth;              /**< The last application pass had a depth target. */
	uint8_t last_used_swapchain;         /**< The last application pass wrote the swapchain image. */

	/* Log lines received by fake_gpu_log (host.log) */
	uint32_t log_warnings;
	uint32_t log_errors;
	uint32_t log_infos;
	uint32_t log_unbalanced;           /**< WARNING lines of the teardown balance check ("out of balance"). */
	char last_log[256];

	/* Counters */
	uint32_t surfaces_created;
	uint32_t presents;
	uint32_t draws;                    /**< renderer_cmd_draw calls (traced or not). */
	uint32_t submits;                  /**< Successful submits. */
	uint32_t releases;                 /**< renderer_release_pipeline calls (Vulkan objects destroyed). */
	uint64_t idle_waits;               /**< Full device waits (mirror of renderer_idle_count). */

	/* LOST state (engine API v16) */
	uint8_t device_lost;               /**< Reported by renderer_is_lost; also set by an injected
	                                        GRAPHICS_DEVICE_LOST_EXCEPTION (sticky, as the Vulkan backend). */
} fake_gpu;

/** host.vk_create_surface for tests: *vk_surface = 1 + surfaces created so far. */
abyssal_engine_status fake_gpu_create_surface(void* user, void* vk_instance, uint64_t* vk_surface);

/** Logical (driver) size the fake reports for a buffer of size bytes x copies:
 *  each copy padded to 256 bytes (like a driver alignment). */
uint64_t fake_gpu_logical_size(uint64_t size, uint32_t copies);

struct renderer_texture_desc;
/** Logical GPU size of a texture description (sum over levels of region bytes rounded up to 256). */
uint64_t fake_gpu_texture_logical_size(const struct renderer_texture_desc* desc);

/** Images of the fake swapchain: its infrastructure estimate is width x height x 4 x FAKE_SWAPCHAIN_IMAGES. */
#define FAKE_SWAPCHAIN_IMAGES 2u

/** GPU bytes the fake counts for a swapchain of width x height (like the Vulkan estimate). */
uint64_t fake_gpu_swapchain_bytes(uint32_t width, uint32_t height);

/** host.log for tests: counts INFO / WARNING / ERROR lines and keeps the last one (user = fake_gpu). */
void fake_gpu_log(void* user, abyssal_engine_log_level level, const char* message);

struct renderer_buffer;
/** Simulated GPU memory of copy `copy` of a bound buffer (readable whatever the memory kind), NULL if unbound. */
const unsigned char* fake_buffer_bytes(const struct renderer_buffer* buffer, uint32_t copy);

struct renderer_texture;
/** Get pointer to raw host bytes of texture level (NULL if unbound or level out of range). */
const unsigned char* fake_texture_level(const struct renderer_texture* t, uint32_t level);

/** 1 when texture layout is shader-read ready, 0 otherwise. */
int fake_texture_layout_ready(const struct renderer_texture* t);

/** Colour render target content: a pass with load CLEAR fills the bytes of RGBA8 / BGRA8 / R8 formats with
 *  the clear value (rounded to 0..255), others with 0xCD; a D32_FLOAT depth target with the clear depth
 *  (float per texel), other depth formats with 0xDE. 1 = attachment
 *  layout (pass open), 2 = shader read after a pass, 0 otherwise. */
int fake_texture_pass_state(const struct renderer_texture* t);

struct renderer_binding_set;
struct renderer_descriptor_write;
/** Get writes recorded in binding set (returns array pointer and populates count). */
const struct renderer_descriptor_write* fake_binding_set_writes(const struct renderer_binding_set* set, uint32_t* count);

/** Forget the trace. */
void fake_gpu_clear_trace(fake_gpu* gpu);

#endif /* _INC_FAKE_RENDERER_H_ */
