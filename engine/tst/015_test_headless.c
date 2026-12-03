/**
 * @file    015_test_headless.c
 * @brief   Headless frame-loop tests of the public engine API (api/engine.h).
 *
 * @details No surface, no Vulkan, no GLFW: the host is zeroed (no
 *          vk_create_surface) except for a present callback that counts calls.
 *          Covers the fixed-timestep accounting of abyssal_engine_frame (first
 *          frame, 60 Hz cadence, long gap clamp, clock going backwards), quit
 *          requests (ESCAPE applied by the application's update through
 *          abyssal_engine_request_quit, EV_QUIT), surface events without a
 *          surface, rendered/has_surface flags and skip reason, and input
 *          delivered in a 0-step frame. The application is the test fixture
 *          simulation (tst/fixture/test_simulation.c) behind config.app: since
 *          API v10 the engine has no simulation of its own. Also: a headless
 *          create without application nor pipeline works.
 *          Every engine uses a counting host allocator: create makes exactly
 *          one allocation (the central state), headless frames allocate
 *          nothing, destroy releases every byte (leak tracking at teardown).
 *
 *          Timeline note: the default step is 16 666 667 ns; 61 frames at
 *          k * step (k = 0..60) span 60 steps, i.e. one second at 60 Hz. The
 *          first frame re-bases the clock and runs no step.
 *
 * @par Français
 *          Tests de la boucle de frame headless : pas fixes, saut de temps
 *          (clamp), horloge qui recule, demandes de sortie (ESCAPE, EV_QUIT),
 *          événements de surface sans surface, drapeaux rendered/has_surface,
 *          entrées reçues dans une frame à 0 pas ; l'application est la
 *          simulation de la fixture de test (config.app).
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

#define HL_STEP_NS 16666667ull

typedef struct headless_counters
{
	int presents;          /* host.present calls, must stay 0 */
	int rendered_frames;   /* frames reporting rendered != 0, must stay 0 */
	int surface_frames;    /* frames reporting has_surface != 0, must stay 0 */
	int not_headless_skips;/* frames not reported ABYSSAL_FRAME_SKIP_HEADLESS, must stay 0 */
	unsigned allocations;  /* host allocator: allocate calls */
	unsigned live_blocks;  /* host allocator: blocks not released yet */
	size_t live_bytes;     /* host allocator: bytes not released yet */
} headless_counters;

#define CHECK(cond, msg) do { if(!(cond)) { fprintf(stderr, "  FAIL %s (%s:%d)\n", msg, __FILE__, __LINE__); (*failures)++; } } while(0)

static void* count_allocate(void* user, size_t size, size_t alignment)
{
	headless_counters* counters = (headless_counters*)user;
	void* pointer = NULL;
	counters->allocations++;
	if(alignment > _Alignof(max_align_t))
		return NULL;
	pointer = malloc(size);
	if(NULL != pointer)
	{
		counters->live_blocks++;
		counters->live_bytes += size;
	}
	return pointer;
}

static void count_release(void* user, void* pointer, size_t size, size_t alignment)
{
	headless_counters* counters = (headless_counters*)user;
	(void)alignment;
	counters->live_blocks--;
	counters->live_bytes -= size;
	free(pointer);
}

/** Application behind config.app: the fixture simulation; Escape requests quit. */
typedef struct hl_app
{
	fixture_sim sim;
	abyssal_engine_app callbacks;
	uint32_t updates;
} hl_app;

static void hl_update(void* user, abyssal_engine* engine, const abyssal_engine_step_info* step)
{
	hl_app* app = (hl_app*)user;
	app->updates++;
	fixture_sim_step(&(app->sim), step->inputs, step->input_count);
	if(app->sim.exit_requested)
		abyssal_engine_request_quit(engine);
}

static abyssal_engine_app* hl_app_init(hl_app* app)
{
	memset(app, 0, sizeof(*app));
	fixture_sim_init(&(app->sim), HL_STEP_NS);
	app->callbacks.user = app;
	app->callbacks.update = hl_update;
	return &(app->callbacks);
}

/** Config with the 60 Hz step and the counting allocator. */
static void headless_config(abyssal_engine_config* config, headless_counters* counters)
{
	abyssal_engine_config_init(config);
	config->sim_step_ns = HL_STEP_NS;
	config->allocator.user = counters;
	config->allocator.allocate = count_allocate;
	config->allocator.release = count_release;
}

