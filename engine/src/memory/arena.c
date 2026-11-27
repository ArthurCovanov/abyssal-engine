/**
 * @file    arena.c
 * @brief   Linear arena over the host-provided engine block (no malloc).
 *
 * @par Français
 *          Arène linéaire sur le bloc fourni par l'hôte (aucun malloc).
 *
 * @note    Abyssal Engine
 */

#include <stdint.h>
#include <string.h>

#include "memory/arena.h"

static size_t align_up(size_t value, size_t alignment)
{
	return (value + alignment - 1) & ~(alignment - 1);
}

void engine_arena_init(engine_arena* arena, void* base, size_t size)
{
	arena->base = (unsigned char*)base;
	arena->size = (NULL != base) ? size : 0;
	arena->offset = 0;
	arena->overflow = 0;
}

void* engine_arena_push(engine_arena* arena, size_t size, size_t alignment)
{
	// Totals above SIZE_MAX (huge capacities) end the pass, measuring included
	// Un total au-delà de SIZE_MAX (capacités énormes) termine la passe, mesure comprise
	if(arena->overflow || arena->offset > SIZE_MAX - alignment || size > SIZE_MAX - align_up(arena->offset, alignment))
	{
		arena->overflow = 1;
		return NULL;
	}
	size_t start = align_up(arena->offset, alignment);
	arena->offset = start + size;
	if(NULL == arena->base)
		return NULL;
	if(arena->offset > arena->size)
	{
		arena->overflow = 1;
		return NULL;
	}
	memset(arena->base + start, 0, size);
	return arena->base + start;
}

void* engine_arena_copy(engine_arena* arena, const void* data, size_t size, size_t alignment)
{
	if(0 == size)
		return NULL;
	void* out = engine_arena_push(arena, size, alignment);
	if(NULL != out)
		memcpy(out, data, size);
	return out;
}

char* engine_arena_string(engine_arena* arena, const char* s)
{
	if(NULL == s)
		return NULL;
	return (char*)engine_arena_copy(arena, s, strlen(s) + 1, 1);
}

size_t engine_arena_used(const engine_arena* arena, size_t alignment)
{
	if(arena->overflow || arena->offset > SIZE_MAX - alignment)
		return 0;
	return align_up(arena->offset, alignment);
}
