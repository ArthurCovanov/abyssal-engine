/**
 * @file    037_test_gpu_alloc.c
 * @brief   Unit tests of the engine GPU memory allocator, pure logic
 *          (rendering/gpu_memory/gpu_alloc.h), on a SIMULATED backend.
 *
 * @details No GPU, no Vulkan header: hand-written memory properties of a
 *          discrete GPU (small BAR), an integrated GPU (UMA) and a ReBAR GPU,
 *          a simulated driver (live allocations, per-heap capacity, refusals,
 *          failure injection at the N-th allocate / map call) and a counting
 *          host allocator (failure injection at the N-th call). Covers:
 *          memory type choice per intent and type_bits; best fit; coalescing
 *          for every release order of a full block; alignment padding reuse;
 *          block growth (first block = target / divisor, doubling up to the
 *          target) with blocks of different sizes in one pool, for several
 *          tunings; empty-block hysteresis and trim; dedicated allocations
 *          (required, preferred, above the threshold); the allocation count
 *          limit (soft threshold and hard limit); halving on driver refusal,
 *          then exact dedicated, then the next memory type; failure injection
 *          at EVERY backend call and EVERY host allocation of a scenario
 *          (nothing changes on failure, structural invariants hold, final
 *          balance 0 block / 0 byte); physical metrics (committed >= used,
 *          peaks, per category, per heap) consistent with the logical sum of
 *          the requests; free never allocates.
 *
 * @par Français
 *          Tests purs de l'allocateur GPU sur un backend simulé (GPU discret,
 *          UMA, ReBAR) : choix du type, best-fit, fusion, croissance des
 *          blocs, dédiées, limite d'allocations, injection d'échecs, bilan nul.
 *
 * @note    Abyssal Engine
 */

#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "core/engine_tuning.h"
#include "memory/allocator.h"
#include "rendering/gpu_memory/gpu_alloc.h"

#define CHECK(cond, msg) do { if(!(cond)) { fprintf(stderr, "  FAIL %s (%s:%d)\n", msg, __FILE__, __LINE__); (*failures)++; } } while(0)

#define KIB 1024ull
#define MIB (1024ull * 1024ull)
#define GIB (1024ull * 1024ull * 1024ull)

/* ------------------------------------------------------------------ */
/* Counting host allocator                                             */
/* ------------------------------------------------------------------ */

typedef struct test_allocator
{
	unsigned calls;
	unsigned fail_at;      /**< The fail_at-th call returns NULL (0 = never). */
	unsigned live_blocks;
	size_t live_bytes;
} test_allocator;

static void* test_allocate(void* user, size_t size, size_t alignment)
{
	test_allocator* allocator = (test_allocator*)user;
	allocator->calls++;
	if(allocator->calls == allocator->fail_at || alignment > _Alignof(max_align_t))
		return NULL;
	void* pointer = malloc(size);
	if(NULL != pointer)
	{
		allocator->live_blocks++;
		allocator->live_bytes += size;
	}
	return pointer;
}

static void test_release(void* user, void* pointer, size_t size, size_t alignment)
{
	test_allocator* allocator = (test_allocator*)user;
	(void)alignment;
	allocator->live_blocks--;
	allocator->live_bytes -= size;
	free(pointer);
}

/* ------------------------------------------------------------------ */
/* Simulated driver                                                    */
/* ------------------------------------------------------------------ */

#define SIM_MAX_MEMORY 4096u

typedef struct sim_memory
{
	uint64_t handle;
	uint64_t size;
	uint32_t type;
	uint8_t dedicated;
	uint8_t live;
	uint8_t mapped;
} sim_memory;

typedef struct sim_driver
{
	const gpu_memory_properties* properties;
	sim_memory memory[SIM_MAX_MEMORY];
	uint32_t count;              /**< Entries used (live or freed). */
	uint32_t live;
	uint64_t heap_used[GPU_MEMORY_MAX_HEAPS];
	uint32_t allocate_calls, map_calls, free_calls;
	uint32_t fail_allocate_at;   /**< The N-th allocate call fails (0 = never). */
	uint32_t fail_map_at;        /**< The N-th map call fails (0 = never). */
	uint64_t refuse_above;       /**< Allocations above this size fail (0 = no limit). */
	uint32_t refuse_type_mask;   /**< Every allocation of these types fails. */
	uint64_t last_sizes[64];     /**< Sizes asked, in order (first 64). */
	uint32_t dedicated_calls;    /**< Allocations with a dedicated target. */
	uint64_t last_dedicated_buffer;
} sim_driver;

static sim_memory* sim_find(sim_driver* driver, uint64_t handle)
{
	if(0u == handle || handle > driver->count)
		return NULL;
	return &(driver->memory[handle - 1u]);
}

static gpu_alloc_result sim_allocate(void* user, uint32_t type, uint64_t size, const gpu_dedicated_target* dedicated, uint64_t* memory)
{
	sim_driver* driver = (sim_driver*)user;
	const uint32_t heap = driver->properties->type_heap[type];
	driver->allocate_calls++;
	if(driver->allocate_calls <= 64u)
		driver->last_sizes[driver->allocate_calls - 1u] = size;
	if(driver->allocate_calls == driver->fail_allocate_at)
		return GPU_ALLOC_DRIVER_OOM;
	if((0u != driver->refuse_above && size > driver->refuse_above) || 0u != (driver->refuse_type_mask & (1u << type)))
		return GPU_ALLOC_DRIVER_OOM;
	if(driver->heap_used[heap] + size > driver->properties->heap_size[heap] || driver->count >= SIM_MAX_MEMORY)
		return GPU_ALLOC_DRIVER_OOM;
	sim_memory* entry = &(driver->memory[driver->count++]);
	entry->handle = driver->count;
	entry->size = size;
	entry->type = type;
	entry->dedicated = (uint8_t)(NULL != dedicated);
	entry->live = 1;
	entry->mapped = 0;
	if(NULL != dedicated)
	{
		driver->dedicated_calls++;
		driver->last_dedicated_buffer = dedicated->buffer;
	}
	driver->heap_used[heap] += size;
	driver->live++;
	*memory = entry->handle;
	return GPU_ALLOC_OK;
}

static void sim_free(void* user, uint64_t memory)
{
	sim_driver* driver = (sim_driver*)user;
	sim_memory* entry = sim_find(driver, memory);
	driver->free_calls++;
	if(NULL == entry || !entry->live)
		return;
	entry->live = 0;
	driver->live--;
	driver->heap_used[driver->properties->type_heap[entry->type]] -= entry->size;
}

/** Fake persistent mapping: distinct, never dereferenced (compared as integers). */
static gpu_alloc_result sim_map(void* user, uint64_t memory, void** pointer)
{
	sim_driver* driver = (sim_driver*)user;
	sim_memory* entry = sim_find(driver, memory);
	driver->map_calls++;
	if(driver->map_calls == driver->fail_map_at || NULL == entry)
		return GPU_ALLOC_DRIVER_OOM;
	entry->mapped = 1;
	*pointer = (void*)(uintptr_t)(memory << 40);
	return GPU_ALLOC_OK;
}

