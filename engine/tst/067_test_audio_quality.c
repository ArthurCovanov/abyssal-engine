/**
 * @file    067_test_audio_quality.c
 * @brief   Pure audio quality model (Mission 0011 stage 0, audio/audio_quality.c):
 *          presets, size negotiation of the settings input, validation matrix
 *          (one case per row, ABI rows first), tuning resolution, effective
 *          settings and reasons for every availability input (including the
 *          field-identical LOW / OFF bundles of the overflow latch), derived
 *          level, ABI layout of the public structs.
 *
 * @note    Abyssal Engine
 */

#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#include "api/engine.h"
#include "audio/audio_quality.h"
#include "core/engine_tuning.h"
#include "core/return_codes.h"

#define CHECK(cond, msg) do { if(!(cond)) { fprintf(stderr, "  FAIL %s (%s:%d)\n", msg, __FILE__, __LINE__); (*failures)++; } } while(0)

/* ABI of the additive v16 types (uint32_t only: same layout on every target) */
_Static_assert(sizeof(abyssal_engine_audio_settings) == 48, "settings: 12 uint32_t");
_Static_assert(offsetof(abyssal_engine_audio_settings, reserved) == 32, "settings: reserved tail");
_Static_assert(sizeof(abyssal_engine_audio_capabilities) == 32, "capabilities: 8 uint32_t");
_Static_assert(ABYSSAL_AUDIO_QUALITY_CUSTOM == 255 && ABYSSAL_AUDIO_QUALITY_ULTRA == 4, "levels frozen");
_Static_assert(ABYSSAL_AUDIO_REASON_SPATIAL_MEMORY_OVERFLOW == (1u << 7), "overflow reason bit");

static abyssal_engine_audio_settings preset_of(uint32_t level, const engine_tuning* tuning)
{
	abyssal_engine_audio_settings s;
	memset(&s, 0xCD, sizeof(s));
	(void)audio_quality_get_preset(level, tuning, &s);
	return s;
}

/** Full availability: backend compiled and loaded, nothing busy, not open. */
static audio_quality_availability available(void)
{
	audio_quality_availability a;
	memset(&a, 0, sizeof(a));
	a.steam_compiled = 1u;
	a.steam_library = 1u;
	a.max_voices = 32u;
	return a;
}

static int same(const abyssal_engine_audio_settings* a, const abyssal_engine_audio_settings* b)
{
	return 0 == memcmp(a, b, sizeof(*a));
}

static void test_presets(const engine_tuning* t, int* failures)
{
	abyssal_engine_audio_settings s = preset_of(ABYSSAL_AUDIO_QUALITY_OFF, t);
	abyssal_engine_audio_settings zero;
	memset(&zero, 0, sizeof(zero));
	zero.size = (uint32_t)sizeof(zero);
	CHECK(same(&s, &zero), "OFF: all zero, size set");
	s = preset_of(ABYSSAL_AUDIO_QUALITY_LOW, t);
	CHECK(ABYSSAL_AUDIO_FEATURE_SPATIAL == s.features && t->audio_max_simulated_sources == s.max_simulated_sources
	          && t->audio_simulation_rate_hz == s.simulation_rate_hz && 0u == s.reflection_rays,
	      "LOW: SPATIAL, tuning-resolved budgets");
	s = preset_of(ABYSSAL_AUDIO_QUALITY_MEDIUM, t);
	CHECK(0u != (s.features & ABYSSAL_AUDIO_FEATURE_HRTF) && 0u != (s.features & ABYSSAL_AUDIO_FEATURE_OCCLUSION)
	          && ABYSSAL_AUDIO_REVERB_NONE == s.reverb_mode,
	      "MEDIUM: HRTF + direct simulation");
	s = preset_of(ABYSSAL_AUDIO_QUALITY_HIGH, t);
	CHECK(ABYSSAL_AUDIO_REFLECTIONS_BAKED == s.reflection_mode && ABYSSAL_AUDIO_REVERB_CONVOLUTION == s.reverb_mode,
	      "HIGH: baked reflections, convolution");
	s = preset_of(ABYSSAL_AUDIO_QUALITY_ULTRA, t);
	CHECK(ABYSSAL_AUDIO_REFLECTIONS_REALTIME == s.reflection_mode && t->audio_reflection_rays == s.reflection_rays
	          && t->audio_reflection_bounces == s.reflection_bounces,
	      "ULTRA: real-time reflections, tuning rays / bounces");
	for(uint32_t level = 0; level <= 4u; level++)
	{
		s = preset_of(level, t);
		CHECK((int)RETURN_SUCCESS == audio_quality_validate(&s), "every preset is valid");
		CHECK(level == audio_quality_derive_level(&s, t), "every preset derives to itself");
	}
	CHECK(0 == audio_quality_get_preset(ABYSSAL_AUDIO_QUALITY_CUSTOM, t, &s), "CUSTOM is no preset");
	CHECK(0 == audio_quality_get_preset(5u, t, &s), "unknown level");
}

