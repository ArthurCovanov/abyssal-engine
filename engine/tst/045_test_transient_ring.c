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
 *          The parametric checks (test_parametric, test_wanted_saturation)
 *          compute every expected value from the loop parameters: segment
 *          sizes, alignments, segment counts, retry delays, ceiling kinds.
 *
 * @par Français
 *          Arithmétique pure de l'anneau transitoire. Les contrôles
 *          paramétrés calculent toutes les valeurs attendues à partir des
 *          paramètres de boucle.
 *
 * @note    Abyssal Engine
 */

#include <stddef.h>
#include <stdint.h>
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

/* ------------------------------------------------------------------ */
/* Parametric checks: every expected value is computed from the loop  */
/* parameters (no size, alignment, count, delay or frame is assumed). */
/* ------------------------------------------------------------------ */

/** Segment sizes (granule multiples, the last one large). */
static const uint64_t PARAM_SIZES[] = { 256u, 1024u, 4096u, 1ull << 20 };
/** Offset alignments (device minimums, all <= the smallest segment). */
static const uint64_t PARAM_ALIGNMENTS[] = { 1u, 64u, 256u };
/** Segment counts (frames in flight). */
static const uint32_t PARAM_COUNTS[] = { 1u, 2u, 3u };
/** Retry delays between two failed growth attempts. */
static const uint32_t PARAM_RETRIES[] = { 0u, 1u, 60u };
/** Frames at which a growth attempt fails (timer checks). */
static const uint64_t PARAM_FAILED_FRAMES[] = { 0u, 41u };

#define PARAM_LENGTH(array) (sizeof(array) / sizeof((array)[0]))

/** Ceiling kinds: 0 = default maximum, 1 = twice the segment, 2 = the segment itself (no growth possible). */
#define PARAM_CEILING_KINDS 3u

/** Smallest multiple of alignment (a power of two) >= value, by division (independent of the module). */
static uint64_t expected_align_up(uint64_t value, uint64_t alignment)
{
	return (value + alignment - 1u) / alignment * alignment;
}

/** Smallest power of two >= value, by doubling. */
static uint64_t expected_pow2(uint64_t value)
{
	uint64_t power = 1u;
	while(power < value)
		power *= 2u;
	return power;
}

/** Growth target: max(base, pow2(wanted)) capped at max_segment. */
static uint64_t expected_target(uint64_t base, uint64_t wanted, uint64_t max_segment)
{
	uint64_t target = base;
	if(expected_pow2(wanted) > target)
		target = expected_pow2(wanted);
	if(target > max_segment)
		target = max_segment;
	return target;
}

/** Ring with a segment size, alignment, count, ceiling (0 = default) and retry delay; growth enabled. */
static void fresh_ring(transient_ring* ring, uint64_t size, uint64_t alignment, uint32_t count, uint64_t ceiling, uint32_t retry)
{
	transient_ring_init(ring, size, count, ceiling, retry, 1);
	transient_ring_set_alignment(ring, alignment);
}

/** A request refused in an empty segment 0: growth pending, wanted set. */
static void refuse_in_empty(transient_ring* ring, uint64_t request)
{
	uint64_t offset = 0;
	transient_ring_begin_frame(ring, 0);
	CHECK(0 == transient_ring_alloc(ring, request, &offset), "request refused in an empty segment");
}

/** Plan of a pending growth that must not be CEILING: checks the target, returns 1 when OK. */
static int check_plan(const transient_ring* ring, uint64_t base, uint64_t max_segment, uint64_t* target)
{
	const transient_ring_growth outcome = transient_ring_plan_growth(ring, target);
	CHECK(TRANSIENT_RING_GROWTH_OK == outcome, "plan: growth OK");
	if(TRANSIENT_RING_GROWTH_OK != outcome)
		return 0;
	CHECK(expected_target(base, ring->wanted, max_segment) == *target, "plan: max(base, pow2(wanted)) capped at the ceiling");
	CHECK(*target > ring->segment_bytes, "plan: target above the segment");
	return 1;
}

