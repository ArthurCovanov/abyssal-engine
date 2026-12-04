/**
 * @file    066_test_audio_device_faults.c
 * @brief   Engine-owned device: a backend stop that is NOT confirmed (Mission 0010, review cycle 1).
 *
 * @details This translation unit #includes audio/device/audio_device.c with the compile-time seam
 *          AUDIO_DEVICE_BACKEND_STOP replaced, so the library itself has no injection symbol. On the
 *          clocked null backend (no hardware):
 *          1. stop fails but the backend really stopped: the bounded settle check sees no callback,
 *             the device is drained, close succeeds, AUDIO accounting back to 0;
 *          2. stop fails and the backend keeps calling the data callback: the gate keeps the pull out
 *             (no pull after stop_and_drain although callbacks keep arriving), stop_and_drain reports
 *             NOT drained, the device is quarantined (start refused, LOST event), close returns
 *             AUDIO_PLAYING_EXCEPTION and keeps the block (host allocation still live, AUDIO > 0);
 *          3. the normal path (confirmed stop) still closes with RETURN_SUCCESS.
 *
 * @par Français
 *          Arrêt du backend non confirmé : quarantaine bornée au lieu d'une libération sous rappel.
 *
 * @note    Abyssal Engine
 */
#include <pthread.h>
#include <stdatomic.h>
#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "audio/device/audio_device.h"

/** Injected stop behaviours (the test pull context carries the mode). */
enum { STOP_REAL = 0, STOP_FAIL_AFTER_STOPPING, STOP_FAIL_RUNNING };

typedef struct fault_test
{
	int stop_mode;
	atomic_uint pulls;
} fault_test;

struct audio_device;
static int fault_stop(struct audio_device* device); /* ma_result is not declared yet: int-compatible */
#define AUDIO_DEVICE_BACKEND_STOP(device) fault_stop(device)
#include "audio/device/audio_device.c"

static int fault_stop(struct audio_device* device)
{
	const fault_test* test = device->pull_ctx;
	if(STOP_FAIL_RUNNING == test->stop_mode)
		return MA_ERROR; /* claims failure, the backend keeps calling device_data */
	const ma_result result = ma_device_stop(&device->backend);
	return STOP_FAIL_AFTER_STOPPING == test->stop_mode ? MA_ERROR : result;
}

#define REQUIRE(expr) do { if(!(expr)) { fprintf(stderr, "FAIL line %d: %s\n", __LINE__, #expr); exit(1); } } while(0)

typedef struct host_allocator
{
	unsigned attempted, released;
	size_t live_bytes;
} host_allocator;

static void* host_allocate(void* user, size_t size, size_t alignment)
{
	host_allocator* host = user;
	host->attempted++;
	void* base = malloc(size + alignment + sizeof(void*));
	REQUIRE(base);
	uintptr_t aligned = ((uintptr_t)base + sizeof(void*) + alignment - 1u) & ~(uintptr_t)(alignment - 1u);
	((void**)aligned)[-1] = base;
	host->live_bytes += size;
	return (void*)aligned;
}

static void host_release(void* user, void* pointer, size_t size, size_t alignment)
{
	(void)alignment;
	host_allocator* host = user;
	REQUIRE(host->live_bytes >= size);
	host->live_bytes -= size;
	host->released++;
	memset(pointer, 0x5a, size);
	free(((void**)pointer)[-1]);
}

static void pull_silence(void* user, int16_t* out, uint32_t frames)
{
	fault_test* test = user;
	memset(out, 0, (size_t)frames * 2u * sizeof(*out));
	atomic_fetch_add_explicit(&test->pulls, 1u, memory_order_relaxed);
}

/** Open a clocked null device and start it until the pull ran at least once. */
static audio_device* start_device(engine_memory* memory, fault_test* test)
{
	audio_device* device = NULL;
	uint32_t rate = 0;
	REQUIRE(audio_device_open(memory, 2u, 0u, &device, &rate) == RETURN_SUCCESS && device && rate);
	REQUIRE(audio_device_start(device, pull_silence, test) == RETURN_SUCCESS);
	for(int i = 0; i < 2000 && atomic_load(&test->pulls) == 0u; i++)
		ma_sleep(1);
	REQUIRE(atomic_load(&test->pulls) > 0u);
	return device;
}

