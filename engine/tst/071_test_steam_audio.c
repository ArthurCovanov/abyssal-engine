/**
 * @file    071_test_steam_audio.c
 * @brief   Mission 0011 stage 2: the optional Steam Audio backend through the
 *          public API, with the REAL library loaded at run time
 *          (audio/steam/audio_steam.c; nothing linked).
 *
 * @details Built with the backend source whatever ABYSSAL_AUDIO_STEAM says
 *          (the engine default stays audio_steam_none.c). The library is found
 *          like in production (exe directory, PATH / LD_LIBRARY_PATH); the
 *          build passes its directory only through the test environment
 *          (CMake ABYSSAL_STEAM_AUDIO_LIBRARY_DIR, never a path in the repo).
 *          - library absent: MEDIUM is valid, effective = exactly LOW with
 *            LIBRARY_MISSING; exit 77 (skipped) unless
 *            ABYSSAL_TEST_STEAM_AUDIO_REQUIRED=1 (then it fails);
 *          - library present: capabilities (HRTF, version 4.8.x), binaural
 *            render (source on the right: right louder, left not silent),
 *            open / close accounting back to the pre-open value, no spill at
 *            the measured arena size;
 *          - forced exhaustion (arena of 4 KiB through engine_tuning): the SDK
 *            creates complete (no NULL ever returned), spill > 0, the overflow
 *            latches exactly LOW with SPATIAL_MEMORY_OVERFLOW, one WARNING log
 *            line, both setters stay degraded, render keeps running, close
 *            frees every spill block (frees == allocations, current 0), and a
 *            reopen with the measured size gets HRTF back (new generation).
 *          - SDK create failure with the library loaded (stub entry points, runs
 *            without the SDK): reason SPATIAL_INIT_FAILED, never
 *            LIBRARY_MISSING; drained: unwound (context released, arena freed,
 *            slot free); undrained (a callback still inside the allocator
 *            gate): pinned, nothing released or freed until the close drains.
 *          - close that cannot drain (stub generation, a callback held in the
 *            gate): AUDIO_PLAYING_EXCEPTION, nothing retired, the mixer block
 *            stays reachable; a retry while held is refused; after the callback
 *            leaves, the next close (audio left closed, or reopened: BUSY
 *            meanwhile) unpins, frees everything, AUDIO back; a following open
 *            claims the slot. Destroy after such a close: drained -> nothing
 *            kept; still held -> abandoned (one WARNING, slot busy for a later
 *            engine, only the arena and mixer block kept; freed by the test).
 *          The NULL-return negative control (process death without the spill)
 *          is the committed probe tst/probes/steam_audio_sdk.c (child process,
 *          run by tst/probes/run_steam_audio_sdk.py).
 *
 * @note    Abyssal Engine
 */

#include <math.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <phonon.h>

#include "api/engine.h"
#include "core/engine_core.h"
#include "fixture/fake_renderer.h"
#include "fixture/frame_test_support.h"
#include "fixture/raw_audio_codec.h"

#define CHECK(cond, msg) do { if(!(cond)) { fprintf(stderr, "  FAIL %s (%s:%d)\n", msg, __FILE__, __LINE__); (*failures)++; } } while(0)

#define TONE_FRAMES 4096u
#define FILE_CAPACITY (TONE_FRAMES * 2u + 256u)
#define RENDER_FRAMES 480u
#define SKIP_CODE 77

typedef struct counting_allocator
{
	size_t live_bytes;
	long live_blocks;
} counting_allocator;

typedef struct log_counter
{
	uint32_t overflow_warnings; /**< "Steam Audio arena overflow" WARNING lines. */
	uint32_t spill_warnings;    /**< Memory overrun WARNING lines with the cause "spill". */
	uint32_t abandoned_warnings; /**< "spatial generation did not drain at destroy" WARNING lines. */
} log_counter;

/** The fake GPU first (host.user stays the fake GPU for the renderer), log counters after it. */
typedef struct logged_gpu
{
	fake_gpu gpu;
	log_counter logs;
} logged_gpu;

typedef struct world
{
	counting_allocator allocator;
	logged_gpu* lg;
	unsigned char file[FILE_CAPACITY];
	size_t file_size;
	long outstanding;
	fake_gpu* gpu;
	abyssal_engine* engine;
	abyssal_engine_asset tone;
} world;

static void* test_allocate(void* user, size_t size, size_t alignment)
{
	counting_allocator* a = (counting_allocator*)user;
	void* p = malloc(size + alignment + sizeof(void*));
	if(NULL == p)
		return NULL;
	a->live_bytes += size;
	a->live_blocks++;
	const uintptr_t aligned = ((uintptr_t)p + sizeof(void*) + alignment - 1u) & ~(uintptr_t)(alignment - 1u);
	((void**)aligned)[-1] = p;
	return (void*)aligned;
}

static void test_release(void* user, void* pointer, size_t size, size_t alignment)
{
	counting_allocator* a = (counting_allocator*)user;
	(void)alignment;
	a->live_bytes -= size;
	a->live_blocks--;
	free(((void**)pointer)[-1]);
}

