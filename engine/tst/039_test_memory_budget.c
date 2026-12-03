/**
 * @file    039_test_memory_budget.c
 * @brief   Controlled memory mode of engine API v12 (DESIGN-0003 step S5),
 *          no GPU: the pure policy (memory/memory_accounting.h) and the
 *          engine on the fake renderer.
 *
 * @details Pure part: exact boundaries (budget accepted, one byte more
 *          refused) for every category and for the total, pending bytes
 *          counted, categories without ceiling (0 and UNLIMITED), FREE never
 *          refuses, forced (infrastructure) reservations of the closed list
 *          only, overrun episodes and their transitions, budgets lowered and
 *          raised, peaks, refusal counters.
 *          Engine part (fake renderer: GPU sizes = fake_gpu_logical_size,
 *          swapchain estimate = fake_gpu_swapchain_bytes): GPU / STAGING /
 *          HOST / total boundaries through create_buffer, update_buffer
 *          (STATIC staging) and create_graphics_pipeline with complete
 *          rollback and the refusal detail; a render-target-sized buffer gets
 *          no exemption; the central state and the swapchain are forced,
 *          counted and reported once per episode; budgets lowered at run time;
 *          reclaimers (rescue, nothing freed, removal, nested creation,
 *          lowered budget); host allocator and GPU failure injection in
 *          CONTROLLED with balance 0; the same scenario in FREE never fails;
 *          statistics (logical vs physical, pending_release back to 0, live
 *          counts); buffers created before the device; teardown balance; zero
 *          allocation in steady state while over budget (both frame modes
 *          use the same frame primitives).
 *
 * @par Français
 *          Mode mémoire contrôlé de l'API v12, sans GPU : politique pure et
 *          moteur sur le faux renderer (frontières exactes, refus avec
 *          détail, allocations forcées, reclaimers, injection de fautes,
 *          statistiques, zéro allocation en régime établi).
 *
 * @note    Abyssal Engine
 */

#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "api/engine.h"
#include "core/engine_core.h" /* white box: accounting, retire queue, buffer store */
#include "fixture/fake_renderer.h"
#include "fixture/frame_test_support.h"
#include "memory/memory_accounting.h"

#define STEP_NS 16666667ull

/** Smallest transient ring segment (config.transient_ring_bytes): the ring stays tiny and the numbers readable. */
#define RING_SEGMENT_BYTES 256u

#define CHECK(cond, msg) do { if(!(cond)) { fprintf(stderr, "  FAIL %s (%s:%d)\n", msg, __FILE__, __LINE__); (*failures)++; } } while(0)

/* ------------------------------------------------------------------ */
/* Allocation interception (ld --wrap)                                 */
/* ------------------------------------------------------------------ */

/* Accepted exception X3 (docs/audit-globals-and-jumps.md): ld --wrap interposers have the libc signature and no user pointer, so the counters must be file-scope. Test-only, never linked into the engine. */
static volatile int g_counting = 0;
static unsigned long g_alloc_calls = 0;

void* __real_malloc(size_t size);
void* __real_calloc(size_t count, size_t size);
void* __real_realloc(void* ptr, size_t size);
void __real_free(void* ptr);


/* Prototypes for ld --wrap interposers (must stay external). / Prototypes des interposeurs --wrap */
void* __wrap_malloc(size_t size);
void* __wrap_calloc(size_t count, size_t size);
void* __wrap_realloc(void* ptr, size_t size);
void __wrap_free(void* ptr);
void* __wrap_malloc(size_t size)
{
	if(g_counting)
		g_alloc_calls++;
	return __real_malloc(size);
}

void* __wrap_calloc(size_t count, size_t size)
{
	if(g_counting)
		g_alloc_calls++;
	return __real_calloc(count, size);
}

void* __wrap_realloc(void* ptr, size_t size)
{
	if(g_counting)
		g_alloc_calls++;
	return __real_realloc(ptr, size);
}

void __wrap_free(void* ptr)
{
	if(g_counting)
		g_alloc_calls++;
	__real_free(ptr);
}

/* ------------------------------------------------------------------ */
/* Counting host allocator with failure injection                      */
/* ------------------------------------------------------------------ */

typedef struct counting_allocator
{
	unsigned long calls;
	unsigned long fail_at;   /**< Non-zero: call number fail_at returns NULL. */
	size_t live_bytes;
	long live_blocks;
} counting_allocator;

static void* test_allocate(void* user, size_t size, size_t alignment)
{
	counting_allocator* a = (counting_allocator*)user;
	a->calls++;
	if(0u != a->fail_at && a->calls == a->fail_at)
		return NULL;
	void* p = __real_malloc(size + alignment + sizeof(void*));
	if(NULL == p)
		return NULL;
	a->live_bytes += size;
	a->live_blocks++;
	uintptr_t raw = (uintptr_t)p;
	uintptr_t aligned = (raw + sizeof(void*) + alignment - 1u) & ~(uintptr_t)(alignment - 1u);
	((void**)aligned)[-1] = p;
	return (void*)aligned;
}

static void test_release(void* user, void* pointer, size_t size, size_t alignment)
{
	counting_allocator* a = (counting_allocator*)user;
	(void)alignment;
	if(NULL == pointer)
		return;
	a->live_bytes -= size;
	a->live_blocks--;
	__real_free(((void**)pointer)[-1]);
}

/* ================================================================== */
/* Part 1: the pure policy                                             */
/* ================================================================== */

static memory_accounting controlled(const uint64_t* budgets, uint64_t total)
{
	memory_accounting a;
	memory_accounting_init(&a);
	memory_set_policy(&a, 1u, budgets, total);
	return a;
}

/** Reserve + commit bytes; returns the reserve result. */
static int take(memory_accounting* a, memory_category c, uint64_t bytes)
{
	if(!memory_reserve(a, c, bytes))
		return 0;
	memory_commit(a, c, bytes, bytes);
	return 1;
}

static void test_pure_category_boundaries(int* failures)
{
	uint32_t c = 0;
	const uint64_t sizes[3] = { 1u, 1000u, 1ull << 40 };
	for(uint32_t s = 0; s < 3u; s++)
	{
		for(c = 0; c < (uint32_t)MEMORY_CATEGORY_COUNT; c++)
		{
			const uint64_t budget = sizes[s];
			uint64_t budgets[MEMORY_CATEGORY_COUNT] = { 0 };
			budgets[c] = budget;
			memory_accounting a = controlled(budgets, 0u);
			/* Exactly the budget: accepted */
			CHECK(1 == take(&a, (memory_category)c, budget), "budget exactly: accepted");
			const memory_accounting before = a;
			/* One byte more: refused, nothing but the detail changes */
			CHECK(0 == memory_reserve(&a, (memory_category)c, 1u), "budget + 1: refused");
			CHECK(MEMORY_FAILURE_BUDGET == a.last_failure.reason && c == (uint32_t)a.last_failure.category
			      && 1u == a.last_failure.requested && budget == a.last_failure.used && budget == a.last_failure.budget
			      && 0u == a.last_failure.infra_over_budget && 1u == a.last_failure.sequence,
			      "refusal detail: category, requested, used, budget");
			memory_accounting expect = before;
			expect.last_failure = a.last_failure;
			CHECK(0 == memcmp(&expect, &a, sizeof(a)), "a refusal changes nothing else (counters untouched)");
			CHECK(0u == a.category[c].refusals, "refusals move only when the refusal is returned");
			memory_count_refusal(&a);
			CHECK(1u == a.category[c].refusals && 0u == a.total_refusals, "memory_count_refusal: category refusals + 1");
			/* Other categories are not limited */
			const uint32_t other = (c + 1u) % (uint32_t)MEMORY_CATEGORY_COUNT;
			CHECK(1 == take(&a, (memory_category)other, 1ull << 50), "other category unaffected");
			/* Release: accepted again */
			memory_release(&a, (memory_category)c, 1u);
			CHECK(1 == take(&a, (memory_category)c, 1u), "after a release of 1 byte: 1 byte accepted again");
			CHECK(0 == memory_reserve(&a, (memory_category)c, 1u), "and one more refused");
		}
	}
	/* Pending (reserved, not committed) bytes count as used */
	uint64_t budgets[MEMORY_CATEGORY_COUNT] = { 1000u, 0, 0, 0 };
	memory_accounting a = controlled(budgets, 0u);
	CHECK(1 == memory_reserve(&a, MEMORY_CATEGORY_HOST, 600u), "600 pending");
	CHECK(0 == memory_reserve(&a, MEMORY_CATEGORY_HOST, 401u) && 600u == a.last_failure.used, "401 refused: pending counted");
	CHECK(1 == memory_reserve(&a, MEMORY_CATEGORY_HOST, 400u), "400 accepted (exactly the budget)");
	memory_cancel(&a, MEMORY_CATEGORY_HOST, 600u);
	memory_cancel(&a, MEMORY_CATEGORY_HOST, 400u);
	CHECK(0u == a.category[0].pending && 0u == a.category[0].current, "cancels leave nothing");
	/* Huge requests do not overflow the comparison */
	CHECK(0 == memory_reserve(&a, MEMORY_CATEGORY_HOST, UINT64_MAX), "UINT64_MAX refused without overflow");
	printf("  ok category boundaries (4 categories x 3 budgets: exact accepted, +1 refused, detail, no side effect)\n");
}

static void test_pure_total(int* failures)
{
	const uint64_t totals[3] = { 3u, 3000u, 1ull << 41 };
	for(uint32_t t = 0; t < 3u; t++)
	{
		const uint64_t total = totals[t];
		memory_accounting a = controlled(NULL, total);
		const uint64_t host = total / 3u;
		CHECK(1 == take(&a, MEMORY_CATEGORY_HOST, host), "host part");
		CHECK(1 == take(&a, MEMORY_CATEGORY_GPU, total - host - 1u), "gpu part");
		CHECK(1 == memory_reserve(&a, MEMORY_CATEGORY_STAGING, 1u), "the last byte (pending) reaches the total exactly");
		CHECK(0 == memory_reserve(&a, MEMORY_CATEGORY_AUDIO, 1u), "one byte more refused by the total");
		CHECK(MEMORY_FAILURE_TOTAL_BUDGET == a.last_failure.reason && MEMORY_CATEGORY_AUDIO == a.last_failure.category
		      && total == a.last_failure.used && total == a.last_failure.budget && 1u == a.last_failure.requested,
		      "total refusal detail: requesting category, used = every category, budget = total");
		memory_count_refusal(&a);
		CHECK(1u == a.total_refusals && 1u == a.category[MEMORY_CATEGORY_AUDIO].refusals, "total refusal counted twice (total + category)");
		memory_cancel(&a, MEMORY_CATEGORY_STAGING, 1u);
		CHECK(1 == take(&a, MEMORY_CATEGORY_AUDIO, 1u), "accepted once the byte is free");
	}
	/* Category ceiling and total together: the category refuses first */
	uint64_t budgets[MEMORY_CATEGORY_COUNT] = { 10u, 0, 0, 0 };
	memory_accounting a = controlled(budgets, 5u);
	CHECK(0 == memory_reserve(&a, MEMORY_CATEGORY_HOST, 6u) && MEMORY_FAILURE_TOTAL_BUDGET == a.last_failure.reason,
	      "under the category budget but over the total: TOTAL refusal");
	CHECK(0 == memory_reserve(&a, MEMORY_CATEGORY_HOST, 11u) && MEMORY_FAILURE_BUDGET == a.last_failure.reason,
	      "over both: the category is reported");
	printf("  ok total budget boundaries (3 totals) and precedence\n");
}

