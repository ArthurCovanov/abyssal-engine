/**
 * @file    034_test_frame_modes.c
 * @brief   Equivalence of the two frame modes on the fake renderer: the same
 *          script of events, times and GPU faults replayed (a) engine-driven
 *          (abyssal_engine_frame + config.app callbacks) and (b)
 *          application-driven (frame primitives called by the test) gives the
 *          SAME backend trace, the same application trace and byte-identical
 *          frame statistics, frame by frame.
 *
 * @details The application is the test fixture simulation
 *          (tst/fixture/test_simulation.c, the former demo scene): update =
 *          one fixed step with the inputs of the first step, render = one
 *          pass cleared with the simulation colour, its pipeline, push
 *          constants {angle, aspect}, a 3-vertex draw. A negative control
 *          replays (b) with a deliberately wrong loop (inputs given to every
 *          step) and must differ, proving the comparison can fail.
 *
 * @par Français
 *          Équivalence des deux modes sur le faux renderer : même script
 *          rejoué en mode piloté par l'engine et piloté par l'application,
 *          mêmes traces et statistiques identiques à l'octet ; un contrôle
 *          négatif (boucle volontairement fausse) doit différer.
 *
 * @note    Abyssal Engine
 */

#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "api/engine.h"
#include "fixture/fake_renderer.h"
#include "fixture/frame_test_support.h"
#include "fixture/test_simulation.h"

#define STEP_NS 16666667ull
#define FRAMES  600u

#define CHECK(cond, msg) do { if(!(cond)) { fprintf(stderr, "  FAIL %s (%s:%d)\n", msg, __FILE__, __LINE__); (*failures)++; } } while(0)

/* ------------------------------------------------------------------ */
/* Application: the fixture simulation driven by callbacks             */
/* ------------------------------------------------------------------ */

typedef struct sim_app
{
	fixture_sim sim;
	uint32_t previous_angle;                 /**< Angle before the last step (interpolation). */
	frame_test_pipeline desc;
	abyssal_engine_graphics_pipeline pipeline;
	uint64_t trace_hash;                     /**< FNV-1a of every application event (update/render) of the frame. */
	uint32_t updates, renders;
} sim_app;

static void hash_bytes(uint64_t* hash, const void* data, size_t size)
{
	const unsigned char* bytes = (const unsigned char*)data;
	size_t i = 0;
	for(i = 0; i < size; i++)
	{
		*hash ^= bytes[i];
		*hash *= 1099511628211ull;
	}
}

static abyssal_engine_status app_init(void* user, abyssal_engine* engine)
{
	sim_app* app = (sim_app*)user;
	return abyssal_engine_create_graphics_pipeline(engine, &(app->desc.desc), &(app->pipeline));
}

static void app_update(void* user, abyssal_engine* engine, const abyssal_engine_step_info* step)
{
	sim_app* app = (sim_app*)user;
	app->previous_angle = app->sim.angle_q32;
	fixture_sim_step(&(app->sim), step->inputs, step->input_count);
	if(app->sim.exit_requested)
		abyssal_engine_request_quit(engine);
	const uint64_t state = fixture_sim_hash(&(app->sim));
	hash_bytes(&(app->trace_hash), "update", 6);
	hash_bytes(&(app->trace_hash), &(step->index), sizeof(step->index));
	hash_bytes(&(app->trace_hash), &(step->input_count), sizeof(step->input_count));
	hash_bytes(&(app->trace_hash), &state, sizeof(state));
	app->updates++;
}

static void app_render(void* user, abyssal_engine* engine, abyssal_engine_acquired_frame* frame, float alpha)
{
	sim_app* app = (sim_app*)user;
	abyssal_engine_color_target target;
	abyssal_engine_pass_desc pass;
	abyssal_engine_cmd* cmd = NULL;
	uint32_t width = 0, height = 0;
	float push[2];
	(void)engine;
	memset(&target, 0, sizeof(target));
	fixture_sim_clear_color(&(app->sim), target.clear);
	memset(&pass, 0, sizeof(pass));
	pass.colors = &target;
	pass.color_count = 1;
	abyssal_engine_frame_extent(frame, &width, &height);
	push[0] = fixture_sim_angle_radians(app->previous_angle, app->sim.angle_q32, alpha);
	push[1] = (0u < height) ? (float)width / (float)height : 1.0f;
	if(RETURN_SUCCESS == abyssal_engine_pass_begin(frame, &pass, &cmd))
	{
		abyssal_engine_cmd_bind_pipeline(cmd, app->pipeline);
		abyssal_engine_cmd_push_constants(cmd, FT_VERTEX_BIT, 0, sizeof(push), push);
		abyssal_engine_cmd_draw(cmd, 3, 1, 0, 0);
		(void)abyssal_engine_pass_end(cmd);
	}
	hash_bytes(&(app->trace_hash), "render", 6);
	hash_bytes(&(app->trace_hash), &alpha, sizeof(alpha));
	app->renders++;
}

