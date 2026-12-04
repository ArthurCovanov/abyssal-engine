/**
 * @file    audio_quality.c
 * @brief   Pure audio quality model (see audio_quality.h).
 *
 * @note    Abyssal Engine
 */

#include <stddef.h>
#include <string.h>

#include "audio/audio_quality.h"
#include "core/return_codes.h"

/** Every feature of a level, cumulative (spec §1 table). */
#define FEATURES_LOW ABYSSAL_AUDIO_FEATURE_SPATIAL
#define FEATURES_MEDIUM (FEATURES_LOW | ABYSSAL_AUDIO_FEATURE_HRTF | ABYSSAL_AUDIO_FEATURE_OCCLUSION | ABYSSAL_AUDIO_FEATURE_AIR_ABSORPTION)
#define FEATURES_HIGH (FEATURES_MEDIUM | ABYSSAL_AUDIO_FEATURE_TRANSMISSION | ABYSSAL_AUDIO_FEATURE_REVERB)
#define FEATURES_ULTRA (FEATURES_HIGH | ABYSSAL_AUDIO_FEATURE_PATHING)

static int realtime_mode(uint32_t mode)
{
	return ABYSSAL_AUDIO_REFLECTIONS_REALTIME == mode || ABYSSAL_AUDIO_REFLECTIONS_BAKED_THEN_REALTIME == mode;
}

int audio_quality_get_preset(uint32_t level, const engine_tuning* tuning, abyssal_engine_audio_settings* out)
{
	abyssal_engine_audio_settings preset;
	memset(&preset, 0, sizeof(preset));
	preset.size = (uint32_t)sizeof(preset);
	switch(level)
	{
	case ABYSSAL_AUDIO_QUALITY_OFF:
		break;
	case ABYSSAL_AUDIO_QUALITY_LOW:
		preset.features = FEATURES_LOW;
		break;
	case ABYSSAL_AUDIO_QUALITY_MEDIUM:
		preset.features = FEATURES_MEDIUM;
		break;
	case ABYSSAL_AUDIO_QUALITY_HIGH:
		preset.features = FEATURES_HIGH;
		preset.reflection_mode = ABYSSAL_AUDIO_REFLECTIONS_BAKED;
		preset.reverb_mode = ABYSSAL_AUDIO_REVERB_CONVOLUTION;
		break;
	case ABYSSAL_AUDIO_QUALITY_ULTRA:
		preset.features = FEATURES_ULTRA;
		preset.reflection_mode = ABYSSAL_AUDIO_REFLECTIONS_REALTIME;
		preset.reverb_mode = ABYSSAL_AUDIO_REVERB_CONVOLUTION;
		break;
	default:
		return 0; // CUSTOM is never a preset
	}
	audio_quality_resolve(&preset, tuning);
	*out = preset;
	return 1;
}

int audio_quality_read_request(const abyssal_engine_audio_settings* in, const abyssal_engine_audio_settings* current,
                               abyssal_engine_audio_settings* out)
{
	const uint32_t size = in->size;
	const uint32_t own = (uint32_t)sizeof(*out);
	if(size < 2u * (uint32_t)sizeof(uint32_t) || 0u != size % (uint32_t)sizeof(uint32_t))
		return (int)INVALID_PARAMETER_EXCEPTION;
	if(size > own)
	{
		// A newer caller's fields this engine does not know must be 0 (they would be silently ignored otherwise)
		const unsigned char* tail = (const unsigned char*)in + own;
		uint32_t i = 0;
		for(i = 0; i < size - own; i++)
			if(0u != tail[i])
				return (int)INVALID_PARAMETER_EXCEPTION;
	}
	*out = *current;
	memcpy(out, in, (size < own) ? size : own);
	out->size = own;
	return (int)RETURN_SUCCESS;
}

