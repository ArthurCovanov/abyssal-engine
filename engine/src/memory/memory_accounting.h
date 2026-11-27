/**
 * @file    memory_accounting.h
 * @brief   INTERNAL: per-category accounting of the engine allocations
 *          (pure: no allocation, no OS call).
 *
 * @details Every byte the engine allocates is counted in exactly one
 *          category, chosen by its use (HOST: engine CPU memory; GPU:
 *          persistent device memory; STAGING: uploads and per-frame rings;
 *          AUDIO: audio data). Two-phase protocol used by every allocation:
 *
 *            memory_reserve(bytes)          before allocating: pending += bytes
 *            allocation succeeded  -> memory_commit(reserved, actual)
 *                                     pending -= reserved, current += actual,
 *                                     peak = max(peak, current), allocations++
 *            allocation failed     -> memory_cancel(reserved) + memory_note_failure
 *            later, when freed     -> memory_release(bytes): current -= bytes
 *
 *          Policy: FREE only (design DESIGN-0003 step S1): a reservation is
 *          always accepted and counted, statistics and peaks stay exact, and
 *          a failure can only come from the allocator (OS / driver). The
 *          CONTROLLED policy (budgets, refusals) arrives with step S5 and only
 *          changes memory_reserve.
 *
 * @par Français
 *          Comptabilité par catégorie des allocations du moteur (pure) :
 *          réservation, engagement, annulation, libération ; politique libre
 *          seulement (les budgets arrivent avec l'étape S5).
 *
 * @note    Abyssal Engine
 */

#ifndef _INC_MEMORY_ACCOUNTING_H_
#define _INC_MEMORY_ACCOUNTING_H_

#include <stdint.h>

/** Use of an allocation: each byte is counted in exactly one category. */
typedef enum memory_category
{
	MEMORY_CATEGORY_HOST = 0,  /**< Engine CPU memory: state, copies of descriptions, pools. */
	MEMORY_CATEGORY_GPU,       /**< Device memory of persistent resources (buffers since S4: driver size of each). */
	MEMORY_CATEGORY_STAGING,   /**< Uploads (staging buffers since S4) and, later, per-frame rings. */
	MEMORY_CATEGORY_AUDIO,     /**< Audio data (audio not wired yet). */
	MEMORY_CATEGORY_COUNT      /**< Number of categories, not a category. */
} memory_category;

/** Counters of one category (bytes, except allocations and failures). */
typedef struct memory_category_account
{
	uint64_t current;      /**< Bytes allocated and not released. */
	uint64_t pending;      /**< Bytes reserved, allocation in progress. */
	uint64_t peak;         /**< Highest current. */
	uint64_t allocations;  /**< Committed allocations. */
	uint64_t failures;     /**< Allocations the allocator refused (OS / driver). */
} memory_category_account;

/** Accounting of an engine instance. / Comptabilité d'une instance. */
typedef struct memory_accounting
{
	memory_category_account category[MEMORY_CATEGORY_COUNT];
} memory_accounting;

/** Zero every counter. */
void memory_accounting_init(memory_accounting* accounting);

/** Reserve bytes in category before allocating (FREE policy: always accepted). */
void memory_reserve(memory_accounting* accounting, memory_category category, uint64_t bytes);

/** Undo a reservation whose allocation did not happen. */
void memory_cancel(memory_accounting* accounting, memory_category category, uint64_t reserved);

/** Turn a reservation into an allocation of actual bytes (peak updated). */
void memory_commit(memory_accounting* accounting, memory_category category, uint64_t reserved, uint64_t actual);

/** Count bytes of a committed allocation as released. */
void memory_release(memory_accounting* accounting, memory_category category, uint64_t bytes);

/** Count an allocation the allocator refused. */
void memory_note_failure(memory_accounting* accounting, memory_category category);

#endif /* _INC_MEMORY_ACCOUNTING_H_ */