/* ------------------------------------------------------------------ */
/* Script                                                              */
/* ------------------------------------------------------------------ */

typedef struct frame_script
{
	uint64_t now_ns[FRAMES];
	abyssal_engine_event events[FRAMES][3];
	uint32_t count[FRAMES];
} frame_script;

static void script_build(frame_script* s)
{
	static const uint32_t keys[4] = { ABYSSAL_KEY_RIGHT, ABYSSAL_KEY_LEFT, ABYSSAL_KEY_SPACE, ABYSSAL_KEY_ENTER };
	uint64_t seed = 0x9E3779B97F4A7C15ull;
	uint64_t now = 5000;
	uint32_t f = 0;
	memset(s, 0, sizeof(*s));
	for(f = 0; f < FRAMES; f++)
	{
		seed = seed * 6364136223846793005ull + 1442695040888963407ull;
		/* 0.4 .. 2.6 steps per frame: 0, 1, 2 (and clamped bursts) steps */
		now += (STEP_NS * (4u + (uint32_t)((seed >> 33) % 23u))) / 10u;
		if(250u == f)
			now += 20u * STEP_NS; /* long gap: catch-up clamp */
		s->now_ns[f] = now;
		uint32_t n = 0;
		if(0u == f)
			s->events[f][n++] = frame_test_event(ABYSSAL_EV_SURFACE_CREATED, 800, 600);
		if(100u == f)
			s->events[f][n++] = frame_test_event(ABYSSAL_EV_SURFACE_RESIZED, 0, 0);
		if(120u == f)
			s->events[f][n++] = frame_test_event(ABYSSAL_EV_SURFACE_RESIZED, 1024, 768);
		if(400u == f)
			s->events[f][n++] = frame_test_event(ABYSSAL_EV_SURFACE_DESTROYED, 0, 0);
		if(410u == f)
			s->events[f][n++] = frame_test_event(ABYSSAL_EV_SURFACE_CREATED, 640, 360);
		if(0u == (seed >> 60) % 3u)
		{
			uint32_t key = keys[(seed >> 20) % 4u];
			s->events[f][n++] = frame_test_event(((seed >> 40) & 1u) ? ABYSSAL_EV_KEY_DOWN : ABYSSAL_EV_KEY_UP, key, 0);
		}
		if(FRAMES - 10u == f)
			s->events[f][n++] = frame_test_event(ABYSSAL_EV_KEY_DOWN, ABYSSAL_KEY_ESCAPE, 0);
		s->count[f] = n;
	}
}

/** GPU faults of the script, applied before frame f in every run. */
static void script_faults(fake_gpu* gpu, uint32_t f)
{
	if(200u == f)
		gpu->acquire_out_of_date = 1;
	if(300u == f)
		gpu->acquire_suboptimal = 1;
	if(350u == f)
		gpu->acquire_error = GRAPHICS_SURFACE_EXCEPTION;
}

/* ------------------------------------------------------------------ */
/* Runs                                                                */
/* ------------------------------------------------------------------ */

typedef enum run_mode { RUN_ENGINE_DRIVEN = 0, RUN_APP_DRIVEN, RUN_APP_DRIVEN_WRONG } run_mode;

typedef struct run_result
{
	abyssal_engine_frame_stats stats[FRAMES];
	abyssal_engine_status status[FRAMES];
	uint64_t gpu_hash[FRAMES];   /**< FNV-1a of the backend trace of each frame. */
	uint64_t app_hash[FRAMES];   /**< Application trace hash after each frame. */
	uint64_t final_state;
	uint32_t updates, renders, rendered, skips[8];
	int quit_frame;
} run_result;