static abyssal_engine_status file_read(void* user, const char* path, void** data, size_t* size)
{
	world* w = (world*)user;
	if(0 != strcmp(path, "tone.raw"))
		return FILE_NOT_FOUND_EXCEPTION;
	unsigned char* copy = (unsigned char*)malloc(w->file_size);
	if(NULL == copy)
		return MEMORY_ALLOCATION_EXCEPTION;
	memcpy(copy, w->file, w->file_size);
	*data = copy;
	*size = w->file_size;
	w->outstanding++;
	return RETURN_SUCCESS;
}

static void file_release(void* user, void* data, size_t size)
{
	world* w = (world*)user;
	(void)size;
	if(NULL != data)
	{
		w->outstanding--;
		free(data);
	}
}

static void count_log(void* user, abyssal_engine_log_level level, const char* message)
{
	log_counter* logs = &(((logged_gpu*)user)->logs);
	fake_gpu_log(user, level, message);
	if(ABYSSAL_LOG_WARNING == level && NULL != strstr(message, "Steam Audio arena overflow"))
		logs->overflow_warnings++;
	if(ABYSSAL_LOG_WARNING == level && NULL != strstr(message, "spill"))
		logs->spill_warnings++;
	if(ABYSSAL_LOG_WARNING == level && NULL != strstr(message, "did not drain at destroy"))
		logs->abandoned_warnings++;
}

static int world_open(world* w, int* failures)
{
	abyssal_engine_host host;
	abyssal_engine_config config;
	int16_t tone[TONE_FRAMES];
	memset(w, 0, sizeof(*w));
	for(uint32_t i = 0; i < TONE_FRAMES; i++)
		tone[i] = (int16_t)(8000.0 * sin(2.0 * 3.14159265358979 * 440.0 * (double)i / 48000.0));
	w->file_size = raw_audio_file(w->file, FILE_CAPACITY, 1u, 48000u, tone, TONE_FRAMES);
	w->lg = (logged_gpu*)calloc(1u, sizeof(logged_gpu));
	if(NULL == w->lg)
		return 0;
	w->gpu = &(w->lg->gpu);
	frame_test_host(&host, w->gpu);
	host.log = count_log;
	abyssal_engine_config_init(&config);
	config.memory.policy = ABYSSAL_MEMORY_POLICY_CONTROLLED;
	config.allocator.user = &(w->allocator);
	config.allocator.allocate = test_allocate;
	config.allocator.release = test_release;
	config.assets.source.user = w;
	config.assets.source.read = file_read;
	config.assets.source.release = file_release;
	CHECK(RETURN_SUCCESS == abyssal_engine_create(&host, &config, &(w->engine)) && NULL != w->engine, "create");
	if(NULL == w->engine)
		return 0;
	CHECK(RETURN_SUCCESS == abyssal_engine_load_asset(w->engine, ABYSSAL_ASSET_AUDIO, "tone.raw", &(w->tone)), "load tone");
	return 1;
}

static void world_close(world* w, int* failures)
{
	if(0u != w->tone.id)
		(void)abyssal_engine_release_asset(w->engine, w->tone);
	abyssal_engine_destroy(w->engine);
	free(w->lg);
	CHECK(0 == w->allocator.live_blocks && 0u == w->allocator.live_bytes, "no host block left");
	CHECK(0 == w->outstanding, "no file left");
}

static abyssal_engine_audio_settings settings_sized(void)
{
	abyssal_engine_audio_settings s;
	memset(&s, 0, sizeof(s));
	s.size = (uint32_t)sizeof(s);
	return s;
}

static abyssal_engine_audio_settings effective_of(abyssal_engine* engine, int* failures)
{
	abyssal_engine_audio_settings eff = settings_sized();
	CHECK(RETURN_SUCCESS == abyssal_engine_audio_get_settings(engine, NULL, &eff), "get effective");
	return eff;
}

static abyssal_engine_audio_settings preset(abyssal_engine* engine, uint32_t level, int* failures)
{
	abyssal_engine_audio_settings s = settings_sized();
	CHECK(RETURN_SUCCESS == abyssal_engine_audio_get_preset(engine, level, &s), "preset");
	return s;
}

static abyssal_engine_memory_stats stats_of(abyssal_engine* engine, int* failures)
{
	abyssal_engine_memory_stats stats;
	memset(&stats, 0, sizeof(stats));
	CHECK(RETURN_SUCCESS == abyssal_engine_get_memory_stats(engine, &stats, (uint32_t)sizeof(stats)), "memory stats");
	return stats;
}

/** Render frames in device-sized calls, returning the energy of each channel after the first latency block. */
static void render_energy(abyssal_engine_audio_stream* stream, uint32_t frames, double* left, double* right, int* failures)
{
	int16_t out[2u * RENDER_FRAMES];
	uint32_t done = 0;
	*left = 0.0;
	*right = 0.0;
	while(done < frames)
	{
		CHECK(RETURN_SUCCESS == abyssal_engine_audio_render(stream, out, RENDER_FRAMES), "render");
		if(done >= 1024u)
			for(uint32_t i = 0; i < RENDER_FRAMES; i++)
			{
				*left += (double)out[2u * i] * (double)out[2u * i];
				*right += (double)out[2u * i + 1u] * (double)out[2u * i + 1u];
			}
		done += RENDER_FRAMES;
	}
}

