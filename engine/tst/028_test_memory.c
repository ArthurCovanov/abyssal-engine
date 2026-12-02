/**
 * @file    028_test_memory.c
 * @brief   Unit tests of the engine memory system: per-category accounting
 *          (memory/memory_accounting.h) and the host allocation point
 *          (memory/allocator.h).
 *
 * @details Linked without Vulkan and without an engine instance: accounting
 *          counters (init, reserve, commit, cancel, release, failures, category
 *          isolation), engine_memory_init (default, half-set and full host
 *          allocators, zeroed accounting), counted alloc / free through a counting
 *          test allocator (contents, size, alignment, zero size, failure injection,
 *          category routing, NULL free), and the default aligned allocator
 *          (alignments, sizes, writable blocks, release, accounting back to zero).
 *
 * @par Français
 *          Tests unitaires de la comptabilité mémoire et du point d'allocation
 *          hôte : compteurs, initialisation, allocateur de test avec injection
 *          d'échec, allocateur par défaut aligné. Sans Vulkan ni instance du moteur.
 *
 * @note    Abyssal Engine
 */

#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "core/return_codes.h"
#include "memory/allocator.h"
#include "memory/memory_accounting.h"

#define CHECK(cond, msg) do { if(!(cond)) { fprintf(stderr, "  FAIL %s (%s:%d)\n", msg, __FILE__, __LINE__); (*failures)++; } } while(0)

/** Counting test allocator, reached through the allocator user pointer. */
typedef struct counting_allocator
{
	unsigned calls;                /**< allocate calls, failed ones included. */
	unsigned live_blocks;          /**< Blocks allocated and not released. */
	size_t live_bytes;             /**< Bytes of the live blocks. */
	size_t last_size;              /**< Size of the last allocate call. */
	size_t last_alignment;         /**< Alignment of the last allocate call. */
	unsigned fail_at;              /**< The fail_at-th allocate call returns NULL (0 = never). */
	unsigned releases;             /**< release calls. */
	void* last_released;           /**< Pointer of the last release call. */
	size_t last_released_size;     /**< Size of the last release call. */
	size_t last_released_alignment; /**< Alignment of the last release call. */
} counting_allocator;

static void* counting_allocate(void* user, size_t size, size_t alignment)
{
	counting_allocator* counter = (counting_allocator*)user;
	counter->calls++;
	counter->last_size = size;
	counter->last_alignment = alignment;
	if(counter->calls == counter->fail_at)
		return NULL;
	void* pointer = malloc(size);
	if(NULL != pointer)
	{
		counter->live_blocks++;
		counter->live_bytes += size;
	}
	return pointer;
}

static void counting_release(void* user, void* pointer, size_t size, size_t alignment)
{
	counting_allocator* counter = (counting_allocator*)user;
	counter->releases++;
	counter->last_released = pointer;
	counter->last_released_size = size;
	counter->last_released_alignment = alignment;
	counter->live_blocks--;
	counter->live_bytes -= size;
	free(pointer);
}

/** 1 when every counter of a equals the given value. */
static int account_is(const memory_category_account* a, uint64_t current, uint64_t pending, uint64_t peak, uint64_t allocations, uint64_t failures)
{
	return a->current == current && a->pending == pending && a->peak == peak && a->allocations == allocations && a->failures == failures;
}

/** 1 when every category of acc is zero. */
static int accounting_is_zero(const memory_accounting* acc)
{
	for(int c = 0; c < MEMORY_CATEGORY_COUNT; c++)
		if(!account_is(&(acc->category[c]), 0, 0, 0, 0, 0))
			return 0;
	return 1;
}

/** 1 when the first size bytes of p all equal value. */
static int bytes_are(const unsigned char* p, unsigned char value, size_t size)
{
	for(size_t i = 0; i < size; i++)
		if(p[i] != value)
			return 0;
	return 1;
}