static void count_present(void* user)
{
	headless_counters* counters = (headless_counters*)user;
	counters->presents++;
}

/** Headless host: everything zero except the present counter. */
static void headless_host(abyssal_engine_host* host, headless_counters* counters)
{
	memset(host, 0, sizeof(*host));
	host->user = counters;
	host->present = count_present;
}

/** Create an engine with the 60 Hz step running app (may be NULL): exactly one host allocation (the central state). */
static abyssal_engine* create_headless(int* failures, headless_counters* counters, hl_app* app)
{
	abyssal_engine_host host;
	abyssal_engine_config config;
	abyssal_engine* engine = NULL;
	const unsigned allocations = counters->allocations;
	const unsigned live = counters->live_blocks;
	headless_host(&host, counters);
	headless_config(&config, counters);
	config.app = (NULL != app) ? hl_app_init(app) : NULL;
	CHECK(RETURN_SUCCESS == abyssal_engine_create(&host, &config, &engine) && NULL != engine,
	      "create headless engine");
	CHECK(allocations + 1u == counters->allocations && live + 1u == counters->live_blocks,
	      "create: one host allocation (the central state)");
	return engine;
}

/** Destroy and check that the engine released every host byte (no frame allocated). */
static void destroy_headless(abyssal_engine* engine, int* failures, headless_counters* counters)
{
	const unsigned allocations = counters->allocations;
	const unsigned live = counters->live_blocks;
	abyssal_engine_destroy(engine);
	CHECK(allocations == counters->allocations, "destroy allocates nothing");
	CHECK(NULL == engine || live == counters->live_blocks + 1u, "destroy releases the central state");
}

/** Frame + invariants that hold for every headless frame. */
static abyssal_engine_status run_frame(abyssal_engine* engine, uint64_t now_ns,
                                       const abyssal_engine_event* events, uint32_t count,
                                       abyssal_engine_frame_stats* stats,
                                       headless_counters* counters)
{
	abyssal_engine_status status = abyssal_engine_frame(engine, now_ns, events, count, stats, sizeof(*stats));
	if(0 != stats->rendered)
		counters->rendered_frames++;
	if(0 != stats->has_surface)
		counters->surface_frames++;
	if(ABYSSAL_FRAME_SKIP_HEADLESS != stats->skip_reason)
		counters->not_headless_skips++;
	return status;
}

static abyssal_engine_event key_event(uint32_t type, uint32_t key, uint32_t repeat)
{
	abyssal_engine_event ev;
	memset(&ev, 0, sizeof(ev));
	ev.type = type;
	ev.data.key.key = key;
	ev.data.key.repeat = repeat;
	return ev;
}

static abyssal_engine_event simple_event(uint32_t type)
{
	abyssal_engine_event ev;
	memset(&ev, 0, sizeof(ev));
	ev.type = type;
	return ev;
}

/** First frame runs 0 steps; alpha stays in [0, 1). */
static void test_first_frame_no_steps(int* failures, headless_counters* counters)
{
	abyssal_engine* e = create_headless(failures, counters, NULL);
	abyssal_engine_frame_stats st;
	abyssal_engine_status status = run_frame(e, 123456789ull, NULL, 0, &st, counters);
	CHECK(RETURN_SUCCESS == status, "first frame success");
	CHECK(0 == st.steps && 0 == st.steps_dropped, "first frame runs 0 steps");
	CHECK(0 == st.frame_dt_ns && 0 == st.frame_index, "first frame dt 0, index 0");
	destroy_headless(e, failures, counters);
	printf("  ok first frame: 0 steps\n");
}

