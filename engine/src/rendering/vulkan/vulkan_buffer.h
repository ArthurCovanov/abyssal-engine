/**
 * @file    vulkan_buffer.h
 * @brief   INTERNAL: Vulkan buffers of the renderer (struct renderer_buffer
 *          behind rendering/renderer.h): VkBuffer without memory, driver
 *          requirements (Vulkan 1.1 core vkGetBufferMemoryRequirements2 +
 *          VkMemoryDedicatedRequirements), memory from the engine GPU
 *          allocator, bind, release.
 *
 * @details Usages VERTEX / INDEX / UNIFORM / STORAGE map to the matching Vulkan
 *          usage bits (UNIFORM and STORAGE since API v13).
 *          STATIC: usages + TRANSFER_DST, intent GPU_ONLY (host
 *          visible only on an integrated GPU). DYNAMIC: RENDERER_FRAMES_IN_FLIGHT
 *          copies of `stride` bytes in ONE VkBuffer (stride = size rounded up
 *          to copy_alignment), intent DYNAMIC. STAGING: TRANSFER_SRC, intent
 *          UPLOAD, category STAGING. TRANSIENT (the transient uniform ring,
 *          API v13): UNIFORM_BUFFER only, one copy, intent DYNAMIC (host
 *          visible, persistently mapped), category STAGING. The logical size the engine counts is
 *          VkMemoryRequirements.size of the whole VkBuffer. No wait, no
 *          allocation in release.
 *
 * @par Français
 *          Buffers Vulkan du renderer : VkBuffer sans mémoire, exigences du
 *          driver (cœur 1.1), mémoire de l'allocateur GPU, liaison, libération.
 *
 * @note    Abyssal Engine
 */

#ifndef _INC_VULKAN_BUFFER_H_
#define _INC_VULKAN_BUFFER_H_

#include <stdint.h>

#include <vulkan/vulkan.h>

#include "core/return_codes.h"
#include "rendering/renderer.h"
#include "rendering/vulkan/vulkan_gpu_memory.h"

/** Backend state of one buffer (storage owned by the engine, zeroed before prepare). */
struct renderer_buffer
{
	VkBuffer buffer;                 /**< VK_NULL_HANDLE = nothing created. */
	gpu_allocation allocation;       /**< memory == 0 = no memory. */
	VkMemoryRequirements requirements;
	uint64_t size;                   /**< Bytes of one copy (application size). */
	uint64_t stride;                 /**< Bytes between DYNAMIC copies. */
	uint32_t copies;                 /**< RENDERER_FRAMES_IN_FLIGHT for DYNAMIC, 1 otherwise. */
	uint32_t kind;                   /**< renderer_buffer_kind. */
	uint8_t requires_dedicated;
	uint8_t prefers_dedicated;
};

/** VkBuffer without memory + requirements. Errors: GPU_OUT_OF_MEMORY_EXCEPTION, GRAPHICS_BUFFER_EXCEPTION. */
AbyssalReturnCode vulkan_buffer_prepare(VkDevice device, struct renderer_buffer* buffer, const renderer_buffer_desc* desc,
                                        VkDeviceSize copy_alignment, uint64_t* logical_bytes);

/** Allocate (engine GPU allocator) and bind. Errors: GPU_OUT_OF_MEMORY_EXCEPTION, MEMORY_ALLOCATION_EXCEPTION. */
AbyssalReturnCode vulkan_buffer_bind(VkDevice device, vulkan_gpu_memory* gpu_memory, struct renderer_buffer* buffer);

/** Destroy the VkBuffer (skipped when device is VK_NULL_HANDLE: abandoned device) and free its allocation (safe on a
 *  partly created buffer); zeroes it. */
void vulkan_buffer_release(VkDevice device, vulkan_gpu_memory* gpu_memory, struct renderer_buffer* buffer);

/** CPU pointer of copy `copy` (host-visible memory only), NULL otherwise. */
void* vulkan_buffer_mapped(const struct renderer_buffer* buffer, uint32_t copy);

/** Byte offset of copy `copy` inside the VkBuffer (0 for single-copy kinds). */
uint64_t vulkan_buffer_copy_offset(const struct renderer_buffer* buffer, uint32_t copy);

#endif /* _INC_VULKAN_BUFFER_H_ */
