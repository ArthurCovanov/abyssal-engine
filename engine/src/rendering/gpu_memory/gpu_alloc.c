/**
 * @file    gpu_alloc.c
 * @brief   Engine GPU memory allocator, pure logic (see gpu_alloc.h).
 *
 * @details No Vulkan header, no driver call except through the backend seam,
 *          metadata through engine_memory (category HOST). Every function
 *          that may fail prepares its host allocations before touching the
 *          driver or any list, so a failure leaves the allocator unchanged.
 *          gpu_alloc_free never allocates.
 *
 * @par Français
 *          Allocateur GPU, logique pure : préparation des allocations hôtes
 *          avant toute modification, libération sans allocation.
 *
 * @note    Abyssal Engine
 */

#include <string.h>

#include "rendering/gpu_memory/gpu_alloc.h"

/** Range nodes a sub-allocated block needs at least (one range + front + tail split). */
#define GPU_BLOCK_MIN_RANGES 3u

/* ------------------------------------------------------------------ */
/* Helpers                                                             */
/* ------------------------------------------------------------------ */

/** value rounded up to alignment (power of two); UINT64_MAX on overflow. */
static uint64_t align_up(uint64_t value, uint64_t alignment)
{
	if(value > UINT64_MAX - (alignment - 1u))
		return UINT64_MAX;
	return (value + (alignment - 1u)) & ~(alignment - 1u);
}

static uint64_t max_u64(uint64_t a, uint64_t b)
{
	return (a > b) ? a : b;
}

static void stat_add(uint64_t* value, uint64_t* peak, uint64_t bytes)
{
	*value += bytes;
	if(*value > *peak)
		*peak = *value;
}

const char* gpu_alloc_result_name(gpu_alloc_result result)
{
	switch(result)
	{
	case GPU_ALLOC_OK: return "ok";
	case GPU_ALLOC_HOST_OOM: return "host out of memory";
	case GPU_ALLOC_DRIVER_OOM: return "driver out of memory";
	case GPU_ALLOC_COUNT_LIMIT: return "allocation count limit";
	case GPU_ALLOC_NO_MEMORY_TYPE: return "no memory type";
	case GPU_ALLOC_INVALID: return "invalid request";
	default: return "unknown";
	}
}

/* ------------------------------------------------------------------ */
/* Init, pools, memory types, block sizes                              */
/* ------------------------------------------------------------------ */

void gpu_alloc_init(gpu_allocator* allocator, engine_memory* memory, const engine_tuning* tuning,
                    const gpu_memory_properties* properties, const gpu_memory_backend* backend)
{
	uint32_t heap = 0;
	uint32_t type = 0;
	memset(allocator, 0, sizeof(*allocator));
	allocator->memory = memory;
	allocator->tuning = *tuning;
	allocator->properties = *properties;
	allocator->backend = *backend;
	if(allocator->properties.type_count > GPU_MEMORY_MAX_TYPES)
		allocator->properties.type_count = GPU_MEMORY_MAX_TYPES;
	if(allocator->properties.heap_count > GPU_MEMORY_MAX_HEAPS)
		allocator->properties.heap_count = GPU_MEMORY_MAX_HEAPS;

	// Unified = the GPU memory IS the system RAM: an integrated GPU, or a device whose every heap is
	// device-local (no separate system heap). A discrete GPU keeps its own VRAM heap and has a system
	// heap next to it, even when a resizable BAR makes all of its VRAM host visible: not unified.
	// Unifié = la mémoire du GPU EST la RAM système : GPU intégré, ou appareil dont tous les heaps sont
	// device-local. Un GPU discret garde sa VRAM et un heap système à côté, même avec un BAR
	// redimensionnable couvrant toute la VRAM : pas unifié.
	int all_device_local = (0u < allocator->properties.heap_count);
	for(heap = 0; heap < allocator->properties.heap_count; heap++)
	{
		if(0u == (allocator->properties.heap_flags[heap] & GPU_HEAP_DEVICE_LOCAL))
			all_device_local = 0;
	}
	allocator->unified = (uint8_t)(allocator->properties.integrated || all_device_local);
}

