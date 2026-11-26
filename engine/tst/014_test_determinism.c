/**
 * @file    014_test_determinism.c
 * @brief   Replay / determinism tests of the public engine API (api/engine.h).
 *
 * @details Public API only (abyssal_engine_step, abyssal_engine_frame,
 *          abyssal_engine_state_hash). A scripted event log of 1200 steps mixes
 *          keys (repeat 0 and 1), gamepad connect/buttons/axes, mouse moves and
 *          buttons, and wheel events. It is replayed on two engines living in two
 *          separate malloc'd blocks:
 *          - step API: hashes equal after EVERY step, extracts byte-identical;
 *          - the hash changes at every step (the simulation always advances);
 *          - a log differing by ONE wheel event gives another final hash;
 *          - frame API: same synthetic now_ns sequence (k * step + jitter, the
 *            jitter identical in both runs), events batched per frame: hashes
 *            and frame stats identical on every frame.
 *
 * @par Français
 *          Tests de rejeu / déterminisme de l'API publique : seule l'API
 *          publique est utilisée. Un journal d'événements scripté (1200 pas)
 *          rejoué sur deux moteurs dans deux blocs malloc distincts : hash et
 *          extraits identiques à chaque pas, hash modifié par un seul événement
 *          différent, et rejeu via abyssal_engine_frame avec le même temps.
 *
 * @note    Abyssal Engine
 */

#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "engine.h"

#define DET_STEP_NS         16666667ull /* default 60 Hz step, set explicitly */
#define DET_STEPS           1200u
#define DET_MAX_EV_PER_STEP 4u

#define CHECK(cond, msg) do { if(!(cond)) { fprintf(stderr, "  FAIL %s (%s:%d)\n", msg, __FILE__, __LINE__); (*failures)++; } } while(0)

/** Event log: events of step k are ev[k][0..n[k]-1]. */
typedef struct event_log
{
	abyssal_engine_event ev[DET_STEPS][DET_MAX_EV_PER_STEP];
	uint32_t n[DET_STEPS];
} event_log;

/* ------------------------------------------------------------------ */
/* Deterministic PRNG (splitmix64): the test itself must be replayable */
/* ------------------------------------------------------------------ */

typedef struct rng { uint64_t s; } rng;

static uint64_t rng_next(rng* r)
{
	uint64_t z = (r->s += 0x9E3779B97F4A7C15ull);
	z = (z ^ (z >> 30)) * 0xBF58476D1CE4E5B9ull;
	z = (z ^ (z >> 27)) * 0x94D049BB133111EBull;
	return z ^ (z >> 31);
}

static uint32_t rng_u32(rng* r, uint32_t n)
{
	return (uint32_t)(rng_next(r) % n);
}

/** Float in [0, 1), exact (24 random bits). */
static float rng_unit(rng* r)
{
	return (float)(rng_next(r) >> 40) / 16777216.0f;
}

/* ------------------------------------------------------------------ */
/* Event script                                                        */
/* ------------------------------------------------------------------ */