/* ------------------------------------------------------------------ */
/* Simulated devices                                                   */
/* ------------------------------------------------------------------ */

enum
{
	T_DL = GPU_MEMORY_DEVICE_LOCAL,
	T_HV = GPU_MEMORY_HOST_VISIBLE | GPU_MEMORY_HOST_COHERENT,
	T_HVC = GPU_MEMORY_HOST_VISIBLE | GPU_MEMORY_HOST_COHERENT | GPU_MEMORY_HOST_CACHED,
	T_PROTECTED = 0x20u,
	T_LAZY = 0x10u
};

static void add_heap(gpu_memory_properties* p, uint64_t size, uint32_t flags)
{
	p->heap_size[p->heap_count] = size;
	p->heap_flags[p->heap_count] = flags;
	p->heap_count++;
}

static void add_type(gpu_memory_properties* p, uint32_t flags, uint32_t heap)
{
	p->type_flags[p->type_count] = flags;
	p->type_heap[p->type_count] = heap;
	p->type_count++;
}

/** Discrete GPU with a small BAR window: 0 DL(VRAM) 1 HV 2 HV|CACHED 3 DL|HV(BAR) 4 DL|PROTECTED 5 DL|LAZY. */
static gpu_memory_properties props_discrete(void)
{
	gpu_memory_properties p;
	memset(&p, 0, sizeof(p));
	add_heap(&p, 8u * GIB, GPU_HEAP_DEVICE_LOCAL);
	add_heap(&p, 16u * GIB, 0u);
	add_heap(&p, 256u * MIB, GPU_HEAP_DEVICE_LOCAL);
	add_type(&p, T_DL, 0);
	add_type(&p, T_HV, 1);
	add_type(&p, T_HVC, 1);
	add_type(&p, T_DL | T_HV, 2);
	add_type(&p, T_DL | T_PROTECTED, 0);
	add_type(&p, T_DL | T_LAZY, 0);
	p.max_allocation_count = 4096u;
	p.max_allocation_size = 4u * GIB;
	return p;
}

/** Integrated GPU (UMA): one device-local heap, every type device local. 0 DL 1 DL|HV 2 DL|HV|CACHED. */
static gpu_memory_properties props_uma(void)
{
	gpu_memory_properties p;
	memset(&p, 0, sizeof(p));
	add_heap(&p, 8u * GIB, GPU_HEAP_DEVICE_LOCAL);
	add_type(&p, T_DL, 0);
	add_type(&p, T_DL | T_HV, 0);
	add_type(&p, T_DL | T_HVC, 0);
	p.max_allocation_count = 4096u;
	p.max_allocation_size = 2u * GIB;
	p.integrated = 1;
	return p;
}

/** Discrete GPU with resizable BAR: 0 DL 1 DL|HV (whole VRAM) 2 HV 3 HV|CACHED. */
static gpu_memory_properties props_rebar(void)
{
	gpu_memory_properties p;
	memset(&p, 0, sizeof(p));
	add_heap(&p, 8u * GIB, GPU_HEAP_DEVICE_LOCAL);
	add_heap(&p, 16u * GIB, 0u);
	add_type(&p, T_DL, 0);
	add_type(&p, T_DL | T_HV, 0);
	add_type(&p, T_HV, 1);
	add_type(&p, T_HVC, 1);
	p.max_allocation_count = 4096u;
	p.max_allocation_size = 4u * GIB;
	return p;
}

/** Small device: heap0 DL (heap_size), heap1 host; 0 DL, 1 HV. Small blocks to exercise the logic. */
static gpu_memory_properties props_small(uint64_t heap_size)
{
	gpu_memory_properties p;
	memset(&p, 0, sizeof(p));
	add_heap(&p, heap_size, GPU_HEAP_DEVICE_LOCAL);
	add_heap(&p, heap_size, 0u);
	add_type(&p, T_DL, 0);
	add_type(&p, T_HV, 1);
	p.max_allocation_count = 4096u;
	return p;
}

/* ------------------------------------------------------------------ */
/* Fixture                                                             */
/* ------------------------------------------------------------------ */

typedef struct fixture
{
	test_allocator host;
	engine_memory memory;
	sim_driver driver;
	gpu_memory_properties properties;
	engine_tuning tuning;
	gpu_allocator gpu;
} fixture;

/** Fresh fixture; tuning NULL = engine defaults. */
static fixture* fixture_new(const gpu_memory_properties* properties, const engine_tuning* tuning)
{
	fixture* f = (fixture*)calloc(1u, sizeof(fixture));
	abyssal_engine_allocator hook = { &(f->host), test_allocate, test_release };
	(void)engine_memory_init(&(f->memory), &hook);
	f->properties = *properties;
	if(NULL != tuning)
		f->tuning = *tuning;
	else
		engine_tuning_defaults(&(f->tuning));
	f->driver.properties = &(f->properties);
	gpu_memory_backend backend = { &(f->driver), sim_allocate, sim_free, sim_map };
	gpu_alloc_init(&(f->gpu), &(f->memory), &(f->tuning), &(f->properties), &backend);
	return f;
}

/** Destroy the allocator; returns the live allocations it found. */
static uint32_t fixture_free(fixture* f)
{
	uint32_t live = gpu_alloc_destroy(&(f->gpu));
	free(f);
	return live;
}

/** Destroy the allocator and the fixture: 1 when nothing was live and every driver / host byte came back. */
static int fixture_balanced_free(fixture* f)
{
	const uint32_t live = gpu_alloc_destroy(&(f->gpu));
	const int balanced = 0u == live && 0u == f->driver.live && 0u == f->host.live_blocks && 0u == f->host.live_bytes
	                     && 0u == f->memory.accounting.category[MEMORY_CATEGORY_HOST].current;
	free(f);
	return balanced;
}

/** Tuning whose targets follow the heap size (no large-heap rule). */
static engine_tuning small_tuning(uint32_t heap_divisor, uint32_t first_divisor, uint32_t dedicated_div, uint32_t kept)
{
	engine_tuning t;
	engine_tuning_defaults(&t);
	t.gpu_block_large_heap_min = UINT64_MAX;
	t.gpu_block_target_heap_divisor = heap_divisor;
	t.gpu_block_first_divisor = first_divisor;
	t.gpu_dedicated_threshold_div = dedicated_div;
	t.gpu_empty_blocks_kept = kept;
	t.gpu_block_ranges_initial = 3u; // node growth exercised early / croissance des nœuds tôt
	return t;
}

static gpu_memory_request request_of(uint64_t size, uint64_t alignment, gpu_memory_intent intent, gpu_memory_category category)
{
	gpu_memory_request r;
	memset(&r, 0, sizeof(r));
	r.size = size;
	r.alignment = alignment;
	r.type_bits = 0xFFFFFFFFu;
	r.intent = intent;
	r.kind = GPU_KIND_LINEAR;
	r.category = category;
	return r;
}

/* ------------------------------------------------------------------ */
/* Structural invariants and state fingerprint                         */
/* ------------------------------------------------------------------ */