/** The application-driven loop (the same sequence abyssal_engine_frame documents). */
static abyssal_engine_status app_driven_frame(abyssal_engine* engine, sim_app* app, uint64_t now, const abyssal_engine_event* ev,
                                              uint32_t n, abyssal_engine_frame_stats* stats, int wrong)
{
	abyssal_engine_frame_info info;
	abyssal_engine_acquired_frame* frame = NULL;
	abyssal_engine_frame_skip skip = ABYSSAL_FRAME_SKIP_ERROR;
	uint32_t s = 0;
	abyssal_engine_status status = abyssal_engine_frame_begin(engine, now, ev, n, &info, sizeof(info));
	if(RETURN_SUCCESS != status)
		return status;
	for(s = 0; s < info.steps; s++)
	{
		abyssal_engine_step_info step;
		memset(&step, 0, sizeof(step));
		step.index = info.first_step_index + s;
		step.step_ns = info.step_ns;
		if(0u == s || wrong)
		{
			step.inputs = info.inputs;
			step.input_count = info.input_count;
		}
		app_update(app, engine, &step);
	}
	(void)abyssal_engine_frame_acquire(engine, &frame, &skip);
	if(ABYSSAL_FRAME_RENDERED == skip)
		app_render(app, engine, frame, info.alpha);
	return abyssal_engine_frame_end(engine, stats, sizeof(*stats));
}

static void run(const frame_script* script, run_mode mode, run_result* out, int* failures)
{
	abyssal_engine_host host;
	abyssal_engine_config config;
	abyssal_engine_app callbacks;
	abyssal_engine* engine = NULL;
	sim_app* app = (sim_app*)calloc(1u, sizeof(sim_app));
	fake_gpu* gpu = frame_test_gpu_new();
	uint32_t f = 0;

	memset(out, 0, sizeof(*out));
	out->quit_frame = -1;
	fixture_sim_init(&(app->sim), STEP_NS);
	frame_test_pipeline_init(&(app->desc), 1, 0);
	app->desc.ranges[0].stage_flags = FT_VERTEX_BIT;
	app->desc.ranges[0].size = 8;
	memset(&callbacks, 0, sizeof(callbacks));
	callbacks.user = app;
	callbacks.init = app_init;
	callbacks.update = app_update;
	callbacks.render = app_render;
	frame_test_host(&host, gpu);
	abyssal_engine_config_init(&config);
	config.sim_step_ns = STEP_NS;
	config.max_steps_per_frame = 4;
	config.app = (RUN_ENGINE_DRIVEN == mode) ? &callbacks : NULL;
	CHECK(RETURN_SUCCESS == abyssal_engine_create(&host, &config, &engine), "create");
	if(RUN_ENGINE_DRIVEN != mode)
		CHECK(RETURN_SUCCESS == app_init(app, engine), "application-driven init");

	for(f = 0; f < FRAMES; f++)
	{
		script_faults(gpu, f);
		fake_gpu_clear_trace(gpu);
		if(RUN_ENGINE_DRIVEN == mode)
			out->status[f] = abyssal_engine_frame(engine, script->now_ns[f], script->events[f], script->count[f], &(out->stats[f]), sizeof(out->stats[f]));
		else
			out->status[f] = app_driven_frame(engine, app, script->now_ns[f], script->events[f], script->count[f], &(out->stats[f]),
			                                  RUN_APP_DRIVEN_WRONG == mode);
		CHECK(0u == gpu->trace_overflow, "trace of one frame fits");
		out->gpu_hash[f] = 14695981039346656037ull;
		hash_bytes(&(out->gpu_hash[f]), gpu->trace, gpu->trace_length);
		out->app_hash[f] = app->trace_hash;
		out->rendered += out->stats[f].rendered;
		if(out->stats[f].skip_reason < 8u)
			out->skips[out->stats[f].skip_reason]++;
		if(out->stats[f].quit_requested && out->quit_frame < 0)
			out->quit_frame = (int)f;
	}
	out->final_state = fixture_sim_hash(&(app->sim));
	out->updates = app->updates;
	out->renders = app->renders;
	abyssal_engine_destroy_graphics_pipeline(engine, app->pipeline);
	abyssal_engine_destroy(engine);
	free(gpu);
	free(app);
}