static void test_pure_unlimited_and_free(int* failures)
{
	uint64_t budgets[MEMORY_CATEGORY_COUNT] = { 0u, UINT64_MAX, 100u, 0u };
	memory_accounting a = controlled(budgets, 0u);
	CHECK(1 == take(&a, MEMORY_CATEGORY_HOST, 1ull << 50), "budget 0 = no ceiling");
	CHECK(1 == take(&a, MEMORY_CATEGORY_GPU, 1ull << 50), "budget UNLIMITED = no ceiling");
	CHECK(0 == memory_reserve(&a, MEMORY_CATEGORY_STAGING, 101u), "a limited category still refuses");
	CHECK(0 == memory_budget_limits(0u) && 0 == memory_budget_limits(UINT64_MAX) && 1 == memory_budget_limits(1u), "limits()");
	/* Total limits a category without ceiling */
	memory_set_total_budget(&a, (1ull << 51) + 10u);
	CHECK(1 == take(&a, MEMORY_CATEGORY_AUDIO, 10u) && 0 == memory_reserve(&a, MEMORY_CATEGORY_AUDIO, 1u),
	      "a category without ceiling is still limited by the total");

	/* FREE: same budgets, nothing refused, counters exact, no episode */
	memory_accounting f;
	memory_accounting_init(&f);
	memory_set_policy(&f, 0u, budgets, 1u);
	CHECK(1 == take(&f, MEMORY_CATEGORY_STAGING, 1000u) && 1 == take(&f, MEMORY_CATEGORY_HOST, 5u), "FREE: over every budget accepted");
	CHECK(1000u == f.category[MEMORY_CATEGORY_STAGING].current && 1000u == f.category[MEMORY_CATEGORY_STAGING].peak
	      && 100u == f.category[MEMORY_CATEGORY_STAGING].budget && 1005u == f.total_peak, "FREE: counted, budgets stored");
	CHECK(0u == f.over_mask && 0u == f.category[MEMORY_CATEGORY_STAGING].overrun_episodes && 0u == f.last_failure.sequence,
	      "FREE: no episode, no refusal");
	printf("  ok categories without ceiling (0, UNLIMITED), total over them, FREE never refuses\n");
}

static void test_pure_forced_and_episodes(int* failures)
{
	uint32_t started = 0, ended = 0;
	uint64_t budgets[MEMORY_CATEGORY_COUNT] = { 100u, 0, 0, 0 };
	memory_accounting a = controlled(budgets, 0u);
	/* Outside the closed list: refused, nothing reserved */
	CHECK(0 == memory_reserve_forced(&a, MEMORY_CATEGORY_HOST, 10u, ENGINE_INFRA_NONE), "NONE is not infrastructure");
	CHECK(0 == memory_reserve_forced(&a, MEMORY_CATEGORY_HOST, 10u, ENGINE_INFRA_COUNT), "COUNT is not infrastructure");
	CHECK(0 == memory_reserve_forced(&a, MEMORY_CATEGORY_HOST, 10u, (engine_infra_kind)77), "unknown kind refused");
	CHECK(0u == a.category[0].pending, "nothing reserved by the refused kinds");
	/* Each kind of the closed list is forced beyond the budget */
	const engine_infra_kind kinds[4] = { ENGINE_INFRA_CORE_STATE, ENGINE_INFRA_FRAME_CONTEXT, ENGINE_INFRA_SWAPCHAIN, ENGINE_INFRA_SWAPCHAIN_PASS };
	for(uint32_t k = 0; k < 4u; k++)
	{
		CHECK(1 == memory_reserve_forced(&a, MEMORY_CATEGORY_HOST, 60u, kinds[k]), "forced reservation accepted beyond the budget");
		memory_commit_forced(&a, MEMORY_CATEGORY_HOST, 60u, 60u, kinds[k]);
	}
	CHECK(240u == a.category[0].current && 240u == a.category[0].infra_current && 240u == a.category[0].infra_peak,
	      "forced bytes counted in current and infra_current");
	CHECK(1u == (a.over_mask & 1u) && 1u == a.category[0].overrun_episodes, "one episode started (not one per allocation)");
	CHECK(ENGINE_INFRA_FRAME_CONTEXT == a.last_overrun_kind, "the allocation that crossed the budget is the cause (2nd: 120 > 100)");
	memory_take_transitions(&a, &started, &ended);
	CHECK(1u == started && 0u == ended, "transition: started");
	memory_take_transitions(&a, &started, &ended);
	CHECK(0u == started && 0u == ended, "transitions taken once");
	/* During the episode, application requests are refused, with infra_over_budget */
	CHECK(0 == memory_reserve(&a, MEMORY_CATEGORY_HOST, 1u) && 1u == a.last_failure.infra_over_budget, "refused: infra over budget");
	/* Back under: episode ends */
	for(uint32_t k = 0; k < 3u; k++)
		memory_release_forced(&a, MEMORY_CATEGORY_HOST, 60u);
	CHECK(60u == a.category[0].infra_current && 0u == a.over_mask, "back under the budget");
	memory_take_transitions(&a, &started, &ended);
	CHECK(0u == started && 1u == ended, "transition: ended");
	CHECK(1 == take(&a, MEMORY_CATEGORY_HOST, 40u) && 0 == memory_reserve(&a, MEMORY_CATEGORY_HOST, 1u),
	      "exact boundary again with the forced bytes counted");
	/* Episode ends then starts again before memory_take_transitions: started set, ended clear */
	{
		uint64_t eb[MEMORY_CATEGORY_COUNT] = { 100u, 0, 0, 0 };
		memory_accounting ea = controlled(eb, 0u);
		CHECK(1 == memory_reserve_forced(&ea, MEMORY_CATEGORY_HOST, 110u, ENGINE_INFRA_CORE_STATE), "force over budget");
		memory_commit_forced(&ea, MEMORY_CATEGORY_HOST, 110u, 110u, ENGINE_INFRA_CORE_STATE);
		memory_release_forced(&ea, MEMORY_CATEGORY_HOST, 110u);
		CHECK(1 == memory_reserve_forced(&ea, MEMORY_CATEGORY_HOST, 110u, ENGINE_INFRA_CORE_STATE), "force over budget again");
		memory_commit_forced(&ea, MEMORY_CATEGORY_HOST, 110u, 110u, ENGINE_INFRA_CORE_STATE);
		uint32_t st = 0, en = 0;
		memory_take_transitions(&ea, &st, &en);
		CHECK(0u != (st & 1u) && 0u == (en & 1u), "episode started again before take_transitions: started bit set, ended bit clear");
		memory_release_forced(&ea, MEMORY_CATEGORY_HOST, 110u);
	}
	/* Total episode from a forced allocation */
	memory_accounting t = controlled(NULL, 50u);
	CHECK(1 == memory_reserve_forced(&t, MEMORY_CATEGORY_GPU, 51u, ENGINE_INFRA_SWAPCHAIN), "forced beyond the total");
	memory_commit_forced(&t, MEMORY_CATEGORY_GPU, 51u, 51u, ENGINE_INFRA_SWAPCHAIN);
	CHECK(MEMORY_TOTAL_BIT == t.over_mask && 1u == t.total_overrun_episodes && ENGINE_INFRA_SWAPCHAIN == t.last_overrun_kind,
	      "total episode, cause SWAPCHAIN");
	CHECK(0 == memory_reserve(&t, MEMORY_CATEGORY_HOST, 1u) && MEMORY_FAILURE_TOTAL_BUDGET == t.last_failure.reason
	      && 1u == t.last_failure.infra_over_budget, "total refusal with infra_over_budget");
	printf("  ok forced reservations (closed list only), episodes, transitions, infra_over_budget\n");
}

static void test_pure_lowered_budget_and_peaks(int* failures)
{
	uint32_t started = 0, ended = 0;
	uint64_t budgets[MEMORY_CATEGORY_COUNT] = { 0, 1000u, 0, 0 };
	memory_accounting a = controlled(budgets, 0u);
	CHECK(1 == take(&a, MEMORY_CATEGORY_GPU, 800u), "800 of 1000");
	memory_set_budget(&a, MEMORY_CATEGORY_GPU, 500u);
	CHECK(800u == a.category[1].current && 500u == a.category[1].budget, "lowering frees nothing");
	CHECK(2u == a.over_mask && 1u == a.category[1].overrun_episodes && ENGINE_INFRA_NONE == a.last_overrun_kind,
	      "lowered below use: episode with cause NONE");
	CHECK(0 == memory_reserve(&a, MEMORY_CATEGORY_GPU, 1u), "new requests refused");
	memory_set_budget(&a, MEMORY_CATEGORY_GPU, 1000u);
	memory_take_transitions(&a, &started, &ended);
	CHECK(2u == started && 2u == ended, "an episode started and ended between two reports: both transitions reported");
	CHECK(0u == a.over_mask && 1 == take(&a, MEMORY_CATEGORY_GPU, 200u) && 0 == memory_reserve(&a, MEMORY_CATEGORY_GPU, 1u),
	      "raised again: accepted up to the new budget exactly");
	memory_set_budget(&a, MEMORY_CATEGORY_GPU, 0u);
	CHECK(1 == take(&a, MEMORY_CATEGORY_GPU, 1ull << 45), "budget 0 at run time: no ceiling");
	/* Peaks */
	memory_release(&a, MEMORY_CATEGORY_GPU, 1ull << 45);
	CHECK((1000u + (1ull << 45)) == a.category[1].peak && (1000u + (1ull << 45)) == a.total_peak, "peaks kept after a release");
	memory_reset_peaks(&a);
	CHECK(1000u == a.category[1].peak && 1000u == a.total_peak, "reset: peaks = current");
	printf("  ok budgets lowered / raised at run time (nothing freed), peaks and reset\n");
}

/* ================================================================== */
/* Part 2: the engine on the fake renderer                             */
/* ================================================================== */

typedef struct world
{
	fake_gpu* gpu;
	abyssal_engine* engine;
	counting_allocator allocator;
	frame_test_pipeline plain_desc;
	uint64_t now;
	uint64_t ring_staging;      /**< Ring baseline (captured with the surface, see capture_ring): STAGING bytes the ring holds. */
	uint32_t ring_buffers;      /**< Ring baseline: GPU buffers the ring holds (0 before the device, 1 after). */
	uint64_t ring_buffer_bytes; /**< Ring baseline: logical bytes of its GPU buffer. */
} world;

static abyssal_engine_memory_config policy_config(abyssal_engine_memory_policy policy)
{
	abyssal_engine_memory_config m;
	memset(&m, 0, sizeof(m));
	m.policy = policy;
	return m;
}

/** Ring baseline, captured once the surface exists (before it: the estimate in STAGING, no GPU buffer; see 038).
 *  The ring is one fake GPU buffer of RING_SEGMENT_BYTES x frames in flight (driver size, one copy). */
static void capture_ring(world* w, int device, int* failures)
{
	const uint64_t ring = fake_gpu_logical_size(RING_SEGMENT_BYTES * RENDERER_FRAMES_IN_FLIGHT, 1u);
	if(NULL == w->engine)
		return;
	w->ring_staging = w->engine->memory.accounting.category[MEMORY_CATEGORY_STAGING].current;
	w->ring_buffers = w->gpu->buffers_live;
	w->ring_buffer_bytes = w->gpu->buffer_bytes_live;
	CHECK(ring == w->ring_staging, "ring: STAGING holds the ring (estimate before the device, its driver size after)");
	if(device)
		CHECK(1u == w->ring_buffers && ring == w->ring_buffer_bytes, "ring: one GPU buffer of the ring size");
	else
		CHECK(0u == w->ring_buffers && 0u == w->ring_buffer_bytes, "ring: no GPU buffer before the device");
}

/** Engine on the fake GPU with memory policy m; surface 64x64 when `surface`. */
static void world_open_with(world* w, const abyssal_engine_memory_config* m, int surface, int* failures)
{
	abyssal_engine_host host;
	abyssal_engine_config config;
	memset(w, 0, sizeof(*w));
	w->gpu = frame_test_gpu_new();
	frame_test_host(&host, w->gpu);
	host.log = fake_gpu_log;
	abyssal_engine_config_init(&config);
	config.sim_step_ns = STEP_NS;
	config.allocator.user = &(w->allocator);
	config.allocator.allocate = test_allocate;
	config.allocator.release = test_release;
	config.memory = *m;
	config.transient_ring_bytes = RING_SEGMENT_BYTES;
	CHECK(RETURN_SUCCESS == abyssal_engine_create(&host, &config, &(w->engine)) && NULL != w->engine, "create on the fake GPU");
	frame_test_pipeline_init(&(w->plain_desc), 0, 0);
	w->now = 1000;
	if(surface)
	{
		abyssal_engine_event ev = frame_test_event(ABYSSAL_EV_SURFACE_CREATED, 64, 64);
		CHECK(RETURN_SUCCESS == abyssal_engine_handle_events(w->engine, &ev, 1), "SURFACE_CREATED");
	}
	capture_ring(w, surface, failures);
}

