/**
 * @file    engine_tuning.c
 * @brief   Initial values of the engine tunable parameters (only place).
 *
 * @par Français
 *          Valeurs initiales des paramètres réglables (seul endroit).
 *
 * @note    Abyssal Engine
 */

#include "core/engine_tuning.h"

void engine_tuning_defaults(engine_tuning* tuning)
{
	tuning->pool_chunk_slots = 64u;
	tuning->retire_per_frame = 64u;

	tuning->gpu_block_target_large_heap = 256ull * 1024ull * 1024ull;
	tuning->gpu_block_large_heap_min = 1024ull * 1024ull * 1024ull;
	tuning->gpu_block_target_heap_divisor = 8u;
	tuning->gpu_block_first_divisor = 8u;
	tuning->gpu_dedicated_threshold_div = 2u;
	tuning->gpu_bar_min_heap_bytes = 256ull * 1024ull * 1024ull;
	tuning->gpu_bar_max_usage_percent = 80u;
	tuning->gpu_alloc_count_soft_percent = 90u;
	tuning->gpu_empty_blocks_kept = 1u;
	tuning->gpu_block_ranges_initial = 16u;
	tuning->reclaimers_initial = 4u;

	tuning->transient_ring_segment_bytes = 1024ull * 1024ull;
	tuning->transient_growth_retry_frames = 60u;
	tuning->descriptor_pool_sets = 64u;
	tuning->descriptor_pool_descriptors_per_set = 4u;
	tuning->descriptor_pools_empty_kept = 1u;

	tuning->asset_cache_max_bytes = 64ull * 1024ull * 1024ull;

	tuning->frame_wait_timeout_ns = 2000000000ull;
	tuning->acquire_timeout_ns = 2000000000ull;
	tuning->renderer_lost_failures = 3u;
	tuning->audio_sample_rate = 48000u;
	tuning->audio_max_voices = 32u;
	tuning->audio_max_simulated_sources = 16u;
	tuning->audio_simulation_rate_hz = 20u;
	tuning->audio_reflection_rays = 4096u;
	tuning->audio_reflection_bounces = 2u;
	tuning->audio_steam_arena_bytes_16 = 18u << 20;
	tuning->audio_steam_arena_bytes_32 = 20u << 20;
	tuning->audio_steam_arena_bytes_64 = 24u << 20;
	tuning->audio_steam_drain_polls = 1u << 20;
	tuning->audio_spatial_min_distance = 1.0f;
	tuning->audio_spatial_max_distance = 50.0f;
	tuning->renderer_lost_acquire_timeouts = 15u;
}
