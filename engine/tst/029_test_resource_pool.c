/**
 * @file    029_test_resource_pool.c
 * @brief   Unit tests of the generic resource pool (resources/core/resource_pool.h).
 *
 * @details Pure (no Vulkan, no engine instance), linked with the memory system
 *          and a counting test allocator reached through the allocator user
 *          pointer. Covers: no allocation before the first acquire; growth by
 *          chunks for several chunk sizes with stable payload addresses and
 *          zeroed payloads; handle layout (generation << 32 | index, never 0);
 *          O(1) resolution and its refusals (0, out of range, free, stale,
 *          other generation); FIFO reuse; release vs rollback generations;
 *          retirement of a slot whose generation would wrap; allocation
 *          failure injected at every allocation of a growth scenario (status,
 *          pool unchanged and still usable); allocator balance (0 block, 0
 *          byte) and accounting back to 0 after destroy.
 *
 * @par Français
 *          Tests du pool générique de ressources : croissance, stabilité des
 *          adresses, poignées à génération, réutilisation FIFO, retrait,
 *          injection d'échec d'allocation, bilan nul à la destruction.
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
#include "resources/core/resource_pool.h"

#define CHECK(cond, msg) do { if(!(cond)) { fprintf(stderr, "  FAIL %s (%s:%d)\n", msg, __FILE__, __LINE__); (*failures)++; } } while(0)

/** Payload bytes of the test pools (not a multiple of the alignment on purpose). */
#define PAYLOAD_SIZE 40u

/** Counting allocator: live blocks/bytes, allocate calls, injected failure. */
typedef struct test_allocator
{
	unsigned calls;        /**< allocate calls, failed ones included. */
	unsigned fail_at;      /**< The fail_at-th call returns NULL (0 = never). */
	unsigned live_blocks;
	size_t live_bytes;
} test_allocator;

static void* test_allocate(void* user, size_t size, size_t alignment)
{
	test_allocator* allocator = (test_allocator*)user;
	allocator->calls++;
	if(allocator->calls == allocator->fail_at || alignment > _Alignof(max_align_t))
		return NULL;
	void* pointer = malloc(size);
	if(NULL != pointer)
	{
		allocator->live_blocks++;
		allocator->live_bytes += size;
	}
	return pointer;
}

static void test_release(void* user, void* pointer, size_t size, size_t alignment)
{
	test_allocator* allocator = (test_allocator*)user;
	(void)alignment;
	allocator->live_blocks--;
	allocator->live_bytes -= size;
	free(pointer);
}

/** Bind a fresh test allocator to memory. */
static void memory_with(engine_memory* memory, test_allocator* allocator)
{
	memset(allocator, 0, sizeof(*allocator));
	abyssal_engine_allocator hook = { allocator, test_allocate, test_release };
	(void)engine_memory_init(memory, &hook);
}

/** Header of a slot (white box: payload - payload_offset). */
static resource_slot_header* header_of(const resource_pool* pool, uint32_t index)
{
	return (resource_slot_header*)((unsigned char*)resource_pool_payload(pool, index) - pool->payload_offset);
}

/** 1 when the size bytes at p are all value. */
static int bytes_are(const void* p, unsigned char value, size_t size)
{
	const unsigned char* bytes = (const unsigned char*)p;
	size_t i = 0;
	for(i = 0; i < size; i++)
	{
		if(value != bytes[i])
			return 0;
	}
	return 1;
}

