/**
 * @file    067_test_audio_quality.c
 * @brief   Targeted tests for Stage 0 audio quality model (presets, validation, clamping, reasons, level derivation).
 *
 * @note    Abyssal Engine
 */

#include "audio/audio_quality.h"
#include "api/engine.h"
#include "core/engine_tuning.h"
#include "core/return_codes.h"
#include <stdio.h>
#include <assert.h>
#include <string.h>

int main(void)
{
	printf("Running 067_test_audio_quality...\n");

	engine_tuning tuning;
	engine_tuning_defaults(&tuning);

	/* 1. Test preset derivation */
	abyssal_engine_audio_settings preset;
	assert(audio_quality_get_preset(ABYSSAL_AUDIO_QUALITY_OFF, &tuning, &preset));
	assert(preset.features == 0);
	assert(preset.reflection_mode == ABYSSAL_AUDIO_REFLECTIONS_NONE);

	assert(audio_quality_get_preset(ABYSSAL_AUDIO_QUALITY_LOW, &tuning, &preset));
	assert((preset.features & ABYSSAL_AUDIO_FEATURE_SPATIAL) != 0);
	assert((preset.features & ABYSSAL_AUDIO_FEATURE_HRTF) == 0);

	assert(audio_quality_get_preset(ABYSSAL_AUDIO_QUALITY_MEDIUM, &tuning, &preset));
	assert((preset.features & ABYSSAL_AUDIO_FEATURE_HRTF) != 0);
	assert((preset.features & ABYSSAL_AUDIO_FEATURE_OCCLUSION) != 0);

	assert(audio_quality_get_preset(ABYSSAL_AUDIO_QUALITY_HIGH, &tuning, &preset));
	assert((preset.features & ABYSSAL_AUDIO_FEATURE_TRANSMISSION) != 0);
	assert(preset.reflection_mode == ABYSSAL_AUDIO_REFLECTIONS_BAKED);

	assert(audio_quality_get_preset(ABYSSAL_AUDIO_QUALITY_ULTRA, &tuning, &preset));
	assert((preset.features & ABYSSAL_AUDIO_FEATURE_PATHING) != 0);
	assert(preset.reflection_mode == ABYSSAL_AUDIO_REFLECTIONS_REALTIME);
	assert(preset.reflection_rays == tuning.audio_reflection_rays);

	/* CUSTOM or invalid level should return 0 */
	assert(!audio_quality_get_preset(ABYSSAL_AUDIO_QUALITY_CUSTOM, &tuning, &preset));
	assert(!audio_quality_get_preset(99u, &tuning, &preset));

	/* 2. Test validation and clamping */
	audio_quality_availability avail = {1, 1, 1, 1, 0, 1};
	audio_quality_capacity cap = {32};
	abyssal_engine_audio_settings requested;
	abyssal_engine_audio_settings effective;
	uint32_t reasons = 0;

	/* Valid LOW preset request */
	assert(audio_quality_get_preset(ABYSSAL_AUDIO_QUALITY_LOW, &tuning, &requested));
	requested.size = sizeof(requested);
	assert(audio_quality_validate_and_clamp(&requested, &avail, &cap, &effective, &reasons) == (int)RETURN_SUCCESS);
	assert(reasons == 0);

	/* Invalid: feature bit without SPATIAL */
	requested.features = ABYSSAL_AUDIO_FEATURE_HRTF; /* no spatial */
	assert(audio_quality_validate_and_clamp(&requested, &avail, &cap, &effective, &reasons) == (int)INVALID_PARAMETER_EXCEPTION);

	/* Invalid: TRANSMISSION without OCCLUSION */
	requested.features = ABYSSAL_AUDIO_FEATURE_SPATIAL | ABYSSAL_AUDIO_FEATURE_TRANSMISSION; /* no occlusion */
	assert(audio_quality_validate_and_clamp(&requested, &avail, &cap, &effective, &reasons) == (int)INVALID_PARAMETER_EXCEPTION);

	/* Invalid: reflection_mode != NONE and reverb_mode == NONE */
	assert(audio_quality_get_preset(ABYSSAL_AUDIO_QUALITY_HIGH, &tuning, &requested));
	requested.reverb_mode = ABYSSAL_AUDIO_REVERB_NONE;
	assert(audio_quality_validate_and_clamp(&requested, &avail, &cap, &effective, &reasons) == (int)INVALID_PARAMETER_EXCEPTION);

	/* Invalid: REALTIME reflections with PARAMETRIC reverb */
	assert(audio_quality_get_preset(ABYSSAL_AUDIO_QUALITY_ULTRA, &tuning, &requested));
	requested.reverb_mode = ABYSSAL_AUDIO_REVERB_PARAMETRIC;
	assert(audio_quality_validate_and_clamp(&requested, &avail, &cap, &effective, &reasons) == (int)INVALID_PARAMETER_EXCEPTION);

	/* Invalid: non-zero reserved field */
	assert(audio_quality_get_preset(ABYSSAL_AUDIO_QUALITY_LOW, &tuning, &requested));
	requested.reserved[0] = 123u;
	assert(audio_quality_validate_and_clamp(&requested, &avail, &cap, &effective, &reasons) == (int)INVALID_PARAMETER_EXCEPTION);
	requested.reserved[0] = 0;

	/* Clamping max_simulated_sources to max_voices */
	assert(audio_quality_get_preset(ABYSSAL_AUDIO_QUALITY_LOW, &tuning, &requested));
	requested.max_simulated_sources = 1000u;
	audio_quality_capacity small_cap = {10};
	assert(audio_quality_validate_and_clamp(&requested, &avail, &small_cap, &effective, &reasons) == (int)RETURN_SUCCESS);
	assert(effective.max_simulated_sources == 10u);

	/* Reasons: missing scene for pathing */
	assert(audio_quality_get_preset(ABYSSAL_AUDIO_QUALITY_ULTRA, &tuning, &requested));
	audio_quality_availability no_scene_avail = {1, 0, 1, 1, 0, 1};
	assert(audio_quality_validate_and_clamp(&requested, &no_scene_avail, &cap, &effective, &reasons) == (int)RETURN_SUCCESS);
	assert((reasons & ABYSSAL_AUDIO_REASON_NO_SCENE) != 0);

	/* 3. Test level derivation */
	assert(audio_quality_get_preset(ABYSSAL_AUDIO_QUALITY_LOW, &tuning, &requested));
	audio_quality_validate_and_clamp(&requested, &avail, &cap, &effective, &reasons);
	assert(audio_quality_derive_level(&effective, &tuning) == ABYSSAL_AUDIO_QUALITY_LOW);

	/* Custom level derivation */
	effective.simulation_rate_hz = 999u; /* modified */
	assert(audio_quality_derive_level(&effective, &tuning) == ABYSSAL_AUDIO_QUALITY_CUSTOM);

	/* 4. Test engine-instance quality APIs */
	abyssal_engine_host host = {0};
	abyssal_engine_config config;
	memset(&config, 0, sizeof(config));
	config.api_version = 16;
	abyssal_engine* engine = NULL;
	if (abyssal_engine_create(&host, &config, &engine) == RETURN_SUCCESS && engine != NULL)
	{
		abyssal_engine_audio_settings eng_preset;
		assert(abyssal_engine_audio_get_preset(engine, ABYSSAL_AUDIO_QUALITY_HIGH, &eng_preset) == RETURN_SUCCESS);
		assert((eng_preset.features & ABYSSAL_AUDIO_FEATURE_TRANSMISSION) != 0);

		assert(abyssal_engine_audio_set_quality(engine, ABYSSAL_AUDIO_QUALITY_HIGH) == RETURN_SUCCESS);
		uint32_t current_level = 99u;
		assert(abyssal_engine_audio_get_quality(engine, &current_level) == RETURN_SUCCESS);
		assert(current_level == ABYSSAL_AUDIO_QUALITY_HIGH);

		abyssal_engine_audio_settings req, eff;
		req.size = sizeof(req);
		eff.size = sizeof(eff);
		assert(abyssal_engine_audio_get_settings(engine, &req, &eff) == RETURN_SUCCESS);
		assert((eff.features & ABYSSAL_AUDIO_FEATURE_TRANSMISSION) != 0);

		abyssal_engine_audio_capabilities caps;
		caps.size = sizeof(caps);
		assert(abyssal_engine_audio_get_capabilities(engine, &caps, sizeof(caps)) == RETURN_SUCCESS);
		assert((caps.features_available & ABYSSAL_AUDIO_FEATURE_SPATIAL) != 0);

		abyssal_engine_destroy(engine);
	}

	printf("067_test_audio_quality PASSED.\n");
	return 0;
}
