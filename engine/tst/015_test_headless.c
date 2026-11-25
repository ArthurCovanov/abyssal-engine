/**
 * @file    015_test_headless.c
 * @brief   Headless frame-loop tests of the public engine API (api/engine.h).
 *
 * @details No surface, no Vulkan, no GLFW: the host is zeroed (no
 *          vk_create_surface) except for a present callback that counts calls.
 *          Covers the fixed-timestep accounting of abyssal_engine_frame (first
 *          frame, 60 Hz cadence, long gap clamp, clock going backwards), quit
 *          requests (ESCAPE, EV_QUIT), surface events without a surface,
 *          rendered/has_surface flags, and input delivered in a 0-step frame.
 *          Also: a headless create with no shaders (config_init default) works.
 *
 *          Timeline note: the default step is 16 666 667 ns; 61 frames at
 *          k * step (k = 0..60) span 60 steps, i.e. one second at 60 Hz. The
 *          first frame re-bases the clock and runs no step.
 *
 * @par Français
 *          Tests de la boucle de frame headless : pas fixes, saut de temps
 *          (clamp), horloge qui recule, demandes de sortie (ESCAPE, EV_QUIT),
 *          événements de surface sans surface, drapeaux rendered/has_surface,
 *          entrées reçues dans une frame à 0 pas.
 *
 * @note    Abyssal Engine
 */

#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "engine.h"

#define HL_STEP_NS 16666667ull

static int failures = 0;
static int g_presents = 0;          /* host.present calls, must stay 0 */
static int g_rendered_frames = 0;   /* frames reporting rendered != 0, must stay 0 */
static int g_surface_frames = 0;    /* frames reporting has_surface != 0, must stay 0 */

#define CHECK(cond, msg) do { if(!(cond)) { fprintf(stderr, "  FAIL %s (%s:%d)\n", msg, __FILE__, __LINE__); failures++; } } while(0)

static void count_present(void* user)
{
	(void)user;
	g_presents++;
}

/** Headless host: everything zero except the present counter. */
static void headless_host(abyssal_engine_host* host)
{
	memset(host, 0, sizeof(*host));
	host->present = count_present;
}

/** Create an engine with the 60 Hz step; the block is returned to free after destroy. */
static abyssal_engine* create_headless(void** block_out)
{
	abyssal_engine_host host;
	abyssal_engine_config config;
	abyssal_engine_memory_req req;
	abyssal_engine_memory memory;
	abyssal_engine* engine = NULL;
	headless_host(&host);
	abyssal_engine_config_init(&config);
	config.sim_step_ns = HL_STEP_NS;
	req = abyssal_engine_query_memory(&config);
	*block_out = malloc(req.size);
	memory.base = *block_out;
	memory.size = req.size;
	CHECK(NULL != *block_out, "malloc engine block");
	CHECK(RETURN_SUCCESS == abyssal_engine_create(&host, &config, &memory, &engine) && NULL != engine,
	      "create headless engine");
	return engine;
}

static void destroy_headless(abyssal_engine* engine, void* block)
{
	abyssal_engine_destroy(engine);
	free(block);
}