static void test_accounting_counters(int* failures)
{
	memory_accounting acc;
	memset(&acc, 0xAB, sizeof(acc));
	memory_accounting_init(&acc);
	CHECK(accounting_is_zero(&acc), "init zeroes all four categories");

	memory_reserve(&acc, MEMORY_CATEGORY_HOST, 100);
	CHECK(account_is(&acc.category[MEMORY_CATEGORY_HOST], 0, 100, 0, 0, 0), "reserve 100: pending 100, current 0");
	memory_commit(&acc, MEMORY_CATEGORY_HOST, 100, 100);
	CHECK(account_is(&acc.category[MEMORY_CATEGORY_HOST], 100, 0, 100, 1, 0), "commit 100: current 100, peak 100, allocations 1");

	memory_reserve(&acc, MEMORY_CATEGORY_HOST, 50);
	memory_commit(&acc, MEMORY_CATEGORY_HOST, 50, 50);
	CHECK(account_is(&acc.category[MEMORY_CATEGORY_HOST], 150, 0, 150, 2, 0), "second commit 50: current 150, peak 150, allocations 2");

	memory_release(&acc, MEMORY_CATEGORY_HOST, 100);
	CHECK(account_is(&acc.category[MEMORY_CATEGORY_HOST], 50, 0, 150, 2, 0), "release 100: current 50, peak stays 150");

	memory_reserve(&acc, MEMORY_CATEGORY_HOST, 30);
	memory_cancel(&acc, MEMORY_CATEGORY_HOST, 30);
	CHECK(account_is(&acc.category[MEMORY_CATEGORY_HOST], 50, 0, 150, 2, 0), "reserve 30 then cancel: nothing counted");

	memory_note_failure(&acc, MEMORY_CATEGORY_HOST, MEMORY_FAILURE_HOST_ALLOCATOR, 30u);
	CHECK(account_is(&acc.category[MEMORY_CATEGORY_HOST], 50, 0, 150, 2, 1), "note failure: failures 1, other fields unchanged");

	memory_reserve(&acc, MEMORY_CATEGORY_HOST, 64);
	memory_commit(&acc, MEMORY_CATEGORY_HOST, 64, 80);
	CHECK(account_is(&acc.category[MEMORY_CATEGORY_HOST], 130, 0, 150, 3, 1), "reserve 64 commit actual 80: current +80, pending 0");

	CHECK(account_is(&acc.category[MEMORY_CATEGORY_GPU], 0, 0, 0, 0, 0)
	      && account_is(&acc.category[MEMORY_CATEGORY_STAGING], 0, 0, 0, 0, 0)
	      && account_is(&acc.category[MEMORY_CATEGORY_AUDIO], 0, 0, 0, 0, 0),
	      "HOST operations leave GPU, STAGING and AUDIO at zero");

	memory_reserve(&acc, MEMORY_CATEGORY_GPU, 200);
	memory_commit(&acc, MEMORY_CATEGORY_GPU, 200, 200);
	CHECK(account_is(&acc.category[MEMORY_CATEGORY_GPU], 200, 0, 200, 1, 0), "GPU reserve and commit 200: current 200, peak 200");
	CHECK(account_is(&acc.category[MEMORY_CATEGORY_HOST], 130, 0, 150, 3, 1), "GPU operations leave HOST unchanged");

	memory_release(&acc, MEMORY_CATEGORY_GPU, 200);
	CHECK(account_is(&acc.category[MEMORY_CATEGORY_GPU], 0, 0, 200, 1, 0), "GPU release 200: current 0, peak stays 200");

	memory_note_failure(&acc, MEMORY_CATEGORY_STAGING, MEMORY_FAILURE_GPU_DRIVER, 1u);
	CHECK(account_is(&acc.category[MEMORY_CATEGORY_STAGING], 0, 0, 0, 0, 1), "STAGING failure counted in STAGING only");
	CHECK(account_is(&acc.category[MEMORY_CATEGORY_HOST], 130, 0, 150, 3, 1), "STAGING failure leaves HOST unchanged");

	printf("  ok accounting counters\n");
}

/**
 * Over-release must not underflow unsigned counters (would wrap to huge "in use").
 * Saturate at 0, count anomalies; later normal accounting stays correct.
 */
