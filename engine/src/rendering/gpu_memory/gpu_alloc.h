/**
 * @file    gpu_alloc.h
 * @brief   INTERNAL: the engine GPU memory allocator, pure logic (no Vulkan
 *          header, no driver call): memory type choice, blocks per pool,
 *          best-fit sub-allocation with coalescing, dedicated allocations,
 *          allocation count limit, physical statistics.
 *
 * @details Design DESIGN-0003 §3.6 and A.5 (step S4a). Written in C,
 *          inspired by the principles of VMA, without its code. Every driver
 *          call goes through the gpu_memory_backend seam: the Vulkan backend
 *          (rendering/vulkan/vulkan_gpu_memory.c) or a simulated one in the
 *          tests (discrete GPU, UMA, ReBAR, failure injection).
 *
 *          Pools. One pool per key (memory type, category GPU | STAGING, kind
 *          LINEAR | OPTIMAL). Buffers are LINEAR; images in optimal tiling will
 *          be OPTIMAL (S6): separate blocks make bufferImageGranularity moot.
 *          Blocks are separated per category so the physical metrics are exact
 *          per category.
 *
 *          Blocks. No block size is fixed nor assumed: gpu_alloc_block_size
 *          decides the size of each new block from the heap size, the request
 *          and engine_tuning (target, first block = target / divisor then
 *          doubling up to the target), bounded by maxMemoryAllocationSize and
 *          the heap. A pool holds blocks of different sizes; best fit,
 *          coalescing, release and statistics never depend on a size. A
 *          failed driver allocation is retried with half the size down to the
 *          request, then as an exact-size dedicated allocation. A pool keeps
 *          at most engine_tuning.gpu_empty_blocks_kept empty blocks.
 *
 *          Sub-allocation. Each block holds a doubly linked list, ordered by
 *          offset, of ALL its ranges (free and used), nodes stored in a
 *          growable array of the block (no realloc: new array + copy).
 *          Allocation = best fit over the free ranges of the pool's blocks
 *          (smallest free range that holds the aligned request; ties: first
 *          block, lowest offset), offset aligned on the request alignment,
 *          split in at most two new nodes (front padding, tail). The node
 *          capacity is ensured BEFORE anything changes. Free = the range
 *          becomes free and merges in O(1) with free neighbours; it NEVER
 *          allocates (safe on the retire path).
 *
 *          Dedicated allocations. A request gets its own VkDeviceMemory when
 *          the driver requires it, or when it prefers it / the request is
 *          above target / gpu_dedicated_threshold_div, unless the live
 *          allocation count is above gpu_alloc_count_soft_percent of
 *          maxMemoryAllocationCount (then existing blocks are tried first).
 *          Reaching maxMemoryAllocationCount fails with
 *          GPU_ALLOC_COUNT_LIMIT. A dedicated allocation is a block flagged
 *          dedicated with one range, released with its resource.
 *
 *          Memory type. Among type_bits, types with flags outside DEVICE_LOCAL
 *          | HOST_VISIBLE | HOST_COHERENT | HOST_CACHED (protected, lazily
 *          allocated, vendor bits) are never used; the required flags of the
 *          intent filter, a score on the preferred flags picks, the lowest
 *          index wins ties (Vulkan orders types by preference). A type whose
 *          heap refuses the allocation is excluded and the next best is tried.
 *            GPU_ONLY (STATIC buffers, later textures): DEVICE_LOCAL required;
 *              on an integrated GPU HOST_VISIBLE | HOST_COHERENT preferred (no
 *              staging), else HOST_VISIBLE avoided (keeps the BAR window).
 *            UPLOAD (staging): HOST_VISIBLE | HOST_COHERENT required,
 *              DEVICE_LOCAL and HOST_CACHED avoided.
 *            DYNAMIC: HOST_VISIBLE | HOST_COHERENT required, DEVICE_LOCAL
 *              preferred when the heap is UMA or a BAR heap of at least
 *              gpu_bar_min_heap_bytes whose committed bytes stay within
 *              gpu_bar_max_usage_percent.
 *          Non-coherent memory is never used (no flush). Host-visible blocks
 *          are mapped once at creation (persistent) and unmapped by the
 *          driver when freed; allocation.mapped = base + offset.
 *
 *          Metrics. The allocator keeps the PHYSICAL side only (A.2):
 *          committed (sum of live VkDeviceMemory), used (sum of the live
 *          allocations' requested sizes), their peaks, block / dedicated
 *          counts per category, committed per heap, live VkDeviceMemory count.
 *          The LOGICAL side (what budgets count) is the engine accounting
 *          (memory/memory_accounting.h). Its own metadata (blocks, nodes,
 *          directories) is allocated through engine_memory, category HOST.
 *
 *          Deliberately absent (hooks only): defragmentation,
 *          VK_EXT_memory_budget (gpu_alloc_heap_budget returns 0 = unknown),
 *          buddy / TLSF, custom pools, aliasing, lazily allocated, non-coherent
 *          or protected memory, sparse, threads (engine thread only).
 *
 * @par Français
 *          Allocateur GPU du moteur, logique pure : choix du type mémoire,
 *          blocs par pool (tailles variables, jamais supposées), best-fit
 *          avec fusion, allocations dédiées, limite du nombre d'allocations,
 *          métriques physiques ; tout appel au driver passe par la couture
 *          gpu_memory_backend (Vulkan ou simulée dans les tests).
 *
 * @note    Abyssal Engine
 */