uint32_t gpu_alloc_pool_index(uint32_t type_index, gpu_memory_category category, gpu_memory_kind kind)
{
	return (type_index * (uint32_t)GPU_CATEGORY_COUNT + (uint32_t)category) * (uint32_t)GPU_KIND_COUNT + (uint32_t)kind;
}

/** DYNAMIC: may this device-local host-visible type take size more bytes? (UMA, or a large enough BAR not too full) */
static int bar_allows(const gpu_allocator* allocator, uint32_t type, uint64_t size)
{
	const uint32_t heap = allocator->properties.type_heap[type];
	const uint64_t heap_size = allocator->properties.heap_size[heap];
	if(allocator->properties.integrated)
		return 1;
	if(heap_size < allocator->tuning.gpu_bar_min_heap_bytes)
		return 0;
	const uint64_t after = allocator->heap[heap].committed + size;
	const uint64_t allowed = heap_size / 100u * allocator->tuning.gpu_bar_max_usage_percent;
	return after <= heap_size && after <= allowed;
}

/** Score of a usable type for request, or 0 with *usable = 0. */
static int type_score(const gpu_allocator* allocator, const gpu_memory_request* request, uint32_t type, int strict, int* usable)
{
	const uint32_t flags = allocator->properties.type_flags[type];
	const uint32_t visible = GPU_MEMORY_HOST_VISIBLE | GPU_MEMORY_HOST_COHERENT;
	uint32_t required = 0;
	int score = 0;
	*usable = 0;
	if(0u != (flags & ~GPU_MEMORY_KNOWN_FLAGS))
		return 0;
	switch(request->intent)
	{
	case GPU_INTENT_GPU_ONLY:
		required = strict ? GPU_MEMORY_DEVICE_LOCAL : 0u;
		if(allocator->properties.integrated)
			score += ((flags & visible) == visible) ? 4 : 0;
		else
			score -= (0u != (flags & GPU_MEMORY_HOST_VISIBLE)) ? 4 : 0;
		break;
	case GPU_INTENT_UPLOAD:
		required = visible;
		score -= (0u != (flags & GPU_MEMORY_DEVICE_LOCAL)) ? 4 : 0;
		score -= (0u != (flags & GPU_MEMORY_HOST_CACHED)) ? 1 : 0;
		break;
	case GPU_INTENT_DYNAMIC:
		required = visible;
		if(0u != (flags & GPU_MEMORY_DEVICE_LOCAL))
			score += bar_allows(allocator, type, request->size) ? 4 : -4;
		break;
	default:
		return 0;
	}
	if((flags & required) != required)
		return 0;
	*usable = 1;
	return score;
}

int gpu_alloc_choose_type(const gpu_allocator* allocator, const gpu_memory_request* request, uint32_t exclude_mask,
                          uint32_t* type_index)
{
	int pass = 0;
	for(pass = 0; pass < 2; pass++)
	{
		const int strict = (0 == pass);
		int found = 0;
		int best_score = 0;
		uint32_t best = 0;
		uint32_t type = 0;
		for(type = 0; type < allocator->properties.type_count; type++)
		{
			int usable = 0;
			if(0u == (request->type_bits & (1u << type)) || 0u != (exclude_mask & (1u << type)))
				continue;
			const int score = type_score(allocator, request, type, strict, &usable);
			if(!usable)
				continue;
			// Strictly better only: the lowest index wins ties / à égalité, le plus petit indice
			if(!found || score > best_score)
			{
				found = 1;
				best_score = score;
				best = type;
			}
		}
		if(found)
		{
			*type_index = best;
			return 1;
		}
		// Only GPU_ONLY relaxes (no device-local type in type_bits) / seul GPU_ONLY se relâche
		if(GPU_INTENT_GPU_ONLY != request->intent)
			return 0;
	}
	return 0;
}

