/**
 * @file    audio_quality.c
 * @brief   Pure Stage 0 audio quality model implementation.
 *
 * @note    Abyssal Engine
 */

#include "audio/audio_quality.h"
#include "core/return_codes.h"
#include <string.h>

int audio_quality_get_preset(uint32_t level, const engine_tuning* tuning, abyssal_engine_audio_settings* out)
{
	if (NULL == out)
	{
		return 0;
	}
	engine_tuning def_tuning;
	if (NULL == tuning)
	{
		engine_tuning_defaults(&def_tuning);
		tuning = &def_tuning;
	}

	memset(out, 0, sizeof(*out));
	out->size = (uint32_t)sizeof(*out);

	switch (level)
	{
	case ABYSSAL_AUDIO_QUALITY_OFF:
		/* OFF: integer non-spatial mixer, no features */
		out->features = 0;
		out->max_simulated_sources = 0;
		out->simulation_rate_hz = 0;
		out->reflection_rays = 0;
		out->reflection_bounces = 0;
		out->reflection_mode = ABYSSAL_AUDIO_REFLECTIONS_NONE;
		out->reverb_mode = ABYSSAL_AUDIO_REVERB_NONE;
		return 1;

	case ABYSSAL_AUDIO_QUALITY_LOW:
		/* LOW: 3D positional (distance attenuation + azimuth to pan), no HRTF */
		out->features = ABYSSAL_AUDIO_FEATURE_SPATIAL;
		out->max_simulated_sources = tuning->audio_max_simulated_sources;
		out->simulation_rate_hz = tuning->audio_simulation_rate_hz;
		out->reflection_rays = 0;
		out->reflection_bounces = 0;
		out->reflection_mode = ABYSSAL_AUDIO_REFLECTIONS_NONE;
		out->reverb_mode = ABYSSAL_AUDIO_REVERB_NONE;
		return 1;

	case ABYSSAL_AUDIO_QUALITY_MEDIUM:
		/* MEDIUM: + HRTF, + direct simulation (occlusion, air absorption), parametric reverb */
		out->features = ABYSSAL_AUDIO_FEATURE_SPATIAL |
						ABYSSAL_AUDIO_FEATURE_HRTF |
						ABYSSAL_AUDIO_FEATURE_OCCLUSION |
						ABYSSAL_AUDIO_FEATURE_AIR_ABSORPTION;
		out->max_simulated_sources = tuning->audio_max_simulated_sources;
		out->simulation_rate_hz = tuning->audio_simulation_rate_hz;
		out->reflection_rays = 0;
		out->reflection_bounces = 0;
		out->reflection_mode = ABYSSAL_AUDIO_REFLECTIONS_NONE;
		out->reverb_mode = ABYSSAL_AUDIO_REVERB_PARAMETRIC;
		return 1;

	case ABYSSAL_AUDIO_QUALITY_HIGH:
		/* HIGH: + transmission, + reverb convolution, + baked reflections */
		out->features = ABYSSAL_AUDIO_FEATURE_SPATIAL |
						ABYSSAL_AUDIO_FEATURE_HRTF |
						ABYSSAL_AUDIO_FEATURE_OCCLUSION |
						ABYSSAL_AUDIO_FEATURE_AIR_ABSORPTION |
						ABYSSAL_AUDIO_FEATURE_TRANSMISSION |
						ABYSSAL_AUDIO_FEATURE_REVERB;
		out->max_simulated_sources = tuning->audio_max_simulated_sources;
		out->simulation_rate_hz = tuning->audio_simulation_rate_hz;
		out->reflection_rays = 0;
		out->reflection_bounces = 0;
		out->reflection_mode = ABYSSAL_AUDIO_REFLECTIONS_BAKED;
		out->reverb_mode = ABYSSAL_AUDIO_REVERB_CONVOLUTION;
		return 1;

	case ABYSSAL_AUDIO_QUALITY_ULTRA:
		/* ULTRA: + real-time reflections, + pathing */
		out->features = ABYSSAL_AUDIO_FEATURE_SPATIAL |
						ABYSSAL_AUDIO_FEATURE_HRTF |
						ABYSSAL_AUDIO_FEATURE_OCCLUSION |
						ABYSSAL_AUDIO_FEATURE_AIR_ABSORPTION |
						ABYSSAL_AUDIO_FEATURE_TRANSMISSION |
						ABYSSAL_AUDIO_FEATURE_REVERB |
						ABYSSAL_AUDIO_FEATURE_PATHING;
		out->max_simulated_sources = tuning->audio_max_simulated_sources;
		out->simulation_rate_hz = tuning->audio_simulation_rate_hz;
		out->reflection_rays = tuning->audio_reflection_rays;
		out->reflection_bounces = tuning->audio_reflection_bounces;
		out->reflection_mode = ABYSSAL_AUDIO_REFLECTIONS_REALTIME;
		out->reverb_mode = ABYSSAL_AUDIO_REVERB_CONVOLUTION;
		return 1;

	default:
		return 0; /* CUSTOM or invalid level */
	}
}

