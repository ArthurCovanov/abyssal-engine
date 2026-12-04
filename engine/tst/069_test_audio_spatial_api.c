/**
 * @file    069_test_audio_spatial_api.c
 * @brief   Mission 0011 stage 1: public LOW spatial API on the fake renderer.
 *
 * @details play_spatial / set_listener / set_voice_pose / set_pan clearing
 *          spatial; pose validation; right-side louder than left through the
 *          public stream. Additive API only — does not touch quality settings.
 *
 * @note    Abyssal Engine
 */

#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "api/engine.h"
#include "core/engine_core.h"
#include "fixture/fake_renderer.h"
#include "fixture/frame_test_support.h"
#include "fixture/raw_audio_codec.h"

#define CHECK(cond, msg) do { if(!(cond)) { fprintf(stderr, "  FAIL %s (%s:%d)\n", msg, __FILE__, __LINE__); (*failures)++; } } while(0)

#define FILE_CAPACITY 256u

typedef struct counting_allocator
{
	size_t live_bytes;
	long live_blocks;
} counting_allocator;

typedef struct mem_file
{
	const char* path;
	unsigned char bytes[FILE_CAPACITY];
	size_t size;
} mem_file;

typedef struct mem_source
{
	mem_file files[4];
	uint32_t count;
	long outstanding;
} mem_source;

typedef struct world
{
	counting_allocator allocator;
	mem_source files;
	fake_gpu* gpu;
	abyssal_engine* engine;
	abyssal_engine_asset mono;
} world;

