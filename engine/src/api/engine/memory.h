#ifndef ABYSSAL_ENGINE_API_MEMORY_H
#define ABYSSAL_ENGINE_API_MEMORY_H

#include "memory_types.h"

#if defined(__cplusplus) && !defined(_INC_ABYSSAL_ENGINE_H_)
extern "C"
{
#endif
/**
 * [engine thread, IDLE] Make every segment of the transient uniform ring at
 * least bytes_per_segment bytes now (creation path: allocates, counted in
 * STAGING, refusable), so that no growth happens later in the frames (e.g.
 * when a level is loaded). Smaller or equal to the current size: no effect.
 * Before the device exists the reservation is counted and applied with the
 * device. Errors: NULL_POINTER_EXCEPTION, ENGINE_STATE_EXCEPTION (not IDLE),
 * ENGINE_THREAD_EXCEPTION, TRANSIENT_RING_EXHAUSTED_EXCEPTION (above
 * config.transient_ring_max_bytes), MEMORY_BUDGET_EXCEEDED_EXCEPTION,
 * MEMORY_ALLOCATION_EXCEPTION, GPU_OUT_OF_MEMORY_EXCEPTION (the previous ring
 * is kept).
 */
abyssal_engine_status abyssal_engine_reserve_transient(abyssal_engine* engine, uint64_t bytes_per_segment);

/* ------------------------------------------------------------------ */
/* Memory policy: statistics, budgets, refusals, reclaimers (API v12)  */
/* ------------------------------------------------------------------ */

/*
 * Refusal sequence of a creation call in the CONTROLLED policy
 * (create_graphics_pipeline, create_buffer, update_buffer of a STATIC buffer;
 * add_memory_reclaimer is refused at step 1 without the next steps):
 *   1. the request is refused before anything is allocated; the call rolls
 *      back whatever it had done (nothing kept);
 *   2. the reclaimers run once each, in registration order, with the detail;
 *   3. destroyed resources still waiting for the GPU are released: the engine
 *      waits for the device when any is queued (creation path only, never
 *      inside an acquired frame);
 *   4. the call is retried once; a second refusal is final:
 *      MEMORY_BUDGET_EXCEEDED_EXCEPTION, refusals + 1, detail kept for
 *      abyssal_engine_last_memory_failure, one WARNING log line.
 * Statistics after a final refusal equal the ones before the call except the
 * refusal counters, the failure detail and what the reclaimers released.
 * FREE never refuses (and never calls the reclaimers).
 */

/**
 * [engine thread, any state] Fill stats with the memory statistics of the
 * instance: logical bytes per category (current, peak, budget,
 * pending_release, infrastructure part, counters), totals, the over-budget
 * state and the physical device memory apart. Never allocates (usable on the
 * frame path). stats_size is the caller's sizeof(*stats) (size negotiation,
 * API v16, docs/engine-contract.md §8.20): a size >= sizeof(the engine's
 * struct) receives the engine's struct (a newer, bigger struct keeps its tail
 * untouched); a published snapshot size receives exactly that prefix (none
 * below v16); any other size (0, 1..3, inside or between fields, a pre-v16
 * layout) writes nothing. Checks in this order, all before any write: engine,
 * stats NULL, size. Errors: NULL_POINTER_EXCEPTION, ENGINE_STATE_EXCEPTION
 * (destroyed engine), ENGINE_THREAD_EXCEPTION, INVALID_PARAMETER_EXCEPTION
 * (stats_size refused).
 */
abyssal_engine_status abyssal_engine_get_memory_stats(const abyssal_engine* engine, abyssal_engine_memory_stats* stats,
                                                      uint32_t stats_size);

/** [engine thread, any state] Every logical peak (categories, infrastructure,
 *  total) back to its current value. Errors as abyssal_engine_get_memory_stats. */
abyssal_engine_status abyssal_engine_reset_memory_peaks(abyssal_engine* engine);

/**
 * [engine thread, any state] Change the budget of a category at run time
 * (bytes; 0 or ABYSSAL_MEMORY_UNLIMITED = no ceiling). Lowering it below the
 * current use frees NOTHING by itself: existing resources stay, later
 * requests of that category are refused, the over-budget episode is reported
 * (overrun_episodes, over_budget_mask, WARNING) and the reclaimers are called
 * once with a detail whose requested is 0. Raising it accepts later requests
 * again. In FREE the value is stored and reported only.
 * Errors: NULL_POINTER_EXCEPTION, ENGINE_STATE_EXCEPTION, ENGINE_THREAD_EXCEPTION,
 * INVALID_PARAMETER_EXCEPTION (category >= ABYSSAL_MEMORY_CATEGORY_COUNT).
 */
abyssal_engine_status abyssal_engine_set_memory_budget(abyssal_engine* engine, abyssal_engine_memory_category category,
                                                       uint64_t bytes);

/** [engine thread, any state] Same as abyssal_engine_set_memory_budget for
 *  config.memory.total_budget (the sum of the logical bytes of all categories). */
abyssal_engine_status abyssal_engine_set_memory_total_budget(abyssal_engine* engine, uint64_t bytes);

/**
 * [engine thread, any state] Detail of the last refused (budget) or failed
 * (host allocator, driver) memory request of the instance: which category,
 * how many logical bytes were requested, how many were used, which ceiling
 * refused. reason ABYSSAL_MEMORY_FAILURE_NONE when there was none. sequence
 * changes on every new failure. failure_size is the caller's sizeof(*failure),
 * negotiated like stats_size of abyssal_engine_get_memory_stats. Errors as
 * abyssal_engine_get_memory_stats.
 */
abyssal_engine_status abyssal_engine_last_memory_failure(const abyssal_engine* engine,
                                                         abyssal_engine_memory_failure* failure, uint32_t failure_size);

/**
 * [engine thread, outside a pass] Register a reclaimer (see the refusal
 * sequence above). The same (reclaimer, user) pair twice is
 * INVALID_PARAMETER_EXCEPTION. Its record is HOST memory (counted, refusable).
 * Errors: NULL_POINTER_EXCEPTION (engine or reclaimer), ENGINE_STATE_EXCEPTION,
 * ENGINE_THREAD_EXCEPTION, INVALID_PARAMETER_EXCEPTION,
 * MEMORY_BUDGET_EXCEEDED_EXCEPTION, MEMORY_ALLOCATION_EXCEPTION.
 */
abyssal_engine_status abyssal_engine_add_memory_reclaimer(abyssal_engine* engine, abyssal_engine_memory_reclaimer reclaimer,
                                                          void* user);

/**
 * [engine thread, any state, a reclaimer included] Unregister the pair
 * (reclaimer, user); it is never called again. Never allocates.
 * Errors: NULL_POINTER_EXCEPTION, ENGINE_STATE_EXCEPTION, ENGINE_THREAD_EXCEPTION,
 * INVALID_PARAMETER_EXCEPTION (pair not registered).
 */
abyssal_engine_status abyssal_engine_remove_memory_reclaimer(abyssal_engine* engine,
                                                             abyssal_engine_memory_reclaimer reclaimer, void* user);

#if defined(__cplusplus) && !defined(_INC_ABYSSAL_ENGINE_H_)
}
#endif

#endif /* ABYSSAL_ENGINE_API_MEMORY_H */
