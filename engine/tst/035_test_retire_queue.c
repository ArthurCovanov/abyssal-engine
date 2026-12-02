/**
 * @file    035_test_retire_queue.c
 * @brief   Unit tests of the deferred destruction core: retire queue
 *          (resources/core/retire_queue.h), GPU frame serials
 *          (core/frame/frame_serial.h) and deferred pool slots
 *          (resource_pool_defer / resource_pool_reclaim).
 *
 * @details Pure (no Vulkan, no engine instance), simulated serials. Covers:
 *          FIFO = serial order (a lower pushed serial is raised to the tail),
 *          only entries with serial <= completed are released, per-call limit
 *          (the rest stays queued, nothing is dropped, order kept), the
 *          handler may release the memory holding the link, flush releases
 *          everything, push never allocates (counting allocator); serials:
 *          completed only from signalled fences, frames without submit
 *          (skipped / failed submit) complete with the previous submit, held
 *          fences block retirement, device idle inside and outside a frame,
 *          monotonic completed; deferred pool slots: handle stale at once,
 *          payload kept and slot not reused until reclaim, exhausted
 *          generation retired at reclaim, accounting back to 0.
 *
 * @par Français
 *          Tests purs de la file de retrait, des numéros de série GPU et des
 *          emplacements différés du pool.
 *
 * @note    Abyssal Engine
 */

#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "core/frame/frame_serial.h"
#include "core/return_codes.h"
#include "memory/allocator.h"
#include "resources/core/resource_pool.h"
#include "resources/core/retire_queue.h"

#define CHECK(cond, msg) do { if(!(cond)) { fprintf(stderr, "  FAIL %s (%s:%d)\n", msg, __FILE__, __LINE__); (*failures)++; } } while(0)

#define ENTRY_COUNT 16u

/** A retirable test resource: the link lives inside it (intrusive). */
typedef struct test_entry
{
	uint32_t id;
	retire_link link;
} test_entry;

/** Handler log: ids in release order. */
typedef struct release_log
{
	uint32_t ids[64];
	uint32_t count;
	uint32_t freed;      /**< Entries released through free() by the handler. */
} release_log;

static void log_release(void* context, retire_link* link)
{
	release_log* log = (release_log*)context;
	const test_entry* entry = (const test_entry*)((unsigned char*)link - offsetof(test_entry, link));
	if(log->count < 64u)
		log->ids[log->count] = entry->id;
	log->count++;
}

static void free_release(void* context, retire_link* link)
{
	release_log* log = (release_log*)context;
	test_entry* entry = (test_entry*)((unsigned char*)link - offsetof(test_entry, link));
	log_release(context, link);
	free(entry);  // the handler owns the record: the queue must not touch the link afterwards
	log->freed++;
}

/** Counting allocator (live blocks, calls). */
typedef struct test_allocator
{
	unsigned calls;
	unsigned live_blocks;
	size_t live_bytes;
} test_allocator;

