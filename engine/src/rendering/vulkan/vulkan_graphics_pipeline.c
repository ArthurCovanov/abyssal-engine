/**
 * @file    vulkan_graphics_pipeline.c
 * @brief   Vulkan objects of one graphics pipeline built from an application
 *          description (layout, shader modules, states, pipeline).
 *
 * @details No allocation by the engine (fixed-size arrays at the engine
 *          maxima; driver objects only), no file IO.
 *
 * @par Français
 *          Objets Vulkan d'un pipeline graphique construits à partir d'une
 *          description ; tableaux de taille fixe, aucune allocation du moteur.
 *
 * @note    Abyssal Engine
 */

#include <stdio.h>
#include <string.h>

#include "rendering/description/graphics_pipeline_description.h"
#include "rendering/description/pipeline_layout_description.h"
#include "rendering/description/vertex_input_description.h"
#include "rendering/vulkan/vulkan_graphics_pipeline.h"
#include "rendering/vulkan/vulkan_pipeline_state.h"
#include "rendering/vulkan/vulkan_shader.h"
#include "rendering/vulkan/vulkan_vertex_input.h"

/** GPU limits of the layout and the vertex input: 0 or a VULKAN_PIPELINE_*_LIMIT_FAILURE step code. */
static int limits_check(const VkPhysicalDeviceLimits* device_limits, const abyssal_engine_graphics_pipeline_desc* desc)
{
	pipeline_layout_limits layout_limits;
	vertex_input_limits input_limits;
	if(graphics_pipeline_color_attachment_count(&(desc->attachments)) > device_limits->maxColorAttachments)
	{
		fprintf(stderr, "colour attachments exceed maxColorAttachments of the GPU!\n");
		return VULKAN_PIPELINE_ATTACHMENT_LIMIT_FAILURE;
	}
	vulkan_pipeline_layout_limits(device_limits, &layout_limits);
	if(PIPELINE_LAYOUT_CHECK_OK != pipeline_layout_check_limits(&(desc->layout), &layout_limits))
	{
		fprintf(stderr, "pipeline layout exceeds the descriptor limits of the GPU!\n");
		return VULKAN_PIPELINE_LAYOUT_LIMIT_FAILURE;
	}
	vulkan_vertex_input_limits(device_limits, &input_limits);
	if(VERTEX_INPUT_CHECK_OK != vertex_input_check_limits(&(desc->vertex_input), &input_limits))
	{
		fprintf(stderr, "vertex input exceeds the vertex input limits of the GPU!\n");
		return VULKAN_PIPELINE_VERTEX_LIMIT_FAILURE;
	}
	return 0;
}