static void world_open(world* w, abyssal_engine_memory_policy policy, int surface, int* failures)
{
	abyssal_engine_memory_config m = policy_config(policy);
	world_open_with(w, &m, surface, failures);
}

/** Destroy: balance 0 (host allocator and fake GPU), no WARNING at destroy (teardown balance by category). */
static void world_close(world* w, int* failures)
{
	abyssal_engine_destroy(w->engine);
	CHECK(0u == w->gpu->log_unbalanced, "teardown: every memory category balanced (no 'out of balance' WARNING)");
	CHECK(0 == w->allocator.live_blocks && 0u == w->allocator.live_bytes, "host allocator balance 0 after destroy");
	CHECK(0u == w->gpu->buffers_live && 0u == w->gpu->buffer_bytes_live, "every fake GPU buffer released after destroy");
	free(w->gpu);
}

static abyssal_engine_memory_stats stats_of(const world* w)
{
	abyssal_engine_memory_stats s;
	memset(&s, 0xA5, sizeof(s));
	(void)abyssal_engine_get_memory_stats(w->engine, &s, sizeof(s));
	return s;
}

static abyssal_engine_memory_failure failure_of(const world* w)
{
	abyssal_engine_memory_failure f;
	memset(&f, 0xA5, sizeof(f));
	(void)abyssal_engine_last_memory_failure(w->engine, &f, sizeof(f));
	return f;
}

/** Logical bytes in use (current + pending) of a category, white box. */
static uint64_t used_of(const world* w, memory_category c)
{
	const memory_category_account* a = &(w->engine->memory.accounting.category[c]);
	return a->current + a->pending;
}

static abyssal_engine_buffer_desc buffer_desc(uint64_t size, abyssal_engine_update_rate rate, const void* data)
{
	abyssal_engine_buffer_desc desc;
	memset(&desc, 0, sizeof(desc));
	desc.size = size;
	desc.usage = ABYSSAL_BUFFER_USAGE_VERTEX;
	desc.update_rate = rate;
	desc.initial_data = data;
	return desc;
}

static void frame_begin(world* w)
{
	w->now += STEP_NS;
	(void)abyssal_engine_frame_begin(w->engine, w->now, NULL, 0, NULL, 0);
}

static abyssal_engine_acquired_frame* frame_acquire(world* w)
{
	abyssal_engine_acquired_frame* frame = NULL;
	abyssal_engine_frame_skip skip = ABYSSAL_FRAME_SKIP_ERROR;
	(void)abyssal_engine_frame_acquire(w->engine, &frame, &skip);
	return (ABYSSAL_FRAME_RENDERED == skip) ? frame : NULL;
}

/** n frames without pass; stats of the last one in *last (may be NULL). */
static void empty_frames(world* w, uint32_t n, abyssal_engine_frame_stats* last)
{
	abyssal_engine_frame_stats stats;
	for(uint32_t i = 0; i < n; i++)
	{
		frame_begin(w);
		(void)frame_acquire(w);
		(void)abyssal_engine_frame_end(w->engine, &stats, sizeof(stats));
	}
	if(NULL != last)
		*last = stats;
}

/** Create + destroy + retire one buffer so the pool keeps its first block (host comparisons block for block). */
static void pregrow_buffers(world* w)
{
	abyssal_engine_buffer b = { 0 };
	abyssal_engine_buffer_desc d = buffer_desc(4, ABYSSAL_UPDATE_STATIC, NULL);
	(void)abyssal_engine_create_buffer(w->engine, &d, &b);
	(void)abyssal_engine_destroy_buffer(w->engine, b);
	empty_frames(w, 3, NULL);
}

/** Snapshot of everything a refused creation must leave unchanged. */
typedef struct snapshot
{
	memory_accounting accounting;
	long host_blocks;
	size_t host_bytes;
	uint32_t gpu_buffers;
	uint64_t gpu_bytes;
	uint32_t live_buffers, live_pipelines;
	uint32_t uploads;
} snapshot;

static snapshot snap(const world* w)
{
	snapshot s;
	memset(&s, 0, sizeof(s));
	s.accounting = w->engine->memory.accounting;
	s.host_blocks = w->allocator.live_blocks;
	s.host_bytes = w->allocator.live_bytes;
	s.gpu_buffers = w->gpu->buffers_live;
	s.gpu_bytes = w->gpu->buffer_bytes_live;
	s.live_buffers = w->engine->buffers.pool.live_count;
	s.live_pipelines = w->engine->pipelines.pool.live_count;
	s.uploads = w->engine->buffers.upload_count;
	return s;
}

/** Nothing changed since before but the refusal counters and the failure detail of `refused` (the category refusals + 1).
 *  host_records: HOST allocations made and released during the call (an upload record) may move the HOST
 *  allocation counter; bytes, peaks and blocks must not. */
static int unchanged_but_refusal_with(const world* w, const snapshot* before, memory_category refused, int total, int host_records)
{
	snapshot now = snap(w);
	memory_accounting expect = before->accounting;
	if(host_records)
		expect.category[MEMORY_CATEGORY_HOST].allocations = now.accounting.category[MEMORY_CATEGORY_HOST].allocations;
	expect.category[refused].refusals++;
	if(total)
		expect.total_refusals++;
	expect.last_failure = now.accounting.last_failure;
	return 0 == memcmp(&expect, &(now.accounting), sizeof(expect)) && before->host_blocks == now.host_blocks
	       && before->host_bytes == now.host_bytes && before->gpu_buffers == now.gpu_buffers && before->gpu_bytes == now.gpu_bytes
	       && before->live_buffers == now.live_buffers && before->live_pipelines == now.live_pipelines && before->uploads == now.uploads;
}

static int unchanged_but_refusal(const world* w, const snapshot* before, memory_category refused, int total)
{
	return unchanged_but_refusal_with(w, before, refused, total, 0);
}

/* ------------------------------------------------------------------ */
/* Boundaries through the public API                                   */
/* ------------------------------------------------------------------ */

static void test_gpu_boundary(int* failures)
{
	world w;
	world_open(&w, ABYSSAL_MEMORY_POLICY_CONTROLLED, 1, failures);
	pregrow_buffers(&w);
	const uint64_t sizes[3] = { 1u, 300u, 4096u };
	for(uint32_t s = 0; s < 3u; s++)
	{
		const uint64_t logical = fake_gpu_logical_size(sizes[s], 1u);
		const uint64_t used = used_of(&w, MEMORY_CATEGORY_GPU);
		abyssal_engine_buffer b = { 0 };
		abyssal_engine_buffer_desc d = buffer_desc(sizes[s], ABYSSAL_UPDATE_STATIC, NULL);
		/* Budget = exactly what the buffer needs: accepted */
		CHECK(RETURN_SUCCESS == abyssal_engine_set_memory_budget(w.engine, ABYSSAL_MEMORY_GPU, used + logical), "set GPU budget");
		CHECK(RETURN_SUCCESS == abyssal_engine_create_buffer(w.engine, &d, &b) && 0u != b.id, "GPU budget exactly reached: accepted");
		CHECK(used + logical == used_of(&w, MEMORY_CATEGORY_GPU), "the buffer holds its driver size");
		CHECK(RETURN_SUCCESS == abyssal_engine_destroy_buffer(w.engine, b), "destroy");
		empty_frames(&w, 3, NULL);
		/* One byte less: refused, complete rollback */
		CHECK(RETURN_SUCCESS == abyssal_engine_set_memory_budget(w.engine, ABYSSAL_MEMORY_GPU, used + logical - 1u), "budget - 1");
		const snapshot before = snap(&w);
		w.gpu->log_warnings = 0;
		const uint32_t prepared = w.gpu->buffers_prepared;
		abyssal_engine_buffer r = { 99 };
		CHECK(MEMORY_BUDGET_EXCEEDED_EXCEPTION == abyssal_engine_create_buffer(w.engine, &d, &r) && 0u == r.id,
		      "one byte over the GPU budget: MEMORY_BUDGET_EXCEEDED, out zeroed");
		CHECK(unchanged_but_refusal(&w, &before, MEMORY_CATEGORY_GPU, 0), "refusal: accounting, pool, host and GPU unchanged");
		CHECK(prepared == w.gpu->buffers_prepared, "the prepared backend buffer was released");
		const abyssal_engine_memory_failure f = failure_of(&w);
		CHECK(ABYSSAL_MEMORY_FAILURE_BUDGET == f.reason && ABYSSAL_MEMORY_GPU == f.category && logical == f.requested
		      && used == f.used && used + logical - 1u == f.budget && 0u == f.infra_over_budget,
		      "refusal detail: GPU, driver size requested, used, budget");
		CHECK(MEMORY_BUDGET_EXCEEDED_EXCEPTION == abyssal_engine_last_error(w.engine).code, "last_error = MEMORY_BUDGET_EXCEEDED");
		CHECK(1u == w.gpu->log_warnings && NULL != strstr(w.gpu->last_log, "GPU request") && 0u == w.gpu->log_errors,
		      "one WARNING for the final refusal, no ERROR");
		CHECK((s + 1u) == stats_of(&w).category[ABYSSAL_MEMORY_GPU].refusals, "public refusal counter");
	}
	CHECK(RETURN_SUCCESS == abyssal_engine_set_memory_budget(w.engine, ABYSSAL_MEMORY_GPU, 0u), "no ceiling");
	world_close(&w, failures);
	printf("  ok GPU boundary through create_buffer (3 sizes: exact accepted, -1 refused, rollback, detail)\n");
}

/** Reclaimer that "frees" by lifting the ceiling of the refused category (rescues any request). */
static void lift_ceiling(void* user, abyssal_engine* engine, const abyssal_engine_memory_failure* need)
{
	(*(uint32_t*)user)++;
	if(ABYSSAL_MEMORY_CATEGORY_COUNT > need->category && 0u < need->requested)
		(void)abyssal_engine_set_memory_budget(engine, need->category, ABYSSAL_MEMORY_UNLIMITED);
}

