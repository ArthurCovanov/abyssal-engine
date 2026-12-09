/**
 * @file    audio_steam.h
 * @brief   INTERNAL: owner side of the optional Steam Audio backend (Mission
 *          0011 stage 2): run-time library probe, one spatial context per
 *          process (X6), default HRTF and a pool of binaural effects created at
 *          audio open, drain then ordered release at close.
 *
 * @details The build file selects the implementation, never an `#ifdef`
 *          (CONVENTIONS §7.7): audio/steam/audio_steam.c with CMake
 *          ABYSSAL_AUDIO_STEAM=ON / Makefile AUDIO_STEAM=1 (loads
 *          phonon.dll / libphonon.so at run time, links nothing), else
 *          audio/steam/audio_steam_none.c (NOT_COMPILED). Every function runs on
 *          the engine (owner) thread. Only the measured configuration is ever
 *          created: context with the allocator trampolines, default HRTF,
 *          bilinear binaural effects (mono in, stereo out) at the mixer rate and
 *          AUDIO_SPATIAL_BLOCK frames; no simulator, scene, reflection, pathing,
 *          Embree, OpenCL, TAN or bake path exists in this build.
 *
 * @par Français
 *          Côté propriétaire du backend Steam Audio optionnel : sonde de la
 *          bibliothèque, contexte unique par processus, HRTF et effets
 *          binauraux créés à l'ouverture, drainage puis libération ordonnée.
 *
 * @note    Abyssal Engine
 */

#ifndef _INC_AUDIO_STEAM_H_
#define _INC_AUDIO_STEAM_H_

#include <stddef.h>
#include <stdint.h>

#include "api/engine.h"
#include "audio/audio_spatial_render.h"
#include "audio/steam/audio_steam_alloc.h"
#include "core/engine_tuning.h"
#include "memory/allocator.h"

/** Owner-only entry points resolved from the library (the render side uses audio_spatial_api). */
typedef struct audio_steam_owner_api
{
	audio_spatial_fn context_create;          /**< iplContextCreate. */
	audio_spatial_fn context_release;         /**< iplContextRelease. */
	audio_spatial_fn hrtf_create;             /**< iplHRTFCreate. */
	audio_spatial_fn hrtf_release;            /**< iplHRTFRelease. */
	audio_spatial_fn binaural_effect_create;  /**< iplBinauralEffectCreate. */
	audio_spatial_fn binaural_effect_release; /**< iplBinauralEffectRelease. */
} audio_steam_owner_api;

/** Per-engine backend state (inside abyssal_engine; owner thread only). */
typedef struct audio_steam_state
{
	void* library;                 /**< Loaded module (NULL before the probe or when missing). */
	uint32_t probed;               /**< 1 after the first probe (never retried: missing stays missing). */
	uint32_t library_ok;           /**< Every entry point resolved. */
	uint32_t version;              /**< (major << 16) | (minor << 8) | patch of the headers the build expects. */
	uint32_t pinned;               /**< A failed drain kept the generation (slot, arena, SDK objects) alive. */
	audio_spatial_api render_api;  /**< Apply table handed to the render side. */
	audio_steam_owner_api owner;   /**< Create / release table. */
	steam_arena* arena;            /**< Current generation (NULL when none). */
	void* context;                 /**< IPLContext of the generation. */
	void* hrtf;                    /**< IPLHRTF of the generation. */
	audio_spatial_stream* stream;  /**< Render side carved in the engine audio block (NULL when none). */
	uint32_t effect_count;         /**< Binaural effects created at open. */
	uint32_t open_reason;          /**< Reason bit of the last open that created no context (0 = none). */
	uint32_t overflow_latched;     /**< Sticky for the current generation (copied from the ledger). */
	uint32_t overflow_logged;      /**< The one log line of this generation was written. */
	uint64_t spill_mirrored;       /**< Live spill bytes currently mirrored into the AUDIO accounting. */
	/* Spill totals of this engine's CLOSED generations (carried, spec "Accounting") */
	uint64_t closed_total;
	uint64_t closed_allocations;
	uint64_t closed_frees;
	uint64_t closed_failures;
	uint64_t spill_peak;           /**< Highest spill current sampled since the last peak reset (all generations). */
} audio_steam_state;

/** Arena usable bytes for effects binaural effects (engine_tuning, measured steps). */
size_t audio_steam_arena_bytes(const engine_tuning* tuning, uint32_t effects);

/** @brief 1 when this build has the backend. */
uint32_t audio_steam_compiled(void);

/**
 * @brief   Load the library and resolve the entry points once (owner thread).
 * @return  1 usable, 0 missing / incomplete (LIBRARY_MISSING) or not compiled.
 */
uint32_t audio_steam_probe(audio_steam_state* state);

/**
 * @brief   Create this engine's spatial generation at audio open: claim the
 *          process slot, one budget-admitted AUDIO arena (engine_memory_alloc,
 *          before the SDK is entered), publish it, then context, HRTF and
 *          effects. Any failure unwinds completely (drain, ordered release,
 *          unpublish, arena freed, slot released) and leaves no context; if
 *          the allocator gate does not drain, the partial generation is pinned
 *          instead (released by the next audio_steam_close that drains).
 * @param   state        Backend state (probed OK).
 * @param   memory       Engine allocator (AUDIO category).
 * @param   tuning       Arena sizes, drain polls.
 * @param   sample_rate  Mixer rate.
 * @param   effects      Binaural effects to create (>= 1).
 * @param   stream       Render side to fill (carved by the caller in its AUDIO block).
 * @param   storage      effects entries of audio_spatial_effect for stream.
 * @return  0 on success (stream ready, context open), else the reason bit:
 *          SPATIAL_CONTEXT_BUSY, BUDGET (arena refused), LIBRARY_MISSING (library
 *          not loadable), SPATIAL_INIT_FAILED (library loaded, an SDK create
 *          failed: unwound, or pinned when the allocator gate did not drain),
 *          NOT_COMPILED.
 */
uint32_t audio_steam_open(audio_steam_state* state, engine_memory* memory, const engine_tuning* tuning,
                          uint32_t sample_rate, uint32_t effects, audio_spatial_stream* stream,
                          audio_spatial_effect* storage);

/**
 * @brief   Close the generation: cut admission, drain (bounded polls), ordered
 *          release of effects, HRTF and context, unpublish, free the arena,
 *          release the slot. The caller already stopped the renderer.
 * @return  1 closed; 0 the drain failed: everything stays pinned (the slot
 *          stays busy, the arena stays counted) until a later call drains.
 */
int audio_steam_close(audio_steam_state* state, engine_memory* memory, const engine_tuning* tuning);

/** @brief Unload the library at engine destroy (kept when a generation is pinned). */
void audio_steam_unload(audio_steam_state* state);

#endif /* _INC_AUDIO_STEAM_H_ */
