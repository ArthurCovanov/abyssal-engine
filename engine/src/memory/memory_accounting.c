/**
 * @file    memory_accounting.c
 * @brief   Per-category accounting of the engine allocations and memory
 *          policy (pure, see memory_accounting.h).
 *
 * @details No allocation, no IO, no log: plain counters and comparisons
 *          updated by the allocation paths (memory/allocator.c, the buffer
 *          and swapchain paths). Safe on the frame path (retire passes,
 *          swapchain recreation). Checked by tst/check_frame_alloc.sh and
 *          tested by tst/028_test_memory.c and tst/039_test_memory_budget.c.
 *
 * @par Français
 *          Comptabilité par catégorie et politique mémoire (pure, sans
 *          allocation, utilisable sur le chemin de frame).
 *
 * @note    Abyssal Engine
 */

#include <string.h>

#include "memory/memory_accounting.h"

void memory_accounting_init(memory_accounting* accounting)
{
	memset(accounting, 0, sizeof(*accounting));
	accounting->last_forced_kind = ENGINE_INFRA_NONE;
	accounting->last_overrun_kind = ENGINE_INFRA_NONE;
}

int memory_budget_limits(uint64_t budget)
{
	return 0u != budget && UINT64_MAX != budget;
}

uint64_t memory_total_used(const memory_accounting* accounting)
{
	uint64_t used = 0;
	uint32_t c = 0;
	for(c = 0; c < (uint32_t)MEMORY_CATEGORY_COUNT; c++)
		used += accounting->category[c].current + accounting->category[c].pending;
	return used;
}

uint64_t memory_total_current(const memory_accounting* accounting)
{
	uint64_t current = 0;
	uint32_t c = 0;
	for(c = 0; c < (uint32_t)MEMORY_CATEGORY_COUNT; c++)
		current += accounting->category[c].current;
	return current;
}

uint64_t memory_total_infra(const memory_accounting* accounting)
{
	uint64_t infra = 0;
	uint32_t c = 0;
	for(c = 0; c < (uint32_t)MEMORY_CATEGORY_COUNT; c++)
		infra += accounting->category[c].infra_current;
	return infra;
}

/** Over-budget state now: bit k = category k, MEMORY_TOTAL_BIT = total (CONTROLLED only). */
static uint32_t over_state(const memory_accounting* accounting)
{
	uint32_t mask = 0;
	uint32_t c = 0;
	if(!accounting->enforce)
		return 0u;
	for(c = 0; c < (uint32_t)MEMORY_CATEGORY_COUNT; c++)
	{
		const memory_category_account* account = &(accounting->category[c]);
		if(memory_budget_limits(account->budget) && account->current > account->budget)
			mask |= 1u << c;
	}
	if(memory_budget_limits(accounting->total_budget) && memory_total_current(accounting) > accounting->total_budget)
		mask |= MEMORY_TOTAL_BIT;
	return mask;
}

/**
 * Recompute the over-budget state after a change; started / ended episodes
 * are remembered until memory_take_transitions. cause = forced kind that made
 * the change (NONE: release or budget change).
 */
static void update_overrun(memory_accounting* accounting, engine_infra_kind cause)
{
	const uint32_t now = over_state(accounting);
	const uint32_t started = now & ~accounting->over_mask;
	const uint32_t ended = accounting->over_mask & ~now;
	uint32_t c = 0;
	if(0u != started)
	{
		for(c = 0; c < (uint32_t)MEMORY_CATEGORY_COUNT; c++)
		{
			if(0u != (started & (1u << c)))
				accounting->category[c].overrun_episodes++;
		}
		if(0u != (started & MEMORY_TOTAL_BIT))
			accounting->total_overrun_episodes++;
		accounting->last_overrun_kind = cause;
		accounting->started_mask |= started;
		// An episode that starts again before being reported is a new one / un épisode qui recommence est nouveau
		accounting->ended_mask &= ~started;
	}
	accounting->ended_mask |= ended;
	accounting->over_mask = now;
}

void memory_set_policy(memory_accounting* accounting, uint8_t enforce, const uint64_t* budgets, uint64_t total_budget)
{
	uint32_t c = 0;
	accounting->enforce = (uint8_t)(0u != enforce);
	for(c = 0; c < (uint32_t)MEMORY_CATEGORY_COUNT; c++)
		accounting->category[c].budget = (NULL != budgets) ? budgets[c] : 0u;
	accounting->total_budget = total_budget;
	update_overrun(accounting, ENGINE_INFRA_NONE);
}

/** Record the detail of a refused or failed request. */
static void record_failure(memory_accounting* accounting, memory_failure_reason reason, memory_category category,
                           uint64_t requested, uint64_t used, uint64_t budget, uint64_t infra)
{
	memory_failure* failure = &(accounting->last_failure);
	failure->reason = reason;
	failure->category = category;
	failure->requested = requested;
	failure->used = used;
	failure->budget = budget;
	failure->infra_over_budget = (uint8_t)(memory_budget_limits(budget) && infra > budget);
	failure->sequence++;
}

/** bytes fit under budget with used already taken (no overflow). */
static int fits(uint64_t used, uint64_t bytes, uint64_t budget)
{
	return bytes <= budget && used <= budget - bytes;
}