static void test_staging_boundary(int* failures)
{
	world w;
	world_open(&w, ABYSSAL_MEMORY_POLICY_CONTROLLED, 1, failures);
	unsigned char data[100], patch[100];
	for(uint32_t i = 0; i < sizeof(data); i++)
	{
		data[i] = (unsigned char)i;
		patch[i] = (unsigned char)(255u - i);
	}
	abyssal_engine_buffer b = { 0 };
	abyssal_engine_buffer_desc d = buffer_desc(sizeof(data), ABYSSAL_UPDATE_STATIC, data);
	CHECK(RETURN_SUCCESS == abyssal_engine_create_buffer(w.engine, &d, &b), "STATIC buffer");
	empty_frames(&w, 3, NULL); /* initial staging uploaded and retired */
	const uint64_t staging = fake_gpu_logical_size(sizeof(patch), 1u);
	const uint64_t used = used_of(&w, MEMORY_CATEGORY_STAGING);
	CHECK(w.ring_staging == used, "no staging held beyond the ring once the upload retired");
	/* STATIC update over the STAGING budget (the ring + one upload, one byte less): refused cleanly, nothing queued, contents unchanged */
	CHECK(RETURN_SUCCESS == abyssal_engine_set_memory_budget(w.engine, ABYSSAL_MEMORY_STAGING, w.ring_staging + staging - 1u), "STAGING budget - 1");
	const snapshot before = snap(&w);
	CHECK(MEMORY_BUDGET_EXCEEDED_EXCEPTION == abyssal_engine_update_buffer(w.engine, b, 0, patch, sizeof(patch)),
	      "STATIC update over the STAGING budget refused");
	CHECK(unchanged_but_refusal_with(&w, &before, MEMORY_CATEGORY_STAGING, 0, 1), "nothing queued, nothing kept (the upload record came and went)");
	CHECK(ABYSSAL_MEMORY_STAGING == failure_of(&w).category && staging == failure_of(&w).requested, "detail: STAGING");
	empty_frames(&w, 2, NULL);
	uint32_t slot = 0;
	CHECK(buffer_store_find(&(w.engine->buffers), b, &slot), "slot");
	CHECK(0 == memcmp(fake_buffer_bytes(buffer_store_backend(&(w.engine->buffers), slot), 0), data, sizeof(data)),
	      "the buffer kept its previous contents");
	/* Exactly the budget: accepted, uploaded */
	CHECK(RETURN_SUCCESS == abyssal_engine_set_memory_budget(w.engine, ABYSSAL_MEMORY_STAGING, w.ring_staging + staging), "STAGING budget exact");
	CHECK(RETURN_SUCCESS == abyssal_engine_update_buffer(w.engine, b, 0, patch, sizeof(patch)), "update at the exact budget accepted");
	CHECK(w.ring_staging + staging == used_of(&w, MEMORY_CATEGORY_STAGING), "staging held until its frame retires");
	w.gpu->hold_fences = 1;
	empty_frames(&w, 1, NULL);
	CHECK(staging == stats_of(&w).category[ABYSSAL_MEMORY_STAGING].pending_release
	      && 0u == stats_of(&w).category[ABYSSAL_MEMORY_GPU].pending_release, "submitted staging pending in STAGING (not GPU)");
	w.gpu->hold_fences = 0;
	empty_frames(&w, 3, NULL);
	CHECK(0 == memcmp(fake_buffer_bytes(buffer_store_backend(&(w.engine->buffers), slot), 0), patch, sizeof(patch)),
	      "the update reached the buffer");
	CHECK(w.ring_staging == used_of(&w, MEMORY_CATEGORY_STAGING) && 0u == stats_of(&w).category[ABYSSAL_MEMORY_STAGING].pending_release,
	      "staging released after its frame");
	/* A reclaimer rescues a STATIC update over the STAGING budget: one retry, the update is queued */
	uint32_t lifts = 0;
	CHECK(RETURN_SUCCESS == abyssal_engine_set_memory_budget(w.engine, ABYSSAL_MEMORY_STAGING, w.ring_staging + staging - 1u), "STAGING budget - 1 again");
	CHECK(RETURN_SUCCESS == abyssal_engine_add_memory_reclaimer(w.engine, lift_ceiling, &lifts), "lifting reclaimer");
	CHECK(RETURN_SUCCESS == abyssal_engine_update_buffer(w.engine, b, 0, data, sizeof(data)), "update rescued by the reclaimer");
	CHECK(1u == lifts && w.ring_staging + staging == used_of(&w, MEMORY_CATEGORY_STAGING), "reclaimer called once, staging taken by the retry");
	empty_frames(&w, 3, NULL);
	CHECK(0 == memcmp(fake_buffer_bytes(buffer_store_backend(&(w.engine->buffers), slot), 0), data, sizeof(data)), "rescued update reached the buffer");
	world_close(&w, failures);
	printf("  ok STAGING boundary through STATIC update_buffer (refused cleanly, contents kept, exact accepted)\n");
}

static void test_host_boundary_pipeline(int* failures)
{
	world w;
	world_open(&w, ABYSSAL_MEMORY_POLICY_CONTROLLED, 1, failures);
	abyssal_engine_graphics_pipeline p = { 0 };
	/* Grow the pipeline pool once, then measure the HOST bytes of one pipeline */
	CHECK(RETURN_SUCCESS == abyssal_engine_create_graphics_pipeline(w.engine, &(w.plain_desc.desc), &p), "first pipeline");
	CHECK(RETURN_SUCCESS == abyssal_engine_destroy_graphics_pipeline(w.engine, p), "destroy");
	empty_frames(&w, 3, NULL);
	const uint64_t base = used_of(&w, MEMORY_CATEGORY_HOST);
	CHECK(RETURN_SUCCESS == abyssal_engine_create_graphics_pipeline(w.engine, &(w.plain_desc.desc), &p), "measure");
	const uint64_t delta = used_of(&w, MEMORY_CATEGORY_HOST) - base;
	CHECK(0u < delta, "a pipeline holds HOST bytes (its description copy)");
	CHECK(delta == stats_of(&w).category[ABYSSAL_MEMORY_HOST].current - base, "public current = white box");
	CHECK(RETURN_SUCCESS == abyssal_engine_destroy_graphics_pipeline(w.engine, p), "destroy");
	CHECK(delta == stats_of(&w).category[ABYSSAL_MEMORY_HOST].pending_release, "pending_release = the copy until retired");
	empty_frames(&w, 3, NULL);
	CHECK(0u == stats_of(&w).category[ABYSSAL_MEMORY_HOST].pending_release && base == used_of(&w, MEMORY_CATEGORY_HOST),
	      "pending_release back to 0, HOST back to base");
	CHECK(RETURN_SUCCESS == abyssal_engine_set_memory_budget(w.engine, ABYSSAL_MEMORY_HOST, base + delta), "HOST budget exact");
	CHECK(RETURN_SUCCESS == abyssal_engine_create_graphics_pipeline(w.engine, &(w.plain_desc.desc), &p) && 0u != p.id,
	      "pipeline at the exact HOST budget accepted");
	CHECK(RETURN_SUCCESS == abyssal_engine_destroy_graphics_pipeline(w.engine, p), "destroy");
	empty_frames(&w, 3, NULL);
	CHECK(RETURN_SUCCESS == abyssal_engine_set_memory_budget(w.engine, ABYSSAL_MEMORY_HOST, base + delta - 1u), "HOST budget - 1");
	const snapshot before = snap(&w);
	abyssal_engine_graphics_pipeline r = { 7 };
	CHECK(MEMORY_BUDGET_EXCEEDED_EXCEPTION == abyssal_engine_create_graphics_pipeline(w.engine, &(w.plain_desc.desc), &r) && 0u == r.id,
	      "pipeline one byte over the HOST budget refused");
	CHECK(unchanged_but_refusal(&w, &before, MEMORY_CATEGORY_HOST, 0), "pipeline refusal: complete rollback");
	CHECK(ABYSSAL_MEMORY_HOST == failure_of(&w).category && ABYSSAL_MEMORY_FAILURE_BUDGET == failure_of(&w).reason, "detail: HOST");
	/* A reclaimer rescues the pipeline (it lifts the ceiling): one retry, no refusal counted */
	uint32_t lifts = 0;
	CHECK(RETURN_SUCCESS == abyssal_engine_add_memory_reclaimer(w.engine, lift_ceiling, &lifts), "lifting reclaimer");
	CHECK(RETURN_SUCCESS == abyssal_engine_create_graphics_pipeline(w.engine, &(w.plain_desc.desc), &r) && 0u != r.id,
	      "pipeline rescued by the reclaimer");
	CHECK(1u == lifts && 1u == stats_of(&w).category[ABYSSAL_MEMORY_HOST].refusals, "reclaimer called once, the rescue is no refusal");
	CHECK(RETURN_SUCCESS == abyssal_engine_set_memory_budget(w.engine, ABYSSAL_MEMORY_HOST, ABYSSAL_MEMORY_UNLIMITED), "unlimited");
	world_close(&w, failures);
	printf("  ok HOST boundary through create_graphics_pipeline (exact accepted, -1 refused, rollback, reclaimer rescue)\n");
}

static void test_total_boundary(int* failures)
{
	world w;
	world_open(&w, ABYSSAL_MEMORY_POLICY_CONTROLLED, 1, failures);
	pregrow_buffers(&w);
	const uint64_t logical = fake_gpu_logical_size(1000u, RENDERER_FRAMES_IN_FLIGHT);
	abyssal_engine_buffer_desc d = buffer_desc(1000u, ABYSSAL_UPDATE_DYNAMIC, NULL);
	const uint64_t total = memory_total_used(&(w.engine->memory.accounting));
	abyssal_engine_buffer b = { 0 };
	CHECK(RETURN_SUCCESS == abyssal_engine_set_memory_total_budget(w.engine, total + logical), "total exact");
	CHECK(RETURN_SUCCESS == abyssal_engine_create_buffer(w.engine, &d, &b), "DYNAMIC buffer at the exact total accepted");
	CHECK(RETURN_SUCCESS == abyssal_engine_destroy_buffer(w.engine, b), "destroy");
	empty_frames(&w, 3, NULL);
	CHECK(RETURN_SUCCESS == abyssal_engine_set_memory_total_budget(w.engine, total + logical - 1u), "total - 1");
	const snapshot before = snap(&w);
	CHECK(MEMORY_BUDGET_EXCEEDED_EXCEPTION == abyssal_engine_create_buffer(w.engine, &d, &b), "one byte over the total refused");
	CHECK(unchanged_but_refusal(&w, &before, MEMORY_CATEGORY_GPU, 1), "total refusal: rollback, category + total refusals");
	const abyssal_engine_memory_failure f = failure_of(&w);
	CHECK(ABYSSAL_MEMORY_FAILURE_TOTAL_BUDGET == f.reason && ABYSSAL_MEMORY_GPU == f.category && logical == f.requested
	      && total == f.used && total + logical - 1u == f.budget, "total refusal detail");
	const abyssal_engine_memory_stats s = stats_of(&w);
	CHECK(1u == s.total_refusals && 1u == s.category[ABYSSAL_MEMORY_GPU].refusals && total + logical - 1u == s.total_budget,
	      "public total counters");
	/* No ceiling on the categories but the total: a category without ceiling is still limited */
	CHECK(0u == s.category[ABYSSAL_MEMORY_GPU].budget, "GPU has no ceiling of its own");
	CHECK(RETURN_SUCCESS == abyssal_engine_set_memory_total_budget(w.engine, 0u), "total off");
	CHECK(RETURN_SUCCESS == abyssal_engine_create_buffer(w.engine, &d, &b), "accepted without the total");
	world_close(&w, failures);
	printf("  ok total boundary through create_buffer (DYNAMIC x2 copies, detail, counters)\n");
}

/* ------------------------------------------------------------------ */
/* Forced infrastructure, render-target-sized request, overruns        */
/* ------------------------------------------------------------------ */

