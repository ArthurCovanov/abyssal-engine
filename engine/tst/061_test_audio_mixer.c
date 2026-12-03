/**
 * @file    061_test_audio_mixer.c
 * @brief   Render side of the audio mixer alone (audio/audio_mixer.c), on
 *          synthetic PCM: golden output of the gain laws, mono / stereo,
 *          volume, master, saturation, loop wrap-around, one-shot end,
 *          pause / resume, stop (also before adoption), rate conversion
 *          (2:1, 1:2, 44100 -> 48000 step), pitch change, chunk independence
 *          and a bit-exact regression hash of a mixed scenario (identical in
 *          every gate lane: Debug, Release, UBSan, hardening, Makefile).
 *
 * @par Français
 *          Côté rendu du mélangeur seul, sur PCM synthétique : sorties de
 *          référence (lois de gain, mono / stéréo, volume, maître,
 *          saturation, boucle, fin, pause, arrêt, conversion de fréquence,
 *          indépendance du découpage, empreinte bit à bit).
 *
 * @note    Abyssal Engine
 */

#include <stdint.h>
#include <stdio.h>
#include <string.h>

#include "audio/audio_mixer.h"

#define CHECK(cond, msg) do { if(!(cond)) { fprintf(stderr, "  FAIL %s (%s:%d)\n", msg, __FILE__, __LINE__); (*failures)++; } } while(0)

/** Q16 gain pair. */
#define GAINS(left, right) ((uint64_t)(left) | ((uint64_t)(right) << 32))
/** 32.32 unity step. */
#define STEP_ONE ((uint64_t)1 << 32)
/** Slots of the test streams. */
#define TEST_SLOTS 4u
/** Bytes of the stack block holding a stream. */
#define TEST_BLOCK 4096u

/** A stream carved in a 64-byte aligned stack block. */
typedef struct test_mixer
{
	_Alignas(64) unsigned char block[TEST_BLOCK];
	abyssal_engine_audio_stream* stream;
} test_mixer;

static void mixer_open(test_mixer* m, int* failures)
{
	CHECK(audio_mixer_size(TEST_SLOTS) <= TEST_BLOCK, "stream fits the test block");
	m->stream = audio_mixer_init(m->block, 48000u, TEST_SLOTS);
}

/** Render frames into out (2 x frames samples) and check the status. */
static void render(test_mixer* m, int16_t* out, uint32_t frames, int* failures)
{
	CHECK(RETURN_SUCCESS == abyssal_engine_audio_render(m->stream, out, frames), "render succeeds");
}

/** out[2i] (left) == expected[i] and out[2i+1] (right) == expected_right[i] for i < frames. */
static int frames_equal(const int16_t* out, const int16_t* left, const int16_t* right, uint32_t frames)
{
	uint32_t i = 0;
	for(i = 0; i < frames; i++)
	{
		if(out[2u * i] != left[i] || out[2u * i + 1u] != right[i])
		{
			fprintf(stderr, "    frame %u: got (%d, %d), expected (%d, %d)\n", i, out[2u * i], out[2u * i + 1u], left[i], right[i]);
			return 0;
		}
	}
	return 1;
}

static int all_zero(const int16_t* out, uint32_t samples)
{
	uint32_t i = 0;
	for(i = 0; i < samples; i++)
	{
		if(0 != out[i])
			return 0;
	}
	return 1;
}

/* ------------------------------------------------------------------ */
/* 1. Gain laws, steps, Q16 (pure conversion)                          */
/* ------------------------------------------------------------------ */