/** vkCreateGraphicsPipelines from the description and an existing layout: 0 or a step code. */
static int pipeline_object_create(VkDevice device, VkPipelineCache cache, VkRenderPass render_pass,
                                  const abyssal_engine_graphics_pipeline_desc* desc, VkPipelineLayout layout, VkPipeline* out)
{
	VkShaderModule modules[ABYSSAL_ENGINE_MAX_SHADERS];
	VkPipelineShaderStageCreateInfo stages[ABYSSAL_ENGINE_MAX_SHADERS];
	if(!vulkan_shader_stages_create(device, desc->shaders, desc->shader_count, modules, stages))
		return VULKAN_PIPELINE_SHADER_FAILURE;

	vulkan_vertex_input vertex_input;
	vulkan_vertex_input_translate(&(desc->vertex_input), &vertex_input);
	VkPipelineVertexInputStateCreateInfo vertex_input_state = vulkan_vertex_input_state(&vertex_input);

	vulkan_pipeline_state states;
	vulkan_pipeline_state_translate(&(desc->state), graphics_pipeline_color_attachment_count(&(desc->attachments)), &states);
	VkPipelineColorBlendStateCreateInfo color_blend = vulkan_pipeline_color_blend_state(&states);

	// Engine-owned: one dynamic viewport and scissor (set to the swapchain extent when recording)
	// Imposé par le moteur : un viewport et un scissor dynamiques (étendue de la swapchain)
	VkPipelineViewportStateCreateInfo viewport_state;
	memset(&viewport_state, 0, sizeof(viewport_state));
	viewport_state.sType = VK_STRUCTURE_TYPE_PIPELINE_VIEWPORT_STATE_CREATE_INFO;
	viewport_state.viewportCount = 1;
	viewport_state.scissorCount = 1;
	const VkDynamicState dynamic_states[] = { VK_DYNAMIC_STATE_VIEWPORT, VK_DYNAMIC_STATE_SCISSOR };
	VkPipelineDynamicStateCreateInfo dynamic_state;
	memset(&dynamic_state, 0, sizeof(dynamic_state));
	dynamic_state.sType = VK_STRUCTURE_TYPE_PIPELINE_DYNAMIC_STATE_CREATE_INFO;
	dynamic_state.dynamicStateCount = (uint32_t)(sizeof(dynamic_states) / sizeof(dynamic_states[0]));
	dynamic_state.pDynamicStates = dynamic_states;

	VkGraphicsPipelineCreateInfo create_info;
	memset(&create_info, 0, sizeof(create_info));
	create_info.sType = VK_STRUCTURE_TYPE_GRAPHICS_PIPELINE_CREATE_INFO;
	create_info.stageCount = desc->shader_count;
	create_info.pStages = stages;
	create_info.pVertexInputState = &vertex_input_state;
	create_info.pInputAssemblyState = &(states.input_assembly);
	create_info.pViewportState = &viewport_state;
	create_info.pRasterizationState = &(states.rasterization);
	create_info.pMultisampleState = &(states.multisample);
	// Always set (the pre-v7 pipeline passed NULL): ignored by Vulkan while the subpass has no
	// depth/stencil attachment, required once depth attachments exist (phase 8). Keep it.
	// Toujours renseigné : ignoré sans attachement de profondeur, requis ensuite (phase 8).
	create_info.pDepthStencilState = &(states.depth_stencil);
	create_info.pColorBlendState = &color_blend;
	create_info.pDynamicState = &dynamic_state;
	create_info.layout = layout;
	create_info.renderPass = render_pass;
	create_info.subpass = 0;
	create_info.basePipelineHandle = VK_NULL_HANDLE;

	// cache VK_NULL_HANDLE (no cache: its creation failed) is valid / sans cache : valide
	VkResult result = vkCreateGraphicsPipelines(device, cache, 1, &create_info, NULL, out);
	// Modules are only needed while the pipeline is created / modules utiles seulement pendant la création
	vulkan_shader_modules_destroy(device, modules, desc->shader_count);
	if(VK_SUCCESS != result)
	{
		fprintf(stderr, "failed to create graphics pipeline!\n");
		*out = VK_NULL_HANDLE;
		return VULKAN_PIPELINE_CREATE_FAILURE;
	}
	return 0;
}

int vulkan_graphics_pipeline_create(VkDevice device, VkPipelineCache cache, const VkPhysicalDeviceLimits* limits,
                                    VkRenderPass render_pass, const abyssal_engine_graphics_pipeline_desc* desc,
                                    const VkDescriptorSetLayout* shared_sets, vulkan_graphics_pipeline* out)
{
	int code = 0;
	int created = 0;
	memset(out, 0, sizeof(*out));
	if(0 != (code = limits_check(limits, desc)))
		return code;
	if(NULL != shared_sets)
		created = vulkan_pipeline_layout_create_shared(device, &(desc->layout), shared_sets, &(out->layout));
	else
		created = vulkan_pipeline_layout_create(device, &(desc->layout), &(out->layout));
	if(!created)
		return VULKAN_PIPELINE_LAYOUT_FAILURE;
	if(0 != (code = pipeline_object_create(device, cache, render_pass, desc, out->layout.layout, &(out->pipeline))))
	{
		vulkan_graphics_pipeline_destroy(device, out);
		return code;
	}
	return 0;
}

void vulkan_graphics_pipeline_destroy(VkDevice device, vulkan_graphics_pipeline* pipeline)
{
	// Pipeline before the layout it was created with / le pipeline avant son layout
	if(VK_NULL_HANDLE != pipeline->pipeline)
		vkDestroyPipeline(device, pipeline->pipeline, NULL);
	pipeline->pipeline = VK_NULL_HANDLE;
	vulkan_pipeline_layout_destroy(device, &(pipeline->layout));
}