static void random_event(rng* r, abyssal_engine_event* ev)
{
	static const uint32_t keys[] = {
		ABYSSAL_KEY_RIGHT, ABYSSAL_KEY_LEFT, ABYSSAL_KEY_SPACE, ABYSSAL_KEY_ENTER,
		ABYSSAL_KEY_F1, ABYSSAL_KEY_LEFT_CTRL, ABYSSAL_KEY_UP, 300u /* ignored by the sim */
	};
	memset(ev, 0, sizeof(*ev));
	ev->timestamp_ns = 0; /* ordering only: keep the script free of clock values */
	switch(rng_u32(r, 12))
	{
	case 0:
	case 1:
	case 2:
		ev->type = (rng_u32(r, 2) ? ABYSSAL_EV_KEY_DOWN : ABYSSAL_EV_KEY_UP);
		ev->data.key.key = keys[rng_u32(r, sizeof(keys) / sizeof(keys[0]))];
		ev->data.key.mods = rng_u32(r, 16);
		ev->data.key.repeat = rng_u32(r, 2); /* repeat = 1 is ignored by the demo */
		break;
	case 3:
		ev->type = ABYSSAL_EV_MOUSE_MOVE;
		ev->data.mouse_move.x = rng_unit(r) * 1920.0f;
		ev->data.mouse_move.y = rng_unit(r) * 1080.0f;
		break;
	case 4:
		ev->type = (rng_u32(r, 2) ? ABYSSAL_EV_MOUSE_BUTTON_DOWN : ABYSSAL_EV_MOUSE_BUTTON_UP);
		ev->data.mouse_button.button = rng_u32(r, 3);
		ev->data.mouse_button.mods = rng_u32(r, 16);
		ev->data.mouse_button.x = rng_unit(r) * 1920.0f;
		ev->data.mouse_button.y = rng_unit(r) * 1080.0f;
		break;
	case 5:
		ev->type = ABYSSAL_EV_MOUSE_WHEEL;
		ev->data.wheel.dx = (rng_unit(r) - 0.5f) * 2.0f;
		ev->data.wheel.dy = (rng_unit(r) - 0.5f) * 2.0f;
		break;
	case 6:
		ev->type = (rng_u32(r, 2) ? ABYSSAL_EV_GAMEPAD_CONNECTED : ABYSSAL_EV_GAMEPAD_DISCONNECTED);
		ev->device = rng_u32(r, ABYSSAL_PAD_SLOTS);
		break;
	case 7:
	case 8:
		ev->type = (rng_u32(r, 2) ? ABYSSAL_EV_GAMEPAD_BUTTON_DOWN : ABYSSAL_EV_GAMEPAD_BUTTON_UP);
		ev->device = rng_u32(r, ABYSSAL_PAD_SLOTS);
		ev->data.gamepad_button.button = rng_u32(r, ABYSSAL_PAD_BUTTON_COUNT);
		break;
	case 9:
	case 10:
		ev->type = ABYSSAL_EV_GAMEPAD_AXIS;
		ev->device = rng_u32(r, ABYSSAL_PAD_SLOTS);
		ev->data.gamepad_axis.axis = rng_u32(r, ABYSSAL_PAD_AXIS_COUNT);
		ev->data.gamepad_axis.value = rng_unit(r) * 2.0f - 1.0f;
		break;
	default:
		ev->type = ABYSSAL_EV_NONE; /* an empty slot: ignored by the engine */
		break;
	}
}

/** Build the scripted log: 0..MAX events per step, seeded. */
static void build_log(event_log* log, uint64_t seed)
{
	rng r = { seed };
	uint32_t k = 0;
	for(k = 0; k < DET_STEPS; k++)
	{
		uint32_t j = 0;
		log->n[k] = rng_u32(&r, DET_MAX_EV_PER_STEP + 1u);
		for(j = 0; j < log->n[k]; j++)
			random_event(&r, &log->ev[k][j]);
	}
}

/* ------------------------------------------------------------------ */
/* Engine helpers                                                      */
/* ------------------------------------------------------------------ */

static abyssal_engine* create_engine(const abyssal_engine_host* host, void** block_out, int* failures)
{
	abyssal_engine_config config;
	abyssal_engine_config_init(&config);
	config.sim_step_ns = DET_STEP_NS;
	abyssal_engine_memory_req req = abyssal_engine_query_memory(&config);
	void* block = malloc(req.size);
	abyssal_engine* engine = NULL;
	abyssal_engine_memory memory = { block, req.size };
	CHECK(NULL != block, "malloc engine block");
	CHECK(RETURN_SUCCESS == abyssal_engine_create(host, &config, &memory, &engine) && NULL != engine,
	      "create engine");
	*block_out = block;
	return engine;
}

static void destroy_engine(abyssal_engine* engine, void* block)
{
	abyssal_engine_destroy(engine);
	free(block);
}

static void zero_host(abyssal_engine_host* host)
{
	memset(host, 0, sizeof(*host));
}

