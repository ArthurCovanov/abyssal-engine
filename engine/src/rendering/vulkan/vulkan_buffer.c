/**
 * @file    vulkan_buffer.c
 * @brief   Vulkan buffers of the renderer (see vulkan_buffer.h).
 *
 * @par Français
 *          Buffers Vulkan du renderer.
 *
 * @note    Abyssal Engine
 */

#include <string.h>

#include "rendering/vulkan/vulkan_buffer.h"

/** Vulkan usage flags of a buffer kind. */
static VkBufferUsageFlags usage_flags(const renderer_buffer_desc* desc)
{
	VkBufferUsageFlags flags = 0;
	if(RENDERER_BUFFER_STAGING == desc->kind)
		return VK_BUFFER_USAGE_TRANSFER_SRC_BIT;
	if(RENDERER_BUFFER_TRANSIENT == desc->kind)
		return VK_BUFFER_USAGE_UNIFORM_BUFFER_BIT; // transient uniform ring (API v13) / anneau transitoire
	if(0u != (desc->usage & ABYSSAL_BUFFER_USAGE_UNIFORM))
		flags |= VK_BUFFER_USAGE_UNIFORM_BUFFER_BIT;
	if(0u != (desc->usage & ABYSSAL_BUFFER_USAGE_STORAGE))
		flags |= VK_BUFFER_USAGE_STORAGE_BUFFER_BIT;
	if(0u != (desc->usage & ABYSSAL_BUFFER_USAGE_VERTEX))
		flags |= VK_BUFFER_USAGE_VERTEX_BUFFER_BIT;
	if(0u != (desc->usage & ABYSSAL_BUFFER_USAGE_INDEX))
		flags |= VK_BUFFER_USAGE_INDEX_BUFFER_BIT;
	if(RENDERER_BUFFER_STATIC == desc->kind)
		flags |= VK_BUFFER_USAGE_TRANSFER_DST_BIT; // filled by staging copies / rempli par copies
	return flags;
}

AbyssalReturnCode vulkan_buffer_prepare(VkDevice device, struct renderer_buffer* buffer, const renderer_buffer_desc* desc,
                                        VkDeviceSize copy_alignment, uint64_t* logical_bytes)
{
	VkBufferCreateInfo info;
	VkBufferMemoryRequirementsInfo2 requirements_info;
	VkMemoryDedicatedRequirements dedicated;
	VkMemoryRequirements2 requirements;
	const VkDeviceSize alignment = (0u != copy_alignment) ? copy_alignment : 1u;
	memset(buffer, 0, sizeof(*buffer));
	buffer->size = desc->size;
	buffer->kind = (uint32_t)desc->kind;
	buffer->copies = (RENDERER_BUFFER_DYNAMIC == desc->kind) ? RENDERER_FRAMES_IN_FLIGHT : 1u;
	// Copies start on an alignment boundary (uniform / storage offsets later) / copies alignées
	buffer->stride = (desc->size + (alignment - 1u)) / alignment * alignment;
	if(buffer->stride < desc->size || buffer->stride > UINT64_MAX / buffer->copies)
		return GRAPHICS_BUFFER_EXCEPTION;

	memset(&info, 0, sizeof(info));
	info.sType = VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO;
	info.size = buffer->stride * buffer->copies;
	info.usage = usage_flags(desc);
	info.sharingMode = VK_SHARING_MODE_EXCLUSIVE; // one graphics queue copies and draws / une seule file
	if(VK_SUCCESS != vkCreateBuffer(device, &info, NULL, &(buffer->buffer)))
	{
		buffer->buffer = VK_NULL_HANDLE;
		return GPU_OUT_OF_MEMORY_EXCEPTION;
	}
	// Vulkan 1.1 core: requirements + the driver's dedicated preference / cœur 1.1
	memset(&requirements_info, 0, sizeof(requirements_info));
	requirements_info.sType = VK_STRUCTURE_TYPE_BUFFER_MEMORY_REQUIREMENTS_INFO_2;
	requirements_info.buffer = buffer->buffer;
	memset(&dedicated, 0, sizeof(dedicated));
	dedicated.sType = VK_STRUCTURE_TYPE_MEMORY_DEDICATED_REQUIREMENTS;
	memset(&requirements, 0, sizeof(requirements));
	requirements.sType = VK_STRUCTURE_TYPE_MEMORY_REQUIREMENTS_2;
	requirements.pNext = &dedicated;
	vkGetBufferMemoryRequirements2(device, &requirements_info, &requirements);
	buffer->requirements = requirements.memoryRequirements;
	buffer->requires_dedicated = (uint8_t)(VK_TRUE == dedicated.requiresDedicatedAllocation);
	buffer->prefers_dedicated = (uint8_t)(VK_TRUE == dedicated.prefersDedicatedAllocation);
	*logical_bytes = buffer->requirements.size;
	return RETURN_SUCCESS;
}

