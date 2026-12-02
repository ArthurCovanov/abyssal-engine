#ifndef ABYSSAL_ENGINE_API_FRAME_TYPES_H
#define ABYSSAL_ENGINE_API_FRAME_TYPES_H

#include "events.h"
#include "pipeline_types.h"

#if defined(__cplusplus) && !defined(_INC_ABYSSAL_ENGINE_H_)
extern "C"
{
#endif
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

#if defined(__cplusplus) && !defined(_INC_ABYSSAL_ENGINE_H_)
}
#endif

#endif /* ABYSSAL_ENGINE_API_FRAME_TYPES_H */
