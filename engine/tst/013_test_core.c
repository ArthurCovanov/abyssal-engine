/**
 * @file    013_test_core.c
 * @brief   Headless unit tests of the engine core blocks.
 *
 * @details Plain C, no window, no GPU, no libm. Links only the engine core
 *          sources: core/timing.c (fixed-step accumulator), events/event_queue.c
 *          (pending input queue), memory/arena.c (linear arena),
 *          simulation/sim_state.c (demo step) and simulation/render_extract.c
 *          (angle interpolation). Covers the first-frame and clamp rules, the
 *          non-monotonic clock re-base, the queue capacity and FIFO order,
 *          the arena measure/carve equivalence, the demo key and pad rules and
 *          the wrap-aware angle interpolation.
 *
 * @par Français
 *          Tests unitaires headless des blocs cœur du moteur : accumulateur de
 *          pas fixe, file d'événements en attente, arène mémoire, pas de
 *          simulation de démo et interpolation d'angle. Sans fenêtre, sans GPU,
 *          sans libm : seulement les sources cœur du moteur.
 *
 * @note    Abyssal Engine
 */

#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "api/engine.h"
#include "core/timing.h"
#include "events/event_queue.h"
#include "memory/arena.h"
#include "simulation/render_extract.h"
#include "simulation/sim_state.h"

#define CHECK(cond, msg) do { if(!(cond)) { fprintf(stderr, "  FAIL %s (%s:%d)\n", msg, __FILE__, __LINE__); (*failures)++; } } while(0)

#define NEAR(a, b, eps) (((a) - (b)) < (eps) && ((b) - (a)) < (eps))

#define TWO_PI 6.283185307179586

/** Advance the timing accumulator to now_ns and return the result. */
static engine_timing_result frame(engine_timing* timing, uint64_t now_ns)
{
	engine_timing_result result;
	engine_update_timing(timing, now_ns, &result);
	return result;
}

/* ------------------------------------------------------------------ */
/* Timing (core/timing.c)                                              */
/* ------------------------------------------------------------------ */

static void test_timing_first_frame(int* failures)
{
	engine_timing timing;
	engine_timing_init(&timing, 1000, 8);
	engine_timing_result r = frame(&timing, 123456);
	CHECK(0 == r.steps, "timing first frame runs 0 steps");
	CHECK(0 == r.frame_dt_ns, "timing first frame dt is 0");
	CHECK(0 == r.steps_dropped, "timing first frame drops nothing");
	CHECK(0.0f == r.alpha, "timing first frame alpha is 0");
}

static void test_timing_one_step(int* failures)
{
	engine_timing timing;
	engine_timing_init(&timing, 1000, 8);
	frame(&timing, 0);
	engine_timing_result r = frame(&timing, 1000);
	CHECK(1 == r.steps, "timing exactly one step");
	CHECK(1000 == r.frame_dt_ns, "timing one step dt");
	CHECK(0 == r.steps_dropped, "timing one step drops nothing");
	CHECK(0 == timing.accumulator_ns, "timing one step leaves no remainder");
}

static void test_timing_sub_step_accumulates(int* failures)
{
	engine_timing timing;
	engine_timing_init(&timing, 1000, 8);
	frame(&timing, 0);
	engine_timing_result r = frame(&timing, 400);
	CHECK(0 == r.steps, "timing sub-step frame runs 0 steps");
	CHECK(400 == r.frame_dt_ns, "timing sub-step dt");
	CHECK(NEAR(r.alpha, 0.4f, 1e-6f), "timing sub-step alpha 0.4");
	r = frame(&timing, 1100);
	CHECK(1 == r.steps, "timing accumulated sub-steps reach one step");
	CHECK(100 == timing.accumulator_ns, "timing remainder after accumulation");
	CHECK(NEAR(r.alpha, 0.1f, 1e-6f), "timing alpha 0.1 after accumulation");
}