#ifndef _INC_GPU_ALLOC_H_
#define _INC_GPU_ALLOC_H_

#include <stddef.h>
#include <stdint.h>

#include "core/engine_tuning.h"
#include "memory/allocator.h"

/** Vulkan limits (VK_MAX_MEMORY_TYPES / VK_MAX_MEMORY_HEAPS). */
#define GPU_MEMORY_MAX_TYPES 32u
#define GPU_MEMORY_MAX_HEAPS 16u

/* Memory property flags: the bit values of VkMemoryPropertyFlagBits */
#define GPU_MEMORY_DEVICE_LOCAL  0x1u
#define GPU_MEMORY_HOST_VISIBLE  0x2u
#define GPU_MEMORY_HOST_COHERENT 0x4u
#define GPU_MEMORY_HOST_CACHED   0x8u
/** The only flags a usable type may carry. */
#define GPU_MEMORY_KNOWN_FLAGS (GPU_MEMORY_DEVICE_LOCAL | GPU_MEMORY_HOST_VISIBLE | GPU_MEMORY_HOST_COHERENT | GPU_MEMORY_HOST_CACHED)
/** Heap flag: the bit value of VK_MEMORY_HEAP_DEVICE_LOCAL_BIT. */
#define GPU_HEAP_DEVICE_LOCAL 0x1u

/** No range node / end of a list. */
#define GPU_RANGE_NONE UINT32_MAX

/** Result of an allocator call. / Résultat d'un appel. */
typedef enum gpu_alloc_result
{
	GPU_ALLOC_OK = 0,
	GPU_ALLOC_HOST_OOM,        /**< engine_memory refused the metadata (nothing changed). */
	GPU_ALLOC_DRIVER_OOM,      /**< Every candidate memory type refused (or map failed, or above maxMemoryAllocationSize). */
	GPU_ALLOC_COUNT_LIMIT,     /**< maxMemoryAllocationCount reached and no existing block fits. */
	GPU_ALLOC_NO_MEMORY_TYPE,  /**< No usable memory type in type_bits. */
	GPU_ALLOC_INVALID          /**< Request size 0, alignment not a power of two, unknown enum. */
} gpu_alloc_result;

/** What the memory is for (selects the memory type rules). */
typedef enum gpu_memory_intent
{
	GPU_INTENT_GPU_ONLY = 0,   /**< Read by the GPU, written by copies (STATIC buffers, textures). */
	GPU_INTENT_UPLOAD,         /**< Staging written by the CPU once, read by a copy. */
	GPU_INTENT_DYNAMIC,        /**< Written by the CPU every frame, read by the GPU. */
	GPU_INTENT_COUNT
} gpu_memory_intent;