static void test_layout_and_empty(int* failures)
{
	test_allocator allocator;
	engine_memory memory;
	resource_pool pool;
	memory_with(&memory, &allocator);
	resource_pool_init(&pool, &memory, PAYLOAD_SIZE, 8u);
	CHECK(0u == allocator.calls, "init allocates nothing");
	CHECK(0u == resource_pool_slot_count(&pool) && 0u == pool.live_count && 0u == pool.chunk_count, "empty pool");
	CHECK(0 == pool.payload_offset % ENGINE_MEMORY_DEFAULT_ALIGNMENT && pool.payload_offset >= sizeof(resource_slot_header),
	      "payload after the header, aligned");
	CHECK(0 == pool.slot_size % ENGINE_MEMORY_DEFAULT_ALIGNMENT && pool.slot_size >= pool.payload_offset + PAYLOAD_SIZE,
	      "slot size holds header + payload, aligned");
	uint32_t index = 0;
	CHECK(0 == resource_pool_resolve(&pool, 0u, &index) && 0 == resource_pool_resolve(&pool, (1ull << 32) | 0u, &index),
	      "nothing resolves in an empty pool");
	CHECK(0 == resource_pool_is_live(&pool, 0u), "slot 0 of an empty pool is not live");
	resource_pool_init(&pool, &memory, PAYLOAD_SIZE, 0u);
	CHECK(1u == pool.chunk_slots, "chunk_slots 0 is taken as 1");
	resource_pool_destroy(&pool);
	CHECK(0u == allocator.calls && 0u == allocator.live_blocks, "destroying an empty pool releases nothing");
	printf("  ok layout and empty pool\n");
}

/** Growth for one chunk size: indices, handles, zeroed payloads, stable addresses, accounting. */
static void growth_with(int* failures, uint32_t chunk_slots)
{
	enum { MAX_SLOTS = 3 * 64 + 1 };
	test_allocator allocator;
	engine_memory memory;
	resource_pool pool;
	void* payloads[MAX_SLOTS];
	const uint32_t count = 3u * chunk_slots + 1u;
	uint32_t i = 0;
	int ok_index = 1, ok_handle = 0, ok_zero = 1, ok_stable = 1, ok_resolve = 1;

	memory_with(&memory, &allocator);
	resource_pool_init(&pool, &memory, PAYLOAD_SIZE, chunk_slots);
	ok_handle = 1;
	for(i = 0; i < count; i++)
	{
		uint32_t index = 0xFFFFu;
		if(RETURN_SUCCESS != resource_pool_acquire(&pool, &index) || index != i)
			ok_index = 0;
		payloads[i] = resource_pool_payload(&pool, i);
		if(!bytes_are(payloads[i], 0u, PAYLOAD_SIZE))
			ok_zero = 0;
		memset(payloads[i], (int)(0x10u + (i & 0x7Fu)), PAYLOAD_SIZE);
		const uint64_t id = resource_pool_handle(&pool, i);
		if(0u == id || (uint32_t)(id >> 32) != 1u || (uint32_t)id != i)
			ok_handle = 0;
	}
	for(i = 0; i < count; i++)
	{
		uint32_t found = 0xFFFFFFFFu;
		if(payloads[i] != resource_pool_payload(&pool, i) || !bytes_are(payloads[i], (unsigned char)(0x10u + (i & 0x7Fu)), PAYLOAD_SIZE))
			ok_stable = 0;
		if(!resource_pool_resolve(&pool, resource_pool_handle(&pool, i), &found) || found != i)
			ok_resolve = 0;
	}
	CHECK(ok_index, "fresh slots are handed in index order 0..n-1");
	CHECK(ok_handle, "handle = generation 1 << 32 | index, never 0");
	CHECK(ok_zero, "payload zeroed at acquire");
	CHECK(ok_stable, "payload addresses and contents unchanged after every growth");
	CHECK(ok_resolve, "every live handle resolves to its slot");
	CHECK(4u == pool.chunk_count && count == pool.live_count && 4u * chunk_slots == resource_pool_slot_count(&pool),
	      "one chunk per chunk_slots slots, live_count = acquired");
	CHECK(pool.chunk_capacity >= pool.chunk_count, "directory holds every chunk");
	const size_t expected_bytes = (size_t)pool.chunk_count * chunk_slots * pool.slot_size + (size_t)pool.chunk_capacity * sizeof(unsigned char*);
	CHECK(pool.chunk_count + 1u == allocator.live_blocks && expected_bytes == allocator.live_bytes,
	      "allocator holds the chunks + the directory, nothing else");
	CHECK(expected_bytes == memory.accounting.category[MEMORY_CATEGORY_HOST].current
	      && 0u == memory.accounting.category[MEMORY_CATEGORY_HOST].pending,
	      "HOST accounting = allocator live bytes");
	resource_pool_destroy(&pool);
	CHECK(0u == allocator.live_blocks && 0u == allocator.live_bytes, "destroy releases every chunk and the directory");
	CHECK(0u == memory.accounting.category[MEMORY_CATEGORY_HOST].current, "HOST accounting back to 0");
	CHECK(0u == resource_pool_slot_count(&pool) && 0u == pool.live_count && chunk_slots == pool.chunk_slots,
	      "destroyed pool is empty and keeps its configuration");
	uint32_t index = 0xFFFFu;
	CHECK(RETURN_SUCCESS == resource_pool_acquire(&pool, &index) && 0u == index, "destroyed pool is reusable");
	resource_pool_destroy(&pool);
	CHECK(0u == allocator.live_blocks, "second destroy releases everything again");
}