/** 61 frames at k * step (k = 0..60): 60 steps in total (one second at 60 Hz). */
static void test_sixty_hz_cadence(int* failures, headless_counters* counters)
{
	abyssal_engine* e = create_headless(failures, counters, NULL);
	abyssal_engine_frame_stats st;
	uint32_t total_steps = 0;
	uint32_t k = 0;
	int alpha_ok = 1;
	for(k = 0; k <= 60; k++)
	{
		abyssal_engine_status status = run_frame(e, (uint64_t)k * HL_STEP_NS, NULL, 0, &st, counters);
		CHECK(RETURN_SUCCESS == status, "60 Hz frame success");
		total_steps += st.steps;
		if(!(st.alpha >= 0.0f && st.alpha < 1.0f))
			alpha_ok = 0;
	}
	CHECK(60 == total_steps, "61 frames at 60 Hz => 60 steps");
	CHECK(alpha_ok, "alpha in [0, 1) every frame");
	CHECK(60 == st.frame_index, "frame_index counts the 61 calls (last = 60)");
	destroy_headless(e, failures, counters);
	printf("  ok 60 Hz cadence: %u steps over 61 frames\n", total_steps);
}

/** A 1 s gap in one frame: clamp to max_steps (5), the rest is dropped. */
static void test_long_gap_clamp(int* failures, headless_counters* counters)
{
	abyssal_engine* e = create_headless(failures, counters, NULL);
	abyssal_engine_frame_stats st;
	run_frame(e, 0, NULL, 0, &st, counters);
	run_frame(e, 1000000000ull, NULL, 0, &st, counters);
	CHECK(5 == st.steps, "1 s gap => 5 steps (clamp)");
	CHECK(st.steps_dropped >= 54, "1 s gap => steps_dropped >= 54");
	CHECK(st.alpha >= 0.0f && st.alpha < 1.0f, "alpha in [0, 1) after gap");
	printf("  ok long gap: steps %u, dropped %u\n", st.steps, st.steps_dropped);
	destroy_headless(e, failures, counters);
}

/** Clock going backwards: no crash, no step, the engine keeps working. */
static void test_clock_backwards(int* failures, headless_counters* counters)
{
	abyssal_engine* e = create_headless(failures, counters, NULL);
	abyssal_engine_frame_stats st;
	abyssal_engine_status status;
	run_frame(e, 0, NULL, 0, &st, counters);
	run_frame(e, 10 * HL_STEP_NS, NULL, 0, &st, counters);
	status = run_frame(e, 2 * HL_STEP_NS, NULL, 0, &st, counters);
	CHECK(RETURN_SUCCESS == status, "backwards frame success");
	CHECK(0 == st.steps && 0 == st.frame_dt_ns, "backwards frame: 0 steps, dt 0");
	status = run_frame(e, 20 * HL_STEP_NS, NULL, 0, &st, counters);
	CHECK(RETURN_SUCCESS == status && st.steps > 0, "frames after backwards clock step again");
	destroy_headless(e, failures, counters);
	printf("  ok clock backwards: no crash, 0 steps\n");
}

/** ESCAPE is applied in a step: quit_requested in the frame where the step runs. */
static void test_escape_quit(int* failures, headless_counters* counters)
{
	hl_app app;
	abyssal_engine* e = create_headless(failures, counters, &app);
	abyssal_engine_frame_stats st;
	abyssal_engine_event esc = key_event(ABYSSAL_EV_KEY_DOWN, ABYSSAL_KEY_ESCAPE, 0);
	run_frame(e, 0, NULL, 0, &st, counters);
	/* A frame without a step keeps the event pending: no quit yet */
	run_frame(e, 1, &esc, 1, &st, counters);
	CHECK(0 == st.steps && 0 == st.quit_requested, "ESCAPE in a 0-step frame: not yet quit");
	/* Next step consumes the pending ESCAPE */
	run_frame(e, 1 + HL_STEP_NS, NULL, 0, &st, counters);
	CHECK(1 == st.steps && 1 == st.quit_requested, "ESCAPE applied in the step => quit_requested");
	CHECK(1u == app.updates && 1 == app.sim.exit_requested, "the application update saw ESCAPE");
	destroy_headless(e, failures, counters);

	e = create_headless(failures, counters, &app);
	run_frame(e, 0, NULL, 0, &st, counters);
	run_frame(e, HL_STEP_NS, &esc, 1, &st, counters);
	CHECK(1 == st.steps && 1 == st.quit_requested, "ESCAPE with a step in the same frame => quit_requested");
	destroy_headless(e, failures, counters);
	printf("  ok ESCAPE quit\n");
}