static void test_accounting_over_release(int* failures)
{
	memory_accounting acc;
	memory_accounting_init(&acc);
	CHECK(0u == acc.over_release_count && 0u == acc.over_release_bytes, "init: no over-release anomaly");

	/* Release on an empty category */
	memory_release(&acc, MEMORY_CATEGORY_HOST, 40u);
	CHECK(0u == acc.category[MEMORY_CATEGORY_HOST].current, "empty release: current stays 0 (no wrap)");
	CHECK(1u == acc.over_release_count && 40u == acc.over_release_bytes, "empty release: one anomaly of 40 bytes");

	/* Over-release of more than in use */
	memory_reserve(&acc, MEMORY_CATEGORY_HOST, 100u);
	memory_commit(&acc, MEMORY_CATEGORY_HOST, 100u, 100u);
	CHECK(100u == acc.category[MEMORY_CATEGORY_HOST].current, "commit 100 before over-release");
	memory_release(&acc, MEMORY_CATEGORY_HOST, 250u);
	CHECK(0u == acc.category[MEMORY_CATEGORY_HOST].current, "over-release 250 of 100: current saturates at 0");
	CHECK(2u == acc.over_release_count && 190u == acc.over_release_bytes, "over-release: anomaly +150 excess (40+150)");

	/* Double release of the same logical block */
	memory_reserve(&acc, MEMORY_CATEGORY_GPU, 64u);
	memory_commit(&acc, MEMORY_CATEGORY_GPU, 64u, 64u);
	memory_release(&acc, MEMORY_CATEGORY_GPU, 64u);
	CHECK(0u == acc.category[MEMORY_CATEGORY_GPU].current && 2u == acc.over_release_count,
	      "first GPU release: current 0, anomalies unchanged");
	memory_release(&acc, MEMORY_CATEGORY_GPU, 64u);
	CHECK(0u == acc.category[MEMORY_CATEGORY_GPU].current, "double release: still 0");
	CHECK(3u == acc.over_release_count && 254u == acc.over_release_bytes, "double release: anomaly +64");

	/* Wrong category: free HOST-sized block against GPU that holds nothing */
	memory_reserve(&acc, MEMORY_CATEGORY_HOST, 80u);
	memory_commit(&acc, MEMORY_CATEGORY_HOST, 80u, 80u);
	memory_release(&acc, MEMORY_CATEGORY_GPU, 80u);
	CHECK(80u == acc.category[MEMORY_CATEGORY_HOST].current, "wrong category: HOST still holds 80");
	CHECK(0u == acc.category[MEMORY_CATEGORY_GPU].current, "wrong category: GPU stays 0");
	CHECK(4u == acc.over_release_count && 334u == acc.over_release_bytes, "wrong category: anomaly +80");

	/* Forced infra over-release (engine_memory_unaccount_infra path) */
	CHECK(1 == memory_reserve_forced(&acc, MEMORY_CATEGORY_STAGING, 50u, ENGINE_INFRA_SWAPCHAIN), "forced reserve");
	memory_commit_forced(&acc, MEMORY_CATEGORY_STAGING, 50u, 50u, ENGINE_INFRA_SWAPCHAIN);
	CHECK(50u == acc.category[MEMORY_CATEGORY_STAGING].current
	      && 50u == acc.category[MEMORY_CATEGORY_STAGING].infra_current, "forced commit 50");
	memory_release_forced(&acc, MEMORY_CATEGORY_STAGING, 90u);
	CHECK(0u == acc.category[MEMORY_CATEGORY_STAGING].current
	      && 0u == acc.category[MEMORY_CATEGORY_STAGING].infra_current, "forced over-release: both saturate at 0");
	/* infra excess 40 + current excess 40 = two anomaly events */
	CHECK(6u == acc.over_release_count && 414u == acc.over_release_bytes,
	      "forced over-release: infra and current each count excess 40");

	/* Cancel / commit pending over-subtraction */
	memory_cancel(&acc, MEMORY_CATEGORY_AUDIO, 7u);
	CHECK(0u == acc.category[MEMORY_CATEGORY_AUDIO].pending, "cancel on empty pending: saturates at 0");
	CHECK(7u == acc.over_release_count && 421u == acc.over_release_bytes, "cancel excess 7 accumulated");

	/* Later normal accounting stays correct after anomalies */
	const uint64_t anomalies = acc.over_release_count;
	const uint64_t anomaly_bytes = acc.over_release_bytes;
	memory_reserve(&acc, MEMORY_CATEGORY_HOST, 20u);
	memory_commit(&acc, MEMORY_CATEGORY_HOST, 20u, 20u);
	CHECK(100u == acc.category[MEMORY_CATEGORY_HOST].current, "normal commit after anomalies: 80+20");
	memory_release(&acc, MEMORY_CATEGORY_HOST, 30u);
	CHECK(70u == acc.category[MEMORY_CATEGORY_HOST].current, "normal release after anomalies: 100-30");
	CHECK(anomalies == acc.over_release_count && anomaly_bytes == acc.over_release_bytes,
	      "normal path does not raise anomaly counters");
	CHECK(0u == acc.category[MEMORY_CATEGORY_GPU].current
	      && 0u == acc.category[MEMORY_CATEGORY_STAGING].current
	      && 0u == acc.category[MEMORY_CATEGORY_AUDIO].current,
	      "other categories remain consistent after over-release cases");

	printf("  ok accounting over-release (saturate + anomaly)\n");
}