static void test_conversions(int* failures)
{
	CHECK(GAINS(65536u, 0u) == audio_mixer_gains(1u, 1.0f, -1.0f), "mono pan -1: left unity, right 0");
	CHECK(GAINS(0u, 65536u) == audio_mixer_gains(1u, 1.0f, 1.0f), "mono pan +1: left 0, right unity");
	CHECK(GAINS(46340u, 46340u) == audio_mixer_gains(1u, 1.0f, 0.0f), "mono centre: floor(sqrt(0.5) x 65536) = 46340 each");
	CHECK(GAINS(65536u, 65536u) == audio_mixer_gains(2u, 1.0f, 0.0f), "stereo centre: unity (balance)");
	CHECK(GAINS(65536u, 32768u) == audio_mixer_gains(2u, 1.0f, -0.5f), "stereo pan -0.5: right x 0.5");
	CHECK(GAINS(32768u, 65536u) == audio_mixer_gains(2u, 1.0f, 0.5f), "stereo pan +0.5: left x 0.5");
	CHECK(GAINS(32768u, 0u) == audio_mixer_gains(1u, 0.5f, -1.0f), "volume 0.5");
	CHECK(GAINS(262144u, 0u) == audio_mixer_gains(1u, 4.0f, -1.0f), "volume 4 (maximum)");
	CHECK(0u == audio_mixer_gains(1u, 0.0f, 0.3f), "volume 0: silent");
	{
		// Constant power: left^2 + right^2 = 1 (within the Q16 rounding) / puissance constante
		const uint64_t g = audio_mixer_gains(1u, 1.0f, 0.3f);
		const uint64_t l = g & 0xFFFFFFFFu, r = g >> 32;
		const uint64_t power = l * l + r * r;
		CHECK(power <= ((uint64_t)1 << 32) && power + 4u * 65536u >= ((uint64_t)1 << 32), "mono pan 0.3: constant power");
		CHECK(l < r, "mono pan 0.3: right louder");
	}
	CHECK(65536u == audio_mixer_q16(1.0f) && 262144u == audio_mixer_q16(4.0f) && 0u == audio_mixer_q16(0.0f), "Q16 volumes");
	CHECK(STEP_ONE == audio_mixer_step(48000u, 48000u, 1.0f), "step 1:1");
	CHECK(2u * STEP_ONE == audio_mixer_step(96000u, 48000u, 1.0f), "step 2:1");
	CHECK(STEP_ONE / 2u == audio_mixer_step(24000u, 48000u, 1.0f), "step 1:2");
	CHECK(2u * STEP_ONE == audio_mixer_step(48000u, 48000u, 2.0f), "pitch 2 doubles the step");
	CHECK(3946001203u == audio_mixer_step(44100u, 48000u, 1.0f), "44100 -> 48000: round(0.91875 x 2^32)");
	CHECK(22369621u == audio_mixer_step(8000u, 192000u, 0.125f), "lowest step: 8000 -> 192000 x 1/8");
	CHECK(AUDIO_MIXER_MAX_STEP >= audio_mixer_step(192000u, 8000u, 8.0f), "highest step within the bound");
}

/* ------------------------------------------------------------------ */
/* 2. Golden mixes                                                      */
/* ------------------------------------------------------------------ */

static void test_silence_and_arguments(int* failures)
{
	test_mixer m;
	int16_t out[64];
	audio_mixer_counters c;
	mixer_open(&m, failures);
	memset(out, 0x55, sizeof(out));
	render(&m, out, 32u, failures);
	CHECK(all_zero(out, 64u), "no voice: silence");
	CHECK(NULL_POINTER_EXCEPTION == abyssal_engine_audio_render(NULL, out, 1u), "NULL stream");
	CHECK(NULL_POINTER_EXCEPTION == abyssal_engine_audio_render(m.stream, NULL, 1u), "NULL out with frames");
	CHECK(RETURN_SUCCESS == abyssal_engine_audio_render(m.stream, NULL, 0u), "NULL out, 0 frames: nothing to do");
	audio_mixer_read_counters(m.stream, &c);
	CHECK(2u == c.render_calls && 32u == c.frames_rendered && 0u == c.clipped_samples, "counters: 2 calls, 32 frames");
	audio_mixer_shutdown(m.stream);
	CHECK(INVALID_PARAMETER_EXCEPTION == abyssal_engine_audio_render(m.stream, out, 1u), "closed stream refused");
}