int audio_quality_validate(const abyssal_engine_audio_settings* s)
{
	uint32_t i = 0;
	// 1. ABI fields
	for(i = 0; i < (uint32_t)(sizeof(s->reserved) / sizeof(s->reserved[0])); i++)
		if(0u != s->reserved[i])
			return (int)INVALID_PARAMETER_EXCEPTION;
	if(0u != (s->features & ~(uint32_t)AUDIO_QUALITY_KNOWN_FEATURES))
		return (int)INVALID_PARAMETER_EXCEPTION;
	if(s->reflection_mode > (uint32_t)ABYSSAL_AUDIO_REFLECTIONS_BAKED_THEN_REALTIME
	   || s->reverb_mode > (uint32_t)ABYSSAL_AUDIO_REVERB_CONVOLUTION)
		return (int)INVALID_PARAMETER_EXCEPTION;
	// 2. Dependency rows (spec §4, in table order)
	if(0u != s->features && 0u == (s->features & ABYSSAL_AUDIO_FEATURE_SPATIAL))
		return (int)INVALID_PARAMETER_EXCEPTION; // every feature needs poses
	if(0u != (s->features & ABYSSAL_AUDIO_FEATURE_TRANSMISSION) && 0u == (s->features & ABYSSAL_AUDIO_FEATURE_OCCLUSION))
		return (int)INVALID_PARAMETER_EXCEPTION; // transmission is computed on occluded paths
	if(ABYSSAL_AUDIO_REFLECTIONS_NONE != s->reflection_mode && ABYSSAL_AUDIO_REVERB_NONE == s->reverb_mode)
		return (int)INVALID_PARAMETER_EXCEPTION; // reflections render through the reverb path
	if(realtime_mode(s->reflection_mode) && ABYSSAL_AUDIO_REVERB_PARAMETRIC == s->reverb_mode)
		return (int)INVALID_PARAMETER_EXCEPTION; // our rule: ray-traced reflections need CONVOLUTION
	if((0u != s->reflection_rays || 0u != s->reflection_bounces) && !realtime_mode(s->reflection_mode))
		return (int)INVALID_PARAMETER_EXCEPTION; // meaningless without real-time reflections
	return (int)RETURN_SUCCESS;
}

void audio_quality_resolve(abyssal_engine_audio_settings* s, const engine_tuning* tuning)
{
	if(0u == s->features && ABYSSAL_AUDIO_REFLECTIONS_NONE == s->reflection_mode && ABYSSAL_AUDIO_REVERB_NONE == s->reverb_mode)
	{
		// OFF: nothing to resolve, the bundle stays all zero (no spatial budget)
		s->max_simulated_sources = 0u;
		s->simulation_rate_hz = 0u;
		return;
	}
	if(0u == s->max_simulated_sources)
		s->max_simulated_sources = tuning->audio_max_simulated_sources;
	if(0u == s->simulation_rate_hz)
		s->simulation_rate_hz = tuning->audio_simulation_rate_hz;
	if(realtime_mode(s->reflection_mode))
	{
		if(0u == s->reflection_rays)
			s->reflection_rays = tuning->audio_reflection_rays;
		if(0u == s->reflection_bounces)
			s->reflection_bounces = tuning->audio_reflection_bounces;
	}
}

/** Why HRTF is not possible now (0 = possible), context aside. */
static uint32_t hrtf_block(const abyssal_engine_audio_settings* r, const audio_quality_availability* a)
{
	if(!a->steam_compiled)
		return ABYSSAL_AUDIO_REASON_NOT_COMPILED;
	if(!a->steam_library)
		return ABYSSAL_AUDIO_REASON_LIBRARY_MISSING;
	if(a->overflow_latched)
		return ABYSSAL_AUDIO_REASON_SPATIAL_MEMORY_OVERFLOW;
	if(a->context_busy)
		return ABYSSAL_AUDIO_REASON_SPATIAL_CONTEXT_BUSY;
	if(0u == r->max_simulated_sources || 0u == a->max_voices)
		return ABYSSAL_AUDIO_REASON_BUDGET;
	return 0u;
}

int audio_quality_needs_context(const abyssal_engine_audio_settings* requested, const audio_quality_availability* avail)
{
	return 0u != (requested->features & ABYSSAL_AUDIO_FEATURE_HRTF) && 0u == hrtf_block(requested, avail);
}