static void test_read_request(const engine_tuning* t, int* failures)
{
	const abyssal_engine_audio_settings current = preset_of(ABYSSAL_AUDIO_QUALITY_LOW, t);
	abyssal_engine_audio_settings out;
	unsigned char big[sizeof(abyssal_engine_audio_settings) + 8u];
	abyssal_engine_audio_settings in = preset_of(ABYSSAL_AUDIO_QUALITY_OFF, t);
	const uint32_t bad[] = { 0u, 4u, 6u, 9u, 47u };
	for(size_t i = 0; i < sizeof(bad) / sizeof(bad[0]); i++)
	{
		in.size = bad[i];
		CHECK((int)INVALID_PARAMETER_EXCEPTION == audio_quality_read_request(&in, &current, &out), "partial-field sizes refused");
	}
	// 8 bytes: size + features only, the tail comes from the current request
	in.size = 8u;
	in.features = ABYSSAL_AUDIO_FEATURE_SPATIAL | ABYSSAL_AUDIO_FEATURE_HRTF;
	CHECK((int)RETURN_SUCCESS == audio_quality_read_request(&in, &current, &out), "8-byte prefix accepted");
	CHECK(out.features == in.features && out.max_simulated_sources == current.max_simulated_sources
	          && out.size == (uint32_t)sizeof(out),
	      "missing tail fields from the current request");
	// bigger caller struct: unknown tail must be zero
	memset(big, 0, sizeof(big));
	in = preset_of(ABYSSAL_AUDIO_QUALITY_LOW, t);
	in.size = (uint32_t)sizeof(big);
	memcpy(big, &in, sizeof(in));
	CHECK((int)RETURN_SUCCESS == audio_quality_read_request((const abyssal_engine_audio_settings*)(void*)big, &current, &out),
	      "bigger struct with a zero tail accepted");
	big[sizeof(in) + 3u] = 1u;
	CHECK((int)INVALID_PARAMETER_EXCEPTION
	          == audio_quality_read_request((const abyssal_engine_audio_settings*)(void*)big, &current, &out),
	      "bigger struct with an unknown non-zero field refused");
}

static int valid(abyssal_engine_audio_settings s)
{
	return (int)RETURN_SUCCESS == audio_quality_validate(&s);
}

static void test_validation_matrix(const engine_tuning* t, int* failures)
{
	const abyssal_engine_audio_settings low = preset_of(ABYSSAL_AUDIO_QUALITY_LOW, t);
	const abyssal_engine_audio_settings high = preset_of(ABYSSAL_AUDIO_QUALITY_HIGH, t);
	abyssal_engine_audio_settings s;
	// ABI rows
	s = low;
	s.reserved[3] = 1u;
	CHECK(!valid(s), "reserved != 0");
	s = low;
	s.features |= 1u << 7;
	CHECK(!valid(s), "unknown feature bit");
	s = high;
	s.reflection_mode = 4u;
	CHECK(!valid(s), "unknown reflection mode");
	s = high;
	s.reverb_mode = 3u;
	CHECK(!valid(s), "unknown reverb mode");
	// dependency rows
	s = low;
	s.features = ABYSSAL_AUDIO_FEATURE_HRTF;
	CHECK(!valid(s), "feature without SPATIAL");
	s = low;
	s.features |= ABYSSAL_AUDIO_FEATURE_TRANSMISSION;
	CHECK(!valid(s), "TRANSMISSION without OCCLUSION");
	s = high;
	s.reverb_mode = ABYSSAL_AUDIO_REVERB_NONE;
	CHECK(!valid(s), "reflections without reverb");
	s = high;
	s.reflection_mode = ABYSSAL_AUDIO_REFLECTIONS_BAKED_THEN_REALTIME;
	s.reverb_mode = ABYSSAL_AUDIO_REVERB_NONE;
	CHECK(!valid(s), "BAKED_THEN_REALTIME without reverb");
	s = high;
	s.reflection_mode = ABYSSAL_AUDIO_REFLECTIONS_REALTIME;
	s.reverb_mode = ABYSSAL_AUDIO_REVERB_PARAMETRIC;
	CHECK(!valid(s), "REALTIME with PARAMETRIC");
	s = high;
	s.reflection_rays = 64u;
	CHECK(!valid(s), "rays without a real-time mode");
	s = high;
	s.reflection_bounces = 2u;
	CHECK(!valid(s), "bounces without a real-time mode");
	// valid neighbours
	s = high;
	s.reverb_mode = ABYSSAL_AUDIO_REVERB_PARAMETRIC;
	CHECK(valid(s), "BAKED with PARAMETRIC is valid");
	s = low;
	s.features |= ABYSSAL_AUDIO_FEATURE_PATHING;
	CHECK(valid(s), "PATHING without scene: valid (availability never invalidates)");
	s = low;
	s.max_simulated_sources = 100000u;
	CHECK(valid(s), "max_simulated_sources above max_voices: clamped, not invalid");
}

