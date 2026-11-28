/**
 * @file    transient_ring.h
 * @brief   INTERNAL: arithmetic of the transient uniform ring (engine API v13,
 *          DESIGN-0003 A.3, step S6): segments, aligned linear allocation,
 *          whole refusal on overflow, growth target, retry timer.
 *
 * @details Pure logic, no Vulkan, no allocation: the engine owns the GPU
 *          buffer (core/engine_transient.c) and asks this module where each
 *          request goes. The ring is ONE buffer of segment_count segments of
 *          segment_bytes each (one per frame in flight). A frame allocates
 *          linearly in the segment of its frame slot (offsets aligned on the
 *          device alignment); transient_ring_begin_frame resets it once the GPU
 *          finished with that slot. A request that does not fit the rest of
 *          the segment is REFUSED WHOLE (never truncated): the bytes the frame
 *          wanted are remembered and, with growth enabled, a growth is pending;
 *          the engine tries it at the next frame_begin (transient_ring_should_attempt)
 *          with the size of transient_ring_plan_growth; a failed attempt is
 *          retried after retry_frames frames, or at once after
 *          transient_ring_request_retry (budget changed). No value of the
 *          tests is assumed by this logic: every size and the retry delay are
 *          parameters.
 *
 * @par Français
 *          Arithmétique de l'anneau transitoire : segments, allocation linéaire
 *          alignée, refus entier, cible de croissance, minuterie de nouvel
 *          essai. Logique pure, sans Vulkan ni allocation.
 *
 * @note    Abyssal Engine
 */

#ifndef _INC_TRANSIENT_RING_H_
#define _INC_TRANSIENT_RING_H_

#include <stdint.h>