/** Every block: ranges contiguous from 0 to size, links consistent, no two free neighbours,
 *  used/live = the used ranges, node bookkeeping exact; stats = sums. @return 1 when valid. */
static int invariants_hold(const gpu_allocator* gpu)
{
	uint64_t committed[GPU_CATEGORY_COUNT] = { 0 };
	uint64_t used[GPU_CATEGORY_COUNT] = { 0 };
	uint32_t blocks[GPU_CATEGORY_COUNT] = { 0 };
	uint32_t dedicated[GPU_CATEGORY_COUNT] = { 0 };
	uint64_t heap[GPU_MEMORY_MAX_HEAPS] = { 0 };
	uint32_t device_allocations = 0;
	uint32_t p = 0, i = 0, c = 0;
	for(p = 0; p < GPU_ALLOC_POOL_COUNT; p++)
	{
		const gpu_pool* pool = &(gpu->pools[p]);
		if(pool->count > pool->capacity)
			return 0;
		for(i = 0; i < pool->count; i++)
		{
			const gpu_block* b = pool->blocks[i];
			uint64_t offset = 0, block_used = 0;
			uint32_t live = 0, nodes = 0, previous = GPU_RANGE_NONE, r = 0;
			int previous_free = 0;
			if(b->slot != i || b->pool != p)
				return 0;
			for(r = b->first; GPU_RANGE_NONE != r; r = b->ranges[r].next)
			{
				const gpu_range* node = &(b->ranges[r]);
				if(r >= b->range_high || node->offset != offset || node->previous != previous || 0u == node->size)
					return 0;
				if(node->free && previous_free)
					return 0;
				if(!node->free)
				{
					live++;
					block_used += node->size;
				}
				previous_free = node->free;
				offset += node->size;
				previous = r;
				nodes++;
			}
			if(offset != b->size || live != b->live || block_used != b->used || nodes + b->free_node_count != b->range_high)
				return 0;
			if(b->dedicated && (1u != nodes || 1u != live))
				return 0;
			committed[b->category] += b->size;
			used[b->category] += b->used;
			if(b->dedicated)
				dedicated[b->category]++;
			else
				blocks[b->category]++;
			heap[gpu->properties.type_heap[b->type_index]] += b->size;
			device_allocations++;
		}
	}
	for(c = 0; c < GPU_CATEGORY_COUNT; c++)
	{
		const gpu_physical_stats* s = &(gpu->physical[c]);
		if(s->committed != committed[c] || s->used != used[c] || s->block_count != blocks[c] || s->dedicated_count != dedicated[c]
			|| s->committed < s->used || s->committed_peak < s->committed || s->used_peak < s->used)
			return 0;
	}
	for(i = 0; i < GPU_MEMORY_MAX_HEAPS; i++)
	{
		if(gpu->heap[i].committed != heap[i] || gpu->heap[i].committed_peak < heap[i])
			return 0;
	}
	return device_allocations == gpu->device_allocations;
}

static uint64_t fnv(uint64_t hash, const void* data, size_t size)
{
	const unsigned char* bytes = (const unsigned char*)data;
	size_t i = 0;
	for(i = 0; i < size; i++)
	{
		hash ^= bytes[i];
		hash *= 1099511628211ull;
	}
	return hash;
}

/** Fingerprint of everything an allocation may change (blocks, ranges in list order, stats). */
static uint64_t fingerprint(const fixture* f)
{
	const gpu_allocator* gpu = &(f->gpu);
	uint64_t h = 14695981039346656037ull;
	uint32_t p = 0, i = 0, r = 0;
	for(p = 0; p < GPU_ALLOC_POOL_COUNT; p++)
	{
		const gpu_pool* pool = &(gpu->pools[p]);
		h = fnv(h, &(pool->count), sizeof(pool->count));
		h = fnv(h, &(pool->next_block_size), sizeof(pool->next_block_size));
		for(i = 0; i < pool->count; i++)
		{
			const gpu_block* b = pool->blocks[i];
			h = fnv(h, &(b->memory), sizeof(b->memory));
			h = fnv(h, &(b->size), sizeof(b->size));
			h = fnv(h, &(b->live), sizeof(b->live));
			h = fnv(h, &(b->used), sizeof(b->used));
			for(r = b->first; GPU_RANGE_NONE != r; r = b->ranges[r].next)
			{
				h = fnv(h, &(b->ranges[r].offset), sizeof(uint64_t));
				h = fnv(h, &(b->ranges[r].size), sizeof(uint64_t));
				h = fnv(h, &(b->ranges[r].free), 1u);
			}
		}
	}
	h = fnv(h, gpu->physical, sizeof(gpu->physical));
	h = fnv(h, gpu->heap, sizeof(gpu->heap));
	h = fnv(h, &(gpu->device_allocations), sizeof(gpu->device_allocations));
	h = fnv(h, &(f->driver.live), sizeof(f->driver.live));
	h = fnv(h, &(f->host.live_blocks), sizeof(f->host.live_blocks));
	h = fnv(h, &(f->host.live_bytes), sizeof(f->host.live_bytes));
	h = fnv(h, &(f->memory.accounting.category[MEMORY_CATEGORY_HOST].current), sizeof(uint64_t));
	h = fnv(h, &(f->memory.accounting.category[MEMORY_CATEGORY_HOST].pending), sizeof(uint64_t));
	return h;
}

/* ------------------------------------------------------------------ */
/* Memory type choice                                                  */
/* ------------------------------------------------------------------ */

static uint32_t chosen(const fixture* f, gpu_memory_intent intent, uint32_t bits, uint64_t size, int* ok)
{
	gpu_memory_request r = request_of(size, 1u, intent, GPU_CATEGORY_GPU);
	uint32_t type = 0xFFu;
	r.type_bits = bits;
	*ok = gpu_alloc_choose_type(&(f->gpu), &r, 0u, &type);
	return type;
}

