/* Mission 0010: real adapter, clocked null, no playback hardware required. */
#include <pthread.h>
#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#include "audio/device/audio_device.h"

#define REQUIRE(expr) do { if(!(expr)) { fprintf(stderr, "FAIL line %d: %s\n", __LINE__, #expr); exit(1); } } while(0)

static struct timespec deadline(long ms)
{
	struct timespec t;
	REQUIRE(timespec_get(&t, TIME_UTC) == TIME_UTC);
	t.tv_sec += ms / 1000L;
	t.tv_nsec += (ms % 1000L) * 1000000L;
	t.tv_sec += t.tv_nsec / 1000000000L;
	t.tv_nsec %= 1000000000L;
	return t;
}

typedef struct host_allocator
{
	pthread_t owner;
	bool fail;
	unsigned attempted, released;
	size_t live_bytes;
} host_allocator;

static void* host_allocate(void* user, size_t size, size_t alignment)
{
	host_allocator* host = user;
	REQUIRE(pthread_equal(host->owner, pthread_self()));
	host->attempted++;
	if(host->fail)
		return NULL;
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
	REQUIRE(pthread_equal(host->owner, pthread_self()));
	REQUIRE(host->live_bytes >= size);
	host->live_bytes -= size;
	host->released++;
	memset(pointer, 0x5a, size);
	free(((void**)pointer)[-1]);
}

static void test_open(void)
{
	engine_memory memory;
	host_allocator host = { .owner = pthread_self(), .fail = true };
	abyssal_engine_allocator allocator = { &host, host_allocate, host_release };
	REQUIRE(engine_memory_init(&memory, &allocator) == RETURN_SUCCESS);
	audio_device* device = NULL;
	uint32_t rate = 123u;
	REQUIRE(audio_device_open(&memory, 0, 0, &device, &rate) == INVALID_PARAMETER_EXCEPTION);
	REQUIRE(!device && !rate);
	uint64_t budgets[MEMORY_CATEGORY_COUNT] = { [MEMORY_CATEGORY_AUDIO] = 1u };
	memory_set_policy(&memory.accounting, 1, budgets, 0);
	REQUIRE(audio_device_open(&memory, 2, 0, &device, &rate) == MEMORY_ALLOCATION_EXCEPTION);
	REQUIRE(!device && !rate);
	REQUIRE(memory.accounting.category[MEMORY_CATEGORY_AUDIO].current == 0);
	REQUIRE(host.attempted == 0);
	memory_set_policy(&memory.accounting, 0, NULL, 0);
	REQUIRE(audio_device_open(&memory, 2, 0, &device, &rate) == MEMORY_ALLOCATION_EXCEPTION);
	REQUIRE(!device && !rate && !host.live_bytes && !host.released);
	REQUIRE(memory.accounting.category[MEMORY_CATEGORY_AUDIO].pending == 0);
	REQUIRE(memory.accounting.category[MEMORY_CATEGORY_AUDIO].current == 0);
	host.fail = false;
	REQUIRE(audio_device_open(&memory, 2, 44100, &device, &rate) == RETURN_SUCCESS);
	REQUIRE(rate == 44100u && strstr(audio_device_name(device), "NULL"));
	REQUIRE(!audio_device_events(device));
	REQUIRE(host.live_bytes > 0 && memory.accounting.category[MEMORY_CATEGORY_AUDIO].current == host.live_bytes);
	audio_device_close(device);
	REQUIRE(memory.accounting.category[MEMORY_CATEGORY_AUDIO].current == 0);
	REQUIRE(host.attempted == 2 && host.released == 1 && !host.live_bytes);
}

typedef struct drain_test
{
	pthread_mutex_t lock;
	pthread_cond_t changed;
	bool hold, in_pull, stopping, release, completed, stopped;
	uint64_t frames;
} drain_test;

static void pull_silence(void* user, int16_t* out, uint32_t frames)
{
	drain_test* test = user;
	REQUIRE(out && frames);
	pthread_mutex_lock(&test->lock);
	if(test->hold && !test->completed)
	{
		test->in_pull = true;
		pthread_cond_broadcast(&test->changed);
		while(!test->release)
			pthread_cond_wait(&test->changed, &test->lock);
		test->completed = true;
	}
	memset(out, 0, (size_t)frames * 2u * sizeof(*out));
	test->frames += frames;
	pthread_cond_broadcast(&test->changed);
	pthread_mutex_unlock(&test->lock);
}