/** Resource kind: never mixed in one block (bufferImageGranularity). */
typedef enum gpu_memory_kind
{
	GPU_KIND_LINEAR = 0,       /**< Buffers (and linear images). */
	GPU_KIND_OPTIMAL,          /**< Images in optimal tiling (S6). */
	GPU_KIND_COUNT
} gpu_memory_kind;

/** Accounting category of the memory (memory_category GPU / STAGING). */
typedef enum gpu_memory_category
{
	GPU_CATEGORY_GPU = 0,      /**< Persistent resources. */
	GPU_CATEGORY_STAGING,      /**< Uploads (and later rings). */
	GPU_CATEGORY_COUNT
} gpu_memory_category;

/** Copy of VkPhysicalDeviceMemoryProperties + the limits the allocator uses. */
typedef struct gpu_memory_properties
{
	uint32_t type_count;                          /**< <= GPU_MEMORY_MAX_TYPES. */
	uint32_t heap_count;                          /**< <= GPU_MEMORY_MAX_HEAPS. */
	uint32_t type_flags[GPU_MEMORY_MAX_TYPES];    /**< GPU_MEMORY_* bits. */
	uint32_t type_heap[GPU_MEMORY_MAX_TYPES];     /**< Heap index of each type. */
	uint64_t heap_size[GPU_MEMORY_MAX_HEAPS];
	uint32_t heap_flags[GPU_MEMORY_MAX_HEAPS];    /**< GPU_HEAP_* bits. */
	uint64_t buffer_image_granularity;            /**< Kept for later (LINEAR / OPTIMAL are separated). */
	uint64_t non_coherent_atom;                   /**< Kept for later (non-coherent memory is never used). */
	uint64_t max_allocation_size;                 /**< maxMemoryAllocationSize (0 = unknown, unbounded). */
	uint32_t max_allocation_count;                /**< maxMemoryAllocationCount (>= 4096 on a real device). */
	uint8_t integrated;                           /**< VK_PHYSICAL_DEVICE_TYPE_INTEGRATED_GPU. */
} gpu_memory_properties;

/** Resource a dedicated allocation is made for (Vulkan handles as integers, 0 = none). */
typedef struct gpu_dedicated_target
{
	uint64_t buffer;
	uint64_t image;
} gpu_dedicated_target;

/**
 * Driver seam (DESIGN-0003 A.5). Real: vkAllocateMemory (+
 * VkMemoryDedicatedAllocateInfo when dedicated != NULL), vkFreeMemory,
 * vkMapMemory. Simulated in the tests.
 */
typedef struct gpu_memory_backend
{
	void* user;
	/** GPU_ALLOC_OK and *memory (never 0), or GPU_ALLOC_DRIVER_OOM. dedicated: NULL for a block. */
	gpu_alloc_result (*allocate)(void* user, uint32_t type_index, uint64_t size, const gpu_dedicated_target* dedicated,
	                             uint64_t* memory);
	void (*free)(void* user, uint64_t memory);
	/** Map the whole memory once (host-visible types only): GPU_ALLOC_OK or GPU_ALLOC_DRIVER_OOM. */
	gpu_alloc_result (*map)(void* user, uint64_t memory, void** pointer);
} gpu_memory_backend;

/** One allocation request (requirements from vkGet*MemoryRequirements2). */
typedef struct gpu_memory_request
{
	uint64_t size;                  /**< VkMemoryRequirements.size (the logical size), > 0. */
	uint64_t alignment;             /**< Power of two (0 = 1). */
	uint32_t type_bits;             /**< VkMemoryRequirements.memoryTypeBits. */
	gpu_memory_intent intent;
	gpu_memory_kind kind;
	gpu_memory_category category;
	uint8_t requires_dedicated;     /**< VkMemoryDedicatedRequirements.requiresDedicatedAllocation. */
	uint8_t prefers_dedicated;      /**< VkMemoryDedicatedRequirements.prefersDedicatedAllocation. */
	gpu_dedicated_target dedicated; /**< Resource for a dedicated allocation. */
} gpu_memory_request;