static void test_modes_equivalent(int* failures)
{
	frame_script* script = (frame_script*)malloc(sizeof(frame_script));
	run_result* a = (run_result*)malloc(sizeof(run_result));
	run_result* b = (run_result*)malloc(sizeof(run_result));
	run_result* wrong = (run_result*)malloc(sizeof(run_result));
	uint32_t f = 0;
	script_build(script);
	run(script, RUN_ENGINE_DRIVEN, a, failures);
	run(script, RUN_APP_DRIVEN, b, failures);
	run(script, RUN_APP_DRIVEN_WRONG, wrong, failures);

	/* The script exercises what it must */
	printf("  engine-driven: %u updates, %u renders, %u rendered, skips none=%u no_surface=%u minimized=%u recreated=%u error=%u, quit at %d\n",
	       a->updates, a->renders, a->rendered, a->skips[ABYSSAL_FRAME_RENDERED], a->skips[ABYSSAL_FRAME_SKIP_NO_SURFACE],
	       a->skips[ABYSSAL_FRAME_SKIP_MINIMIZED], a->skips[ABYSSAL_FRAME_SKIP_SWAPCHAIN_RECREATED], a->skips[ABYSSAL_FRAME_SKIP_ERROR], a->quit_frame);
	CHECK(400u < a->rendered && a->renders == a->rendered, "most frames rendered, one render callback per rendered frame");
	CHECK(0u < a->skips[ABYSSAL_FRAME_SKIP_MINIMIZED] && 0u < a->skips[ABYSSAL_FRAME_SKIP_NO_SURFACE]
	      && 1u == a->skips[ABYSSAL_FRAME_SKIP_SWAPCHAIN_RECREATED] && 1u == a->skips[ABYSSAL_FRAME_SKIP_ERROR], "every skip reason happens");
	CHECK(a->updates > FRAMES / 2u, "steps simulated");
	CHECK((int)(FRAMES - 10u) <= a->quit_frame, "Escape in the script requests quit");
	CHECK(GRAPHICS_SURFACE_EXCEPTION == a->status[350], "the injected acquire error is the frame status");
	uint32_t stepped_dropped = 0;
	for(f = 0; f < FRAMES; f++)
		stepped_dropped += a->stats[f].steps_dropped;
	CHECK(0u < stepped_dropped, "the long gap hits the catch-up clamp");

	/* Equivalence, frame by frame */
	uint32_t gpu_diff = 0, app_diff = 0, stats_diff = 0, status_diff = 0;
	for(f = 0; f < FRAMES; f++)
	{
		gpu_diff += (a->gpu_hash[f] != b->gpu_hash[f]);
		app_diff += (a->app_hash[f] != b->app_hash[f]);
		stats_diff += (0 != memcmp(&(a->stats[f]), &(b->stats[f]), sizeof(abyssal_engine_frame_stats)));
		status_diff += (a->status[f] != b->status[f]);
	}
	printf("  differences engine-driven vs application-driven: gpu %u, app %u, stats %u, status %u\n", gpu_diff, app_diff, stats_diff, status_diff);
	CHECK(0u == gpu_diff, "identical backend trace on every frame");
	CHECK(0u == app_diff, "identical application calls on every frame");
	CHECK(0u == stats_diff, "byte-identical frame statistics on every frame");
	CHECK(0u == status_diff, "identical frame statuses");
	CHECK(a->final_state == b->final_state && a->updates == b->updates && a->renders == b->renders, "same final simulation state");

	/* Negative control: inputs given to every step must change the result */
	uint32_t wrong_diff = 0;
	for(f = 0; f < FRAMES; f++)
		wrong_diff += (uint32_t)(a->app_hash[f] != wrong->app_hash[f]) + (uint32_t)(a->gpu_hash[f] != wrong->gpu_hash[f]);
	printf("  negative control (inputs on every step): %u differing frame hashes\n", wrong_diff);
	CHECK(0u < wrong_diff && a->final_state != wrong->final_state, "the comparison detects a wrong loop");
	free(script);
	free(a);
	free(b);
	free(wrong);
	printf("  ok engine-driven == application-driven (%u frames)\n", FRAMES);
}

int main(void)
{
	int failure_count = 0;
	int* failures = &failure_count;
	printf("Abyssal Engine frame mode equivalence tests (fake renderer)\n");
	test_modes_equivalent(failures);
	if(0 != failure_count)
	{
		printf("%d failure(s)\n", failure_count);
		return 1;
	}
	printf("All frame mode equivalence tests passed\n");
	return 0;
}
