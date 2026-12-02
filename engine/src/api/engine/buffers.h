#ifndef ABYSSAL_ENGINE_API_BUFFERS_H
#define ABYSSAL_ENGINE_API_BUFFERS_H

#include "core.h"

#if defined(__cplusplus) && !defined(_INC_ABYSSAL_ENGINE_H_)
extern "C"
{
#endif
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

#if defined(__cplusplus) && !defined(_INC_ABYSSAL_ENGINE_H_)
}
#endif

#endif /* ABYSSAL_ENGINE_API_BUFFERS_H */