static void test_timing_n_steps_one_frame(int* failures)
{
	engine_timing timing;
	engine_timing_init(&timing, 1000, 8);
	frame(&timing, 0);
	engine_timing_result r = frame(&timing, 3500);
	CHECK(3 == r.steps, "timing three steps in one frame");
	CHECK(0 == r.steps_dropped, "timing three steps drops nothing");
	CHECK(NEAR(r.alpha, 0.5f, 1e-6f), "timing alpha 0.5 after three steps");
}

static void test_timing_clamp(int* failures)
{
	/* 1 s at 60 Hz (16666666 ns) with max 5: 60 whole steps, 5 kept */
	engine_timing timing;
	engine_timing_init(&timing, 16666666u, 5);
	frame(&timing, 0);
	engine_timing_result r = frame(&timing, 1000000000ull);
	CHECK(5 == r.steps, "clamp keeps max_steps");
	CHECK(55 == r.steps_dropped, "clamp drops the excess whole steps");
	CHECK(timing.accumulator_ns < timing.step_ns, "clamp leaves accumulator < step");
	CHECK(40 == timing.accumulator_ns, "clamp remainder is 1e9 - 60 steps");
}

static void test_timing_alpha_range(int* failures)
{
	engine_timing timing;
	engine_timing_init(&timing, 1000, 8);
	frame(&timing, 0);
	engine_timing_result r = frame(&timing, 2500);
	CHECK(2 == r.steps, "alpha case runs two steps");
	CHECK(r.alpha >= 0.0f && r.alpha < 1.0f, "alpha in [0, 1)");
	CHECK(NEAR(r.alpha, 0.5f, 1e-6f), "alpha equals remaining/step (500/1000)");

	r = frame(&timing, 2999);
	CHECK(0 == r.steps, "alpha case sub-step frame");
	CHECK(NEAR(r.alpha, 0.999f, 1e-6f), "alpha 0.999 just below a step");
	CHECK(r.alpha < 1.0f, "alpha stays below 1 near a step boundary");
}

static void test_timing_non_monotonic(int* failures)
{
	engine_timing timing;
	engine_timing_init(&timing, 1000, 8);
	frame(&timing, 0);
	engine_timing_result r = frame(&timing, 5400);
	CHECK(5 == r.steps && 400 == timing.accumulator_ns, "non-monotonic setup: 5 steps, 400 left");

	r = frame(&timing, 3000); /* clock went back */
	CHECK(0 == r.steps, "non-monotonic frame runs no steps");
	CHECK(0 == r.frame_dt_ns, "non-monotonic frame dt is 0");
	CHECK(0 == r.steps_dropped, "non-monotonic frame drops nothing");
	CHECK(3000 == timing.last_now_ns, "non-monotonic re-bases the clock");

	r = frame(&timing, 3600); /* next frame measures from the new base */
	CHECK(600 == r.frame_dt_ns, "after re-base dt is measured from 3000");
	CHECK(1 == r.steps && 0 == timing.accumulator_ns, "after re-base 400 + 600 gives one step");
}

static void test_timing_very_large_dt(int* failures)
{
	engine_timing timing;
	engine_timing_init(&timing, 1000, 8);
	frame(&timing, 0);
	engine_timing_result r = frame(&timing, UINT64_MAX);
	CHECK(8 == r.steps, "very large dt: steps == max");
	CHECK(UINT32_MAX == r.steps_dropped, "very large dt: dropped saturates at UINT32_MAX");
	CHECK(timing.accumulator_ns < timing.step_ns, "very large dt: accumulator < step");
	CHECK(615 == timing.accumulator_ns, "very large dt: remainder is UINT64_MAX mod 1000");
	CHECK(r.alpha >= 0.0f && r.alpha < 1.0f, "very large dt: alpha in [0, 1)");
}

static void test_timing_zero_defaults(int* failures)
{
	engine_timing timing;
	engine_timing_init(&timing, 0, 0);
	CHECK(1 == timing.step_ns, "step_ns 0 replaced by 1");
	CHECK(1 == timing.max_steps, "max_steps 0 replaced by 1");
	frame(&timing, 0);
	engine_timing_result r = frame(&timing, 3);
	CHECK(1 == r.steps, "defaults: one step at most");
	CHECK(2 == r.steps_dropped, "defaults: two steps dropped");
	CHECK(0 == timing.accumulator_ns, "defaults: no remainder");
}

