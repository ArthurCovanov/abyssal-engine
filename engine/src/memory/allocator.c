/**
 * @file    allocator.c
 * @brief   Host allocation point of the engine: default aligned allocator
 *          and the counting wrappers.
 *
 * @details The ONLY file of the engine core that calls malloc / free
 *          (tst/check_frame_alloc.sh whitelists it). The default allocator
 *          uses malloc directly up to the malloc alignment; a stricter
 *          alignment over-allocates and stores the malloc pointer just
 *          before the aligned block (release receives the alignment, so it
 *          knows which case applies).
 *
 * @par Français
 *          Seul fichier du cœur qui appelle malloc / free : allocateur par
 *          défaut aligné et enveloppes de comptage.
 *
 * @note    Abyssal Engine
 */

#include <stdint.h>
#include <stdlib.h>

#include "memory/allocator.h"

/* ------------------------------------------------------------------ */
/* Default allocator (C library)                                       */
/* ------------------------------------------------------------------ */

static void* default_allocate(void* user, size_t size, size_t alignment)
{
	(void)user;
	if(alignment <= ENGINE_MEMORY_DEFAULT_ALIGNMENT)
		return malloc(size);
	// Over-allocate: room for the alignment padding and the malloc pointer
	// Sur-allocation : place pour le décalage d'alignement et le pointeur malloc
	if(size > SIZE_MAX - alignment - sizeof(void*))
		return NULL;
	unsigned char* raw = (unsigned char*)malloc(size + alignment + sizeof(void*));
	if(NULL == raw)
		return NULL;
	uintptr_t aligned = ((uintptr_t)(raw + sizeof(void*)) + (alignment - 1u)) & ~((uintptr_t)alignment - 1u);
	((void**)aligned)[-1] = raw;
	return (void*)aligned;
}

static void default_release(void* user, void* pointer, size_t size, size_t alignment)
{
	(void)user;
	(void)size;
	if(alignment <= ENGINE_MEMORY_DEFAULT_ALIGNMENT)
		free(pointer);
	else
		free(((void**)pointer)[-1]);
}

/* ------------------------------------------------------------------ */
/* Counting wrappers                                                   */
/* ------------------------------------------------------------------ */

abyssal_engine_status engine_memory_init(engine_memory* memory, const abyssal_engine_allocator* allocator)
{
	memory_accounting_init(&(memory->accounting));
	if(NULL == allocator || (NULL == allocator->allocate && NULL == allocator->release))
	{
		memory->allocator.user = NULL;
		memory->allocator.allocate = default_allocate;
		memory->allocator.release = default_release;
		return RETURN_SUCCESS;
	}
	if(NULL == allocator->allocate || NULL == allocator->release)
		return INVALID_PARAMETER_EXCEPTION;
	memory->allocator = *allocator;
	return RETURN_SUCCESS;
}

/** Allocate a reserved block; on failure the reservation is cancelled and the failure counted. */
static void* allocate_reserved(engine_memory* memory, memory_category category, size_t size, size_t alignment)
{
	void* pointer = memory->allocator.allocate(memory->allocator.user, size, alignment);
	if(NULL == pointer)
	{
		memory_cancel(&(memory->accounting), category, size);
		memory_note_failure(&(memory->accounting), category, MEMORY_FAILURE_HOST_ALLOCATOR, size);
	}
	return pointer;
}

void* engine_memory_alloc(engine_memory* memory, memory_category category, size_t size, size_t alignment)
{
	if(0 == size)
		return NULL;
	// CONTROLLED: refused before the allocator is called (detail in the accounting)
	// CONTRÔLÉ : refus avant tout appel à l'allocateur (détail dans la comptabilité)
	if(!memory_reserve(&(memory->accounting), category, size))
		return NULL;
	void* pointer = allocate_reserved(memory, category, size, alignment);
	if(NULL != pointer)
		memory_commit(&(memory->accounting), category, size, size);
	return pointer;
}

void engine_memory_free(engine_memory* memory, memory_category category, void* pointer, size_t size, size_t alignment)
{
	if(NULL == pointer)
		return;
	memory->allocator.release(memory->allocator.user, pointer, size, alignment);
	memory_release(&(memory->accounting), category, size);
}

void* engine_memory_alloc_infra(engine_memory* memory, memory_category category, size_t size, size_t alignment,
                                engine_infra_kind kind)
{
	if(0 == size || !memory_reserve_forced(&(memory->accounting), category, size, kind))
		return NULL;
	void* pointer = allocate_reserved(memory, category, size, alignment);
	if(NULL != pointer)
		memory_commit_forced(&(memory->accounting), category, size, size, kind);
	return pointer;
}

void engine_memory_free_infra(engine_memory* memory, memory_category category, void* pointer, size_t size, size_t alignment)
{
	if(NULL == pointer)
		return;
	memory->allocator.release(memory->allocator.user, pointer, size, alignment);
	memory_release_forced(&(memory->accounting), category, size);
}

int engine_memory_account_infra(engine_memory* memory, memory_category category, uint64_t bytes, engine_infra_kind kind)
{
	if(!memory_reserve_forced(&(memory->accounting), category, bytes, kind))
		return 0;
	memory_commit_forced(&(memory->accounting), category, bytes, bytes, kind);
	return 1;
}

void engine_memory_unaccount_infra(engine_memory* memory, memory_category category, uint64_t bytes)
{
	memory_release_forced(&(memory->accounting), category, bytes);
}