/** EV_QUIT: quit_requested in the same frame, even with 0 steps. */
static void test_quit_event(int* failures, headless_counters* counters)
{
	abyssal_engine* e = create_headless(failures, counters, NULL);
	abyssal_engine_frame_stats st;
	abyssal_engine_event quit = simple_event(ABYSSAL_EV_QUIT);
	run_frame(e, 0, NULL, 0, &st, counters);
	run_frame(e, 1, &quit, 1, &st, counters);
	CHECK(0 == st.steps, "EV_QUIT frame with 0 steps");
	CHECK(1 == st.quit_requested, "EV_QUIT => quit_requested immediately");
	destroy_headless(e, failures, counters);
	printf("  ok EV_QUIT\n");
}

/** SURFACE_CREATED on a headless host fails cleanly; the engine keeps running. */
static void test_surface_created_headless(int* failures, headless_counters* counters)
{
	abyssal_engine* e = create_headless(failures, counters, NULL);
	abyssal_engine_frame_stats st;
	abyssal_engine_event surf = simple_event(ABYSSAL_EV_SURFACE_CREATED);
	abyssal_engine_status status;
	surf.data.surface.width_px = 800;
	surf.data.surface.height_px = 600;
	run_frame(e, 0, NULL, 0, &st, counters);
	status = run_frame(e, HL_STEP_NS, &surf, 1, &st, counters);
	CHECK(RETURN_SUCCESS != status, "SURFACE_CREATED on headless: non-success status");
	CHECK(RETURN_SUCCESS != abyssal_engine_last_error(e).code, "last_error set by SURFACE_CREATED");
	CHECK(0 == st.has_surface && 0 == st.rendered, "headless failed surface: no surface, nothing rendered");
	status = run_frame(e, 2 * HL_STEP_NS, NULL, 0, &st, counters);
	CHECK(RETURN_SUCCESS == status, "later frame succeeds after failed SURFACE_CREATED");
	CHECK(1 == st.steps, "later frame still steps");
	destroy_headless(e, failures, counters);
	printf("  ok SURFACE_CREATED headless: non-success, later frames succeed\n");
}

/** API v16: LOST getter and accounting anomaly counters on a headless host (no device: never LOST, all 0). */
static void test_device_lost_headless(int* failures, headless_counters* counters)
{
	abyssal_engine* e = create_headless(failures, counters, NULL);
	abyssal_engine_frame_stats st;
	abyssal_engine_memory_stats mem;
	uint8_t lost = 7u;
	CHECK(RETURN_SUCCESS == abyssal_engine_get_device_lost(e, &lost) && 0u == lost, "get_device_lost before any frame: 0");
	run_frame(e, 0, NULL, 0, &st, counters);
	run_frame(e, HL_STEP_NS, NULL, 0, &st, counters);
	lost = 7u;
	CHECK(RETURN_SUCCESS == abyssal_engine_get_device_lost(e, &lost) && 0u == lost, "get_device_lost headless: 0");
	CHECK(NULL_POINTER_EXCEPTION == abyssal_engine_get_device_lost(e, NULL), "get_device_lost NULL lost");
	lost = 7u;
	CHECK(NULL_POINTER_EXCEPTION == abyssal_engine_get_device_lost(NULL, &lost) && 7u == lost, "get_device_lost NULL engine, lost untouched");
	memset(&mem, 0xA5, sizeof(mem));
	CHECK(RETURN_SUCCESS == abyssal_engine_get_memory_stats(e, &mem, sizeof(mem)), "memory stats");
	CHECK(0u == mem.over_release_count && 0u == mem.over_release_bytes && 0u == mem.retire_underflow_count
	      && 0u == mem.retire_underflow_bytes, "accounting anomaly counters 0 (API v16)");
	destroy_headless(e, failures, counters);
	printf("  ok device lost getter and anomaly counters (headless)\n");
}