static void* test_allocate(void* user, size_t size, size_t alignment)
{
	test_allocator* allocator = (test_allocator*)user;
	(void)alignment;
	allocator->calls++;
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

static void test_order_and_serials(int* failures)
{
	test_entry entries[ENTRY_COUNT];
	release_log log;
	retire_queue queue;
	uint32_t i = 0;
	memset(entries, 0, sizeof(entries));
	memset(&log, 0, sizeof(log));
	for(i = 0; i < ENTRY_COUNT; i++)
		entries[i].id = i;
	retire_queue_init(&queue, &log);
	retire_queue_set_handler(&queue, RETIRE_KIND_GRAPHICS_PIPELINE, log_release);

	CHECK(0u == retire_queue_collect(&queue, UINT64_MAX, RETIRE_QUEUE_UNBOUNDED) && 0u == log.count, "empty queue releases nothing");
	retire_queue_push(&queue, &entries[0].link, RETIRE_KIND_GRAPHICS_PIPELINE, 1);
	retire_queue_push(&queue, &entries[1].link, RETIRE_KIND_GRAPHICS_PIPELINE, 1);
	retire_queue_push(&queue, &entries[2].link, RETIRE_KIND_GRAPHICS_PIPELINE, 3);
	retire_queue_push(&queue, &entries[3].link, RETIRE_KIND_GRAPHICS_PIPELINE, 2);  // lower than the tail
	CHECK(4u == queue.count && 4u == queue.pushed && 1u == entries[0].link.queued, "4 entries queued");
	CHECK(3u == entries[3].link.serial, "a lower serial is raised to the tail serial (never earlier)");

	CHECK(0u == retire_queue_collect(&queue, 0, RETIRE_QUEUE_UNBOUNDED) && 4u == queue.count, "serial 0 complete: nothing ready");
	CHECK(2u == retire_queue_collect(&queue, 1, RETIRE_QUEUE_UNBOUNDED), "serial 1 complete: the two serial-1 entries");
	CHECK(2u == log.count && 0u == log.ids[0] && 1u == log.ids[1], "released oldest first (0 then 1)");
	CHECK(0u == entries[0].link.queued && NULL == entries[0].link.next, "released link reset");
	CHECK(0u == retire_queue_collect(&queue, 2, RETIRE_QUEUE_UNBOUNDED) && 2u == queue.count, "serial 2: raised entry 3 waits for 3");
	CHECK(2u == retire_queue_collect(&queue, 3, RETIRE_QUEUE_UNBOUNDED) && 4u == log.count, "serial 3: the rest");
	CHECK(2u == log.ids[2] && 3u == log.ids[3], "FIFO order kept (2 then 3)");
	CHECK(0u == queue.count && NULL == queue.head && NULL == queue.tail && 4u == queue.released, "queue empty, counters");

	// A link may be queued again once released (the slot is reused) / un maillon peut resservir
	retire_queue_push(&queue, &entries[0].link, RETIRE_KIND_GRAPHICS_PIPELINE, 7);
	CHECK(1u == queue.count && 7u == entries[0].link.serial, "reused link queued again with its new serial");
	CHECK(1u == retire_queue_flush(&queue) && 5u == log.count && 0u == log.ids[4], "flush releases it whatever its serial");
}

static void test_limit_never_drops(int* failures)
{
	test_entry entries[ENTRY_COUNT];
	release_log log;
	retire_queue queue;
	uint32_t i = 0;
	memset(entries, 0, sizeof(entries));
	memset(&log, 0, sizeof(log));
	retire_queue_init(&queue, &log);
	retire_queue_set_handler(&queue, RETIRE_KIND_GRAPHICS_PIPELINE, log_release);
	for(i = 0; i < 10u; i++)
	{
		entries[i].id = i;
		retire_queue_push(&queue, &entries[i].link, RETIRE_KIND_GRAPHICS_PIPELINE, 2);
	}
	entries[10].id = 10;
	retire_queue_push(&queue, &entries[10].link, RETIRE_KIND_GRAPHICS_PIPELINE, 9);

	CHECK(4u == retire_queue_collect(&queue, 5, 4) && 7u == queue.count, "limit 4: exactly 4 released, 7 stay queued");
	CHECK(4u == retire_queue_collect(&queue, 5, 4) && 3u == queue.count, "next call: 4 more");
	CHECK(2u == retire_queue_collect(&queue, 5, 4) && 1u == queue.count, "then the last 2 ready ones (entry 10 not ready)");
	CHECK(0u == retire_queue_collect(&queue, 5, 0) && 1u == queue.count, "limit 0 releases nothing");
	int ordered = (10u == log.count);
	for(i = 0; i < 10u && ordered; i++)
		ordered = (log.ids[i] == i);
	CHECK(ordered, "overflow kept the order and dropped nothing (ids 0..9)");
	CHECK(1u == retire_queue_collect(&queue, 9, 4) && 0u == queue.count && 11u == queue.released && 11u == queue.pushed,
	      "every pushed entry released exactly once");
}

static void test_handler_frees_link(int* failures)
{
	release_log log;
	retire_queue queue;
	uint32_t i = 0;
	memset(&log, 0, sizeof(log));
	retire_queue_init(&queue, &log);
	retire_queue_set_handler(&queue, RETIRE_KIND_GRAPHICS_PIPELINE, free_release);
	for(i = 0; i < 5u; i++)
	{
		test_entry* entry = (test_entry*)calloc(1u, sizeof(test_entry));
		if(NULL == entry)
			return;
		entry->id = 100u + i;
		retire_queue_push(&queue, &(entry->link), RETIRE_KIND_GRAPHICS_PIPELINE, (uint64_t)i);
	}
	CHECK(2u == retire_queue_collect(&queue, 1, RETIRE_QUEUE_UNBOUNDED) && 2u == log.freed, "handler freed the 2 ready records");
	CHECK(3u == retire_queue_flush(&queue) && 5u == log.freed && 0u == queue.count, "flush: every record freed (teardown)");
	CHECK(104u == log.ids[4], "flush kept the order");
}

static void test_push_never_allocates(int* failures)
{
	test_allocator allocator;
	engine_memory memory;
	resource_pool pool;
	release_log log;
	retire_queue queue;
	uint32_t slots[ENTRY_COUNT];
	uint32_t i = 0;
	memset(&allocator, 0, sizeof(allocator));
	memset(&log, 0, sizeof(log));
	abyssal_engine_allocator hook = { &allocator, test_allocate, test_release };
	CHECK(RETURN_SUCCESS == engine_memory_init(&memory, &hook), "memory bound to the counting allocator");
	resource_pool_init(&pool, &memory, sizeof(test_entry), 4u);
	retire_queue_init(&queue, &log);
	retire_queue_set_handler(&queue, RETIRE_KIND_GRAPHICS_PIPELINE, log_release);
	for(i = 0; i < 8u; i++)
	{
		CHECK(RETURN_SUCCESS == resource_pool_acquire(&pool, &slots[i]), "acquire (creation path)");
		((test_entry*)resource_pool_payload(&pool, slots[i]))->id = i;
	}
	const unsigned calls = allocator.calls;
	const uint64_t handle = resource_pool_handle(&pool, slots[2]);
	for(i = 0; i < 8u; i++)
	{
		test_entry* entry = (test_entry*)resource_pool_payload(&pool, slots[i]);
		resource_pool_defer(&pool, slots[i]);
		retire_queue_push(&queue, &(entry->link), RETIRE_KIND_GRAPHICS_PIPELINE, 1);
	}
	CHECK(calls == allocator.calls, "defer + push of 8 resources: no allocator call");
	CHECK(8u == pool.deferred_count && 0u == pool.live_count, "8 slots deferred");
	uint32_t found = 0;
	CHECK(0 == resource_pool_resolve(&pool, handle, &found), "deferred handle stale at once");
	CHECK(2u == ((test_entry*)resource_pool_payload(&pool, slots[2]))->id, "deferred payload kept");
	uint32_t other = 0;
	CHECK(RETURN_SUCCESS == resource_pool_acquire(&pool, &other) && other >= 8u, "a deferred slot is not reused before reclaim");
	resource_pool_rollback(&pool, other);
	(void)retire_queue_collect(&queue, 1, RETIRE_QUEUE_UNBOUNDED);
	for(i = 0; i < 8u; i++)
		resource_pool_reclaim(&pool, slots[log.ids[i]]);
	CHECK(8u == log.count && 0u == pool.deferred_count && 0u == pool.retired_count, "every deferred slot reclaimed");
	CHECK(RETURN_SUCCESS == resource_pool_acquire(&pool, &other) && other >= 8u, "FIFO: never-used slots first after reclaim");
	resource_pool_release(&pool, other);

	// Exhausted generation: the deferred slot is retired at reclaim / génération épuisée : retiré
	uint32_t last = 0;
	CHECK(RETURN_SUCCESS == resource_pool_acquire(&pool, &last), "acquire for the exhausted case");
	resource_slot_header* header = (resource_slot_header*)((unsigned char*)resource_pool_payload(&pool, last) - pool.payload_offset);
	header->generation = UINT32_MAX;
	const uint64_t last_handle = resource_pool_handle(&pool, last);
	resource_pool_defer(&pool, last);
	CHECK(0 == resource_pool_resolve(&pool, last_handle, &found) && UINT32_MAX == header->generation, "exhausted: stale, generation not wrapped");
	resource_pool_reclaim(&pool, last);
	CHECK(1u == pool.retired_count && 0u == pool.deferred_count && !resource_pool_is_deferred(&pool, last), "exhausted slot retired at reclaim");
	resource_pool_destroy(&pool);
	CHECK(0u == allocator.live_blocks && 0u == allocator.live_bytes, "allocator balance 0 after destroy");
	CHECK(0u == memory.accounting.category[MEMORY_CATEGORY_HOST].current, "HOST accounting back to 0");
}

/**
 * pending_bytes saturates at 0 on over-subtraction (caller accounting bug class),
 * with pending_underflow_* anomaly counters; a normal counted flow leaves them at 0.
 * / Saturation de pending_bytes + compteurs d'anomalie ; flux normal à 0.
 */
static void test_pending_underflow(int* failures)
{
	test_entry entries[4];
	release_log log;
	retire_queue queue;
	memset(entries, 0, sizeof(entries));
	memset(&log, 0, sizeof(log));
	entries[0].id = 0;
	entries[1].id = 1;
	entries[2].id = 2;
	retire_queue_init(&queue, &log);
	retire_queue_set_handler(&queue, RETIRE_KIND_BUFFER, log_release);
	CHECK(0u == queue.pending_underflow_count && 0u == queue.pending_underflow_bytes,
	      "init: no pending underflow anomaly");

	/* Normal counted push/collect: pending tracks exactly, no anomaly. */
	retire_queue_push_counted(&queue, &entries[0].link, RETIRE_KIND_BUFFER, 1,
	                          MEMORY_CATEGORY_GPU, 100u);
	CHECK(100u == queue.pending_bytes[MEMORY_CATEGORY_GPU], "normal push: pending 100");
	CHECK(1u == retire_queue_collect(&queue, 1, RETIRE_QUEUE_UNBOUNDED), "normal collect");
	CHECK(0u == queue.pending_bytes[MEMORY_CATEGORY_GPU], "normal collect: pending 0");
	CHECK(0u == queue.pending_underflow_count && 0u == queue.pending_underflow_bytes,
	      "normal flow: underflow counters stay 0");

	/*
	 * Simulate a caller accounting bug: lower pending_bytes of the category below
	 * a queued link's bytes before it is retired (e.g. double-count fix elsewhere).
	 * Collect must saturate pending at 0 and record the excess.
	 */
	retire_queue_push_counted(&queue, &entries[1].link, RETIRE_KIND_BUFFER, 2,
	                          MEMORY_CATEGORY_GPU, 250u);
	CHECK(250u == queue.pending_bytes[MEMORY_CATEGORY_GPU], "underflow setup: pending 250");
	queue.pending_bytes[MEMORY_CATEGORY_GPU] = 100u;  /* bug simulation: pending too low */
	CHECK(1u == retire_queue_collect(&queue, 2, RETIRE_QUEUE_UNBOUNDED), "underflow collect");
	CHECK(0u == queue.pending_bytes[MEMORY_CATEGORY_GPU],
	      "underflow: pending_bytes saturates at 0");
	CHECK(1u == queue.pending_underflow_count, "underflow: count == 1");
	CHECK(150u == queue.pending_underflow_bytes, "underflow: bytes == excess 150 (250-100)");

	/* A later normal release does not raise the counters again. */
	const uint64_t anomalies = queue.pending_underflow_count;
	const uint64_t anomaly_bytes = queue.pending_underflow_bytes;
	retire_queue_push_counted(&queue, &entries[2].link, RETIRE_KIND_BUFFER, 3,
	                          MEMORY_CATEGORY_HOST, 40u);
	CHECK(1u == retire_queue_collect(&queue, 3, RETIRE_QUEUE_UNBOUNDED), "post-anomaly normal collect");
	CHECK(0u == queue.pending_bytes[MEMORY_CATEGORY_HOST], "post-anomaly: HOST pending 0");
	CHECK(anomalies == queue.pending_underflow_count && anomaly_bytes == queue.pending_underflow_bytes,
	      "normal path after anomaly does not raise underflow counters");
}

static void test_serials(int* failures)
{
	frame_serial s;
	frame_serial_init(&s);
	CHECK(0u == s.recording && 0u == s.completed && 0u == frame_serial_destroy_serial(&s), "init: serial 0, complete");

	// Frame 1 submitted on slot 0 / frame 1 soumise sur le créneau 0
	CHECK(1u == frame_serial_begin(&s), "frame 1");
	frame_serial_fences(&s, 3u);
	CHECK(0u == s.completed, "open frame 1 is never complete before its submit");
	CHECK(1u == frame_serial_destroy_serial(&s), "destroy during frame 1 waits for serial 1");
	frame_serial_submitted(&s, 0);
	frame_serial_end(&s);
	CHECK(1u == s.submitted && 1u == s.slot_serial[0] && 1u == frame_serial_destroy_serial(&s), "frame 1 submitted; destroy after it waits for 1");

	// Frame 2: slot 1 waited (nothing there), slot 0 still busy / créneau 0 encore occupé
	CHECK(2u == frame_serial_begin(&s), "frame 2");
	frame_serial_fences(&s, 2u);
	CHECK(0u == s.completed, "slot 0 busy: serial 1 not complete");
	frame_serial_submitted(&s, 1);
	frame_serial_end(&s);

	// Frame 3: slot 0 signalled (serial 1) but slot 1 busy (serial 2)
	frame_serial_begin(&s);
	frame_serial_fences(&s, 1u);
	CHECK(1u == s.completed, "slot 0 signalled: completed = 1 only");
	frame_serial_end(&s);  // skipped frame 3 (no submit)

	// Frame 4: everything signalled -> 2, and the skipped frame 3 too
	frame_serial_begin(&s);
	frame_serial_fences(&s, 3u);
	CHECK(3u == s.completed, "all fences: submits done, skipped frame 3 complete, open frame 4 not");
	frame_serial_end(&s);  // failed submit: frame 4 consumes its number without GPU work
	frame_serial_begin(&s);
	frame_serial_fences(&s, 3u);
	CHECK(4u == s.completed, "failed-submit frame 4 completes with the previous submit");

	// Frame 5 submitted on slot 0, then 100 skipped frames with the fence held: no progress
	frame_serial_submitted(&s, 0);
	frame_serial_end(&s);
	uint32_t i = 0;
	for(i = 0; i < 100u; i++)
	{
		frame_serial_begin(&s);
		frame_serial_fences(&s, 2u);  // slot 1 waited, slot 0 busy
		frame_serial_end(&s);
	}
	CHECK(4u == s.completed, "held fence of serial 5: skipped frames do not complete past it");
	frame_serial_begin(&s);
	frame_serial_fences(&s, 1u);
	CHECK(s.recording - 1u == s.completed, "fence signalled: every skipped frame complete up to the open one");
	const uint64_t before = s.completed;
	frame_serial_fences(&s, 0u);
	CHECK(before == s.completed, "completed never goes back");

	// Device idle inside an open frame before its submit, then after it
	frame_serial_submitted(&s, 1);
	frame_serial_end(&s);
	const uint64_t pending = s.recording;
	frame_serial_begin(&s);
	CHECK(pending - 1u == s.completed, "submit of the previous frame pending");
	frame_serial_device_idle(&s);
	CHECK(pending == s.completed, "idle in an open, unsubmitted frame: every submit, not the open frame");
	frame_serial_submitted(&s, 0);
	frame_serial_device_idle(&s);
	CHECK(s.recording == s.completed, "idle after the submit of the open frame: its serial complete");
	frame_serial_end(&s);
	frame_serial_begin(&s);
	frame_serial_end(&s);
	frame_serial_device_idle(&s);
	CHECK(s.recording == s.completed, "idle between frames: the last (skipped) frame complete");
	const uint64_t submitted = s.submitted;
	frame_serial_submitted(&s, 7u);
	CHECK(submitted == s.submitted && s.recording != s.submitted, "out-of-range slot ignored");
}

int main(void)
{
	int failures = 0;
	test_order_and_serials(&failures);
	test_limit_never_drops(&failures);
	test_handler_frees_link(&failures);
	test_push_never_allocates(&failures);
	test_pending_underflow(&failures);
	test_serials(&failures);
	if(0 != failures)
	{
		fprintf(stderr, "035_test_retire_queue: %d failure(s)\n", failures);
		return 1;
	}
	printf("035_test_retire_queue: OK\n");
	return 0;
}
