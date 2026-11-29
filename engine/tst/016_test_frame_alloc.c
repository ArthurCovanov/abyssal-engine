/**
 * @file    016_test_frame_alloc.c
 * @brief   Zero-allocation check of the headless frame path (api/engine.h).
 *
 * @details Linked with -Wl,--wrap=malloc,--wrap=calloc,--wrap=realloc,--wrap=free:
 *          every call to these functions (from this test AND from the engine
 *          library) goes through the __wrap_* functions below, which count the
 *          calls while g_counting is set and forward to the real allocator.
 *          The engine is created before counting starts. Then 1000 headless
 *          frames, with input events in every frame, must perform 0 malloc,
 *          calloc, realloc and free, in BOTH frame modes: engine-driven
 *          (abyssal_engine_frame + config.app->update) and application-driven
 *          (frame_begin / steps / frame_acquire / frame_end). The rendered
 *          path (passes, commands) is gated without a GPU by test 033 on the
 *          fake renderer, and on a real GPU by the GLFW test 030. A sanity check proves that an
 *          allocation made while counting is indeed counted.
 *
 * @par Français
 *          Vérifie que la frame headless n'alloue pas : malloc/calloc/realloc
 *          sont interceptés (--wrap) ; 1000 frames avec événements d'entrée
 *          doivent produire 0 allocation, dans les deux modes de frame. Un contrôle de cohérence vérifie que
 *          le compteur voit bien une allocation faite pendant le comptage.
 *
 * @note    Abyssal Engine
 */

#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "engine.h"

#define FA_STEP_NS 16666667ull
#define FA_FRAMES  1000u

#define CHECK(cond, msg) do { if(!(cond)) { fprintf(stderr, "  FAIL %s (%s:%d)\n", msg, __FILE__, __LINE__); (*failures)++; } } while(0)

/* ------------------------------------------------------------------ */
/* Allocation interception (ld --wrap)                                 */
/* ------------------------------------------------------------------ */

/* Accepted exception X3 (docs/audit-globals-and-jumps.md): ld --wrap interposers have the libc signature and no user pointer, so the counters must be file-scope. Test-only, never linked into the engine. */
static volatile int g_counting = 0;
static unsigned long g_malloc_calls = 0;
static unsigned long g_calloc_calls = 0;
static unsigned long g_realloc_calls = 0;
static unsigned long g_free_calls = 0;

void* __real_malloc(size_t size);
void* __real_calloc(size_t count, size_t size);
void* __real_realloc(void* ptr, size_t size);
void __real_free(void* ptr);

void* __wrap_malloc(size_t size)
{
	if(g_counting)
		g_malloc_calls++;
	return __real_malloc(size);
}

void* __wrap_calloc(size_t count, size_t size)
{
	if(g_counting)
		g_calloc_calls++;
	return __real_calloc(count, size);
}

void* __wrap_realloc(void* ptr, size_t size)
{
	if(g_counting)
		g_realloc_calls++;
	return __real_realloc(ptr, size);
}

void __wrap_free(void* ptr)
{
	if(g_counting)
		g_free_calls++;
	__real_free(ptr);
}

/* ------------------------------------------------------------------ */
/* Test                                                                */
/* ------------------------------------------------------------------ */

/** Sanity: an allocation made while counting must be counted. */
static void test_counter_sanity(int* failures)
{
	unsigned long before = g_malloc_calls;
	void* p = NULL;
	g_counting = 1;
	p = malloc(64);
	g_counting = 0;
	CHECK(NULL != p, "sanity malloc");
	CHECK(g_malloc_calls == before + 1, "sanity: malloc while counting is counted");
	__real_free(p); /* counting is off: not counted */
}

/** Headless engine: 1000 frames with input events in every frame => 0 allocations. */
/** Application of the engine-driven run: counts its updates (no allocation). */
typedef struct fa_app
{
	uint32_t updates;
	uint32_t inputs;
} fa_app;

static void fa_update(void* user, abyssal_engine* engine, const abyssal_engine_step_info* step)
{
	fa_app* app = (fa_app*)user;
	(void)engine;
	app->updates++;
	app->inputs += step->input_count;
}

/**
 * mode 0: engine-driven (abyssal_engine_frame + config.app->update);
 * mode 1: application-driven (frame_begin / steps / frame_acquire / frame_end).
 */