/** Frame + invariants that hold for every headless frame. */
static abyssal_engine_status run_frame(abyssal_engine* engine, uint64_t now_ns,
                                       const abyssal_engine_event* events, uint32_t count,
                                       abyssal_engine_frame_stats* stats)
{
	abyssal_engine_status status = abyssal_engine_frame(engine, now_ns, events, count, stats);
	if(0 != stats->rendered)
		g_rendered_frames++;
	if(0 != stats->has_surface)
		g_surface_frames++;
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
static void test_first_frame_no_steps(void)
{
	void* block = NULL;
	abyssal_engine* e = create_headless(&block);
	abyssal_engine_frame_stats st;
	abyssal_engine_status status = run_frame(e, 123456789ull, NULL, 0, &st);
	CHECK(RETURN_SUCCESS == status, "first frame success");
	CHECK(0 == st.steps && 0 == st.steps_dropped, "first frame runs 0 steps");
	CHECK(0 == st.frame_dt_ns && 0 == st.frame_index, "first frame dt 0, index 0");
	destroy_headless(e, block);
	printf("  ok first frame: 0 steps\n");
}

/** 61 frames at k * step (k = 0..60): 60 steps in total (one second at 60 Hz). */
static void test_sixty_hz_cadence(void)
{
	void* block = NULL;
	abyssal_engine* e = create_headless(&block);
	abyssal_engine_frame_stats st;
	uint32_t total_steps = 0;
	uint32_t k = 0;
	int alpha_ok = 1;
	for(k = 0; k <= 60; k++)
	{
		abyssal_engine_status status = run_frame(e, (uint64_t)k * HL_STEP_NS, NULL, 0, &st);
		CHECK(RETURN_SUCCESS == status, "60 Hz frame success");
		total_steps += st.steps;
		if(!(st.alpha >= 0.0f && st.alpha < 1.0f))
			alpha_ok = 0;
	}
	CHECK(60 == total_steps, "61 frames at 60 Hz => 60 steps");
	CHECK(alpha_ok, "alpha in [0, 1) every frame");
	CHECK(60 == st.frame_index, "frame_index counts the 61 calls (last = 60)");
	destroy_headless(e, block);
	printf("  ok 60 Hz cadence: %u steps over 61 frames\n", total_steps);
}

/** A 1 s gap in one frame: clamp to max_steps (5), the rest is dropped. */
static void test_long_gap_clamp(void)
{
	void* block = NULL;
	abyssal_engine* e = create_headless(&block);
	abyssal_engine_frame_stats st;
	run_frame(e, 0, NULL, 0, &st);
	run_frame(e, 1000000000ull, NULL, 0, &st);
	CHECK(5 == st.steps, "1 s gap => 5 steps (clamp)");
	CHECK(st.steps_dropped >= 54, "1 s gap => steps_dropped >= 54");
	CHECK(st.alpha >= 0.0f && st.alpha < 1.0f, "alpha in [0, 1) after gap");
	printf("  ok long gap: steps %u, dropped %u\n", st.steps, st.steps_dropped);
	destroy_headless(e, block);
}

/** Clock going backwards: no crash, no step, the engine keeps working. */
static void test_clock_backwards(void)
{
	void* block = NULL;
	abyssal_engine* e = create_headless(&block);
	abyssal_engine_frame_stats st;
	abyssal_engine_status status;
	run_frame(e, 0, NULL, 0, &st);
	run_frame(e, 10 * HL_STEP_NS, NULL, 0, &st);
	status = run_frame(e, 2 * HL_STEP_NS, NULL, 0, &st);
	CHECK(RETURN_SUCCESS == status, "backwards frame success");
	CHECK(0 == st.steps && 0 == st.frame_dt_ns, "backwards frame: 0 steps, dt 0");
	status = run_frame(e, 20 * HL_STEP_NS, NULL, 0, &st);
	CHECK(RETURN_SUCCESS == status && st.steps > 0, "frames after backwards clock step again");
	destroy_headless(e, block);
	printf("  ok clock backwards: no crash, 0 steps\n");
}

/** ESCAPE is applied in a step: quit_requested in the frame where the step runs. */
static void test_escape_quit(void)
{
	void* block = NULL;
	abyssal_engine* e = create_headless(&block);
	abyssal_engine_frame_stats st;
	abyssal_engine_event esc = key_event(ABYSSAL_EV_KEY_DOWN, ABYSSAL_KEY_ESCAPE, 0);
	run_frame(e, 0, NULL, 0, &st);
	/* A frame without a step keeps the event pending: no quit yet */
	run_frame(e, 1, &esc, 1, &st);
	CHECK(0 == st.steps && 0 == st.quit_requested, "ESCAPE in a 0-step frame: not yet quit");
	/* Next step consumes the pending ESCAPE */
	run_frame(e, 1 + HL_STEP_NS, NULL, 0, &st);
	CHECK(1 == st.steps && 1 == st.quit_requested, "ESCAPE applied in the step => quit_requested");
	destroy_headless(e, block);

	e = create_headless(&block);
	run_frame(e, 0, NULL, 0, &st);
	run_frame(e, HL_STEP_NS, &esc, 1, &st);
	CHECK(1 == st.steps && 1 == st.quit_requested, "ESCAPE with a step in the same frame => quit_requested");
	destroy_headless(e, block);
	printf("  ok ESCAPE quit\n");
}

/** EV_QUIT: quit_requested in the same frame, even with 0 steps. */
static void test_quit_event(void)
{
	void* block = NULL;
	abyssal_engine* e = create_headless(&block);
	abyssal_engine_frame_stats st;
	abyssal_engine_event quit = simple_event(ABYSSAL_EV_QUIT);
	run_frame(e, 0, NULL, 0, &st);
	run_frame(e, 1, &quit, 1, &st);
	CHECK(0 == st.steps, "EV_QUIT frame with 0 steps");
	CHECK(1 == st.quit_requested, "EV_QUIT => quit_requested immediately");
	destroy_headless(e, block);
	printf("  ok EV_QUIT\n");
}

/** SURFACE_CREATED on a headless host fails cleanly; the engine keeps running. */
static void test_surface_created_headless(void)
{
	void* block = NULL;
	abyssal_engine* e = create_headless(&block);
	abyssal_engine_frame_stats st;
	abyssal_engine_event surf = simple_event(ABYSSAL_EV_SURFACE_CREATED);
	abyssal_engine_status status;
	surf.data.surface.width_px = 800;
	surf.data.surface.height_px = 600;
	run_frame(e, 0, NULL, 0, &st);
	status = run_frame(e, HL_STEP_NS, &surf, 1, &st);
	CHECK(RETURN_SUCCESS != status, "SURFACE_CREATED on headless: non-success status");
	CHECK(RETURN_SUCCESS != abyssal_engine_last_error(e).code, "last_error set by SURFACE_CREATED");
	CHECK(0 == st.has_surface && 0 == st.rendered, "headless failed surface: no surface, nothing rendered");
	status = run_frame(e, 2 * HL_STEP_NS, NULL, 0, &st);
	CHECK(RETURN_SUCCESS == status, "later frame succeeds after failed SURFACE_CREATED");
	CHECK(1 == st.steps, "later frame still steps");
	destroy_headless(e, block);
	printf("  ok SURFACE_CREATED headless: non-success, later frames succeed\n");
}

/** Input sent in a 0-step frame takes effect after the next step. */
static void test_input_deferred_to_next_step(void)
{
	void *ba = NULL, *bb = NULL, *bc = NULL;
	abyssal_engine *a, *b, *c;
	abyssal_engine_frame_stats st;
	abyssal_engine_event right = key_event(ABYSSAL_EV_KEY_DOWN, ABYSSAL_KEY_RIGHT, 0);
	uint64_t ha, hc;

	a = create_headless(&ba);
	b = create_headless(&bb);
	c = create_headless(&bc);

	/* A: key in a 0-step frame (now=1 < step after the first frame) */
	run_frame(a, 0, NULL, 0, &st);
	run_frame(a, 1, &right, 1, &st);
	CHECK(0 == st.steps, "A: key frame runs 0 steps");
	ha = abyssal_engine_state_hash(a);
	/* C: same timeline without any input */
	run_frame(c, 0, NULL, 0, &st);
	run_frame(c, 1, NULL, 0, &st);
	hc = abyssal_engine_state_hash(c);
	CHECK(ha == hc, "0-step frame with input leaves the state unchanged");

	/* B: no input in the 0-step frame, the key arrives with the next step */
	run_frame(b, 0, NULL, 0, &st);
	run_frame(b, 1, NULL, 0, &st);
	run_frame(a, 1 + HL_STEP_NS, NULL, 0, &st);
	run_frame(b, 1 + HL_STEP_NS, &right, 1, &st);
	/* The key was taken from A's pending queue on this step; B got it in its step */
	CHECK(1 == st.steps, "step frame after pending input");
	CHECK(abyssal_engine_state_hash(a) == abyssal_engine_state_hash(b),
	      "pending input applied at the next step (same as input given to that step)");
	run_frame(c, 1 + HL_STEP_NS, NULL, 0, &st);
	CHECK(abyssal_engine_state_hash(c) != abyssal_engine_state_hash(a), "input has an effect on the state");

	destroy_headless(a, ba);
	destroy_headless(b, bb);
	destroy_headless(c, bc);
	printf("  ok input in 0-step frame applies at the next step\n");
}

/** Headless create with the default config (no shaders) must succeed and run frames. */
static void test_headless_without_shaders(void)
{
	abyssal_engine_host host;
	abyssal_engine_config config;
	abyssal_engine_memory_req req;
	abyssal_engine_memory memory;
	abyssal_engine* engine = NULL;
	abyssal_engine_frame_stats st;
	void* block = NULL;
	headless_host(&host);
	abyssal_engine_config_init(&config);
	CHECK(NULL == config.shaders.vertex.code && NULL == config.shaders.fragment.code, "default config has no shaders");
	req = abyssal_engine_query_memory(&config);
	block = malloc(req.size);
	CHECK(NULL != block, "malloc no-shader block");
	memory.base = block;
	memory.size = req.size;
	CHECK(RETURN_SUCCESS == abyssal_engine_create(&host, &config, &memory, &engine) && NULL != engine,
	      "headless create without shaders");
	CHECK(RETURN_SUCCESS == abyssal_engine_frame(engine, 0, NULL, 0, &st), "headless frame without shaders");
	CHECK(0 == g_presents, "no present without shaders (headless)");
	destroy_headless(engine, block);
	printf("  ok headless create without shaders\n");
}

int main(void)
{
	printf("Abyssal Engine headless tests\n");
	test_headless_without_shaders();
	test_first_frame_no_steps();
	test_sixty_hz_cadence();
	test_long_gap_clamp();
	test_clock_backwards();
	test_escape_quit();
	test_quit_event();
	test_surface_created_headless();
	test_input_deferred_to_next_step();
	CHECK(0 == g_presents, "present callback never called (headless)");
	CHECK(0 == g_rendered_frames, "rendered == 0 in every frame");
	CHECK(0 == g_surface_frames, "has_surface == 0 in every frame");
	if(0 != failures)
	{
		printf("%d failure(s)\n", failures);
		return 1;
	}
	printf("All headless tests passed\n");
	return 0;
}