static void test_type_choice(int* failures)
{
	int ok = 0;
	gpu_memory_properties p = props_discrete();
	fixture* f = fixture_new(&p, NULL);
	CHECK(0u == f->gpu.unified, "discrete: not unified");
	CHECK(0u == chosen(f, GPU_INTENT_GPU_ONLY, ~0u, 1024u, &ok) && ok, "discrete GPU_ONLY: device local only (BAR avoided)");
	CHECK(1u == chosen(f, GPU_INTENT_UPLOAD, ~0u, 1024u, &ok) && ok, "discrete UPLOAD: host coherent, uncached, not device local");
	CHECK(3u == chosen(f, GPU_INTENT_DYNAMIC, ~0u, 1024u, &ok) && ok, "discrete DYNAMIC: the 256 MiB BAR (>= bar_min)");
	CHECK(3u == chosen(f, GPU_INTENT_GPU_ONLY, (1u << 1) | (1u << 3) | (1u << 4), 1024u, &ok) && ok,
	      "GPU_ONLY without type 0 in the bits: the device-local BAR type, never the protected one");
	CHECK(1u == chosen(f, GPU_INTENT_GPU_ONLY, (1u << 1) | (1u << 2), 1024u, &ok) && ok,
	      "GPU_ONLY with only host types allowed: relaxed to the best host type");
	(void)chosen(f, GPU_INTENT_UPLOAD, (1u << 0) | (1u << 4) | (1u << 5), 1024u, &ok);
	CHECK(!ok, "UPLOAD with only device-local / protected / lazy types: no memory type");
	(void)chosen(f, GPU_INTENT_GPU_ONLY, (1u << 4) | (1u << 5), 1024u, &ok);
	CHECK(!ok, "protected and lazily allocated types are never used");
	// BAR usage threshold: 80 % of 256 MiB / seuil d'usage du BAR
	CHECK(3u == chosen(f, GPU_INTENT_DYNAMIC, ~0u, 200u * MIB, &ok) && ok, "DYNAMIC 200 MiB fits within 80 % of the BAR");
	CHECK(1u == chosen(f, GPU_INTENT_DYNAMIC, ~0u, 210u * MIB, &ok) && ok, "DYNAMIC 210 MiB above 80 % of the BAR: host memory");
	fixture_free(f);

	engine_tuning t;
	engine_tuning_defaults(&t);
	t.gpu_bar_min_heap_bytes = 512u * MIB;
	f = fixture_new(&p, &t);
	CHECK(1u == chosen(f, GPU_INTENT_DYNAMIC, ~0u, 1024u, &ok) && ok, "DYNAMIC: BAR smaller than bar_min -> host memory");
	fixture_free(f);

	p = props_uma();
	f = fixture_new(&p, NULL);
	CHECK(1u == f->gpu.unified, "UMA: unified");
	fixture_free(f);
	p.integrated = 0;
	f = fixture_new(&p, NULL);
	CHECK(1u == f->gpu.unified, "single device-local heap, not flagged integrated: unified (no separate system heap)");
	p.integrated = 1;
	fixture_free(f);
	f = fixture_new(&p, NULL);
	CHECK(1u == chosen(f, GPU_INTENT_GPU_ONLY, ~0u, 1024u, &ok) && ok, "UMA GPU_ONLY: device local AND host visible (no staging)");
	CHECK(1u == chosen(f, GPU_INTENT_UPLOAD, ~0u, 1024u, &ok) && ok, "UMA UPLOAD: host coherent uncached");
	CHECK(1u == chosen(f, GPU_INTENT_DYNAMIC, ~0u, 1024u, &ok) && ok, "UMA DYNAMIC: device local host visible");
	fixture_free(f);

	p = props_rebar();
	f = fixture_new(&p, NULL);
	CHECK(0u == f->gpu.unified, "ReBAR: not unified (the VRAM is host visible but a separate system heap exists)");
	CHECK(0u == chosen(f, GPU_INTENT_GPU_ONLY, ~0u, 1024u, &ok) && ok, "ReBAR GPU_ONLY: plain device local (not integrated)");
	CHECK(2u == chosen(f, GPU_INTENT_UPLOAD, ~0u, 1024u, &ok) && ok, "ReBAR UPLOAD: system memory");
	CHECK(1u == chosen(f, GPU_INTENT_DYNAMIC, ~0u, 1024u, &ok) && ok, "ReBAR DYNAMIC: VRAM through the resizable BAR");
	fixture_free(f);
	printf("  ok memory type choice (discrete, UMA, ReBAR)\n");
}

/* ------------------------------------------------------------------ */
/* Best fit, alignment, coalescing                                     */
/* ------------------------------------------------------------------ */

static void test_best_fit_alignment(int* failures)
{
	gpu_memory_properties p = props_small(8u * KIB);
	engine_tuning t = small_tuning(1u, 8u, 1u, 1u); // target 8 KiB, first block 1 KiB, nothing dedicated
	fixture* f = fixture_new(&p, &t);
	gpu_allocation a[6];
	gpu_memory_request r = request_of(100u, 1u, GPU_INTENT_GPU_ONLY, GPU_CATEGORY_GPU);
	const uint64_t sizes[5] = { 100u, 200u, 100u, 300u, 100u };
	uint32_t i = 0;
	int ok = 1;
	for(i = 0; i < 5u; i++)
	{
		r.size = sizes[i];
		ok = ok && GPU_ALLOC_OK == gpu_alloc_allocate(&(f->gpu), &r, &(a[i]));
	}
	CHECK(ok && 1u == f->gpu.physical[GPU_CATEGORY_GPU].block_count && 1u * KIB == a[0].block->size,
	      "five allocations in the first 1 KiB block");
	CHECK(0u == a[0].offset && 100u == a[1].offset && 300u == a[2].offset && 400u == a[3].offset && 700u == a[4].offset,
	      "first allocations are packed in order");
	gpu_alloc_free(&(f->gpu), &(a[1])); // hole of 200 at 100
	gpu_alloc_free(&(f->gpu), &(a[3])); // hole of 300 at 400; tail 224 at 800
	CHECK(invariants_hold(&(f->gpu)), "invariants after two frees");
	r.size = 150u;
	CHECK(GPU_ALLOC_OK == gpu_alloc_allocate(&(f->gpu), &r, &(a[1])) && 100u == a[1].offset,
	      "best fit: 150 bytes go to the 200-byte hole, not the 224 tail nor the 300 hole");
	r.size = 220u;
	CHECK(GPU_ALLOC_OK == gpu_alloc_allocate(&(f->gpu), &r, &(a[3])) && 800u == a[3].offset,
	      "best fit: 220 bytes go to the 224-byte tail");
	r.size = 280u;
	CHECK(GPU_ALLOC_OK == gpu_alloc_allocate(&(f->gpu), &r, &(a[5])) && 400u == a[5].offset,
	      "best fit: 280 bytes go to the 300-byte hole");
	// Alignment: 64-byte aligned request in the 50-byte gap [250, 300)? no: goes to [680, 700) no: new region
	r.size = 16u;
	r.alignment = 64u;
	gpu_allocation aligned;
	CHECK(GPU_ALLOC_OK == gpu_alloc_allocate(&(f->gpu), &r, &aligned) && 0u == aligned.offset % 64u, "aligned offset");
	CHECK(invariants_hold(&(f->gpu)), "invariants after aligned allocation (padding node kept free)");
	gpu_alloc_free(&(f->gpu), &aligned);
	gpu_alloc_free(&(f->gpu), &(a[5]));
	gpu_alloc_free(&(f->gpu), &(a[3]));
	for(i = 0; i < 5u; i++)
		gpu_alloc_free(&(f->gpu), &(a[i]));
	CHECK(invariants_hold(&(f->gpu)) && 0u == f->gpu.physical[GPU_CATEGORY_GPU].used, "everything freed");
	CHECK(1u == f->gpu.physical[GPU_CATEGORY_GPU].block_count && 1u == f->driver.live, "one empty block kept (hysteresis 1)");
	CHECK(fixture_balanced_free(f), "no live allocation at destroy");

	// Padding reuse: 1 byte, then 256-aligned, then 10 bytes go into the padding (smallest hole)
	f = fixture_new(&p, &t);
	gpu_allocation x, y, z;
	r = request_of(1u, 1u, GPU_INTENT_GPU_ONLY, GPU_CATEGORY_GPU);
	(void)gpu_alloc_allocate(&(f->gpu), &r, &x);
	r.size = 8u;
	r.alignment = 256u;
	(void)gpu_alloc_allocate(&(f->gpu), &r, &y);
	r.size = 10u;
	r.alignment = 1u;
	(void)gpu_alloc_allocate(&(f->gpu), &r, &z);
	CHECK(0u == x.offset && 256u == y.offset && 1u == z.offset, "alignment padding is a free range that best fit reuses");
	CHECK((uintptr_t)y.mapped == 0u, "device-local memory is not mapped");
	CHECK(invariants_hold(&(f->gpu)), "invariants with padding");
	gpu_alloc_free(&(f->gpu), &x);
	gpu_alloc_free(&(f->gpu), &y);
	gpu_alloc_free(&(f->gpu), &z);
	CHECK(fixture_balanced_free(f), "padding scenario balanced");
	printf("  ok best fit and alignment padding\n");
}

