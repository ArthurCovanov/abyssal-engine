/**
 * @file    engine_memory_control.h
 * @brief   INTERNAL: the controlled memory mode of an engine instance
 *          (DESIGN-0003 step S5): policy from the config, refusal sequence
 *          (reclaimers, release of deferred destructions, one retry, final
 *          refusal), overrun episode reports, public statistics, budgets
 *          changed at run time, the teardown balance check.
 *
 * @details The policy itself (budgets, reservation, forced infrastructure
 *          allocations, episodes) is the pure accounting
 *          (memory/memory_accounting.h); this module is what needs the
 *          engine: callbacks, logs, the renderer and the retire queue.
 *          Refusal sequence of a public creation call (api/engine.c):
 *
 *            mark = engine_memory_mark(engine)
 *            status = \<creation>                       // rolls back on failure
 *            if(engine_memory_try_reclaim(engine, status, mark))
 *                status = \<creation>                   // retried ONCE
 *            return engine_memory_finish(engine, status, mark)
 *
 *          Reclaimers run only at that point, where no creation is in progress
 *          (the first attempt has rolled back completely), so a reclaimer may
 *          destroy any resource safely. Nothing here runs on the steady-state
 *          frame path except engine_memory_report_overruns (no allocation).
 *
 * @par Français
 *          Mode mémoire contrôlé de l'instance : politique, séquence de refus
 *          (reclaimers, libération des destructions différées, un nouvel
 *          essai, refus final), signalement des dépassements, statistiques
 *          publiques, budgets modifiables, bilan au démontage.
 *
 * @note    Abyssal Engine
 */

#ifndef _INC_ENGINE_MEMORY_CONTROL_H_
#define _INC_ENGINE_MEMORY_CONTROL_H_

#include <stdint.h>

#include "api/engine.h"
#include "memory/allocator.h"

/** One registered reclaimer (HOST array of the instance). */
typedef struct engine_reclaimer
{
	abyssal_engine_memory_reclaimer reclaimer;  /**< NULL = removed during a reclaim pass (compacted after it). */
	void* user;
} engine_reclaimer;

/** Check config->memory (policy and nothing else to validate): INVALID_PARAMETER_EXCEPTION for an unknown policy. */
abyssal_engine_status engine_memory_check_config(const abyssal_engine_memory_config* config);

/** Apply config->memory to the accounting of memory (before the central state is allocated). */
void engine_memory_apply_config(engine_memory* memory, const abyssal_engine_memory_config* config);

/** Start of a public creation call: remember the failure sequence (also used by engine_fail). */
uint64_t engine_memory_mark(abyssal_engine* engine);

/** A budget refusal happened since mark (the last recorded failure is a refusal). */
int engine_memory_refused_since(const abyssal_engine* engine, uint64_t mark);

/**
 * @brief   status failed because of a budget refusal since mark, the policy is
 *          CONTROLLED and no reclaim pass is running: run one (reclaimers,
 *          then release of the deferred destructions, waiting for the device
 *          if any is queued). The caller retries its creation once.
 *
 * @par Français
 *          Après un refus : reclaimers puis libération des destructions
 *          différées ; l'appelant réessaie une fois.
 *
 * @return  1 when a pass ran (retry), 0 otherwise.
 */
int engine_memory_try_reclaim(abyssal_engine* engine, abyssal_engine_status status, uint64_t mark);

/**
 * @brief   End of a public creation call: a failure caused by a budget refusal
 *          since mark becomes MEMORY_BUDGET_EXCEEDED_EXCEPTION (refusals + 1,
 *          last_error, one WARNING with the detail); overrun episodes are
 *          reported.
 *
 * @return  The final status.
 */
abyssal_engine_status engine_memory_finish(abyssal_engine* engine, abyssal_engine_status status, uint64_t mark);

/** Log the overrun episodes started (WARNING) / ended (INFO) since the last report. No allocation. */
void engine_memory_report_overruns(abyssal_engine* engine);

/** Public statistics. No allocation. */
void engine_memory_fill_stats(const abyssal_engine* engine, abyssal_engine_memory_stats* stats);

/** Public detail of the last failure. */
void engine_memory_fill_failure(const abyssal_engine* engine, abyssal_engine_memory_failure* failure);

/**
 * @brief   New budget of category (category == ABYSSAL_MEMORY_CATEGORY_COUNT:
 *          the total). Frees nothing; when the new ceiling is below the use
 *          (CONTROLLED) the reclaimers are called once (requested 0).
 */
void engine_memory_set_budget(abyssal_engine* engine, uint32_t category, uint64_t bytes);

/** Register / unregister a reclaimer (see api/engine.h). */
abyssal_engine_status engine_memory_add_reclaimer(abyssal_engine* engine, abyssal_engine_memory_reclaimer reclaimer, void* user);
abyssal_engine_status engine_memory_remove_reclaimer(abyssal_engine* engine, abyssal_engine_memory_reclaimer reclaimer, void* user);

/** Teardown: release the reclaimer array (HOST). */
void engine_memory_release_reclaimers(abyssal_engine* engine);

/**
 * @brief   Teardown balance (DESIGN-0003 A.4 step 7), after every resource and
 *          the renderer are gone: every category holds only the central state
 *          (HOST, infrastructure CORE_STATE), nothing pending, no pending
 *          release. One WARNING per category otherwise.
 *
 * @return  Number of categories out of balance (0 = clean).
 */
uint32_t engine_memory_check_teardown(abyssal_engine* engine);

#endif /* _INC_ENGINE_MEMORY_CONTROL_H_ */