/* ------------------------------------------------------------------ */
/* Event queue (events/event_queue.c)                                  */
/* ------------------------------------------------------------------ */

static abyssal_engine_event key_event(uint32_t type, uint32_t key)
{
	abyssal_engine_event ev;
	memset(&ev, 0, sizeof(ev));
	ev.type = type;
	ev.data.key.key = key;
	return ev;
}

static void test_event_queue_capacity_and_fifo(int* failures)
{
	abyssal_engine_event storage[4];
	engine_event_queue queue;
	uint32_t i = 0;
	engine_event_queue_init(&queue, storage, 4);
	CHECK(4 == queue.capacity && 0 == queue.count && 0 == queue.dropped, "queue init state");

	for(i = 0; i < 4; i++)
	{
		abyssal_engine_event ev = key_event(ABYSSAL_EV_KEY_DOWN, 10u + i);
		CHECK(1 == engine_event_queue_push(&queue, &ev), "queue push stored below capacity");
	}
	CHECK(4 == queue.count, "queue full count");
	CHECK(0 == queue.dropped, "queue full has no drop yet");

	{
		abyssal_engine_event ev = key_event(ABYSSAL_EV_KEY_DOWN, 99u);
		CHECK(0 == engine_event_queue_push(&queue, &ev), "queue push dropped when full");
		CHECK(0 == engine_event_queue_push(&queue, &ev), "queue push dropped again when full");
	}
	CHECK(2 == queue.dropped, "queue dropped counter");
	CHECK(4 == queue.count, "queue full count unchanged by drops");

	for(i = 0; i < 4; i++)
		CHECK(10u + i == queue.items[i].data.key.key, "queue FIFO order");

	engine_event_queue_clear(&queue);
	CHECK(0 == queue.count, "queue clear empties");
	CHECK(2 == queue.dropped, "queue clear keeps dropped");
	{
		abyssal_engine_event ev = key_event(ABYSSAL_EV_KEY_UP, 7u);
		CHECK(1 == engine_event_queue_push(&queue, &ev), "queue push after clear stored");
		CHECK(1 == queue.count && 7u == queue.items[0].data.key.key, "queue push after clear content");
	}
}

static void test_event_queue_zero_capacity(int* failures)
{
	engine_event_queue queue;
	abyssal_engine_event ev = key_event(ABYSSAL_EV_KEY_DOWN, 1u);
	engine_event_queue_init(&queue, NULL, 8);
	CHECK(0 == queue.capacity, "queue NULL storage has zero capacity");
	CHECK(0 == engine_event_queue_push(&queue, &ev), "queue NULL storage drops");
	CHECK(1 == queue.dropped, "queue NULL storage counts drop");
}

