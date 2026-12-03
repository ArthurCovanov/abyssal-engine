/**
 * @file    061_test_glfw_audio.c
 * @brief   Headless tests of the GLFW OpenAL audio backend (Mission 0009).
 *
 * @details Plain C assert-based tests, no window, no GPU: a headless engine
 *          (no surface, no application) drives the backend through
 *          abyssal_platform_glfw_audio_start / _stop / _get_stats.
 *          Cases:
 *            1. argument checks (NULL engine / config / out, stop(NULL));
 *            2. silent=1: the mixer is pumped without any device, voices play
 *               and end exactly as with a device (frames_rendered > 0,
 *               device_open == 0, engine voices_ended == 1);
 *            3. device mode: if an OpenAL device opens, a one-shot is played
 *               to its end and buffers_processed > 0 is checked; otherwise
 *               this case is reported as SKIP (not a failure).
 *          The audio fixture is loaded through the platform file source, so
 *          the working directory must be the repository root (the test is
 *          registered with WORKING_DIRECTORY = the repository root).
 *          Both modes also check real-time pacing: the one-shot must end
 *          after roughly its own duration (a stream that renders slower or
 *          faster than real time - e.g. a buffer queued twice - fails).
 *
 * @par Français
 *          Tests unitaires headless du backend audio OpenAL GLFW (Mission
 *          0009) : pas de fenêtre, pas de GPU ...
 *
 * @note    Abyssal Engine
 */

#undef NDEBUG
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#include "engine.h"
#include "api/platform_glfw.h"

#define OGG_FIXTURE "engine/res/audio/sounds/WEAPSwrd_Epee (ID 0129)_LS.ogg"
#define POLL_TIMEOUT_MS 3000u
#define POLL_STEP_MS 10u

static void check(int* failures, int cond, const char* msg)
{
	if(!cond)
	{
		fprintf(stderr, "  FAIL %s\n", msg);
		(*failures)++;
	}
}

/** Sleep for ms milliseconds. */
static void sleep_ms(uint32_t ms)
{
	struct timespec req = { (time_t)(ms / 1000u), (long)((ms % 1000u) * 1000000L) };
	nanosleep(&req, NULL);
}

/** Monotonic milliseconds. */
static uint64_t now_ms(void)
{
	struct timespec ts;
	clock_gettime(CLOCK_MONOTONIC, &ts);
	return (uint64_t)ts.tv_sec * 1000u + (uint64_t)ts.tv_nsec / 1000000u;
}

/** Duration of an AUDIO asset in ms. */
static uint64_t asset_duration_ms(abyssal_engine* engine, abyssal_engine_asset asset)
{
	abyssal_engine_audio_asset pcm;
	assert(RETURN_SUCCESS == abyssal_engine_asset_audio(engine, asset, &pcm, (uint32_t)sizeof(pcm)));
	assert(0u < pcm.sample_rate);
	return pcm.frames * 1000u / pcm.sample_rate;
}

/** Real-time pacing: the voice lasted between 0.75x and 1.5x its duration (+ 300 ms device latency). */
static void check_pacing(int* failures, const char* mode, uint64_t elapsed_ms, uint64_t duration_ms)
{
	printf("  %s: one-shot of %llu ms ended after %llu ms\n", mode, (unsigned long long)duration_ms,
	       (unsigned long long)elapsed_ms);
	check(failures, elapsed_ms * 4u >= duration_ms * 3u, "pacing: not faster than real time");
	check(failures, elapsed_ms * 2u <= duration_ms * 3u + 600u, "pacing: not slower than real time");
}

/** Create a headless engine (no window, no surface, no application) whose
 *  asset layer reads files through the platform file source. */
static abyssal_engine* create_headless_engine(void)
{
	abyssal_engine_host host;
	abyssal_engine_config config;
	abyssal_engine* engine = NULL;
	memset(&host, 0, sizeof(host)); /* headless: no vk_create_surface, no present */
	abyssal_engine_config_init(&config);
	abyssal_platform_glfw_file_source(&(config.assets.source));
	assert(RETURN_SUCCESS == abyssal_engine_create(&host, &config, &engine));
	return engine;
}

/** Play the fixture one-shot and poll the voice state until it reports
 *  STOPPED, or POLL_TIMEOUT_MS elapses. Returns 1 on stop, 0 on timeout. */
static int play_until_stopped(abyssal_engine* engine, abyssal_engine_asset asset, abyssal_engine_voice* voice,
                              uint64_t* elapsed_ms)
{
	const uint64_t start = now_ms();
	abyssal_engine_play_desc pd;
	abyssal_engine_play_desc_init(&pd);
	assert(RETURN_SUCCESS == abyssal_engine_audio_play(engine, asset, &pd, voice));
	{
		uint32_t elapsed = 0u;
		while(elapsed < POLL_TIMEOUT_MS)
		{
			abyssal_engine_voice_state state;
			assert(RETURN_SUCCESS == abyssal_engine_audio_voice_state(engine, *voice, &state));
			if(ABYSSAL_VOICE_STOPPED == state)
			{
				*elapsed_ms = now_ms() - start;
				return 1;
			}
			sleep_ms(POLL_STEP_MS);
			elapsed += POLL_STEP_MS;
		}
	}
	return 0;
}

/* ------------------------------------------------------------------ */
/* 3. Argument checks                                                 */
/* ------------------------------------------------------------------ */

