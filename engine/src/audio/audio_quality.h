/**
 * @file    audio_quality.h
 * @brief   INTERNAL: Pure Stage 0 audio quality model (preset derivation, validation, clamping, reasons).
 *
 * @note    Abyssal Engine
 */

#ifndef _INC_AUDIO_QUALITY_H_
#define _INC_AUDIO_QUALITY_H_

#include <stdint.h>
#include "api/engine/audio.h"
#include "core/engine_tuning.h"

#if defined(__cplusplus) && !defined(_INC_ABYSSAL_ENGINE_H_)
extern "C"
{
#endif

/** Availability state for audio features / capabilities. */
typedef struct audio_quality_availability
{
	uint8_t library_available;
	uint8_t scene_present;
	uint8_t bake_present;
	uint8_t probes_present;
	uint8_t spatial_context_busy;
	uint8_t compiled;
} audio_quality_availability;

/** Capacity limits for audio settings. */
typedef struct audio_quality_capacity
{
	uint32_t max_voices;
} audio_quality_capacity;

/** Get predefined preset settings bundle for level [0..4]. Returns 1 on success, 0 on CUSTOM or invalid. */
int audio_quality_get_preset(uint32_t level, const engine_tuning* tuning, abyssal_engine_audio_settings* out);

/** Resolve 0 (default) fields in settings to tuning defaults. */
void audio_quality_resolve_defaults(abyssal_engine_audio_settings* settings, const engine_tuning* tuning);

/** Validate structural rules, clamp max_simulated_sources, and compute effective settings and reasons.
 *  Returns RETURN_SUCCESS (0) or an error code (e.g. INVALID_PARAMETER_EXCEPTION). */
int audio_quality_validate_and_clamp(const abyssal_engine_audio_settings* requested,
                                     const audio_quality_availability* avail,
                                     const audio_quality_capacity* cap,
                                     abyssal_engine_audio_settings* effective,
                                     uint32_t* reasons);

/** Derive quality level [0..4 or 255 (CUSTOM)] from effective settings and tuning. */
uint32_t audio_quality_derive_level(const abyssal_engine_audio_settings* effective, const engine_tuning* tuning);

#if defined(__cplusplus) && !defined(_INC_ABYSSAL_ENGINE_H_)
}
#endif

#endif /* _INC_AUDIO_QUALITY_H_ */