static void test_mono(int* failures)
{
	static const int16_t pcm[4] = { 1000, -2000, 32767, -32768 };
	static const int16_t zero[6] = { 0 };
	static const int16_t left_only[6] = { 1000, -2000, 32767, -32768, 0, 0 };
	static const int16_t centre[4] = { 707, -1415, 23169, -23170 };
	test_mixer m;
	int16_t out[12];
	mixer_open(&m, failures);
	// pan -1: the input bit-exact on the left, nothing on the right / pan -1 : l'entrée exacte à gauche
	audio_mixer_publish_play(m.stream, 0u, 1u, pcm, 4u, 1u, 0u, GAINS(65536u, 0u), STEP_ONE, 0u);
	render(&m, out, 6u, failures);
	CHECK(frames_equal(out, left_only, zero, 6u), "mono pan -1: left = input, then silence after the end");
	CHECK(1u == audio_mixer_done(m.stream, 0u), "one-shot acknowledged (done_gen = 1) after its last frame");
	// centre, constant power: (s x 46340) >> 16 (floor) / centre : (s x 46340) >> 16
	audio_mixer_publish_play(m.stream, 0u, 2u, pcm, 4u, 1u, 0u, audio_mixer_gains(1u, 1.0f, 0.0f), STEP_ONE, 0u);
	render(&m, out, 4u, failures);
	CHECK(frames_equal(out, centre, centre, 4u), "mono centre: golden 707 / -1415 / 23169 / -23170 on both sides");
	CHECK(2u == audio_mixer_done(m.stream, 0u), "slot reused with generation 2");
}

static void test_stereo_volume_master(int* failures)
{
	static const int16_t pcm[6] = { 100, -100, 200, -201, 30000, -30000 };
	static const int16_t left[3] = { 100, 200, 30000 };
	static const int16_t right[3] = { -100, -201, -30000 };
	static const int16_t right_half[3] = { -50, -101, -15000 };
	static const int16_t left_half[3] = { 50, 100, 15000 };
	static const int16_t left_master[3] = { 25, 50, 7500 };
	static const int16_t right_master[3] = { -25, -51, -7500 };
	test_mixer m;
	int16_t out[6];
	mixer_open(&m, failures);
	audio_mixer_publish_play(m.stream, 1u, 1u, pcm, 3u, 2u, 0u, audio_mixer_gains(2u, 1.0f, 0.0f), STEP_ONE, 0u);
	render(&m, out, 3u, failures);
	CHECK(frames_equal(out, left, right, 3u), "stereo centre: bit-exact copy (balance law)");
	audio_mixer_publish_play(m.stream, 1u, 2u, pcm, 3u, 2u, 0u, audio_mixer_gains(2u, 1.0f, -0.5f), STEP_ONE, 0u);
	render(&m, out, 3u, failures);
	CHECK(frames_equal(out, left, right_half, 3u), "stereo pan -0.5: left unchanged, right floor(s / 2)");
	audio_mixer_publish_play(m.stream, 1u, 3u, pcm, 3u, 2u, 0u, audio_mixer_gains(2u, 0.5f, 0.0f), STEP_ONE, 0u);
	render(&m, out, 3u, failures);
	CHECK(frames_equal(out, left_half, right_half, 3u), "volume 0.5");
	audio_mixer_set_master(m.stream, audio_mixer_q16(0.5f));
	audio_mixer_publish_play(m.stream, 1u, 4u, pcm, 3u, 2u, 0u, audio_mixer_gains(2u, 0.5f, 0.0f), STEP_ONE, 0u);
	render(&m, out, 3u, failures);
	CHECK(frames_equal(out, left_master, right_master, 3u), "volume 0.5 x master 0.5");
}