/** Every release order of four allocations filling a block coalesces back to one free range. */
static void test_coalescing_permutations(int* failures)
{
	static const uint32_t perms[24][4] = {
		{0,1,2,3},{0,1,3,2},{0,2,1,3},{0,2,3,1},{0,3,1,2},{0,3,2,1},{1,0,2,3},{1,0,3,2},{1,2,0,3},{1,2,3,0},{1,3,0,2},{1,3,2,0},
		{2,0,1,3},{2,0,3,1},{2,1,0,3},{2,1,3,0},{2,3,0,1},{2,3,1,0},{3,0,1,2},{3,0,2,1},{3,1,0,2},{3,1,2,0},{3,2,0,1},{3,2,1,0}
	};
	gpu_memory_properties p = props_small(8u * KIB);
	engine_tuning t = small_tuning(1u, 8u, 1u, 1u);
	uint32_t k = 0, i = 0;
	int all_ok = 1, merged = 1, no_alloc = 1;
	for(k = 0; k < 24u; k++)
	{
		fixture* f = fixture_new(&p, &t);
		gpu_allocation a[4];
		gpu_memory_request r = request_of(256u, 1u, GPU_INTENT_GPU_ONLY, GPU_CATEGORY_GPU);
		for(i = 0; i < 4u; i++)
			all_ok = all_ok && GPU_ALLOC_OK == gpu_alloc_allocate(&(f->gpu), &r, &(a[i]));
		gpu_block* block = a[0].block;
		all_ok = all_ok && 1u * KIB == block->size && 4u == block->live;
		const unsigned calls = f->host.calls;
		for(i = 0; i < 4u; i++)
		{
			gpu_alloc_free(&(f->gpu), &(a[perms[k][i]]));
			all_ok = all_ok && invariants_hold(&(f->gpu));
		}
		no_alloc = no_alloc && calls == f->host.calls;
		// Kept empty block: exactly one free range covering it / un seul intervalle libre
		merged = merged && 1u == f->gpu.physical[GPU_CATEGORY_GPU].block_count && block->ranges[block->first].free
		         && 1u * KIB == block->ranges[block->first].size && GPU_RANGE_NONE == block->ranges[block->first].next;
		all_ok = all_ok && fixture_balanced_free(f);
	}
	CHECK(all_ok, "invariants after every free of every permutation");
	CHECK(merged, "every release order coalesces back to one free range of the block");
	CHECK(no_alloc, "free never calls the host allocator");
	printf("  ok coalescing (24 release orders)\n");
}

/* ------------------------------------------------------------------ */
/* Block growth, varying sizes, hysteresis                             */
/* ------------------------------------------------------------------ */

/** One tuning: blocks start at target / first and double up to the target; a big request makes a bigger block. */
static void growth_with(int* failures, uint64_t heap, uint32_t heap_div, uint32_t first_div)
{
	gpu_memory_properties p = props_small(heap);
	engine_tuning t = small_tuning(heap_div, first_div, 1u, 1u);
	fixture* f = fixture_new(&p, &t);
	const uint64_t target = heap / heap_div;
	const uint64_t first = target / first_div;
	gpu_allocation a[16];
	uint32_t n = 0, i = 0;
	uint64_t expected = first;
	int sizes_ok = 1;
	// Each request is the whole expected block: one new block per allocation
	for(n = 0; n < 16u; n++)
	{
		gpu_memory_request r = request_of(expected, 1u, GPU_INTENT_GPU_ONLY, GPU_CATEGORY_GPU);
		if(GPU_ALLOC_OK != gpu_alloc_allocate(&(f->gpu), &r, &(a[n])))
			break;
		if(a[n].block->size != expected || a[n].dedicated)
			sizes_ok = 0;
		expected = (expected * 2u <= target) ? expected * 2u : target;
		if(f->driver.heap_used[0] + expected > heap)
		{
			n++;
			break;
		}
	}
	CHECK(sizes_ok && 2u <= n, "block sizes: target/first, then doubling, capped at the target");
	CHECK(invariants_hold(&(f->gpu)), "invariants with blocks of different sizes");
	// Best fit across blocks of different sizes: free a middle block's range, a small request lands there
	if(3u <= n)
	{
		const uint64_t middle_size = a[1].block->size;
		gpu_alloc_free(&(f->gpu), &(a[1]));
		gpu_memory_request r = request_of(middle_size / 2u, 1u, GPU_INTENT_GPU_ONLY, GPU_CATEGORY_GPU);
		CHECK(GPU_ALLOC_OK == gpu_alloc_allocate(&(f->gpu), &r, &(a[1])) && a[1].block->size == middle_size,
		      "a small request reuses the smallest free block among different sizes");
	}
	for(i = 0; i < n; i++)
		gpu_alloc_free(&(f->gpu), &(a[i]));
	CHECK(1u == f->gpu.physical[GPU_CATEGORY_GPU].block_count, "hysteresis: one empty block kept");
	CHECK(1u == gpu_alloc_trim(&(f->gpu)) && 0u == f->gpu.physical[GPU_CATEGORY_GPU].block_count && 0u == f->driver.live,
	      "trim frees the kept block");
	CHECK(fixture_balanced_free(f), "growth scenario balanced");
}

