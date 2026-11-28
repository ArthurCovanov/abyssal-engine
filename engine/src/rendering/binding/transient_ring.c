/**
 * @file    transient_ring.c
 * @brief   Arithmetic of the transient uniform ring (see transient_ring.h).
 *
 * @details Pure integer logic: every size is a parameter, every sum is
 *          overflow-checked, nothing is allocated.
 *
 * @par Français
 *          Arithmétique de l'anneau transitoire : logique entière pure,
 *          sommes contrôlées contre le débordement, aucune allocation.
 *
 * @note    Abyssal Engine
 */

#include <stddef.h>
#include <string.h>

#include "rendering/binding/transient_ring.h"

/** Smallest power of two >= value (value <= 2^62; 0 and 1 give 1). */
static uint64_t power_of_two_at_least(uint64_t value)
{
	uint64_t power = 1u;
	while(power < value)
		power <<= 1;
	return power;
}

/** value rounded up to a multiple of alignment (a power of two); UINT64_MAX when it would overflow. */
static uint64_t align_up(uint64_t value, uint64_t alignment)
{
	const uint64_t mask = alignment - 1u;
	if(value > UINT64_MAX - mask)
		return UINT64_MAX;
	return (value + mask) & ~mask;
}

/** a + b saturated at UINT64_MAX. */
static uint64_t add_saturated(uint64_t a, uint64_t b)
{
	return (a > UINT64_MAX - b) ? UINT64_MAX : a + b;
}

uint64_t transient_ring_round_segment(uint64_t bytes)
{
	if(bytes >= TRANSIENT_RING_MAX_SEGMENT)
		return TRANSIENT_RING_MAX_SEGMENT;
	if(bytes <= TRANSIENT_RING_GRANULE)
		return TRANSIENT_RING_GRANULE;
	// Below the maximum (a multiple of the granule): no overflow / sous le maximum : pas de débordement
	return align_up(bytes, TRANSIENT_RING_GRANULE);
}

void transient_ring_init(transient_ring* ring, uint64_t segment_bytes, uint32_t segment_count, uint64_t max_segment_bytes,
                         uint32_t retry_frames, int growth_enabled)
{
	memset(ring, 0, sizeof(*ring));
	ring->max_segment_bytes = (0u == max_segment_bytes) ? TRANSIENT_RING_MAX_SEGMENT : transient_ring_round_segment(max_segment_bytes);
	ring->segment_bytes = transient_ring_round_segment(segment_bytes);
	// The ceiling wins over a larger initial size / le plafond l'emporte sur une taille initiale plus grande
	if(ring->segment_bytes > ring->max_segment_bytes)
		ring->segment_bytes = ring->max_segment_bytes;
	ring->initial_segment_bytes = ring->segment_bytes;
	ring->segment_count = (0u == segment_count) ? 1u : segment_count;
	ring->alignment = 1u;
	ring->retry_frames = retry_frames;
	ring->growth_enabled = (uint8_t)(0 != growth_enabled);
}

void transient_ring_set_alignment(transient_ring* ring, uint64_t alignment)
{
	// Device alignments are small powers of two; anything else is rounded up / arrondi à la puissance de deux
	if(alignment > (1ull << 62))
		alignment = 1ull << 62;
	ring->alignment = power_of_two_at_least(alignment);
}

void transient_ring_clear_storage(transient_ring* ring)
{
	ring->segment_bytes = 0u;
	ring->used = 0u;
	ring->frame_refused = 0u;
	ring->frame_wanted_extra = 0u;
	ring->high_water = 0u;
	ring->wanted = 0u;
	ring->pending_growth = 0u;
	ring->retry_now = 0u;
}

uint64_t transient_ring_total_bytes(const transient_ring* ring)
{
	if(ring->segment_bytes > UINT64_MAX / ring->segment_count)
		return UINT64_MAX;
	return ring->segment_bytes * ring->segment_count;
}

