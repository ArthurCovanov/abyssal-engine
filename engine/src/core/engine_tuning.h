/**
 * @file    engine_tuning.h
 * @brief   INTERNAL: the single place of the initial values of the engine
 *          tunable parameters.
 *
 * @details Design DESIGN-0003 A.5: numeric parameters (pool block size,
 *          later ring sizes, GPU block sizes, retire budget...) are INITIAL
 *          values to measure and adjust, never architecture constraints. They
 *          are defined once, in engine_tuning_defaults; modules receive the
 *          values from the instance's engine_tuning and tests may override
 *          any field. A field is added by the step that uses it.
 *
 * @par Français
 *          Seul endroit des valeurs initiales des paramètres réglables du
 *          moteur (valeurs de départ à mesurer, jamais structurantes).
 *
 * @note    Abyssal Engine
 */

#ifndef _INC_ENGINE_TUNING_H_
#define _INC_ENGINE_TUNING_H_

#include <stdint.h>

/** Tunable parameters of an engine instance. / Paramètres réglables. */
typedef struct engine_tuning
{
	uint32_t pool_chunk_slots;  /**< Slots per block a resource pool grows by (start: 64). */
	uint32_t retire_per_frame;  /**< Deferred destructions released per frame_begin at most (start: 64);
	                                 the rest stays queued for the next frames, never dropped. 0 = none on
	                                 the frame path (only after a device wait or at destroy). */

	/* GPU memory allocator (rendering/gpu_memory/gpu_alloc.h, DESIGN-0003 A.5, step S4).
	   Starting points to measure, never assumed by the allocator logic: blocks of any
	   size coexist in a pool, and every value below may be changed by a test. */
	uint64_t gpu_block_target_large_heap;   /**< Target block size on a heap of at least
	                                             gpu_block_large_heap_min bytes (start: 256 MiB). */
	uint64_t gpu_block_large_heap_min;      /**< Heap size from which the large-heap target applies (start: 1 GiB). */
	uint32_t gpu_block_target_heap_divisor; /**< Smaller heap: target = heap size / this (start: 8). */
	uint32_t gpu_block_first_divisor;       /**< First block of a pool = target / this, then doubling up to
	                                             the target (start: 8). */
	uint32_t gpu_dedicated_threshold_div;   /**< A request above target / this gets its own allocation
	                                             (start: 2). */
	uint64_t gpu_bar_min_heap_bytes;        /**< DYNAMIC memory prefers a device-local host-visible type
	                                             (ReBAR / BAR) only on a heap of at least this size
	                                             (start: 256 MiB). */
	uint32_t gpu_bar_max_usage_percent;     /**< ... and only while that heap's committed bytes stay at or
	                                             below this percentage of the heap (start: 80). */
	uint32_t gpu_alloc_count_soft_percent;  /**< From this percentage of maxMemoryAllocationCount, preferred
	                                             dedicated allocations are sub-allocated (start: 90). */
	uint32_t gpu_empty_blocks_kept;         /**< Empty blocks a pool keeps (hysteresis, start: 1). */
	uint32_t gpu_block_ranges_initial;      /**< Initial range-node capacity of a block (start: 16);
	                                             grows by doubling. */

	/* Controlled memory mode (DESIGN-0003 step S5) */
	uint32_t reclaimers_initial;            /**< First capacity of the reclaimer array (start: 4); grows by
	                                             doubling, on the creation path only. */

	/* Textures, binding sets, transient uniform ring (DESIGN-0003 step S6, A.3) */
	uint64_t transient_ring_segment_bytes;  /**< Bytes per ring segment when config.transient_ring_bytes is 0
	                                             (start: 1 MiB; a starting value, never structural). */
	uint32_t transient_growth_retry_frames; /**< Frames between two failed ring growth attempts (start: 60). */
	uint32_t descriptor_pool_sets;          /**< Sets of a new descriptor pool (start: 64). */
	uint32_t descriptor_pool_descriptors_per_set; /**< Descriptors per type and per set of a new pool (start: 4):
	                                             a pool holds sets x this of every type, or what a larger set needs. */
	/* Asset layer (DESIGN-0003 step S8) */
	uint64_t asset_cache_max_bytes;         /**< Cache limit of assets without reference when config.assets.cache_max_bytes
	                                             is 0 (start: 64 MiB; a starting value, never structural). */
	uint32_t descriptor_pools_empty_kept;   /**< Empty descriptor pools kept for reuse (start: 1); the others are
	                                             destroyed when their last set is retired. */
} engine_tuning;

/** Fill tuning with the initial values. / Valeurs initiales. */
void engine_tuning_defaults(engine_tuning* tuning);

#endif /* _INC_ENGINE_TUNING_H_ */