/** Input sent in a 0-step frame takes effect after the next step. */
static void test_input_deferred_to_next_step(int* failures, headless_counters* counters)
{
	abyssal_engine *a, *b, *c;
	abyssal_engine_frame_stats st;
	abyssal_engine_event right = key_event(ABYSSAL_EV_KEY_DOWN, ABYSSAL_KEY_RIGHT, 0);
	uint64_t ha, hc;

	hl_app* apps = (hl_app*)calloc(3u, sizeof(hl_app));
	a = create_headless(failures, counters, &(apps[0]));
	b = create_headless(failures, counters, &(apps[1]));
	c = create_headless(failures, counters, &(apps[2]));

	/* A: key in a 0-step frame (now=1 < step after the first frame) */
	run_frame(a, 0, NULL, 0, &st, counters);
	run_frame(a, 1, &right, 1, &st, counters);
	CHECK(0 == st.steps, "A: key frame runs 0 steps");
	ha = fixture_sim_hash(&(apps[0].sim));
	/* C: same timeline without any input */
	run_frame(c, 0, NULL, 0, &st, counters);
	run_frame(c, 1, NULL, 0, &st, counters);
	hc = fixture_sim_hash(&(apps[2].sim));
	CHECK(ha == hc, "0-step frame with input leaves the state unchanged");

	/* B: no input in the 0-step frame, the key arrives with the next step */
	run_frame(b, 0, NULL, 0, &st, counters);
	run_frame(b, 1, NULL, 0, &st, counters);
	run_frame(a, 1 + HL_STEP_NS, NULL, 0, &st, counters);
	run_frame(b, 1 + HL_STEP_NS, &right, 1, &st, counters);
	/* The key was taken from A's pending queue on this step; B got it in its step */
	CHECK(1 == st.steps, "step frame after pending input");
	CHECK(fixture_sim_hash(&(apps[0].sim)) == fixture_sim_hash(&(apps[1].sim)),
	      "pending input applied at the next step (same as input given to that step)");
	run_frame(c, 1 + HL_STEP_NS, NULL, 0, &st, counters);
	CHECK(fixture_sim_hash(&(apps[2].sim)) != fixture_sim_hash(&(apps[0].sim)), "input has an effect on the state");

	destroy_headless(a, failures, counters);
	destroy_headless(b, failures, counters);
	destroy_headless(c, failures, counters);
	free(apps);
	printf("  ok input in 0-step frame applies at the next step\n");
}

/** Headless create with the default config (no application, no pipeline) must succeed and run frames. */
static void test_headless_without_shaders(int* failures, headless_counters* counters)
{
	abyssal_engine_host host;
	abyssal_engine_config config;
	abyssal_engine* engine = NULL;
	abyssal_engine_frame_stats st;
	headless_host(&host, counters);
	headless_config(&config, counters);
	CHECK(NULL == config.app, "default config has no application");
	CHECK(RETURN_SUCCESS == abyssal_engine_create(&host, &config, &engine) && NULL != engine,
	      "headless create without application");
	CHECK(RETURN_SUCCESS == abyssal_engine_frame(engine, 0, NULL, 0, &st, sizeof(st)), "headless frame without application");
	CHECK(RETURN_SUCCESS == abyssal_engine_frame(engine, HL_STEP_NS, NULL, 0, &st, sizeof(st)) && 1u == st.steps, "steps without application");
	CHECK(0 == counters->presents, "no present (headless)");
	destroy_headless(engine, failures, counters);
	printf("  ok headless create without application\n");
}

int main(void)
{
	int failure_count = 0;
	int* failures = &failure_count;
	headless_counters counters = {0};

	printf("Abyssal Engine headless tests\n");
	test_headless_without_shaders(failures, &counters);
	test_first_frame_no_steps(failures, &counters);
	test_sixty_hz_cadence(failures, &counters);
	test_long_gap_clamp(failures, &counters);
	test_clock_backwards(failures, &counters);
	test_escape_quit(failures, &counters);
	test_quit_event(failures, &counters);
	test_surface_created_headless(failures, &counters);
	test_device_lost_headless(failures, &counters);
	test_input_deferred_to_next_step(failures, &counters);
	CHECK(0 == counters.presents, "present callback never called (headless)");
	CHECK(0 == counters.rendered_frames, "rendered == 0 in every frame");
	CHECK(0 == counters.surface_frames, "has_surface == 0 in every frame");
	CHECK(0 == counters.not_headless_skips, "every frame reported ABYSSAL_FRAME_SKIP_HEADLESS");
	CHECK(0u == counters.live_blocks && 0u == counters.live_bytes, "every host allocation released (no leak)");
	printf("  host allocations %u, all released\n", counters.allocations);
	if(0 != failure_count)
	{
		printf("%d failure(s)\n", failure_count);
		return 1;
	}
	printf("All headless tests passed\n");
	return 0;
}