void transient_ring_begin_frame(transient_ring* ring, uint32_t segment)
{
	ring->segment = segment % ring->segment_count;
	ring->used = 0u;
	ring->frame_refused = 0u;
	ring->frame_wanted_extra = 0u;
}

/** Remember a refused request of size bytes (wanted, refused bytes, pending growth). */
static void note_refusal(transient_ring* ring, uint64_t size)
{
	ring->frame_refused = add_saturated(ring->frame_refused, size);
	// The frame wanted what it used plus every refused request, each aligned
	// La frame voulait ce qu'elle a utilisé plus chaque demande refusée, alignée
	ring->frame_wanted_extra = add_saturated(ring->frame_wanted_extra, align_up(size, ring->alignment));
	const uint64_t wanted = add_saturated(align_up(ring->used, ring->alignment), ring->frame_wanted_extra);
	if(wanted > ring->wanted)
		ring->wanted = wanted;
	if(ring->growth_enabled)
		ring->pending_growth = 1u;
}

int transient_ring_alloc(transient_ring* ring, uint64_t size, uint64_t* offset)
{
	if(0u == size)
		return 0; // nothing asked: refused without effect / rien demandé : refusé sans effet
	const uint64_t start = align_up(ring->used, ring->alignment);
	// Whole refusal: no room for ALL size bytes (subtraction form, no overflow)
	// Refus entier : pas de place pour TOUS les octets (forme soustractive, sans débordement)
	if(0u == ring->segment_bytes || start > ring->segment_bytes || size > ring->segment_bytes - start)
	{
		note_refusal(ring, size);
		return 0;
	}
	*offset = (uint64_t)ring->segment * ring->segment_bytes + start;
	ring->used = start + size;
	if(ring->used > ring->high_water)
		ring->high_water = ring->used;
	return 1;
}

transient_ring_growth transient_ring_plan_growth(const transient_ring* ring, uint64_t* new_segment_bytes)
{
	if(!ring->pending_growth || !ring->growth_enabled)
		return TRANSIENT_RING_GROWTH_NONE;
	if(ring->segment_bytes >= ring->max_segment_bytes)
		return TRANSIENT_RING_GROWTH_CEILING;
	// Base: twice the segment, or the initial size for a ring without storage
	// Base : deux fois le segment, ou la taille initiale pour un anneau sans stockage
	uint64_t target = (0u == ring->segment_bytes) ? ring->initial_segment_bytes : ring->segment_bytes * 2u;
	const uint64_t wanted = (ring->wanted > TRANSIENT_RING_MAX_SEGMENT) ? TRANSIENT_RING_MAX_SEGMENT : ring->wanted;
	const uint64_t wanted_power = power_of_two_at_least(wanted);
	if(wanted_power > target)
		target = wanted_power;
	target = transient_ring_round_segment(target);
	if(target > ring->max_segment_bytes)
		target = ring->max_segment_bytes;
	*new_segment_bytes = target;
	return TRANSIENT_RING_GROWTH_OK;
}

int transient_ring_should_attempt(const transient_ring* ring, uint64_t frame_index)
{
	if(!ring->pending_growth)
		return 0;
	return ring->retry_now || frame_index >= ring->next_attempt_frame;
}

void transient_ring_growth_failed(transient_ring* ring, uint64_t frame_index)
{
	ring->next_attempt_frame = add_saturated(frame_index, ring->retry_frames);
	ring->retry_now = 0u;
}

void transient_ring_grown(transient_ring* ring, uint64_t new_segment_bytes)
{
	ring->segment_bytes = new_segment_bytes;
	ring->pending_growth = 0u;
	ring->retry_now = 0u;
	ring->wanted = 0u;
	ring->high_water = 0u;
	ring->next_attempt_frame = 0u;
	ring->grow_count++;
}

void transient_ring_request_retry(transient_ring* ring)
{
	ring->retry_now = 1u;
}
