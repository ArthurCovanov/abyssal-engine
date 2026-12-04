/**
 * @file    memory_accounting.h
 * @brief   INTERNAL: per-category accounting of the engine allocations and
 *          the memory policy (FREE or CONTROLLED budgets). Pure: no
 *          allocation, no OS call, no log.
 *
 * @details Every byte the engine allocates is counted in exactly one
 *          category, chosen by its use (HOST: engine CPU memory; GPU:
 *          persistent device memory; STAGING: uploads, CPU copies of buffers
 *          waiting for the device, later per-frame rings; AUDIO: audio data).
 *          Two-phase protocol used by every allocation:
 *
 *            memory_reserve(bytes)          before allocating: refused, or pending += bytes
 *            allocation succeeded  -> memory_commit(reserved, actual)
 *                                     pending -= reserved, current += actual,
 *                                     peak = max(peak, current), allocations++
 *            allocation failed     -> memory_cancel(reserved) + memory_note_failure
 *            later, when freed     -> memory_release(bytes): current -= bytes
 *                                     (saturates at 0 on over-release; see
 *                                     over_release_count / over_release_bytes)
 *
 *          Policies (DESIGN-0003 §3.5, §8, step S5), one code path:
 *          - FREE (enforce = 0): a reservation is always accepted and counted;
 *            a failure can only come from the allocator (OS / driver).
 *          - CONTROLLED (enforce = 1): memory_reserve refuses, changing
 *            nothing but the refusal detail, when
 *              current + pending + bytes > budget       (category with a ceiling)
 *              total current + pending + bytes > total  (total with a ceiling)
 *            A budget of 0 or UINT64_MAX means "no ceiling". Budgets change at
 *            run time (memory_set_budget): lowering one below the current use
 *            frees nothing, only later reservations are refused.
 *          Forced reservations (memory_reserve_forced, memory/memory_infra.h)
 *          are never refused, always counted (infra_current), and an overrun
 *          is reported as an episode (memory_take_transitions). An episode of
 *          a category starts when current > budget and ends when
 *          current <= budget again (cause: a forced allocation or a lowered
 *          budget); likewise for the total. FREE never has episodes.
 *
 * @par Français
 *          Comptabilité par catégorie (pure) et politique mémoire : libre
 *          (tout est accepté et compté) ou contrôlée (budgets par catégorie
 *          et total, refus sans effet de bord, allocations d'infrastructure
 *          forcées mais comptées, épisodes de dépassement signalés).
 *
 * @note    Abyssal Engine
 */

#ifndef _INC_MEMORY_ACCOUNTING_H_
#define _INC_MEMORY_ACCOUNTING_H_

#include <stdint.h>

#include "memory/memory_infra.h"

/** Use of an allocation: each byte is counted in exactly one category. */
typedef enum memory_category
{
	MEMORY_CATEGORY_HOST = 0,  /**< Engine CPU memory: state, copies of descriptions, pools. */
	MEMORY_CATEGORY_GPU,       /**< Device memory of persistent resources (driver size of each buffer) + swapchain estimate. */
	MEMORY_CATEGORY_STAGING,   /**< Uploads (staging buffers), CPU copies of buffers waiting for the device, later rings. */
	MEMORY_CATEGORY_AUDIO,     /**< Audio data (audio not wired yet). */
	MEMORY_CATEGORY_COUNT      /**< Number of categories, not a category. */
} memory_category;

/** Bit of the total in the memory masks (bit k = category k). */
#define MEMORY_TOTAL_BIT (1u << MEMORY_CATEGORY_COUNT)

/** Why the last request failed; values equal abyssal_engine_memory_failure_reason. */
typedef enum memory_failure_reason
{
	MEMORY_FAILURE_NONE = 0,        /**< No failure recorded yet. */
	MEMORY_FAILURE_BUDGET,          /**< Refused by the budget of the category (CONTROLLED). */
	MEMORY_FAILURE_TOTAL_BUDGET,    /**< Refused by the total budget (CONTROLLED). */
	MEMORY_FAILURE_HOST_ALLOCATOR,  /**< The host allocator returned NULL. */
	MEMORY_FAILURE_GPU_DRIVER       /**< The GPU allocation failed (driver out of memory or allocation count limit). */
} memory_failure_reason;

