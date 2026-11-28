/**
 * @file    engine_transient.h
 * @brief   INTERNAL: the transient uniform ring of an engine instance
 *          (engine API v13, DESIGN-0003 A.3, step S6).
 *
 * @details ONE host-visible, persistently mapped buffer (renderer kind
 *          TRANSIENT, STAGING category) of one segment per frame in flight;
 *          the arithmetic lives in rendering/binding/transient_ring.h. The
 *          initial size (config.transient_ring_bytes, else the tunable
 *          engine_tuning.transient_ring_segment_bytes) is reserved by create
 *          like any resource (refusable) and the buffer is created with the
 *          device. frame_begin resets the segment of its frame slot (the fence
 *          of that slot was waited) and, when an earlier frame refused a
 *          request, grows the ring in engine_transient_grow (the ONLY
 *          allocation of the frame path, a documented exception, never with
 *          ABYSSAL_TRANSIENT_GROWTH_NONE): new buffer reserved (not forced) and
 *          created, the binding sets naming the ring get new descriptor sets,
 *          the old buffer and sets are retired by frame serial (never a GPU
 *          wait). A failed growth keeps the old ring and is reported in
 *          abyssal_engine_frame_info.transient_status (WARNING once per
 *          episode); it is retried every growth_retry_frames frames or after a
 *          budget change. Only data types here: the functions take the opaque
 *          engine (core/engine_core.h includes this header).
 *
 * @par Français
 *          Anneau transitoire de l'instance : un buffer mappé, un segment par
 *          frame en vol, remis à zéro par frame_begin, croissance différée
 *          (seule allocation documentée du chemin de frame).
 *
 * @note    Abyssal Engine
 */

#ifndef _INC_ENGINE_TRANSIENT_H_
#define _INC_ENGINE_TRANSIENT_H_

#include <stddef.h>
#include <stdint.h>

#include "api/engine.h"
#include "rendering/binding/transient_ring.h"
#include "rendering/cmd/command_encoder.h"
#include "resources/core/retire_queue.h"

/** One ring buffer: a HOST allocation holding this record then the backend part (renderer_buffer). */
typedef struct transient_buffer
{
	retire_link retire;          /**< Retire link once replaced by a growth. */
	uint64_t logical_bytes;      /**< STAGING bytes counted (driver size of the whole buffer). */
} transient_buffer;

/** The ring of an engine. */
typedef struct engine_transient
{
	transient_ring ring;                 /**< Arithmetic (segment_bytes 0 = no buffer usable). */
	command_ring view;                   /**< What the encoder allocates from (updated by every change). */
	transient_buffer* buffer;            /**< Current buffer (NULL = none). */
	size_t backend_offset;               /**< Offset of the backend part in a transient_buffer allocation. */
	size_t record_size;                  /**< Bytes of one transient_buffer allocation. */
	uint64_t estimate_bytes;             /**< STAGING bytes reserved while there is no device (0 on the device). */
	abyssal_engine_status status;        /**< frame_info.transient_status of the current frame. */
	uint8_t warned;                      /**< WARNING given for the current failure episode. */
	uint8_t grew;                        /**< The ring grew at the frame_begin of the current frame. */
	uint64_t high_water;                 /**< Highest bytes used by one finished frame since create (stats.transient_high_water). */
} engine_transient;

/** Ring arithmetic from the config and tunables, retire handler (no allocation). */
void engine_transient_init(abyssal_engine* engine);

/** At create: reserve the initial size x segments in STAGING (refusable:
 *  MEMORY_BUDGET_EXCEEDED_EXCEPTION). */
abyssal_engine_status engine_transient_reserve_initial(abyssal_engine* engine);

/** Device arrival: create the ring buffer (the estimate is replaced by the
 *  driver size). A failure is reported (ERROR, transient_status) and retried
 *  as a growth after the next refused request. */
void engine_transient_materialize(abyssal_engine* engine);

/** frame_begin step (after the fence wait and the retire pass): reset the
 *  segment of the frame slot, grow when due; fills info->transient_status. */
void engine_transient_frame_begin(abyssal_engine* engine, abyssal_engine_frame_info* info);

/** frame_end: transient_used / transient_refused / transient_grew of stats. */
void engine_transient_frame_stats(const abyssal_engine* engine, abyssal_engine_frame_stats* stats);

/** abyssal_engine_reserve_transient after the public checks (IDLE). */
abyssal_engine_status engine_core_reserve_transient(abyssal_engine* engine, uint64_t bytes_per_segment);

/** A budget changed: the next due growth ignores the retry timer once. */
void engine_transient_budget_changed(abyssal_engine* engine);

/** Teardown (device idle): release the current buffer and any estimate. */
void engine_transient_teardown(abyssal_engine* engine);

#endif /* _INC_ENGINE_TRANSIENT_H_ */