void audio_quality_resolve_defaults(abyssal_engine_audio_settings* settings, const engine_tuning* tuning)
{
	if (NULL == settings)
	{
		return;
	}
	engine_tuning def_tuning;
	if (NULL == tuning)
	{
		engine_tuning_defaults(&def_tuning);
		tuning = &def_tuning;
	}

	if (0 == settings->max_simulated_sources)
	{
		settings->max_simulated_sources = tuning->audio_max_simulated_sources;
	}
	if (0 == settings->simulation_rate_hz)
	{
		settings->simulation_rate_hz = tuning->audio_simulation_rate_hz;
	}
	if (0 == settings->reflection_rays && (settings->reflection_mode == ABYSSAL_AUDIO_REFLECTIONS_REALTIME ||
											settings->reflection_mode == ABYSSAL_AUDIO_REFLECTIONS_BAKED_THEN_REALTIME))
	{
		settings->reflection_rays = tuning->audio_reflection_rays;
	}
	if (0 == settings->reflection_bounces && (settings->reflection_mode == ABYSSAL_AUDIO_REFLECTIONS_REALTIME ||
											  settings->reflection_mode == ABYSSAL_AUDIO_REFLECTIONS_BAKED_THEN_REALTIME))
	{
		settings->reflection_bounces = tuning->audio_reflection_bounces;
	}
}

