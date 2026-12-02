/**
 * @file    vulkan_gpu_memory.c
 * @brief   Vulkan backend of the engine GPU allocator (see vulkan_gpu_memory.h).
 *
 * @par Français
 *          Backend Vulkan de l'allocateur GPU.
 *
 * @note    Abyssal Engine
 */

#include <string.h>

#include "rendering/vulkan/vulkan_gpu_memory.h"

uint64_t vulkan_handle_to_u64(const void* handle, size_t size)
{
	uint64_t value = 0;
	memcpy(&value, handle, size);
	return value;
}

static VkDeviceMemory memory_of(uint64_t value)
{
	VkDeviceMemory memory = VK_NULL_HANDLE;
	memcpy(&memory, &value, sizeof(memory));
	return memory;
}

static VkBuffer buffer_of(uint64_t value)
{
	VkBuffer buffer = VK_NULL_HANDLE;
	memcpy(&buffer, &value, sizeof(buffer));
	return buffer;
}

static VkImage image_of(uint64_t value)
{
	VkImage image = VK_NULL_HANDLE;
	memcpy(&image, &value, sizeof(image));
	return image;
}

void vulkan_gpu_memory_properties(VkPhysicalDevice physical_device, gpu_memory_properties* properties)
{
	VkPhysicalDeviceMemoryProperties memory;
	VkPhysicalDeviceMaintenance3Properties maintenance3;
	VkPhysicalDeviceProperties2 device;
	uint32_t i = 0;
	memset(properties, 0, sizeof(*properties));
	vkGetPhysicalDeviceMemoryProperties(physical_device, &memory);
	// Vulkan 1.1 core (the selected device is >= 1.1): maxMemoryAllocationSize
	// Cœur Vulkan 1.1 (le device choisi est >= 1.1)
	memset(&maintenance3, 0, sizeof(maintenance3));
	maintenance3.sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_MAINTENANCE_3_PROPERTIES;
	memset(&device, 0, sizeof(device));
	device.sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_PROPERTIES_2;
	device.pNext = &maintenance3;
	vkGetPhysicalDeviceProperties2(physical_device, &device);

	properties->type_count = (memory.memoryTypeCount < GPU_MEMORY_MAX_TYPES) ? memory.memoryTypeCount : GPU_MEMORY_MAX_TYPES;
	properties->heap_count = (memory.memoryHeapCount < GPU_MEMORY_MAX_HEAPS) ? memory.memoryHeapCount : GPU_MEMORY_MAX_HEAPS;
	for(i = 0; i < properties->type_count; i++)
	{
		properties->type_flags[i] = memory.memoryTypes[i].propertyFlags;
		properties->type_heap[i] = memory.memoryTypes[i].heapIndex;
	}
	for(i = 0; i < properties->heap_count; i++)
	{
		properties->heap_size[i] = memory.memoryHeaps[i].size;
		properties->heap_flags[i] = (0u != (memory.memoryHeaps[i].flags & VK_MEMORY_HEAP_DEVICE_LOCAL_BIT)) ? GPU_HEAP_DEVICE_LOCAL : 0u;
	}
	properties->buffer_image_granularity = device.properties.limits.bufferImageGranularity;
	properties->non_coherent_atom = device.properties.limits.nonCoherentAtomSize;
	properties->max_allocation_size = maintenance3.maxMemoryAllocationSize;
	properties->max_allocation_count = device.properties.limits.maxMemoryAllocationCount;
	properties->integrated = (uint8_t)(VK_PHYSICAL_DEVICE_TYPE_INTEGRATED_GPU == device.properties.deviceType);
}

/* ------------------------------------------------------------------ */
/* The seam                                                            */
/* ------------------------------------------------------------------ */