static void test_event_is_input(int* failures)
{
	struct { uint32_t type; int expected; const char* name; } cases[] = {
		{ ABYSSAL_EV_NONE, 0, "NONE" },
		{ ABYSSAL_EV_SURFACE_CREATED, 0, "SURFACE_CREATED" },
		{ ABYSSAL_EV_SURFACE_DESTROYED, 0, "SURFACE_DESTROYED" },
		{ ABYSSAL_EV_SURFACE_RESIZED, 0, "SURFACE_RESIZED" },
		{ ABYSSAL_EV_QUIT, 0, "QUIT" },
		{ ABYSSAL_EV_KEY_DOWN, 1, "KEY_DOWN" },
		{ ABYSSAL_EV_KEY_UP, 1, "KEY_UP" },
		{ ABYSSAL_EV_MOUSE_MOVE, 1, "MOUSE_MOVE" },
		{ ABYSSAL_EV_MOUSE_BUTTON_DOWN, 1, "MOUSE_BUTTON_DOWN" },
		{ ABYSSAL_EV_MOUSE_BUTTON_UP, 1, "MOUSE_BUTTON_UP" },
		{ ABYSSAL_EV_MOUSE_WHEEL, 1, "MOUSE_WHEEL" },
		{ ABYSSAL_EV_GAMEPAD_CONNECTED, 1, "GAMEPAD_CONNECTED" },
		{ ABYSSAL_EV_GAMEPAD_DISCONNECTED, 1, "GAMEPAD_DISCONNECTED" },
		{ ABYSSAL_EV_GAMEPAD_BUTTON_DOWN, 1, "GAMEPAD_BUTTON_DOWN" },
		{ ABYSSAL_EV_GAMEPAD_BUTTON_UP, 1, "GAMEPAD_BUTTON_UP" },
		{ ABYSSAL_EV_GAMEPAD_AXIS, 1, "GAMEPAD_AXIS" },
	};
	size_t i = 0;
	for(i = 0; i < sizeof(cases) / sizeof(cases[0]); i++)
	{
		abyssal_engine_event ev;
		memset(&ev, 0, sizeof(ev));
		ev.type = cases[i].type;
		CHECK((cases[i].expected != 0) == (engine_event_is_input(&ev) != 0), cases[i].name);
	}
	{
		abyssal_engine_event ev;
		memset(&ev, 0, sizeof(ev));
		ev.type = ABYSSAL_EV_GAMEPAD_AXIS + 1u;
		CHECK(0 == engine_event_is_input(&ev), "is_input after last enum value is 0");
	}
}

/* ------------------------------------------------------------------ */
/* Arena (memory/arena.c)                                              */
/* ------------------------------------------------------------------ */

/* Push sequence shared by the measure and carve passes */
static const size_t arena_sizes[]  = { 7, 16, 3, 100, 1, 40 };
static const size_t arena_aligns[] = { 1, 16, 8, 16, 1, 8 };
#define ARENA_PUSHES (sizeof(arena_sizes) / sizeof(arena_sizes[0]))

static void test_arena_measure_matches_carve(int* failures)
{
	/* Block aligned on 16 bytes (union with a long double), the largest alignment pushed here */
	union { unsigned char bytes[1024]; long double align; } arena_block;
	engine_arena measure;
	engine_arena carve;
	size_t i = 0;
	size_t needed = 0;
	void* p = NULL;

	engine_arena_init(&measure, NULL, 0);
	for(i = 0; i < ARENA_PUSHES; i++)
	{
		p = engine_arena_push(&measure, arena_sizes[i], arena_aligns[i]);
		CHECK(NULL == p, "measure pass returns NULL");
	}
	needed = engine_arena_used(&measure, 16);
	CHECK(0 == measure.overflow, "measure pass never overflows");
	CHECK(needed > 0, "measure pass counts bytes");

	engine_arena_init(&carve, arena_block.bytes, needed);
	for(i = 0; i < ARENA_PUSHES; i++)
	{
		p = engine_arena_push(&carve, arena_sizes[i], arena_aligns[i]);
		CHECK(NULL != p, "carve pass returns memory");
	}
	CHECK(0 == carve.overflow, "carve pass with measured size: no overflow");
	CHECK(engine_arena_used(&carve, 16) == needed, "measured size equals carved size");
	CHECK(measure.offset == carve.offset, "measure and carve offsets identical");
}

static void test_arena_alignment_and_zeroing(int* failures)
{
	/* Block aligned on 16 bytes (union with a long double), the largest alignment pushed here */
	union { unsigned char bytes[1024]; long double align; } arena_block;
	engine_arena arena;
	size_t i = 0;
	memset(arena_block.bytes, 0xAA, sizeof(arena_block.bytes));
	engine_arena_init(&arena, arena_block.bytes, sizeof(arena_block.bytes));
	for(i = 0; i < ARENA_PUSHES; i++)
	{
		size_t j = 0;
		unsigned char* p = (unsigned char*)engine_arena_push(&arena, arena_sizes[i], arena_aligns[i]);
		CHECK(NULL != p, "arena push fits in block");
		if(NULL == p)
			continue;
		CHECK(0 == ((uintptr_t)p % arena_aligns[i]), "arena pointer aligned");
		for(j = 0; j < arena_sizes[i]; j++)
		{
			if(0 != p[j])
			{
				CHECK(0, "arena memory zeroed");
				break;
			}
		}
	}
	CHECK(0 == arena.overflow, "arena no overflow in large block");
}