static void test_growth(int* failures)
{
	growth_with(failures, 1u);
	growth_with(failures, 3u);
	growth_with(failures, 64u);
	printf("  ok growth (chunk sizes 1, 3, 64)\n");
}

static void test_resolve_refusals(int* failures)
{
	test_allocator allocator;
	engine_memory memory;
	resource_pool pool;
	uint32_t a = 0, b = 0, found = 0xABCDu;
	memory_with(&memory, &allocator);
	resource_pool_init(&pool, &memory, PAYLOAD_SIZE, 4u);
	(void)resource_pool_acquire(&pool, &a);
	(void)resource_pool_acquire(&pool, &b);
	const uint64_t id_a = resource_pool_handle(&pool, a);
	CHECK(0 == resource_pool_resolve(&pool, 0u, &found), "id 0 refused");
	CHECK(0 == resource_pool_resolve(&pool, (uint64_t)a, &found), "generation 0 refused");
	CHECK(0 == resource_pool_resolve(&pool, (1ull << 32) | 4u, &found), "index beyond the slots refused");
	CHECK(0 == resource_pool_resolve(&pool, (1ull << 32) | 3u, &found), "free slot refused");
	CHECK(0 == resource_pool_resolve(&pool, id_a + (1ull << 32), &found), "other generation refused");
	CHECK(0xABCDu == found, "a refused resolution leaves *index untouched");
	CHECK(1 == resource_pool_is_live(&pool, a) && 1 == resource_pool_is_live(&pool, b) && 0 == resource_pool_is_live(&pool, 2u)
	      && 0 == resource_pool_is_live(&pool, 99u), "is_live");
	resource_pool_destroy(&pool);
	printf("  ok resolve refusals\n");
}