static void pose_at(abyssal_engine_audio_pose* pose, float x, float y, float z)
{
	abyssal_engine_audio_pose_init(pose);
	pose->position[0] = x;
	pose->position[1] = y;
	pose->position[2] = z;
}

/** Library absent: honest fallback. Returns 1 when the library is present. */
static int test_availability(int* failures)
{
	world w;
	abyssal_engine_audio_capabilities caps;
	if(!world_open(&w, failures))
		return 0;
	CHECK(RETURN_SUCCESS == abyssal_engine_audio_set_quality(w.engine, ABYSSAL_AUDIO_QUALITY_MEDIUM), "MEDIUM accepted");
	memset(&caps, 0, sizeof(caps));
	CHECK(RETURN_SUCCESS == abyssal_engine_audio_get_capabilities(w.engine, &caps, (uint32_t)sizeof(caps)), "caps");
	const int present = 0u != (caps.features_available & ABYSSAL_AUDIO_FEATURE_HRTF);
	const abyssal_engine_audio_settings eff = effective_of(w.engine, failures);
	if(present)
	{
		printf("  library loaded: Steam Audio %u.%u.%u\n", caps.steam_audio_version >> 16, (caps.steam_audio_version >> 8) & 0xFFu,
		       caps.steam_audio_version & 0xFFu);
		CHECK(4u == (caps.steam_audio_version >> 16) && 8u == ((caps.steam_audio_version >> 8) & 0xFFu), "version 4.8.x");
		CHECK(0u == (caps.reasons & (ABYSSAL_AUDIO_REASON_LIBRARY_MISSING | ABYSSAL_AUDIO_REASON_SPATIAL_MEMORY_OVERFLOW)),
		      "no missing / overflow reason");
		CHECK(eff.features == (ABYSSAL_AUDIO_FEATURE_SPATIAL | ABYSSAL_AUDIO_FEATURE_HRTF), "MEDIUM effective = SPATIAL + HRTF");
	}
	else
	{
		const abyssal_engine_audio_settings low = preset(w.engine, ABYSSAL_AUDIO_QUALITY_LOW, failures);
		printf("  library not found (reasons 0x%x)\n", caps.reasons);
		CHECK(0u != (caps.reasons & ABYSSAL_AUDIO_REASON_LIBRARY_MISSING), "LIBRARY_MISSING");
		CHECK(0 == memcmp(&eff, &low, sizeof(eff)), "effective exactly LOW");
	}
	world_close(&w, failures);
	return present;
}

/* Stub SDK entry points (no user pointer in the SDK signatures: no state, the observable is the engine's) */
static IPLerror IPLCALL stub_context_create(IPLContextSettings* settings, IPLContext* context)
{
	static const char dummy_context = 0; // immutable: a non-NULL handle that is never dereferenced
	(void)settings;
	*context = (IPLContext)(uintptr_t)&dummy_context;
	return IPL_STATUS_SUCCESS;
}

static void IPLCALL stub_context_release(IPLContext* context)
{
	*context = NULL;
}

static void IPLCALL stub_hrtf_release(IPLHRTF* hrtf)
{
	*hrtf = NULL;
}

static IPLerror IPLCALL stub_hrtf_create_ok(IPLContext context, IPLAudioSettings* audio, IPLHRTFSettings* settings,
                                            IPLHRTF* hrtf)
{
	static const char dummy_hrtf = 0; // immutable, never dereferenced
	(void)context;
	(void)audio;
	(void)settings;
	*hrtf = (IPLHRTF)(uintptr_t)&dummy_hrtf;
	return IPL_STATUS_SUCCESS;
}

static IPLerror IPLCALL stub_effect_create_ok(IPLContext context, IPLAudioSettings* audio, IPLBinauralEffectSettings* settings,
                                              IPLBinauralEffect* effect)
{
	static const char dummy_effect = 0; // immutable, never dereferenced (no render in these cases)
	(void)context;
	(void)audio;
	(void)settings;
	*effect = (IPLBinauralEffect)(uintptr_t)&dummy_effect;
	return IPL_STATUS_SUCCESS;
}

static void IPLCALL stub_effect_release(IPLBinauralEffect* effect)
{
	*effect = NULL;
}

static IPLerror IPLCALL stub_hrtf_create_fail(IPLContext context, IPLAudioSettings* audio, IPLHRTFSettings* settings,
                                              IPLHRTF* hrtf)
{
	(void)context;
	(void)audio;
	(void)settings;
	*hrtf = NULL;
	return IPL_STATUS_FAILURE;
}

/** Fails like stub_hrtf_create_fail while an SDK callback stays inside the allocator gate (left by the test). */
static IPLerror IPLCALL stub_hrtf_create_fail_in_flight(IPLContext context, IPLAudioSettings* audio,
                                                        IPLHRTFSettings* settings, IPLHRTF* hrtf)
{
	steam_arena* arena = steam_alloc_published();
	if(NULL == arena || !steam_alloc_admit(arena))
		return IPL_STATUS_SUCCESS; // the caller's CHECKs then fail: the gate must be open during the creates
	return stub_hrtf_create_fail(context, audio, settings, hrtf);
}