struct gpu_block;

/** An allocation (kept in the resource's slot; gpu_alloc_free needs only it). */
typedef struct gpu_allocation
{
	uint64_t memory;            /**< VkDeviceMemory (0 = no allocation). */
	uint64_t offset;            /**< Byte offset in memory (aligned). */
	uint64_t size;              /**< Requested (logical) size. */
	void* mapped;               /**< Persistent CPU pointer (host-visible types), else NULL. */
	struct gpu_block* block;    /**< Owner block (O(1) release). */
	uint32_t range;             /**< Range node of the block. */
	uint32_t type_index;        /**< Memory type. */
	uint8_t category;           /**< gpu_memory_category. */
	uint8_t dedicated;          /**< Own VkDeviceMemory. */
} gpu_allocation;

/** One node of a block's range list (offset order). */
typedef struct gpu_range
{
	uint64_t offset;
	uint64_t size;
	uint32_t previous;   /**< GPU_RANGE_NONE = first. */
	uint32_t next;       /**< GPU_RANGE_NONE = last; also the link of the free-node list. */
	uint8_t free;        /**< Free range (1) or used (0). */
} gpu_range;

/** A VkDeviceMemory owned by a pool (sub-allocated block or dedicated allocation). */
typedef struct gpu_block
{
	uint64_t memory;            /**< Driver handle. */
	uint64_t size;              /**< Bytes. */
	unsigned char* mapped;      /**< Persistent mapping (host-visible), else NULL. */
	gpu_range* ranges;          /**< Node array (range_capacity entries). */
	uint32_t range_capacity;
	uint32_t range_high;        /**< Nodes ever used (high water). */
	uint32_t free_nodes;        /**< Head of the list of reusable nodes. */
	uint32_t free_node_count;
	uint32_t first;             /**< First range (offset 0). */
	uint64_t used;              /**< Sum of the live allocations' sizes. */
	uint32_t live;              /**< Live allocations. */
	uint32_t pool;              /**< Pool index (gpu_alloc_pool_index). */
	uint32_t slot;              /**< Index in the pool directory. */
	uint32_t type_index;
	uint8_t category;
	uint8_t dedicated;
} gpu_block;

/** The blocks of one (type, category, kind). */
typedef struct gpu_pool
{
	gpu_block** blocks;         /**< Directory (capacity entries), order = creation (swap-removed). */
	uint32_t count;
	uint32_t capacity;
	uint64_t next_block_size;   /**< Size of the next new block (0 = first block not created yet). */
} gpu_pool;

/** Physical statistics of one category (DESIGN-0003 A.2). */
typedef struct gpu_physical_stats
{
	uint64_t committed, committed_peak;  /**< Sum of the live VkDeviceMemory (blocks + dedicated). */
	uint64_t used, used_peak;            /**< Sum of the live allocations' sizes. */
	uint32_t block_count;                /**< Live sub-allocated blocks. */
	uint32_t dedicated_count;            /**< Live dedicated allocations. */
} gpu_physical_stats;

/** Physical statistics of one Vulkan heap. */
typedef struct gpu_heap_stats
{
	uint64_t committed, committed_peak;
} gpu_heap_stats;

/** Detail of the last failure (for abyssal_engine_memory_failure, S5). */
typedef struct gpu_alloc_failure
{
	gpu_alloc_result reason;
	uint32_t heap_index;
	uint64_t physical_requested;
} gpu_alloc_failure;

#define GPU_ALLOC_POOL_COUNT (GPU_MEMORY_MAX_TYPES * GPU_CATEGORY_COUNT * GPU_KIND_COUNT)

