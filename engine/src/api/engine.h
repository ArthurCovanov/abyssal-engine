/**
 * @file    engine.h
 * @brief   Public contract of libabyssal_engine (the only engine API).
 *
 * @details Installed as \<prefix\>/include/abyssal_engine/engine.h together with
 *          core/return_codes.h and the core X-macro exception tables.
 *          Consumers compile with `pkg-config --cflags abyssal_engine` and
 *          write `#include <abyssal_engine/engine.h>`.
 *
 *          The engine is a passive library: no window, no main loop, no
 *          thread, no clock, no platform dependency (no window toolkit, no NDK)
 *          and no game: the application owns its simulation and draws through
 *          its own pipelines. Two ways to drive a frame, ONE implementation:
 *            - application-driven (the base): the application calls the frame
 *              primitives frame_begin -> (its fixed steps) -> frame_acquire ->
 *              pass_begin / cmd_* / pass_end -> frame_end itself;
 *            - engine-driven: the platform loop calls abyssal_engine_frame()
 *              once per displayed frame, which is written with those public
 *              primitives only and calls the callbacks of config.app
 *              (update once per fixed step, render when the frame is not
 *              skipped).
 *          The engine keeps the deterministic fixed-timestep scheduler (number
 *          of steps, interpolation factor, input batching), the surface
 *          lifecycle and the presentation; the host never presents after it.
 *
 *          Status vocabulary = AbyssalReturnCode (core/return_codes.h and the
 *          *_exceptions.h X-macro tables).
 *
 *          Threading contract: the ENGINE THREAD is the thread that calls
 *          abyssal_engine_create. Every function of an instance runs on it,
 *          the app callbacks included (they are called from inside the call
 *          that triggers them). No function locks. Each function below is
 *          tagged [engine thread] (any engine state allowed by its
 *          documentation), [engine thread, outside a pass] (creation
 *          functions) or [in a pass] (cmd_*); destruction functions are
 *          [engine thread, any state] (deferred destruction). With
 *          settings.debug and host.thread_id set, every entry point compares
 *          the calling thread with the engine thread and refuses a call from
 *          another one with ENGINE_THREAD_EXCEPTION (no check otherwise: zero
 *          cost). The steady-state frame path does not allocate. One
 *          exception (Mission 0009): abyssal_engine_audio_render runs on the
 *          host's audio thread; it takes the mixer stream, never the engine,
 *          and touches no engine state (engine/audio.h).
 *
 *          Memory: every host byte of the engine state (central state, copies
 *          of descriptions, pools of run-time objects) is obtained from the
 *          host allocator of abyssal_engine_config.allocator (default: the C
 *          library, aligned). Allocations happen only on the creation path
 *          (create, create_*, update_buffer of a STATIC buffer, surface
 *          events), never per frame; destroy_* never allocates. GPU memory
 *          (buffers, staging) comes from the engine's own GPU allocator: few
 *          large device allocations sub-allocated per resource; none per frame
 *          in steady state. Every byte is counted per use (HOST, GPU, STAGING,
 *          AUDIO) by the memory policy of config.memory: FREE (default: counted,
 *          never refused) or CONTROLLED (budgets per category and in total,
 *          explicit refusals with MEMORY_BUDGET_EXCEEDED_EXCEPTION and a
 *          refusal detail, reclaimer callbacks, forced infrastructure
 *          allocations counted and reported); see "Memory policy" below.
 *
 *          GPU lifetime: a destroyed object is released (Vulkan objects, copy,
 *          slot) only once the GPU finished every frame that may use it
 *          (deferred destruction by frame serial, at most
 *          retire_per_frame = 64 per frame_begin, the rest later, never
 *          dropped). A full device wait happens ONLY for a swapchain
 *          recreation (resize, out of date / suboptimal), a surface loss
 *          and abyssal_engine_destroy.
 *
 * @par Français
 *          Contrat public de libabyssal_engine : bibliothèque passive, sans
 *          jeu. Mode piloté par l'application (primitives de frame) et mode
 *          piloté par l'engine (abyssal_engine_frame + callbacks), le second
 *          écrit uniquement avec les primitives publiques du premier.
 *          L'engine garde l'ordonnanceur à pas fixe, la surface et la
 *          présentation ; un seul thread engine (vérifié en debug).
 *
 * @note    Abyssal Engine
 */

#ifndef _INC_ABYSSAL_ENGINE_H_
#define _INC_ABYSSAL_ENGINE_H_

#include <stddef.h>
#include <stdint.h>

#include "core/return_codes.h"

#ifdef __cplusplus
extern "C"
{
#endif

/* Keep the original API declaration order and share this linkage block.
 * Domain headers provide their own dependencies and linkage when included directly. */
#include "engine/core.h"
#include "engine/pipeline_types.h"
#include "engine/memory_types.h"
#include "engine/events.h"
#include "engine/config.h"
#include "engine/frame_types.h"
#include "engine/lifecycle.h"
#include "engine/pipelines.h"
#include "engine/buffers.h"
#include "engine/textures.h"
#include "engine/binding_sets.h"
#include "engine/memory.h"
#include "engine/frame_commands.h"
#include "engine/assets.h"
#include "engine/audio.h"
#include "engine/frame_loop.h"
#include "engine/utilities.h"

#ifdef __cplusplus
}
#endif

#endif /* _INC_ABYSSAL_ENGINE_H_ */