static void test_memory_init(int* failures)
{
	engine_memory memory;

	memset(&memory, 0xAB, sizeof(memory));
	CHECK(RETURN_SUCCESS == engine_memory_init(&memory, NULL), "init with NULL allocator -> RETURN_SUCCESS");
	CHECK(NULL != memory.allocator.allocate && NULL != memory.allocator.release, "NULL allocator -> default callbacks set");
	CHECK(accounting_is_zero(&memory.accounting), "NULL allocator -> accounting zeroed");

	abyssal_engine_allocator empty = { NULL, NULL, NULL };
	memset(&memory, 0xAB, sizeof(memory));
	CHECK(RETURN_SUCCESS == engine_memory_init(&memory, &empty), "both callbacks NULL -> RETURN_SUCCESS");
	CHECK(NULL != memory.allocator.allocate && NULL != memory.allocator.release, "both callbacks NULL -> default callbacks set");
	CHECK(accounting_is_zero(&memory.accounting), "both callbacks NULL -> accounting zeroed");

	counting_allocator counter;
	memset(&counter, 0, sizeof(counter));
	abyssal_engine_allocator only_allocate = { &counter, counting_allocate, NULL };
	CHECK(INVALID_PARAMETER_EXCEPTION == engine_memory_init(&memory, &only_allocate), "only allocate set -> INVALID_PARAMETER_EXCEPTION");

	abyssal_engine_allocator only_release = { &counter, NULL, counting_release };
	CHECK(INVALID_PARAMETER_EXCEPTION == engine_memory_init(&memory, &only_release), "only release set -> INVALID_PARAMETER_EXCEPTION");

	abyssal_engine_allocator full = { &counter, counting_allocate, counting_release };
	memset(&memory, 0xAB, sizeof(memory));
	CHECK(RETURN_SUCCESS == engine_memory_init(&memory, &full), "both callbacks set -> RETURN_SUCCESS");
	CHECK(memory.allocator.user == &counter && memory.allocator.allocate == counting_allocate && memory.allocator.release == counting_release,
	      "both callbacks set -> user, allocate and release copied");
	CHECK(accounting_is_zero(&memory.accounting), "both callbacks set -> accounting zeroed");

	printf("  ok memory init\n");
}

static void test_alloc_free_counted(int* failures)
{
	counting_allocator counter;
	memset(&counter, 0, sizeof(counter));
	abyssal_engine_allocator allocator = { &counter, counting_allocate, counting_release };
	engine_memory memory;
	CHECK(RETURN_SUCCESS == engine_memory_init(&memory, &allocator), "init with counting allocator");

	void* pointer = engine_memory_alloc(&memory, MEMORY_CATEGORY_HOST, 48, 16);
	CHECK(NULL != pointer, "alloc HOST 48 alignment 16 -> non-NULL");
	CHECK(1 == counter.calls && 48 == counter.last_size && 16 == counter.last_alignment, "allocator called once with size 48 alignment 16");
	CHECK(1 == counter.live_blocks && 48 == counter.live_bytes, "allocator: 1 live block of 48 bytes");
	CHECK(account_is(&memory.accounting.category[MEMORY_CATEGORY_HOST], 48, 0, 48, 1, 0), "HOST after alloc: current 48, pending 0, peak 48, allocations 1");
	if(NULL != pointer)
	{
		memset(pointer, 0x5A, 48);
		CHECK(bytes_are((const unsigned char*)pointer, 0x5A, 48), "all 48 bytes of the block are writable and kept");
	}

	engine_memory_free(&memory, MEMORY_CATEGORY_HOST, pointer, 48, 16);
	CHECK(1 == counter.releases && counter.last_released == pointer && 48 == counter.last_released_size && 16 == counter.last_released_alignment,
	      "release receives the same pointer, size and alignment");
	CHECK(0 == counter.live_blocks && 0 == counter.live_bytes, "after free: no live block");
	CHECK(account_is(&memory.accounting.category[MEMORY_CATEGORY_HOST], 0, 0, 48, 1, 0), "HOST after free: current 0, peak still 48");

	CHECK(NULL == engine_memory_alloc(&memory, MEMORY_CATEGORY_HOST, 0, 8), "alloc size 0 -> NULL");
	CHECK(1 == counter.calls, "alloc size 0: allocator not called");
	CHECK(account_is(&memory.accounting.category[MEMORY_CATEGORY_HOST], 0, 0, 48, 1, 0), "alloc size 0: accounting unchanged");

	counter.fail_at = counter.calls + 1;
	CHECK(NULL == engine_memory_alloc(&memory, MEMORY_CATEGORY_HOST, 32, 8), "injected failure -> alloc returns NULL");
	CHECK(2 == counter.calls && 32 == counter.last_size, "injected failure: allocator was called");
	CHECK(account_is(&memory.accounting.category[MEMORY_CATEGORY_HOST], 0, 0, 48, 1, 1), "injected failure: pending cancelled, failures 1, allocations unchanged");

	pointer = engine_memory_alloc(&memory, MEMORY_CATEGORY_HOST, 32, 8);
	CHECK(NULL != pointer, "alloc after the injected failure succeeds");
	CHECK(account_is(&memory.accounting.category[MEMORY_CATEGORY_HOST], 32, 0, 48, 2, 1), "after recovery: current 32, peak 48, allocations 2, failures 1");
	engine_memory_free(&memory, MEMORY_CATEGORY_HOST, pointer, 32, 8);

	pointer = engine_memory_alloc(&memory, MEMORY_CATEGORY_STAGING, 10, 8);
	CHECK(NULL != pointer, "alloc STAGING 10 -> non-NULL");
	CHECK(account_is(&memory.accounting.category[MEMORY_CATEGORY_STAGING], 10, 0, 10, 1, 0), "STAGING alloc counted in STAGING");
	CHECK(account_is(&memory.accounting.category[MEMORY_CATEGORY_HOST], 0, 0, 48, 2, 1), "STAGING alloc leaves HOST unchanged");

	memory_accounting before = memory.accounting;
	unsigned releases_before = counter.releases;
	engine_memory_free(&memory, MEMORY_CATEGORY_HOST, NULL, 0, 0);
	CHECK(releases_before == counter.releases, "free NULL: release not called");
	CHECK(0 == memcmp(&before, &memory.accounting, sizeof(before)), "free NULL: accounting unchanged");

	engine_memory_free(&memory, MEMORY_CATEGORY_STAGING, pointer, 10, 8);
	CHECK(account_is(&memory.accounting.category[MEMORY_CATEGORY_STAGING], 0, 0, 10, 1, 0), "STAGING free: current 0, peak 10");
	CHECK(0 == counter.live_blocks && 0 == counter.live_bytes, "all blocks released at the end");

	printf("  ok counted alloc and free\n");
}

