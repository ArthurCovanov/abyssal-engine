/**
 * @file    045_test_transient_ring.c
 * @brief   Pure arithmetic of the transient uniform ring
 *          (rendering/binding/transient_ring.h, DESIGN-0003 A.3, step S6):
 *          rounding, init, alignment, linear allocation, whole refusal,
 *          growth plan and ceiling, retry timer, growth, overflow safety.
 *
 * @details Written by dev3 (agent/dev3/m3-s6-ring 5ca7033), expectations
 *          fixed by the lead to match the header contract (used = end of
 *          the last allocation; retry = failed frame + retry_frames).
 *
 * @par Français
 *          Arithmétique pure de l'anneau transitoire.
 *
 * @note    Abyssal Engine
 */

#include <stdio.h>

#include "rendering/binding/transient_ring.h"

#define CHECK(cond, msg) do { if(!(cond)) { fprintf(stderr, "  FAIL %s (%s:%d)\n", msg, __FILE__, __LINE__); failures++; } } while(0)

static uint64_t failures = 0;

static void test_round_segment(void)
{
	printf("  test_round_segment...\n");
	CHECK(transient_ring_round_segment(0u) == TRANSIENT_RING_GRANULE, "round 0");
	CHECK(transient_ring_round_segment(1u) == TRANSIENT_RING_GRANULE, "round 1");
	CHECK(transient_ring_round_segment(256u) == 256u, "round 256");
	CHECK(transient_ring_round_segment(257u) == 512u, "round 257");
	CHECK(transient_ring_round_segment(UINT64_MAX) == TRANSIENT_RING_MAX_SEGMENT, "round UINT64_MAX");
	CHECK(transient_ring_round_segment(TRANSIENT_RING_MAX_SEGMENT + 1u) == TRANSIENT_RING_MAX_SEGMENT, "round max+1");
}

static void test_init(void)
{
	printf("  test_init...\n");
	transient_ring ring;
	/* ceiling 0 -> max_segment_bytes defaults to TRANSIENT_RING_MAX_SEGMENT */
	transient_ring_init(&ring, 1024u, 2, 0u, 0, 1);
	CHECK(ring.max_segment_bytes == TRANSIENT_RING_MAX_SEGMENT, "init: ceiling 0 = max");
	/* ceiling below initial -> ceiling = initial */
	transient_ring_init(&ring, 1024u, 2, 256u, 0, 1);
	CHECK(ring.max_segment_bytes == 256u, "init: ceiling below initial");
	/* segment_count 0 -> 1 */
	transient_ring_init(&ring, 1024u, 0, 0u, 0, 1);
	CHECK(ring.segment_count == 1u, "init: segment_count 0 -> 1");
	/* alignment default 1 */
	transient_ring_init(&ring, 1024u, 1, 0u, 0, 1);
	CHECK(ring.alignment == 1u, "init: alignment default 1");
	/* segment default 0 */
	CHECK(ring.segment == 0u, "init: segment default 0");
}

static void test_set_alignment(void)
{
	printf("  test_set_alignment...\n");
	transient_ring ring;
	transient_ring_init(&ring, 1024u, 1, 0u, 0, 1);
	transient_ring_set_alignment(&ring, 0u);
	CHECK(ring.alignment == 1u, "set alignment 0 -> 1");
	transient_ring_set_alignment(&ring, 48u);
	CHECK(ring.alignment == 64u, "set alignment 48 -> 64");
	transient_ring_set_alignment(&ring, 64u);
	CHECK(ring.alignment == 64u, "set alignment 64 -> 64");
	transient_ring_set_alignment(&ring, 128u);
	CHECK(ring.alignment == 128u, "set alignment 128 -> 128");
}

static void test_total_bytes(void)
{
	printf("  test_total_bytes...\n");
	transient_ring ring;
	transient_ring_init(&ring, 256u, 4, 0u, 0, 1);
	CHECK(transient_ring_total_bytes(&ring) == 1024u, "total_bytes 4*256");
	transient_ring_init(&ring, 1024u, 1, 0u, 0, 1);
	CHECK(transient_ring_total_bytes(&ring) == 1024u, "total_bytes 1*1024");
}

static void test_begin_frame(void)
{
	printf("  test_begin_frame...\n");
	transient_ring ring;
	transient_ring_init(&ring, 256u, 4, 0u, 0, 1);
	/* First frame */
	transient_ring_begin_frame(&ring, 0);
	CHECK(ring.used == 0u, "begin_frame: used reset");
	CHECK(ring.frame_refused == 0u, "begin_frame: frame_refused reset");
	CHECK(ring.segment == 0u, "begin_frame: segment 0");
	/* Second frame */
	transient_ring_begin_frame(&ring, 2);
	CHECK(ring.segment == 2u, "begin_frame: segment 2");
	/* Wrap-around */
	transient_ring_begin_frame(&ring, 10);
	CHECK(ring.segment == 2u, "begin_frame: segment wrap");
}