uint64_t gpu_alloc_block_target(const gpu_allocator* allocator, uint32_t heap_index)
{
	const engine_tuning* tuning = &(allocator->tuning);
	const uint64_t heap_size = allocator->properties.heap_size[heap_index];
	const uint32_t divisor = (0u != tuning->gpu_block_target_heap_divisor) ? tuning->gpu_block_target_heap_divisor : 1u;
	uint64_t target = (heap_size >= tuning->gpu_block_large_heap_min) ? tuning->gpu_block_target_large_heap : heap_size / divisor;
	if(0u != allocator->properties.max_allocation_size && target > allocator->properties.max_allocation_size)
		target = allocator->properties.max_allocation_size;
	if(target > heap_size)
		target = heap_size;
	return max_u64(target, 1u);
}

uint64_t gpu_alloc_block_size(const gpu_allocator* allocator, uint32_t pool_index, uint32_t heap_index, uint64_t request_size)
{
	const gpu_pool* pool = &(allocator->pools[pool_index]);
	const uint64_t target = gpu_alloc_block_target(allocator, heap_index);
	const uint32_t first_divisor = (0u != allocator->tuning.gpu_block_first_divisor) ? allocator->tuning.gpu_block_first_divisor : 1u;
	uint64_t size = (0u != pool->next_block_size) ? pool->next_block_size : max_u64(target / first_divisor, 1u);
	if(size > target)
		size = target;
	while(size < request_size)
	{
		if(size > UINT64_MAX / 2u)
		{
			size = request_size;
			break;
		}
		size *= 2u;
	}
	uint64_t limit = allocator->properties.heap_size[heap_index];
	if(0u != allocator->properties.max_allocation_size && allocator->properties.max_allocation_size < limit)
		limit = allocator->properties.max_allocation_size;
	if(size > limit)
		size = max_u64(request_size, limit);
	return size;
}

uint64_t gpu_alloc_heap_budget(const gpu_allocator* allocator, uint32_t heap_index)
{
	// VK_EXT_memory_budget is not used yet (DESIGN-0003 A.5): unknown
	(void)allocator;
	(void)heap_index;
	return 0u;
}

/* ------------------------------------------------------------------ */
/* Blocks                                                              */
/* ------------------------------------------------------------------ */

static uint32_t limit_reached(const gpu_allocator* allocator)
{
	return 0u != allocator->properties.max_allocation_count
	       && allocator->device_allocations >= allocator->properties.max_allocation_count;
}

/** Bytes of a block's node array. */
static size_t ranges_bytes(uint32_t capacity)
{
	return (size_t)capacity * sizeof(gpu_range);
}

/**
 * Create a block of size bytes for pool_index (type, category): host
 * metadata first, then the driver allocation and the mapping, then the block
 * is published. Nothing changes on failure.
 */