static void test_saturation(int* failures)
{
	static const int16_t pcm[4] = { 30000, -30000, 20000, -20000 };
	static const int16_t hi[2] = { 32767, 32767 };
	static const int16_t lo[2] = { -32768, -32768 };
	test_mixer m;
	int16_t out[4];
	audio_mixer_counters c;
	mixer_open(&m, failures);
	// Two voices sum above int16: saturated, every sample counted / deux voix : saturées et comptées
	audio_mixer_publish_play(m.stream, 0u, 1u, pcm, 2u, 2u, 0u, GAINS(65536u, 65536u), STEP_ONE, 0u);
	audio_mixer_publish_play(m.stream, 1u, 1u, pcm, 2u, 2u, 0u, GAINS(65536u, 65536u), STEP_ONE, 0u);
	render(&m, out, 2u, failures);
	CHECK(frames_equal(out, hi, lo, 2u), "60000 / 40000 saturate to 32767 / -32768");
	audio_mixer_read_counters(m.stream, &c);
	CHECK(4u == c.clipped_samples, "4 samples clipped");
	// Master x 2 on one voice / maître x 2 sur une voix
	audio_mixer_set_master(m.stream, audio_mixer_q16(2.0f));
	audio_mixer_publish_play(m.stream, 2u, 1u, pcm + 2, 1u, 2u, 0u, GAINS(65536u, 65536u), STEP_ONE, 0u);
	render(&m, out, 1u, failures);
	CHECK(32767 == out[0] && -32768 == out[1], "20000 x master 2 saturates");
	audio_mixer_read_counters(m.stream, &c);
	CHECK(6u == c.clipped_samples, "6 samples clipped in total");
}

static void test_loop_and_end(int* failures)
{
	static const int16_t pcm[3] = { 100, 200, 300 };
	static const int16_t looped[8] = { 100, 200, 300, 100, 200, 300, 100, 200 };
	static const int16_t zero[8] = { 0 };
	test_mixer m;
	int16_t out[2u * 700u];
	uint32_t i = 0;
	int ok = 1;
	mixer_open(&m, failures);
	audio_mixer_publish_play(m.stream, 3u, 7u, pcm, 3u, 1u, 1u, GAINS(65536u, 0u), STEP_ONE, 0u);
	render(&m, out, 8u, failures);
	CHECK(frames_equal(out, looped, zero, 8u), "loop wrap-around: 100 200 300 100 ...");
	// 700 more frames across several 256-frame chunks: the pattern continues at frame 8 (= 200 + 100)
	render(&m, out, 700u, failures);
	for(i = 0; i < 700u; i++)
		ok &= (out[2u * i] == (int16_t)(100 * (1 + (int)((i + 8u) % 3u))));
	CHECK(ok, "loop continues exactly across render calls and chunks");
	CHECK(0u == audio_mixer_done(m.stream, 3u), "a loop never ends by itself");
	audio_mixer_publish_stop(m.stream, 3u, 7u);
	render(&m, out, 4u, failures);
	CHECK(all_zero(out, 8u) && 7u == audio_mixer_done(m.stream, 3u), "stop: silent at once, acknowledged");
}

static void test_pause_resume_stop(int* failures)
{
	static const int16_t pcm[3] = { 100, 200, 300 };
	static const int16_t first[3] = { 100, 200, 300 };
	static const int16_t zero[3] = { 0 };
	test_mixer m;
	int16_t out[8];
	mixer_open(&m, failures);
	audio_mixer_publish_play(m.stream, 0u, 1u, pcm, 3u, 1u, 0u, GAINS(65536u, 0u), STEP_ONE, 1u);
	render(&m, out, 4u, failures);
	CHECK(all_zero(out, 8u) && 0u == audio_mixer_done(m.stream, 0u), "started paused: silent, position kept");
	audio_mixer_set_paused(m.stream, 0u, 0u);
	render(&m, out, 3u, failures);
	CHECK(frames_equal(out, first, zero, 3u), "resume: from the first frame");
	// Stop before the renderer ever adopted the voice: acknowledged without a single read
	// Arrêt avant adoption : acquitté sans aucune lecture
	audio_mixer_publish_play(m.stream, 1u, 1u, pcm, 3u, 1u, 0u, GAINS(65536u, 0u), STEP_ONE, 0u);
	audio_mixer_publish_stop(m.stream, 1u, 1u);
	render(&m, out, 2u, failures);
	CHECK(all_zero(out, 4u) && 1u == audio_mixer_done(m.stream, 1u), "stopped before adoption: silent, acknowledged");
	// A paused voice is stopped too / une voix en pause s'arrête aussi
	audio_mixer_publish_play(m.stream, 2u, 1u, pcm, 3u, 1u, 0u, GAINS(65536u, 0u), STEP_ONE, 1u);
	render(&m, out, 1u, failures);
	audio_mixer_publish_stop(m.stream, 2u, 1u);
	render(&m, out, 1u, failures);
	CHECK(1u == audio_mixer_done(m.stream, 2u), "paused voice stopped and acknowledged");
}

