/**
 * @file    014_test_determinism.c
 * @brief   Replay / determinism tests of the engine scheduler (api/engine.h)
 *          driving an application simulation (test fixture).
 *
 * @details Since API v10 the engine has no simulation: it keeps the fixed-step
 *          scheduler and calls config.app->update once per step with the
 *          inputs of that step. The application here is the test fixture
 *          tst/fixture/test_simulation.c (the former demo scene) and the state
 *          hash is fixture_sim_hash. A scripted event log of 1200 steps mixes
 *          keys (repeat 0 and 1), gamepad connect/buttons/axes, mouse moves and
 *          buttons, and wheel events. It is replayed on two engines (two
 *          separate central states, two application states):
 *          - abyssal_engine_step: hashes equal after EVERY step, application
 *            states byte-identical, step indices 0, 1, 2...;
 *          - the hash changes at every step (the simulation always advances);
 *          - a log differing by ONE wheel event gives another final hash;
 *          - abyssal_engine_frame: same synthetic now_ns sequence (k * step +
 *            jitter, the jitter identical in both runs), events batched per
 *            frame: hashes, step indices and frame stats identical on every
 *            frame; the inputs of a frame reach only its first step.
 *
 * @par Français
 *          Tests de rejeu / déterminisme de l'ordonnanceur de l'engine pilotant
 *          une simulation applicative (fixture de test) : hash et états
 *          identiques à chaque pas, hash modifié par un seul événement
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
#include "fixture/test_simulation.h"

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
/* Application (fixture simulation) and engine helpers                 */
/* ------------------------------------------------------------------ */

/** Application state behind config.app: the simulation plus what the scheduler gave it. */
typedef struct det_app
{
	fixture_sim sim;
	uint64_t next_index;      /**< Expected step index (0, 1, 2...). */
	uint32_t index_errors;    /**< Steps received with an unexpected index or step_ns. */
	uint32_t updates;
	uint32_t inputs;          /**< Inputs received (sum of input_count). */
} det_app;

static void det_update(void* user, abyssal_engine* engine, const abyssal_engine_step_info* step)
{
	det_app* app = (det_app*)user;
	(void)engine;
	if(step->index != app->next_index || DET_STEP_NS != step->step_ns)
		app->index_errors++;
	app->next_index = step->index + 1u;
	app->updates++;
	app->inputs += step->input_count;
	fixture_sim_step(&(app->sim), step->inputs, step->input_count);
}

/** Engine + its application, both owned by the test. */
typedef struct det_run
{
	abyssal_engine* engine;
	det_app app;
	abyssal_engine_app callbacks;
} det_run;

static void det_open(det_run* run, int* failures)
{
	abyssal_engine_host host;
	abyssal_engine_config config;
	memset(run, 0, sizeof(*run));
	memset(&host, 0, sizeof(host));
	fixture_sim_init(&(run->app.sim), DET_STEP_NS);
	run->callbacks.user = &(run->app);
	run->callbacks.update = det_update;
	abyssal_engine_config_init(&config);
	config.sim_step_ns = DET_STEP_NS;
	config.app = &(run->callbacks);
	CHECK(RETURN_SUCCESS == abyssal_engine_create(&host, &config, &(run->engine)) && NULL != run->engine,
	      "create engine");
}

static uint64_t det_hash(const det_run* run)
{
	return fixture_sim_hash(&(run->app.sim));
}

/* ------------------------------------------------------------------ */
/* Tests                                                               */
/* ------------------------------------------------------------------ */

/** Step API: two engines, identical log, hash and state equal after every step. */
static void test_step_replay_identical(const event_log* log, int* failures)
{
	det_run* a = (det_run*)calloc(1u, sizeof(det_run));
	det_run* b = (det_run*)calloc(1u, sizeof(det_run));
	uint64_t hash_prev;
	uint32_t k = 0;
	uint32_t hash_changes = 0;
	uint32_t log_inputs = 0;

	det_open(a, failures);
	det_open(b, failures);
	CHECK(det_hash(a) == det_hash(b), "hash equal after create");
	hash_prev = det_hash(a);

	for(k = 0; k < DET_STEPS; k++)
	{
		abyssal_engine_status sa = abyssal_engine_step(a->engine, log->ev[k], log->n[k]);
		abyssal_engine_status sb = abyssal_engine_step(b->engine, log->ev[k], log->n[k]);
		uint64_t ha = det_hash(a);
		uint64_t hb = det_hash(b);
		uint32_t j = 0;
		for(j = 0; j < log->n[k]; j++)
			log_inputs += (ABYSSAL_EV_NONE != log->ev[k][j].type);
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
		if(0 != memcmp(&(a->app.sim), &(b->app.sim), sizeof(fixture_sim)))
		{
			fprintf(stderr, "  step %u state differs\n", k);
			CHECK(0, "state byte-identical after every step");
			break;
		}
		if(ha != hash_prev)
			hash_changes++;
		hash_prev = ha;
	}
	/* The simulation always advances (tick), so every step must change the state hash. */
	CHECK(hash_changes == DET_STEPS, "hash changes at every step (state advances)");
	CHECK(DET_STEPS == a->app.updates && DET_STEPS == a->app.sim.tick, "one update per step");
	CHECK(0u == a->app.index_errors, "step indices 0, 1, 2... with the configured step");
	CHECK(log_inputs == a->app.inputs, "every input event of the log reached its step (EV_NONE dropped)");
	printf("  ok step replay: %u steps, hash %016llx, hash changed %u times, %u inputs\n",
	       DET_STEPS, (unsigned long long)det_hash(a), hash_changes, a->app.inputs);

	abyssal_engine_destroy(a->engine);
	abyssal_engine_destroy(b->engine);
	free(a);
	free(b);
}