static void test_forced_infrastructure(int* failures)
{
	world w;
	abyssal_engine_memory_config m = policy_config(ABYSSAL_MEMORY_POLICY_CONTROLLED);
	m.budget[ABYSSAL_MEMORY_HOST] = 1u;
	m.budget[ABYSSAL_MEMORY_GPU] = 1u;
	world_open_with(&w, &m, 0, failures);
	/* The central state is forced: create succeeded, HOST counted above its budget, reported once */
	const size_t state = w.engine->state_size;
	abyssal_engine_memory_stats s = stats_of(&w);
	CHECK(state == s.category[ABYSSAL_MEMORY_HOST].current && state == s.category[ABYSSAL_MEMORY_HOST].infra_current,
	      "CORE_STATE counted in HOST infrastructure");
	CHECK(1u == s.category[ABYSSAL_MEMORY_HOST].overrun_episodes && 0u != (s.over_budget_mask & (1u << ABYSSAL_MEMORY_HOST))
	      && ABYSSAL_MEMORY_INFRA_CORE_STATE == s.last_overrun_infra, "HOST overrun episode caused by CORE_STATE");
	CHECK(1u == w.gpu->log_warnings && NULL != strstr(w.gpu->last_log, "CORE_STATE"), "one WARNING naming CORE_STATE");
	/* The swapchain is forced: SURFACE_CREATED succeeds, GPU counted above its budget */
	abyssal_engine_event ev = frame_test_event(ABYSSAL_EV_SURFACE_CREATED, 64, 64);
	CHECK(RETURN_SUCCESS == abyssal_engine_handle_events(w.engine, &ev, 1), "SURFACE_CREATED beyond the GPU budget");
	s = stats_of(&w);
	CHECK(fake_gpu_swapchain_bytes(64, 64) == s.category[ABYSSAL_MEMORY_GPU].infra_current
	      && s.category[ABYSSAL_MEMORY_GPU].infra_current == s.category[ABYSSAL_MEMORY_GPU].current, "SWAPCHAIN estimate counted in GPU");
	CHECK(1u == s.category[ABYSSAL_MEMORY_GPU].overrun_episodes && ABYSSAL_MEMORY_INFRA_SWAPCHAIN == s.last_overrun_infra,
	      "GPU episode caused by SWAPCHAIN");
	/* The ring's record is HOST memory: the exceeded HOST budget refuses it (it is not forced), so the ring is reported
	 * (one ERROR at its creation, one WARNING for the episode) and stays absent; the swapchain adds its own WARNING */
	CHECK(NULL == w.engine->transient.buffer, "ring not created under the exceeded HOST budget");
	CHECK(1u == w.gpu->log_errors, "ring creation refused: one ERROR");
	CHECK(3u == w.gpu->log_warnings && NULL != strstr(w.gpu->last_log, "SWAPCHAIN"), "CORE_STATE, ring and SWAPCHAIN: 3 WARNINGs, the last naming SWAPCHAIN");
	/* The engine presents; the mask is set on every frame of the episode */
	abyssal_engine_frame_stats fs;
	empty_frames(&w, 100, &fs);
	CHECK(1u == fs.rendered && ((1u << ABYSSAL_MEMORY_HOST) | (1u << ABYSSAL_MEMORY_GPU)) == fs.over_budget_mask,
	      "frames render; over_budget_mask = HOST | GPU");
	CHECK(3u == w.gpu->log_warnings, "no WARNING per frame");
	CHECK(1u == w.gpu->log_errors, "no ERROR per frame: the ring is not retried into a new error every frame");
	/* Application requests get NO exemption, a render-target-sized buffer included */
	abyssal_engine_buffer b = { 0 };
	abyssal_engine_buffer_desc small = buffer_desc(16, ABYSSAL_UPDATE_STATIC, NULL);
	CHECK(MEMORY_BUDGET_EXCEEDED_EXCEPTION == abyssal_engine_create_buffer(w.engine, &small, &b), "app buffer refused (HOST slot)");
	CHECK(1u == failure_of(&w).infra_over_budget, "detail: the ceiling is exceeded by infrastructure alone");
	CHECK(RETURN_SUCCESS == abyssal_engine_set_memory_budget(w.engine, ABYSSAL_MEMORY_HOST, 0u), "HOST without ceiling");
	CHECK(RETURN_SUCCESS == abyssal_engine_set_memory_budget(w.engine, ABYSSAL_MEMORY_GPU, fake_gpu_swapchain_bytes(64, 64) + 1024u),
	      "GPU budget = swapchain + 1 KiB");
	abyssal_engine_buffer_desc target = buffer_desc(1920ull * 1080ull * 4ull, ABYSSAL_UPDATE_STATIC, NULL);
	CHECK(MEMORY_BUDGET_EXCEEDED_EXCEPTION == abyssal_engine_create_buffer(w.engine, &target, &b),
	      "a render-target-sized buffer (1920x1080x4) gets no exemption");
	CHECK(fake_gpu_logical_size(1920ull * 1080ull * 4ull, 1u) == failure_of(&w).requested && 0u == failure_of(&w).infra_over_budget,
	      "detail of the render-target-sized refusal");
	CHECK(RETURN_SUCCESS == abyssal_engine_create_buffer(w.engine, &small, &b), "a buffer that fits is accepted");
	CHECK(0u == (stats_of(&w).over_budget_mask & (1u << ABYSSAL_MEMORY_GPU)), "GPU back under its budget");
	CHECK(RETURN_SUCCESS == abyssal_engine_destroy_buffer(w.engine, b), "destroy");
	empty_frames(&w, 3, NULL);

	/* Resize beyond the budget: ONE warning and one episode after 100 frames, INFO when raised */
	CHECK(RETURN_SUCCESS == abyssal_engine_set_memory_budget(w.engine, ABYSSAL_MEMORY_GPU, fake_gpu_swapchain_bytes(64, 64)),
	      "GPU budget = the swapchain exactly");
	const uint64_t episodes = stats_of(&w).category[ABYSSAL_MEMORY_GPU].overrun_episodes;
	const uint32_t warnings = w.gpu->log_warnings;
	const uint32_t infos = w.gpu->log_infos;
	abyssal_engine_event resize = frame_test_event(ABYSSAL_EV_SURFACE_RESIZED, 128, 128);
	CHECK(RETURN_SUCCESS == abyssal_engine_handle_events(w.engine, &resize, 1), "resize beyond the budget succeeds");
	empty_frames(&w, 100, &fs);
	s = stats_of(&w);
	CHECK(episodes + 1u == s.category[ABYSSAL_MEMORY_GPU].overrun_episodes && warnings + 1u == w.gpu->log_warnings,
	      "resize: one episode, one WARNING after 100 frames");
	CHECK(1u == fs.rendered && 0u != (fs.over_budget_mask & (1u << ABYSSAL_MEMORY_GPU)), "frames still rendered, mask set");
	CHECK(fake_gpu_swapchain_bytes(128, 128) == s.category[ABYSSAL_MEMORY_GPU].infra_current
	      && fake_gpu_swapchain_bytes(128, 128) == s.category[ABYSSAL_MEMORY_GPU].infra_peak, "estimate follows the swapchain");
	CHECK(RETURN_SUCCESS == abyssal_engine_set_memory_budget(w.engine, ABYSSAL_MEMORY_GPU, fake_gpu_swapchain_bytes(128, 128)),
	      "budget raised to the new swapchain");
	CHECK(infos + 1u == w.gpu->log_infos && NULL != strstr(w.gpu->last_log, "back under"), "INFO: end of the episode");
	empty_frames(&w, 1, &fs);
	CHECK(0u == (fs.over_budget_mask & (1u << ABYSSAL_MEMORY_GPU)), "mask cleared");
	/* Surface destroyed: the swapchain estimate leaves the GPU category */
	abyssal_engine_event gone = frame_test_event(ABYSSAL_EV_SURFACE_DESTROYED, 0, 0);
	CHECK(RETURN_SUCCESS == abyssal_engine_handle_events(w.engine, &gone, 1), "SURFACE_DESTROYED");
	CHECK(0u == stats_of(&w).category[ABYSSAL_MEMORY_GPU].infra_current, "no swapchain, no estimate");
	world_close(&w, failures);
	printf("  ok forced infrastructure (CORE_STATE, SWAPCHAIN) counted and reported, no exemption for the application\n");
}

/* ------------------------------------------------------------------ */
/* Budgets lowered at run time                                         */
/* ------------------------------------------------------------------ */

static void test_lowered_at_run_time(int* failures)
{
	world w;
	world_open(&w, ABYSSAL_MEMORY_POLICY_CONTROLLED, 1, failures);
	unsigned char data[64];
	memset(data, 0x3C, sizeof(data));
	abyssal_engine_buffer a = { 0 }, b = { 0 }, c = { 0 };
	abyssal_engine_buffer_desc d = buffer_desc(sizeof(data), ABYSSAL_UPDATE_STATIC, data);
	CHECK(RETURN_SUCCESS == abyssal_engine_create_buffer(w.engine, &d, &a) && RETURN_SUCCESS == abyssal_engine_create_buffer(w.engine, &d, &b),
	      "two buffers");
	empty_frames(&w, 3, NULL);
	const uint64_t used = used_of(&w, MEMORY_CATEGORY_GPU);
	w.gpu->log_warnings = 0;
	CHECK(RETURN_SUCCESS == abyssal_engine_set_memory_budget(w.engine, ABYSSAL_MEMORY_GPU, used / 2u), "lowered to half the use");
	abyssal_engine_memory_stats s = stats_of(&w);
	CHECK(used == s.category[ABYSSAL_MEMORY_GPU].current && used / 2u == s.category[ABYSSAL_MEMORY_GPU].budget, "nothing freed");
	CHECK(1u == s.category[ABYSSAL_MEMORY_GPU].overrun_episodes && ABYSSAL_MEMORY_INFRA_NONE == s.last_overrun_infra
	      && 1u == w.gpu->log_warnings, "episode reported once (cause: lowered budget)");
	CHECK(RETURN_SUCCESS == abyssal_engine_buffer_status(w.engine, a) && RETURN_SUCCESS == abyssal_engine_buffer_status(w.engine, b),
	      "existing buffers stay usable");
	CHECK(MEMORY_BUDGET_EXCEEDED_EXCEPTION == abyssal_engine_create_buffer(w.engine, &d, &c), "new buffer refused");
	abyssal_engine_frame_stats fs;
	empty_frames(&w, 5, &fs);
	CHECK(1u == fs.rendered && (1u << ABYSSAL_MEMORY_GPU) == fs.over_budget_mask, "rendering goes on, mask = GPU");
	CHECK(RETURN_SUCCESS == abyssal_engine_set_memory_budget(w.engine, ABYSSAL_MEMORY_GPU, used + fake_gpu_logical_size(sizeof(data), 1u)),
	      "raised again");
	CHECK(RETURN_SUCCESS == abyssal_engine_create_buffer(w.engine, &d, &c), "accepted again");
	CHECK(INVALID_PARAMETER_EXCEPTION == abyssal_engine_set_memory_budget(w.engine, ABYSSAL_MEMORY_CATEGORY_COUNT, 1u),
	      "category out of range refused");
	CHECK(NULL_POINTER_EXCEPTION == abyssal_engine_set_memory_budget(NULL, ABYSSAL_MEMORY_GPU, 1u), "NULL engine");
	world_close(&w, failures);
	printf("  ok budgets lowered below use at run time (nothing freed, new refused, raised again accepted)\n");
}

/* ------------------------------------------------------------------ */
/* Reclaimers                                                          */
/* ------------------------------------------------------------------ */

typedef struct reclaim_probe
{
	world* w;
	abyssal_engine_buffer victim;  /**< Destroyed by the reclaimer when non-zero. */
	uint32_t calls;
	abyssal_engine_memory_failure need;
	int nested_create;             /**< Try a creation inside the reclaimer. */
	abyssal_engine_status nested_status;
	int remove_self;
} reclaim_probe;

static void reclaimer(void* user, abyssal_engine* engine, const abyssal_engine_memory_failure* need)
{
	reclaim_probe* p = (reclaim_probe*)user;
	p->calls++;
	p->need = *need;
	if(p->nested_create)
	{
		abyssal_engine_buffer n = { 0 };
		abyssal_engine_buffer_desc d = buffer_desc(1u << 20, ABYSSAL_UPDATE_STATIC, NULL);
		p->nested_status = abyssal_engine_create_buffer(engine, &d, &n);
	}
	if(0u != p->victim.id)
	{
		(void)abyssal_engine_destroy_buffer(engine, p->victim);
		p->victim.id = 0;
	}
	if(p->remove_self)
		(void)abyssal_engine_remove_memory_reclaimer(engine, reclaimer, user);
}

