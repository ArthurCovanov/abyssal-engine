/**
 * @file    resource_pool.c
 * @brief   Generic dynamic pool of resource slots (design DESIGN-0003 §3.3).
 *
 * @details Allocates only through engine_memory_alloc (category HOST), only
 *          in resource_pool_acquire when the free list is empty. Release,
 *          rollback, resolve and destroy never allocate. No Vulkan, no IO:
 *          tested without GPU by tst/029_test_resource_pool.c.
 *
 * @par Français
 *          Pool générique d'emplacements : allocation seulement à l'acquisition
 *          quand aucun emplacement n'est libre.
 *
 * @note    Abyssal Engine
 */

#include <string.h>

#include "resources/core/resource_pool.h"

/** Smallest chunk directory (entries). */
#define RESOURCE_POOL_MIN_DIRECTORY 4u

static size_t round_up(size_t value, size_t alignment)
{
	return (value + (alignment - 1u)) & ~(alignment - 1u);
}

static resource_slot_header* slot_header(const resource_pool* pool, uint32_t index)
{
	unsigned char* chunk = pool->chunks[index / pool->chunk_slots];
	return (resource_slot_header*)(chunk + (size_t)(index % pool->chunk_slots) * pool->slot_size);
}

/** Append a free slot at the tail of the FIFO free list. */
static void free_list_append(resource_pool* pool, uint32_t index)
{
	resource_slot_header* header = slot_header(pool, index);
	header->next_free = RESOURCE_POOL_NO_SLOT;
	if(RESOURCE_POOL_NO_SLOT == pool->free_tail)
		pool->free_head = index;
	else
		slot_header(pool, pool->free_tail)->next_free = index;
	pool->free_tail = index;
}

void resource_pool_init(resource_pool* pool, engine_memory* memory, size_t payload_size, uint32_t chunk_slots)
{
	memset(pool, 0, sizeof(*pool));
	pool->memory = memory;
	pool->payload_size = payload_size;
	pool->payload_offset = round_up(sizeof(resource_slot_header), ENGINE_MEMORY_DEFAULT_ALIGNMENT);
	pool->slot_size = pool->payload_offset + round_up(payload_size, ENGINE_MEMORY_DEFAULT_ALIGNMENT);
	pool->chunk_slots = (0u != chunk_slots) ? chunk_slots : 1u;
	pool->free_head = RESOURCE_POOL_NO_SLOT;
	pool->free_tail = RESOURCE_POOL_NO_SLOT;
}

/** Add one chunk of free slots; on failure nothing changes. */
static abyssal_engine_status grow(resource_pool* pool)
{
	const uint64_t first = (uint64_t)pool->chunk_count * pool->chunk_slots;
	// Every index must stay below RESOURCE_POOL_NO_SLOT / tout indice reste sous NO_SLOT
	if(first + pool->chunk_slots > (uint64_t)RESOURCE_POOL_NO_SLOT)
		return MEMORY_ALLOCATION_EXCEPTION;
	if(pool->slot_size > SIZE_MAX / pool->chunk_slots)
		return MEMORY_ALLOCATION_EXCEPTION;
	const size_t chunk_bytes = pool->slot_size * pool->chunk_slots;
	unsigned char* chunk = (unsigned char*)engine_memory_alloc(pool->memory, MEMORY_CATEGORY_HOST, chunk_bytes, ENGINE_MEMORY_DEFAULT_ALIGNMENT);
	if(NULL == chunk)
		return MEMORY_ALLOCATION_EXCEPTION;
	if(pool->chunk_count == pool->chunk_capacity)
	{
		const uint32_t capacity = (0u != pool->chunk_capacity) ? 2u * pool->chunk_capacity : RESOURCE_POOL_MIN_DIRECTORY;
		unsigned char** directory = (unsigned char**)engine_memory_alloc(pool->memory, MEMORY_CATEGORY_HOST,
		                                                                 (size_t)capacity * sizeof(unsigned char*),
		                                                                 ENGINE_MEMORY_DEFAULT_ALIGNMENT);
		if(NULL == directory)
		{
			engine_memory_free(pool->memory, MEMORY_CATEGORY_HOST, chunk, chunk_bytes, ENGINE_MEMORY_DEFAULT_ALIGNMENT);
			return MEMORY_ALLOCATION_EXCEPTION;
		}
		if(0u != pool->chunk_count)
			memcpy(directory, pool->chunks, (size_t)pool->chunk_count * sizeof(unsigned char*));
		engine_memory_free(pool->memory, MEMORY_CATEGORY_HOST, pool->chunks,
		                   (size_t)pool->chunk_capacity * sizeof(unsigned char*), ENGINE_MEMORY_DEFAULT_ALIGNMENT);
		pool->chunks = directory;
		pool->chunk_capacity = capacity;
	}
	memset(chunk, 0, chunk_bytes);
	pool->chunks[pool->chunk_count++] = chunk;
	uint32_t i = 0;
	for(i = 0; i < pool->chunk_slots; i++)
	{
		const uint32_t index = (uint32_t)first + i;
		slot_header(pool, index)->generation = 1u;
		free_list_append(pool, index);
	}
	return RETURN_SUCCESS;
}