/** The allocator of one device. Fields are read by tests; only the functions below modify them. */
typedef struct gpu_allocator
{
	engine_memory* memory;                         /**< Metadata allocations (category HOST). */
	engine_tuning tuning;                          /**< Copy of the instance tunables. */
	gpu_memory_properties properties;
	gpu_memory_backend backend;
	gpu_pool pools[GPU_ALLOC_POOL_COUNT];
	gpu_physical_stats physical[GPU_CATEGORY_COUNT];
	gpu_heap_stats heap[GPU_MEMORY_MAX_HEAPS];
	uint32_t device_allocations;                   /**< Live VkDeviceMemory (blocks + dedicated). */
	uint64_t driver_allocations;                   /**< backend.allocate successes since init (steady-state checks). */
	uint8_t unified;                               /**< The GPU memory is the system RAM: integrated GPU, or every heap is device-local. */
	gpu_alloc_failure last_failure;
} gpu_allocator;

/**
 * @brief   Prepare an allocator for a device (no allocation, no driver call).
 *
 * @par Français
 *          Prépare un allocateur pour un device (aucune allocation).
 */
void gpu_alloc_init(gpu_allocator* allocator, engine_memory* memory, const engine_tuning* tuning,
                    const gpu_memory_properties* properties, const gpu_memory_backend* backend);

/** Pool index of (type, category, kind). */
uint32_t gpu_alloc_pool_index(uint32_t type_index, gpu_memory_category category, gpu_memory_kind kind);

/**
 * @brief   Best memory type of request (see the file comment), excluding the
 *          types of exclude_mask.
 *
 * @return  1 and *type_index, or 0 when no usable type remains.
 */
int gpu_alloc_choose_type(const gpu_allocator* allocator, const gpu_memory_request* request, uint32_t exclude_mask,
                          uint32_t* type_index);

/** Target block size of a heap (tunables, bounded by maxMemoryAllocationSize and the heap). */
uint64_t gpu_alloc_block_target(const gpu_allocator* allocator, uint32_t heap_index);

/** Size of the next new block of pool for a request of request_size bytes (>= request_size). */
uint64_t gpu_alloc_block_size(const gpu_allocator* allocator, uint32_t pool_index, uint32_t heap_index, uint64_t request_size);

/**
 * @brief   Allocate request. On anything but GPU_ALLOC_OK nothing changed (no
 *          block, no node, no statistic) except last_failure, and *out is zeroed.
 *
 * @par Français
 *          Alloue la requête ; en cas d'échec, rien n'a changé.
 */
gpu_alloc_result gpu_alloc_allocate(gpu_allocator* allocator, const gpu_memory_request* request, gpu_allocation* out);

/**
 * @brief   Release an allocation of this allocator (zeroed afterwards; a zero
 *          allocation is a no-op). Never allocates. An emptied dedicated
 *          allocation is freed at once; an emptied block is kept when its pool
 *          keeps fewer than gpu_empty_blocks_kept empty blocks, freed otherwise.
 *
 * @par Français
 *          Libère une allocation (jamais d'allocation).
 */
void gpu_alloc_free(gpu_allocator* allocator, gpu_allocation* allocation);

/** Free every EMPTY kept block (e.g. before measuring, or at teardown). @return blocks freed. */
uint32_t gpu_alloc_trim(gpu_allocator* allocator);

/**
 * @brief   Release every block, used or not (teardown). @return the live
 *          allocations found (an internal bug: the caller logs a WARNING).
 *          The allocator is empty and reusable.
 *
 * @par Français
 *          Libère tous les blocs ; rend le nombre d'allocations encore vivantes.
 */
uint32_t gpu_alloc_destroy(gpu_allocator* allocator);

/** VK_EXT_memory_budget hook (DESIGN-0003 A.5): budget of a heap; 0 = unknown (not used yet). */
uint64_t gpu_alloc_heap_budget(const gpu_allocator* allocator, uint32_t heap_index);

/** Static name of a result (logs, tests). */
const char* gpu_alloc_result_name(gpu_alloc_result result);

#endif /* _INC_GPU_ALLOC_H_ */
