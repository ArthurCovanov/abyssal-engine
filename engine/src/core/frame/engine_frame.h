/**
 * @file    engine_frame.h
 * @brief   INTERNAL: frame orchestrator (state machine of the frame
 *          primitives, fixed-timestep scheduler, skipped frames).
 *
 * @details IDLE -> begin -> UPDATING -> acquire -> ACQUIRED ->
 *          (pass_begin -> RECORDING -> pass_end)* -> end -> IDLE. Called by
 *          api/engine.c after the argument, liveness and thread checks; every
 *          function here checks the phase and refuses a call out of sequence
 *          with ENGINE_STATE_EXCEPTION without any effect. No allocation
 *          except the surface events and the swapchain recreation of the
 *          renderer (documented creation-path exceptions). The engine-driven
 *          frame (abyssal_engine_frame) is NOT here: it is written in
 *          api/engine.c with the public primitives only.
 *
 * @par Français
 *          Orchestrateur de frame : machine d'état des primitives,
 *          ordonnanceur à pas fixe, frames ignorées. Aucune allocation hors
 *          événements de surface et recréation de swapchain.
 *
 * @note    Abyssal Engine
 */

#ifndef _INC_ENGINE_FRAME_H_
#define _INC_ENGINE_FRAME_H_

#include <stdint.h>

#include "core/engine_core.h"

/** abyssal_engine_handle_events: IDLE only. */
abyssal_engine_status engine_frame_handle_events(abyssal_engine* engine, const abyssal_engine_event* events, uint32_t event_count);

/** abyssal_engine_frame_begin: IDLE only; opens the frame unless refused. info may be NULL; info_bytes =
 *  bytes of the frame info copied to it (size negotiated by the public entry, core/engine_abi.h). */
abyssal_engine_status engine_frame_begin(abyssal_engine* engine, uint64_t now_ns, const abyssal_engine_event* events,
                                         uint32_t event_count, abyssal_engine_frame_info* info, uint32_t info_bytes);

/** abyssal_engine_frame_acquire: UPDATING only. */
abyssal_engine_status engine_frame_acquire(abyssal_engine* engine, abyssal_engine_acquired_frame** frame,
                                           abyssal_engine_frame_skip* skip);

/** abyssal_engine_pass_begin on the live acquired frame of engine. */
abyssal_engine_status engine_frame_pass_begin(abyssal_engine_acquired_frame* frame, const abyssal_engine_pass_desc* pass,
                                              abyssal_engine_cmd** cmd);

/** abyssal_engine_pass_end. */
abyssal_engine_status engine_frame_pass_end(abyssal_engine_cmd* cmd);

/** abyssal_engine_frame_end: any open phase. stats may be NULL; stats_bytes = bytes of the frame statistics
 *  copied to it (size negotiated by the public entry, core/engine_abi.h). */
abyssal_engine_status engine_frame_end(abyssal_engine* engine, abyssal_engine_frame_stats* stats, uint32_t stats_bytes);

/** abyssal_engine_step: IDLE only. */
abyssal_engine_status engine_frame_step(abyssal_engine* engine, const abyssal_engine_event* events, uint32_t event_count);

/** A command was given to a closed encoder or from another thread: the open
 *  frame returns status from frame_end (first error), otherwise it becomes
 *  the instance last error. */
void engine_frame_misuse(abyssal_engine* engine, abyssal_engine_status status);

/** 1 when create_* / destroy_* are allowed (no frame acquired). */
int engine_frame_allows_resources(const abyssal_engine* engine);

/** End an open frame without reporting (destroy path): close the pass,
 *  submit and present what was recorded, back to IDLE. No-op when IDLE. */
void engine_frame_abandon(abyssal_engine* engine);

#endif /* _INC_ENGINE_FRAME_H_ */
