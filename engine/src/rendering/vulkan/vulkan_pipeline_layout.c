/**
 * @file    vulkan_pipeline_layout.c
 * @brief   Vulkan translation of the application pipeline layout.
 *
 * @details Called once when the device-level objects are created, never on
 *          the frame path. The description was validated at
 *          abyssal_engine_create, so every type and stage here is a known one.
 *
 * @par Français
 *          Traduction Vulkan du pipeline layout, appelée une fois à la
 *          création des objets de niveau device, jamais pendant la frame.
 *
 * @note    Abyssal Engine
 */

#include <stddef.h>
#include <stdio.h>
#include <string.h>

#include "rendering/vulkan/vulkan_pipeline_layout.h"
#include "rendering/vulkan/vulkan_shader.h"

/** Vulkan descriptor type of each abyssal_engine_descriptor_type (index = type). */
static const VkDescriptorType k_vulkan_descriptor_types[ABYSSAL_DESCRIPTOR_TYPE_COUNT] = {
	VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER,  /* ABYSSAL_DESCRIPTOR_UNIFORM_BUFFER */
	VK_DESCRIPTOR_TYPE_STORAGE_BUFFER,  /* ABYSSAL_DESCRIPTOR_STORAGE_BUFFER */
	VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE,   /* ABYSSAL_DESCRIPTOR_SAMPLED_IMAGE */
	VK_DESCRIPTOR_TYPE_SAMPLER,         /* ABYSSAL_DESCRIPTOR_SAMPLER */
	VK_DESCRIPTOR_TYPE_STORAGE_IMAGE,   /* ABYSSAL_DESCRIPTOR_STORAGE_IMAGE */
	VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER_DYNAMIC,  /* ABYSSAL_DESCRIPTOR_UNIFORM_BUFFER_DYNAMIC */
	VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER   /* ABYSSAL_DESCRIPTOR_COMBINED_IMAGE_SAMPLER */
};

VkDescriptorType vulkan_descriptor_type(abyssal_engine_descriptor_type type)
{
	return ((uint32_t)type < (uint32_t)ABYSSAL_DESCRIPTOR_TYPE_COUNT) ? k_vulkan_descriptor_types[type] : VK_DESCRIPTOR_TYPE_MAX_ENUM;
}

void vulkan_pipeline_layout_limits(const VkPhysicalDeviceLimits* device_limits, pipeline_layout_limits* limits)
{
	memset(limits, 0, sizeof(*limits));
	limits->max_per_stage_descriptors[ABYSSAL_DESCRIPTOR_UNIFORM_BUFFER] = device_limits->maxPerStageDescriptorUniformBuffers;
	limits->max_per_stage_descriptors[ABYSSAL_DESCRIPTOR_STORAGE_BUFFER] = device_limits->maxPerStageDescriptorStorageBuffers;
	limits->max_per_stage_descriptors[ABYSSAL_DESCRIPTOR_SAMPLED_IMAGE] = device_limits->maxPerStageDescriptorSampledImages;
	limits->max_per_stage_descriptors[ABYSSAL_DESCRIPTOR_SAMPLER] = device_limits->maxPerStageDescriptorSamplers;
	limits->max_per_stage_descriptors[ABYSSAL_DESCRIPTOR_STORAGE_IMAGE] = device_limits->maxPerStageDescriptorStorageImages;
	// Mirrors of the group limits (read through the group's main entry, see pipeline_layout_description.h)
	// Miroirs des limites de groupe (lues par l'entrée principale du groupe, voir pipeline_layout_description.h)
	limits->max_per_stage_descriptors[ABYSSAL_DESCRIPTOR_UNIFORM_BUFFER_DYNAMIC] = device_limits->maxPerStageDescriptorUniformBuffers;
	limits->max_per_stage_descriptors[ABYSSAL_DESCRIPTOR_COMBINED_IMAGE_SAMPLER] = device_limits->maxPerStageDescriptorSamplers;
	limits->max_per_layout_descriptors[ABYSSAL_DESCRIPTOR_UNIFORM_BUFFER] = device_limits->maxDescriptorSetUniformBuffers;
	limits->max_per_layout_descriptors[ABYSSAL_DESCRIPTOR_STORAGE_BUFFER] = device_limits->maxDescriptorSetStorageBuffers;
	limits->max_per_layout_descriptors[ABYSSAL_DESCRIPTOR_SAMPLED_IMAGE] = device_limits->maxDescriptorSetSampledImages;
	limits->max_per_layout_descriptors[ABYSSAL_DESCRIPTOR_SAMPLER] = device_limits->maxDescriptorSetSamplers;
	limits->max_per_layout_descriptors[ABYSSAL_DESCRIPTOR_STORAGE_IMAGE] = device_limits->maxDescriptorSetStorageImages;
	limits->max_per_layout_descriptors[ABYSSAL_DESCRIPTOR_UNIFORM_BUFFER_DYNAMIC] = device_limits->maxDescriptorSetUniformBuffersDynamic;
	limits->max_per_layout_descriptors[ABYSSAL_DESCRIPTOR_COMBINED_IMAGE_SAMPLER] = device_limits->maxDescriptorSetSamplers;
	limits->max_per_stage_resources = device_limits->maxPerStageResources;
}