AbyssalReturnCode vulkan_buffer_bind(VkDevice device, vulkan_gpu_memory* gpu_memory, struct renderer_buffer* buffer)
{
	gpu_memory_request request;
	memset(&request, 0, sizeof(request));
	request.size = buffer->requirements.size;
	request.alignment = buffer->requirements.alignment;
	request.type_bits = buffer->requirements.memoryTypeBits;
	request.kind = GPU_KIND_LINEAR;
	request.requires_dedicated = buffer->requires_dedicated;
	request.prefers_dedicated = buffer->prefers_dedicated;
	request.dedicated.buffer = vulkan_handle_to_u64(&(buffer->buffer), sizeof(buffer->buffer));
	switch(buffer->kind)
	{
	case RENDERER_BUFFER_DYNAMIC:
		request.intent = GPU_INTENT_DYNAMIC;
		request.category = GPU_CATEGORY_GPU;
		break;
	case RENDERER_BUFFER_STAGING:
		request.intent = GPU_INTENT_UPLOAD;
		request.category = GPU_CATEGORY_STAGING;
		break;
	case RENDERER_BUFFER_TRANSIENT:
		// Written by the CPU every frame, read by the GPU, counted as STAGING (A.3)
		// Écrit par le CPU à chaque frame, lu par le GPU, compté en STAGING
		request.intent = GPU_INTENT_DYNAMIC;
		request.category = GPU_CATEGORY_STAGING;
		break;
	default:
		request.intent = GPU_INTENT_GPU_ONLY;
		request.category = GPU_CATEGORY_GPU;
		break;
	}
	const gpu_alloc_result result = gpu_alloc_allocate(&(gpu_memory->allocator), &request, &(buffer->allocation));
	if(GPU_ALLOC_HOST_OOM == result)
		return MEMORY_ALLOCATION_EXCEPTION;
	if(GPU_ALLOC_OK != result)
		return GPU_OUT_OF_MEMORY_EXCEPTION;
	VkDeviceMemory memory = VK_NULL_HANDLE;
	memcpy(&memory, &(buffer->allocation.memory), sizeof(memory));
	if(VK_SUCCESS != vkBindBufferMemory(device, buffer->buffer, memory, buffer->allocation.offset))
	{
		// The GPU never saw it: freed at once (A.5) / jamais vue par le GPU : libérée tout de suite
		gpu_alloc_free(&(gpu_memory->allocator), &(buffer->allocation));
		return GPU_OUT_OF_MEMORY_EXCEPTION;
	}
	return RETURN_SUCCESS;
}

void vulkan_buffer_release(VkDevice device, vulkan_gpu_memory* gpu_memory, struct renderer_buffer* buffer)
{
	if(VK_NULL_HANDLE != buffer->buffer && VK_NULL_HANDLE != device)
		vkDestroyBuffer(device, buffer->buffer, NULL);
	gpu_alloc_free(&(gpu_memory->allocator), &(buffer->allocation));
	memset(buffer, 0, sizeof(*buffer));
}

void* vulkan_buffer_mapped(const struct renderer_buffer* buffer, uint32_t copy)
{
	if(NULL == buffer->allocation.mapped || copy >= buffer->copies)
		return NULL;
	return (unsigned char*)buffer->allocation.mapped + buffer->stride * copy;
}

uint64_t vulkan_buffer_copy_offset(const struct renderer_buffer* buffer, uint32_t copy)
{
	return (RENDERER_BUFFER_DYNAMIC == buffer->kind) ? buffer->stride * copy : 0u;
}