static void test_argument_checks(void)
{
	abyssal_engine* engine = create_headless_engine();
	abyssal_platform_glfw_audio_config cfg;
	abyssal_platform_glfw_audio_config_init(&cfg);
	abyssal_platform_glfw_audio* audio = NULL;
	assert(NULL_POINTER_EXCEPTION == abyssal_platform_glfw_audio_start(NULL, &cfg, &audio));
	assert(NULL_POINTER_EXCEPTION == abyssal_platform_glfw_audio_start(engine, NULL, &audio));
	assert(NULL_POINTER_EXCEPTION == abyssal_platform_glfw_audio_start(engine, &cfg, NULL));
	assert(NULL == audio);
	abyssal_platform_glfw_audio_stop(NULL); /* NULL = no-op, must not crash */
	abyssal_engine_destroy(engine);
	printf("  argument checks: ok\n");
}

/* ------------------------------------------------------------------ */
/* 2. Silent mode: no device, mixer still pumped                      */
/* ------------------------------------------------------------------ */

static void test_silent_mode(int* failures)
{
	abyssal_engine* engine = create_headless_engine();
	abyssal_platform_glfw_audio_config cfg;
	abyssal_platform_glfw_audio_config_init(&cfg);
	cfg.silent = 1;
	abyssal_platform_glfw_audio* audio = NULL;
	assert(RETURN_SUCCESS == abyssal_platform_glfw_audio_start(engine, &cfg, &audio));
	assert(NULL != audio);

	abyssal_engine_asset asset;
	assert(RETURN_SUCCESS == abyssal_engine_load_asset(engine, ABYSSAL_ASSET_AUDIO, OGG_FIXTURE, &asset));

	abyssal_engine_voice voice;
	uint64_t elapsed = 0;
	assert(play_until_stopped(engine, asset, &voice, &elapsed));
	check_pacing(failures, "silent", elapsed, asset_duration_ms(engine, asset));

	abyssal_platform_glfw_audio_stats bs;
	abyssal_platform_glfw_audio_get_stats(audio, &bs);
	check(failures, 0 == bs.device_open, "silent: backend device_open == 0");
	check(failures, bs.frames_rendered > 0, "silent: backend frames_rendered > 0");

	abyssal_engine_audio_stats es;
	assert(RETURN_SUCCESS == abyssal_engine_audio_get_stats(engine, &es, sizeof(es)));
	check(failures, es.voices_ended == 1, "silent: engine voices_ended == 1");

	abyssal_platform_glfw_audio_stop(audio);
	assert(RETURN_SUCCESS == abyssal_engine_release_asset(engine, asset));
	abyssal_engine_destroy(engine);
	printf("  silent mode: ok\n");
}

/* ------------------------------------------------------------------ */
/* 1. Device mode (skipped without an OpenAL device)                  */
/* ------------------------------------------------------------------ */

static void test_device_mode(int* failures)
{
	abyssal_engine* engine = create_headless_engine();
	abyssal_platform_glfw_audio_config cfg;
	abyssal_platform_glfw_audio_config_init(&cfg); /* silent = 0 */
	abyssal_platform_glfw_audio* audio = NULL;
	assert(RETURN_SUCCESS == abyssal_platform_glfw_audio_start(engine, &cfg, &audio));
	assert(NULL != audio);

	{
		abyssal_platform_glfw_audio_stats bs;
		abyssal_platform_glfw_audio_get_stats(audio, &bs);
		if(0 == bs.device_open)
		{
			printf("  SKIP device mode: no OpenAL device available (running silent)\n");
			abyssal_platform_glfw_audio_stop(audio);
			abyssal_engine_destroy(engine);
			return;
		}
	}

	abyssal_engine_asset asset;
	assert(RETURN_SUCCESS == abyssal_engine_load_asset(engine, ABYSSAL_ASSET_AUDIO, OGG_FIXTURE, &asset));

	abyssal_engine_voice voice;
	uint64_t elapsed = 0;
	assert(play_until_stopped(engine, asset, &voice, &elapsed));
	check_pacing(failures, "device", elapsed, asset_duration_ms(engine, asset));

	{
		abyssal_platform_glfw_audio_stats bs;
		abyssal_platform_glfw_audio_get_stats(audio, &bs);
		check(failures, bs.buffers_processed > 0, "device: buffers_processed > 0");
		check(failures, bs.buffers_queued >= bs.buffers_processed,
			  "device: buffers_queued >= buffers_processed");
		printf("  device: name=\"%s\" rate=%u queued=%llu processed=%llu underruns=%llu frames=%llu\n",
			bs.device_name, bs.sample_rate,
			(unsigned long long)bs.buffers_queued,
			(unsigned long long)bs.buffers_processed,
			(unsigned long long)bs.underruns,
			(unsigned long long)bs.frames_rendered);
	}

	abyssal_platform_glfw_audio_stop(audio);
	assert(RETURN_SUCCESS == abyssal_engine_release_asset(engine, asset));
	abyssal_engine_destroy(engine);
	printf("  device mode: ok\n");
}

int main(void)
{
	printf("Abyssal Engine GLFW audio backend tests (061)\n");
	int failures = 0;
	test_argument_checks();
	test_silent_mode(&failures);
	test_device_mode(&failures);
	if(0 == failures)
	{
		printf("All tests passed\n");
		return EXIT_SUCCESS;
	}
	printf("%d failure(s)\n", failures);
	return EXIT_FAILURE;
}