static void test_effective(const engine_tuning* t, int* failures)
{
	abyssal_engine_audio_settings e;
	uint32_t reasons = 0;
	audio_quality_availability a = available();
	const abyssal_engine_audio_settings off = preset_of(ABYSSAL_AUDIO_QUALITY_OFF, t);
	const abyssal_engine_audio_settings low = preset_of(ABYSSAL_AUDIO_QUALITY_LOW, t);
	const abyssal_engine_audio_settings medium = preset_of(ABYSSAL_AUDIO_QUALITY_MEDIUM, t);
	const abyssal_engine_audio_settings ultra = preset_of(ABYSSAL_AUDIO_QUALITY_ULTRA, t);

	audio_quality_effective(&off, &a, t, &e, &reasons);
	CHECK(same(&e, &off) && 0u == reasons, "OFF stays OFF");
	audio_quality_effective(&low, &a, t, &e, &reasons);
	CHECK(same(&e, &low) && 0u == reasons, "LOW is always effective");

	// MEDIUM with the backend available: SPATIAL + HRTF, later-stage features NOT_COMPILED, honest CUSTOM level
	audio_quality_effective(&medium, &a, t, &e, &reasons);
	CHECK(e.features == (ABYSSAL_AUDIO_FEATURE_SPATIAL | ABYSSAL_AUDIO_FEATURE_HRTF), "MEDIUM: HRTF effective");
	CHECK(ABYSSAL_AUDIO_REASON_NOT_COMPILED == reasons, "MEDIUM: occlusion / air absorption not compiled");
	CHECK(ABYSSAL_AUDIO_QUALITY_CUSTOM == audio_quality_derive_level(&e, t), "derived from effective: CUSTOM, never MEDIUM");
	CHECK(1 == audio_quality_needs_context(&medium, &a), "MEDIUM needs the context");

	// Each blocker of HRTF, one at a time: no HRTF, the right reason, never the overflow reason
	const char* what[] = { "backend not compiled", "library missing", "context busy", "budget 0" };
	const uint32_t reason[] = { ABYSSAL_AUDIO_REASON_NOT_COMPILED, ABYSSAL_AUDIO_REASON_LIBRARY_MISSING,
		                        ABYSSAL_AUDIO_REASON_SPATIAL_CONTEXT_BUSY, ABYSSAL_AUDIO_REASON_BUDGET };
	for(uint32_t i = 0; i < 4u; i++)
	{
		a = available();
		if(0u == i)
			a.steam_compiled = 0u;
		else if(1u == i)
			a.steam_library = 0u;
		else if(2u == i)
			a.context_busy = 1u;
		else
			a.max_voices = 0u;
		audio_quality_effective(&medium, &a, t, &e, &reasons);
		CHECK(0u == (e.features & ABYSSAL_AUDIO_FEATURE_HRTF), what[i]);
		CHECK(0u != (reasons & reason[i]), what[i]);
		CHECK(0 == audio_quality_needs_context(&medium, &a), what[i]);
		CHECK(0u == (reasons & ABYSSAL_AUDIO_REASON_SPATIAL_MEMORY_OVERFLOW), "overflow reason never from another cause");
		if(3u != i)
			CHECK(ABYSSAL_AUDIO_QUALITY_LOW == audio_quality_derive_level(&e, t), "fallback derives LOW");
	}

	// Overflow latch: field-identical LOW (SPATIAL requested) or OFF bundle, owner reason only
	a = available();
	a.overflow_latched = 1u;
	abyssal_engine_audio_settings custom = ultra;
	custom.simulation_rate_hz = 7u;
	custom.max_simulated_sources = 3u;
	audio_quality_effective(&custom, &a, t, &e, &reasons);
	CHECK(same(&e, &low), "latched: the whole resolved LOW bundle, not a masked CUSTOM");
	CHECK(ABYSSAL_AUDIO_REASON_SPATIAL_MEMORY_OVERFLOW == reasons, "latched: SPATIAL_MEMORY_OVERFLOW only");
	CHECK(ABYSSAL_AUDIO_QUALITY_LOW == audio_quality_derive_level(&e, t), "latched derives exactly LOW");
	abyssal_engine_audio_settings plain = off;
	plain.reverb_mode = ABYSSAL_AUDIO_REVERB_PARAMETRIC; // valid without SPATIAL
	audio_quality_effective(&plain, &a, t, &e, &reasons);
	CHECK(same(&e, &off), "latched without SPATIAL: the whole OFF bundle");
	CHECK(0 == audio_quality_needs_context(&medium, &a), "latched: no new context");

	// Clamp to max_voices, visible in the effective settings
	a = available();
	a.max_voices = 8u;
	abyssal_engine_audio_settings many = low;
	many.max_simulated_sources = 1000u;
	audio_quality_effective(&many, &a, t, &e, &reasons);
	CHECK(8u == e.max_simulated_sources && 0u == reasons, "clamped to max_voices without reason");

	// Open-time capacity: open without context keeps its reason; fewer effects clamp
	a = available();
	a.audio_open = 1u;
	a.open_reason = ABYSSAL_AUDIO_REASON_SPATIAL_CONTEXT_BUSY;
	audio_quality_effective(&medium, &a, t, &e, &reasons);
	CHECK(0u == (e.features & ABYSSAL_AUDIO_FEATURE_HRTF) && 0u != (reasons & ABYSSAL_AUDIO_REASON_SPATIAL_CONTEXT_BUSY),
	      "open without context: reason of the open kept");
	a.open_reason = 0u;
	a.context_open = 1u;
	a.context_sources = 4u;
	audio_quality_effective(&medium, &a, t, &e, &reasons);
	CHECK(0u != (e.features & ABYSSAL_AUDIO_FEATURE_HRTF) && 4u == e.max_simulated_sources, "open capacity clamps sources");

	// ULTRA with nothing but LOW available: exactly LOW, NOT_COMPILED
	a = available();
	a.steam_compiled = 0u;
	audio_quality_effective(&ultra, &a, t, &e, &reasons);
	CHECK(same(&e, &low) && ABYSSAL_AUDIO_REASON_NOT_COMPILED == reasons, "ULTRA without backend: exactly LOW");
}

static void test_derivation(const engine_tuning* t, int* failures)
{
	abyssal_engine_audio_settings s = preset_of(ABYSSAL_AUDIO_QUALITY_LOW, t);
	s.max_simulated_sources = 0u; // 0 resolves to the tuning default before comparison
	s.simulation_rate_hz = 0u;
	CHECK(ABYSSAL_AUDIO_QUALITY_LOW == audio_quality_derive_level(&s, t), "0 fields resolved before comparison");
	s.simulation_rate_hz = 99u;
	CHECK(ABYSSAL_AUDIO_QUALITY_CUSTOM == audio_quality_derive_level(&s, t), "any budget difference: CUSTOM");
}

int main(void)
{
	int failures = 0;
	engine_tuning tuning;
	engine_tuning_defaults(&tuning);
	printf("067 audio quality model\n");
	test_presets(&tuning, &failures);
	test_read_request(&tuning, &failures);
	test_validation_matrix(&tuning, &failures);
	test_effective(&tuning, &failures);
	test_derivation(&tuning, &failures);
	printf("%s (%d failure%s)\n", failures ? "FAILED" : "All 067 audio quality model tests passed", failures,
	       1 == failures ? "" : "s");
	return failures ? 1 : 0;
}
