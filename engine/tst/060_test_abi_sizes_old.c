/**
 * @file    060_test_abi_sizes_old.c
 * @brief   Old-layout proof of the size negotiation (Mission 0008): a caller
 *          built against an older header, in its own translation unit.
 *
 * @details This file deliberately includes NO engine header. It carries
 *          hand-copied structs of earlier API versions and its own prototypes
 *          of the engine functions (on their v16 link names, the only ones
 *          the library exports), exactly what an object file compiled
 *          against an old header would contain once its author added the size
 *          argument without updating the struct:
 *            - abyssal_engine_memory_stats as published by API v15 (without
 *              the four v16 anomaly counters: 616 bytes on 64-bit);
 *            - abyssal_engine_frame_info as published by API v10-v12 (without
 *              transient_status: 72 bytes on 64-bit).
 *          The engine must refuse both sizes (INVALID_PARAMETER_EXCEPTION:
 *          no published snapshot exists below v16) and write nothing: the
 *          canary (one allocation, struct at the front, 0xA5 after it, the
 *          struct itself prefilled with 0xA5 too) must stay intact, and the
 *          refused frame_begin must not open a frame. A caller that kept the
 *          OLD two-argument prototype and the old link name does not link at
 *          all (abyssal_engine_get_memory_stats is no longer exported).
 *
 * @par Français
 *          Preuve « ancienne disposition » : structures v15 / v12 recopiées et
 *          prototypes propres, sans en-tête du moteur. Le moteur doit refuser
 *          (INVALID_PARAMETER_EXCEPTION) sans rien écrire (canari intact) et
 *          frame_begin refusé ne doit pas ouvrir de frame.
 *
 * @note    Abyssal Engine
 */

#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "060_test_abi_sizes.h"

#define OLD_CANARY 0xA5u
#define OLD_TAIL 64u

/** Opaque engine of this TU (the real definition is never seen here). */
struct abyssal_engine;

/** abyssal_engine_memory_category_stats (unchanged since v12). */
typedef struct v15_category_stats
{
	uint64_t current, peak, budget, pending_release, infra_current, infra_peak, allocations, refusals, failures,
	    overrun_episodes;
} v15_category_stats;

/** abyssal_engine_memory_physical_stats (unchanged since v12). */
typedef struct v15_physical_stats
{
	uint64_t committed, committed_peak, used, used_peak;
	uint32_t block_count, dedicated_count;
} v15_physical_stats;

/** abyssal_engine_memory_stats as published by API v13-v15 (hand copy, enums as int). */
typedef struct v15_memory_stats
{
	int policy;
	v15_category_stats category[4];
	uint64_t total_current, total_peak, total_budget, total_refusals, total_overrun_episodes;
	uint32_t over_budget_mask;
	int last_overrun_infra;
	v15_physical_stats physical[4];
	uint32_t device_memory_allocations, device_memory_allocation_limit;
	uint8_t unified_memory;
	uint32_t live[5];
	uint32_t set_layouts, descriptor_pools, descriptor_sets;
	uint64_t transient_segment_bytes;
	uint32_t transient_segments;
	uint64_t transient_grow_count, transient_high_water;
} v15_memory_stats;

/** abyssal_engine_frame_info as published by API v10-v12 (before transient_status). */
typedef struct v12_frame_info
{
	uint64_t frame_index, frame_dt_ns, step_ns, first_step_index;
	uint32_t steps, steps_dropped;
	float alpha;
	const void* inputs;
	uint32_t input_count, events_received, events_dropped;
	uint8_t surface_changed, quit_requested;
} v12_frame_info;

#if UINTPTR_MAX == UINT64_MAX
_Static_assert(sizeof(v15_memory_stats) == 616, "hand copy of the v15 layout (64-bit)");
_Static_assert(sizeof(v12_frame_info) == 72, "hand copy of the v12 layout (64-bit)");
#endif

/* Own prototypes of this "old" caller, on the exported v16 link names (status returned as int). */
int abyssal_engine_get_memory_stats_v16(const struct abyssal_engine* engine, v15_memory_stats* stats, uint32_t stats_size);
int abyssal_engine_frame_begin_v16(struct abyssal_engine* engine, uint64_t now_ns, const void* events, uint32_t event_count,
                                   v12_frame_info* info, uint32_t info_size);
int abyssal_engine_frame_end_v16(struct abyssal_engine* engine, void* stats, uint32_t stats_size);

/** 1 when the n bytes at p all equal OLD_CANARY. */
static int old_intact(const unsigned char* p, size_t n)
{
	size_t i = 0;
	for(i = 0; i < n; i++)
	{
		if(OLD_CANARY != p[i])
			return 0;
	}
	return 1;
}

int test_abi_old_layouts(void* engine, int invalid_status, int state_status)
{
	int failures = 0;
	struct abyssal_engine* e = (struct abyssal_engine*)engine;

	/* v15 memory_stats: one allocation, struct at the front, canary after it */
	const size_t stats_total = sizeof(v15_memory_stats) + OLD_TAIL;
	unsigned char* block = (unsigned char*)malloc(stats_total);
	if(NULL == block)
	{
		fprintf(stderr, "  FAIL old layout: allocation\n");
		return 1;
	}
	memset(block, (int)OLD_CANARY, stats_total);
	const int status = abyssal_engine_get_memory_stats_v16(e, (v15_memory_stats*)(void*)block, (uint32_t)sizeof(v15_memory_stats));
	if(invalid_status != status)
	{
		fprintf(stderr, "  FAIL old layout: v15 memory_stats size (%u) not refused (status %d)\n",
		        (unsigned)sizeof(v15_memory_stats), status);
		failures++;
	}
	if(!old_intact(block, stats_total))
	{
		fprintf(stderr, "  FAIL old layout: v15 memory_stats struct or canary written (legacy fill)\n");
		failures++;
	}
	free(block);

	/* v12 frame_info: refused before the frame is opened, nothing written */
	const size_t info_total = sizeof(v12_frame_info) + OLD_TAIL;
	block = (unsigned char*)malloc(info_total);
	if(NULL == block)
	{
		fprintf(stderr, "  FAIL old layout: allocation\n");
		return failures + 1;
	}
	memset(block, (int)OLD_CANARY, info_total);
	const int begin = abyssal_engine_frame_begin_v16(e, 1000u, NULL, 0u, (v12_frame_info*)(void*)block,
	                                                 (uint32_t)sizeof(v12_frame_info));
	if(invalid_status != begin)
	{
		fprintf(stderr, "  FAIL old layout: v12 frame_info size (%u) not refused (status %d)\n",
		        (unsigned)sizeof(v12_frame_info), begin);
		failures++;
	}
	if(!old_intact(block, info_total))
	{
		fprintf(stderr, "  FAIL old layout: v12 frame_info struct or canary written\n");
		failures++;
	}
	if(state_status != abyssal_engine_frame_end_v16(e, NULL, 0u))
	{
		fprintf(stderr, "  FAIL old layout: the refused frame_begin opened a frame\n");
		failures++;
	}
	free(block);
	if(0 == failures)
		printf("  ok old layouts (v15 memory_stats %u bytes, v12 frame_info %u bytes): refused, canary intact\n",
		       (unsigned)sizeof(v15_memory_stats), (unsigned)sizeof(v12_frame_info));
	return failures;
}
