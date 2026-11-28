/**
 * @file    transient_ring.c
 * @brief   Arithmetic of the transient uniform ring (see transient_ring.h).
 *
 * @details STUB written by the lead to fix the build wiring: the
 *          implementation is delegated (DESIGN-0003 step S6).
 *
 * @par Français
 *          Arithmétique de l'anneau transitoire.
 *
 * @note    Abyssal Engine
 */

#include "rendering/binding/transient_ring.h"

#include <string.h>

uint64_t transient_ring_round_segment(uint64_t bytes) { (void)bytes; return TRANSIENT_RING_GRANULE; }
void transient_ring_init(transient_ring* ring, uint64_t segment_bytes, uint32_t segment_count, uint64_t max_segment_bytes,
                         uint32_t retry_frames, int growth_enabled)
{ (void)segment_bytes; (void)segment_count; (void)max_segment_bytes; (void)retry_frames; (void)growth_enabled; memset(ring, 0, sizeof(*ring)); }
void transient_ring_set_alignment(transient_ring* ring, uint64_t alignment) { (void)ring; (void)alignment; }
void transient_ring_clear_storage(transient_ring* ring) { (void)ring; }
uint64_t transient_ring_total_bytes(const transient_ring* ring) { (void)ring; return 0; }
void transient_ring_begin_frame(transient_ring* ring, uint32_t segment) { (void)ring; (void)segment; }
int transient_ring_alloc(transient_ring* ring, uint64_t size, uint64_t* offset) { (void)ring; (void)size; (void)offset; return 0; }
transient_ring_growth transient_ring_plan_growth(const transient_ring* ring, uint64_t* new_segment_bytes)
{ (void)ring; (void)new_segment_bytes; return TRANSIENT_RING_GROWTH_NONE; }
int transient_ring_should_attempt(const transient_ring* ring, uint64_t frame_index) { (void)ring; (void)frame_index; return 0; }
void transient_ring_growth_failed(transient_ring* ring, uint64_t frame_index) { (void)ring; (void)frame_index; }
void transient_ring_grown(transient_ring* ring, uint64_t new_segment_bytes) { (void)ring; (void)new_segment_bytes; }
void transient_ring_request_retry(transient_ring* ring) { (void)ring; }