/** A log differing by one event (one extra wheel delta) gives a different final hash. */
static void test_one_event_difference(const event_log* log, int* failures)
{
	event_log* mutated = (event_log*)malloc(sizeof(event_log));
	det_run* a = (det_run*)calloc(1u, sizeof(det_run));
	det_run* m = (det_run*)calloc(1u, sizeof(det_run));
	uint32_t k = 0, j = 0;
	int found = 0;
	uint64_t ha, hm;

	*mutated = *log;
	for(k = 0; k < DET_STEPS && !found; k++)
		for(j = 0; j < mutated->n[k] && !found; j++)
			if(ABYSSAL_EV_MOUSE_WHEEL == mutated->ev[k][j].type)
			{
				/* Wheel is an accumulator: the difference persists to the end */
				mutated->ev[k][j].data.wheel.dy += 0.5f;
				found = 1;
			}
	CHECK(found, "log contains a wheel event to mutate");

	det_open(a, failures);
	det_open(m, failures);
	for(k = 0; k < DET_STEPS; k++)
	{
		(void)abyssal_engine_step(a->engine, log->ev[k], log->n[k]);
		(void)abyssal_engine_step(m->engine, mutated->ev[k], mutated->n[k]);
	}
	ha = det_hash(a);
	hm = det_hash(m);
	CHECK(ha != hm, "log differing by one event gives a different final hash");
	printf("  ok one-event difference: %016llx != %016llx\n", (unsigned long long)ha, (unsigned long long)hm);
	abyssal_engine_destroy(a->engine);
	abyssal_engine_destroy(m->engine);
	free(a);
	free(m);
	free(mutated);
}

/**
 * Frame API replay: now_k = k * step + jitter_k with the same jitter in both runs,
 * the log batched per frame (frame k receives the events of step k).
 */
static void test_frame_replay_identical(const event_log* log, int* failures)
{
	det_run* a = (det_run*)calloc(1u, sizeof(det_run));
	det_run* b = (det_run*)calloc(1u, sizeof(det_run));
	uint64_t now[DET_STEPS];
	rng jitter_rng = { 0x5EEDull };
	uint32_t k = 0;
	uint32_t frames_with_steps = 0;
	uint32_t zero_step_frames = 0;
	uint32_t multi_step_frames = 0;
	uint32_t steps_total = 0;
	uint32_t inputs_lost_on_zero_step = 0;

	for(k = 0; k < DET_STEPS; k++)
		now[k] = (uint64_t)k * DET_STEP_NS + (uint64_t)rng_u32(&jitter_rng, (uint32_t)(DET_STEP_NS / 4u));

	det_open(a, failures);
	det_open(b, failures);
	for(k = 0; k < DET_STEPS; k++)
	{
		abyssal_engine_frame_stats sa, sb;
		const uint32_t inputs_before = a->app.inputs;
		abyssal_engine_status ra = abyssal_engine_frame(a->engine, now[k], log->ev[k], log->n[k], &sa, sizeof(sa));
		abyssal_engine_status rb = abyssal_engine_frame(b->engine, now[k], log->ev[k], log->n[k], &sb, sizeof(sb));
		if(RETURN_SUCCESS != ra || RETURN_SUCCESS != rb)
		{
			fprintf(stderr, "  frame %u status %d/%d\n", k, (int)ra, (int)rb);
			CHECK(0, "frame status success");
			break;
		}
		if(det_hash(a) != det_hash(b) || 0 != memcmp(&(a->app.sim), &(b->app.sim), sizeof(fixture_sim)))
		{
			fprintf(stderr, "  frame %u hash differs\n", k);
			CHECK(0, "frame hash identical every frame");
			break;
		}
		if(0 != memcmp(&sa, &sb, sizeof(sa)))
		{
			fprintf(stderr, "  frame %u stats differ\n", k);
			CHECK(0, "frame stats byte-identical every frame");
			break;
		}
		CHECK(ABYSSAL_FRAME_SKIP_HEADLESS == sa.skip_reason && 0u == sa.rendered, "headless frames are reported skipped");
		steps_total += sa.steps;
		if(sa.steps > 0)
			frames_with_steps++;
		else
			zero_step_frames++;
		if(sa.steps > 1)
			multi_step_frames++;
		/* Inputs reach only the first step of a frame; a 0-step frame keeps them for the next step */
		if(0u == sa.steps)
			inputs_lost_on_zero_step += a->app.inputs - inputs_before;
	}
	/* The jitter makes the step count vary, so 0-step, stepping and multi-step frames are exercised */
	CHECK(frames_with_steps > 0 && zero_step_frames > 0 && multi_step_frames > 0, "replay mixes 0-step, 1-step and multi-step frames");
	CHECK(0u == inputs_lost_on_zero_step, "no update on a 0-step frame");
	CHECK(steps_total == a->app.updates && 0u == a->app.index_errors, "one update per scheduled step, continuous indices");
	printf("  ok frame replay: %u stepping frames (%u multi-step), %u 0-step frames, identical hashes and stats\n",
	       frames_with_steps, multi_step_frames, zero_step_frames);
	abyssal_engine_destroy(a->engine);
	abyssal_engine_destroy(b->engine);
	free(a);
	free(b);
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