static void test_frame_path_no_allocation(int mode, int* failures)
{
	abyssal_engine_host host;
	abyssal_engine_config config;
	abyssal_engine* engine = NULL;
	abyssal_engine_app callbacks;
	fa_app app;
	uint32_t i = 0;
	uint32_t stepping_frames = 0;
	uint32_t total_steps = 0;
	uint32_t app_steps = 0;
	abyssal_engine_status failed_status = RETURN_SUCCESS;
	abyssal_engine_status status;
	unsigned long malloc_before, calloc_before, realloc_before, free_before;
	const char* name = (0 == mode) ? "engine-driven" : "application-driven";

	memset(&host, 0, sizeof(host));
	memset(&app, 0, sizeof(app));
	memset(&callbacks, 0, sizeof(callbacks));
	callbacks.user = &app;
	callbacks.update = fa_update;
	abyssal_engine_config_init(&config);
	config.sim_step_ns = FA_STEP_NS;
	config.app = (0 == mode) ? &callbacks : NULL;
	// Default host allocator: create allocates through malloc, outside counting
	// Allocateur hôte par défaut : create alloue via malloc, hors comptage
	CHECK(RETURN_SUCCESS == abyssal_engine_create(&host, &config, &engine) && NULL != engine,
	      "create headless engine (outside counting)");
	/* S7: render targets exist during the counted frames (a fixed one and a swapchain-sized one waiting for a
	 * swapchain): the per-frame follow-up of swapchain-sized targets allocates nothing */
	abyssal_engine_texture targets[2] = { { 0 }, { 0 } };
	for(uint32_t t = 0; t < 2u; t++)
	{
		abyssal_engine_texture_desc td;
		memset(&td, 0, sizeof(td));
		td.format = ABYSSAL_FORMAT_RGBA8_UNORM;
		td.width = (0u == t) ? 32u : 0u;
		td.height = (0u == t) ? 32u : 0u;
		td.mip_levels = 1;
		td.usage = ABYSSAL_TEXTURE_USAGE_RENDER_TARGET | ABYSSAL_TEXTURE_USAGE_SAMPLED;
		td.size_mode = (0u == t) ? ABYSSAL_TEXTURE_SIZE_FIXED : ABYSSAL_TEXTURE_SIZE_SWAPCHAIN;
		CHECK(RETURN_SUCCESS == abyssal_engine_create_texture(engine, &td, &(targets[t])) && 0u != targets[t].id,
		      "render target created before the counted frames");
	}

	malloc_before = g_malloc_calls;
	calloc_before = g_calloc_calls;
	realloc_before = g_realloc_calls;
	free_before = g_free_calls;
	g_counting = 1;
	for(i = 0; i < FA_FRAMES; i++)
	{
		abyssal_engine_event events[2];
		abyssal_engine_frame_stats stats;
		uint32_t n = 0;
		memset(events, 0, sizeof(events));
		/* Input every frame: a mouse move and a key down/up pair */
		events[n].type = ABYSSAL_EV_MOUSE_MOVE;
		events[n].data.mouse_move.x = (float)(i % 1920u);
		events[n].data.mouse_move.y = (float)(i % 1080u);
		n++;
		events[n].type = (i & 1u) ? ABYSSAL_EV_KEY_DOWN : ABYSSAL_EV_KEY_UP;
		events[n].data.key.key = (i % 3u == 0u) ? ABYSSAL_KEY_RIGHT : ABYSSAL_KEY_LEFT;
		n++;
		if(0 == mode)
			status = abyssal_engine_frame(engine, (uint64_t)i * FA_STEP_NS, events, n, &stats);
		else
		{
			abyssal_engine_frame_info info;
			abyssal_engine_acquired_frame* frame = NULL;
			abyssal_engine_frame_skip skip = ABYSSAL_FRAME_RENDERED;
			status = abyssal_engine_frame_begin(engine, (uint64_t)i * FA_STEP_NS, events, n, &info);
			if(RETURN_SUCCESS == status)
			{
				uint32_t s = 0;
				for(s = 0; s < info.steps; s++)
				{
					abyssal_engine_step_info step;
					memset(&step, 0, sizeof(step));
					step.index = info.first_step_index + s;
					step.step_ns = info.step_ns;
					step.inputs = (0u == s) ? info.inputs : NULL;
					step.input_count = (0u == s) ? info.input_count : 0u;
					fa_update(&app, engine, &step);
				}
				(void)abyssal_engine_frame_acquire(engine, &frame, &skip);
				status = abyssal_engine_frame_end(engine, &stats);
			}
		}
		if(RETURN_SUCCESS != status && RETURN_SUCCESS == failed_status)
			failed_status = status;
		total_steps += stats.steps;
		if(stats.steps > 0)
			stepping_frames++;
	}
	g_counting = 0;
	app_steps = app.updates;
	for(uint32_t t = 0; t < 2u; t++)
		CHECK(RETURN_SUCCESS == abyssal_engine_destroy_texture(engine, targets[t]), "render target destroyed after the counted frames");

	CHECK(RETURN_SUCCESS == failed_status, "all 1000 frames succeed");
	CHECK(total_steps > 0 && stepping_frames > 0, "frames actually run simulation steps");
	CHECK(total_steps == app_steps && 0u < app.inputs, "one application update per step, inputs delivered");
	printf("  %s: frames %u, stepping frames %u, total steps %u, inputs %u\n", name, FA_FRAMES, stepping_frames, total_steps, app.inputs);
	printf("  %s: malloc %lu, calloc %lu, realloc %lu, free %lu\n", name,
	       g_malloc_calls - malloc_before, g_calloc_calls - calloc_before,
	       g_realloc_calls - realloc_before, g_free_calls - free_before);
	CHECK(g_malloc_calls - malloc_before == 0, "0 malloc in 1000 headless frames");
	CHECK(g_calloc_calls - calloc_before == 0, "0 calloc in 1000 headless frames");
	CHECK(g_realloc_calls - realloc_before == 0, "0 realloc in 1000 headless frames");
	CHECK(g_free_calls - free_before == 0, "0 free in 1000 headless frames");

	abyssal_engine_destroy(engine);
}

int main(void)
{
	int failure_count = 0;
	int* failures = &failure_count;

	printf("Abyssal Engine frame allocation tests\n");
	test_counter_sanity(failures);
	test_frame_path_no_allocation(0, failures);
	test_frame_path_no_allocation(1, failures);
	if(0 != failure_count)
	{
		printf("%d failure(s)\n", failure_count);
		return 1;
	}
	printf("All frame allocation tests passed\n");
	return 0;
}