static void test_fail_after_stopping(void)
{
	engine_memory memory;
	host_allocator host = {0};
	abyssal_engine_allocator allocator = { &host, host_allocate, host_release };
	REQUIRE(engine_memory_init(&memory, &allocator) == RETURN_SUCCESS);
	fault_test test = { .stop_mode = STOP_FAIL_AFTER_STOPPING };
	atomic_init(&test.pulls, 0u);
	audio_device* device = start_device(&memory, &test);
	REQUIRE(audio_device_stop_and_drain(device));
	REQUIRE(!device->quarantined);
	REQUIRE(audio_device_close(device) == RETURN_SUCCESS);
	REQUIRE(host.released == host.attempted && host.live_bytes == 0);
	REQUIRE(memory.accounting.category[MEMORY_CATEGORY_AUDIO].current == 0);
	puts("  ok   failed stop, backend stopped: settle check drains, close frees, AUDIO 0");
}

static void test_fail_running(void)
{
	engine_memory memory;
	host_allocator host = {0};
	abyssal_engine_allocator allocator = { &host, host_allocate, host_release };
	REQUIRE(engine_memory_init(&memory, &allocator) == RETURN_SUCCESS);
	fault_test test = { .stop_mode = STOP_FAIL_RUNNING };
	atomic_init(&test.pulls, 0u);
	audio_device* device = start_device(&memory, &test);

	REQUIRE(!audio_device_stop_and_drain(device));
	REQUIRE(device->quarantined);
	REQUIRE(audio_device_events(device) & AUDIO_DEVICE_EVENT_LOST);
	/* Callbacks keep arriving but none reaches the pull. */
	const unsigned pulls = atomic_load(&test.pulls);
	const unsigned entered = atomic_load(&device->entered);
	ma_sleep(100);
	REQUIRE(atomic_load(&device->entered) > entered);
	REQUIRE(atomic_load(&test.pulls) == pulls);
	/* Quarantined: no restart, close keeps the block (nothing freed under a running callback). */
	REQUIRE(audio_device_start(device, pull_silence, &test) == AUDIO_INIT_EXCEPTION);
	REQUIRE(!audio_device_stop_and_drain(device));
	REQUIRE(audio_device_close(device) == AUDIO_PLAYING_EXCEPTION);
	REQUIRE(host.released == 0 && host.live_bytes > 0);
	REQUIRE(memory.accounting.category[MEMORY_CATEGORY_AUDIO].current == host.live_bytes);
	REQUIRE(atomic_load(&test.pulls) == pulls);

	/* Test cleanup only: really stop the backend, lift the quarantine, close for real. */
	REQUIRE(ma_device_stop(&device->backend) == MA_SUCCESS);
	device->quarantined = false;
	REQUIRE(audio_device_close(device) == RETURN_SUCCESS);
	REQUIRE(host.live_bytes == 0 && memory.accounting.category[MEMORY_CATEGORY_AUDIO].current == 0);
	puts("  ok   failed stop, backend running: gate keeps the pull out, quarantined, close keeps the block");
}

static void test_confirmed(void)
{
	engine_memory memory;
	host_allocator host = {0};
	abyssal_engine_allocator allocator = { &host, host_allocate, host_release };
	REQUIRE(engine_memory_init(&memory, &allocator) == RETURN_SUCCESS);
	fault_test test = { .stop_mode = STOP_REAL };
	atomic_init(&test.pulls, 0u);
	audio_device* device = start_device(&memory, &test);
	REQUIRE(audio_device_close(device) == RETURN_SUCCESS);
	REQUIRE(host.live_bytes == 0 && memory.accounting.category[MEMORY_CATEGORY_AUDIO].current == 0);
	puts("  ok   confirmed stop: close frees");
}

int main(void)
{
	test_fail_after_stopping();
	test_fail_running();
	test_confirmed();
	puts("All audio device fault tests passed");
	return 0;
}
