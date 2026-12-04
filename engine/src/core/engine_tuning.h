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
	/* Frame-path error policy (Mission 0005, docs/design/frame-error-policy.md): no infinite wait */
	uint64_t frame_wait_timeout_ns;         /**< Bound of every fence wait of the frame path and of every device idle
	                                             (start: 2 s): a slot or image fence not signalled in time skips the
	                                             frame (failure counted); an acquired image that cannot be released
	                                             within it makes the renderer LOST. */
	uint64_t acquire_timeout_ns;            /**< Bound of vkAcquireNextImageKHR (start: 2 s): no image in time skips the
	                                             frame (not a frame failure: an occluded window is not a GPU failure). */
	uint32_t renderer_lost_acquire_timeouts; /**< Consecutive acquires without an image that make the renderer LOST
	                                             (start: 15, i.e. 30 s with the default bound; minimum 1). */
	/* Audio mixer (Mission 0009): used when abyssal_engine_audio_desc leaves the field 0 */
	uint32_t audio_sample_rate;             /**< Output rate of abyssal_engine_audio_open, Hz (start: 48000, the usual
	                                             device rate). */
	uint32_t audio_max_voices;              /**< Voices live at once (start: 32). */
	uint32_t audio_max_simulated_sources;   /**< Default max simulated sources (start: 16). */
	uint32_t audio_simulation_rate_hz;      /**< Default simulation rate Hz (start: 20). */
	uint32_t audio_reflection_rays;         /**< Default reflection rays (start: 4096). */
	uint32_t audio_reflection_bounces;      /**< Default reflection bounces (start: 2). */
	/* Steam Audio arena (Mission 0011 stage 2), usable bytes per binaural pool size. Measured bump peaks, default
	   HRTF, 44.1 / 48 kHz, 512-frame blocks (engine/tst/probes/steam_audio_sdk.md): 16 effects 16,471,760 B
	   (Windows) / 16,557,392 B (A065); 32: 17,754,448 B; 64: 20,148,560 B (A065). Above these the arena spills
	   (counted, then Steam Audio is turned off for the generation): never a crash. */
	uint32_t audio_steam_arena_bytes_16;    /**< Up to 16 effects (start: 18 MiB). */
	uint32_t audio_steam_arena_bytes_32;    /**< Up to 32 effects (start: 20 MiB). */
	uint32_t audio_steam_arena_bytes_64;    /**< Up to 64 effects (start: 24 MiB). */
	uint32_t audio_steam_drain_polls;       /**< In-flight polls of a spatial close before the generation is pinned
	                                             (start: 1 << 20; the renderer is stopped by then, so 0 in flight). */
	/* LOW spatial (Mission 0011 stage 1): owner-thread distance model, metres */
	float audio_spatial_min_distance;       /**< Full volume within this radius (start: 1 m). */
	float audio_spatial_max_distance;       /**< Silence at and beyond (start: 50 m, must be > min). */
	uint32_t renderer_lost_failures;        /**< Consecutive frame failures (record, submit, present, fence timeout)
	                                             that make the renderer LOST (start: 3, minimum 1); DEVICE_LOST does
	                                             it at once. */
} engine_tuning;

/** Fill tuning with the initial values. / Valeurs initiales. */
void engine_tuning_defaults(engine_tuning* tuning);

#endif /* _INC_ENGINE_TUNING_H_ */