static void test_arena_overflow(int* failures)
{
	engine_arena arena;
	unsigned char small[64];
	void* a = NULL;
	void* b = NULL;
	engine_arena_init(&arena, small, sizeof(small));
	a = engine_arena_push(&arena, 40, 1);
	CHECK(NULL != a, "arena first push fits 64-byte block");
	CHECK(0 == arena.overflow, "arena no overflow yet");
	b = engine_arena_push(&arena, 40, 1);
	CHECK(NULL == b, "arena too-small block returns NULL");
	CHECK(1 == arena.overflow, "arena too-small block sets overflow");
}

/* Totals near SIZE_MAX: the 32-bit overflow path, reached here with sizes that fit any host */
static void test_arena_overflow_near_size_max(int* failures)
{
	engine_arena arena;
	unsigned char block[64];
	void* p = NULL;
	size_t i = 0;
	int block_untouched = 1;

	/* (a) measure mode: SIZE_MAX/2 + SIZE_MAX/2 fits, one more byte-run beyond SIZE_MAX overflows */
	engine_arena_init(&arena, NULL, 0);
	p = engine_arena_push(&arena, SIZE_MAX / 2, 1);
	CHECK(NULL == p && 0 == arena.overflow, "near-max: first half counted, no overflow");
	p = engine_arena_push(&arena, SIZE_MAX / 2, 1);
	CHECK(NULL == p && 0 == arena.overflow, "near-max: two halves (SIZE_MAX-1) do not overflow");
	CHECK((SIZE_MAX - 1) == arena.offset, "near-max: measured offset is SIZE_MAX-1");
	p = engine_arena_push(&arena, SIZE_MAX / 2 + 2, 1);
	CHECK(NULL == p, "near-max: push beyond SIZE_MAX returns NULL");
	CHECK(1 == arena.overflow, "(a) near-max: push beyond SIZE_MAX sets overflow");
	CHECK(0 == engine_arena_used(&arena, 1), "(d) near-max: used after overflow is 0");
	CHECK(0 == engine_arena_used(&arena, 16), "(d) near-max: used after overflow is 0 (align 16)");

	/* (f) once overflowed, small pushes keep the flag and return NULL */
	p = engine_arena_push(&arena, 1, 1);
	CHECK(NULL == p, "(f) small push after overflow returns NULL");
	CHECK(1 == arena.overflow, "(f) small push after overflow keeps overflow set");
	CHECK(0 == engine_arena_used(&arena, 1), "(f) used stays 0 after further pushes");

	/* (b) measure mode: a single SIZE_MAX push after a 1-byte push overflows */
	engine_arena_init(&arena, NULL, 0);
	p = engine_arena_push(&arena, 1, 1);
	CHECK(NULL == p && 0 == arena.overflow, "near-max: 1-byte push counted");
	p = engine_arena_push(&arena, SIZE_MAX, 1);
	CHECK(NULL == p, "(b) push(SIZE_MAX) after 1 byte returns NULL");
	CHECK(1 == arena.overflow, "(b) push(SIZE_MAX) after 1 byte sets overflow");
	CHECK(0 == engine_arena_used(&arena, 1), "(d) used after SIZE_MAX overflow is 0");

	/* (c) measure mode: alignment padding alone crosses SIZE_MAX */
	engine_arena_init(&arena, NULL, 0);
	p = engine_arena_push(&arena, SIZE_MAX - 8, 1);
	CHECK(NULL == p && 0 == arena.overflow, "near-max: SIZE_MAX-8 counted, no overflow");
	p = engine_arena_push(&arena, 1, 16);
	CHECK(NULL == p, "(c) padding crossing SIZE_MAX returns NULL");
	CHECK(1 == arena.overflow, "(c) padding crossing SIZE_MAX sets overflow");
	CHECK(0 == engine_arena_used(&arena, 16), "(d) used after padding overflow is 0");

	/* (e) measure mode: large but legal total, exact rounded used() */
	engine_arena_init(&arena, NULL, 0);
	p = engine_arena_push(&arena, SIZE_MAX / 4, 1);
	p = engine_arena_push(&arena, SIZE_MAX / 4, 1);
	CHECK(0 == arena.overflow, "(e) two quarters of SIZE_MAX: no overflow");
	CHECK(((SIZE_MAX / 4) * 2) == engine_arena_used(&arena, 1), "(e) used(1) is the exact total 2*(SIZE_MAX/4)");
	CHECK(((SIZE_MAX / 4) * 2 + 2) == engine_arena_used(&arena, 8), "(e) used(8) rounds the total up to 8");

	/* Carve mode, small real buffer: a push larger than the buffer returns NULL and writes nothing */
	memset(block, 0xAA, sizeof(block));
	engine_arena_init(&arena, block, sizeof(block));
	p = engine_arena_push(&arena, sizeof(block) + 1, 1);
	CHECK(NULL == p, "carve: push larger than block returns NULL");
	CHECK(1 == arena.overflow, "carve: push larger than block sets overflow");
	CHECK(0 == engine_arena_used(&arena, 1), "carve: used after overflow is 0");
	for(i = 0; i < sizeof(block); i++)
	{
		if(0xAA != block[i])
			block_untouched = 0;
	}
	CHECK(block_untouched, "carve: block not written after oversized push");

	/* Carve mode: push(SIZE_MAX) returns NULL, overflows, and writes nothing */
	memset(block, 0xAA, sizeof(block));
	engine_arena_init(&arena, block, sizeof(block));
	p = engine_arena_push(&arena, SIZE_MAX, 1);
	CHECK(NULL == p, "carve: push(SIZE_MAX) returns NULL");
	CHECK(1 == arena.overflow, "carve: push(SIZE_MAX) sets overflow");
	CHECK(0 == engine_arena_used(&arena, 1), "carve: used after SIZE_MAX push is 0");
	block_untouched = 1;
	for(i = 0; i < sizeof(block); i++)
	{
		if(0xAA != block[i])
			block_untouched = 0;
	}
	CHECK(block_untouched, "carve: block not written after SIZE_MAX push");
}