/** Every check of one configuration (segment size, alignment, count, retry delay, ceiling kind). */
static void check_config(uint64_t size, uint64_t alignment, uint32_t count, uint32_t retry, uint32_t ceiling_kind)
{
	const uint64_t ceiling = (0u == ceiling_kind) ? 0u : ((1u == ceiling_kind) ? 2u * size : size);
	const uint64_t max_segment = (0u == ceiling) ? TRANSIENT_RING_MAX_SEGMENT : ceiling;
	const uint64_t total = size * (uint64_t)count;
	const uint64_t small_wanted = expected_align_up(size + 1u, alignment);
	const uint64_t big_wanted = expected_align_up(3u * size, alignment);
	transient_ring ring;
	uint64_t offset = 0;
	uint64_t target = 0;
	uint32_t k = 0;
	size_t f = 0;

	/* 1. Geometry */
	fresh_ring(&ring, size, alignment, count, ceiling, retry);
	CHECK(size == ring.segment_bytes && max_segment == ring.max_segment_bytes, "geometry: segment bytes, ceiling");
	CHECK(count == ring.segment_count && alignment == ring.alignment && 0u == ring.used, "geometry: count, alignment, nothing used");
	CHECK(total == transient_ring_total_bytes(&ring), "geometry: total = C x count");

	/* 2. Exact fit, refusal of C + 1 (whole, used unchanged) */
	transient_ring_begin_frame(&ring, 0);
	CHECK(0 == transient_ring_alloc(&ring, size + 1u, &offset), "C + 1 refused on an empty segment");
	CHECK(0u == ring.used && size + 1u == ring.frame_refused, "C + 1 refused whole: used 0, frame_refused C + 1");
	CHECK(1u == ring.pending_growth && small_wanted == ring.wanted, "C + 1 refused: growth pending, wanted = aligned C + 1");
	transient_ring_begin_frame(&ring, 0);
	CHECK(1 == transient_ring_alloc(&ring, size, &offset), "C fits an empty segment");
	CHECK(0u == offset && size == ring.used && size == ring.high_water, "C: offset 0, used C, high water C");
	CHECK(0 == transient_ring_alloc(&ring, 1u, &offset) && size == ring.used, "one byte after C refused, used unchanged");

	/* 2b. wanted counts the aligned end of the current use (used not aligned) plus the refused bytes */
	fresh_ring(&ring, size, alignment, count, ceiling, retry);
	transient_ring_begin_frame(&ring, 0);
	CHECK(1 == transient_ring_alloc(&ring, 1u, &offset), "one byte accepted, used not aligned");
	CHECK(0 == transient_ring_alloc(&ring, size, &offset) && alignment + size == ring.wanted,
	      "wanted = aligned end of use + refused bytes");

	/* 3. Offsets inside the right segment; the segment index wraps modulo count */
	for(k = 0; k < count; k++)
	{
		transient_ring_begin_frame(&ring, k + count);
		CHECK(k == ring.segment, "segment index wraps modulo count");
		CHECK(1 == transient_ring_alloc(&ring, 1u, &offset), "first byte of segment k accepted");
		CHECK(k * size == offset && 0u == offset % alignment, "segment k starts at k x C, aligned");
		if(alignment + 1u <= size)
		{
			CHECK(1 == transient_ring_alloc(&ring, 1u, &offset) && k * size + alignment == offset,
			      "second byte starts at the aligned end of the first");
		}
		else
		{
			CHECK(0 == transient_ring_alloc(&ring, 1u, &offset), "second byte refused: no room after the aligned start");
		}
	}

	/* 4. Growth target after a refusal of C + 1 */
	fresh_ring(&ring, size, alignment, count, ceiling, retry);
	refuse_in_empty(&ring, size + 1u);
	CHECK(small_wanted == ring.wanted, "wanted after C + 1 = aligned C + 1");
	if(2u == ceiling_kind)
		CHECK(TRANSIENT_RING_GROWTH_CEILING == transient_ring_plan_growth(&ring, &target), "at the ceiling: CEILING");
	else
		check_plan(&ring, 2u * size, max_segment, &target);

	/* 5. Growth target after a refusal of 3C (next power of two above 2C) */
	fresh_ring(&ring, size, alignment, count, ceiling, retry);
	refuse_in_empty(&ring, 3u * size);
	CHECK(big_wanted == ring.wanted, "wanted after 3C = aligned 3C");
	refuse_in_empty(&ring, size + 1u);
	CHECK(big_wanted == ring.wanted, "wanted keeps the largest refusal since the last growth");
	CHECK(size + 1u == ring.frame_refused, "frame_refused restarts each frame");
	if(2u == ceiling_kind)
		CHECK(TRANSIENT_RING_GROWTH_CEILING == transient_ring_plan_growth(&ring, &target), "3C at the ceiling: CEILING");
	else
		check_plan(&ring, 2u * size, max_segment, &target);

	/* 6. Retry timer: failed frame + retry_frames, retry_now overrides it once */
	for(f = 0; f < PARAM_LENGTH(PARAM_FAILED_FRAMES); f++)
	{
		const uint64_t failed = PARAM_FAILED_FRAMES[f];
		fresh_ring(&ring, size, alignment, count, ceiling, retry);
		refuse_in_empty(&ring, size + 1u);
		transient_ring_growth_failed(&ring, failed);
		CHECK(failed + retry == ring.next_attempt_frame, "timer: next attempt = failed frame + retry_frames");
		CHECK(1u == ring.pending_growth, "failed attempt keeps the growth pending");
		if(retry > 0u)
			CHECK(0 == transient_ring_should_attempt(&ring, failed + retry - 1u), "timer: not due before failed + retry_frames");
		CHECK(1 == transient_ring_should_attempt(&ring, failed + retry), "timer: due at failed + retry_frames");
		transient_ring_request_retry(&ring);
		CHECK(1 == transient_ring_should_attempt(&ring, 0u), "request_retry: due at once");
		transient_ring_growth_failed(&ring, failed);
		CHECK(0u == ring.retry_now, "failed attempt clears retry_now");
		if(retry > 0u)
			CHECK(0 == transient_ring_should_attempt(&ring, failed + retry - 1u), "timer back in force after the failed attempt");
	}

	/* 7. Growth applied: segment replaced, state cleared, the new size fits; a second refusal plans again */
	if(2u != ceiling_kind)
	{
		fresh_ring(&ring, size, alignment, count, ceiling, retry);
		transient_ring_begin_frame(&ring, 0);
		CHECK(1 == transient_ring_alloc(&ring, size, &offset), "fill segment 0 before growth");
		CHECK(0 == transient_ring_alloc(&ring, 1u, &offset) && size + alignment == ring.wanted, "refusal after C: wanted = C + alignment");
		CHECK(check_plan(&ring, 2u * size, max_segment, &target), "plan before growth");
		transient_ring_growth_failed(&ring, PARAM_FAILED_FRAMES[1]);
		transient_ring_grown(&ring, target);
		CHECK(target == ring.segment_bytes && 1u == ring.grow_count, "grown: new segment size, one growth");
		CHECK(0u == ring.pending_growth && 0u == ring.wanted && 0u == ring.high_water && 0u == ring.next_attempt_frame,
		      "grown: pending, wanted, high water, timer cleared");
		CHECK(target * count == transient_ring_total_bytes(&ring), "grown: total = new segment x count");
		transient_ring_begin_frame(&ring, count - 1u);
		CHECK(1 == transient_ring_alloc(&ring, target, &offset) && (count - 1u) * target == offset, "new size fits, last segment");
		CHECK(0 == transient_ring_alloc(&ring, 1u, &offset), "one byte past the new size refused");
		transient_ring_begin_frame(&ring, 0);
		CHECK(0 == transient_ring_alloc(&ring, target + 1u, &offset), "C' + 1 refused after growth");
		if(target >= max_segment)
			CHECK(TRANSIENT_RING_GROWTH_CEILING == transient_ring_plan_growth(&ring, &target), "at the ceiling after growth: CEILING");
		else
			CHECK(1 == check_plan(&ring, 2u * ring.segment_bytes, max_segment, &target), "plan again after growth");
	}

	/* 8. Growth disabled: a refusal does not set pending, the plan refuses even when forced */
	transient_ring_init(&ring, size, count, ceiling, retry, 0);
	transient_ring_set_alignment(&ring, alignment);
	refuse_in_empty(&ring, size + 1u);
	CHECK(0u == ring.pending_growth, "growth disabled: refusal does not set pending");
	ring.pending_growth = 1u;
	CHECK(TRANSIENT_RING_GROWTH_NONE == transient_ring_plan_growth(&ring, &target), "growth disabled: plan NONE");

	/* 9. Ring without storage: the growth base is the initial size, not 2 x 0 */
	fresh_ring(&ring, size, alignment, count, ceiling, retry);
	transient_ring_clear_storage(&ring);
	CHECK(0u == ring.segment_bytes && size == ring.initial_segment_bytes, "no storage: initial size kept for growth");
	refuse_in_empty(&ring, 1u);
	CHECK(alignment == ring.wanted, "no storage: wanted = one aligned byte");
	check_plan(&ring, size, max_segment, &target);
}

