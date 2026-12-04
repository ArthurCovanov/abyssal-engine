/**
 * @file    audio_quality.h
 * @brief   INTERNAL: pure audio quality model (Mission 0011): presets, size
 *          negotiation of the settings input, validation matrix, tuning
 *          resolution, effective settings and reason bits, derived level.
 *
 * @details No engine state, no allocation: core/engine_audio.c gathers the
 *          availability inputs (build, library, slot, overflow latch, open
 *          capacity) on the owner thread and calls these functions. Only the
 *          features implemented by this build can be effective: SPATIAL (LOW,
 *          our mixer) and HRTF (stage 2, optional Steam Audio backend); every
 *          later-stage feature and mode is dropped from the effective settings
 *          with ABYSSAL_AUDIO_REASON_NOT_COMPILED.
 *
 * @par Français
 *          Modèle pur de qualité audio : préréglages, validation, réglages
 *          effectifs et raisons, niveau dérivé.
 *
 * @note    Abyssal Engine
 */

#ifndef _INC_AUDIO_QUALITY_H_
#define _INC_AUDIO_QUALITY_H_

#include <stdint.h>

#include "api/engine/audio.h"
#include "core/engine_tuning.h"

/** Availability of the optional spatial backend for one effective computation (owner thread). */
typedef struct audio_quality_availability
{
	uint32_t steam_compiled;   /**< The build has the Steam Audio backend. */
	uint32_t steam_library;    /**< Its library is loadable (probed). */
	uint32_t context_busy;     /**< Another engine (or a pinned generation) holds the process spatial context. */
	uint32_t overflow_latched; /**< THIS engine's arena overflowed (sticky until audio close). */
	uint32_t audio_open;       /**< The mixer is open (open-time rules apply). */
	uint32_t context_open;     /**< This engine opened a spatial context at audio open. */
	uint32_t context_sources;  /**< Binaural effects created at open (0 without context). */
	uint32_t open_reason;      /**< Why the last audio open created no context although HRTF was requested (reason bit). */
	uint32_t max_voices;       /**< Clamp of max_simulated_sources. */
} audio_quality_availability;

/** Feature bits known to this API version. */
#define AUDIO_QUALITY_KNOWN_FEATURES 0x7Fu

/** Features this build can render (later-stage bits are NOT_COMPILED). */
#define AUDIO_QUALITY_IMPLEMENTED_FEATURES (ABYSSAL_AUDIO_FEATURE_SPATIAL | ABYSSAL_AUDIO_FEATURE_HRTF)

/**
 * @brief   Preset bundle of level, fields resolved to their tuning defaults.
 * @param   level   OFF..ULTRA.
 * @param   tuning  Defaults.
 * @param   out     Output (size = sizeof).
 * @return  1, or 0 for CUSTOM / unknown levels (out untouched).
 */
int audio_quality_get_preset(uint32_t level, const engine_tuning* tuning, abyssal_engine_audio_settings* out);

/**
 * @brief   Size negotiation of a settings input: copy min(size, sizeof) bytes,
 *          fill the missing tail from current, require zero bytes beyond the
 *          engine's sizeof. out->size = sizeof.
 * @param   in       Caller's struct (in->size bytes readable).
 * @param   current  Complete settings that supply the missing tail fields.
 * @param   out      Output.
 * @return  RETURN_SUCCESS or INVALID_PARAMETER_EXCEPTION (size < 8, not a whole
 *          field, non-zero unknown tail).
 */
int audio_quality_read_request(const abyssal_engine_audio_settings* in, const abyssal_engine_audio_settings* current,
                               abyssal_engine_audio_settings* out);

/**
 * @brief   Validation matrix (ABI fields, then dependency rows).
 * @param   settings  Complete settings (after audio_quality_read_request).
 * @return  RETURN_SUCCESS or INVALID_PARAMETER_EXCEPTION.
 */
int audio_quality_validate(const abyssal_engine_audio_settings* settings);

/**
 * @brief   Fields left at 0 take their tuning default (see abyssal_engine_audio_settings).
 * @param   settings  In / out.
 * @param   tuning    Defaults.
 */
void audio_quality_resolve(abyssal_engine_audio_settings* settings, const engine_tuning* tuning);

/**
 * @brief   Effective settings of a VALID resolved request: requested AND
 *          implemented AND available, clamped. With the overflow latch the
 *          result is the whole resolved LOW preset (SPATIAL requested) or the
 *          whole OFF preset, field-identical.
 * @param   requested  Validated, resolved request.
 * @param   avail      Availability inputs.
 * @param   tuning     Defaults of the presets.
 * @param   effective  Output.
 * @param   reasons    Output: ABYSSAL_AUDIO_REASON_* explaining effective < requested.
 */
void audio_quality_effective(const abyssal_engine_audio_settings* requested, const audio_quality_availability* avail,
                             const engine_tuning* tuning, abyssal_engine_audio_settings* effective, uint32_t* reasons);

/**
 * @brief   Whether requested needs a Steam Audio context that the backend could provide now.
 * @param   requested  Validated, resolved request.
 * @param   avail      Availability inputs.
 * @return  1 when HRTF is requested and nothing but the missing context would prevent it.
 */
int audio_quality_needs_context(const abyssal_engine_audio_settings* requested, const audio_quality_availability* avail);

/**
 * @brief   Level of effective settings.
 * @param   effective  Effective settings.
 * @param   tuning     Defaults of the presets.
 * @return  OFF..ULTRA when they equal a resolved preset field by field, else CUSTOM.
 */
uint32_t audio_quality_derive_level(const abyssal_engine_audio_settings* effective, const engine_tuning* tuning);

#endif /* _INC_AUDIO_QUALITY_H_ */