static void test_release_rollback_fifo(int* failures)
{
	test_allocator allocator;
	engine_memory memory;
	resource_pool pool;
	uint32_t index[4], next = 0, found = 0;
	uint32_t i = 0;
	memory_with(&memory, &allocator);
	resource_pool_init(&pool, &memory, PAYLOAD_SIZE, 4u);
	for(i = 0; i < 4u; i++)
		(void)resource_pool_acquire(&pool, &(index[i]));
	const uint64_t id2 = resource_pool_handle(&pool, 2u);
	const uint64_t id0 = resource_pool_handle(&pool, 0u);
	const unsigned calls_before = allocator.calls;

	resource_pool_release(&pool, 2u);
	resource_pool_release(&pool, 0u);
	CHECK(calls_before == allocator.calls, "release never allocates");
	CHECK(2u == pool.live_count, "live_count after two releases");
	CHECK(0 == resource_pool_resolve(&pool, id2, &found) && 0 == resource_pool_resolve(&pool, id0, &found), "released handles are stale");
	CHECK(2u == header_of(&pool, 2u)->generation && 2u == header_of(&pool, 0u)->generation, "release bumps the generation");

	memset(resource_pool_payload(&pool, 2u), 0xEE, PAYLOAD_SIZE);
	CHECK(RETURN_SUCCESS == resource_pool_acquire(&pool, &next) && 2u == next, "FIFO: first released slot reused first");
	CHECK(bytes_are(resource_pool_payload(&pool, 2u), 0u, PAYLOAD_SIZE), "reused payload zeroed");
	CHECK((2ull << 32 | 2u) == resource_pool_handle(&pool, 2u) && resource_pool_handle(&pool, 2u) != id2,
	      "reused slot gets a new handle (generation 2)");
	CHECK(0 == resource_pool_resolve(&pool, id2, &found), "old handle of the reused slot still stale");
	CHECK(RETURN_SUCCESS == resource_pool_acquire(&pool, &next) && 0u == next, "FIFO: second released slot next");
	CHECK(calls_before == allocator.calls, "reusing free slots never allocates");
	CHECK(RETURN_SUCCESS == resource_pool_acquire(&pool, &next) && 4u == next && 2u == pool.chunk_count,
	      "no free slot left: a new chunk is added");

	// Rollback: the handle was never published, the generation is kept
	const uint64_t id4 = resource_pool_handle(&pool, 4u);
	const unsigned calls_rollback = allocator.calls;
	resource_pool_rollback(&pool, 4u);
	CHECK(calls_rollback == allocator.calls, "rollback never allocates");
	CHECK(1u == header_of(&pool, 4u)->generation && 0 == resource_pool_resolve(&pool, id4, &found),
	      "rollback keeps the generation and frees the slot");
	CHECK(4u == pool.live_count, "live_count after the rollback");
	// FIFO: 5, 6, 7 were free before 4 came back
	CHECK(RETURN_SUCCESS == resource_pool_acquire(&pool, &next) && 5u == next, "rolled back slot goes to the tail");
	resource_pool_destroy(&pool);
	CHECK(0u == allocator.live_blocks && 0u == allocator.live_bytes, "balance 0 after destroy");
	printf("  ok release, rollback and FIFO reuse\n");
}

static void test_retirement(int* failures)
{
	test_allocator allocator;
	engine_memory memory;
	resource_pool pool;
	uint32_t index = 0, found = 0;
	uint32_t i = 0;
	int reused = 0;
	memory_with(&memory, &allocator);
	resource_pool_init(&pool, &memory, PAYLOAD_SIZE, 2u);
	(void)resource_pool_acquire(&pool, &index);
	CHECK(0u == index, "slot 0 taken");
	header_of(&pool, 0u)->generation = UINT32_MAX - 1u;
	resource_pool_release(&pool, 0u);
	CHECK(UINT32_MAX == header_of(&pool, 0u)->generation && 0u == header_of(&pool, 0u)->retired, "generation UINT32_MAX - 1 -> UINT32_MAX, not retired");
	// Slot 1 then slot 0 again (FIFO), now at the last generation
	(void)resource_pool_acquire(&pool, &index);
	(void)resource_pool_acquire(&pool, &index);
	CHECK(0u == index, "slot 0 reused at the last generation");
	const uint64_t last = resource_pool_handle(&pool, 0u);
	CHECK(((uint64_t)UINT32_MAX << 32) == last, "handle of the last generation");
	resource_pool_release(&pool, 0u);
	CHECK(1u == header_of(&pool, 0u)->retired && 1u == pool.retired_count && UINT32_MAX == header_of(&pool, 0u)->generation,
	      "releasing at the last generation retires the slot (no wrap)");
	CHECK(0 == resource_pool_resolve(&pool, last, &found), "handle of the retired slot is stale");
	for(i = 0; i < 6u; i++)
	{
		if(RETURN_SUCCESS == resource_pool_acquire(&pool, &index) && 0u == index)
			reused = 1;
	}
	CHECK(0 == reused, "a retired slot is never handed out again");
	CHECK(7u == pool.live_count && 8u == resource_pool_slot_count(&pool), "the pool grew around the retired slot");
	resource_pool_destroy(&pool);
	CHECK(0u == allocator.live_blocks, "balance 0 after destroy");
	printf("  ok retirement\n");
}

