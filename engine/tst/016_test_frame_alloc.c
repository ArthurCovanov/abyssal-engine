/**
 * @file    016_test_frame_alloc.c
 * @brief   Zero-allocation check of the headless frame path (api/engine.h).
 *
 * @details Linked with -Wl,--wrap=malloc,--wrap=calloc,--wrap=realloc,--wrap=free:
 *          every call to these functions (from this test AND from the engine
 *          library) goes through the __wrap_* functions below, which count the
 *          calls while g_counting is set and forward to the real allocator.
 *          The engine is created before counting starts. Then 1000 headless
 *          abyssal_engine_frame calls, with input events in every frame, must
 *          perform 0 malloc, calloc and realloc. A sanity check proves that an
 *          allocation made while counting is indeed counted.
 *
 * @par Français
 *          Vérifie que la frame headless n'alloue pas : malloc/calloc/realloc
 *          sont interceptés (--wrap) ; 1000 frames avec événements d'entrée
 *          doivent produire 0 allocation. Un contrôle de cohérence vérifie que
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
static void test_frame_path_no_allocation(int* failures)
{
	abyssal_engine_host host;
	abyssal_engine_config config;
	abyssal_engine_memory_req req;
	abyssal_engine_memory memory;
	abyssal_engine* engine = NULL;
	void* block = NULL;
	uint32_t i = 0;
	uint32_t stepping_frames = 0;
	uint32_t total_steps = 0;
	abyssal_engine_status failed_status = RETURN_SUCCESS;
	abyssal_engine_status status;
	unsigned long malloc_before, calloc_before, realloc_before;

	memset(&host, 0, sizeof(host));
	abyssal_engine_config_init(&config);
	config.sim_step_ns = FA_STEP_NS;
	req = abyssal_engine_query_memory(&config);
	block = malloc(req.size);
	CHECK(NULL != block, "malloc engine block");
	memory.base = block;
	memory.size = req.size;
	CHECK(RETURN_SUCCESS == abyssal_engine_create(&host, &config, &memory, &engine) && NULL != engine,
	      "create headless engine (outside counting)");

	malloc_before = g_malloc_calls;
	calloc_before = g_calloc_calls;
	realloc_before = g_realloc_calls;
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
		status = abyssal_engine_frame(engine, (uint64_t)i * FA_STEP_NS, events, n, &stats);
		if(RETURN_SUCCESS != status && RETURN_SUCCESS == failed_status)
			failed_status = status;
		total_steps += stats.steps;
		if(stats.steps > 0)
			stepping_frames++;
	}
	g_counting = 0;

	CHECK(RETURN_SUCCESS == failed_status, "all 1000 frames succeed");
	CHECK(total_steps > 0 && stepping_frames > 0, "frames actually run simulation steps");
	printf("  frames %u, stepping frames %u, total steps %u\n", FA_FRAMES, stepping_frames, total_steps);
	printf("  malloc %lu, calloc %lu, realloc %lu (free %lu)\n",
	       g_malloc_calls - malloc_before, g_calloc_calls - calloc_before,
	       g_realloc_calls - realloc_before, g_free_calls);
	CHECK(g_malloc_calls - malloc_before == 0, "0 malloc in 1000 headless frames");
	CHECK(g_calloc_calls - calloc_before == 0, "0 calloc in 1000 headless frames");
	CHECK(g_realloc_calls - realloc_before == 0, "0 realloc in 1000 headless frames");

	abyssal_engine_destroy(engine);
	free(block);
}

int main(void)
{
	int failure_count = 0;
	int* failures = &failure_count;

	printf("Abyssal Engine frame allocation tests\n");
	test_counter_sanity(failures);
	test_frame_path_no_allocation(failures);
	if(0 != failure_count)
	{
		printf("%d failure(s)\n", failure_count);
		return 1;
	}
	printf("All frame allocation tests passed\n");
	return 0;
}