static void test_growth_and_hysteresis(int* failures)
{
	growth_with(failures, 64u * KIB, 1u, 8u);     // tiny blocks
	growth_with(failures, 64u * MIB, 8u, 8u);     // medium
	growth_with(failures, 1u * GIB, 2u, 2u);      // blocks close to the heap
	growth_with(failures, 3u * MIB + 7u, 3u, 5u); // sizes that are not powers of two

	// Big (non-dedicated) request: the new block doubles until it holds it
	gpu_memory_properties p = props_small(64u * KIB);
	engine_tuning t = small_tuning(1u, 16u, 1u, 0u); // target 64 KiB, first 4 KiB, keep no empty block
	fixture* f = fixture_new(&p, &t);
	gpu_allocation a, b;
	gpu_memory_request r = request_of(10u * KIB, 1u, GPU_INTENT_GPU_ONLY, GPU_CATEGORY_GPU);
	CHECK(GPU_ALLOC_OK == gpu_alloc_allocate(&(f->gpu), &r, &a) && 16u * KIB == a.block->size,
	      "a 10 KiB request in a pool starting at 4 KiB gets a 16 KiB block");
	r.size = 1u * KIB;
	CHECK(GPU_ALLOC_OK == gpu_alloc_allocate(&(f->gpu), &r, &b) && a.block == b.block, "the next small request fits in it");
	gpu_alloc_free(&(f->gpu), &a);
	gpu_alloc_free(&(f->gpu), &b);
	CHECK(0u == f->gpu.physical[GPU_CATEGORY_GPU].block_count && 0u == f->driver.live, "hysteresis 0: empty block freed at once");
	CHECK(fixture_balanced_free(f), "balanced");

	// Categories and kinds never share a block / catégories et genres séparés
	f = fixture_new(&p, &t);
	gpu_allocation g, s, o;
	r = request_of(1u * KIB, 1u, GPU_INTENT_UPLOAD, GPU_CATEGORY_GPU);
	(void)gpu_alloc_allocate(&(f->gpu), &r, &g);
	r.category = GPU_CATEGORY_STAGING;
	(void)gpu_alloc_allocate(&(f->gpu), &r, &s);
	r.category = GPU_CATEGORY_GPU;
	r.kind = GPU_KIND_OPTIMAL;
	(void)gpu_alloc_allocate(&(f->gpu), &r, &o);
	CHECK(g.block != s.block && g.block != o.block && s.block != o.block, "GPU / STAGING / OPTIMAL use separate blocks");
	CHECK(2u == f->gpu.physical[GPU_CATEGORY_GPU].block_count && 1u == f->gpu.physical[GPU_CATEGORY_STAGING].block_count
	      && 1u * KIB == f->gpu.physical[GPU_CATEGORY_STAGING].used && 2u * KIB == f->gpu.physical[GPU_CATEGORY_GPU].used,
	      "physical metrics per category");
	CHECK(NULL != s.mapped && (uintptr_t)s.mapped == ((uintptr_t)s.memory << 40) + s.offset, "host-visible: mapped = base + offset");
	gpu_alloc_free(&(f->gpu), &g);
	gpu_alloc_free(&(f->gpu), &s);
	gpu_alloc_free(&(f->gpu), &o);
	CHECK(fixture_balanced_free(f), "balanced");
	printf("  ok block growth (4 tunings, varying sizes), hysteresis, categories\n");
}

/* ------------------------------------------------------------------ */
/* Dedicated allocations and the allocation count limit                */
/* ------------------------------------------------------------------ */

static void test_dedicated_and_limit(int* failures)
{
	gpu_memory_properties p = props_small(64u * MIB);
	engine_tuning t = small_tuning(8u, 8u, 2u, 1u); // target 8 MiB, threshold 4 MiB
	fixture* f = fixture_new(&p, &t);
	gpu_allocation a, b, c, d;
	gpu_memory_request r = request_of(1u * KIB, 1u, GPU_INTENT_GPU_ONLY, GPU_CATEGORY_GPU);
	r.requires_dedicated = 1;
	r.dedicated.buffer = 0xB0FFu;
	CHECK(GPU_ALLOC_OK == gpu_alloc_allocate(&(f->gpu), &r, &a) && a.dedicated && 1u * KIB == a.block->size && 0u == a.offset,
	      "required dedicated: own exact-size memory");
	CHECK(1u == f->driver.dedicated_calls && 0xB0FFu == f->driver.last_dedicated_buffer, "the driver received the dedicated target");
	r.requires_dedicated = 0;
	r.prefers_dedicated = 1;
	CHECK(GPU_ALLOC_OK == gpu_alloc_allocate(&(f->gpu), &r, &b) && b.dedicated, "preferred dedicated");
	r.prefers_dedicated = 0;
	r.size = 4u * MIB + 1u;
	CHECK(GPU_ALLOC_OK == gpu_alloc_allocate(&(f->gpu), &r, &c) && c.dedicated, "above target / 2: dedicated");
	r.size = 4u * MIB;
	CHECK(GPU_ALLOC_OK == gpu_alloc_allocate(&(f->gpu), &r, &d) && !d.dedicated, "at target / 2: sub-allocated");
	CHECK(3u == f->gpu.physical[GPU_CATEGORY_GPU].dedicated_count && 1u == f->gpu.physical[GPU_CATEGORY_GPU].block_count
	      && 4u == f->gpu.device_allocations, "3 dedicated + 1 block");
	gpu_alloc_free(&(f->gpu), &a);
	CHECK(2u == f->gpu.physical[GPU_CATEGORY_GPU].dedicated_count && 3u == f->driver.live, "a dedicated allocation is freed at once");
	gpu_alloc_free(&(f->gpu), &b);
	gpu_alloc_free(&(f->gpu), &c);
	gpu_alloc_free(&(f->gpu), &d);
	CHECK(invariants_hold(&(f->gpu)) && fixture_balanced_free(f), "balanced");

	// Count limit 10, soft 90 %: preferred dedicated become sub-allocations at 9 live allocations
	p.max_allocation_count = 10u;
	f = fixture_new(&p, &t);
	gpu_allocation many[12];
	uint32_t i = 0;
	r = request_of(1u * KIB, 1u, GPU_INTENT_GPU_ONLY, GPU_CATEGORY_GPU);
	r.prefers_dedicated = 1;
	int ok = 1;
	for(i = 0; i < 9u; i++)
		ok = ok && GPU_ALLOC_OK == gpu_alloc_allocate(&(f->gpu), &r, &(many[i])) && many[i].dedicated;
	CHECK(ok && 9u == f->gpu.device_allocations, "below the soft limit: preferred dedicated");
	CHECK(GPU_ALLOC_OK == gpu_alloc_allocate(&(f->gpu), &r, &(many[9])) && !many[9].dedicated && 10u == f->gpu.device_allocations,
	      "at the soft limit: sub-allocated in a new block");
	CHECK(GPU_ALLOC_OK == gpu_alloc_allocate(&(f->gpu), &r, &(many[10])) && many[10].block == many[9].block,
	      "next one shares that block (no new VkDeviceMemory)");
	const uint64_t before = fingerprint(f);
	r.requires_dedicated = 1;
	CHECK(GPU_ALLOC_COUNT_LIMIT == gpu_alloc_allocate(&(f->gpu), &r, &(many[11])) && 0u == many[11].memory,
	      "required dedicated at the hard limit: COUNT_LIMIT");
	r.requires_dedicated = 0;
	r.size = many[9].block->size; // cannot fit the partly used block
	CHECK(GPU_ALLOC_COUNT_LIMIT == gpu_alloc_allocate(&(f->gpu), &r, &(many[11])), "no fit and no new block allowed: COUNT_LIMIT");
	CHECK(GPU_ALLOC_COUNT_LIMIT == f->gpu.last_failure.reason && 0u == f->gpu.last_failure.heap_index, "failure detail");
	CHECK(before == fingerprint(f) && invariants_hold(&(f->gpu)), "refusals change nothing");
	for(i = 0; i < 11u; i++)
		gpu_alloc_free(&(f->gpu), &(many[i]));
	CHECK(fixture_balanced_free(f), "balanced");
	printf("  ok dedicated allocations and allocation count limit\n");
}