/** Allocate size bytes aligned on alignment, write them, free them, 1 when all checks pass. */
static int default_block_round_trip(engine_memory* memory, size_t size, size_t alignment)
{
	void* pointer = engine_memory_alloc(memory, MEMORY_CATEGORY_HOST, size, alignment);
	if(NULL == pointer)
		return 0;
	int aligned = 0 == ((uintptr_t)pointer % alignment);
	memset(pointer, 0x3C, size);
	int written = bytes_are((const unsigned char*)pointer, 0x3C, size);
	engine_memory_free(memory, MEMORY_CATEGORY_HOST, pointer, size, alignment);
	return aligned && written && 0 == memory->accounting.category[MEMORY_CATEGORY_HOST].current;
}

static void test_default_allocator(int* failures)
{
	static const size_t alignments[] = { 1, 8, 16, _Alignof(max_align_t), 64, 256, 4096 };
	static const size_t sizes[] = { 1, 3, 100, 10000 };
	const size_t alignment_count = sizeof(alignments) / sizeof(alignments[0]);
	const size_t size_count = sizeof(sizes) / sizeof(sizes[0]);

	engine_memory memory;
	CHECK(RETURN_SUCCESS == engine_memory_init(&memory, NULL), "default allocator init");

	uint64_t expected_allocations = 0;
	for(size_t a = 0; a < alignment_count; a++)
	{
		for(size_t s = 0; s < size_count; s++)
		{
			expected_allocations++;
			CHECK(default_block_round_trip(&memory, sizes[s], alignments[a]),
			      "default allocator: block non-NULL, aligned, writable, released, HOST current back to 0");
		}
	}
	CHECK(expected_allocations == memory.accounting.category[MEMORY_CATEGORY_HOST].allocations,
	      "default allocator: allocations counter equals the number of allocations made");
	CHECK(0 == memory.accounting.category[MEMORY_CATEGORY_HOST].failures, "default allocator: no failure counted");

	printf("  ok default aligned allocator\n");
}

int main(void)
{
	int failure_count = 0;
	int* failures = &failure_count;

	printf("Abyssal Engine memory accounting and allocator tests\n");
	test_accounting_counters(failures);
	test_accounting_over_release(failures);
	test_memory_init(failures);
	test_alloc_free_counted(failures);
	test_default_allocator(failures);

	if(0 != failure_count)
	{
		fprintf(stderr, "%d failure(s)\n", failure_count);
		return 1;
	}
	printf("All memory tests passed\n");
	return 0;
}