static void* device_owner(void* user)
{
	drain_test* test = user;
	engine_memory memory;
	audio_device* device;
	uint32_t rate;
	host_allocator host = { .owner = pthread_self() };
	abyssal_engine_allocator allocator = { &host, host_allocate, host_release };
	REQUIRE(engine_memory_init(&memory, &allocator) == RETURN_SUCCESS);
	REQUIRE(audio_device_open(&memory, 2, 0, &device, &rate) == RETURN_SUCCESS);
	REQUIRE(rate > 0);
	REQUIRE(audio_device_start(device, NULL, test) == NULL_POINTER_EXCEPTION);
	REQUIRE(audio_device_start(device, pull_silence, test) == RETURN_SUCCESS);
	REQUIRE(audio_device_start(device, pull_silence, test) != RETURN_SUCCESS);
	pthread_mutex_lock(&test->lock);
	test->hold = true; /* Only block after start; start itself can request playback. */
	struct timespec until = deadline(3000);
	while(!test->in_pull)
		REQUIRE(pthread_cond_timedwait(&test->changed, &test->lock, &until) == 0);
	test->stopping = true;
	pthread_cond_broadcast(&test->changed);
	pthread_mutex_unlock(&test->lock);

	audio_device_stop_and_drain(device);
	pthread_mutex_lock(&test->lock);
	REQUIRE(test->completed && test->frames > 0);
	test->stopped = true;
	const uint64_t drained_frames = test->frames;
	pthread_cond_broadcast(&test->changed);
	pthread_mutex_unlock(&test->lock);
	REQUIRE(!audio_device_events(device));
	audio_device_stop_and_drain(device);
	REQUIRE(test->frames == drained_frames);
	REQUIRE(host.attempted == 1 && host.released == 0);
	/* Resume with the same pull context; close must drain it too. */
	REQUIRE(audio_device_start(device, pull_silence, test) == RETURN_SUCCESS);
	pthread_mutex_lock(&test->lock);
	until = deadline(3000);
	while(test->frames == drained_frames)
		REQUIRE(pthread_cond_timedwait(&test->changed, &test->lock, &until) == 0);
	pthread_mutex_unlock(&test->lock);
	audio_device_close(device);
	REQUIRE(host.attempted == 1 && host.released == 1 && !host.live_bytes);
	REQUIRE(memory.accounting.category[MEMORY_CATEGORY_AUDIO].current == 0);
	return NULL;
}

static void test_drain(void)
{
	drain_test test = {0};
	REQUIRE(pthread_mutex_init(&test.lock, NULL) == 0);
	REQUIRE(pthread_cond_init(&test.changed, NULL) == 0);
	pthread_t owner;
	REQUIRE(pthread_create(&owner, NULL, device_owner, &test) == 0);
	pthread_mutex_lock(&test.lock);
	struct timespec until = deadline(3000);
	while(!test.stopping)
		REQUIRE(pthread_cond_timedwait(&test.changed, &test.lock, &until) == 0);
	REQUIRE(test.in_pull && !test.completed);
	until = deadline(100);
	/* A real pull is parked until explicitly released. A broken drain returns
	 * while it is parked; this timed observation bounds the negative assertion. */
	while(!test.stopped && pthread_cond_timedwait(&test.changed, &test.lock, &until) == 0) { }
	REQUIRE(!test.stopped);
	test.release = true;
	pthread_cond_broadcast(&test.changed);
	until = deadline(3000);
	while(!test.stopped)
		REQUIRE(pthread_cond_timedwait(&test.changed, &test.lock, &until) == 0);
	pthread_mutex_unlock(&test.lock);
	REQUIRE(pthread_join(owner, NULL) == 0);
	pthread_cond_destroy(&test.changed);
	pthread_mutex_destroy(&test.lock);
}

int main(void)
{
	test_open();
	test_drain();
	puts("audio device adapter: PASS");
	return 0;
}
