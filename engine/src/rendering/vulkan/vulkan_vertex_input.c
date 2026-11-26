/**
 * @file    vulkan_vertex_input.c
 * @brief   Vulkan translation of the application vertex input.
 *
 * @details Called when the graphics pipeline is (re)built, never on the
 *          frame path. The description was validated at abyssal_engine_create,
 *          so every format and rate here is a known one.
 *
 * @par Français
 *          Traduction Vulkan des entrées vertex, appelée à la (re)construction
 *          du pipeline, jamais pendant la frame.
 *
 * @note    Abyssal Engine
 */

#include <stddef.h>
#include <string.h>

#include "rendering/vulkan/vulkan_vertex_input.h"

/** Vulkan format of each abyssal_engine_vertex_format (index = format). Every
 *  one has VK_FORMAT_FEATURE_VERTEX_BUFFER_BIT on all Vulkan devices. */
static const VkFormat k_vulkan_vertex_formats[ABYSSAL_VERTEX_FORMAT_COUNT] = {
	VK_FORMAT_R32_SFLOAT,           /* ABYSSAL_VERTEX_FORMAT_FLOAT32 */
	VK_FORMAT_R32G32_SFLOAT,        /* ABYSSAL_VERTEX_FORMAT_FLOAT32X2 */
	VK_FORMAT_R32G32B32_SFLOAT,     /* ABYSSAL_VERTEX_FORMAT_FLOAT32X3 */
	VK_FORMAT_R32G32B32A32_SFLOAT,  /* ABYSSAL_VERTEX_FORMAT_FLOAT32X4 */
	VK_FORMAT_R32_UINT,             /* ABYSSAL_VERTEX_FORMAT_UINT32 */
	VK_FORMAT_R32G32_UINT,          /* ABYSSAL_VERTEX_FORMAT_UINT32X2 */
	VK_FORMAT_R32G32B32_UINT,       /* ABYSSAL_VERTEX_FORMAT_UINT32X3 */
	VK_FORMAT_R32G32B32A32_UINT,    /* ABYSSAL_VERTEX_FORMAT_UINT32X4 */
	VK_FORMAT_R32_SINT,             /* ABYSSAL_VERTEX_FORMAT_SINT32 */
	VK_FORMAT_R32G32_SINT,          /* ABYSSAL_VERTEX_FORMAT_SINT32X2 */
	VK_FORMAT_R32G32B32_SINT,       /* ABYSSAL_VERTEX_FORMAT_SINT32X3 */
	VK_FORMAT_R32G32B32A32_SINT,    /* ABYSSAL_VERTEX_FORMAT_SINT32X4 */
	VK_FORMAT_R8G8B8A8_UNORM        /* ABYSSAL_VERTEX_FORMAT_UNORM8X4 */
};

VkFormat vulkan_vertex_format(abyssal_engine_vertex_format format)
{
	if((uint32_t)format >= (uint32_t)ABYSSAL_VERTEX_FORMAT_COUNT)
		return VK_FORMAT_UNDEFINED;
	return k_vulkan_vertex_formats[format];
}

void vulkan_vertex_input_limits(const VkPhysicalDeviceLimits* device_limits, vertex_input_limits* limits)
{
	memset(limits, 0, sizeof(*limits));
	limits->max_bindings = device_limits->maxVertexInputBindings;
	limits->max_attributes = device_limits->maxVertexInputAttributes;
	limits->max_binding_stride = device_limits->maxVertexInputBindingStride;
	limits->max_attribute_offset = device_limits->maxVertexInputAttributeOffset;
}

void vulkan_vertex_input_translate(const abyssal_engine_vertex_input_desc* desc, vulkan_vertex_input* out)
{
	uint32_t i = 0;
	memset(out, 0, sizeof(*out));
	for(i = 0; i < desc->binding_count; i++)
	{
		out->bindings[i].binding = desc->bindings[i].binding;
		out->bindings[i].stride = desc->bindings[i].stride;
		out->bindings[i].inputRate = (ABYSSAL_VERTEX_INPUT_RATE_INSTANCE == desc->bindings[i].input_rate)
			? VK_VERTEX_INPUT_RATE_INSTANCE : VK_VERTEX_INPUT_RATE_VERTEX;
	}
	out->binding_count = desc->binding_count;
	for(i = 0; i < desc->attribute_count; i++)
	{
		out->attributes[i].location = desc->attributes[i].location;
		out->attributes[i].binding = desc->attributes[i].binding;
		out->attributes[i].format = vulkan_vertex_format(desc->attributes[i].format);
		out->attributes[i].offset = desc->attributes[i].offset;
	}
	out->attribute_count = desc->attribute_count;
}

VkPipelineVertexInputStateCreateInfo vulkan_vertex_input_state(const vulkan_vertex_input* input)
{
	VkPipelineVertexInputStateCreateInfo state;
	memset(&state, 0, sizeof(state));
	state.sType = VK_STRUCTURE_TYPE_PIPELINE_VERTEX_INPUT_STATE_CREATE_INFO;
	state.vertexBindingDescriptionCount = input->binding_count;
	state.pVertexBindingDescriptions = (0 != input->binding_count) ? input->bindings : NULL;
	state.vertexAttributeDescriptionCount = input->attribute_count;
	state.pVertexAttributeDescriptions = (0 != input->attribute_count) ? input->attributes : NULL;
	return state;
}