static gpu_alloc_result create_block(gpu_allocator* allocator, uint32_t pool_index, uint32_t type, gpu_memory_category category,
                                     uint64_t size, const gpu_dedicated_target* dedicated, gpu_block** out)
{
	gpu_pool* pool = &(allocator->pools[pool_index]);
	engine_memory* memory = allocator->memory;
	const size_t alignment = ENGINE_MEMORY_DEFAULT_ALIGNMENT;
	gpu_block** directory = NULL;
	uint32_t directory_capacity = pool->capacity;
	uint64_t handle = 0;
	void* mapped = NULL;
	if(limit_reached(allocator))
		return GPU_ALLOC_COUNT_LIMIT;

	// 1. host metadata / métadonnées hôtes
	gpu_block* block = (gpu_block*)engine_memory_alloc(memory, MEMORY_CATEGORY_HOST, sizeof(gpu_block), alignment);
	if(NULL == block)
		return GPU_ALLOC_HOST_OOM;
	memset(block, 0, sizeof(*block));
	uint32_t capacity = allocator->tuning.gpu_block_ranges_initial;
	if(NULL != dedicated)
		capacity = 1u;
	else if(capacity < GPU_BLOCK_MIN_RANGES)
		capacity = GPU_BLOCK_MIN_RANGES;
	block->ranges = (gpu_range*)engine_memory_alloc(memory, MEMORY_CATEGORY_HOST, ranges_bytes(capacity), alignment);
	if(NULL == block->ranges)
	{
		engine_memory_free(memory, MEMORY_CATEGORY_HOST, block, sizeof(gpu_block), alignment);
		return GPU_ALLOC_HOST_OOM;
	}
	if(pool->count == pool->capacity)
	{
		directory_capacity = (0u == pool->capacity) ? 4u : pool->capacity * 2u;
		directory = (gpu_block**)engine_memory_alloc(memory, MEMORY_CATEGORY_HOST, (size_t)directory_capacity * sizeof(gpu_block*), alignment);
		if(NULL == directory)
		{
			engine_memory_free(memory, MEMORY_CATEGORY_HOST, block->ranges, ranges_bytes(capacity), alignment);
			engine_memory_free(memory, MEMORY_CATEGORY_HOST, block, sizeof(gpu_block), alignment);
			return GPU_ALLOC_HOST_OOM;
		}
	}

	// 2. driver: allocate, then map host-visible memory once / allocation puis mappage unique
	gpu_alloc_result result = allocator->backend.allocate(allocator->backend.user, type, size, dedicated, &handle);
	if(GPU_ALLOC_OK == result && 0u != (allocator->properties.type_flags[type] & GPU_MEMORY_HOST_VISIBLE))
	{
		result = allocator->backend.map(allocator->backend.user, handle, &mapped);
		if(GPU_ALLOC_OK != result)
			allocator->backend.free(allocator->backend.user, handle);
	}
	if(GPU_ALLOC_OK != result)
	{
		if(NULL != directory)
			engine_memory_free(memory, MEMORY_CATEGORY_HOST, directory, (size_t)directory_capacity * sizeof(gpu_block*), alignment);
		engine_memory_free(memory, MEMORY_CATEGORY_HOST, block->ranges, ranges_bytes(capacity), alignment);
		engine_memory_free(memory, MEMORY_CATEGORY_HOST, block, sizeof(gpu_block), alignment);
		return GPU_ALLOC_DRIVER_OOM;
	}

	// 3. publish: nothing can fail any more / publication : plus aucun échec possible
	if(NULL != directory)
	{
		if(0u < pool->count)
			memcpy(directory, pool->blocks, (size_t)pool->count * sizeof(gpu_block*));
		if(NULL != pool->blocks)
			engine_memory_free(memory, MEMORY_CATEGORY_HOST, pool->blocks, (size_t)pool->capacity * sizeof(gpu_block*), alignment);
		pool->blocks = directory;
		pool->capacity = directory_capacity;
	}
	block->memory = handle;
	block->size = size;
	block->mapped = (unsigned char*)mapped;
	block->range_capacity = capacity;
	block->range_high = 1u;
	block->free_nodes = GPU_RANGE_NONE;
	block->first = 0u;
	block->ranges[0].offset = 0u;
	block->ranges[0].size = size;
	block->ranges[0].previous = GPU_RANGE_NONE;
	block->ranges[0].next = GPU_RANGE_NONE;
	block->ranges[0].free = 1u;
	block->pool = pool_index;
	block->type_index = type;
	block->category = (uint8_t)category;
	block->dedicated = (uint8_t)(NULL != dedicated);
	block->slot = pool->count;
	pool->blocks[pool->count++] = block;

	gpu_physical_stats* stats = &(allocator->physical[category]);
	const uint32_t heap = allocator->properties.type_heap[type];
	stat_add(&(stats->committed), &(stats->committed_peak), size);
	stat_add(&(allocator->heap[heap].committed), &(allocator->heap[heap].committed_peak), size);
	if(block->dedicated)
		stats->dedicated_count++;
	else
		stats->block_count++;
	allocator->device_allocations++;
	allocator->driver_allocations++;
	*out = block;
	return GPU_ALLOC_OK;
}

