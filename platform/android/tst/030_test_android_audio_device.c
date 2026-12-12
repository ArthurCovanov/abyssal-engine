/**
 * @file    030_test_android_audio_device.c
 * @brief   On-device native test of the engine-owned audio device (Mission 0010).
 *
 * @details Plain native executable (no APK, no GameActivity), cross-compiled with the NDK and run
 *          through `adb shell` (tst/run_device_tests.sh). A headless engine (no Vulkan surface) opens
 *          the engine-owned miniaudio device through the public API:
 *          - NULL backend: open, run, suspend/resume, close, AUDIO accounting back to 0;
 *          - SYSTEM backend (AAudio, else OpenSL ES): open, device name and rate, frames rendered by
 *            the device thread over a timed window (compared with the wall clock), suspend stops the
 *            callbacks, resume restarts them, close, accounting back to 0;
 *          - destroy with a running SYSTEM device.
 *          No voice is played: the device renders silence (nobody listens to the phone).
 *          Exit code 0 = every check passed.
 *
 * @par Français
 *          Test natif sur téléphone du périphérique audio possédé par le moteur (miniaudio).
 *
 * @note    Abyssal Engine
 */

#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <time.h>

#include "engine.h"

/* Failures are counted through the caller's int* (no mutable file-scope state, CONVENTIONS 7 rule 2) */
#define CHECK(expr, what) do { if(expr) printf("  ok   %s\n", what); \
	else { printf("  FAIL %s (line %d: %s)\n", what, __LINE__, #expr); (*failures)++; } } while(0)

static void sleep_ms(long ms)
{
	struct timespec wait = { ms / 1000, (ms % 1000) * 1000000L };
	while(nanosleep(&wait, &wait) != 0) { }
}

static double now_s(void)
{
	struct timespec t;
	clock_gettime(CLOCK_MONOTONIC, &t);
	return (double)t.tv_sec + (double)t.tv_nsec * 1e-9;
}

static uint64_t audio_bytes(abyssal_engine* engine)
{
	abyssal_engine_memory_stats stats;
	memset(&stats, 0, sizeof(stats));
	if(RETURN_SUCCESS != abyssal_engine_get_memory_stats(engine, &stats, sizeof(stats)))
		return UINT64_MAX;
	return stats.category[ABYSSAL_MEMORY_AUDIO].current;
}

static uint64_t frames_rendered(abyssal_engine* engine, uint64_t* calls)
{
	abyssal_engine_audio_stats stats;
	memset(&stats, 0, sizeof(stats));
	if(RETURN_SUCCESS != abyssal_engine_audio_get_stats(engine, &stats, sizeof(stats)))
		return 0;
	if(calls)
		*calls = stats.render_calls;
	return stats.frames_rendered;
}

/** Run an open owned device for ms milliseconds, print the measured cadence, return the frames. */
static uint64_t measure(abyssal_engine* engine, const char* label, uint32_t rate, long ms)
{
	uint64_t calls0 = 0, calls1 = 0;
	const uint64_t f0 = frames_rendered(engine, &calls0);
	const double t0 = now_s();
	sleep_ms(ms);
	const uint64_t f1 = frames_rendered(engine, &calls1);
	const double elapsed = now_s() - t0;
	const double expected = elapsed * (double)rate;
	printf("  %s: %llu frames in %llu callbacks over %.3f s (wall clock expects %.0f, ratio %.3f, %.1f frames/callback)\n",
	       label, (unsigned long long)(f1 - f0), (unsigned long long)(calls1 - calls0), elapsed, expected,
	       expected > 0 ? (double)(f1 - f0) / expected : 0.0,
	       calls1 > calls0 ? (double)(f1 - f0) / (double)(calls1 - calls0) : 0.0);
	return f1 - f0;
}

static void test_backend(abyssal_engine* engine, uint32_t backend, const char* label, int* failures)
{
	abyssal_engine_audio_device_info info;
	char what[160];
	printf("%s backend\n", label);
	abyssal_engine_status status = abyssal_engine_audio_open_device(engine, NULL, backend);
	snprintf(what, sizeof(what), "open_device(%s): %s", label, abyssal_engine_status_string(status));
	CHECK(RETURN_SUCCESS == status, what);
	if(RETURN_SUCCESS != status)
		return;
	memset(&info, 0, sizeof(info));
	CHECK(RETURN_SUCCESS == abyssal_engine_audio_get_device_info(engine, &info, sizeof(info)), "get_device_info");
	printf("  device: backend=%u driver=%s has_device=%u rate=%u events=0x%x mask=0x%x name=\"%s\"\n",
	       (unsigned)info.backend, info.driver, (unsigned)info.has_device, (unsigned)info.sample_rate,
	       (unsigned)info.events, (unsigned)info.backend_mask, info.name);
	CHECK(info.backend == backend && info.sample_rate > 0, "selection and actual rate reported");
	CHECK(info.has_device == (backend == ABYSSAL_AUDIO_BACKEND_SYSTEM ? 1u : 0u), "has_device matches the backend");

	const uint64_t running = measure(engine, "running", info.sample_rate, 1500);
	CHECK(running > (uint64_t)info.sample_rate, "device thread rendered more than 1 s of frames in 1.5 s");
	CHECK(RETURN_SUCCESS == abyssal_engine_audio_device_suspend(engine), "suspend (drains in-flight callbacks)");
	const uint64_t suspended = measure(engine, "suspended", info.sample_rate, 300);
	CHECK(0u == suspended, "no frame rendered while suspended");
	CHECK(RETURN_SUCCESS == abyssal_engine_audio_device_resume(engine), "resume");
	const uint64_t resumed = measure(engine, "resumed", info.sample_rate, 500);
	CHECK(resumed > 0u, "frames rendered again after resume");
	memset(&info, 0, sizeof(info));
	(void)abyssal_engine_audio_get_device_info(engine, &info, sizeof(info));
	printf("  events after run: 0x%x\n", (unsigned)info.events);
	CHECK(RETURN_SUCCESS == abyssal_engine_audio_close(engine), "close (stop_and_drain before free)");
	CHECK(0u == audio_bytes(engine), "AUDIO accounting back to 0");
}

/** Every check of the test; failures counted through the caller's counter. */
static void run_checks(int* failures)
{
	abyssal_engine_host host;
	abyssal_engine_config config;
	abyssal_engine* engine = NULL;
	memset(&host, 0, sizeof(host)); /* headless: no Vulkan surface, no Vulkan call */
	abyssal_engine_config_init(&config);
	CHECK(RETURN_SUCCESS == abyssal_engine_create(&host, &config, &engine) && NULL != engine, "headless engine created");
	if(NULL == engine)
		return;
	abyssal_engine_audio_device_info info;
	memset(&info, 0, sizeof(info));
	CHECK(RETURN_SUCCESS == abyssal_engine_audio_get_device_info(engine, &info, sizeof(info)), "device info before open");
	printf("  compiled backends mask=0x%x\n", (unsigned)info.backend_mask);

	test_backend(engine, ABYSSAL_AUDIO_BACKEND_NULL, "NULL", failures);
	test_backend(engine, ABYSSAL_AUDIO_BACKEND_SYSTEM, "SYSTEM", failures);

	printf("destroy with a running SYSTEM device\n");
	abyssal_engine_status status = abyssal_engine_audio_open_device(engine, NULL, ABYSSAL_AUDIO_BACKEND_SYSTEM);
	CHECK(RETURN_SUCCESS == status, "reopen SYSTEM");
	if(RETURN_SUCCESS == status)
		sleep_ms(200);
	abyssal_engine_destroy(engine);
	printf("  ok   destroy returned\n");
}

int main(void)
{
	int failures = 0;
	setvbuf(stdout, NULL, _IONBF, 0);
	printf("Android native audio device test (engine-owned miniaudio)\n");
	run_checks(&failures);
	printf("%s (%d failure%s)\n", failures ? "FAILED" : "All Android audio device tests passed", failures,
	       failures == 1 ? "" : "s");
	return failures ? 1 : 0;
}
