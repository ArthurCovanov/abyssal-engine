/**
 * @file    vulkan_shader.c
 * @brief   Vulkan translation of the application shader descriptions.
 *
 * @details Called when the graphics pipeline is (re)built, never on the frame
 *          path. The descriptions were validated at abyssal_engine_create
 *          (rendering/description/shader_description.c), so every stage here
 *          is a known one.
 *
 * @par Français
 *          Traduction Vulkan des descriptions de shaders, appelée à la
 *          (re)construction du pipeline, jamais pendant la frame.
 *
 * @note    Abyssal Engine
 */

#include <stddef.h>
#include <stdio.h>
#include <string.h>

#include "rendering/vulkan/vulkan_shader.h"

/** Vulkan stage bit of each abyssal_engine_shader_stage (index = stage). */
static const VkShaderStageFlagBits k_vulkan_shader_stage_bits[ABYSSAL_SHADER_STAGE_COUNT] = {
	VK_SHADER_STAGE_VERTEX_BIT,                  /* ABYSSAL_SHADER_STAGE_VERTEX */
	VK_SHADER_STAGE_FRAGMENT_BIT,                /* ABYSSAL_SHADER_STAGE_FRAGMENT */
	VK_SHADER_STAGE_COMPUTE_BIT,                 /* ABYSSAL_SHADER_STAGE_COMPUTE */
	VK_SHADER_STAGE_GEOMETRY_BIT,                /* ABYSSAL_SHADER_STAGE_GEOMETRY */
	VK_SHADER_STAGE_TESSELLATION_CONTROL_BIT,    /* ABYSSAL_SHADER_STAGE_TESSELLATION_CONTROL */
	VK_SHADER_STAGE_TESSELLATION_EVALUATION_BIT  /* ABYSSAL_SHADER_STAGE_TESSELLATION_EVALUATION */
};

VkShaderStageFlags vulkan_shader_stage_flags(uint32_t stage_flags)
{
	VkShaderStageFlags flags = 0;
	uint32_t stage = 0;
	for(stage = 0; stage < (uint32_t)ABYSSAL_SHADER_STAGE_COUNT; stage++)
	{
		if(0 != (stage_flags & ABYSSAL_SHADER_STAGE_BIT(stage)))
			flags |= k_vulkan_shader_stage_bits[stage];
	}
	return flags;
}

int vulkan_shader_stages_create(VkDevice device,
                                const abyssal_engine_shader_desc* shaders,
                                uint32_t count,
                                VkShaderModule* modules,
                                VkPipelineShaderStageCreateInfo* stages)
{
	uint32_t i = 0;
	for(i = 0; i < count; i++)
		modules[i] = VK_NULL_HANDLE;
	for(i = 0; i < count; i++)
	{
		VkShaderModuleCreateInfo create_info;
		memset(&create_info, 0, sizeof(create_info));
		create_info.sType = VK_STRUCTURE_TYPE_SHADER_MODULE_CREATE_INFO;
		create_info.codeSize = shaders[i].size_bytes;
		create_info.pCode = shaders[i].code;
		if(VK_SUCCESS != vkCreateShaderModule(device, &create_info, NULL, &(modules[i])))
		{
			fprintf(stderr, "failed to create shader module %u (stage %u)!\n", (unsigned)i, (unsigned)shaders[i].stage);
			modules[i] = VK_NULL_HANDLE;
			vulkan_shader_modules_destroy(device, modules, count);
			return 0;
		}
		memset(&(stages[i]), 0, sizeof(stages[i]));
		stages[i].sType = VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO;
		stages[i].stage = k_vulkan_shader_stage_bits[shaders[i].stage];
		stages[i].module = modules[i];
		stages[i].pName = shaders[i].entry_point;
	}
	return 1;
}

void vulkan_shader_modules_destroy(VkDevice device, VkShaderModule* modules, uint32_t count)
{
	uint32_t i = 0;
	for(i = 0; i < count; i++)
	{
		if(VK_NULL_HANDLE != modules[i])
			vkDestroyShaderModule(device, modules[i], NULL);
		modules[i] = VK_NULL_HANDLE;
	}
}
