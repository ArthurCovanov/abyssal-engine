#ifndef ABYSSAL_ENGINE_API_FRAME_LOOP_H
#define ABYSSAL_ENGINE_API_FRAME_LOOP_H

#include "events.h"
#include "frame_types.h"

#if defined(__cplusplus) && !defined(_INC_ABYSSAL_ENGINE_H_)
extern "C"
{
#endif
/* ------------------------------------------------------------------ */
/* Engine-driven mode (built on the primitives above)                  */
/* ------------------------------------------------------------------ */

/**
 * [engine thread, IDLE] One complete frame driven by the engine, written with
 * the public primitives only: frame_begin(now_ns, events) ; config.app->update
 * once per fixed step (inputs to the first one) ; frame_acquire ;
 * config.app->render when the frame is not skipped ; frame_end(stats).
 * Same results as the same sequence in application-driven mode (stats
 * included). stats may be NULL; stats_size is the caller's sizeof(*stats),
 * negotiated as in abyssal_engine_frame_end (§8.20) and checked first: a
 * refused size returns INVALID_PARAMETER_EXCEPTION without opening a frame
 * (ignored when stats is NULL). Returns the status of frame_begin when it
 * refuses to open the frame, the status of frame_end otherwise (first error
 * of the frame; skipped frames are not errors).
 */
abyssal_engine_status abyssal_engine_frame(abyssal_engine* engine,
                                           uint64_t now_ns,
                                           const abyssal_engine_event* events,
                                           uint32_t event_count,
                                           abyssal_engine_frame_stats* stats,
                                           uint32_t stats_size);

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

#if defined(__cplusplus) && !defined(_INC_ABYSSAL_ENGINE_H_)
}
#endif

#endif /* ABYSSAL_ENGINE_API_FRAME_LOOP_H */