/* ------------------------------------------------------------------ */
/* Driver refusals: halving, exact dedicated, next memory type         */
/* ------------------------------------------------------------------ */

static void test_driver_refusals(int* failures)
{
	gpu_memory_properties p = props_small(64u * MIB);
	engine_tuning t = small_tuning(1u, 1u, 1u, 1u); // first block = 64 MiB, nothing dedicated by size
	fixture* f = fixture_new(&p, &t);
	gpu_allocation a;
	gpu_memory_request r = request_of(5u * MIB, 1u, GPU_INTENT_GPU_ONLY, GPU_CATEGORY_GPU);
	f->driver.refuse_above = 12u * MIB;
	CHECK(GPU_ALLOC_OK == gpu_alloc_allocate(&(f->gpu), &r, &a) && 8u * MIB == a.block->size && !a.dedicated,
	      "refused 64 MiB block halved down to 8 MiB");
	CHECK(4u == f->driver.allocate_calls && 64u * MIB == f->driver.last_sizes[0] && 32u * MIB == f->driver.last_sizes[1]
	      && 16u * MIB == f->driver.last_sizes[2] && 8u * MIB == f->driver.last_sizes[3], "sizes tried: 64, 32, 16, 8 MiB");
	gpu_alloc_free(&(f->gpu), &a);
	CHECK(fixture_balanced_free(f), "balanced");

	f = fixture_new(&p, &t);
	f->driver.refuse_above = 5u * MIB - 1u; // even the request size refused as a block: exact dedicated refused too
	const uint64_t before = fingerprint(f);
	CHECK(GPU_ALLOC_DRIVER_OOM == gpu_alloc_allocate(&(f->gpu), &r, &a) && 0u == a.memory, "everything refused: DRIVER_OOM");
	CHECK(GPU_ALLOC_DRIVER_OOM == f->gpu.last_failure.reason && 5u * MIB == f->gpu.last_failure.physical_requested,
	      "failure detail: physical size of the last try");
	CHECK(before == fingerprint(f) && 0u == f->driver.live, "nothing kept after the refusals");
	CHECK(fixture_balanced_free(f), "balanced");

	// Halving reaches the request, then exact dedicated succeeds (driver accepts a dedicated of that size)
	f = fixture_new(&p, &t);
	f->driver.refuse_above = 5u * MIB;
	CHECK(GPU_ALLOC_OK == gpu_alloc_allocate(&(f->gpu), &r, &a) && 5u * MIB == a.block->size, "halving ends at the request size");
	gpu_alloc_free(&(f->gpu), &a);
	CHECK(fixture_balanced_free(f), "balanced");

	// The preferred type's heap refuses: the next best type is used (DYNAMIC on ReBAR -> system memory)
	gpu_memory_properties rebar = props_rebar();
	f = fixture_new(&rebar, NULL);
	f->driver.refuse_type_mask = 1u << 1;
	r = request_of(64u * KIB, 1u, GPU_INTENT_DYNAMIC, GPU_CATEGORY_GPU);
	CHECK(GPU_ALLOC_OK == gpu_alloc_allocate(&(f->gpu), &r, &a) && 2u == a.type_index && NULL != a.mapped,
	      "DYNAMIC: VRAM refused -> host-visible system memory");
	gpu_alloc_free(&(f->gpu), &a);
	CHECK(fixture_balanced_free(f), "balanced");

	// maxMemoryAllocationSize: block sizes bounded, larger requests refused without a driver call
	p = props_small(64u * MIB);
	p.max_allocation_size = 2u * MIB;
	f = fixture_new(&p, &t);
	r = request_of(1u * KIB, 1u, GPU_INTENT_GPU_ONLY, GPU_CATEGORY_GPU);
	CHECK(GPU_ALLOC_OK == gpu_alloc_allocate(&(f->gpu), &r, &a) && 2u * MIB == a.block->size, "block bounded by max_allocation_size");
	gpu_alloc_free(&(f->gpu), &a);
	const uint32_t calls = f->driver.allocate_calls;
	r.size = 2u * MIB + 1u;
	CHECK(GPU_ALLOC_DRIVER_OOM == gpu_alloc_allocate(&(f->gpu), &r, &a) && calls == f->driver.allocate_calls,
	      "request above max_allocation_size refused, no driver call");
	CHECK(fixture_balanced_free(f), "balanced");

	// Invalid requests / requêtes invalides
	f = fixture_new(&p, &t);
	r = request_of(0u, 1u, GPU_INTENT_GPU_ONLY, GPU_CATEGORY_GPU);
	CHECK(GPU_ALLOC_INVALID == gpu_alloc_allocate(&(f->gpu), &r, &a), "size 0");
	r.size = 16u;
	r.alignment = 24u;
	CHECK(GPU_ALLOC_INVALID == gpu_alloc_allocate(&(f->gpu), &r, &a), "alignment not a power of two");
	r.alignment = 16u;
	r.intent = GPU_INTENT_COUNT;
	CHECK(GPU_ALLOC_INVALID == gpu_alloc_allocate(&(f->gpu), &r, &a), "unknown intent");
	CHECK(0u == f->driver.allocate_calls && 0u == f->host.calls, "invalid requests touch nothing");
	CHECK(fixture_balanced_free(f), "balanced");
	printf("  ok driver refusals (halving, exact dedicated, next type, max size, invalid)\n");
}

/* ------------------------------------------------------------------ */
/* Failure injection at every backend call and every host allocation   */
/* ------------------------------------------------------------------ */

/** A mixed scenario: allocations of several sizes, intents and categories, some freed in between.
 *  inject: called before each allocation. Returns the number of allocations that failed. Every
 *  failure must leave the fingerprint unchanged. */
typedef struct scenario_result
{
	uint32_t failed;
	uint32_t unchanged_failures;
	uint32_t invariant_breaks;
} scenario_result;

static scenario_result run_scenario(fixture* f)
{
	static const uint64_t sizes[] = { 100u, 3000u, 64u, 9000u, 512u, 200000u, 70u, 4096u, 33u, 120000u, 1u, 5000u };
	gpu_allocation live[12];
	scenario_result result = { 0, 0, 0 };
	uint32_t i = 0;
	memset(live, 0, sizeof(live));
	for(i = 0; i < 12u; i++)
	{
		gpu_memory_request r = request_of(sizes[i], (i % 3u == 0u) ? 256u : 4u,
		                                  (gpu_memory_intent)(i % 3u), (i % 4u == 3u) ? GPU_CATEGORY_STAGING : GPU_CATEGORY_GPU);
		r.prefers_dedicated = (uint8_t)(5u == i);
		r.requires_dedicated = (uint8_t)(9u == i);
		const uint64_t before = fingerprint(f);
		if(GPU_ALLOC_OK != gpu_alloc_allocate(&(f->gpu), &r, &(live[i])))
		{
			result.failed++;
			if(before == fingerprint(f) && 0u == live[i].memory)
				result.unchanged_failures++;
		}
		if(!invariants_hold(&(f->gpu)))
			result.invariant_breaks++;
		if(2u == i % 4u)
			gpu_alloc_free(&(f->gpu), &(live[i - 1u])); // churn / renouvellement
	}
	for(i = 0; i < 12u; i++)
		gpu_alloc_free(&(f->gpu), &(live[i]));
	if(!invariants_hold(&(f->gpu)))
		result.invariant_breaks++;
	return result;
}

