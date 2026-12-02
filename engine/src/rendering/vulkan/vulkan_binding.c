/**
 * @file    vulkan_binding.c
 * @brief   Vulkan set layouts, descriptor pools and descriptor sets (see
 *          vulkan_binding.h).
 *
 * @details Set layouts are created on demand from the engine cache key (one
 *          object per distinct content). Pools are created with
 *          FREE_DESCRIPTOR_SET so binding sets go back one by one; a full or
 *          fragmented pool is reported as pool_full (the engine tries another
 *          pool or creates one). Descriptor writes are batched on the stack.
 *          Binding and every release: no wait, no host allocation.
 *
 * @par Français
 *          Layouts de sets créés à la demande, pools à libération individuelle,
 *          écritures de descripteurs par lots sur la pile.
 *
 * @note    Abyssal Engine
 */

#include <stdio.h>
#include <string.h>

#include "rendering/vulkan/vulkan_binding.h"
#include "rendering/vulkan/vulkan_buffer.h"
#include "rendering/vulkan/vulkan_pipeline_layout.h"
#include "rendering/vulkan/vulkan_renderer.h"
#include "rendering/vulkan/vulkan_shader.h"
#include "rendering/vulkan/vulkan_texture.h"

/** Descriptor writes sent per vkUpdateDescriptorSets call (stack batch). */
#define BINDING_WRITE_BATCH 16u

/* ------------------------------------------------------------------ */
/* Device capabilities, buffer copies                                  */
/* ------------------------------------------------------------------ */

int renderer_get_device_caps(const renderer* r, renderer_device_caps* caps)
{
	if(!r->deviceReady)
	{
		memset(caps, 0, sizeof(*caps));
		return 0;
	}
	*caps = r->vk.deviceCaps;
	return 1;
}

uint64_t renderer_buffer_copy_offset(const renderer_buffer* buffer, uint32_t copy)
{
	return vulkan_buffer_copy_offset(buffer, copy);
}

/* ------------------------------------------------------------------ */
/* Set layouts                                                         */
/* ------------------------------------------------------------------ */

VkDescriptorSetLayout vulkan_set_layout_handle(VkDevice device, struct renderer_set_layout* layout)
{
	VkDescriptorSetLayoutBinding bindings[ABYSSAL_ENGINE_MAX_SET_BINDINGS];
	VkDescriptorSetLayoutCreateInfo info;
	uint32_t i = 0;
	if(VK_NULL_HANDLE != layout->layout)
		return layout->layout;
	if(VK_NULL_HANDLE == device || NULL == layout->key)
		return VK_NULL_HANDLE;
	memset(bindings, 0, sizeof(bindings));
	for(i = 0; i < layout->key->binding_count; i++)
	{
		const abyssal_engine_descriptor_binding* binding = &(layout->key->bindings[i]);
		bindings[i].binding = binding->binding;
		bindings[i].descriptorType = vulkan_descriptor_type(binding->type);
		bindings[i].descriptorCount = binding->count;
		bindings[i].stageFlags = vulkan_shader_stage_flags(binding->stage_flags);
		bindings[i].pImmutableSamplers = NULL;
	}
	memset(&info, 0, sizeof(info));
	info.sType = VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO;
	info.bindingCount = layout->key->binding_count;
	info.pBindings = (0u < layout->key->binding_count) ? bindings : NULL;
	if(VK_SUCCESS != vkCreateDescriptorSetLayout(device, &info, NULL, &(layout->layout)))
	{
		fprintf(stderr, "failed to create a descriptor set layout!\n");
		layout->layout = VK_NULL_HANDLE;
	}
	return layout->layout;
}

size_t renderer_set_layout_size(void)
{
	return sizeof(struct renderer_set_layout);
}

void renderer_set_layout_init(renderer_set_layout* layout, const set_layout_key* key)
{
	layout->key = key;
	layout->layout = VK_NULL_HANDLE;
}

AbyssalReturnInfo renderer_set_layout_ensure(renderer* r, renderer_set_layout* layout)
{
	if(!r->deviceReady || VK_NULL_HANDLE == r->vk.logicalDevice)
		return CREATE_RETURN_INFO(ENGINE_STATE_EXCEPTION);
	if(VK_NULL_HANDLE == vulkan_set_layout_handle(r->vk.logicalDevice, layout))
		return CREATE_RETURN_INFO(GPU_OUT_OF_MEMORY_EXCEPTION);
	return CREATE_RETURN_INFO(RETURN_SUCCESS);
}

