/**
 * @file    vulkan_gpu_memory.h
 * @brief   INTERNAL: Vulkan backend of the engine GPU allocator (the
 *          gpu_memory_backend seam of rendering/gpu_memory/gpu_alloc.h).
 *
 * @details One instance per device, created right after vkCreateDevice and
 *          destroyed right before vkDestroyDevice (device idle). Fills
 *          gpu_memory_properties from vkGetPhysicalDeviceMemoryProperties and
 *          the Vulkan 1.1 core vkGetPhysicalDeviceProperties2 +
 *          VkPhysicalDeviceMaintenance3Properties (maxMemoryAllocationSize);
 *          allocates with vkAllocateMemory (+ the 1.1 core
 *          VkMemoryDedicatedAllocateInfo for dedicated allocations), maps once
 *          with vkMapMemory, frees with vkFreeMemory (which unmaps). Handles
 *          cross the pure seam as 64-bit integers (non-dispatchable handles
 *          are 64-bit on every ABI). No extension, nothing above Vulkan 1.1.
 *
 *          TEST ONLY: fail_next makes the next allocations fail exactly as a
 *          driver returning VK_ERROR_OUT_OF_DEVICE_MEMORY would (white box,
 *          set through renderer_test_fail_gpu_allocations; never set by the
 *          engine).
 *
 * @par Français
 *          Backend Vulkan de l'allocateur GPU (couture gpu_memory_backend) :
 *          propriétés mémoire 1.1, vkAllocateMemory (+ allocation dédiée du
 *          cœur 1.1), mappage unique, libération.
 *
 * @note    Abyssal Engine
 */

#ifndef _INC_VULKAN_GPU_MEMORY_H_
#define _INC_VULKAN_GPU_MEMORY_H_

#include <stdint.h>

#include <vulkan/vulkan.h>

#include "core/engine_tuning.h"
#include "memory/allocator.h"
#include "rendering/gpu_memory/gpu_alloc.h"

/** GPU allocator of one device + its Vulkan backend state. */
typedef struct vulkan_gpu_memory
{
	gpu_allocator allocator;   /**< Pure logic (blocks, ranges, statistics). */
	VkDevice device;           /**< VK_NULL_HANDLE = not initialised. */
	uint32_t fail_next;        /**< TEST ONLY: next allocations fail (VK_ERROR_OUT_OF_DEVICE_MEMORY). */
	uint8_t abandoned;         /**< The device is abandoned (LOST renderer, not idle at teardown): blocks are
	                                forgotten, never vkFreeMemory'd; the allocator metadata is still released. */
} vulkan_gpu_memory;

/** Memory properties + limits of a physical device (Vulkan 1.1 queries). */
void vulkan_gpu_memory_properties(VkPhysicalDevice physical_device, gpu_memory_properties* properties);

/** Bind the allocator to device (no allocation, no Vulkan allocation). */
void vulkan_gpu_memory_init(vulkan_gpu_memory* gpu_memory, VkPhysicalDevice physical_device, VkDevice device,
                            engine_memory* memory, const engine_tuning* tuning);

/** Free every block (device idle). @return live allocations found (an internal bug). No-op when not initialised. */
uint32_t vulkan_gpu_memory_shutdown(vulkan_gpu_memory* gpu_memory);

/** From now on no Vulkan memory call is made (device abandoned, docs/design/frame-error-policy.md): freeing a
 *  block only drops its host metadata, allocations fail. / Plus aucun appel mémoire Vulkan (device abandonné). */
void vulkan_gpu_memory_abandon(vulkan_gpu_memory* gpu_memory);

/** 64-bit integer form of a non-dispatchable handle (and back). */
uint64_t vulkan_handle_to_u64(const void* handle, size_t size);

#endif /* _INC_VULKAN_GPU_MEMORY_H_ */
