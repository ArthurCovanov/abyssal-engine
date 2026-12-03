#ifndef ABYSSAL_ENGINE_API_FRAME_COMMANDS_H
#define ABYSSAL_ENGINE_API_FRAME_COMMANDS_H

#include "binding_sets.h"
#include "events.h"
#include "frame_types.h"

#if defined(__cplusplus) && !defined(_INC_ABYSSAL_ENGINE_H_)
extern "C"
{
#endif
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
 *       if(abyssal_engine_frame_begin(e, now_ns, events, n, &fi, sizeof fi) != RETURN_SUCCESS) break;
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
 *       if(abyssal_engine_frame_end(e, &stats, sizeof stats) != RETURN_SUCCESS || fi.quit_requested) break;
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
 * steps, the inputs going to the first one. info_size is the caller's
 * sizeof(*info), negotiated as in abyssal_engine_get_memory_stats (§8.20:
 * >= sizeof = the engine's struct, tail untouched; a published snapshot =
 * that prefix; anything else refused); it is ignored when info is NULL.
 * Returns non-success ONLY when the frame is NOT opened (no frame_end then):
 * NULL_POINTER_EXCEPTION (events NULL with event_count > 0),
 * ENGINE_STATE_EXCEPTION (a frame is already open), ENGINE_THREAD_EXCEPTION,
 * INVALID_PARAMETER_EXCEPTION (info_size refused: checked before anything
 * changes, nothing written). An event or fence error opens the frame anyway
 * and is returned by frame_end.
 */
abyssal_engine_status abyssal_engine_frame_begin(abyssal_engine* engine,
                                                 uint64_t now_ns,
                                                 const abyssal_engine_event* events,
                                                 uint32_t event_count,
                                                 abyssal_engine_frame_info* info,
                                                 uint32_t info_size);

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
 * when it had steps; fill stats (may be NULL; stats_size = the caller's
 * sizeof(*stats), negotiated as in abyssal_engine_get_memory_stats, §8.20,
 * ignored when stats is NULL). Returns the FIRST error of the
 * frame: event or fence error of frame_begin, acquire error, command error,
 * ENGINE_STATE_EXCEPTION for a pass left open or a command out of a pass,
 * submit or present error; RETURN_SUCCESS otherwise (skipped frames
 * included). The engine stays usable after any of them (e.g. a later
 * SURFACE_CREATED retries). Refused without a frame: ENGINE_STATE_EXCEPTION,
 * NULL_POINTER_EXCEPTION, ENGINE_THREAD_EXCEPTION (stats untouched).
 * INVALID_PARAMETER_EXCEPTION: stats_size refused, checked before anything
 * changes: nothing written and the frame STAYS OPEN (call frame_end again
 * with a valid size).
 */
abyssal_engine_status abyssal_engine_frame_end(abyssal_engine* engine, abyssal_engine_frame_stats* stats,
                                               uint32_t stats_size);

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

#if defined(__cplusplus) && !defined(_INC_ABYSSAL_ENGINE_H_)
}
#endif

#endif /* ABYSSAL_ENGINE_API_FRAME_COMMANDS_H */