abyssal_engine_status resource_pool_acquire(resource_pool* pool, uint32_t* index)
{
	if(RESOURCE_POOL_NO_SLOT == pool->free_head)
	{
		abyssal_engine_status status = grow(pool);
		if(RETURN_SUCCESS != status)
			return status;
	}
	const uint32_t taken = pool->free_head;
	resource_slot_header* header = slot_header(pool, taken);
	pool->free_head = header->next_free;
	if(RESOURCE_POOL_NO_SLOT == pool->free_head)
		pool->free_tail = RESOURCE_POOL_NO_SLOT;
	header->next_free = RESOURCE_POOL_NO_SLOT;
	header->live = 1u;
	memset((unsigned char*)header + pool->payload_offset, 0, pool->payload_size);
	pool->live_count++;
	*index = taken;
	return RETURN_SUCCESS;
}

void resource_pool_defer(resource_pool* pool, uint32_t index)
{
	resource_slot_header* header = slot_header(pool, index);
	header->live = 0u;
	header->deferred = 1u;
	pool->live_count--;
	pool->deferred_count++;
	// A wrapped generation would make an old handle valid again: the slot will be retired
	// Une génération qui reboucle rendrait une ancienne poignée valide : emplacement retiré
	if(UINT32_MAX == header->generation)
		header->retired = 1u;
	else
		header->generation++;
}

void resource_pool_reclaim(resource_pool* pool, uint32_t index)
{
	resource_slot_header* header = slot_header(pool, index);
	header->deferred = 0u;
	pool->deferred_count--;
	if(header->retired)
	{
		pool->retired_count++;
		return;
	}
	free_list_append(pool, index);
}

int resource_pool_is_deferred(const resource_pool* pool, uint32_t index)
{
	return index < resource_pool_slot_count(pool) && slot_header(pool, index)->deferred;
}

void resource_pool_release(resource_pool* pool, uint32_t index)
{
	resource_pool_defer(pool, index);
	resource_pool_reclaim(pool, index);
}

void resource_pool_rollback(resource_pool* pool, uint32_t index)
{
	slot_header(pool, index)->live = 0u;
	pool->live_count--;
	free_list_append(pool, index);
}

void* resource_pool_payload(const resource_pool* pool, uint32_t index)
{
	return (unsigned char*)slot_header(pool, index) + pool->payload_offset;
}

uint64_t resource_pool_handle(const resource_pool* pool, uint32_t index)
{
	return ((uint64_t)slot_header(pool, index)->generation << 32) | (uint64_t)index;
}

int resource_pool_resolve(const resource_pool* pool, uint64_t id, uint32_t* index)
{
	const uint32_t candidate = (uint32_t)(id & 0xFFFFFFFFu);
	const uint32_t generation = (uint32_t)(id >> 32);
	// Generation 0 never matches: slot generations start at 1
	// La génération 0 ne correspond jamais : elles commencent à 1
	if(candidate >= resource_pool_slot_count(pool))
		return 0;
	const resource_slot_header* header = slot_header(pool, candidate);
	if(!header->live || header->generation != generation)
		return 0;
	*index = candidate;
	return 1;
}

uint32_t resource_pool_slot_count(const resource_pool* pool)
{
	return pool->chunk_count * pool->chunk_slots;
}

int resource_pool_is_live(const resource_pool* pool, uint32_t index)
{
	return index < resource_pool_slot_count(pool) && slot_header(pool, index)->live;
}

void resource_pool_destroy(resource_pool* pool)
{
	const size_t chunk_bytes = pool->slot_size * pool->chunk_slots;
	uint32_t i = 0;
	for(i = 0; i < pool->chunk_count; i++)
		engine_memory_free(pool->memory, MEMORY_CATEGORY_HOST, pool->chunks[i], chunk_bytes, ENGINE_MEMORY_DEFAULT_ALIGNMENT);
	engine_memory_free(pool->memory, MEMORY_CATEGORY_HOST, pool->chunks,
	                   (size_t)pool->chunk_capacity * sizeof(unsigned char*), ENGINE_MEMORY_DEFAULT_ALIGNMENT);
	resource_pool_init(pool, pool->memory, pool->payload_size, pool->chunk_slots);
}