static void test_failure_injection(int* failures)
{
	const gpu_memory_properties devices[3] = { props_discrete(), props_uma(), props_rebar() };
	engine_tuning tunings[2];
	tunings[0] = small_tuning(1024u, 8u, 2u, 1u); // tiny targets on 8-16 GiB heaps: many blocks
	tunings[1] = small_tuning(65536u, 2u, 4u, 0u);
	uint32_t d = 0, k = 0, n = 0;
	uint32_t runs = 0, failing_runs = 0;
	int unchanged = 1, invariants = 1, balanced = 1;
	for(d = 0; d < 3u; d++)
	{
		for(k = 0; k < 2u; k++)
		{
			// Reference run: how many calls does the scenario make? / combien d'appels ?
			fixture* f = fixture_new(&(devices[d]), &(tunings[k]));
			scenario_result ok = run_scenario(f);
			const uint32_t allocate_calls = f->driver.allocate_calls;
			const uint32_t map_calls = f->driver.map_calls;
			const unsigned host_calls = f->host.calls;
			CHECK(0u == ok.failed && 0u == ok.invariant_breaks, "reference scenario succeeds");
			balanced = balanced && fixture_balanced_free(f);
			for(n = 1; n <= allocate_calls + map_calls + host_calls; n++)
			{
				f = fixture_new(&(devices[d]), &(tunings[k]));
				if(n <= allocate_calls)
					f->driver.fail_allocate_at = n;
				else if(n <= allocate_calls + map_calls)
					f->driver.fail_map_at = n - allocate_calls;
				else
					f->host.fail_at = n - allocate_calls - map_calls;
				scenario_result res = run_scenario(f);
				runs++;
				if(0u < res.failed)
					failing_runs++;
				unchanged = unchanged && res.failed == res.unchanged_failures;
				invariants = invariants && 0u == res.invariant_breaks;
				gpu_alloc_trim(&(f->gpu));
				balanced = balanced && 0u == f->driver.live && 0u == f->gpu.device_allocations;
				const uint32_t live = gpu_alloc_destroy(&(f->gpu));
				balanced = balanced && 0u == live && 0u == f->host.live_blocks && 0u == f->host.live_bytes
				           && 0u == f->memory.accounting.category[MEMORY_CATEGORY_HOST].current
				           && 0u == f->memory.accounting.category[MEMORY_CATEGORY_HOST].pending
				           && 0u == f->gpu.physical[GPU_CATEGORY_GPU].committed && 0u == f->gpu.physical[GPU_CATEGORY_STAGING].committed;
				free(f);
			}
		}
	}
	CHECK(0u < failing_runs, "injected failures do make allocations fail");
	CHECK(unchanged, "a failed allocation leaves blocks, ranges, statistics, driver and host state unchanged");
	CHECK(invariants, "invariants hold after every step of every injected run");
	CHECK(balanced, "every run ends with 0 block, 0 driver memory, 0 host byte");
	printf("  ok failure injection (%u runs, %u with a failed allocation; every backend call and host allocation)\n",
	       runs, failing_runs);
}

/* ------------------------------------------------------------------ */
/* Logical vs physical, leaks at destroy                               */
/* ------------------------------------------------------------------ */

static void test_metrics_and_leaks(int* failures)
{
	gpu_memory_properties p = props_discrete();
	fixture* f = fixture_new(&p, NULL);
	gpu_allocation a[8];
	uint64_t logical[GPU_CATEGORY_COUNT] = { 0 };
	uint32_t i = 0;
	for(i = 0; i < 8u; i++)
	{
		const gpu_memory_category category = (i < 5u) ? GPU_CATEGORY_GPU : GPU_CATEGORY_STAGING;
		gpu_memory_request r = request_of(1000u + 333u * i, 256u, (i < 5u) ? GPU_INTENT_GPU_ONLY : GPU_INTENT_UPLOAD, category);
		(void)gpu_alloc_allocate(&(f->gpu), &r, &(a[i]));
		logical[category] += r.size;
	}
	const gpu_physical_stats* g = &(f->gpu.physical[GPU_CATEGORY_GPU]);
	const gpu_physical_stats* s = &(f->gpu.physical[GPU_CATEGORY_STAGING]);
	CHECK(g->used == logical[GPU_CATEGORY_GPU] && s->used == logical[GPU_CATEGORY_STAGING],
	      "physical used = logical sum of the requests, per category");
	CHECK(g->committed > g->used && s->committed > s->used, "committed > used (block slack)");
	CHECK(f->gpu.heap[0].committed == g->committed && f->gpu.heap[1].committed == s->committed,
	      "per-heap committed: VRAM heap = GPU blocks, system heap = staging blocks");
	CHECK(32u * MIB == g->committed, "default tuning on an 8 GiB heap: first block = 256 MiB / 8");
	const uint64_t peak = g->used_peak;
	for(i = 0; i < 4u; i++)
		gpu_alloc_free(&(f->gpu), &(a[i]));
	CHECK(peak == g->used_peak && g->used < peak, "peaks kept after frees");
	CHECK(invariants_hold(&(f->gpu)), "invariants");
	// Leak: 4 allocations left alive: destroy releases everything and reports them
	const uint32_t live = gpu_alloc_destroy(&(f->gpu));
	CHECK(4u == live, "destroy reports the 4 live allocations");
	CHECK(0u == f->driver.live && 0u == f->host.live_blocks && 0u == f->host.live_bytes, "destroy releases every block and node");
	CHECK(0u == g->committed && 0u == g->used && 0u == s->committed && 0u == s->used && 0u == f->gpu.device_allocations
	      && 0u == g->block_count && 0u == s->block_count, "statistics back to 0");
	CHECK(0u == gpu_alloc_heap_budget(&(f->gpu), 0u), "memory budget hook: unknown");
	free(f);
	printf("  ok logical vs physical metrics, leaks reported at destroy\n");
}

int main(void)
{
	int failure_count = 0;
	int* failures = &failure_count;

	printf("Abyssal Engine GPU allocator tests (simulated backend)\n");
	test_type_choice(failures);
	test_best_fit_alignment(failures);
	test_coalescing_permutations(failures);
	test_growth_and_hysteresis(failures);
	test_dedicated_and_limit(failures);
	test_driver_refusals(failures);
	test_failure_injection(failures);
	test_metrics_and_leaks(failures);

	if(0 != failure_count)
	{
		fprintf(stderr, "%d failure(s)\n", failure_count);
		return 1;
	}
	printf("All GPU allocator tests passed\n");
	return 0;
}
