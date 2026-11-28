/**
 * @file    vulkan_binding.c
 * @brief   Vulkan set layouts, descriptor pools and descriptor sets (see
 *          vulkan_binding.h).
 *
 * @details STUB (build wiring), being written by the lead (DESIGN-0003 S6).
 *
 * @par Français
 *          Layouts de sets, pools de descripteurs et descriptor sets Vulkan.
 *
 * @note    Abyssal Engine
 */

#include <string.h>

#include "rendering/vulkan/vulkan_binding.h"
#include "rendering/vulkan/vulkan_buffer.h"
#include "rendering/vulkan/vulkan_renderer.h"

VkDescriptorSetLayout vulkan_set_layout_handle(VkDevice device, struct renderer_set_layout* layout)
{
	(void)device;
	return layout->layout;
}

int renderer_get_device_caps(const renderer* r, renderer_device_caps* caps)
{
	(void)r;
	memset(caps, 0, sizeof(*caps));
	return 0;
}

uint64_t renderer_buffer_copy_offset(const renderer_buffer* buffer, uint32_t copy)
{
	return vulkan_buffer_copy_offset(buffer, copy);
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
	(void)r;
	(void)layout;
	return CREATE_RETURN_INFO(ENGINE_STATE_EXCEPTION);
}

void renderer_release_set_layout(renderer* r, renderer_set_layout* layout)
{
	(void)r;
	layout->layout = VK_NULL_HANDLE;
}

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
	(void)r;
	(void)pool;
	(void)capacity;
	return CREATE_RETURN_INFO(ENGINE_STATE_EXCEPTION);
}

void renderer_release_descriptor_pool(renderer* r, renderer_descriptor_pool* pool)
{
	(void)r;
	memset(pool, 0, sizeof(*pool));
}

AbyssalReturnInfo renderer_binding_set_allocate(renderer* r, renderer_binding_set* set, renderer_descriptor_pool* pool,
                                                renderer_set_layout* layout, int* pool_full)
{
	(void)r;
	(void)set;
	(void)pool;
	(void)layout;
	*pool_full = 0;
	return CREATE_RETURN_INFO(ENGINE_STATE_EXCEPTION);
}

void renderer_binding_set_write(renderer* r, renderer_binding_set* set, const renderer_descriptor_write* writes, uint32_t count)
{
	(void)r;
	(void)set;
	(void)writes;
	(void)count;
}

void renderer_release_binding_set(renderer* r, renderer_binding_set* set)
{
	(void)r;
	memset(set, 0, sizeof(*set));
}

void renderer_cmd_bind_binding_set(renderer* r, const renderer_pipeline* pipeline, uint32_t set_index,
                                   const renderer_binding_set* set, uint32_t dynamic_offset_count, const uint32_t* dynamic_offsets)
{
	(void)r;
	(void)pipeline;
	(void)set_index;
	(void)set;
	(void)dynamic_offset_count;
	(void)dynamic_offsets;
}

void renderer_test_fail_descriptor_pools(renderer* r, uint32_t count)
{
	(void)r;
	(void)count;
}