/** Unpublish and release a block (driver memory, nodes, struct). Never allocates. */
static void destroy_block(gpu_allocator* allocator, gpu_block* block)
{
	gpu_pool* pool = &(allocator->pools[block->pool]);
	const size_t alignment = ENGINE_MEMORY_DEFAULT_ALIGNMENT;
	gpu_physical_stats* stats = &(allocator->physical[block->category]);
	const uint32_t heap = allocator->properties.type_heap[block->type_index];

	gpu_block* last = pool->blocks[--pool->count];
	pool->blocks[block->slot] = last;
	last->slot = block->slot;
	pool->blocks[pool->count] = NULL;

	allocator->backend.free(allocator->backend.user, block->memory);
	stats->committed -= block->size;
	stats->used -= block->used;
	allocator->heap[heap].committed -= block->size;
	if(block->dedicated)
		stats->dedicated_count--;
	else
		stats->block_count--;
	allocator->device_allocations--;
	engine_memory_free(allocator->memory, MEMORY_CATEGORY_HOST, block->ranges, ranges_bytes(block->range_capacity), alignment);
	engine_memory_free(allocator->memory, MEMORY_CATEGORY_HOST, block, sizeof(gpu_block), alignment);
}

/** Empty sub-allocated blocks of a pool. */
static uint32_t pool_empty_blocks(const gpu_pool* pool)
{
	uint32_t i = 0;
	uint32_t empty = 0;
	for(i = 0; i < pool->count; i++)
	{
		if(!pool->blocks[i]->dedicated && 0u == pool->blocks[i]->live)
			empty++;
	}
	return empty;
}

/* ------------------------------------------------------------------ */
/* Range nodes                                                         */
/* ------------------------------------------------------------------ */

static uint32_t nodes_available(const gpu_block* block)
{
	return (block->range_capacity - block->range_high) + block->free_node_count;
}

static uint32_t take_node(gpu_block* block)
{
	if(GPU_RANGE_NONE != block->free_nodes)
	{
		const uint32_t node = block->free_nodes;
		block->free_nodes = block->ranges[node].next;
		block->free_node_count--;
		return node;
	}
	return block->range_high++;
}

static void release_node(gpu_block* block, uint32_t node)
{
	block->ranges[node].free = 0u;
	block->ranges[node].size = 0u;
	block->ranges[node].previous = GPU_RANGE_NONE;
	block->ranges[node].next = block->free_nodes;
	block->free_nodes = node;
	block->free_node_count++;
}

/** Make room for needed more nodes (new array + copy, no realloc). Nothing changes on failure. */
static gpu_alloc_result reserve_nodes(gpu_allocator* allocator, gpu_block* block, uint32_t needed)
{
	const size_t alignment = ENGINE_MEMORY_DEFAULT_ALIGNMENT;
	if(nodes_available(block) >= needed)
		return GPU_ALLOC_OK;
	uint32_t capacity = block->range_capacity * 2u;
	if(capacity < block->range_high + needed)
		capacity = block->range_high + needed;
	gpu_range* ranges = (gpu_range*)engine_memory_alloc(allocator->memory, MEMORY_CATEGORY_HOST, ranges_bytes(capacity), alignment);
	if(NULL == ranges)
		return GPU_ALLOC_HOST_OOM;
	memcpy(ranges, block->ranges, ranges_bytes(block->range_high));
	engine_memory_free(allocator->memory, MEMORY_CATEGORY_HOST, block->ranges, ranges_bytes(block->range_capacity), alignment);
	block->ranges = ranges;
	block->range_capacity = capacity;
	return GPU_ALLOC_OK;
}

/* ------------------------------------------------------------------ */
/* Sub-allocation                                                      */
/* ------------------------------------------------------------------ */

/** Aligned start of size bytes in free range node, or UINT64_MAX when it does not fit. */
static uint64_t fit_offset(const gpu_range* node, uint64_t size, uint64_t alignment)
{
	const uint64_t aligned = align_up(node->offset, alignment);
	const uint64_t end = node->offset + node->size;
	if(UINT64_MAX == aligned || aligned > end || end - aligned < size)
		return UINT64_MAX;
	return aligned;
}