void renderer_release_set_layout(renderer* r, renderer_set_layout* layout)
{
	if(VK_NULL_HANDLE != layout->layout && VK_NULL_HANDLE != vulkan_destroy_device(&(r->vk)))
		vkDestroyDescriptorSetLayout(r->vk.logicalDevice, layout->layout, NULL);
	layout->layout = VK_NULL_HANDLE;
}

/* ------------------------------------------------------------------ */
/* Descriptor pools                                                    */
/* ------------------------------------------------------------------ */

size_t renderer_descriptor_pool_size(void)
{
	return sizeof(struct renderer_descriptor_pool);
}

size_t renderer_binding_set_size(void)
{
	return sizeof(struct renderer_binding_set);
}

AbyssalReturnInfo renderer_descriptor_pool_create(renderer* r, renderer_descriptor_pool* pool, const descriptor_pool_counts* capacity)
{
	VkDescriptorPoolSize sizes[ABYSSAL_DESCRIPTOR_TYPE_COUNT];
	VkDescriptorPoolCreateInfo info;
	uint32_t count = 0;
	uint32_t t = 0;
	memset(pool, 0, sizeof(*pool));
	if(!r->deviceReady || VK_NULL_HANDLE == r->vk.logicalDevice)
		return CREATE_RETURN_INFO(ENGINE_STATE_EXCEPTION);
	if(0u < r->vk.failDescriptorPools)
	{
		// TEST ONLY: what a driver out of memory returns / ce que rend un driver sans mémoire
		r->vk.failDescriptorPools--;
		return CREATE_RETURN_INFO(GPU_OUT_OF_MEMORY_EXCEPTION);
	}
	memset(sizes, 0, sizeof(sizes));
	for(t = 0; t < (uint32_t)ABYSSAL_DESCRIPTOR_TYPE_COUNT; t++)
	{
		// Declared-only types (no binding set can name them) take no room / types déclarés seulement : aucune place
		if(0u == capacity->descriptors[t] || ABYSSAL_DESCRIPTOR_STORAGE_IMAGE == (abyssal_engine_descriptor_type)t)
			continue;
		sizes[count].type = vulkan_descriptor_type((abyssal_engine_descriptor_type)t);
		sizes[count].descriptorCount = capacity->descriptors[t];
		count++;
	}
	memset(&info, 0, sizeof(info));
	info.sType = VK_STRUCTURE_TYPE_DESCRIPTOR_POOL_CREATE_INFO;
	info.flags = VK_DESCRIPTOR_POOL_CREATE_FREE_DESCRIPTOR_SET_BIT; // sets freed one by one / sets libérés un par un
	info.maxSets = (0u < capacity->sets) ? capacity->sets : 1u;
	info.poolSizeCount = count;
	info.pPoolSizes = (0u < count) ? sizes : NULL;
	if(VK_SUCCESS != vkCreateDescriptorPool(r->vk.logicalDevice, &info, NULL, &(pool->pool)))
	{
		pool->pool = VK_NULL_HANDLE;
		return CREATE_RETURN_INFO(GPU_OUT_OF_MEMORY_EXCEPTION);
	}
	return CREATE_RETURN_INFO(RETURN_SUCCESS);
}

void renderer_release_descriptor_pool(renderer* r, renderer_descriptor_pool* pool)
{
	if(VK_NULL_HANDLE != pool->pool && VK_NULL_HANDLE != vulkan_destroy_device(&(r->vk)))
		vkDestroyDescriptorPool(r->vk.logicalDevice, pool->pool, NULL);
	memset(pool, 0, sizeof(*pool));
}

void renderer_test_fail_descriptor_pools(renderer* r, uint32_t count)
{
	r->vk.failDescriptorPools = count;
}

/* ------------------------------------------------------------------ */
/* Binding sets                                                        */
/* ------------------------------------------------------------------ */