/** Detail of the last refused or failed request (logical bytes). */
typedef struct memory_failure
{
	memory_failure_reason reason;
	memory_category category;       /**< Category of the request. */
	uint64_t requested;             /**< Logical bytes requested. */
	uint64_t used;                  /**< BUDGET: current + pending of the category; TOTAL_BUDGET: of every
	                                     category; allocator failures: current of the category. */
	uint64_t budget;                /**< Ceiling that refused (0 for allocator failures). */
	uint8_t infra_over_budget;      /**< The refusing ceiling is exceeded by forced allocations alone. */
	uint64_t sequence;              /**< Failures recorded so far, this one included (1 = the first). */
} memory_failure;

/** Counters of one category (bytes, except the counts). */
typedef struct memory_category_account
{
	uint64_t current;          /**< Bytes allocated and not released (forced ones included). */
	uint64_t pending;          /**< Bytes reserved, allocation in progress. */
	uint64_t peak;             /**< Highest current (memory_reset_peaks: back to current). */
	uint64_t budget;           /**< Ceiling (0 or UINT64_MAX = none); enforced only by CONTROLLED. */
	uint64_t infra_current;    /**< Part of current held by forced (infrastructure) allocations. */
	uint64_t infra_peak;       /**< Highest infra_current. */
	uint64_t allocations;      /**< Committed allocations. */
	uint64_t failures;         /**< Allocations the allocator refused (OS / driver). */
	uint64_t refusals;         /**< Policy refusals returned to a caller (memory_count_refusal). */
	uint64_t overrun_episodes; /**< Times current went above the budget (CONTROLLED). */
} memory_category_account;

/** Accounting + policy of an engine instance. / Comptabilité et politique d'une instance. */
typedef struct memory_accounting
{
	memory_category_account category[MEMORY_CATEGORY_COUNT];
	uint64_t total_budget;               /**< Ceiling of the sum of the categories (0 or UINT64_MAX = none). */
	uint64_t total_peak;                 /**< Highest sum of current. */
	uint64_t total_overrun_episodes;     /**< Times the sum went above total_budget (CONTROLLED). */
	uint64_t total_refusals;             /**< Refusals returned because of the total ceiling. */
	uint8_t enforce;                     /**< 1 = CONTROLLED, 0 = FREE. */
	uint32_t over_mask;                  /**< Bit k: category k above its budget now; MEMORY_TOTAL_BIT: the total. */
	uint32_t started_mask;               /**< Episodes started and not taken yet (memory_take_transitions). */
	uint32_t ended_mask;                 /**< Episodes ended and not taken yet. */
	engine_infra_kind last_forced_kind;  /**< Kind of the last forced commit (cause of an episode it starts). */
	engine_infra_kind last_overrun_kind; /**< Forced allocation that last started an episode (NONE: lowered budget). */
	uint8_t last_overrun_spill;          /**< 1: the last episode was started by a sampled Steam Audio spill (cause
	                                          "spill", not infrastructure: last_overrun_kind stays NONE). */
	memory_failure last_failure;         /**< Last refused or failed request. */
	uint64_t over_release_count;         /**< Times a release/cancel/commit subtracted more than held (saturated at 0). */
	uint64_t over_release_bytes;         /**< Sum of excess bytes discarded by saturation (never wraps current below 0). */
} memory_accounting;

/** Zero every counter, FREE policy, no budget. */
void memory_accounting_init(memory_accounting* accounting);

/** Policy: enforce (1 = CONTROLLED), budgets (MEMORY_CATEGORY_COUNT entries, NULL = none), total. */
void memory_set_policy(memory_accounting* accounting, uint8_t enforce, const uint64_t* budgets, uint64_t total_budget);

/** A ceiling value limits (neither 0 nor UINT64_MAX). */
int memory_budget_limits(uint64_t budget);

/**
 * @brief   Reserve bytes in category before allocating.
 *
 * @details FREE: always accepted. CONTROLLED: refused when the category or the
 *          total would exceed its ceiling; a refusal changes nothing but
 *          last_failure (the refusal counters move only when the caller
 *          returns the refusal: memory_count_refusal).
 *
 * @par Français
 *          Réserve avant d'allouer ; en mode contrôlé, refus sans effet de bord.
 *
 * @return  1 when accepted (pending += bytes), 0 when refused.
 */