static gpu_alloc_result backend_allocate(void* user, uint32_t type_index, uint64_t size, const gpu_dedicated_target* dedicated,
                                         uint64_t* memory)
{
	vulkan_gpu_memory* gpu_memory = (vulkan_gpu_memory*)user;
	VkMemoryAllocateInfo info;
	VkMemoryDedicatedAllocateInfo dedicated_info;
	VkDeviceMemory handle = VK_NULL_HANDLE;
	if(gpu_memory->abandoned)
		return GPU_ALLOC_DRIVER_OOM; // no Vulkan call on an abandoned device / aucun appel Vulkan
	// Test hook: exactly what VK_ERROR_OUT_OF_DEVICE_MEMORY produces / ce que produirait le driver
	if(0u < gpu_memory->fail_next)
	{
		gpu_memory->fail_next--;
		return GPU_ALLOC_DRIVER_OOM;
	}
	memset(&info, 0, sizeof(info));
	info.sType = VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO;
	info.allocationSize = size;
	info.memoryTypeIndex = type_index;
	if(NULL != dedicated && (0u != dedicated->buffer || 0u != dedicated->image))
	{
		// Vulkan 1.1 core (VK_KHR_dedicated_allocation promoted) / cœur 1.1
		memset(&dedicated_info, 0, sizeof(dedicated_info));
		dedicated_info.sType = VK_STRUCTURE_TYPE_MEMORY_DEDICATED_ALLOCATE_INFO;
		dedicated_info.buffer = buffer_of(dedicated->buffer);
		dedicated_info.image = image_of(dedicated->image);
		info.pNext = &dedicated_info;
	}
	if(VK_SUCCESS != vkAllocateMemory(gpu_memory->device, &info, NULL, &handle))
		return GPU_ALLOC_DRIVER_OOM;
	*memory = vulkan_handle_to_u64(&handle, sizeof(handle));
	return GPU_ALLOC_OK;
}

static void backend_free(void* user, uint64_t memory)
{
	vulkan_gpu_memory* gpu_memory = (vulkan_gpu_memory*)user;
	// Abandoned device: the memory is left to the driver (process exit) / laissée au driver
	if(!gpu_memory->abandoned)
		vkFreeMemory(gpu_memory->device, memory_of(memory), NULL);
}

static gpu_alloc_result backend_map(void* user, uint64_t memory, void** pointer)
{
	vulkan_gpu_memory* gpu_memory = (vulkan_gpu_memory*)user;
	if(gpu_memory->abandoned)
		return GPU_ALLOC_DRIVER_OOM;
	return (VK_SUCCESS == vkMapMemory(gpu_memory->device, memory_of(memory), 0, VK_WHOLE_SIZE, 0, pointer)) ? GPU_ALLOC_OK
	                                                                                                      : GPU_ALLOC_DRIVER_OOM;
}

void vulkan_gpu_memory_init(vulkan_gpu_memory* gpu_memory, VkPhysicalDevice physical_device, VkDevice device,
                            engine_memory* memory, const engine_tuning* tuning)
{
	gpu_memory_properties properties;
	gpu_memory_backend backend;
	vulkan_gpu_memory_properties(physical_device, &properties);
	backend.user = gpu_memory;
	backend.allocate = backend_allocate;
	backend.free = backend_free;
	backend.map = backend_map;
	gpu_alloc_init(&(gpu_memory->allocator), memory, tuning, &properties, &backend);
	gpu_memory->device = device;
	gpu_memory->fail_next = 0;
	gpu_memory->abandoned = 0;
}

uint32_t vulkan_gpu_memory_shutdown(vulkan_gpu_memory* gpu_memory)
{
	if(VK_NULL_HANDLE == gpu_memory->device)
		return 0;
	const uint32_t live = gpu_alloc_destroy(&(gpu_memory->allocator));
	gpu_memory->device = VK_NULL_HANDLE;
	gpu_memory->abandoned = 0;
	return live;
}

void vulkan_gpu_memory_abandon(vulkan_gpu_memory* gpu_memory)
{
	gpu_memory->abandoned = 1;
}