static void test_reclaimers(int* failures)
{
	world w;
	world_open(&w, ABYSSAL_MEMORY_POLICY_CONTROLLED, 1, failures);
	pregrow_buffers(&w);
	reclaim_probe probe;
	memset(&probe, 0, sizeof(probe));
	probe.w = &w;
	CHECK(NULL_POINTER_EXCEPTION == abyssal_engine_add_memory_reclaimer(w.engine, NULL, &probe), "NULL reclaimer");
	CHECK(RETURN_SUCCESS == abyssal_engine_add_memory_reclaimer(w.engine, reclaimer, &probe), "add");
	CHECK(INVALID_PARAMETER_EXCEPTION == abyssal_engine_add_memory_reclaimer(w.engine, reclaimer, &probe), "same pair twice refused");
	const uint64_t logical = fake_gpu_logical_size(1000u, 1u);
	abyssal_engine_buffer_desc d = buffer_desc(1000u, ABYSSAL_UPDATE_STATIC, NULL);
	abyssal_engine_buffer victim = { 0 }, b = { 0 };
	CHECK(RETURN_SUCCESS == abyssal_engine_set_memory_budget(w.engine, ABYSSAL_MEMORY_GPU, used_of(&w, MEMORY_CATEGORY_GPU) + logical),
	      "room for one buffer");
	CHECK(RETURN_SUCCESS == abyssal_engine_create_buffer(w.engine, &d, &victim), "victim");
	CHECK(0u == probe.calls, "no reclaimer call when the request fits");
	empty_frames(&w, 1, NULL); /* the victim is used by a submitted frame: its release must wait for the GPU */
	w.gpu->hold_fences = 1;
	frame_begin(&w);
	(void)frame_acquire(&w);
	(void)abyssal_engine_frame_end(w.engine, NULL, 0);
	/* 1. The reclaimer frees enough: the request is rescued (deferred destruction released by a device wait) */
	probe.victim = victim;
	const uint64_t idle = w.gpu->idle_waits;
	CHECK(RETURN_SUCCESS == abyssal_engine_create_buffer(w.engine, &d, &b) && 0u != b.id, "rescued by the reclaimer");
	CHECK(1u == probe.calls && ABYSSAL_MEMORY_FAILURE_BUDGET == probe.need.reason && ABYSSAL_MEMORY_GPU == probe.need.category
	      && logical == probe.need.requested, "reclaimer called once with the refused request");
	CHECK(idle + 1u == w.gpu->idle_waits && 0u == w.engine->retire.count, "the deferred destruction was released (one device wait)");
	CHECK(RESOURCE_INVALID_HANDLE_EXCEPTION == abyssal_engine_buffer_status(w.engine, victim), "victim destroyed");
	CHECK(0u == stats_of(&w).category[ABYSSAL_MEMORY_GPU].refusals, "a rescued request is not a refusal");
	w.gpu->hold_fences = 0;
	/* 2. A reclaimer that frees nothing: called once, the refusal is final */
	abyssal_engine_buffer r = { 0 };
	const uint64_t idle_before = w.gpu->idle_waits;
	CHECK(MEMORY_BUDGET_EXCEEDED_EXCEPTION == abyssal_engine_create_buffer(w.engine, &d, &r), "nothing freed: refused");
	CHECK(2u == probe.calls && 1u == stats_of(&w).category[ABYSSAL_MEMORY_GPU].refusals, "called once more, one refusal");
	CHECK(idle_before == w.gpu->idle_waits, "nothing queued for release: no device wait");
	/* 3. Rescue inside a frame (update phase) */
	probe.victim = b;
	frame_begin(&w);
	CHECK(RETURN_SUCCESS == abyssal_engine_create_buffer(w.engine, &d, &r), "rescued in the update phase of a frame");
	(void)frame_acquire(&w);
	(void)abyssal_engine_frame_end(w.engine, NULL, 0);
	CHECK(3u == probe.calls, "third call");
	/* 4. A creation inside the reclaimer is never rescued itself (no recursion) */
	probe.nested_create = 1;
	CHECK(MEMORY_BUDGET_EXCEEDED_EXCEPTION == abyssal_engine_create_buffer(w.engine, &d, &b), "refused");
	CHECK(4u == probe.calls && MEMORY_BUDGET_EXCEEDED_EXCEPTION == probe.nested_status, "nested creation refused without recursion");
	probe.nested_create = 0;
	/* 5. Lowering a budget below the use calls the reclaimers once (requested 0) */
	CHECK(RETURN_SUCCESS == abyssal_engine_set_memory_budget(w.engine, ABYSSAL_MEMORY_GPU, 1u), "lowered below use");
	CHECK(5u == probe.calls && 0u == probe.need.requested && 1u == probe.need.budget && ABYSSAL_MEMORY_FAILURE_BUDGET == probe.need.reason
	      && ABYSSAL_MEMORY_GPU == probe.need.category, "reclaimers asked to release (category budget)");
	CHECK(RETURN_SUCCESS == abyssal_engine_set_memory_budget(w.engine, ABYSSAL_MEMORY_GPU, 0u), "GPU without ceiling");
	CHECK(RETURN_SUCCESS == abyssal_engine_set_memory_total_budget(w.engine, 2u), "total lowered below use");
	CHECK(6u == probe.calls && ABYSSAL_MEMORY_FAILURE_TOTAL_BUDGET == probe.need.reason && 2u == probe.need.budget
	      && memory_total_used(&(w.engine->memory.accounting)) == probe.need.used, "reclaimers asked to release (total budget)");
	CHECK(RETURN_SUCCESS == abyssal_engine_set_memory_total_budget(w.engine, 0u), "total off");
	CHECK(6u == probe.calls, "raising a budget calls no reclaimer");
	CHECK(RETURN_SUCCESS == abyssal_engine_set_memory_budget(w.engine, ABYSSAL_MEMORY_GPU, 1u), "GPU lowered again");
	probe.calls = 5u;
	/* 6. A reclaimer removing itself during the pass; then never called */
	probe.remove_self = 1;
	CHECK(MEMORY_BUDGET_EXCEEDED_EXCEPTION == abyssal_engine_create_buffer(w.engine, &d, &b), "refused");
	CHECK(6u == probe.calls && 0u == w.engine->reclaimer_count, "removed itself during the pass");
	CHECK(MEMORY_BUDGET_EXCEEDED_EXCEPTION == abyssal_engine_create_buffer(w.engine, &d, &b) && 6u == probe.calls, "not called again");
	CHECK(INVALID_PARAMETER_EXCEPTION == abyssal_engine_remove_memory_reclaimer(w.engine, reclaimer, &probe), "removing twice refused");
	/* 7. Add refused by the HOST budget (its record is HOST memory) */
	CHECK(RETURN_SUCCESS == abyssal_engine_set_memory_budget(w.engine, ABYSSAL_MEMORY_HOST, 1u), "HOST 1 byte");
	reclaim_probe other;
	memset(&other, 0, sizeof(other));
	/* The array kept its capacity: a re-add fits without allocating */
	CHECK(RETURN_SUCCESS == abyssal_engine_add_memory_reclaimer(w.engine, reclaimer, &other), "re-add reuses the array");
	CHECK(RETURN_SUCCESS == abyssal_engine_remove_memory_reclaimer(w.engine, reclaimer, &other), "remove");
	world_close(&w, failures);

	/* Fresh engine: the first add allocates the array and is refused by a tight HOST budget */
	world_open(&w, ABYSSAL_MEMORY_POLICY_CONTROLLED, 1, failures);
	CHECK(RETURN_SUCCESS == abyssal_engine_set_memory_budget(w.engine, ABYSSAL_MEMORY_HOST, used_of(&w, MEMORY_CATEGORY_HOST)), "HOST full");
	CHECK(MEMORY_BUDGET_EXCEEDED_EXCEPTION == abyssal_engine_add_memory_reclaimer(w.engine, reclaimer, &probe)
	      && 0u == w.engine->reclaimer_count && ABYSSAL_MEMORY_HOST == failure_of(&w).category, "add refused by the HOST budget");
	world_close(&w, failures);
	printf("  ok reclaimers (rescue with deferred release, nothing freed, in a frame, no recursion, lowered budget, removal)\n");
}

/* ------------------------------------------------------------------ */
/* Failure injection in CONTROLLED, same scenario in FREE              */
/* ------------------------------------------------------------------ */

/** One controlled engine with non-tight budgets, pools pregrown (buffers and pipelines). */
static void injection_world(world* w, int* failures)
{
	abyssal_engine_memory_config m = policy_config(ABYSSAL_MEMORY_POLICY_CONTROLLED);
	m.budget[ABYSSAL_MEMORY_HOST] = 1u << 20;
	m.budget[ABYSSAL_MEMORY_GPU] = 1u << 20;
	m.budget[ABYSSAL_MEMORY_STAGING] = 1u << 20;
	m.total_budget = 1u << 22;
	world_open_with(w, &m, 1, failures);
	pregrow_buffers(w);
	abyssal_engine_graphics_pipeline p = { 0 };
	(void)abyssal_engine_create_graphics_pipeline(w->engine, &(w->plain_desc.desc), &p);
	(void)abyssal_engine_destroy_graphics_pipeline(w->engine, p);
	empty_frames(w, 3, NULL);
}

/** After a failed creation: accounting (bytes) and objects as before, no refusal counted. */
static void check_rollback(const world* w, const snapshot* before, int* failures)
{
	snapshot now = snap(w);
	CHECK(before->host_blocks == now.host_blocks && before->host_bytes == now.host_bytes && before->gpu_buffers == now.gpu_buffers
	      && before->live_buffers == now.live_buffers && before->live_pipelines == now.live_pipelines && before->uploads == now.uploads,
	      "host failure: complete rollback (host blocks, GPU buffers, slots, uploads)");
	for(uint32_t c = 0; c < (uint32_t)MEMORY_CATEGORY_COUNT; c++)
		CHECK(before->accounting.category[c].current == now.accounting.category[c].current && 0u == now.accounting.category[c].pending
		      && 0u == now.accounting.category[c].refusals, "host failure: accounting unchanged, no refusal");
	CHECK(ABYSSAL_MEMORY_FAILURE_HOST_ALLOCATOR == failure_of(w).reason, "detail: host allocator");
}

static void test_failure_injection_controlled(int* failures)
{
	unsigned buffer_failures = 0, pipeline_failures = 0;
	static const unsigned char init[500] = { 1, 2, 3 };
	/* Buffers: STATIC with data on a discrete fake GPU: name copy, upload record, staging */
	for(unsigned long k = 1; k < 64; k++)
	{
		world w;
		injection_world(&w, failures);
		const snapshot before = snap(&w);
		abyssal_engine_buffer_desc d = buffer_desc(sizeof(init), ABYSSAL_UPDATE_STATIC, init);
		d.debug_name = "injected";
		abyssal_engine_buffer b = { 9 };
		w.allocator.fail_at = w.allocator.calls + k;
		const abyssal_engine_status status = abyssal_engine_create_buffer(w.engine, &d, &b);
		w.allocator.fail_at = 0;
		if(RETURN_SUCCESS == status)
		{
			world_close(&w, failures);
			break;
		}
		buffer_failures++;
		CHECK(MEMORY_ALLOCATION_EXCEPTION == status && 0u == b.id, "host failure in CONTROLLED: MEMORY_ALLOCATION");
		check_rollback(&w, &before, failures);
		world_close(&w, failures);
	}
	/* Pipelines: description copy */
	for(unsigned long k = 1; k < 64; k++)
	{
		world w;
		injection_world(&w, failures);
		const snapshot before = snap(&w);
		abyssal_engine_graphics_pipeline p = { 9 };
		w.allocator.fail_at = w.allocator.calls + k;
		const abyssal_engine_status status = abyssal_engine_create_graphics_pipeline(w.engine, &(w.plain_desc.desc), &p);
		w.allocator.fail_at = 0;
		if(RETURN_SUCCESS == status)
		{
			world_close(&w, failures);
			break;
		}
		pipeline_failures++;
		CHECK(MEMORY_ALLOCATION_EXCEPTION == status && 0u == p.id, "pipeline host failure in CONTROLLED: MEMORY_ALLOCATION");
		check_rollback(&w, &before, failures);
		world_close(&w, failures);
	}
	CHECK(2u <= buffer_failures && 1u <= pipeline_failures, "host allocations injected (buffer name + upload record, pipeline copy)");
	/* GPU backend failure in CONTROLLED */
	world w;
	world_open(&w, ABYSSAL_MEMORY_POLICY_CONTROLLED, 1, failures);
	CHECK(RETURN_SUCCESS == abyssal_engine_set_memory_budget(w.engine, ABYSSAL_MEMORY_GPU, 1u << 30), "GPU budget");
	pregrow_buffers(&w);
	const snapshot before = snap(&w);
	abyssal_engine_buffer_desc d = buffer_desc(700, ABYSSAL_UPDATE_STATIC, NULL);
	abyssal_engine_buffer b = { 9 };
	w.gpu->fail_buffer_binds = 1;
	CHECK(GPU_OUT_OF_MEMORY_EXCEPTION == abyssal_engine_create_buffer(w.engine, &d, &b) && 0u == b.id, "GPU failure: GPU_OUT_OF_MEMORY");
	snapshot now = snap(&w);
	CHECK(before.accounting.category[MEMORY_CATEGORY_GPU].current == now.accounting.category[MEMORY_CATEGORY_GPU].current
	      && 0u == now.accounting.category[MEMORY_CATEGORY_GPU].pending && before.live_buffers == now.live_buffers
	      && before.gpu_buffers == now.gpu_buffers && before.host_blocks == now.host_blocks, "GPU failure: rollback");
	const abyssal_engine_memory_failure f = failure_of(&w);
	CHECK(ABYSSAL_MEMORY_FAILURE_GPU_DRIVER == f.reason && ABYSSAL_MEMORY_GPU == f.category && fake_gpu_logical_size(700, 1u) == f.requested,
	      "detail: GPU driver, logical size");
	CHECK(1u == stats_of(&w).category[ABYSSAL_MEMORY_GPU].failures && 0u == stats_of(&w).category[ABYSSAL_MEMORY_GPU].refusals,
	      "a driver failure is a failure, not a refusal");
	CHECK(RETURN_SUCCESS == abyssal_engine_create_buffer(w.engine, &d, &b), "next creation succeeds");
	CHECK(RETURN_SUCCESS == abyssal_engine_destroy_buffer(w.engine, b), "destroy");
	world_close(&w, failures);
	printf("  ok failure injection in CONTROLLED (%u buffer and %u pipeline host failures, GPU failure): rollback, balance 0\n",
	       buffer_failures, pipeline_failures);
}