/** Library "loaded" with stub entry points: the probe is not run, nothing is loaded. */
static void stub_library(audio_steam_state* steam, int in_flight)
{
	steam->probed = 1u;
	steam->library_ok = 1u;
	steam->owner.context_create = (audio_spatial_fn)stub_context_create;
	steam->owner.context_release = (audio_spatial_fn)stub_context_release;
	steam->owner.hrtf_create = in_flight ? (audio_spatial_fn)stub_hrtf_create_fail_in_flight
	                                     : (audio_spatial_fn)stub_hrtf_create_fail;
	steam->owner.hrtf_release = (audio_spatial_fn)stub_hrtf_release;
}

/** A failed SDK create with the library loaded: SPATIAL_INIT_FAILED, unwound when drained, pinned otherwise. */
static void test_create_failure(int* failures)
{
	printf("SDK create failure with the library loaded (stub entry points, no SDK needed)\n");
	for(int in_flight = 0; in_flight <= 1; in_flight++)
	{
		world w;
		abyssal_engine_audio_stream* stream = NULL;
		abyssal_engine_audio_capabilities caps;
		printf("  %s\n", in_flight ? "undrained: a callback stays inside the allocator gate" : "drained");
		if(!world_open(&w, failures))
			return;
		audio_steam_state* steam = &(w.engine->steam);
		stub_library(steam, in_flight);
		w.engine->tuning.audio_steam_drain_polls = 16u;
		CHECK(RETURN_SUCCESS == abyssal_engine_audio_set_quality(w.engine, ABYSSAL_AUDIO_QUALITY_MEDIUM), "MEDIUM");
		const uint64_t audio_before = stats_of(w.engine, failures).category[ABYSSAL_MEMORY_AUDIO].current;
		CHECK(RETURN_SUCCESS == abyssal_engine_audio_open(w.engine, NULL, &stream), "open completes without a context");
		CHECK(ABYSSAL_AUDIO_REASON_SPATIAL_INIT_FAILED == steam->open_reason, "open reason SPATIAL_INIT_FAILED");
		memset(&caps, 0, sizeof(caps));
		CHECK(RETURN_SUCCESS == abyssal_engine_audio_get_capabilities(w.engine, &caps, (uint32_t)sizeof(caps)), "caps");
		CHECK(0u == (caps.reasons & ABYSSAL_AUDIO_REASON_LIBRARY_MISSING), "never LIBRARY_MISSING (library loaded)");
		CHECK(0u == (effective_of(w.engine, failures).features & ABYSSAL_AUDIO_FEATURE_HRTF), "no HRTF effective");
		if(!in_flight)
		{
			CHECK(0u != (caps.reasons & ABYSSAL_AUDIO_REASON_SPATIAL_INIT_FAILED), "caps reason SPATIAL_INIT_FAILED");
			CHECK(NULL == steam->arena && NULL == steam->context && 0u == steam->pinned, "unwound: released, retired");
			CHECK(!steam_alloc_claimed(), "process slot released");
		}
		else
		{
			steam_arena* arena = steam->arena;
			CHECK(1u == steam->pinned && NULL != arena && NULL != steam->context, "pinned: nothing released or freed");
			CHECK(steam_alloc_claimed() && arena == steam_alloc_published(), "slot and descriptor kept");
			CHECK(0u != (caps.reasons & ABYSSAL_AUDIO_REASON_SPATIAL_CONTEXT_BUSY), "caps: pinned generation = BUSY");
			if(NULL != arena)
				steam_alloc_leave(arena); // the callback leaves: the close can drain
		}
		CHECK(RETURN_SUCCESS == abyssal_engine_audio_close(w.engine), "close");
		CHECK(NULL == steam->arena && NULL == steam->context && 0u == steam->pinned, "closed: released, retired, unpinned");
		CHECK(!steam_alloc_claimed() && NULL == steam_alloc_published(), "closed: slot free, descriptor unpublished");
		CHECK(audio_before == stats_of(w.engine, failures).category[ABYSSAL_MEMORY_AUDIO].current,
		      "AUDIO back to its pre-open value");
		memset(&(steam->owner), 0, sizeof(steam->owner));
		steam->library_ok = 0u;
		world_close(&w, failures);
	}
}

/** A world whose stub SDK creates all succeed: a full spatial generation (never rendered), no SDK needed. */
static int stub_world_open(world* w, int* failures)
{
	if(!world_open(w, failures))
		return 0;
	audio_steam_state* steam = &(w->engine->steam);
	steam->probed = 1u;
	steam->library_ok = 1u;
	steam->owner.context_create = (audio_spatial_fn)stub_context_create;
	steam->owner.context_release = (audio_spatial_fn)stub_context_release;
	steam->owner.hrtf_create = (audio_spatial_fn)stub_hrtf_create_ok;
	steam->owner.hrtf_release = (audio_spatial_fn)stub_hrtf_release;
	steam->owner.binaural_effect_create = (audio_spatial_fn)stub_effect_create_ok;
	steam->owner.binaural_effect_release = (audio_spatial_fn)stub_effect_release;
	w->engine->tuning.audio_steam_drain_polls = 16u;
	CHECK(RETURN_SUCCESS == abyssal_engine_audio_set_quality(w->engine, ABYSSAL_AUDIO_QUALITY_MEDIUM), "MEDIUM");
	return 1;
}