AbyssalReturnInfo renderer_binding_set_allocate(renderer* r, renderer_binding_set* set, renderer_descriptor_pool* pool,
                                                renderer_set_layout* layout, int* pool_full)
{
	VkDescriptorSetAllocateInfo info;
	*pool_full = 0;
	memset(set, 0, sizeof(*set));
	AbyssalReturnInfo ensured = renderer_set_layout_ensure(r, layout);
	if(RETURN_SUCCESS != ensured.code)
		return ensured;
	memset(&info, 0, sizeof(info));
	info.sType = VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO;
	info.descriptorPool = pool->pool;
	info.descriptorSetCount = 1;
	info.pSetLayouts = &(layout->layout);
	const VkResult result = vkAllocateDescriptorSets(r->vk.logicalDevice, &info, &(set->set));
	if(VK_SUCCESS == result)
	{
		set->pool = pool->pool;
		return CREATE_RETURN_INFO(RETURN_SUCCESS);
	}
	set->set = VK_NULL_HANDLE;
	// No room (or fragmented): not an error, the engine tries another pool / pas de place : un autre pool
	if(VK_ERROR_OUT_OF_POOL_MEMORY == result || VK_ERROR_FRAGMENTED_POOL == result)
	{
		*pool_full = 1;
		return CREATE_RETURN_INFO(RETURN_SUCCESS);
	}
	return CREATE_RETURN_INFO(GPU_OUT_OF_MEMORY_EXCEPTION);
}

void renderer_binding_set_write(renderer* r, renderer_binding_set* set, const renderer_descriptor_write* writes, uint32_t count)
{
	VkWriteDescriptorSet batch[BINDING_WRITE_BATCH];
	VkDescriptorBufferInfo buffers[BINDING_WRITE_BATCH];
	VkDescriptorImageInfo images[BINDING_WRITE_BATCH];
	uint32_t done = 0;
	while(done < count)
	{
		uint32_t n = 0;
		memset(batch, 0, sizeof(batch));
		memset(buffers, 0, sizeof(buffers));
		memset(images, 0, sizeof(images));
		for(n = 0; n < BINDING_WRITE_BATCH && done + n < count; n++)
		{
			const renderer_descriptor_write* write = &(writes[done + n]);
			VkWriteDescriptorSet* out = &(batch[n]);
			out->sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET;
			out->dstSet = set->set;
			out->dstBinding = write->binding;
			out->dstArrayElement = write->array_element;
			out->descriptorCount = 1;
			out->descriptorType = vulkan_descriptor_type(write->type);
			switch(write->type)
			{
			case ABYSSAL_DESCRIPTOR_UNIFORM_BUFFER:
			case ABYSSAL_DESCRIPTOR_STORAGE_BUFFER:
			case ABYSSAL_DESCRIPTOR_UNIFORM_BUFFER_DYNAMIC:
				buffers[n].buffer = write->buffer->buffer;
				buffers[n].offset = write->offset;
				buffers[n].range = write->range;
				out->pBufferInfo = &(buffers[n]);
				break;
			default:
				images[n].sampler = (NULL != write->sampler) ? write->sampler->sampler : VK_NULL_HANDLE;
				images[n].imageView = (NULL != write->texture) ? write->texture->view : VK_NULL_HANDLE;
				images[n].imageLayout = (NULL != write->texture) ? VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL : VK_IMAGE_LAYOUT_UNDEFINED;
				out->pImageInfo = &(images[n]);
				break;
			}
		}
		vkUpdateDescriptorSets(r->vk.logicalDevice, n, batch, 0, NULL);
		done += n;
	}
}

void renderer_release_binding_set(renderer* r, renderer_binding_set* set)
{
	if(VK_NULL_HANDLE != set->set && VK_NULL_HANDLE != set->pool && VK_NULL_HANDLE != vulkan_destroy_device(&(r->vk)))
		(void)vkFreeDescriptorSets(r->vk.logicalDevice, set->pool, 1, &(set->set));
	memset(set, 0, sizeof(*set));
}

void renderer_cmd_bind_binding_set(renderer* r, const renderer_pipeline* pipeline, uint32_t set_index,
                                   const renderer_binding_set* set, uint32_t dynamic_offset_count, const uint32_t* dynamic_offsets)
{
	vkCmdBindDescriptorSets(r->vk.frameCommandBuffer, VK_PIPELINE_BIND_POINT_GRAPHICS, pipeline->gpu.layout.layout, set_index, 1,
	                        &(set->set), dynamic_offset_count, (0u < dynamic_offset_count) ? dynamic_offsets : NULL);
}