int audio_quality_validate_and_clamp(const abyssal_engine_audio_settings* requested,
                                     const audio_quality_availability* avail,
                                     const audio_quality_capacity* cap,
                                     abyssal_engine_audio_settings* effective,
                                     uint32_t* reasons)
{
	if (NULL == requested || NULL == effective || NULL == reasons)
	{
		return (int)NULL_POINTER_EXCEPTION;
	}

	if (requested->size < (uint32_t)sizeof(uint32_t))
	{
		return (int)INVALID_PARAMETER_EXCEPTION;
	}

	/* Check reserved fields */
	for (size_t i = 0; i < sizeof(requested->reserved) / sizeof(requested->reserved[0]); ++i)
	{
		if (requested->reserved[i] != 0)
		{
			return (int)INVALID_PARAMETER_EXCEPTION;
		}
	}

	/* Check unknown feature bits (only bits 0 to 6 are valid) */
	uint32_t valid_features_mask = ABYSSAL_AUDIO_FEATURE_SPATIAL |
								   ABYSSAL_AUDIO_FEATURE_HRTF |
								   ABYSSAL_AUDIO_FEATURE_OCCLUSION |
								   ABYSSAL_AUDIO_FEATURE_AIR_ABSORPTION |
								   ABYSSAL_AUDIO_FEATURE_TRANSMISSION |
								   ABYSSAL_AUDIO_FEATURE_REVERB |
								   ABYSSAL_AUDIO_FEATURE_PATHING;
	if ((requested->features & ~valid_features_mask) != 0)
	{
		return (int)INVALID_PARAMETER_EXCEPTION;
	}

	/* Validation Matrix Rule 1: any feature bit without SPATIAL */
	if (requested->features != 0 && (requested->features & ABYSSAL_AUDIO_FEATURE_SPATIAL) == 0)
	{
		return (int)INVALID_PARAMETER_EXCEPTION;
	}

	/* Validation Matrix Rule 2: TRANSMISSION without OCCLUSION */
	if ((requested->features & ABYSSAL_AUDIO_FEATURE_TRANSMISSION) != 0 &&
		(requested->features & ABYSSAL_AUDIO_FEATURE_OCCLUSION) == 0)
	{
		return (int)INVALID_PARAMETER_EXCEPTION;
	}

	/* Validation Matrix Rule 6: reflection_mode != NONE and reverb_mode == NONE */
	if (requested->reflection_mode != ABYSSAL_AUDIO_REFLECTIONS_NONE &&
		requested->reverb_mode == ABYSSAL_AUDIO_REVERB_NONE)
	{
		return (int)INVALID_PARAMETER_EXCEPTION;
	}

	/* Validation Matrix Rule 7: reflection_mode REALTIME / BAKED_THEN_REALTIME with reverb_mode PARAMETRIC */
	if ((requested->reflection_mode == ABYSSAL_AUDIO_REFLECTIONS_REALTIME ||
		 requested->reflection_mode == ABYSSAL_AUDIO_REFLECTIONS_BAKED_THEN_REALTIME) &&
		requested->reverb_mode == ABYSSAL_AUDIO_REVERB_PARAMETRIC)
	{
		return (int)INVALID_PARAMETER_EXCEPTION;
	}

	/* Validation Matrix Rule 8: reflection_rays / reflection_bounces without REALTIME / BAKED_THEN_REALTIME */
	if ((requested->reflection_rays != 0 || requested->reflection_bounces != 0) &&
		requested->reflection_mode != ABYSSAL_AUDIO_REFLECTIONS_REALTIME &&
		requested->reflection_mode != ABYSSAL_AUDIO_REFLECTIONS_BAKED_THEN_REALTIME)
	{
		return (int)INVALID_PARAMETER_EXCEPTION;
	}

	/* Copy to effective */
	size_t copy_size = requested->size < sizeof(*effective) ? requested->size : sizeof(*effective);
	memset(effective, 0, sizeof(*effective));
	memcpy(effective, requested, copy_size);
	effective->size = (uint32_t)sizeof(*effective);

	audio_quality_resolve_defaults(effective, NULL);

	/* Clamping max_simulated_sources to max_voices */
	if (NULL != cap)
	{
		if (effective->max_simulated_sources > cap->max_voices)
		{
			effective->max_simulated_sources = cap->max_voices;
		}
	}

	/* Compute reasons / availability fallbacks */
	*reasons = 0;
	audio_quality_availability default_avail = {1, 1, 1, 1, 0, 1};
	const audio_quality_availability* a = (NULL != avail) ? avail : &default_avail;

	if (!a->compiled)
	{
		if (effective->features != 0 || effective->reflection_mode != ABYSSAL_AUDIO_REFLECTIONS_NONE || effective->reverb_mode != ABYSSAL_AUDIO_REVERB_NONE)
		{
			*reasons |= ABYSSAL_AUDIO_REASON_NOT_COMPILED;
		}
	}
	else
	{
		if (!a->library_available && (effective->features != 0 || effective->reflection_mode != ABYSSAL_AUDIO_REFLECTIONS_NONE || effective->reverb_mode != ABYSSAL_AUDIO_REVERB_NONE))
		{
			*reasons |= ABYSSAL_AUDIO_REASON_LIBRARY_MISSING;
		}
		if (a->spatial_context_busy)
		{
			*reasons |= ABYSSAL_AUDIO_REASON_SPATIAL_CONTEXT_BUSY;
		}
		if ((effective->features & ABYSSAL_AUDIO_FEATURE_PATHING) != 0 && (!a->scene_present || !a->probes_present))
		{
			if (!a->scene_present) *reasons |= ABYSSAL_AUDIO_REASON_NO_SCENE;
			if (!a->probes_present) *reasons |= ABYSSAL_AUDIO_REASON_NO_PROBES;
		}
		if ((effective->reflection_mode == ABYSSAL_AUDIO_REFLECTIONS_BAKED ||
			 effective->reflection_mode == ABYSSAL_AUDIO_REFLECTIONS_BAKED_THEN_REALTIME) && !a->bake_present)
		{
			*reasons |= ABYSSAL_AUDIO_REASON_NO_BAKE;
		}
		if (effective->max_simulated_sources == 0 && effective->features != 0)
		{
			*reasons |= ABYSSAL_AUDIO_REASON_BUDGET;
		}
	}

	return (int)RETURN_SUCCESS;
}

uint32_t audio_quality_derive_level(const abyssal_engine_audio_settings* effective, const engine_tuning* tuning)
{
	if (NULL == effective)
	{
		return ABYSSAL_AUDIO_QUALITY_OFF;
	}

	abyssal_engine_audio_settings eff_copy = *effective;
	audio_quality_resolve_defaults(&eff_copy, tuning);

	for (uint32_t lvl = 0; lvl <= 4; ++lvl)
	{
		abyssal_engine_audio_settings preset;
		if (audio_quality_get_preset(lvl, tuning, &preset))
		{
			audio_quality_resolve_defaults(&preset, tuning);
			if (eff_copy.features == preset.features &&
				eff_copy.max_simulated_sources == preset.max_simulated_sources &&
				eff_copy.simulation_rate_hz == preset.simulation_rate_hz &&
				eff_copy.reflection_rays == preset.reflection_rays &&
				eff_copy.reflection_bounces == preset.reflection_bounces &&
				eff_copy.reflection_mode == preset.reflection_mode &&
				eff_copy.reverb_mode == preset.reverb_mode)
			{
				return lvl;
			}
		}
	}

	return ABYSSAL_AUDIO_QUALITY_CUSTOM;
}
