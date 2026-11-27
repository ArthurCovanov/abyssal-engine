/**
 * @file    memory_accounting.c
 * @brief   Per-category accounting of the engine allocations (pure).
 *
 * @details No allocation, no IO: plain counters updated by the allocation
 *          paths (memory/allocator.c, later the GPU allocator). Checked by
 *          tst/check_frame_alloc.sh and tested by tst/028_test_memory.c.
 *
 * @par Français
 *          Comptabilité par catégorie des allocations (pure, sans allocation).
 *
 * @note    Abyssal Engine
 */

#include <string.h>

#include "memory/memory_accounting.h"

void memory_accounting_init(memory_accounting* accounting)
{
	memset(accounting, 0, sizeof(*accounting));
}

void memory_reserve(memory_accounting* accounting, memory_category category, uint64_t bytes)
{
	// FREE policy: never refused, only counted (budgets: step S5)
	// Politique libre : jamais refusée, seulement comptée
	accounting->category[category].pending += bytes;
}

void memory_cancel(memory_accounting* accounting, memory_category category, uint64_t reserved)
{
	accounting->category[category].pending -= reserved;
}

void memory_commit(memory_accounting* accounting, memory_category category, uint64_t reserved, uint64_t actual)
{
	memory_category_account* account = &(accounting->category[category]);
	account->pending -= reserved;
	account->current += actual;
	account->allocations++;
	if(account->current > account->peak)
		account->peak = account->current;
}

void memory_release(memory_accounting* accounting, memory_category category, uint64_t bytes)
{
	accounting->category[category].current -= bytes;
}

void memory_note_failure(memory_accounting* accounting, memory_category category)
{
	accounting->category[category].failures++;
}