static void test_rate_conversion(int* failures)
{
	static const int16_t pcm6[6] = { 0, 10, 20, 30, 40, 50 };
	static const int16_t pcm3[3] = { 0, 100, 200 };
	static const int16_t down[5] = { 0, 20, 40, 0, 0 };
	static const int16_t up[8] = { 0, 50, 100, 150, 200, 200, 0, 0 };
	static const int16_t up_loop[8] = { 0, 50, 100, 150, 200, 100, 0, 50 };
	static const int16_t pitched[4] = { 0, 50, 100, 200 };
	static const int16_t zero[8] = { 0 };
	test_mixer m;
	int16_t out[16];
	mixer_open(&m, failures);
	audio_mixer_publish_play(m.stream, 0u, 1u, pcm6, 6u, 1u, 0u, GAINS(65536u, 0u), audio_mixer_step(96000u, 48000u, 1.0f), 0u);
	render(&m, out, 5u, failures);
	CHECK(frames_equal(out, down, zero, 5u), "96000 -> 48000: every other frame, then the end");
	audio_mixer_publish_play(m.stream, 1u, 1u, pcm3, 3u, 1u, 0u, GAINS(65536u, 0u), audio_mixer_step(24000u, 48000u, 1.0f), 0u);
	render(&m, out, 8u, failures);
	CHECK(frames_equal(out, up, zero, 8u), "24000 -> 48000: linear midpoints, last frame held, then the end");
	audio_mixer_publish_play(m.stream, 2u, 1u, pcm3, 3u, 1u, 1u, GAINS(65536u, 0u), audio_mixer_step(24000u, 48000u, 1.0f), 0u);
	render(&m, out, 8u, failures);
	CHECK(frames_equal(out, up_loop, zero, 8u), "24000 -> 48000 looped: interpolates from the last frame to the first");
	// Pitch change between two render calls: 0.5 then 1.0 (fresh stream: the loop above still plays)
	// Changement de hauteur entre deux appels (nouveau flux : la boucle ci-dessus joue encore)
	mixer_open(&m, failures);
	audio_mixer_publish_play(m.stream, 3u, 1u, pcm3, 3u, 1u, 0u, GAINS(65536u, 0u), STEP_ONE / 2u, 0u);
	render(&m, out, 2u, failures);
	audio_mixer_set_step(m.stream, 3u, STEP_ONE);
	render(&m, out + 4, 2u, failures);
	CHECK(frames_equal(out, pitched, zero, 4u), "set_step applies at the next render call");
}

/* ------------------------------------------------------------------ */
/* 3. Bit-exact regression of a mixed scenario                          */
/* ------------------------------------------------------------------ */

#define SCENARIO_FRAMES 5000u
#define LONG_FRAMES 3000u

/** Deterministic synthetic PCM (triangle + LCG noise). */
static void synth(int16_t* pcm, uint32_t samples, uint32_t seed)
{
	uint32_t i = 0;
	uint32_t x = seed;
	for(i = 0; i < samples; i++)
	{
		x = x * 1664525u + 1013904223u;
		const int32_t tri = (int32_t)(i % 200u) * 300 - 30000;
		pcm[i] = (int16_t)(tri / 2 + (int32_t)(x >> 20) - 2048);
	}
}