/** Open the stub generation, then hold the allocator gate (an SDK callback that never leaves). */
static steam_arena* open_and_hold(world* w, int* failures)
{
	abyssal_engine_audio_stream* stream = NULL;
	audio_steam_state* steam = &(w->engine->steam);
	CHECK(RETURN_SUCCESS == abyssal_engine_audio_open(w->engine, NULL, &stream), "open");
	CHECK(0u == steam->open_reason && NULL != steam->context && NULL != steam->arena, "stub generation open");
	steam_arena* arena = steam->arena;
	CHECK(NULL != arena && steam_alloc_admit(arena), "a callback enters the allocator gate and stays");
	return arena;
}

/** A close that cannot drain keeps the generation reachable; a later close drains and releases everything. */
static void test_close_undrained(int* failures)
{
	printf("close that cannot drain (stub entry points, no SDK needed)\n");
	for(int reopen = 0; reopen <= 1; reopen++)
	{
		world w;
		abyssal_engine_audio_stream* stream = NULL;
		abyssal_engine_audio_capabilities caps;
		printf("  %s\n", reopen ? "audio reopened while pinned" : "audio left closed while pinned");
		if(!stub_world_open(&w, failures))
			return;
		audio_steam_state* steam = &(w.engine->steam);
		const uint64_t audio_before = stats_of(w.engine, failures).category[ABYSSAL_MEMORY_AUDIO].current;
		steam_arena* arena = open_and_hold(&w, failures);
		// (a) the close cannot drain: nothing retired, the generation and its mixer block stay reachable
		CHECK(AUDIO_PLAYING_EXCEPTION == abyssal_engine_audio_close(w.engine), "(a) undrained close: AUDIO_PLAYING_EXCEPTION");
		CHECK(NULL == w.engine->audio, "(a) the mixer is closed");
		CHECK(1u == steam->pinned && arena == steam->arena && NULL != steam->context, "(a) not retired: pinned");
		CHECK(steam_alloc_claimed() && arena == steam_alloc_published(), "(a) slot and descriptor kept");
		CHECK(NULL != w.engine->audio_pinned, "(a) the mixer block stays reachable");
		CHECK(stats_of(w.engine, failures).category[ABYSSAL_MEMORY_AUDIO].current > audio_before, "(a) still counted");
		CHECK(AUDIO_PLAYING_EXCEPTION == abyssal_engine_audio_close(w.engine), "(a) retry while still held: refused");
		CHECK(1u == steam->pinned && NULL != w.engine->audio_pinned, "(a) the retry keeps it reachable");
		if(reopen)
		{
			CHECK(RETURN_SUCCESS == abyssal_engine_audio_open(w.engine, NULL, &stream), "reopen while pinned (mixer)");
			memset(&caps, 0, sizeof(caps));
			CHECK(RETURN_SUCCESS == abyssal_engine_audio_get_capabilities(w.engine, &caps, (uint32_t)sizeof(caps)), "caps");
			CHECK(0u != (caps.reasons & ABYSSAL_AUDIO_REASON_SPATIAL_CONTEXT_BUSY), "reopen while pinned: SPATIAL_CONTEXT_BUSY");
			CHECK(arena == steam->arena && NULL != w.engine->audio_pinned, "reopen keeps the pinned generation");
		}
		// (b) the callback leaves: the SECOND close drains, unpins, frees the block, succeeds
		steam_alloc_leave(arena);
		CHECK(RETURN_SUCCESS == abyssal_engine_audio_close(w.engine), "(b) second close drains");
		CHECK(NULL == w.engine->audio && NULL == w.engine->audio_pinned, "(b) mixer block freed");
		CHECK(NULL == steam->arena && NULL == steam->context && 0u == steam->pinned, "(b) released, retired, unpinned");
		CHECK(!steam_alloc_claimed() && NULL == steam_alloc_published(), "(b) slot free, descriptor unpublished");
		CHECK(audio_before == stats_of(w.engine, failures).category[ABYSSAL_MEMORY_AUDIO].current, "(b) AUDIO back");
		// (c) a following open claims the slot again
		CHECK(RETURN_SUCCESS == abyssal_engine_audio_open(w.engine, NULL, &stream), "(c) open after the drain");
		CHECK(0u == steam->open_reason && NULL != steam->context && steam_alloc_claimed(), "(c) slot claimed, context open");
		memset(&caps, 0, sizeof(caps));
		CHECK(RETURN_SUCCESS == abyssal_engine_audio_get_capabilities(w.engine, &caps, (uint32_t)sizeof(caps)), "(c) caps");
		CHECK(0u == (caps.reasons & ABYSSAL_AUDIO_REASON_SPATIAL_CONTEXT_BUSY), "(c) not SPATIAL_CONTEXT_BUSY");
		CHECK(RETURN_SUCCESS == abyssal_engine_audio_close(w.engine), "(c) close");
		CHECK(!steam_alloc_claimed() && audio_before == stats_of(w.engine, failures).category[ABYSSAL_MEMORY_AUDIO].current,
		      "(c) closed: slot free, AUDIO back");
		world_close(&w, failures);
	}
}