static void test_size_zero(void)
{
	printf("  test_size_zero...\n");
	transient_ring ring;
	uint64_t offset;
	transient_ring_init(&ring, 256u, 1, 0u, 0, 1);
	CHECK(transient_ring_alloc(&ring, 0u, &offset) == 0, "alloc size 0 refused");
	CHECK(ring.used == 0u, "alloc size 0: used unchanged");
}

static void test_exact_fill(void)
{
	printf("  test_exact_fill...\n");
	transient_ring ring;
	uint64_t offset;
	transient_ring_init(&ring, 256u, 1, 0u, 0, 1);
	/* Allocate exactly 256 bytes (fills the segment) */
	CHECK(transient_ring_alloc(&ring, 256u, &offset) == 1, "alloc exact fill accepted");
	CHECK(offset == 0u, "alloc exact fill: offset 0");
	CHECK(ring.used == 256u, "alloc exact fill: used = 256");
	/* Next request should be refused */
	CHECK(transient_ring_alloc(&ring, 1u, &offset) == 0, "alloc after exact fill refused");
	CHECK(ring.frame_refused == 1u, "alloc after exact fill: frame_refused = 1");
}

static void test_offset_alignment(void)
{
	printf("  test_offset_alignment...\n");
	transient_ring ring;
	uint64_t offset;
	transient_ring_init(&ring, 256u, 1, 0u, 0, 1);
	transient_ring_set_alignment(&ring, 64u);
	/* Align 64: offset should be multiple of 64 */
	CHECK(transient_ring_alloc(&ring, 100u, &offset) == 1, "alloc 100 with align 64");
	CHECK(offset % 64u == 0u, "alloc 100: offset aligned to 64");
	CHECK(offset == 0u, "alloc 100: first offset 0");
	CHECK(ring.used == 100u, "alloc 100: used = end of the allocation (100)");
	/* Next start is aligned up to 128: 129 bytes do not fit (128 + 129 > 256), refused whole */
	CHECK(transient_ring_alloc(&ring, 129u, &offset) == 0, "alloc 129 after 100 refused (aligned start 128)");
	CHECK(ring.used == 100u, "refusal keeps used");
	CHECK(transient_ring_alloc(&ring, 128u, &offset) == 1, "alloc 128 after 100 accepted (exact fill from 128)");
	CHECK(offset == 128u, "alloc 128: offset aligned up to 128");
	CHECK(ring.used == 256u, "alloc 128: used = 256");
}

static void test_refusal_state(void)
{
	printf("  test_refusal_state...\n");
	transient_ring ring;
	uint64_t offset;
	transient_ring_init(&ring, 256u, 1, 0u, 0, 1);
	/* Allocate 200 bytes */
	CHECK(transient_ring_alloc(&ring, 200u, &offset) == 1, "alloc 200 accepted");
	CHECK(ring.used == 200u, "alloc 200: used = 200");
	/* Allocate 60 bytes - should fit (200+60=260 > 256, so refuse) */
	CHECK(transient_ring_alloc(&ring, 60u, &offset) == 0, "alloc 60 refused");
	CHECK(ring.used == 200u, "alloc 60: used unchanged");
	CHECK(ring.frame_refused == 60u, "alloc 60: frame_refused = 60");
	CHECK(ring.pending_growth == 1u, "alloc 60: pending_growth set");
}

static void test_later_smaller_fit(void)
{
	printf("  test_later_smaller_fit...\n");
	transient_ring ring;
	uint64_t offset1, offset2;
	transient_ring_init(&ring, 256u, 1, 0u, 0, 1);
	/* Refuse a request */
	transient_ring_alloc(&ring, 200u, &offset1);  /* used=200 */
	CHECK(transient_ring_alloc(&ring, 60u, &offset2) == 0, "refuse 60");
	/* Now allocate 50 bytes - should fit in remaining 56 bytes (256-200=56) */
	CHECK(transient_ring_alloc(&ring, 50u, &offset2) == 1, "alloc 50 after refusal accepted");
	CHECK(ring.used == 250u, "alloc 50 after refusal: used = 250");
}

static void test_plan_growth_none(void)
{
	printf("  test_plan_growth_none...\n");
	transient_ring ring;
	/* Growth disabled */
	transient_ring_init(&ring, 256u, 1, 0u, 0, 0);
	uint64_t new_seg;
	CHECK(transient_ring_plan_growth(&ring, &new_seg) == TRANSIENT_RING_GROWTH_NONE, "plan growth: disabled");
	/* Growth enabled, no pending */
	transient_ring_init(&ring, 256u, 1, 0u, 0, 1);
	ring.pending_growth = 0u;
	CHECK(transient_ring_plan_growth(&ring, &new_seg) == TRANSIENT_RING_GROWTH_NONE, "plan growth: no pending");
}