/* ------------------------------------------------------------------ */
/* Tests                                                               */
/* ------------------------------------------------------------------ */

/** Step API: two engines, identical log, hash and extract equal after every step. */
static void test_step_replay_identical(const event_log* log, int* failures)
{
	abyssal_engine_host host;
	void *block_a = NULL, *block_b = NULL;
	abyssal_engine *a, *b;
	size_t ext_size;
	unsigned char *ext_a, *ext_b;
	uint64_t hash_prev;
	uint32_t k = 0;
	uint32_t hash_changes = 0;

	zero_host(&host);
	a = create_engine(&host, &block_a, failures);
	b = create_engine(&host, &block_b, failures);
	ext_size = abyssal_engine_render_extract_size(a);
	CHECK(ext_size > 0 && ext_size == abyssal_engine_render_extract_size(b), "extract size equal");
	ext_a = malloc(ext_size);
	ext_b = malloc(ext_size);
	CHECK(NULL != ext_a && NULL != ext_b, "malloc extract buffers");
	CHECK(abyssal_engine_state_hash(a) == abyssal_engine_state_hash(b), "hash equal after create");
	hash_prev = abyssal_engine_state_hash(a);

	for(k = 0; k < DET_STEPS; k++)
	{
		abyssal_engine_status sa = abyssal_engine_step(a, log->ev[k], log->n[k], (abyssal_engine_render_extract*)ext_a);
		abyssal_engine_status sb = abyssal_engine_step(b, log->ev[k], log->n[k], (abyssal_engine_render_extract*)ext_b);
		uint64_t ha = abyssal_engine_state_hash(a);
		uint64_t hb = abyssal_engine_state_hash(b);
		if(RETURN_SUCCESS != sa || RETURN_SUCCESS != sb)
		{
			fprintf(stderr, "  step %u status %d/%d\n", k, (int)sa, (int)sb);
			CHECK(0, "step status success");
			break;
		}
		if(ha != hb)
		{
			fprintf(stderr, "  step %u hash %016llx != %016llx\n", k, (unsigned long long)ha, (unsigned long long)hb);
			CHECK(0, "hash equal after every step");
			break;
		}
		if(0 != memcmp(ext_a, ext_b, ext_size))
		{
			fprintf(stderr, "  step %u extract differs\n", k);
			CHECK(0, "extract byte-identical after every step");
			break;
		}
		if(ha != hash_prev)
			hash_changes++;
		hash_prev = ha;
	}
	/* The simulation always advances (tick), so every step must change the state hash. */
	CHECK(hash_changes == DET_STEPS, "hash changes at every step (state advances)");
	printf("  ok step replay: %u steps, hash %016llx, hash changed %u times\n",
	       DET_STEPS, (unsigned long long)abyssal_engine_state_hash(a), hash_changes);

	free(ext_a);
	free(ext_b);
	destroy_engine(a, block_a);
	destroy_engine(b, block_b);
}

/** A log differing by one event (one extra wheel delta) gives a different final hash. */
static void test_one_event_difference(const event_log* log, int* failures)
{
	event_log mutated = *log;
	abyssal_engine_host host;
	void *block_a = NULL, *block_m = NULL;
	abyssal_engine *a, *m;
	uint32_t k = 0, j = 0;
	int found = 0;
	uint64_t ha, hm;

	for(k = 0; k < DET_STEPS && !found; k++)
		for(j = 0; j < mutated.n[k] && !found; j++)
			if(ABYSSAL_EV_MOUSE_WHEEL == mutated.ev[k][j].type)
			{
				/* Wheel is an accumulator: the difference persists to the end */
				mutated.ev[k][j].data.wheel.dy += 0.5f;
				found = 1;
			}
	CHECK(found, "log contains a wheel event to mutate");

	zero_host(&host);
	a = create_engine(&host, &block_a, failures);
	m = create_engine(&host, &block_m, failures);
	for(k = 0; k < DET_STEPS; k++)
	{
		abyssal_engine_step(a, log->ev[k], log->n[k], NULL);
		abyssal_engine_step(m, mutated.ev[k], mutated.n[k], NULL);
	}
	ha = abyssal_engine_state_hash(a);
	hm = abyssal_engine_state_hash(m);
	CHECK(ha != hm, "log differing by one event gives a different final hash");
	printf("  ok one-event difference: %016llx != %016llx\n", (unsigned long long)ha, (unsigned long long)hm);
	destroy_engine(a, block_a);
	destroy_engine(m, block_m);
}