static void* test_allocate(void* user, size_t size, size_t alignment)
{
	counting_allocator* a = (counting_allocator*)user;
	void* p = NULL;
	uintptr_t raw = 0;
	uintptr_t aligned = 0;
	p = malloc(size + alignment + sizeof(void*));
	if(NULL == p)
		return NULL;
	a->live_bytes += size;
	a->live_blocks++;
	raw = (uintptr_t)p;
	aligned = (raw + sizeof(void*) + alignment - 1u) & ~(uintptr_t)(alignment - 1u);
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

static void mem_add_raw(mem_source* s, const char* path, uint32_t channels, uint32_t rate, const int16_t* samples,
                        uint32_t frames)
{
	mem_file* f = &(s->files[s->count++]);
	f->path = path;
	f->size = raw_audio_file(f->bytes, FILE_CAPACITY, channels, rate, samples, frames);
}

static abyssal_engine_status mem_read(void* user, const char* path, void** data, size_t* size)
{
	mem_source* s = (mem_source*)user;
	uint32_t i = 0;
	for(i = 0; i < s->count; i++)
	{
		if(0 == strcmp(s->files[i].path, path))
		{
			unsigned char* copy = (unsigned char*)malloc(s->files[i].size);
			if(NULL == copy)
				return MEMORY_ALLOCATION_EXCEPTION;
			memcpy(copy, s->files[i].bytes, s->files[i].size);
			*data = copy;
			*size = s->files[i].size;
			s->outstanding++;
			return RETURN_SUCCESS;
		}
	}
	return FILE_NOT_FOUND_EXCEPTION;
}

static void mem_release(void* user, void* data, size_t size)
{
	mem_source* s = (mem_source*)user;
	(void)size;
	if(NULL == data)
		return;
	s->outstanding--;
	free(data);
}

static void world_open(world* w, int* failures)
{
	abyssal_engine_host host;
	abyssal_engine_config config;
	const int16_t mono[8] = {8000, 8000, 8000, 8000, 8000, 8000, 8000, 8000};
	memset(w, 0, sizeof(*w));
	mem_add_raw(&(w->files), "mono.raw", 1u, 48000u, mono, 8u);
	w->gpu = frame_test_gpu_new();
	frame_test_host(&host, w->gpu);
	host.log = fake_gpu_log;
	abyssal_engine_config_init(&config);
	config.memory.policy = ABYSSAL_MEMORY_POLICY_CONTROLLED;
	config.allocator.user = &(w->allocator);
	config.allocator.allocate = test_allocate;
	config.allocator.release = test_release;
	config.assets.source.user = &(w->files);
	config.assets.source.read = mem_read;
	config.assets.source.release = mem_release;
	CHECK(RETURN_SUCCESS == abyssal_engine_create(&host, &config, &(w->engine)) && NULL != w->engine, "create");
	CHECK(RETURN_SUCCESS == abyssal_engine_load_asset(w->engine, ABYSSAL_ASSET_AUDIO, "mono.raw", &(w->mono)), "load mono");
	// Mission 0011: pose processing needs SPATIAL in the effective settings (OFF, the default, ignores poses)
	CHECK(RETURN_SUCCESS == abyssal_engine_audio_set_quality(w->engine, ABYSSAL_AUDIO_QUALITY_LOW), "quality LOW");
}

static void world_close(world* w, int* failures)
{
	if(0u != w->mono.id)
		(void)abyssal_engine_release_asset(w->engine, w->mono);
	abyssal_engine_destroy(w->engine);
	CHECK(0 == w->allocator.live_blocks, "host allocator balance");
	CHECK(0 == w->files.outstanding, "files released");
	free(w->gpu);
}

static void pose_at(abyssal_engine_audio_pose* pose, float x, float y, float z)
{
	abyssal_engine_audio_pose_init(pose);
	pose->position[0] = x;
	pose->position[1] = y;
	pose->position[2] = z;
}

static void test_play_spatial_right(int* failures)
{
	world w;
	abyssal_engine_audio_stream* stream = NULL;
	abyssal_engine_audio_desc desc;
	abyssal_engine_play_desc play;
	abyssal_engine_audio_pose emitter;
	abyssal_engine_voice voice = {0};
	int16_t out[16];
	printf("play_spatial right louder\n");
	world_open(&w, failures);
	memset(&desc, 0, sizeof(desc));
	CHECK(RETURN_SUCCESS == abyssal_engine_audio_open(w.engine, &desc, &stream) && NULL != stream, "open");
	abyssal_engine_play_desc_init(&play);
	play.volume = 1.0f;
	play.pan = 0.5f; /* ignored while spatial */
	pose_at(&emitter, 5.0f, 0.0f, 0.0f);
	CHECK(RETURN_SUCCESS == abyssal_engine_play_spatial(w.engine, w.mono, &play, &emitter, &voice), "play_spatial");
	CHECK(0u != voice.id, "voice id");
	CHECK(RETURN_SUCCESS == abyssal_engine_audio_render(stream, out, 4u), "render");
	CHECK(out[1] > 0, "right channel audible for +X emitter");
	CHECK(out[1] > out[0], "right > left for +X emitter");
	CHECK(RETURN_SUCCESS == abyssal_engine_audio_close(w.engine), "close");
	world_close(&w, failures);
}

static void test_listener_and_set_pose(int* failures)
{
	world w;
	abyssal_engine_audio_stream* stream = NULL;
	abyssal_engine_audio_desc desc;
	abyssal_engine_play_desc play;
	abyssal_engine_audio_pose emitter;
	abyssal_engine_audio_pose listener;
	abyssal_engine_voice voice = {0};
	int16_t out_b[16];
	printf("set_listener / set_voice_pose\n");
	world_open(&w, failures);
	memset(&desc, 0, sizeof(desc));
	CHECK(RETURN_SUCCESS == abyssal_engine_audio_open(w.engine, &desc, &stream), "open");
	abyssal_engine_play_desc_init(&play);
	pose_at(&emitter, 0.0f, 0.0f, -2.0f);
	CHECK(RETURN_SUCCESS == abyssal_engine_play_spatial(w.engine, w.mono, &play, &emitter, &voice), "play");
	pose_at(&emitter, -8.0f, 0.0f, 0.0f);
	CHECK(RETURN_SUCCESS == abyssal_engine_audio_set_voice_pose(w.engine, voice, &emitter), "set_voice_pose left");
	CHECK(RETURN_SUCCESS == abyssal_engine_audio_render(stream, out_b, 2u), "render left");
	CHECK(out_b[0] > out_b[1], "left louder after pose");
	abyssal_engine_audio_pose_init(&listener);
	listener.position[0] = -20.0f;
	CHECK(RETURN_SUCCESS == abyssal_engine_audio_set_listener(w.engine, &listener), "set_listener");
	CHECK(RETURN_SUCCESS == abyssal_engine_audio_close(w.engine), "close");
	world_close(&w, failures);
}

static void test_set_pan_clears_spatial(int* failures)
{
	world w;
	abyssal_engine_audio_stream* stream = NULL;
	abyssal_engine_audio_desc desc;
	abyssal_engine_play_desc play;
	abyssal_engine_audio_pose emitter;
	abyssal_engine_voice voice = {0};
	int16_t out[16];
	printf("set_pan clears spatial\n");
	world_open(&w, failures);
	memset(&desc, 0, sizeof(desc));
	CHECK(RETURN_SUCCESS == abyssal_engine_audio_open(w.engine, &desc, &stream), "open");
	abyssal_engine_play_desc_init(&play);
	pose_at(&emitter, 10.0f, 0.0f, 0.0f);
	CHECK(RETURN_SUCCESS == abyssal_engine_play_spatial(w.engine, w.mono, &play, &emitter, &voice), "play_spatial");
	CHECK(RETURN_SUCCESS == abyssal_engine_audio_set_pan(w.engine, voice, -1.0f), "set_pan hard left");
	CHECK(RETURN_SUCCESS == abyssal_engine_audio_render(stream, out, 2u), "render");
	CHECK(out[0] > 0 && 0 == out[1], "hard left after clear spatial");
	CHECK(RETURN_SUCCESS == abyssal_engine_audio_close(w.engine), "close");
	world_close(&w, failures);
}

static void test_pose_rejects(int* failures)
{
	world w;
	abyssal_engine_audio_stream* stream = NULL;
	abyssal_engine_audio_desc desc;
	abyssal_engine_play_desc play;
	abyssal_engine_audio_pose bad;
	abyssal_engine_voice voice = {0};
	printf("invalid pose rejected\n");
	world_open(&w, failures);
	memset(&desc, 0, sizeof(desc));
	CHECK(RETURN_SUCCESS == abyssal_engine_audio_open(w.engine, &desc, &stream), "open");
	abyssal_engine_play_desc_init(&play);
	abyssal_engine_audio_pose_init(&bad);
	bad.forward[0] = 2.0f;
	CHECK(INVALID_PARAMETER_EXCEPTION == abyssal_engine_play_spatial(w.engine, w.mono, &play, &bad, &voice),
	      "bad play_spatial pose");
	CHECK(0u == voice.id, "voice stays 0");
	CHECK(NULL_POINTER_EXCEPTION == abyssal_engine_audio_set_listener(w.engine, NULL), "NULL listener refused");
	CHECK(RETURN_SUCCESS == abyssal_engine_audio_close(w.engine), "close");
	world_close(&w, failures);
}

/* ------------------------------------------------------------------ */
/* Mission 0011: quality API through the engine (no Steam Audio here)   */
/* ------------------------------------------------------------------ */

static abyssal_engine_audio_settings settings_sized(void)
{
	abyssal_engine_audio_settings s;
	memset(&s, 0, sizeof(s));
	s.size = (uint32_t)sizeof(s);
	return s;
}

static void get_both(abyssal_engine* engine, abyssal_engine_audio_settings* req, abyssal_engine_audio_settings* eff,
                     int* failures)
{
	*req = settings_sized();
	*eff = settings_sized();
	CHECK(RETURN_SUCCESS == abyssal_engine_audio_get_settings(engine, req, eff), "get_settings");
}

static void test_off_ignores_pose(int* failures)
{
	world w;
	abyssal_engine_audio_stream* stream = NULL;
	abyssal_engine_play_desc play;
	abyssal_engine_audio_pose emitter;
	abyssal_engine_voice spatial = {0};
	abyssal_engine_voice plain = {0};
	int16_t a[16];
	int16_t b[16];
	uint32_t level = 99u;
	printf("OFF: play_spatial renders like play (no pose processing), LOW switch republishes\n");
	world_open(&w, failures);
	CHECK(RETURN_SUCCESS == abyssal_engine_audio_set_quality(w.engine, ABYSSAL_AUDIO_QUALITY_OFF), "quality OFF");
	CHECK(RETURN_SUCCESS == abyssal_engine_audio_get_quality(w.engine, &level) && ABYSSAL_AUDIO_QUALITY_OFF == level,
	      "derived OFF");
	CHECK(RETURN_SUCCESS == abyssal_engine_audio_open(w.engine, NULL, &stream), "open");
	abyssal_engine_play_desc_init(&play);
	play.pan = 0.25f;
	pose_at(&emitter, 30.0f, 0.0f, 0.0f);
	CHECK(RETURN_SUCCESS == abyssal_engine_play_spatial(w.engine, w.mono, &play, &emitter, &spatial), "play_spatial");
	CHECK(RETURN_SUCCESS == abyssal_engine_audio_render(stream, a, 4u), "render spatial voice");
	CHECK(RETURN_SUCCESS == abyssal_engine_audio_stop(w.engine, spatial), "stop");
	CHECK(RETURN_SUCCESS == abyssal_engine_audio_render(stream, b, 1u), "ack");
	CHECK(RETURN_SUCCESS == abyssal_engine_audio_play(w.engine, w.mono, &play, &plain), "play");
	CHECK(RETURN_SUCCESS == abyssal_engine_audio_render(stream, b, 4u), "render plain voice");
	CHECK(0 == memcmp(a, b, sizeof(int16_t) * 8u), "OFF: spatial voice bit-identical to play with the same pan");
	CHECK(RETURN_SUCCESS == abyssal_engine_audio_stop(w.engine, plain), "stop plain");
	// The same spatial voice under LOW: distance 30 m attenuates, +X pans right
	CHECK(RETURN_SUCCESS == abyssal_engine_play_spatial(w.engine, w.mono, &play, &emitter, &spatial), "play_spatial again");
	CHECK(RETURN_SUCCESS == abyssal_engine_audio_set_quality(w.engine, ABYSSAL_AUDIO_QUALITY_LOW), "switch to LOW while open");
	CHECK(RETURN_SUCCESS == abyssal_engine_audio_render(stream, a, 4u), "render under LOW");
	CHECK(a[1] > a[0] && a[1] < b[1], "LOW applied at the next render (right-panned, attenuated)");
	CHECK(RETURN_SUCCESS == abyssal_engine_audio_close(w.engine), "close");
	world_close(&w, failures);
}

static void test_quality_api(int* failures)
{
	world w;
	abyssal_engine_audio_settings req;
	abyssal_engine_audio_settings eff;
	abyssal_engine_audio_settings before_req;
	abyssal_engine_audio_settings before_eff;
	abyssal_engine_audio_settings s;
	abyssal_engine_audio_capabilities caps;
	uint32_t level = 0;
	printf("quality API: presets, validation (nothing changed), derivation, reasons, sizes\n");
	world_open(&w, failures);

	// get_preset: negotiated output
	s = settings_sized();
	CHECK(RETURN_SUCCESS == abyssal_engine_audio_get_preset(w.engine, ABYSSAL_AUDIO_QUALITY_ULTRA, &s), "preset ULTRA");
	CHECK(ABYSSAL_AUDIO_REFLECTIONS_REALTIME == s.reflection_mode && (uint32_t)sizeof(s) == s.size, "ULTRA bundle");
	s = settings_sized();
	CHECK(INVALID_PARAMETER_EXCEPTION == abyssal_engine_audio_get_preset(w.engine, ABYSSAL_AUDIO_QUALITY_CUSTOM, &s),
	      "CUSTOM refused");
	memset(&s, 0x5A, sizeof(s));
	s.size = 6u;
	CHECK(INVALID_PARAMETER_EXCEPTION == abyssal_engine_audio_get_preset(w.engine, ABYSSAL_AUDIO_QUALITY_LOW, &s)
	          && 0x5A5A5A5Au == s.features,
	      "refused output size writes nothing");
	CHECK(NULL_POINTER_EXCEPTION == abyssal_engine_audio_get_preset(w.engine, 0u, NULL), "NULL out");
	CHECK(INVALID_PARAMETER_EXCEPTION == abyssal_engine_audio_set_quality(w.engine, ABYSSAL_AUDIO_QUALITY_CUSTOM),
	      "set_quality CUSTOM refused");

	// MEDIUM without the backend: valid, effective exactly LOW, NOT_COMPILED, derived LOW
	CHECK(RETURN_SUCCESS == abyssal_engine_audio_set_quality(w.engine, ABYSSAL_AUDIO_QUALITY_MEDIUM), "MEDIUM accepted");
	get_both(w.engine, &req, &eff, failures);
	CHECK(0u != (req.features & ABYSSAL_AUDIO_FEATURE_HRTF), "requested keeps HRTF");
	CHECK(ABYSSAL_AUDIO_FEATURE_SPATIAL == eff.features, "effective: SPATIAL only");
	CHECK(RETURN_SUCCESS == abyssal_engine_audio_get_quality(w.engine, &level) && ABYSSAL_AUDIO_QUALITY_LOW == level,
	      "derived from effective: LOW");
	memset(&caps, 0, sizeof(caps));
	CHECK(RETURN_SUCCESS == abyssal_engine_audio_get_capabilities(w.engine, &caps, (uint32_t)sizeof(caps)), "caps");
	CHECK(ABYSSAL_AUDIO_FEATURE_SPATIAL == caps.features_available && 0u != (caps.reasons & ABYSSAL_AUDIO_REASON_NOT_COMPILED)
	          && 0u == caps.steam_audio_version && (uint32_t)sizeof(caps) == caps.size,
	      "caps: SPATIAL, NOT_COMPILED, no library version");
	CHECK(INVALID_PARAMETER_EXCEPTION == abyssal_engine_audio_get_capabilities(w.engine, &caps, 12u), "caps size refused");

	// Invalid combinations: status and nothing changed
	get_both(w.engine, &before_req, &before_eff, failures);
	const uint32_t bad_features[] = { ABYSSAL_AUDIO_FEATURE_HRTF, ABYSSAL_AUDIO_FEATURE_SPATIAL | ABYSSAL_AUDIO_FEATURE_TRANSMISSION,
		                              1u << 9 };
	for(size_t i = 0; i < sizeof(bad_features) / sizeof(bad_features[0]); i++)
	{
		s = settings_sized();
		s.features = bad_features[i];
		CHECK(INVALID_PARAMETER_EXCEPTION == abyssal_engine_audio_set_settings(w.engine, &s), "invalid features refused");
	}
	s = settings_sized();
	s.features = ABYSSAL_AUDIO_FEATURE_SPATIAL;
	s.reflection_mode = ABYSSAL_AUDIO_REFLECTIONS_REALTIME;
	s.reverb_mode = ABYSSAL_AUDIO_REVERB_PARAMETRIC;
	CHECK(INVALID_PARAMETER_EXCEPTION == abyssal_engine_audio_set_settings(w.engine, &s), "REALTIME + PARAMETRIC refused");
	s = settings_sized();
	s.features = ABYSSAL_AUDIO_FEATURE_SPATIAL;
	s.reserved[0] = 1u;
	CHECK(INVALID_PARAMETER_EXCEPTION == abyssal_engine_audio_set_settings(w.engine, &s), "reserved refused");
	s = settings_sized();
	s.size = 7u;
	CHECK(INVALID_PARAMETER_EXCEPTION == abyssal_engine_audio_set_settings(w.engine, &s), "size inside a field refused");
	CHECK(NULL_POINTER_EXCEPTION == abyssal_engine_audio_set_settings(w.engine, NULL), "NULL request");
	get_both(w.engine, &req, &eff, failures);
	CHECK(0 == memcmp(&req, &before_req, sizeof(req)) && 0 == memcmp(&eff, &before_eff, sizeof(eff)),
	      "invalid requests changed nothing");

	// 8-byte request: features only, the rest from the current request
	s = settings_sized();
	s.size = 8u;
	s.features = ABYSSAL_AUDIO_FEATURE_SPATIAL;
	CHECK(RETURN_SUCCESS == abyssal_engine_audio_set_settings(w.engine, &s), "8-byte prefix");
	get_both(w.engine, &req, &eff, failures);
	CHECK(ABYSSAL_AUDIO_FEATURE_SPATIAL == req.features && before_req.max_simulated_sources == req.max_simulated_sources,
	      "tail kept from the previous request");

	// CUSTOM derivation and the max_voices clamp
	s = settings_sized();
	s.features = ABYSSAL_AUDIO_FEATURE_SPATIAL;
	s.simulation_rate_hz = 7u;
	s.max_simulated_sources = 100000u;
	CHECK(RETURN_SUCCESS == abyssal_engine_audio_set_settings(w.engine, &s), "custom request");
	get_both(w.engine, &req, &eff, failures);
	CHECK(100000u == req.max_simulated_sources && eff.max_simulated_sources <= ABYSSAL_AUDIO_MAX_VOICES,
	      "requested kept, effective clamped");
	CHECK(RETURN_SUCCESS == abyssal_engine_audio_get_quality(w.engine, &level) && ABYSSAL_AUDIO_QUALITY_CUSTOM == level,
	      "derived CUSTOM");

	// get_settings: sizes checked before any write, NULL pair refused
	req = settings_sized();
	memset(&eff, 0x5A, sizeof(eff));
	eff.size = 3u;
	CHECK(INVALID_PARAMETER_EXCEPTION == abyssal_engine_audio_get_settings(w.engine, &req, &eff) && 0u == req.features,
	      "one refused size: nothing written to either");
	CHECK(NULL_POINTER_EXCEPTION == abyssal_engine_audio_get_settings(w.engine, NULL, NULL), "both NULL");

	// HRTF while open in this build: valid, not effective (no context could exist), no state error
	abyssal_engine_memory_stats stats;
	CHECK(RETURN_SUCCESS == abyssal_engine_get_memory_stats(w.engine, &stats, (uint32_t)sizeof(stats)), "memory stats");
	const uint64_t audio_before = stats.category[ABYSSAL_MEMORY_AUDIO].current; // the loaded asset
	abyssal_engine_audio_stream* stream = NULL;
	CHECK(RETURN_SUCCESS == abyssal_engine_audio_open(w.engine, NULL, &stream), "open");
	CHECK(RETURN_SUCCESS == abyssal_engine_audio_set_quality(w.engine, ABYSSAL_AUDIO_QUALITY_MEDIUM), "MEDIUM while open");
	CHECK(RETURN_SUCCESS == abyssal_engine_audio_close(w.engine), "close");

	// Accounting and the spill tail: zero without the backend; the first v16 memory_stats layout still accepted
	CHECK(RETURN_SUCCESS == abyssal_engine_get_memory_stats(w.engine, &stats, (uint32_t)sizeof(stats)), "memory stats");
	CHECK(audio_before == stats.category[ABYSSAL_MEMORY_AUDIO].current && 0u == stats.spatial_overflow_current_bytes
	          && 0u == stats.spatial_overflow_total_bytes && 0u == stats.spatial_overflow_allocations,
	      "AUDIO back to its pre-open value, no spill");
	unsigned char snapshot[sizeof(abyssal_engine_memory_stats)];
	memset(snapshot, 0x5A, sizeof(snapshot));
	CHECK(RETURN_SUCCESS == abyssal_engine_get_memory_stats(w.engine, (abyssal_engine_memory_stats*)(void*)snapshot, 648u),
	      "first v16 layout (648 bytes) accepted");
	CHECK(0x5Au == snapshot[648] && 0x5Au == snapshot[sizeof(snapshot) - 1u], "snapshot: nothing written past 648 bytes");
	world_close(&w, failures);
}

int main(void)
{
	int failures = 0;
	printf("069 audio spatial API LOW\n");
	test_play_spatial_right(&failures);
	test_listener_and_set_pose(&failures);
	test_set_pan_clears_spatial(&failures);
	test_pose_rejects(&failures);
	test_off_ignores_pose(&failures);
	test_quality_api(&failures);
	printf("%s (%d failure%s)\n", failures ? "FAILED" : "All 069 spatial API tests passed", failures,
	       failures == 1 ? "" : "s");
	return failures ? 1 : 0;
}