/** (d) Engine destroy after a close that could not drain: drains (all released) or abandons (documented). */
static void test_destroy_undrained(int* failures)
{
	printf("destroy after a close that cannot drain (stub entry points, no SDK needed)\n");
	{
		world w;
		printf("  the callback left before destroy\n");
		if(!stub_world_open(&w, failures))
			return;
		steam_arena* arena = open_and_hold(&w, failures);
		CHECK(AUDIO_PLAYING_EXCEPTION == abyssal_engine_audio_close(w.engine), "undrained close");
		steam_alloc_leave(arena);
		world_close(&w, failures); // checks that no host block is left: arena and mixer block freed by destroy
		CHECK(!steam_alloc_claimed() && NULL == steam_alloc_published(), "destroy drained: slot free, descriptor unpublished");
	}
	{
		world w;
		world other;
		abyssal_engine_audio_stream* stream = NULL;
		printf("  the callback never leaves: the generation is abandoned\n");
		if(!stub_world_open(&w, failures))
			return;
		steam_arena* arena = open_and_hold(&w, failures);
		void* mixer_block = (void*)w.engine->audio; // the engine_audio state starts its AUDIO block
		CHECK(AUDIO_PLAYING_EXCEPTION == abyssal_engine_audio_close(w.engine), "undrained close");
		(void)abyssal_engine_release_asset(w.engine, w.tone);
		abyssal_engine_destroy(w.engine);
		CHECK(1u == w.lg->logs.abandoned_warnings, "one abandoned WARNING");
		CHECK(steam_alloc_claimed() && arena == steam_alloc_published(), "abandoned: slot busy, descriptor kept");
		CHECK(2 == w.allocator.live_blocks, "abandoned: only the arena and the mixer block are kept");
		// A later engine of this process: SPATIAL_CONTEXT_BUSY (honest, documented), its mixer works
		if(stub_world_open(&other, failures))
		{
			CHECK(RETURN_SUCCESS == abyssal_engine_audio_open(other.engine, NULL, &stream), "later engine: open (mixer)");
			abyssal_engine_audio_capabilities caps;
			memset(&caps, 0, sizeof(caps));
			CHECK(RETURN_SUCCESS == abyssal_engine_audio_get_capabilities(other.engine, &caps, (uint32_t)sizeof(caps)), "caps");
			CHECK(0u != (caps.reasons & ABYSSAL_AUDIO_REASON_SPATIAL_CONTEXT_BUSY), "later engine: SPATIAL_CONTEXT_BUSY");
			CHECK(NULL == other.engine->steam.arena, "later engine: no generation of its own");
			CHECK(RETURN_SUCCESS == abyssal_engine_audio_close(other.engine), "later engine: close");
			world_close(&other, failures);
		}
		// Test cleanup only (the process would keep them): the callback leaves, slot released, blocks freed
		steam_alloc_leave(arena);
		void* arena_block = arena->block;
		const size_t arena_size = arena->block_size;
		steam_alloc_retire(arena);
		CHECK(w.allocator.live_bytes > arena_size, "kept bytes cover the arena");
		test_release(&(w.allocator), mixer_block, w.allocator.live_bytes - arena_size, 64u);
		test_release(&(w.allocator), arena_block, arena_size, STEAM_ALLOC_BLOCK_ALIGNMENT);
		CHECK(0 == w.allocator.live_blocks && 0u == w.allocator.live_bytes && !steam_alloc_claimed(), "cleanup complete");
		free(w.lg);
	}
}

static void test_binaural(int* failures)
{
	world w;
	abyssal_engine_audio_stream* stream = NULL;
	abyssal_engine_play_desc play;
	abyssal_engine_audio_pose emitter;
	abyssal_engine_voice voice = {0};
	double left = 0.0;
	double right = 0.0;
	printf("binaural render (measured arena, 16 effects)\n");
	if(!world_open(&w, failures))
		return;
	CHECK(RETURN_SUCCESS == abyssal_engine_audio_set_quality(w.engine, ABYSSAL_AUDIO_QUALITY_MEDIUM), "MEDIUM before open");
	const uint64_t audio_before = stats_of(w.engine, failures).category[ABYSSAL_MEMORY_AUDIO].current;
	CHECK(RETURN_SUCCESS == abyssal_engine_audio_open(w.engine, NULL, &stream), "open");
	abyssal_engine_memory_stats stats = stats_of(w.engine, failures);
	CHECK(stats.category[ABYSSAL_MEMORY_AUDIO].current >= audio_before + (18u << 20), "the arena is AUDIO, admitted");
	CHECK(0u == stats.spatial_overflow_allocations && 0u == stats.spatial_overflow_current_bytes,
	      "no spill at the measured size");
	CHECK(0u != (effective_of(w.engine, failures).features & ABYSSAL_AUDIO_FEATURE_HRTF), "HRTF effective while open");

	abyssal_engine_play_desc_init(&play);
	play.loop = 1u;
	pose_at(&emitter, 3.0f, 0.0f, 0.0f);
	CHECK(RETURN_SUCCESS == abyssal_engine_play_spatial(w.engine, w.tone, &play, &emitter, &voice), "play_spatial right");
	render_energy(stream, 9600u, &left, &right, failures);
	printf("  energy left %.3g right %.3g\n", left, right);
	CHECK(right > 2.0 * left, "source on the right: right ear louder");
	CHECK(left > 0.0, "binaural: the far ear is not silent (not a pan)");
	CHECK(RETURN_SUCCESS == abyssal_engine_audio_stop(w.engine, voice), "stop");
	render_energy(stream, 1440u, &left, &right, failures);

	CHECK(RETURN_SUCCESS == abyssal_engine_audio_close(w.engine), "close");
	stats = stats_of(w.engine, failures);
	CHECK(audio_before == stats.category[ABYSSAL_MEMORY_AUDIO].current, "AUDIO back to its pre-open value");
	CHECK(0u == stats.spatial_overflow_current_bytes, "no live spill");
	world_close(&w, failures);
}