/**
 * Frame API replay: now_k = k * step + jitter_k with the same jitter in both runs,
 * the log batched per frame (frame k receives the events of step k).
 */
static void test_frame_replay_identical(const event_log* log, int* failures)
{
	abyssal_engine_host host;
	void *block_a = NULL, *block_b = NULL;
	abyssal_engine *a, *b;
	uint64_t now[DET_STEPS];
	rng jitter_rng = { 0x5EEDull };
	uint32_t k = 0;
	uint32_t frames_with_steps = 0;
	uint32_t zero_step_frames = 0;

	for(k = 0; k < DET_STEPS; k++)
		now[k] = (uint64_t)k * DET_STEP_NS + (uint64_t)rng_u32(&jitter_rng, (uint32_t)(DET_STEP_NS / 4u));

	zero_host(&host);
	a = create_engine(&host, &block_a, failures);
	b = create_engine(&host, &block_b, failures);
	for(k = 0; k < DET_STEPS; k++)
	{
		abyssal_engine_frame_stats sa, sb;
		abyssal_engine_status ra = abyssal_engine_frame(a, now[k], log->ev[k], log->n[k], &sa);
		abyssal_engine_status rb = abyssal_engine_frame(b, now[k], log->ev[k], log->n[k], &sb);
		uint64_t ha = abyssal_engine_state_hash(a);
		uint64_t hb = abyssal_engine_state_hash(b);
		if(RETURN_SUCCESS != ra || RETURN_SUCCESS != rb)
		{
			fprintf(stderr, "  frame %u status %d/%d\n", k, (int)ra, (int)rb);
			CHECK(0, "frame status success");
			break;
		}
		if(ha != hb)
		{
			fprintf(stderr, "  frame %u hash differs\n", k);
			CHECK(0, "frame hash identical every frame");
			break;
		}
		if(sa.steps != sb.steps || sa.steps_dropped != sb.steps_dropped || sa.frame_dt_ns != sb.frame_dt_ns
		   || 0 != memcmp(&sa.alpha, &sb.alpha, sizeof(sa.alpha)))
		{
			fprintf(stderr, "  frame %u stats differ\n", k);
			CHECK(0, "frame stats identical every frame");
			break;
		}
		if(sa.steps > 0)
			frames_with_steps++;
		else
			zero_step_frames++;
	}
	/* The jitter makes the step count vary, so both 0-step and stepping frames are exercised */
	CHECK(frames_with_steps > 0 && zero_step_frames > 0, "replay mixes stepping and 0-step frames");
	printf("  ok frame replay: %u stepping frames, %u 0-step frames, identical hashes\n",
	       frames_with_steps, zero_step_frames);
	destroy_engine(a, block_a);
	destroy_engine(b, block_b);
}

int main(void)
{
	int failure_count = 0;
	int* failures = &failure_count;
	event_log* log = malloc(sizeof *log);

	printf("Abyssal Engine determinism (replay) tests\n");
	if(NULL == log)
	{
		fprintf(stderr, "malloc event_log failed\n");
		return 1;
	}
	build_log(log, 0xABCDEF0123456789ull);
	test_step_replay_identical(log, failures);
	test_one_event_difference(log, failures);
	test_frame_replay_identical(log, failures);
	if(0 != failure_count)
	{
		printf("%d failure(s)\n", failure_count);
		free(log);
		return 1;
	}
	printf("All determinism tests passed\n");
	free(log);
	return 0;
}