/** The tight scenario: create buffers and a pipeline, update, destroy. Returns the number of failed calls. */
static unsigned tight_scenario(world* w)
{
	unsigned failed = 0;
	unsigned char data[256];
	memset(data, 7, sizeof(data));
	abyssal_engine_buffer b[6];
	abyssal_engine_graphics_pipeline p = { 0 };
	memset(b, 0, sizeof(b));
	for(uint32_t i = 0; i < 6u; i++)
	{
		abyssal_engine_buffer_desc d = buffer_desc(sizeof(data) * (i + 1u), (i & 1u) ? ABYSSAL_UPDATE_DYNAMIC : ABYSSAL_UPDATE_STATIC, NULL);
		failed += (unsigned)(RETURN_SUCCESS != abyssal_engine_create_buffer(w->engine, &d, &(b[i])));
	}
	failed += (unsigned)(RETURN_SUCCESS != abyssal_engine_create_graphics_pipeline(w->engine, &(w->plain_desc.desc), &p));
	failed += (unsigned)(RETURN_SUCCESS != abyssal_engine_update_buffer(w->engine, b[0], 0, data, sizeof(data)));
	empty_frames(w, 3, NULL);
	for(uint32_t i = 0; i < 6u; i++)
		if(0u != b[i].id)
			(void)abyssal_engine_destroy_buffer(w->engine, b[i]);
	if(0u != p.id)
		(void)abyssal_engine_destroy_graphics_pipeline(w->engine, p);
	empty_frames(w, 3, NULL);
	return failed;
}

static void test_same_scenario_free(int* failures)
{
	abyssal_engine_memory_config m = policy_config(ABYSSAL_MEMORY_POLICY_CONTROLLED);
	world w;
	/* The ring is reserved by create (never refused without a budget): the budgets are lowered once the engine exists.
	 * STAGING keeps exactly the ring, so no upload fits; HOST refuses every creation first. */
	world_open_with(&w, &m, 1, failures);
	CHECK(RETURN_SUCCESS == abyssal_engine_set_memory_budget(w.engine, ABYSSAL_MEMORY_HOST, 1u), "HOST 1 byte");
	CHECK(RETURN_SUCCESS == abyssal_engine_set_memory_budget(w.engine, ABYSSAL_MEMORY_GPU, 1u), "GPU 1 byte");
	CHECK(RETURN_SUCCESS == abyssal_engine_set_memory_budget(w.engine, ABYSSAL_MEMORY_STAGING, w.ring_staging), "STAGING = the ring");
	CHECK(RETURN_SUCCESS == abyssal_engine_set_memory_total_budget(w.engine, 1u), "total 1 byte");
	CHECK(8u == tight_scenario(&w), "CONTROLLED with 1-byte budgets: every call fails (7 refusals + update of a refused buffer)");
	const abyssal_engine_memory_stats t = stats_of(&w);
	CHECK(7u == t.category[ABYSSAL_MEMORY_HOST].refusals && 0u == t.total_refusals,
	      "7 refusals, all by the HOST budget (a category refuses before the total)");
	world_close(&w, failures);
	m.policy = ABYSSAL_MEMORY_POLICY_FREE;
	m.budget[ABYSSAL_MEMORY_HOST] = 1u;
	m.budget[ABYSSAL_MEMORY_GPU] = 1u;
	m.budget[ABYSSAL_MEMORY_STAGING] = 1u;
	m.total_budget = 1u;
	world_open_with(&w, &m, 1, failures);
	CHECK(0u == tight_scenario(&w), "FREE with the same budgets: nothing fails");
	const abyssal_engine_memory_stats s = stats_of(&w);
	CHECK(ABYSSAL_MEMORY_POLICY_FREE == s.policy && 1u == s.category[ABYSSAL_MEMORY_GPU].budget && 1u == s.total_budget,
	      "FREE reports the budgets");
	uint64_t refusals = s.total_refusals;
	for(uint32_t c = 0; c < (uint32_t)ABYSSAL_MEMORY_CATEGORY_COUNT; c++)
		refusals += s.category[c].refusals + s.category[c].overrun_episodes;
	CHECK(0u == refusals && 0u == s.over_budget_mask && 0u == s.total_overrun_episodes, "FREE: no refusal, no episode");
	CHECK(0u < s.category[ABYSSAL_MEMORY_GPU].peak && 0u < s.category[ABYSSAL_MEMORY_STAGING].peak, "FREE: counted (peaks)");
	world_close(&w, failures);
	printf("  ok the same tight scenario: CONTROLLED refuses every call, FREE never fails\n");
}

/* ------------------------------------------------------------------ */
/* Statistics, buffers without device, steady state                    */
/* ------------------------------------------------------------------ */

static void test_stats(int* failures)
{
	world w;
	world_open(&w, ABYSSAL_MEMORY_POLICY_CONTROLLED, 1, failures);
	abyssal_engine_memory_stats s;
	CHECK(NULL_POINTER_EXCEPTION == abyssal_engine_get_memory_stats(w.engine, NULL, 0), "NULL stats");
	CHECK(NULL_POINTER_EXCEPTION == abyssal_engine_get_memory_stats(NULL, &s, sizeof(s)), "NULL engine");
	CHECK(NULL_POINTER_EXCEPTION == abyssal_engine_last_memory_failure(w.engine, NULL, 0), "NULL failure");
	CHECK(ABYSSAL_MEMORY_FAILURE_NONE == failure_of(&w).reason && 0u == failure_of(&w).sequence, "no failure yet");
	// API v16: the accounting anomaly counters (028 / 035 test the saturation itself) are copied to the stats
	s = stats_of(&w);
	CHECK(0u == s.over_release_count && 0u == s.over_release_bytes && 0u == s.retire_underflow_count
	      && 0u == s.retire_underflow_bytes, "anomaly counters 0 in a correct run (API v16)");
	w.engine->memory.accounting.over_release_count = 3u;
	w.engine->memory.accounting.over_release_bytes = 48u;
	w.engine->retire.pending_underflow_count = 2u;
	w.engine->retire.pending_underflow_bytes = 16u;
	s = stats_of(&w);
	CHECK(3u == s.over_release_count && 48u == s.over_release_bytes && 2u == s.retire_underflow_count
	      && 16u == s.retire_underflow_bytes, "anomaly counters reported by get_memory_stats (API v16)");
	w.engine->memory.accounting.over_release_count = 0u;
	w.engine->memory.accounting.over_release_bytes = 0u;
	w.engine->retire.pending_underflow_count = 0u;
	w.engine->retire.pending_underflow_bytes = 0u;
	unsigned char data[512];
	memset(data, 1, sizeof(data));
	abyssal_engine_buffer a = { 0 }, b = { 0 };
	abyssal_engine_buffer_desc d = buffer_desc(sizeof(data), ABYSSAL_UPDATE_STATIC, data);
	CHECK(RETURN_SUCCESS == abyssal_engine_create_buffer(w.engine, &d, &a), "a");
	d.update_rate = ABYSSAL_UPDATE_DYNAMIC;
	CHECK(RETURN_SUCCESS == abyssal_engine_create_buffer(w.engine, &d, &b), "b");
	s = stats_of(&w);
	const uint64_t gpu_logical = fake_gpu_logical_size(sizeof(data), 1u) + fake_gpu_logical_size(sizeof(data), RENDERER_FRAMES_IN_FLIGHT);
	const uint64_t swapchain = fake_gpu_swapchain_bytes(64, 64);
	CHECK(ABYSSAL_MEMORY_POLICY_CONTROLLED == s.policy, "policy");
	CHECK(gpu_logical + swapchain == s.category[ABYSSAL_MEMORY_GPU].current, "logical GPU = buffers + swapchain estimate");
	CHECK(w.ring_staging + fake_gpu_logical_size(sizeof(data), 1u) == s.category[ABYSSAL_MEMORY_STAGING].current, "STAGING = the ring + the initial upload");
	CHECK(w.gpu->buffer_bytes_live == s.physical[ABYSSAL_MEMORY_GPU].committed && w.gpu->buffer_bytes_live == s.physical[ABYSSAL_MEMORY_GPU].used
	      && w.gpu->buffers_live == s.physical[ABYSSAL_MEMORY_GPU].dedicated_count, "physical reported apart (fake: one allocation per buffer)");
	CHECK(s.physical[ABYSSAL_MEMORY_GPU].committed != s.category[ABYSSAL_MEMORY_GPU].current, "physical is not the logical sum");
	CHECK(0u == s.physical[ABYSSAL_MEMORY_HOST].committed && 0u == s.physical[ABYSSAL_MEMORY_AUDIO].committed, "no physical for HOST / AUDIO");
	CHECK(2u == s.live[ABYSSAL_RESOURCE_BUFFER] && 0u == s.live[ABYSSAL_RESOURCE_GRAPHICS_PIPELINE], "live counts");
	CHECK(s.category[ABYSSAL_MEMORY_HOST].current + s.category[ABYSSAL_MEMORY_GPU].current + s.category[ABYSSAL_MEMORY_STAGING].current
	      == s.total_current && 0u == s.category[ABYSSAL_MEMORY_AUDIO].current, "total = sum, AUDIO 0");
	CHECK(s.total_current <= s.total_peak && s.category[ABYSSAL_MEMORY_GPU].current == s.category[ABYSSAL_MEMORY_GPU].peak, "peaks");
	/* pending_release while the GPU holds the frame */
	empty_frames(&w, 3, NULL);
	w.gpu->hold_fences = 1;
	empty_frames(&w, 1, NULL);
	CHECK(RETURN_SUCCESS == abyssal_engine_destroy_buffer(w.engine, a) && RETURN_SUCCESS == abyssal_engine_destroy_buffer(w.engine, b), "destroy both");
	s = stats_of(&w);
	CHECK(gpu_logical == s.category[ABYSSAL_MEMORY_GPU].pending_release && gpu_logical + swapchain == s.category[ABYSSAL_MEMORY_GPU].current,
	      "pending_release = the destroyed buffers, still in current");
	CHECK(0u == s.live[ABYSSAL_RESOURCE_BUFFER], "destroyed buffers are not live");
	w.gpu->hold_fences = 0;
	empty_frames(&w, 3, NULL);
	s = stats_of(&w);
	CHECK(0u == s.category[ABYSSAL_MEMORY_GPU].pending_release && swapchain == s.category[ABYSSAL_MEMORY_GPU].current
	      && w.ring_buffer_bytes == s.physical[ABYSSAL_MEMORY_GPU].committed, "pending_release back to 0 once the retire queue drained (the ring's buffer aside)");
	CHECK(gpu_logical + swapchain == s.category[ABYSSAL_MEMORY_GPU].peak && 0u < s.physical[ABYSSAL_MEMORY_GPU].committed_peak, "peaks kept");
	CHECK(RETURN_SUCCESS == abyssal_engine_reset_memory_peaks(w.engine), "reset peaks");
	s = stats_of(&w);
	CHECK(swapchain == s.category[ABYSSAL_MEMORY_GPU].peak && s.total_current == s.total_peak, "peaks = current after reset");
	world_close(&w, failures);
	printf("  ok statistics (logical vs physical, pending_release back to 0, live counts, peaks, reset)\n");
}