/** Snapshot of the fields an acquire may change. */
typedef struct pool_state
{
	uint32_t chunk_count, chunk_capacity, free_head, free_tail, live_count;
	unsigned char** chunks;
} pool_state;

static pool_state state_of(const resource_pool* pool)
{
	pool_state state = { pool->chunk_count, pool->chunk_capacity, pool->free_head, pool->free_tail, pool->live_count, pool->chunks };
	return state;
}

/** Field by field (no memcmp: the struct has padding). */
static int same_state(const pool_state* a, const pool_state* b)
{
	return a->chunk_count == b->chunk_count && a->chunk_capacity == b->chunk_capacity && a->free_head == b->free_head
	    && a->free_tail == b->free_tail && a->live_count == b->live_count && a->chunks == b->chunks;
}

static void test_allocation_failures(int* failures)
{
	enum { SLOTS = 11 };
	// Reference run: count the allocations of the scenario (11 slots in chunks of 2)
	test_allocator allocator;
	engine_memory memory;
	resource_pool pool;
	uint32_t index = 0;
	uint32_t i = 0;
	memory_with(&memory, &allocator);
	resource_pool_init(&pool, &memory, PAYLOAD_SIZE, 2u);
	for(i = 0; i < SLOTS; i++)
		(void)resource_pool_acquire(&pool, &index);
	const unsigned total = allocator.calls;
	resource_pool_destroy(&pool);
	CHECK(8u == total, "scenario allocations: 6 chunks + directories of 4 and 8");

	unsigned n = 0;
	int all_status = 1, all_unchanged = 1, all_recovered = 1, all_balanced = 1, all_counted = 1;
	for(n = 1; n <= total; n++)
	{
		int failed_once = 0;
		memory_with(&memory, &allocator);
		allocator.fail_at = n;
		resource_pool_init(&pool, &memory, PAYLOAD_SIZE, 2u);
		uint32_t acquired = 0;
		while(acquired < SLOTS)
		{
			const pool_state before = state_of(&pool);
			abyssal_engine_status status = resource_pool_acquire(&pool, &index);
			if(RETURN_SUCCESS == status)
			{
				if(index != acquired)
					all_recovered = 0;
				acquired++;
				continue;
			}
			const pool_state after = state_of(&pool);
			if(MEMORY_ALLOCATION_EXCEPTION != status || failed_once)
				all_status = 0;
			if(!same_state(&before, &after))
				all_unchanged = 0;
			failed_once = 1;
		}
		if(!failed_once)
			all_status = 0;
		const memory_category_account* host = &(memory.accounting.category[MEMORY_CATEGORY_HOST]);
		if(1u != host->failures || 0u != host->pending || host->current != allocator.live_bytes)
			all_counted = 0;
		resource_pool_destroy(&pool);
		if(0u != allocator.live_blocks || 0u != allocator.live_bytes || 0u != host->current)
			all_balanced = 0;
	}
	CHECK(all_status, "the failing allocation makes exactly one acquire return MEMORY_ALLOCATION_EXCEPTION");
	CHECK(all_unchanged, "a failed acquire leaves the pool unchanged (no half-added chunk or directory)");
	CHECK(all_recovered, "after the failure the pool keeps handing out slots in order");
	CHECK(all_counted, "one failure counted, nothing pending, accounting = allocator");
	CHECK(all_balanced, "balance 0 block / 0 byte after destroy for every failure point");
	printf("  ok allocation failure at each of the %u allocations\n", total);
}

int main(void)
{
	int failure_count = 0;
	int* failures = &failure_count;

	printf("Abyssal Engine resource pool tests\n");
	test_layout_and_empty(failures);
	test_growth(failures);
	test_resolve_refusals(failures);
	test_release_rollback_fifo(failures);
	test_retirement(failures);
	test_allocation_failures(failures);

	if(0 != failure_count)
	{
		fprintf(stderr, "%d failure(s)\n", failure_count);
		return 1;
	}
	printf("All resource pool tests passed\n");
	return 0;
}