int memory_reserve(memory_accounting* accounting, memory_category category, uint64_t bytes);

/**
 * @brief   Reserve bytes for an infrastructure allocation: never refused by the
 *          policy, counted like any reservation (commit with memory_commit_forced).
 *
 * @return  1 when accepted, 0 when kind is not in the closed list (NONE or
 *          >= ENGINE_INFRA_COUNT): nothing is reserved.
 */
int memory_reserve_forced(memory_accounting* accounting, memory_category category, uint64_t bytes, engine_infra_kind kind);

/** Undo a reservation whose allocation did not happen (forced or not). */
void memory_cancel(memory_accounting* accounting, memory_category category, uint64_t reserved);

/** Turn a reservation into an allocation of actual bytes (peak updated). */
void memory_commit(memory_accounting* accounting, memory_category category, uint64_t reserved, uint64_t actual);

/** Same as memory_commit for a forced reservation of kind: also counted in infra_current. */
void memory_commit_forced(memory_accounting* accounting, memory_category category, uint64_t reserved, uint64_t actual,
                          engine_infra_kind kind);

/**
 * @brief   Count bytes of a committed allocation as released.
 *
 * @details If bytes > current the counter saturates at 0, over_release_count and
 *          over_release_bytes grow by the excess, and DEBUG builds print one
 *          stderr line. Never aborts. Root causes of over-release are caller
 *          bugs (double free, wrong category, size mismatch); the pure layer
 *          only keeps counters well-defined.
 *
 * @par Français
 *          Libère des octets comptés ; saturé à 0 en cas de sur-libération
 *          (compteurs d'anomalie, une ligne stderr en DEBUG, jamais d'abort).
 */
void memory_release(memory_accounting* accounting, memory_category category, uint64_t bytes);

/**
 * @brief   Count bytes of a committed forced allocation as released.
 *
 * @details Same saturation on infra_current then on current (via memory_release).
 */
void memory_release_forced(memory_accounting* accounting, memory_category category, uint64_t bytes);

/** Count an allocation the allocator refused (failures++) and record its detail. */
void memory_note_failure(memory_accounting* accounting, memory_category category, memory_failure_reason reason, uint64_t requested);

/** The last refusal is returned to the caller: refusals++ of its category (and total_refusals for the total). */
void memory_count_refusal(memory_accounting* accounting);

/** Failures recorded so far (refusals included): changes when a request is refused or fails. */
uint64_t memory_failure_sequence(const memory_accounting* accounting);

/** Change the ceiling of category (FREE stores it, CONTROLLED enforces it). Never frees anything. */
void memory_set_budget(memory_accounting* accounting, memory_category category, uint64_t bytes);

/** Change the total ceiling. Never frees anything. */
void memory_set_total_budget(memory_accounting* accounting, uint64_t bytes);

/** Sum of current + pending over the categories. */
uint64_t memory_total_used(const memory_accounting* accounting);

/** Sum of current over the categories. */
uint64_t memory_total_current(const memory_accounting* accounting);

/** Sum of infra_current over the categories. */
uint64_t memory_total_infra(const memory_accounting* accounting);

/** Peaks back to the current values. */
void memory_reset_peaks(memory_accounting* accounting);

/**
 * @brief   Mirror an external, sampled charge into a category (Mission 0011:
 *          the Steam Audio spill ledger). current moves by now - *mirrored
 *          (never an allocation, never refused), peaks and the over-budget
 *          state follow; an episode it starts has the cause "spill".
 * @param   accounting  Accounting.
 * @param   category    Category (AUDIO).
 * @param   mirrored    In / out: bytes mirrored so far.
 * @param   now         Bytes sampled now.
 */
void memory_external_update(memory_accounting* accounting, memory_category category, uint64_t* mirrored, uint64_t now);

/**
 * @brief   Episodes started / ended since the last call (bit k = category k,
 *          MEMORY_TOTAL_BIT = total), then forget them: the engine logs once
 *          per episode, never per frame.
 *
 * @par Français
 *          Débuts et fins d'épisodes de dépassement depuis l'appel précédent.
 */
void memory_take_transitions(memory_accounting* accounting, uint32_t* started, uint32_t* ended);

#endif /* _INC_MEMORY_ACCOUNTING_H_ */