/** Publish the scenario on a fresh stream. */
static void scenario(test_mixer* m, const int16_t* mono, const int16_t* stereo, int* failures)
{
	mixer_open(m, failures);
	audio_mixer_set_master(m->stream, audio_mixer_q16(0.8f));
	audio_mixer_publish_play(m->stream, 0u, 1u, mono, LONG_FRAMES, 1u, 1u, audio_mixer_gains(1u, 1.0f, 0.3f),
	                         audio_mixer_step(44100u, 48000u, 1.0f), 0u);
	audio_mixer_publish_play(m->stream, 1u, 1u, stereo, LONG_FRAMES, 2u, 0u, audio_mixer_gains(2u, 1.3f, -0.7f),
	                         audio_mixer_step(22050u, 48000u, 1.0f), 0u);
	audio_mixer_publish_play(m->stream, 2u, 1u, mono, LONG_FRAMES, 1u, 0u, audio_mixer_gains(1u, 2.5f, -0.2f),
	                         audio_mixer_step(48000u, 48000u, 1.7f), 0u);
}

/** FNV-1a 64 of the samples. */
static uint64_t fnv1a(const int16_t* samples, uint32_t count)
{
	uint64_t hash = 1469598103934665603u;
	uint32_t i = 0;
	for(i = 0; i < count; i++)
	{
		const uint16_t v = (uint16_t)samples[i];
		hash = (hash ^ (uint64_t)(v & 0xFFu)) * 1099511628211u;
		hash = (hash ^ (uint64_t)(v >> 8)) * 1099511628211u;
	}
	return hash;
}

static void test_regression(int* failures)
{
	static const uint32_t pieces[] = { 1u, 255u, 256u, 257u, 1000u, 3231u };
	int16_t mono[LONG_FRAMES];
	int16_t stereo[2u * LONG_FRAMES];
	int16_t whole[2u * SCENARIO_FRAMES];
	int16_t split[2u * SCENARIO_FRAMES];
	test_mixer a;
	test_mixer b;
	audio_mixer_counters c;
	uint32_t done = 0;
	uint32_t i = 0;
	synth(mono, LONG_FRAMES, 1u);
	synth(stereo, 2u * LONG_FRAMES, 2u);
	scenario(&a, mono, stereo, failures);
	render(&a, whole, SCENARIO_FRAMES, failures);
	scenario(&b, mono, stereo, failures);
	for(i = 0; i < sizeof(pieces) / sizeof(pieces[0]); i++)
	{
		render(&b, split + 2u * done, pieces[i], failures);
		done += pieces[i];
	}
	CHECK(SCENARIO_FRAMES == done, "pieces cover the scenario");
	CHECK(0 == memcmp(whole, split, sizeof(whole)), "one call == six calls of uneven sizes (chunk independence)");
	const uint64_t hash = fnv1a(whole, 2u * SCENARIO_FRAMES);
	audio_mixer_read_counters(a.stream, &c);
	printf("  scenario: hash %016llx, %llu samples clipped\n", (unsigned long long)hash, (unsigned long long)c.clipped_samples);
	CHECK(0xdfefc34fae434a47ull == hash, "golden hash of the mixed scenario (same bits in every lane)");
	CHECK(158u == c.clipped_samples, "golden clipped count");
	CHECK(1u == audio_mixer_done(a.stream, 2u) && 0u == audio_mixer_done(a.stream, 1u) && 0u == audio_mixer_done(a.stream, 0u),
	      "pitch 1.7 one-shot ended (1765 frames); the 22050 Hz one-shot (6531 frames) and the loop still play");
}

int main(void)
{
	int failures = 0;
	printf("Abyssal Engine audio mixer tests (061)\n");
	test_conversions(&failures);
	test_silence_and_arguments(&failures);
	test_mono(&failures);
	test_stereo_volume_master(&failures);
	test_saturation(&failures);
	test_loop_and_end(&failures);
	test_pause_resume_stop(&failures);
	test_rate_conversion(&failures);
	test_regression(&failures);
	if(0 != failures)
	{
		printf("%d failure(s)\n", failures);
		return 1;
	}
	printf("All tests passed\n");
	return 0;
}