/** Take size bytes at alignment in free range index of block (capacity ensured first). */
static gpu_alloc_result carve(gpu_allocator* allocator, gpu_block* block, uint32_t index, uint64_t size, uint64_t alignment,
                              gpu_allocation* out)
{
	const uint64_t aligned = fit_offset(&(block->ranges[index]), size, alignment);
	const uint64_t front = aligned - block->ranges[index].offset;
	const uint64_t back = block->ranges[index].offset + block->ranges[index].size - aligned - size;
	const uint32_t needed = (uint32_t)(0u < front) + (uint32_t)(0u < back);
	gpu_alloc_result result = reserve_nodes(allocator, block, needed);
	if(GPU_ALLOC_OK != result)
		return result;
	gpu_range* ranges = block->ranges; // stable from here / stable désormais
	if(0u < front)
	{
		const uint32_t node = take_node(block);
		ranges[node].offset = ranges[index].offset;
		ranges[node].size = front;
		ranges[node].previous = ranges[index].previous;
		ranges[node].next = index;
		ranges[node].free = 1u;
		if(GPU_RANGE_NONE != ranges[index].previous)
			ranges[ranges[index].previous].next = node;
		else
			block->first = node;
		ranges[index].previous = node;
		ranges[index].offset = aligned;
		ranges[index].size -= front;
	}
	if(0u < back)
	{
		const uint32_t node = take_node(block);
		ranges[node].offset = aligned + size;
		ranges[node].size = back;
		ranges[node].previous = index;
		ranges[node].next = ranges[index].next;
		ranges[node].free = 1u;
		if(GPU_RANGE_NONE != ranges[index].next)
			ranges[ranges[index].next].previous = node;
		ranges[index].next = node;
		ranges[index].size = size;
	}
	ranges[index].free = 0u;
	block->live++;
	block->used += size;
	gpu_physical_stats* stats = &(allocator->physical[block->category]);
	stat_add(&(stats->used), &(stats->used_peak), size);

	out->memory = block->memory;
	out->offset = aligned;
	out->size = size;
	out->mapped = (NULL != block->mapped) ? (void*)(block->mapped + aligned) : NULL;
	out->block = block;
	out->range = index;
	out->type_index = block->type_index;
	out->category = block->category;
	out->dedicated = block->dedicated;
	return GPU_ALLOC_OK;
}

/**
 * Best fit among the free ranges of the pool's sub-allocated blocks.
 * @return 1 when a range was found (*result = carve status), 0 otherwise.
 */
static int fit_existing(gpu_allocator* allocator, gpu_pool* pool, uint64_t size, uint64_t alignment, gpu_allocation* out,
                        gpu_alloc_result* result)
{
	gpu_block* best_block = NULL;
	uint32_t best_range = GPU_RANGE_NONE;
	uint64_t best_size = UINT64_MAX;
	uint32_t i = 0;
	for(i = 0; i < pool->count; i++)
	{
		gpu_block* block = pool->blocks[i];
		uint32_t range = 0;
		if(block->dedicated)
			continue;
		for(range = block->first; GPU_RANGE_NONE != range; range = block->ranges[range].next)
		{
			const gpu_range* node = &(block->ranges[range]);
			if(!node->free || UINT64_MAX == fit_offset(node, size, alignment))
				continue;
			if(NULL == best_block || node->size < best_size)
			{
				best_block = block;
				best_range = range;
				best_size = node->size;
			}
		}
	}
	if(NULL == best_block)
		return 0;
	*result = carve(allocator, best_block, best_range, size, alignment, out);
	return 1;
}

/** An exact-size allocation of its own. */
static gpu_alloc_result allocate_dedicated(gpu_allocator* allocator, const gpu_memory_request* request, uint32_t type,
                                           gpu_allocation* out, uint64_t* physical)
{
	gpu_block* block = NULL;
	const uint32_t pool_index = gpu_alloc_pool_index(type, request->category, request->kind);
	*physical = request->size;
	gpu_alloc_result result = create_block(allocator, pool_index, type, request->category, request->size, &(request->dedicated), &block);
	if(GPU_ALLOC_OK != result)
		return result;
	// One node, whole block, offset 0: carving cannot fail / un nœud, tout le bloc
	return carve(allocator, block, block->first, request->size, 1u, out);
}