int memory_reserve(memory_accounting* accounting, memory_category category, uint64_t bytes)
{
	memory_category_account* account = &(accounting->category[category]);
	if(accounting->enforce)
	{
		const uint64_t used = account->current + account->pending;
		if(memory_budget_limits(account->budget) && !fits(used, bytes, account->budget))
		{
			record_failure(accounting, MEMORY_FAILURE_BUDGET, category, bytes, used, account->budget, account->infra_current);
			return 0;
		}
		const uint64_t total_used = memory_total_used(accounting);
		if(memory_budget_limits(accounting->total_budget) && !fits(total_used, bytes, accounting->total_budget))
		{
			record_failure(accounting, MEMORY_FAILURE_TOTAL_BUDGET, category, bytes, total_used, accounting->total_budget,
			               memory_total_infra(accounting));
			return 0;
		}
	}
	account->pending += bytes;
	return 1;
}

int memory_reserve_forced(memory_accounting* accounting, memory_category category, uint64_t bytes, engine_infra_kind kind)
{
	// The closed list only (DESIGN-0003 A.1) / la liste fermée seulement
	if(ENGINE_INFRA_NONE == kind || (uint32_t)kind >= (uint32_t)ENGINE_INFRA_COUNT)
		return 0;
	accounting->category[category].pending += bytes;
	return 1;
}

void memory_cancel(memory_accounting* accounting, memory_category category, uint64_t reserved)
{
	accounting->category[category].pending -= reserved;
}

/** Commit shared by both kinds of reservations; peaks updated. */
static void commit_bytes(memory_accounting* accounting, memory_category category, uint64_t reserved, uint64_t actual)
{
	memory_category_account* account = &(accounting->category[category]);
	account->pending -= reserved;
	account->current += actual;
	account->allocations++;
	if(account->current > account->peak)
		account->peak = account->current;
	const uint64_t total = memory_total_current(accounting);
	if(total > accounting->total_peak)
		accounting->total_peak = total;
}

void memory_commit(memory_accounting* accounting, memory_category category, uint64_t reserved, uint64_t actual)
{
	commit_bytes(accounting, category, reserved, actual);
	// A refusable allocation never exceeds a ceiling, but a lowered budget may still be exceeded
	// Une allocation refusable ne dépasse jamais, mais un budget abaissé peut encore l'être
	update_overrun(accounting, ENGINE_INFRA_NONE);
}

void memory_commit_forced(memory_accounting* accounting, memory_category category, uint64_t reserved, uint64_t actual,
                          engine_infra_kind kind)
{
	memory_category_account* account = &(accounting->category[category]);
	commit_bytes(accounting, category, reserved, actual);
	account->infra_current += actual;
	if(account->infra_current > account->infra_peak)
		account->infra_peak = account->infra_current;
	accounting->last_forced_kind = kind;
	update_overrun(accounting, kind);
}

void memory_release(memory_accounting* accounting, memory_category category, uint64_t bytes)
{
	accounting->category[category].current -= bytes;
	update_overrun(accounting, ENGINE_INFRA_NONE);
}

void memory_release_forced(memory_accounting* accounting, memory_category category, uint64_t bytes)
{
	accounting->category[category].infra_current -= bytes;
	memory_release(accounting, category, bytes);
}

void memory_note_failure(memory_accounting* accounting, memory_category category, memory_failure_reason reason, uint64_t requested)
{
	accounting->category[category].failures++;
	record_failure(accounting, reason, category, requested, accounting->category[category].current, 0u, 0u);
}

void memory_count_refusal(memory_accounting* accounting)
{
	const memory_failure* failure = &(accounting->last_failure);
	if(MEMORY_FAILURE_BUDGET == failure->reason)
		accounting->category[failure->category].refusals++;
	else if(MEMORY_FAILURE_TOTAL_BUDGET == failure->reason)
	{
		accounting->category[failure->category].refusals++;
		accounting->total_refusals++;
	}
}

uint64_t memory_failure_sequence(const memory_accounting* accounting)
{
	return accounting->last_failure.sequence;
}

void memory_set_budget(memory_accounting* accounting, memory_category category, uint64_t bytes)
{
	accounting->category[category].budget = bytes;
	update_overrun(accounting, ENGINE_INFRA_NONE);
}

void memory_set_total_budget(memory_accounting* accounting, uint64_t bytes)
{
	accounting->total_budget = bytes;
	update_overrun(accounting, ENGINE_INFRA_NONE);
}

void memory_reset_peaks(memory_accounting* accounting)
{
	uint32_t c = 0;
	for(c = 0; c < (uint32_t)MEMORY_CATEGORY_COUNT; c++)
	{
		accounting->category[c].peak = accounting->category[c].current;
		accounting->category[c].infra_peak = accounting->category[c].infra_current;
	}
	accounting->total_peak = memory_total_current(accounting);
}

void memory_take_transitions(memory_accounting* accounting, uint32_t* started, uint32_t* ended)
{
	*started = accounting->started_mask;
	*ended = accounting->ended_mask;
	accounting->started_mask = 0u;
	accounting->ended_mask = 0u;
}