static void test_parametric(void)
{
	size_t s = 0;
	size_t a = 0;
	size_t c = 0;
	size_t r = 0;
	uint32_t kind = 0;
	uint64_t configs = 0;
	printf("  test_parametric...\n");
	for(s = 0; s < PARAM_LENGTH(PARAM_SIZES); s++)
	{
		for(a = 0; a < PARAM_LENGTH(PARAM_ALIGNMENTS); a++)
		{
			for(c = 0; c < PARAM_LENGTH(PARAM_COUNTS); c++)
			{
				for(r = 0; r < PARAM_LENGTH(PARAM_RETRIES); r++)
				{
					for(kind = 0; kind < PARAM_CEILING_KINDS; kind++)
					{
						check_config(PARAM_SIZES[s], PARAM_ALIGNMENTS[a], PARAM_COUNTS[c], PARAM_RETRIES[r], kind);
						configs++;
					}
				}
			}
		}
	}
	printf("    %llu configurations\n", (unsigned long long)configs);
}

/** A request of the largest 64-bit size saturates wanted and the refused bytes; the plan still caps at the maximum segment. */
static void test_wanted_saturation(void)
{
	transient_ring ring;
	uint64_t offset = 0;
	uint64_t target = 0;
	size_t a = 0;
	printf("  test_wanted_saturation...\n");
	for(a = 0; a < PARAM_LENGTH(PARAM_ALIGNMENTS); a++)
	{
		fresh_ring(&ring, 256u, PARAM_ALIGNMENTS[a], 1u, 0u, 0u);
		refuse_in_empty(&ring, UINT64_MAX);
		CHECK(UINT64_MAX == ring.wanted, "wanted saturates on a huge request");
		CHECK(TRANSIENT_RING_GROWTH_OK == transient_ring_plan_growth(&ring, &target), "saturated wanted: growth OK");
		CHECK(TRANSIENT_RING_MAX_SEGMENT == target, "saturated wanted: target capped at the maximum segment");
		/* Two refusals in one frame: the refused bytes saturate too */
		fresh_ring(&ring, 256u, PARAM_ALIGNMENTS[a], 1u, 0u, 0u);
		transient_ring_begin_frame(&ring, 0);
		CHECK(0 == transient_ring_alloc(&ring, UINT64_MAX, &offset), "huge request refused");
		CHECK(0 == transient_ring_alloc(&ring, UINT64_MAX, &offset), "second huge request refused in the same frame");
		CHECK(UINT64_MAX == ring.frame_refused && UINT64_MAX == ring.wanted, "refused bytes and wanted saturate");
	}
}

/** Alignment is rounded to a power of two and clamped at 2^62 (the device domain stops far below). */
static void test_alignment_bounds(void)
{
	transient_ring ring;
	printf("  test_alignment_bounds...\n");
	fresh_ring(&ring, 256u, 1u, 1u, 0u, 0u);
	transient_ring_set_alignment(&ring, 1ull << 61);
	CHECK((1ull << 61) == ring.alignment, "alignment 2^61 kept");
	transient_ring_set_alignment(&ring, (1ull << 61) + 1u);
	CHECK((1ull << 62) == ring.alignment, "alignment 2^61 + 1 rounded to 2^62");
	transient_ring_set_alignment(&ring, UINT64_MAX);
	CHECK((1ull << 62) == ring.alignment, "alignment UINT64_MAX clamped to 2^62");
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
	test_parametric();
	test_wanted_saturation();
	test_alignment_bounds();
	if (failures > 0)
	{
		fprintf(stderr, "045_test_transient_ring: %llu failure(s)\n", (unsigned long long)failures);
		return 1;
	}
	printf("045_test_transient_ring: OK\n");
	return 0;
}