/** Create the VkDescriptorSetLayout of one described set. 1 on success. */
static int set_layout_create(VkDevice device, const abyssal_engine_descriptor_set_layout_desc* set, VkDescriptorSetLayout* out)
{
	VkDescriptorSetLayoutBinding bindings[ABYSSAL_ENGINE_MAX_SET_BINDINGS];
	VkDescriptorSetLayoutCreateInfo create_info;
	uint32_t i = 0;
	memset(bindings, 0, sizeof(bindings));
	for(i = 0; i < set->binding_count; i++)
	{
		bindings[i].binding = set->bindings[i].binding;
		bindings[i].descriptorType = vulkan_descriptor_type(set->bindings[i].type);
		bindings[i].descriptorCount = set->bindings[i].count;
		bindings[i].stageFlags = vulkan_shader_stage_flags(set->bindings[i].stage_flags);
		bindings[i].pImmutableSamplers = NULL;
	}
	memset(&create_info, 0, sizeof(create_info));
	create_info.sType = VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO;
	create_info.bindingCount = set->binding_count;
	create_info.pBindings = (0 < set->binding_count) ? bindings : NULL;
	return VK_SUCCESS == vkCreateDescriptorSetLayout(device, &create_info, NULL, out);
}

/** Create out->layout from out->set_layouts (already filled) and the push constant ranges of desc. 1 on success. */
static int pipeline_layout_object_create(VkDevice device, const abyssal_engine_pipeline_layout_desc* desc, vulkan_pipeline_layout* out)
{
	VkPushConstantRange ranges[ABYSSAL_ENGINE_MAX_PUSH_CONSTANT_RANGES];
	VkPipelineLayoutCreateInfo create_info;
	uint32_t i = 0;
	memset(ranges, 0, sizeof(ranges));
	for(i = 0; i < desc->push_constant_range_count; i++)
	{
		ranges[i].stageFlags = vulkan_shader_stage_flags(desc->push_constant_ranges[i].stage_flags);
		ranges[i].offset = desc->push_constant_ranges[i].offset;
		ranges[i].size = desc->push_constant_ranges[i].size;
	}
	memset(&create_info, 0, sizeof(create_info));
	create_info.sType = VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO;
	create_info.setLayoutCount = out->set_layout_count;
	create_info.pSetLayouts = (0 < out->set_layout_count) ? out->set_layouts : NULL;
	create_info.pushConstantRangeCount = desc->push_constant_range_count;
	create_info.pPushConstantRanges = (0 < desc->push_constant_range_count) ? ranges : NULL;
	if(VK_SUCCESS != vkCreatePipelineLayout(device, &create_info, NULL, &(out->layout)))
	{
		fprintf(stderr, "failed to create pipeline layout!\n");
		out->layout = VK_NULL_HANDLE;
		vulkan_pipeline_layout_destroy(device, out);
		return 0;
	}
	return 1;
}

int vulkan_pipeline_layout_create(VkDevice device, const abyssal_engine_pipeline_layout_desc* desc, vulkan_pipeline_layout* out)
{
	uint32_t i = 0;
	memset(out, 0, sizeof(*out));
	out->owns_set_layouts = 1u;
	for(i = 0; i < desc->set_layout_count; i++)
	{
		if(!set_layout_create(device, &(desc->set_layouts[i]), &(out->set_layouts[i])))
		{
			fprintf(stderr, "failed to create descriptor set layout %u!\n", (unsigned)i);
			out->set_layouts[i] = VK_NULL_HANDLE;
			vulkan_pipeline_layout_destroy(device, out);
			return 0;
		}
		out->set_layout_count = i + 1u;
	}
	return pipeline_layout_object_create(device, desc, out);
}

int vulkan_pipeline_layout_create_shared(VkDevice device, const abyssal_engine_pipeline_layout_desc* desc,
                                         const VkDescriptorSetLayout* shared_sets, vulkan_pipeline_layout* out)
{
	uint32_t i = 0;
	memset(out, 0, sizeof(*out));
	// Borrowed from the engine cache: one object per distinct content / empruntés au cache de l'engine
	for(i = 0; i < desc->set_layout_count; i++)
		out->set_layouts[i] = shared_sets[i];
	out->set_layout_count = desc->set_layout_count;
	return pipeline_layout_object_create(device, desc, out);
}

void vulkan_pipeline_layout_destroy(VkDevice device, vulkan_pipeline_layout* layout)
{
	uint32_t i = 0;
	if(VK_NULL_HANDLE != layout->layout)
		vkDestroyPipelineLayout(device, layout->layout, NULL);
	layout->layout = VK_NULL_HANDLE;
	for(i = 0; i < layout->set_layout_count; i++)
	{
		if(VK_NULL_HANDLE != layout->set_layouts[i] && layout->owns_set_layouts)
			vkDestroyDescriptorSetLayout(device, layout->set_layouts[i], NULL);
		layout->set_layouts[i] = VK_NULL_HANDLE;
	}
	layout->set_layout_count = 0;
	layout->owns_set_layouts = 0;
}