static void test_plan_growth_ok(void)
{
	printf("  test_plan_growth_ok...\n");
	transient_ring ring;
	uint64_t new_seg;
	/* 2C target */
	transient_ring_init(&ring, 256u, 1, 0u, 0, 1);
	ring.wanted = 100u;
	ring.segment_bytes = 256u;
	ring.pending_growth = 1u;
	ring.growth_enabled = 1;
	CHECK(transient_ring_plan_growth(&ring, &new_seg) == TRANSIENT_RING_GROWTH_OK, "plan growth: OK");
	CHECK(new_seg == 512u || new_seg == 2 * 256u, "plan growth: target = 2C or pw2 of wanted");
	/* CEILING when C == ceiling */
	transient_ring_init(&ring, 256u, 1, 256u, 0, 1);
	ring.pending_growth = 1u;
	CHECK(transient_ring_plan_growth(&ring, &new_seg) == TRANSIENT_RING_GROWTH_CEILING, "plan growth: ceiling");
}

static void test_should_attempt(void)
{
	printf("  test_should_attempt...\n");
	transient_ring ring;
	/* No pending */
	transient_ring_init(&ring, 256u, 1, 0u, 0, 1);
	ring.pending_growth = 0u;
	CHECK(transient_ring_should_attempt(&ring, 0) == 0, "should_attempt: no pending");
	/* Pending with retry_now */
	ring.pending_growth = 1u;
	ring.retry_now = 1u;
	CHECK(transient_ring_should_attempt(&ring, 0) == 1, "should_attempt: retry_now");
	/* Pending, frame >= next_attempt_frame */
	ring.retry_now = 0u;
	ring.next_attempt_frame = 5u;
	CHECK(transient_ring_should_attempt(&ring, 5) == 1, "should_attempt: frame >= next");
	CHECK(transient_ring_should_attempt(&ring, 4) == 0, "should_attempt: frame < next");
}

static void test_growth_failed(void)
{
	printf("  test_growth_failed...\n");
	transient_ring ring;
	transient_ring_init(&ring, 256u, 1, 0u, 0u, 1);
	ring.pending_growth = 1u;
	ring.next_attempt_frame = 0u;
	/* retry_frames 0: retry every frame (next attempt = the failed frame itself) */
	transient_ring_growth_failed(&ring, 3);
	CHECK(ring.next_attempt_frame == 3u, "growth_failed: retry_frames 0 -> next=frame");
	CHECK(transient_ring_should_attempt(&ring, 4u) == 1, "retry_frames 0: next frame attempts");
	/* retry_frames > 0 */
	transient_ring_init(&ring, 256u, 1, 0u, 3u, 1);
	ring.pending_growth = 1u;
	ring.next_attempt_frame = 0u;
	transient_ring_growth_failed(&ring, 2);
	CHECK(ring.next_attempt_frame == 5u, "growth_failed: retry_frames 3 -> next=2+3");
}

static void test_grown(void)
{
	printf("  test_grown...\n");
	transient_ring ring;
	uint64_t new_seg = 512u;
	transient_ring_init(&ring, 256u, 1, 0u, 0, 1);
	ring.pending_growth = 1u;
	ring.wanted = 200u;
	ring.high_water = 100u;
	transient_ring_grown(&ring, new_seg);
	CHECK(ring.segment_bytes == new_seg, "grown: segment_bytes updated");
	CHECK(ring.pending_growth == 0u, "grown: pending_growth cleared");
	CHECK(ring.wanted == 0u, "grown: wanted cleared");
	CHECK(ring.high_water == 0u, "grown: high_water cleared");
	CHECK(ring.next_attempt_frame == 0u, "grown: next_attempt_frame cleared");
	CHECK(ring.grow_count == 1u, "grown: grow_count incremented");
}

static void test_overflow_safe(void)
{
	printf("  test_overflow_safe...\n");
	transient_ring ring;
	uint64_t offset;
	transient_ring_init(&ring, 1u, 1, 0u, 0, 1);
	/* size = UINT64_MAX should be refused (no overflow) */
	CHECK(transient_ring_alloc(&ring, UINT64_MAX, &offset) == 0, "alloc UINT64_MAX: refused");
	CHECK(ring.used == 0u, "alloc UINT64_MAX: used unchanged");
}

static void test_clear_storage(void)
{
	printf("  test_clear_storage...\n");
	transient_ring ring;
	transient_ring_init(&ring, 0u, 1, 0u, 0, 1);
	transient_ring_clear_storage(&ring);
	CHECK(ring.segment_bytes == 0u, "clear_storage: segment_bytes 0");
	/* Request refused on no-storage ring */
	uint64_t offset;
	CHECK(transient_ring_alloc(&ring, 100u, &offset) == 0, "no-storage: alloc refused");
	CHECK(ring.pending_growth == 1u, "no-storage: pending_growth set after refusal");
}

int main(void)
{
	printf("045_test_transient_ring: running tests\n");
	test_round_segment();
	test_init();
	test_set_alignment();
	test_total_bytes();
	test_begin_frame();
	test_size_zero();
	test_exact_fill();
	test_offset_alignment();
	test_refusal_state();
	test_later_smaller_fit();
	test_plan_growth_none();
	test_plan_growth_ok();
	test_should_attempt();
	test_growth_failed();
	test_grown();
	test_overflow_safe();
	test_clear_storage();
	if (failures > 0)
	{
		fprintf(stderr, "045_test_transient_ring: %llu failure(s)\n", (unsigned long long)failures);
		return 1;
	}
	printf("045_test_transient_ring: OK\n");
	return 0;
}