static void test_forced_exhaustion(int* failures)
{
	world w;
	abyssal_engine_audio_stream* stream = NULL;
	abyssal_engine_play_desc play;
	abyssal_engine_audio_pose emitter;
	abyssal_engine_voice voice = {0};
	abyssal_engine_audio_capabilities caps;
	double left = 0.0;
	double right = 0.0;
	uint32_t level = 0;
	printf("forced exhaustion (4 KiB arena): spill, sticky LOW, no NULL to the SDK\n");
	if(!world_open(&w, failures))
		return;
	const uint32_t measured = w.engine->tuning.audio_steam_arena_bytes_16;
	w.engine->tuning.audio_steam_arena_bytes_16 = 4096u;
	CHECK(RETURN_SUCCESS == abyssal_engine_audio_set_quality(w.engine, ABYSSAL_AUDIO_QUALITY_MEDIUM), "MEDIUM before open");
	const uint64_t audio_before = stats_of(w.engine, failures).category[ABYSSAL_MEMORY_AUDIO].current;
	// CONTROLLED: the arena (4 KiB) and the mixer block are admitted; the spill is never vetoed mid-SDK but is sampled
	CHECK(RETURN_SUCCESS == abyssal_engine_set_memory_budget(w.engine, ABYSSAL_MEMORY_AUDIO, audio_before + (2u << 20)),
	      "AUDIO budget: pre-open + 2 MiB");
	CHECK(RETURN_SUCCESS == abyssal_engine_audio_open(w.engine, NULL, &stream), "open completes (SDK creates spilled)");
	abyssal_engine_memory_stats stats = stats_of(w.engine, failures);
	printf("  spill: %llu allocations, %llu live bytes, peak %llu\n", (unsigned long long)stats.spatial_overflow_allocations,
	       (unsigned long long)stats.spatial_overflow_current_bytes, (unsigned long long)stats.spatial_overflow_peak_bytes);
	CHECK(stats.spatial_overflow_allocations > 0u && stats.spatial_overflow_current_bytes > 0u, "spill > 0");
	CHECK(stats.spatial_overflow_peak_bytes >= stats.spatial_overflow_current_bytes, "peak covers current");
	CHECK(stats.category[ABYSSAL_MEMORY_AUDIO].current >= audio_before + stats.spatial_overflow_current_bytes,
	      "spill charged to AUDIO once");
	CHECK(0u != (stats.over_budget_mask & (1u << ABYSSAL_MEMORY_AUDIO)), "sampled spill puts AUDIO over its budget (mask)");
	CHECK(0u == stats.last_overrun_infra, "spill is not infrastructure (last_overrun_infra NONE)");

	// A second engine meanwhile: the process slot is busy; it never inherits the first one's overflow reason
	{
		world other;
		abyssal_engine_audio_stream* other_stream = NULL;
		abyssal_engine_audio_capabilities other_caps;
		if(world_open(&other, failures))
		{
			CHECK(RETURN_SUCCESS == abyssal_engine_audio_set_quality(other.engine, ABYSSAL_AUDIO_QUALITY_MEDIUM), "other MEDIUM");
			CHECK(RETURN_SUCCESS == abyssal_engine_audio_open(other.engine, NULL, &other_stream), "other open (no context)");
			memset(&other_caps, 0, sizeof(other_caps));
			CHECK(RETURN_SUCCESS == abyssal_engine_audio_get_capabilities(other.engine, &other_caps, (uint32_t)sizeof(other_caps)),
			      "other caps");
			CHECK(0u != (other_caps.reasons & ABYSSAL_AUDIO_REASON_SPATIAL_CONTEXT_BUSY), "other: SPATIAL_CONTEXT_BUSY");
			CHECK(0u == (other_caps.reasons & ABYSSAL_AUDIO_REASON_SPATIAL_MEMORY_OVERFLOW), "other: no inherited overflow");
			CHECK(0u == (effective_of(other.engine, failures).features & ABYSSAL_AUDIO_FEATURE_HRTF), "other: no HRTF");
			CHECK(0u == stats_of(other.engine, failures).spatial_overflow_allocations, "other: no spill charged");
			CHECK(RETURN_SUCCESS == abyssal_engine_audio_close(other.engine), "other close");
			world_close(&other, failures);
		}
	}

	// Sticky degrade: exactly the LOW bundle, owner reason, one log line
	const abyssal_engine_audio_settings low = preset(w.engine, ABYSSAL_AUDIO_QUALITY_LOW, failures);
	abyssal_engine_audio_settings eff = effective_of(w.engine, failures);
	CHECK(0 == memcmp(&eff, &low, sizeof(eff)), "latched: effective exactly LOW");
	CHECK(RETURN_SUCCESS == abyssal_engine_audio_get_quality(w.engine, &level) && ABYSSAL_AUDIO_QUALITY_LOW == level, "derived LOW");
	memset(&caps, 0, sizeof(caps));
	CHECK(RETURN_SUCCESS == abyssal_engine_audio_get_capabilities(w.engine, &caps, (uint32_t)sizeof(caps)), "caps");
	CHECK(0u != (caps.reasons & ABYSSAL_AUDIO_REASON_SPATIAL_MEMORY_OVERFLOW), "reason SPATIAL_MEMORY_OVERFLOW");
	CHECK(1u == w.lg->logs.overflow_warnings, "one overflow log line");
	CHECK(RETURN_SUCCESS == abyssal_engine_audio_set_quality(w.engine, ABYSSAL_AUDIO_QUALITY_ULTRA), "set_quality while latched");
	eff = effective_of(w.engine, failures);
	CHECK(0 == memcmp(&eff, &low, sizeof(eff)), "set_quality: still exactly LOW");
	abyssal_engine_audio_settings custom = preset(w.engine, ABYSSAL_AUDIO_QUALITY_MEDIUM, failures);
	custom.simulation_rate_hz = 7u;
	CHECK(RETURN_SUCCESS == abyssal_engine_audio_set_settings(w.engine, &custom), "set_settings while latched");
	eff = effective_of(w.engine, failures);
	CHECK(0 == memcmp(&eff, &low, sizeof(eff)), "set_settings: still exactly LOW");
	CHECK(1u == w.lg->logs.overflow_warnings, "still one overflow log line");

	// Render keeps running on the LOW path
	abyssal_engine_play_desc_init(&play);
	play.loop = 1u;
	pose_at(&emitter, 3.0f, 0.0f, 0.0f);
	CHECK(RETURN_SUCCESS == abyssal_engine_play_spatial(w.engine, w.tone, &play, &emitter, &voice), "play_spatial");
	render_energy(stream, 4800u, &left, &right, failures);
	CHECK(right > left && right > 0.0, "LOW render: right-panned (pan law, the far ear may be silent)");
	// Peak reset during live spill: no stale peak, seeded with the live charge
	CHECK(RETURN_SUCCESS == abyssal_engine_reset_memory_peaks(w.engine), "reset peaks");
	stats = stats_of(w.engine, failures);
	CHECK(stats.spatial_overflow_peak_bytes == stats.spatial_overflow_current_bytes, "peak reset to the live spill");

	CHECK(RETURN_SUCCESS == abyssal_engine_audio_close(w.engine), "close");
	stats = stats_of(w.engine, failures);
	CHECK(0u == stats.spatial_overflow_current_bytes, "every spill block freed");
	CHECK(stats.spatial_overflow_frees == stats.spatial_overflow_allocations, "no unmatched spill free");
	CHECK(audio_before == stats.category[ABYSSAL_MEMORY_AUDIO].current, "AUDIO back to its pre-open value");
	CHECK(0u == (stats.over_budget_mask & (1u << ABYSSAL_MEMORY_AUDIO)), "AUDIO back under its budget after close");
	CHECK(RETURN_SUCCESS == abyssal_engine_set_memory_budget(w.engine, ABYSSAL_MEMORY_AUDIO, 0u), "AUDIO budget unlimited");

	// A new generation at the measured size: HRTF again, latch cleared
	w.engine->tuning.audio_steam_arena_bytes_16 = measured;
	CHECK(RETURN_SUCCESS == abyssal_engine_audio_set_quality(w.engine, ABYSSAL_AUDIO_QUALITY_MEDIUM), "MEDIUM");
	CHECK(RETURN_SUCCESS == abyssal_engine_audio_open(w.engine, NULL, &stream), "reopen");
	CHECK(0u != (effective_of(w.engine, failures).features & ABYSSAL_AUDIO_FEATURE_HRTF), "HRTF back after reopen");
	CHECK(RETURN_SUCCESS == abyssal_engine_audio_close(w.engine), "close again");
	world_close(&w, failures);
}

int main(void)
{
	int failures = 0;
	printf("071 Steam Audio backend (run-time library)\n");
	test_create_failure(&failures);
	test_close_undrained(&failures);
	test_destroy_undrained(&failures);
	const int present = test_availability(&failures);
	if(!present)
	{
		const char* required = getenv("ABYSSAL_TEST_STEAM_AUDIO_REQUIRED");
		if(NULL != required && 0 == strcmp(required, "1"))
		{
			fprintf(stderr, "  FAIL the Steam Audio library is required (ABYSSAL_TEST_STEAM_AUDIO_REQUIRED=1) but was not found\n");
			return 1;
		}
		printf("%s (library absent: real-SDK cases skipped)\n", failures ? "FAILED" : "SKIPPED");
		return failures ? 1 : SKIP_CODE;
	}
	test_binaural(&failures);
	test_forced_exhaustion(&failures);
	printf("%s (%d failure%s)\n", failures ? "FAILED" : "All 071 Steam Audio tests passed", failures, 1 == failures ? "" : "s");
	return failures ? 1 : 0;
}