/** Allocate request in memory type `type`. */
static gpu_alloc_result allocate_in_type(gpu_allocator* allocator, const gpu_memory_request* request, uint64_t alignment,
                                         uint32_t type, gpu_allocation* out, uint64_t* physical)
{
	const uint32_t pool_index = gpu_alloc_pool_index(type, request->category, request->kind);
	gpu_pool* pool = &(allocator->pools[pool_index]);
	const uint32_t heap = allocator->properties.type_heap[type];
	const uint64_t target = gpu_alloc_block_target(allocator, heap);
	const uint32_t divisor = (0u != allocator->tuning.gpu_dedicated_threshold_div) ? allocator->tuning.gpu_dedicated_threshold_div : 1u;
	const uint64_t threshold = target / divisor;
	const uint32_t limit = allocator->properties.max_allocation_count;
	const int soft = 0u != limit
	                 && (uint64_t)allocator->device_allocations * 100u >= (uint64_t)limit * allocator->tuning.gpu_alloc_count_soft_percent;
	const int dedicated = request->requires_dedicated
	                      || ((request->prefers_dedicated || request->size > threshold) && !soft);
	gpu_alloc_result result = GPU_ALLOC_OK;
	gpu_block* block = NULL;

	if(dedicated)
		return allocate_dedicated(allocator, request, type, out, physical);
	if(fit_existing(allocator, pool, request->size, alignment, out, &result))
		return result;

	// New block, halved on driver refusal down to the request, then exact dedicated
	// Nouveau bloc, divisé par deux si le driver refuse, puis dédiée de taille exacte
	uint64_t size = gpu_alloc_block_size(allocator, pool_index, heap, request->size);
	for(;;)
	{
		*physical = size;
		result = create_block(allocator, pool_index, type, request->category, size, NULL, &block);
		if(GPU_ALLOC_OK == result || GPU_ALLOC_DRIVER_OOM != result || size <= request->size)
			break;
		size = max_u64(size / 2u, request->size);
	}
	if(GPU_ALLOC_HOST_OOM == result || GPU_ALLOC_COUNT_LIMIT == result)
		return result;
	if(GPU_ALLOC_OK != result)
		return allocate_dedicated(allocator, request, type, out, physical);
	result = carve(allocator, block, block->first, request->size, alignment, out);
	if(GPU_ALLOC_OK != result)
	{
		destroy_block(allocator, block); // never happens (capacity >= 3) / n'arrive pas
		return result;
	}
	// Growth: the next block of the pool doubles up to the target / croissance jusqu'à la cible
	const uint64_t grown = (size <= target / 2u) ? size * 2u : target;
	if(grown > pool->next_block_size)
		pool->next_block_size = grown;
	return GPU_ALLOC_OK;
}