/* ------------------------------------------------------------------ */
/* Simulation step (simulation/sim_state.c)                            */
/* ------------------------------------------------------------------ */

static void test_sim_init(int* failures)
{
	engine_sim_state sim;
	sim_state_init(&sim, 16666666u);
	CHECK(0 == sim.tick, "sim init tick 0");
	CHECK(16666666u == sim.step_ns, "sim init step_ns");
	CHECK(sim.speed_q32_per_step > 0, "sim init speed positive");
	CHECK(0 == sim.angle_q32 && 0 == sim.paused && 0 == sim.exit_requested, "sim init angle/pause/exit zero");
	CHECK(0 == sim.color_index, "sim init colour index 0");
}

static void test_sim_key_right_speed(int* failures)
{
	engine_sim_state sim;
	abyssal_engine_event ev;
	int32_t base = 0;
	int32_t delta = 0;
	sim_state_init(&sim, 16666666u);
	base = sim.speed_q32_per_step;
	delta = base / 4;

	ev = key_event(ABYSSAL_EV_KEY_DOWN, ABYSSAL_KEY_RIGHT);
	ev.data.key.repeat = 0;
	sim_step(&sim, &ev, 1);
	CHECK(base + delta == sim.speed_q32_per_step, "KEY_RIGHT down increases speed by base/4");

	ev = key_event(ABYSSAL_EV_KEY_DOWN, ABYSSAL_KEY_RIGHT);
	ev.data.key.repeat = 1;
	sim_step(&sim, &ev, 1);
	CHECK(base + delta == sim.speed_q32_per_step, "KEY_RIGHT repeat ignored");

	ev = key_event(ABYSSAL_EV_KEY_UP, ABYSSAL_KEY_RIGHT);
	sim_step(&sim, &ev, 1);
	CHECK(base + delta == sim.speed_q32_per_step, "KEY_RIGHT up does not change speed");
}

