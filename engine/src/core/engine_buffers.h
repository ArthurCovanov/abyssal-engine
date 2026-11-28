/**
 * @file    engine_buffers.h
 * @brief   INTERNAL: buffers of an engine instance through the central
 *          resource lifecycle (validate -> reserve accounting -> slot -> GPU
 *          create -> commit, symmetric rollback, deferred destruction),
 *          STATIC uploads recorded at the head of a frame, DYNAMIC frame
 *          copies kept equal.
 *
 * @details Glue between the buffer store (rendering/buffer/buffer_store.h),
 *          the renderer (rendering/renderer.h), the accounting
 *          (memory/memory_accounting.h: GPU = the driver size of each buffer,
 *          STAGING = staging buffers and CPU copies) and the retire queue
 *          (resources/core/retire_queue.h, kinds BUFFER and UPLOAD). Creation
 *          path functions allocate; the frame path functions
 *          (engine_buffers_sync_dynamic, engine_buffers_record_uploads,
 *          engine_buffers_submit_uploads) never do.
 *
 *          Buffers created before the device exists (application init) keep
 *          their data in a CPU copy; engine_buffers_materialize_pending creates
 *          their GPU part when the device appears (a failure leaves the buffer
 *          FAILED: buffer_status returns it, binding it is a command error).
 *
 * @par Français
 *          Buffers d'une instance via le cycle de vie central, envois STATIC
 *          enregistrés en tête de frame, copies DYNAMIC tenues égales.
 *
 * @note    Abyssal Engine
 */

#ifndef _INC_ENGINE_BUFFERS_H_
#define _INC_ENGINE_BUFFERS_H_

#include <stdint.h>

#include "core/engine_core.h"

/**
 * Create a renderer buffer (any kind) and its memory with the two-phase
 * accounting of category: prepare (driver size) -> reserve -> bind -> commit.
 * Every failure undoes what was done (nothing kept, *logical 0, failure
 * counted). Shared by buffers, staging copies of textures and the ring.
 */
abyssal_engine_status engine_create_gpu_buffer(abyssal_engine* engine, renderer_buffer* backend, const renderer_buffer_desc* desc,
                                               memory_category category, uint64_t* logical);

/** Release a buffer made by engine_create_gpu_buffer and its accounting (*logical back to 0). Never allocates. */
void engine_release_gpu_buffer(abyssal_engine* engine, renderer_buffer* backend, memory_category category, uint64_t* logical);

/** Empty store + retire handlers (no allocation). Called by engine_core_init. */
void engine_buffers_init(abyssal_engine* engine);

/** abyssal_engine_create_buffer after the public checks (state checked by the caller). */
abyssal_engine_status engine_core_create_buffer(abyssal_engine* engine, const abyssal_engine_buffer_desc* desc,
                                                abyssal_engine_buffer* out);

/** abyssal_engine_destroy_buffer: handle stale at once, GPU part retired by serial. Never allocates. */
abyssal_engine_status engine_core_destroy_buffer(abyssal_engine* engine, abyssal_engine_buffer buffer);

/** abyssal_engine_update_buffer (frame state rules of api/engine.h checked here). */
abyssal_engine_status engine_core_update_buffer(abyssal_engine* engine, abyssal_engine_buffer buffer, uint64_t offset,
                                                const void* data, uint64_t size);

/** abyssal_engine_buffer_status. */
abyssal_engine_status engine_core_buffer_status(const abyssal_engine* engine, abyssal_engine_buffer buffer);

/** The device exists: create the GPU part of every PENDING_DEVICE buffer (creation path). */
void engine_buffers_materialize_pending(abyssal_engine* engine);

/** Frame path, frame_begin after the fence wait: copy the stale ranges of the
 *  DYNAMIC copy of the current frame slot from the copy written last. */
void engine_buffers_sync_dynamic(abyssal_engine* engine);

/** Frame path, right after a successful acquire: record the pending uploads at
 *  the head of the frame command buffer; they retire with the frame serial. */
void engine_buffers_record_uploads(abyssal_engine* engine);

/** Frame path, frame_end of a frame without acquired image: submit the pending
 *  uploads alone (counts as a submit for the serials). Errors are returned
 *  (the uploads stay pending when the command buffer could not begin). */
AbyssalReturnInfo engine_buffers_submit_uploads(abyssal_engine* engine);

/** Teardown after the retire flush (device idle): drop the pending uploads,
 *  report and release the live buffers (one WARNING each), release the store. */
void engine_buffers_teardown(abyssal_engine* engine);

#endif /* _INC_ENGINE_BUFFERS_H_ */