void audio_quality_effective(const abyssal_engine_audio_settings* requested, const audio_quality_availability* avail,
                             const engine_tuning* tuning, abyssal_engine_audio_settings* effective, uint32_t* reasons)
{
	abyssal_engine_audio_settings e = *requested;
	uint32_t why = 0;
	e.size = (uint32_t)sizeof(e);
	if(avail->overflow_latched)
	{
		// Sticky degradation: the WHOLE resolved LOW (or OFF) bundle, field-identical, never a masked copy
		(void)audio_quality_get_preset((0u != (requested->features & ABYSSAL_AUDIO_FEATURE_SPATIAL))
		                                   ? (uint32_t)ABYSSAL_AUDIO_QUALITY_LOW
		                                   : (uint32_t)ABYSSAL_AUDIO_QUALITY_OFF,
		                               tuning, effective);
		*reasons = ABYSSAL_AUDIO_REASON_SPATIAL_MEMORY_OVERFLOW;
		return;
	}
	if(e.max_simulated_sources > avail->max_voices)
		e.max_simulated_sources = avail->max_voices; // clamp, visible in the effective settings
	// Later-stage features and modes are not in this build
	if(0u != (e.features & ~(uint32_t)AUDIO_QUALITY_IMPLEMENTED_FEATURES) || ABYSSAL_AUDIO_REFLECTIONS_NONE != e.reflection_mode
	   || ABYSSAL_AUDIO_REVERB_NONE != e.reverb_mode)
		why |= ABYSSAL_AUDIO_REASON_NOT_COMPILED;
	e.features &= AUDIO_QUALITY_IMPLEMENTED_FEATURES;
	e.reflection_mode = ABYSSAL_AUDIO_REFLECTIONS_NONE;
	e.reverb_mode = ABYSSAL_AUDIO_REVERB_NONE;
	e.reflection_rays = 0u;
	e.reflection_bounces = 0u;
	if(0u != (e.features & ABYSSAL_AUDIO_FEATURE_HRTF))
	{
		uint32_t block = hrtf_block(&e, avail);
		if(0u == block && avail->audio_open)
		{
			// Open-time capacity: no context created at open (its reason was kept), or fewer effects than asked
			if(!avail->context_open)
				block = (0u != avail->open_reason) ? avail->open_reason : ABYSSAL_AUDIO_REASON_BUDGET;
			else if(e.max_simulated_sources > avail->context_sources)
				e.max_simulated_sources = avail->context_sources;
		}
		if(0u != block)
		{
			e.features &= ~(uint32_t)ABYSSAL_AUDIO_FEATURE_HRTF;
			why |= block;
		}
	}
	if(0u == e.features)
	{
		// Nothing spatial survives: the OFF bundle exactly (no stray budget fields)
		(void)audio_quality_get_preset((uint32_t)ABYSSAL_AUDIO_QUALITY_OFF, tuning, &e);
	}
	*effective = e;
	*reasons = why;
}

uint32_t audio_quality_derive_level(const abyssal_engine_audio_settings* effective, const engine_tuning* tuning)
{
	abyssal_engine_audio_settings e = *effective;
	uint32_t level = 0;
	audio_quality_resolve(&e, tuning);
	for(level = (uint32_t)ABYSSAL_AUDIO_QUALITY_OFF; level <= (uint32_t)ABYSSAL_AUDIO_QUALITY_ULTRA; level++)
	{
		abyssal_engine_audio_settings p;
		(void)audio_quality_get_preset(level, tuning, &p);
		if(e.features == p.features && e.max_simulated_sources == p.max_simulated_sources
		   && e.simulation_rate_hz == p.simulation_rate_hz && e.reflection_rays == p.reflection_rays
		   && e.reflection_bounces == p.reflection_bounces && e.reflection_mode == p.reflection_mode
		   && e.reverb_mode == p.reverb_mode)
			return level;
	}
	return ABYSSAL_AUDIO_QUALITY_CUSTOM;
}