static void test_sim_space_pause(int* failures)
{
	engine_sim_state sim;
	abyssal_engine_event ev;
	uint32_t angle_before = 0;
	sim_state_init(&sim, 16666666u);

	sim_step(&sim, NULL, 0);
	CHECK(0 != sim.angle_q32, "sim advances angle when running");
	CHECK(1 == sim.tick, "sim tick advances");

	ev = key_event(ABYSSAL_EV_KEY_DOWN, ABYSSAL_KEY_SPACE);
	sim_step(&sim, &ev, 1);
	CHECK(1 == sim.paused, "SPACE pauses");
	angle_before = sim.angle_q32;
	sim_step(&sim, NULL, 0);
	sim_step(&sim, NULL, 0);
	CHECK(angle_before == sim.angle_q32, "angle frozen while paused");
	CHECK(4 == sim.tick, "tick advances while paused");

	ev.data.key.repeat = 1;
	sim_step(&sim, &ev, 1);
	CHECK(1 == sim.paused, "SPACE repeat does not toggle pause");

	ev = key_event(ABYSSAL_EV_KEY_DOWN, ABYSSAL_KEY_SPACE);
	sim_step(&sim, &ev, 1);
	CHECK(0 == sim.paused, "SPACE again resumes");
}

static void test_sim_escape_and_ignored_input(int* failures)
{
	engine_sim_state sim;
	abyssal_engine_event ev;
	int32_t speed = 0;
	uint8_t zero_keys[ABYSSAL_KEY_COUNT / 8u];
	sim_state_init(&sim, 16666666u);
	speed = sim.speed_q32_per_step;
	memset(zero_keys, 0, sizeof(zero_keys));

	ev = key_event(ABYSSAL_EV_KEY_DOWN, ABYSSAL_KEY_COUNT);
	sim_step(&sim, &ev, 1);
	CHECK(0 == memcmp(sim.input.keys, zero_keys, sizeof(zero_keys)), "out-of-range key ignored (keys)");
	CHECK(speed == sim.speed_q32_per_step && 0 == sim.exit_requested, "out-of-range key ignored (effects)");

	ev = key_event(ABYSSAL_EV_KEY_DOWN, 0xFFFFu);
	sim_step(&sim, &ev, 1);
	CHECK(speed == sim.speed_q32_per_step && 0 == sim.paused, "huge key code ignored");

	ev = key_event(ABYSSAL_EV_GAMEPAD_CONNECTED, 0u);
	ev.device = ABYSSAL_PAD_SLOTS;
	sim_step(&sim, &ev, 1);
	CHECK(0 == sim.input.pads_connected, "out-of-range pad slot ignored (connect)");

	ev = key_event(ABYSSAL_EV_GAMEPAD_BUTTON_DOWN, ABYSSAL_PAD_BUTTON_COUNT);
	ev.device = 0;
	sim_step(&sim, &ev, 1);
	CHECK(0 == sim.input.pad_buttons[0], "out-of-range pad button ignored");

	ev = key_event(ABYSSAL_EV_GAMEPAD_AXIS, 0u);
	ev.device = ABYSSAL_PAD_SLOTS + 3u;
	ev.data.gamepad_axis.value = 0.5f;
	sim_step(&sim, &ev, 1);
	CHECK(0.0f == sim.input.pad_axes[0][0], "out-of-range pad axis slot ignored");

	ev = key_event(ABYSSAL_EV_KEY_DOWN, ABYSSAL_KEY_ESCAPE);
	ev.data.key.repeat = 0;
	sim_step(&sim, &ev, 1);
	CHECK(1 == sim.exit_requested, "ESCAPE sets exit_requested");
}

/* ------------------------------------------------------------------ */
/* Render extract interpolation (simulation/render_extract.c)          */
/* ------------------------------------------------------------------ */

static abyssal_engine_render_extract extract_at(uint32_t angle_q32)
{
	abyssal_engine_render_extract e;
	memset(&e, 0, sizeof(e));
	e.angle_q32 = angle_q32;
	return e;
}

