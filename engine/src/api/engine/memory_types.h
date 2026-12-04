#ifndef ABYSSAL_ENGINE_API_MEMORY_TYPES_H
#define ABYSSAL_ENGINE_API_MEMORY_TYPES_H

#include "core.h"

#if defined(__cplusplus) && !defined(_INC_ABYSSAL_ENGINE_H_)
extern "C"
{
#endif
/* ------------------------------------------------------------------ */
/* Host allocator                                                      */
/* ------------------------------------------------------------------ */

/**
 * Allocator through which the engine obtains EVERY host byte it owns: its
 * central state (one allocation made by abyssal_engine_create, freed by
 * abyssal_engine_destroy), the copies of the descriptions, the pools of
 * run-time objects (grown by blocks, never moved: there is no reallocate).
 * Called only from engine functions, on the engine thread, on the creation
 * path (never during a steady-state frame).
 *
 * allocate and release both NULL (abyssal_engine_config_init) = the engine
 * default (C library, aligned). Otherwise both must be set
 * (INVALID_PARAMETER_EXCEPTION). allocate returns size bytes aligned on
 * alignment (a power of two), or NULL on failure (the engine call then fails
 * with MEMORY_ALLOCATION_EXCEPTION and keeps nothing). release receives the
 * pointer with the size and alignment given to allocate, so an arena or a
 * counter needs no per-allocation header; it is never called with NULL.
 * Every allocation is released when abyssal_engine_destroy returns.
 */
typedef struct abyssal_engine_allocator
{
	void* user;  /**< Passed back to both callbacks. */
	void* (*allocate)(void* user, size_t size, size_t alignment);
	void (*release)(void* user, void* pointer, size_t size, size_t alignment);
} abyssal_engine_allocator;

/* ------------------------------------------------------------------ */
/* Memory policy, budgets, statistics (API v12)                        */
/* ------------------------------------------------------------------ */

/**
 * Use of the memory the engine counts. Each byte is counted in exactly one
 * category (no double counting). Sizes are LOGICAL: what a resource needs
 * (host: the size asked to the allocator; GPU / STAGING: the size the driver
 * requires for the resource, padding included, x frames in flight for a
 * DYNAMIC buffer), known BEFORE the allocation, so a budget is checked
 * before anything is allocated. The physical device memory the engine GPU
 * allocator took from the driver (blocks) is reported apart
 * (abyssal_engine_memory_stats.physical) and never compared with a budget.
 */
typedef enum abyssal_engine_memory_category
{
	ABYSSAL_MEMORY_HOST = 0,  /**< Engine CPU memory: central state, description copies, pools, GPU allocator metadata. */
	ABYSSAL_MEMORY_GPU,       /**< Device memory of persistent resources (buffers, textures) + the swapchain images (estimated). */
	ABYSSAL_MEMORY_STAGING,   /**< Transient: upload staging, CPU copies waiting for the device, the transient uniform ring. */
	ABYSSAL_MEMORY_AUDIO,     /**< Audio: decoded PCM of AUDIO assets and the mixer of abyssal_engine_audio_open (Mission 0009). */
	ABYSSAL_MEMORY_CATEGORY_COUNT
} abyssal_engine_memory_category;

/** A budget without ceiling (0 means the same). */
#define ABYSSAL_MEMORY_UNLIMITED UINT64_MAX

/** Bit of the total in over_budget_mask (bit k = category k). */
#define ABYSSAL_MEMORY_TOTAL_BIT (1u << ABYSSAL_MEMORY_CATEGORY_COUNT)

/** Memory policy of an instance (config.memory.policy). */
typedef enum abyssal_engine_memory_policy
{
	ABYSSAL_MEMORY_POLICY_FREE = 0,  /**< Default: everything is counted, nothing is refused by the engine; a
	                                      failure can only come from the host allocator or the driver. */
	ABYSSAL_MEMORY_POLICY_CONTROLLED /**< Budgets enforced: a request that would exceed one is refused before
	                                      anything is allocated (MEMORY_BUDGET_EXCEEDED_EXCEPTION). */
} abyssal_engine_memory_policy;

/**
 * Memory policy of abyssal_engine_config.memory (all zero = FREE, no budget).
 * CONTROLLED: a request is refused when
 *   current + pending + requested > budget[category]   (category with a ceiling), or
 *   sum over the categories of (current + pending) + requested > total_budget.
 * Exactly reaching a ceiling is accepted, one byte more is refused. A budget
 * of 0 or ABYSSAL_MEMORY_UNLIMITED is "no ceiling" (the category is still
 * counted, and still limited by total_budget). total_budget sums the LOGICAL
 * sizes of every category: on unified memory (integrated / mobile GPU) it is
 * the way to cap the shared RAM. Budgets can be changed at run time
 * (abyssal_engine_set_memory_budget / _set_memory_total_budget). In FREE the
 * values are stored and reported but never enforced.
 */
typedef struct abyssal_engine_memory_config
{
	abyssal_engine_memory_policy policy;
	uint64_t budget[ABYSSAL_MEMORY_CATEGORY_COUNT]; /**< Bytes per category; 0 or UNLIMITED = no ceiling. */
	uint64_t total_budget;                          /**< Bytes of all categories; 0 or UNLIMITED = no ceiling. */
} abyssal_engine_memory_config;

/**
 * Infrastructure allocations (CLOSED list, DESIGN-0003 A.1): what the engine
 * needs to exist and present an image, sized only by the device and the
 * surface. They are NEVER refused by the budgets but always counted
 * (infra_current); when one makes a category or the total exceed its budget
 * the overrun is reported: over_budget_mask of the frame stats, the
 * overrun_episodes counters, one WARNING log line when the episode starts and
 * one INFO line when it ends (never one per frame). Every other allocation,
 * the application's render targets included, is refusable.
 */
typedef enum abyssal_engine_memory_infra
{
	ABYSSAL_MEMORY_INFRA_NONE = 0,       /**< Not infrastructure (or: the episode was started by a lowered budget). */
	ABYSSAL_MEMORY_INFRA_CORE_STATE,     /**< Central state of abyssal_engine_create (HOST). */
	ABYSSAL_MEMORY_INFRA_FRAME_CONTEXT,  /**< Command pool, per frame slot command buffer / fence / semaphore (0 bytes:
	                                          Vulkan objects without engine memory). */
	ABYSSAL_MEMORY_INFRA_SWAPCHAIN,      /**< Swapchain images: GPU, ESTIMATED width x height x texel size x images
	                                          (owned by the presentation engine, invisible otherwise). */
	ABYSSAL_MEMORY_INFRA_SWAPCHAIN_PASS  /**< Render pass and framebuffers of the default pass (0 bytes). */
} abyssal_engine_memory_infra;

/** Why the last memory request failed (abyssal_engine_memory_failure.reason). */
typedef enum abyssal_engine_memory_failure_reason
{
	ABYSSAL_MEMORY_FAILURE_NONE = 0,        /**< No failure since create. */
	ABYSSAL_MEMORY_FAILURE_BUDGET,          /**< Refused by the budget of `category` (MEMORY_BUDGET_EXCEEDED_EXCEPTION). */
	ABYSSAL_MEMORY_FAILURE_TOTAL_BUDGET,    /**< Refused by total_budget (MEMORY_BUDGET_EXCEEDED_EXCEPTION). */
	ABYSSAL_MEMORY_FAILURE_HOST_ALLOCATOR,  /**< config.allocator returned NULL (MEMORY_ALLOCATION_EXCEPTION). */
	ABYSSAL_MEMORY_FAILURE_GPU_DRIVER       /**< Driver out of memory or allocation count limit (GPU_OUT_OF_MEMORY_EXCEPTION). */
} abyssal_engine_memory_failure_reason;

/** Detail of the last refused or failed memory request (abyssal_engine_last_memory_failure). */
typedef struct abyssal_engine_memory_failure
{
	abyssal_engine_memory_failure_reason reason;
	abyssal_engine_memory_category category; /**< Category of the request. */
	uint64_t requested;          /**< Logical bytes requested. */
	uint64_t used;               /**< BUDGET: current + pending of the category; TOTAL_BUDGET: of all categories;
	                                  allocator / driver failures: current of the category. */
	uint64_t budget;             /**< The ceiling that refused (0 for allocator / driver failures). */
	uint8_t infra_over_budget;   /**< That ceiling is exceeded by infrastructure allocations alone: nothing of
	                                  that category (or nothing at all for the total) can be created until the
	                                  budget is raised. */
	uint64_t sequence;           /**< Failures recorded since create, this one included: changes on every new one. */
} abyssal_engine_memory_failure;

/** Counters of one category (bytes, except the counts). */
typedef struct abyssal_engine_memory_category_stats
{
	uint64_t current;           /**< Logical bytes held now (pending_release and infra_current included). */
	uint64_t peak;              /**< Highest current (since create or abyssal_engine_reset_memory_peaks). */
	uint64_t budget;            /**< Current ceiling (0 or UNLIMITED = none; enforced only by CONTROLLED). */
	uint64_t pending_release;   /**< Destroyed resources waiting for the GPU (deferred destruction), in current. */
	uint64_t infra_current;     /**< Held by infrastructure allocations, in current. */
	uint64_t infra_peak;        /**< Highest infra_current. */
	uint64_t allocations;       /**< Successful allocations since create. */
	uint64_t refusals;          /**< Requests refused by the policy (returned MEMORY_BUDGET_EXCEEDED_EXCEPTION). */
	uint64_t failures;          /**< Allocations the host allocator or the driver failed. */
	uint64_t overrun_episodes;  /**< Times current went above the budget (forced allocation or lowered budget). */
} abyssal_engine_memory_category_stats;

/** Physical device memory of one category (GPU allocator blocks: diagnostics, never budgeted). */
typedef struct abyssal_engine_memory_physical_stats
{
	uint64_t committed;         /**< Bytes of the live device allocations (blocks + dedicated). */
	uint64_t committed_peak;
	uint64_t used;              /**< Bytes of them sub-allocated to live resources (committed - used = slack). */
	uint64_t used_peak;
	uint32_t block_count;       /**< Live sub-allocated blocks. */
	uint32_t dedicated_count;   /**< Live dedicated allocations. */
} abyssal_engine_memory_physical_stats;

/** Run-time object kinds counted in abyssal_engine_memory_stats.live (diagnostics, never a quota). */
typedef enum abyssal_engine_resource_kind
{
	ABYSSAL_RESOURCE_GRAPHICS_PIPELINE = 0,
	ABYSSAL_RESOURCE_BUFFER,
	ABYSSAL_RESOURCE_TEXTURE,       /**< API v13. */
	ABYSSAL_RESOURCE_SAMPLER,       /**< API v13. */
	ABYSSAL_RESOURCE_BINDING_SET,   /**< API v13. */
	ABYSSAL_RESOURCE_KIND_COUNT
} abyssal_engine_resource_kind;

/** Memory statistics of an instance (abyssal_engine_get_memory_stats). */
typedef struct abyssal_engine_memory_stats
{
	abyssal_engine_memory_policy policy;
	abyssal_engine_memory_category_stats category[ABYSSAL_MEMORY_CATEGORY_COUNT];
	uint64_t total_current;           /**< Sum of category[].current. */
	uint64_t total_peak;              /**< Highest total_current. */
	uint64_t total_budget;            /**< 0 or UNLIMITED = none. */
	uint64_t total_refusals;          /**< Refusals caused by total_budget (also counted in their category). */
	uint64_t total_overrun_episodes;  /**< Times total_current went above total_budget. */
	uint32_t over_budget_mask;        /**< Now: bit k = category k above its budget, ABYSSAL_MEMORY_TOTAL_BIT = the total. */
	abyssal_engine_memory_infra last_overrun_infra; /**< Infrastructure allocation that started the last episode
	                                                     (NONE: a lowered budget, or no episode yet). */
	abyssal_engine_memory_physical_stats physical[ABYSSAL_MEMORY_CATEGORY_COUNT]; /**< GPU and STAGING; others 0. */
	uint32_t device_memory_allocations;      /**< Live driver allocations (0 without device). */
	uint32_t device_memory_allocation_limit; /**< maxMemoryAllocationCount (0 without device). */
	uint8_t unified_memory;           /**< Integrated GPU: device-local memory is the system RAM (total_budget matters). */
	uint32_t live[ABYSSAL_RESOURCE_KIND_COUNT]; /**< Live objects per kind (destroyed ones excluded). */
	uint32_t set_layouts;              /**< Distinct set layouts in the cache (shared by content, API v13). */
	uint32_t descriptor_pools;         /**< Descriptor pools alive (extensible, API v13). */
	uint32_t descriptor_sets;          /**< Descriptor sets allocated (binding sets + sets waiting for the GPU). */
	uint64_t transient_segment_bytes;  /**< Bytes of one transient ring segment (0 without ring). */
	uint32_t transient_segments;       /**< Segments of the ring (one per frame in flight; 0 without ring). */
	uint64_t transient_grow_count;     /**< Ring growths since create (abyssal_engine_reserve_transient included). */
	uint64_t transient_high_water;     /**< Highest ring bytes one frame used since create (alignment included; the frame in
	                                        progress counts): size config.transient_ring_bytes or reserve_transient with it
	                                        so the ring never grows during play (DESIGN-0003 A.3). */
	uint64_t over_release_count;       /**< API v16: logical releases that subtracted more than their category held (the
	                                        counter saturates at 0). Always 0 in a correct engine: report any other value. */
	uint64_t over_release_bytes;       /**< API v16: sum of the excess bytes of those releases. */
	uint64_t retire_underflow_count;   /**< API v16: releases of destroyed resources that subtracted more than the
	                                        pending_release bytes (saturated at 0). Always 0 in a correct engine. */
	uint64_t retire_underflow_bytes;   /**< API v16: sum of their excess bytes. */
	/* API v16 tail (Mission 0011), size-negotiated: the 648-byte first v16 layout stays a published snapshot.
	   Breakdown of the Steam Audio arena overflow ("spill") of this engine, ALREADY included in
	   category[AUDIO].current / allocations / failures and in total_current (never a second charge). */
	uint64_t spatial_overflow_current_bytes; /**< Spill bytes live now (header, padding and minimum byte included). */
	uint64_t spatial_overflow_peak_bytes;    /**< Highest sampled since create or abyssal_engine_reset_memory_peaks. */
	uint64_t spatial_overflow_total_bytes;   /**< Cumulative spill bytes, every audio open of this engine. */
	uint64_t spatial_overflow_allocations;   /**< Spill allocations (cumulative). */
	uint64_t spatial_overflow_frees;         /**< Spill frees (cumulative). */
} abyssal_engine_memory_stats;

/**
 * Reclaimer: called by the engine, on the engine thread, from inside a
 * creation call that the CONTROLLED policy is about to refuse, BEFORE the
 * refusal is final (DESIGN-0003 Q10). need describes the refused request. It
 * may release memory: destroy resources (abyssal_engine_destroy_*), lower its
 * caches, or raise budgets. It must not destroy the engine; a creation it
 * makes is never itself rescued by reclaimers (no recursion).
 */
typedef void (*abyssal_engine_memory_reclaimer)(void* user, abyssal_engine* engine,
                                                const abyssal_engine_memory_failure* need);

#if defined(__cplusplus) && !defined(_INC_ABYSSAL_ENGINE_H_)
}
#endif

#endif /* ABYSSAL_ENGINE_API_MEMORY_TYPES_H */