#ifdef __cplusplus
extern "C"
{
#endif

/** Segment sizes are multiples of this (and at least this). */
#define TRANSIENT_RING_GRANULE 256u

/** Largest segment (2^31 bytes): every offset of a 2-segment ring fits the
 *  32-bit dynamic offsets of Vulkan. */
#define TRANSIENT_RING_MAX_SEGMENT (1ull << 31)

/** Outcome of transient_ring_plan_growth. */
typedef enum transient_ring_growth
{
	TRANSIENT_RING_GROWTH_NONE = 0,  /**< No growth pending (or growth disabled). */
	TRANSIENT_RING_GROWTH_OK,        /**< Grow to *new_segment_bytes (> segment_bytes). */
	TRANSIENT_RING_GROWTH_CEILING    /**< Pending but the segment is already at the ceiling: cannot grow. */
} transient_ring_growth;

/** State of a ring. Fields are read by the engine and tests; only the functions below modify them. */
typedef struct transient_ring
{
	uint64_t segment_bytes;      /**< Bytes per segment (0 = no ring: every request refused). */
	uint32_t segment_count;      /**< Segments (frames in flight), >= 1. */
	uint32_t segment;            /**< Segment of the current frame (< segment_count). */
	uint64_t alignment;          /**< Offset alignment (power of two, >= 1). */
	uint64_t used;               /**< Bytes allocated in the current segment (end of the last allocation). */
	uint64_t frame_refused;      /**< Bytes of the requests refused in the current frame. */
	uint64_t frame_wanted_extra; /**< Sum of the refused requests of the current frame, each rounded up to the alignment. */
	uint64_t high_water;         /**< Largest `used` reached by a frame since init (or the last growth). */
	uint64_t wanted;             /**< Largest (used + refused bytes, each refused request aligned) of a frame since the last growth. */
	uint64_t initial_segment_bytes; /**< Rounded size given to transient_ring_init (growth target of a ring without storage). */
	uint64_t max_segment_bytes;  /**< Growth ceiling per segment (rounded, <= TRANSIENT_RING_MAX_SEGMENT). */
	uint32_t retry_frames;       /**< Frames between two failed growth attempts (0 = retry every frame). */
	uint64_t next_attempt_frame; /**< First frame index allowed to attempt a growth. */
	uint64_t grow_count;         /**< Growths done since init. */
	uint8_t growth_enabled;      /**< ABYSSAL_TRANSIENT_GROWTH_AUTO. */
	uint8_t pending_growth;      /**< A refusal happened and no growth succeeded since. */
	uint8_t retry_now;           /**< transient_ring_request_retry was called: ignore the timer once. */
} transient_ring;

/**
 * @brief   Round a requested segment size: up to a multiple of
 *          TRANSIENT_RING_GRANULE, at least TRANSIENT_RING_GRANULE, at most
 *          TRANSIENT_RING_MAX_SEGMENT (overflow-safe for UINT64_MAX).
 */
uint64_t transient_ring_round_segment(uint64_t bytes);

/**
 * @brief   Initialise a ring. segment_bytes is rounded (transient_ring_round_segment),
 *          max_segment_bytes too (0 = TRANSIENT_RING_MAX_SEGMENT); when the
 *          rounded initial size is above the ceiling, the ceiling becomes the
 *          initial size. segment_count 0 is taken as 1. alignment 1, segment 0,
 *          nothing used, no growth pending, next_attempt_frame 0.
 */
void transient_ring_init(transient_ring* ring, uint64_t segment_bytes, uint32_t segment_count, uint64_t max_segment_bytes,
                         uint32_t retry_frames, int growth_enabled);

/** Set the offset alignment (a power of two; 0 or a non power of two is taken
 *  as the next power of two >= it, 0 -> 1). */
void transient_ring_set_alignment(transient_ring* ring, uint64_t alignment);

/** A ring without storage (segment_bytes = 0): every request refused, no growth pending until a frame refuses one. */
void transient_ring_clear_storage(transient_ring* ring);

/** Bytes of the whole buffer: segment_bytes x segment_count. */
uint64_t transient_ring_total_bytes(const transient_ring* ring);

/** New frame on segment `segment` (taken modulo segment_count): used,
 *  frame_refused and frame_wanted_extra back to 0. */
void transient_ring_begin_frame(transient_ring* ring, uint32_t segment);

/**
 * @brief   Allocate size bytes (> 0) in the current segment: offset = start of
 *          the segment + `used` rounded up to the alignment. Accepted when it
 *          ends within the segment: *offset receives the offset in the WHOLE
 *          buffer, used = offset end - segment start, high_water updated.
 *          Size 0 is refused without any effect. Refused otherwise (no storage,
 *          or not enough room): nothing is allocated (used unchanged),
 *          frame_refused += size, frame_wanted_extra += size rounded up to the
 *          alignment, wanted = max(wanted, aligned used + frame_wanted_extra),
 *          pending_growth = growth_enabled. Overflow-safe for any size
 *          (saturating sums).
 *
 * @par Français
 *          Alloue dans le segment courant, ou refuse la demande entière.
 *
 * @return  1 when accepted, 0 when refused (*offset unchanged).
 */
int transient_ring_alloc(transient_ring* ring, uint64_t size, uint64_t* offset);

/**
 * @brief   Size of the next growth: when pending_growth (and growth enabled),
 *          TRANSIENT_RING_GROWTH_CEILING when segment_bytes is already the
 *          ceiling, otherwise TRANSIENT_RING_GROWTH_OK with target =
 *          max(2 x segment_bytes, smallest power of two >= wanted), rounded,
 *          capped at max_segment_bytes (so always above segment_bytes; it may
 *          stay below `wanted` when the ceiling cuts it: later requests are
 *          still refused). For a ring without storage (segment_bytes 0) the
 *          base is the initial size given to transient_ring_init instead of
 *          2 x segment_bytes.
 *
 * @return  The outcome; *new_segment_bytes written only for TRANSIENT_RING_GROWTH_OK.
 */
transient_ring_growth transient_ring_plan_growth(const transient_ring* ring, uint64_t* new_segment_bytes);

/** 1 when a growth attempt is due at frame frame_index: pending_growth and
 *  (retry_now or frame_index >= next_attempt_frame). */
int transient_ring_should_attempt(const transient_ring* ring, uint64_t frame_index);

/** The attempt of frame frame_index failed (budget, driver, ceiling): the ring
 *  is unchanged, pending_growth stays, next_attempt_frame = frame_index +
 *  retry_frames (saturating), retry_now cleared. */
void transient_ring_growth_failed(transient_ring* ring, uint64_t frame_index);

/** The engine replaced the buffer by one of new_segment_bytes per segment:
 *  segment_bytes = new_segment_bytes, pending_growth / retry_now / wanted /
 *  high_water cleared, next_attempt_frame 0, grow_count + 1. used and the
 *  current segment are kept (the engine grows only between frames, after
 *  transient_ring_begin_frame: used is 0 then). */
void transient_ring_grown(transient_ring* ring, uint64_t new_segment_bytes);

/** A budget changed: the next transient_ring_should_attempt ignores the timer once. */
void transient_ring_request_retry(transient_ring* ring);

#ifdef __cplusplus
}
#endif

#endif /* _INC_TRANSIENT_RING_H_ */