static void test_without_device(int* failures)
{
	world w;
	world_open(&w, ABYSSAL_MEMORY_POLICY_CONTROLLED, 0, failures);
	unsigned char data[100];
	memset(data, 9, sizeof(data));
	abyssal_engine_buffer a = { 0 }, r = { 0 };
	abyssal_engine_buffer_desc d = buffer_desc(sizeof(data), ABYSSAL_UPDATE_DYNAMIC, data);
	const uint64_t estimate = sizeof(data) * RENDERER_FRAMES_IN_FLIGHT;
	CHECK(RETURN_SUCCESS == abyssal_engine_set_memory_budget(w.engine, ABYSSAL_MEMORY_GPU, estimate - 1u), "GPU estimate - 1");
	CHECK(MEMORY_BUDGET_EXCEEDED_EXCEPTION == abyssal_engine_create_buffer(w.engine, &d, &r) && 0u == r.id,
	      "without device: refused at creation on size x copies");
	CHECK(0u == w.engine->buffers.pool.live_count && 0u == used_of(&w, MEMORY_CATEGORY_GPU) && w.ring_staging == used_of(&w, MEMORY_CATEGORY_STAGING),
	      "nothing kept (no slot, no estimate, no CPU copy)");
	CHECK(RETURN_SUCCESS == abyssal_engine_set_memory_budget(w.engine, ABYSSAL_MEMORY_GPU, estimate), "GPU estimate exact");
	CHECK(RETURN_SUCCESS == abyssal_engine_create_buffer(w.engine, &d, &a), "accepted at the exact estimate");
	CHECK(estimate == used_of(&w, MEMORY_CATEGORY_GPU) && w.ring_staging + sizeof(data) == used_of(&w, MEMORY_CATEGORY_STAGING),
	      "estimate in GPU, CPU copy in STAGING (on top of the ring)");
	/* The device appears: the driver size (padded) does not fit -> FAILED, refusal counted, estimate released */
	w.gpu->log_errors = 0;
	abyssal_engine_event ev = frame_test_event(ABYSSAL_EV_SURFACE_CREATED, 64, 64);
	(void)abyssal_engine_handle_events(w.engine, &ev, 1);
	CHECK(MEMORY_BUDGET_EXCEEDED_EXCEPTION == abyssal_engine_buffer_status(w.engine, a), "driver size over the budget: FAILED, budget status");
	abyssal_engine_memory_stats s = stats_of(&w);
	CHECK(2u == s.category[ABYSSAL_MEMORY_GPU].refusals && fake_gpu_logical_size(sizeof(data), RENDERER_FRAMES_IN_FLIGHT) == failure_of(&w).requested
	      && ABYSSAL_MEMORY_FAILURE_BUDGET == failure_of(&w).reason, "second refusal counted, with the driver size");
	CHECK(s.category[ABYSSAL_MEMORY_GPU].infra_current == s.category[ABYSSAL_MEMORY_GPU].current && w.ring_staging == used_of(&w, MEMORY_CATEGORY_STAGING),
	      "estimate and CPU copy released (only the swapchain left)");
	CHECK(RETURN_SUCCESS == abyssal_engine_destroy_buffer(w.engine, a), "destroy the FAILED buffer");
	/* Destroyed while pending: the estimate goes back */
	CHECK(RETURN_SUCCESS == abyssal_engine_set_memory_budget(w.engine, ABYSSAL_MEMORY_GPU, 0u), "no ceiling");
	abyssal_engine_event gone = frame_test_event(ABYSSAL_EV_SURFACE_DESTROYED, 0, 0);
	(void)abyssal_engine_handle_events(w.engine, &gone, 1);
	world_close(&w, failures);

	world_open(&w, ABYSSAL_MEMORY_POLICY_CONTROLLED, 0, failures);
	CHECK(RETURN_SUCCESS == abyssal_engine_create_buffer(w.engine, &d, &a), "pending buffer");
	CHECK(RETURN_SUCCESS == abyssal_engine_destroy_buffer(w.engine, a), "destroyed before the device");
	CHECK(0u == used_of(&w, MEMORY_CATEGORY_GPU) && w.ring_staging == used_of(&w, MEMORY_CATEGORY_STAGING), "estimate and copy released at once");
	w.allocator.fail_at = w.allocator.calls + 1u; /* the CPU copy (pool already grown) */
	CHECK(MEMORY_ALLOCATION_EXCEPTION == abyssal_engine_create_buffer(w.engine, &d, &a) && 0u == a.id, "CPU copy refused by the host allocator");
	CHECK(0u == used_of(&w, MEMORY_CATEGORY_GPU) && w.ring_staging == used_of(&w, MEMORY_CATEGORY_STAGING) && 0u == w.engine->buffers.pool.live_count,
	      "estimate released when the CPU copy fails");
	w.allocator.fail_at = 0;
	CHECK(RETURN_SUCCESS == abyssal_engine_create_buffer(w.engine, &d, &a), "pending buffer leaked on purpose");
	w.gpu->log_warnings = 0;
	abyssal_engine_destroy(w.engine);
	CHECK(1u == w.gpu->log_warnings, "one WARNING: the leaked buffer, no category out of balance");
	CHECK(0 == w.allocator.live_blocks, "balance 0");
	free(w.gpu);
	printf("  ok buffers without device (estimate reserved at creation, driver size checked with the device)\n");
}

static void test_steady_state_zero_allocation(int* failures)
{
	world w;
	world_open(&w, ABYSSAL_MEMORY_POLICY_CONTROLLED, 1, failures);
	unsigned char data[64];
	memset(data, 2, sizeof(data));
	abyssal_engine_buffer b = { 0 };
	abyssal_engine_buffer_desc d = buffer_desc(sizeof(data), ABYSSAL_UPDATE_DYNAMIC, data);
	abyssal_engine_graphics_pipeline p = { 0 };
	CHECK(RETURN_SUCCESS == abyssal_engine_create_buffer(w.engine, &d, &b), "DYNAMIC");
	CHECK(RETURN_SUCCESS == abyssal_engine_create_graphics_pipeline(w.engine, &(w.plain_desc.desc), &p), "pipeline");
	/* Over budget during the whole run: every frame computes the mask */
	CHECK(RETURN_SUCCESS == abyssal_engine_set_memory_budget(w.engine, ABYSSAL_MEMORY_GPU, 1u), "GPU over budget");
	CHECK(RETURN_SUCCESS == abyssal_engine_set_memory_total_budget(w.engine, 1u), "total over budget");
	empty_frames(&w, 5, NULL);
	const unsigned long hook_calls = w.allocator.calls;
	g_alloc_calls = 0;
	g_counting = 1;
	uint32_t rendered = 0, masked = 0;
	for(uint32_t i = 0; i < 1000u; i++)
	{
		abyssal_engine_frame_stats fs;
		abyssal_engine_memory_stats ms;
		frame_begin(&w);
		data[0] = (unsigned char)i;
		(void)abyssal_engine_update_buffer(w.engine, b, 0, data, sizeof(data));
		abyssal_engine_acquired_frame* frame = frame_acquire(&w);
		if(NULL != frame)
		{
			abyssal_engine_cmd* cmd = NULL;
			const uint64_t zero = 0;
			if(RETURN_SUCCESS == abyssal_engine_pass_begin(frame, NULL, &cmd))
			{
				abyssal_engine_cmd_bind_pipeline(cmd, p);
				abyssal_engine_cmd_bind_vertex_buffers(cmd, 0, 1, &b, &zero);
				abyssal_engine_cmd_draw(cmd, 3, 1, 0, 0);
				(void)abyssal_engine_pass_end(cmd);
			}
		}
		(void)abyssal_engine_frame_end(w.engine, &fs, sizeof(fs));
		(void)abyssal_engine_get_memory_stats(w.engine, &ms, sizeof(ms));
		rendered += fs.rendered;
		masked += (uint32_t)(((1u << ABYSSAL_MEMORY_GPU) | ABYSSAL_MEMORY_TOTAL_BIT) == (fs.over_budget_mask & ((1u << ABYSSAL_MEMORY_GPU) | ABYSSAL_MEMORY_TOTAL_BIT)));
	}
	g_counting = 0;
	CHECK(1000u == rendered && 1000u == masked, "1000 frames rendered over budget, mask on each");
	CHECK(0u == g_alloc_calls && hook_calls == w.allocator.calls, "steady state over budget: 0 libc and 0 hook allocations");
	printf("  controlled, over budget: rendered %u, libc allocations %lu, hook allocations %lu\n", rendered, g_alloc_calls,
	       w.allocator.calls - hook_calls);
	world_close(&w, failures);
	printf("  ok zero allocation in steady state with budgets enforced and exceeded\n");
}

/** The ring is reserved by create in STAGING: a STAGING budget below the reservation refuses the creation
 *  (MEMORY_BUDGET_EXCEEDED, host allocator balanced); the same budget + one ring size is accepted. */
static void test_ring_reservation_budget(int* failures)
{
	const uint64_t ring = fake_gpu_logical_size(RING_SEGMENT_BYTES * RENDERER_FRAMES_IN_FLIGHT, 1u);
	abyssal_engine_memory_config m = policy_config(ABYSSAL_MEMORY_POLICY_CONTROLLED);
	abyssal_engine_host host;
	abyssal_engine_config config;
	abyssal_engine* engine = NULL;
	counting_allocator allocator;
	fake_gpu* gpu = frame_test_gpu_new();
	memset(&allocator, 0, sizeof(allocator));
	m.budget[ABYSSAL_MEMORY_STAGING] = ring - 1u;
	frame_test_host(&host, gpu);
	host.log = fake_gpu_log;
	abyssal_engine_config_init(&config);
	config.sim_step_ns = STEP_NS;
	config.memory = m;
	config.transient_ring_bytes = RING_SEGMENT_BYTES;
	config.allocator.user = &allocator;
	config.allocator.allocate = test_allocate;
	config.allocator.release = test_release;
	CHECK(MEMORY_BUDGET_EXCEEDED_EXCEPTION == abyssal_engine_create(&host, &config, &engine) && NULL == engine,
	      "STAGING budget below the ring reservation: create refused with MEMORY_BUDGET_EXCEEDED");
	CHECK(0 == allocator.live_blocks && 0u == allocator.live_bytes, "refused create: host allocator balanced (0 blocks)");
	CHECK(0u == gpu->buffers_live, "refused create: no GPU buffer");
	free(gpu);

	/* The same budget + one ring size: accepted, the ring is the only STAGING held */
	world w;
	m.budget[ABYSSAL_MEMORY_STAGING] = (ring - 1u) + ring;
	world_open_with(&w, &m, 1, failures);
	CHECK(ring == stats_of(&w).category[ABYSSAL_MEMORY_STAGING].current, "budget + one ring: accepted, STAGING = the ring");
	world_close(&w, failures);
	printf("  ok ring reservation against the STAGING budget (budget - 1 refused with balance 0, budget + ring accepted)\n");
}

static void test_config_errors(int* failures)
{
	abyssal_engine_host host;
	abyssal_engine_config config;
	abyssal_engine* engine = (abyssal_engine*)&host;
	frame_test_host(&host, NULL);
	abyssal_engine_config_init(&config);
	CHECK(ABYSSAL_MEMORY_POLICY_FREE == config.memory.policy && 0u == config.memory.total_budget && 0u == config.memory.budget[1],
	      "config_init: FREE, no budget");
	config.memory.policy = (abyssal_engine_memory_policy)7;
	CHECK(INVALID_PARAMETER_EXCEPTION == abyssal_engine_create(&host, &config, &engine) && NULL == engine, "unknown policy refused");
	printf("  ok configuration (defaults, unknown policy)\n");
}

int main(void)
{
	int failures = 0;
	printf("# Controlled memory mode (039, DESIGN-0003 S5)\n");
	test_pure_category_boundaries(&failures);
	test_pure_total(&failures);
	test_pure_unlimited_and_free(&failures);
	test_pure_forced_and_episodes(&failures);
	test_pure_lowered_budget_and_peaks(&failures);
	test_config_errors(&failures);
	test_gpu_boundary(&failures);
	test_staging_boundary(&failures);
	test_host_boundary_pipeline(&failures);
	test_total_boundary(&failures);
	test_forced_infrastructure(&failures);
	test_lowered_at_run_time(&failures);
	test_reclaimers(&failures);
	test_failure_injection_controlled(&failures);
	test_same_scenario_free(&failures);
	test_stats(&failures);
	test_without_device(&failures);
	test_steady_state_zero_allocation(&failures);
	test_ring_reservation_budget(&failures);
	if(0 != failures)
	{
		printf("%d memory budget test failure(s)\n", failures);
		return 1;
	}
	printf("All memory budget tests passed\n");
	return 0;
}