/** Distance from value to the nearest multiple of 2*pi (value >= 0). */
static double distance_to_turn_zero(double value)
{
	double turns = value / TWO_PI;
	double rem = value - (double)(long long)turns * TWO_PI;
	return (rem < TWO_PI - rem) ? rem : TWO_PI - rem;
}

static void test_extract_interpolation(int* failures)
{
	abyssal_engine_render_extract prev = extract_at(1u << 30);  /* quarter turn = pi/2 */
	abyssal_engine_render_extract cur = extract_at(1u << 31);   /* half turn = pi */
	float a0 = render_extract_angle_radians(&prev, &cur, 0.0f);
	float a1 = render_extract_angle_radians(&prev, &cur, 1.0f);
	float ah = render_extract_angle_radians(&prev, &cur, 0.5f);
	float anull = render_extract_angle_radians(NULL, &cur, 0.5f);
	CHECK(NEAR(a0, 1.5707963f, 1e-5f), "alpha 0 gives previous angle");
	CHECK(NEAR(a1, 3.1415927f, 1e-5f), "alpha 1 gives current angle");
	CHECK(NEAR(ah, 2.3561945f, 1e-5f), "alpha 0.5 gives midpoint");
	CHECK(NEAR(anull, 3.1415927f, 1e-5f), "NULL previous gives current");
	CHECK(0.0f == render_extract_angle_radians(&prev, NULL, 0.5f), "NULL current gives 0");
}

static void test_extract_wrap_short_way(int* failures)
{
	/* -16 units then +16 units across 2^32: the short way is through 0 (2*pi), not through pi */
	abyssal_engine_render_extract prev = extract_at(0xFFFFFFF0u);
	abyssal_engine_render_extract cur = extract_at(0x00000010u);
	float mid = render_extract_angle_radians(&prev, &cur, 0.5f);
	float a1 = render_extract_angle_radians(&prev, &cur, 1.0f);
	float a0 = render_extract_angle_radians(&prev, &cur, 0.0f);
	CHECK(distance_to_turn_zero((double)mid) < 1e-5, "wrap short way: midpoint at the 0/2pi boundary");
	CHECK(distance_to_turn_zero((double)a1) < 1e-5, "wrap alpha 1 reaches current across 0");
	CHECK(distance_to_turn_zero((double)a0) < 1e-5 && a0 > 0.0f, "wrap alpha 0 is previous angle (-16 units)");

	/* Reverse direction: +16 to -16 across 0 also takes the short way */
	{
		abyssal_engine_render_extract p2 = extract_at(0x00000010u);
		abyssal_engine_render_extract c2 = extract_at(0xFFFFFFF0u);
		float m2 = render_extract_angle_radians(&p2, &c2, 0.5f);
		CHECK(distance_to_turn_zero((double)m2) < 1e-5, "wrap reverse short way: midpoint at 0");
	}
}

int main(void)
{
	int failure_count = 0;
	int* failures = &failure_count;

	printf("Abyssal Engine core tests (headless)\n");
	test_timing_first_frame(failures);
	test_timing_one_step(failures);
	test_timing_sub_step_accumulates(failures);
	test_timing_n_steps_one_frame(failures);
	test_timing_clamp(failures);
	test_timing_alpha_range(failures);
	test_timing_non_monotonic(failures);
	test_timing_very_large_dt(failures);
	test_timing_zero_defaults(failures);
	test_event_queue_capacity_and_fifo(failures);
	test_event_queue_zero_capacity(failures);
	test_event_is_input(failures);
	test_arena_measure_matches_carve(failures);
	test_arena_alignment_and_zeroing(failures);
	test_arena_overflow(failures);
	test_arena_overflow_near_size_max(failures);
	test_sim_init(failures);
	test_sim_key_right_speed(failures);
	test_sim_space_pause(failures);
	test_sim_escape_and_ignored_input(failures);
	test_extract_interpolation(failures);
	test_extract_wrap_short_way(failures);
	if(0 != failure_count)
	{
		printf("%d failure(s)\n", failure_count);
		return 1;
	}
	printf("All core tests passed\n");
	return 0;
}