gpu_alloc_result gpu_alloc_allocate(gpu_allocator* allocator, const gpu_memory_request* request, gpu_allocation* out)
{
	uint32_t exclude = 0;
	uint32_t type = 0;
	uint64_t physical = 0;
	uint32_t heap = 0;
	gpu_alloc_result result = GPU_ALLOC_NO_MEMORY_TYPE;
	memset(out, 0, sizeof(*out));
	const uint64_t alignment = (0u == request->alignment) ? 1u : request->alignment;
	if(0u == request->size || 0u != (alignment & (alignment - 1u)) || (uint32_t)request->intent >= (uint32_t)GPU_INTENT_COUNT
		|| (uint32_t)request->kind >= (uint32_t)GPU_KIND_COUNT || (uint32_t)request->category >= (uint32_t)GPU_CATEGORY_COUNT)
	{
		allocator->last_failure.reason = GPU_ALLOC_INVALID;
		allocator->last_failure.heap_index = 0;
		allocator->last_failure.physical_requested = 0;
		return GPU_ALLOC_INVALID;
	}
	// A memory type refused by its heap is excluded, the next best one is tried
	// Un type refusé par son heap est exclu, le meilleur suivant est essayé
	while(gpu_alloc_choose_type(allocator, request, exclude, &type))
	{
		heap = allocator->properties.type_heap[type];
		if(0u != allocator->properties.max_allocation_size && request->size > allocator->properties.max_allocation_size)
		{
			physical = request->size;
			result = GPU_ALLOC_DRIVER_OOM;
		}
		else
			result = allocate_in_type(allocator, request, alignment, type, out, &physical);
		if(GPU_ALLOC_DRIVER_OOM != result)
			break;
		exclude |= 1u << type;
	}
	if(GPU_ALLOC_OK != result)
	{
		memset(out, 0, sizeof(*out));
		allocator->last_failure.reason = result;
		allocator->last_failure.heap_index = heap;
		allocator->last_failure.physical_requested = physical;
	}
	return result;
}

void gpu_alloc_free(gpu_allocator* allocator, gpu_allocation* allocation)
{
	if(NULL == allocation || NULL == allocation->block)
		return;
	gpu_block* block = allocation->block;
	gpu_range* ranges = block->ranges;
	const uint32_t index = allocation->range;
	ranges[index].free = 1u;
	block->live--;
	block->used -= allocation->size;
	allocator->physical[block->category].used -= allocation->size;

	// Coalesce with the free neighbours, O(1), nodes recycled (no allocation)
	// Fusion avec les voisines libres, O(1), nœuds recyclés (aucune allocation)
	const uint32_t next = ranges[index].next;
	if(GPU_RANGE_NONE != next && ranges[next].free)
	{
		ranges[index].size += ranges[next].size;
		ranges[index].next = ranges[next].next;
		if(GPU_RANGE_NONE != ranges[index].next)
			ranges[ranges[index].next].previous = index;
		release_node(block, next);
	}
	const uint32_t previous = ranges[index].previous;
	if(GPU_RANGE_NONE != previous && ranges[previous].free)
	{
		ranges[previous].size += ranges[index].size;
		ranges[previous].next = ranges[index].next;
		if(GPU_RANGE_NONE != ranges[index].next)
			ranges[ranges[index].next].previous = previous;
		release_node(block, index);
	}
	memset(allocation, 0, sizeof(*allocation));
	if(0u != block->live)
		return;
	if(block->dedicated || pool_empty_blocks(&(allocator->pools[block->pool])) > allocator->tuning.gpu_empty_blocks_kept)
		destroy_block(allocator, block);
}

uint32_t gpu_alloc_trim(gpu_allocator* allocator)
{
	uint32_t freed = 0;
	uint32_t p = 0;
	for(p = 0; p < GPU_ALLOC_POOL_COUNT; p++)
	{
		gpu_pool* pool = &(allocator->pools[p]);
		uint32_t i = pool->count;
		while(0u < i)
		{
			gpu_block* block = pool->blocks[--i];
			if(!block->dedicated && 0u == block->live)
			{
				destroy_block(allocator, block);
				freed++;
			}
		}
	}
	return freed;
}

uint32_t gpu_alloc_destroy(gpu_allocator* allocator)
{
	uint32_t live = 0;
	uint32_t p = 0;
	for(p = 0; p < GPU_ALLOC_POOL_COUNT; p++)
	{
		gpu_pool* pool = &(allocator->pools[p]);
		while(0u < pool->count)
		{
			gpu_block* block = pool->blocks[pool->count - 1u];
			live += block->live;
			destroy_block(allocator, block);
		}
		if(NULL != pool->blocks)
			engine_memory_free(allocator->memory, MEMORY_CATEGORY_HOST, pool->blocks, (size_t)pool->capacity * sizeof(gpu_block*),
			                   ENGINE_MEMORY_DEFAULT_ALIGNMENT);
		memset(pool, 0, sizeof(*pool));
	}
	return live;
}
