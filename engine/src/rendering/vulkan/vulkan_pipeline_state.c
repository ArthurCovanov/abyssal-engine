/**
 * @file    vulkan_pipeline_state.c
 * @brief   Vulkan translation of the application pipeline states.
 *
 * @details Called when the graphics pipeline is (re)built, never on the
 *          frame path. The description was validated at abyssal_engine_create,
 *          so every enum value here is a known one.
 *
 * @par Français
 *          Traduction Vulkan des états du pipeline, appelée à la
 *          (re)construction du pipeline, jamais pendant la frame.
 *
 * @note    Abyssal Engine
 */

#include <stddef.h>
#include <string.h>

#include "rendering/vulkan/vulkan_pipeline_state.h"

_Static_assert(ABYSSAL_COLOR_WRITE_R == (uint32_t)VK_COLOR_COMPONENT_R_BIT && ABYSSAL_COLOR_WRITE_G == (uint32_t)VK_COLOR_COMPONENT_G_BIT
               && ABYSSAL_COLOR_WRITE_B == (uint32_t)VK_COLOR_COMPONENT_B_BIT && ABYSSAL_COLOR_WRITE_A == (uint32_t)VK_COLOR_COMPONENT_A_BIT,
               "colour write bits are the Vulkan component bits");

/** Vulkan topology of each abyssal_engine_primitive_topology (index = topology). */
static const VkPrimitiveTopology k_vulkan_topologies[ABYSSAL_PRIMITIVE_TOPOLOGY_COUNT] = {
	VK_PRIMITIVE_TOPOLOGY_TRIANGLE_LIST,
	VK_PRIMITIVE_TOPOLOGY_TRIANGLE_STRIP,
	VK_PRIMITIVE_TOPOLOGY_LINE_LIST,
	VK_PRIMITIVE_TOPOLOGY_LINE_STRIP,
	VK_PRIMITIVE_TOPOLOGY_POINT_LIST
};

/** Vulkan polygon mode of each abyssal_engine_polygon_mode. */
static const VkPolygonMode k_vulkan_polygon_modes[ABYSSAL_POLYGON_MODE_COUNT] = {
	VK_POLYGON_MODE_FILL,
	VK_POLYGON_MODE_LINE,
	VK_POLYGON_MODE_POINT
};

/** Vulkan cull mode of each abyssal_engine_cull_mode (BACK first: the default). */
static const VkCullModeFlags k_vulkan_cull_modes[ABYSSAL_CULL_MODE_COUNT] = {
	VK_CULL_MODE_BACK_BIT,
	VK_CULL_MODE_NONE,
	VK_CULL_MODE_FRONT_BIT,
	VK_CULL_MODE_FRONT_AND_BACK
};

/** Vulkan front face of each abyssal_engine_front_face. */
static const VkFrontFace k_vulkan_front_faces[ABYSSAL_FRONT_FACE_COUNT] = {
	VK_FRONT_FACE_CLOCKWISE,
	VK_FRONT_FACE_COUNTER_CLOCKWISE
};

/** Vulkan compare operation of each abyssal_engine_compare_op (LESS first: the default). */
static const VkCompareOp k_vulkan_compare_ops[ABYSSAL_COMPARE_OP_COUNT] = {
	VK_COMPARE_OP_LESS,
	VK_COMPARE_OP_LESS_OR_EQUAL,
	VK_COMPARE_OP_EQUAL,
	VK_COMPARE_OP_GREATER,
	VK_COMPARE_OP_GREATER_OR_EQUAL,
	VK_COMPARE_OP_NOT_EQUAL,
	VK_COMPARE_OP_ALWAYS,
	VK_COMPARE_OP_NEVER
};

/** Vulkan blend factor of each abyssal_engine_blend_factor. */
static const VkBlendFactor k_vulkan_blend_factors[ABYSSAL_BLEND_FACTOR_COUNT] = {
	VK_BLEND_FACTOR_ZERO,
	VK_BLEND_FACTOR_ONE,
	VK_BLEND_FACTOR_SRC_COLOR,
	VK_BLEND_FACTOR_ONE_MINUS_SRC_COLOR,
	VK_BLEND_FACTOR_DST_COLOR,
	VK_BLEND_FACTOR_ONE_MINUS_DST_COLOR,
	VK_BLEND_FACTOR_SRC_ALPHA,
	VK_BLEND_FACTOR_ONE_MINUS_SRC_ALPHA,
	VK_BLEND_FACTOR_DST_ALPHA,
	VK_BLEND_FACTOR_ONE_MINUS_DST_ALPHA,
	VK_BLEND_FACTOR_SRC_ALPHA_SATURATE
};

/** Vulkan blend operation of each abyssal_engine_blend_op. */
static const VkBlendOp k_vulkan_blend_ops[ABYSSAL_BLEND_OP_COUNT] = {
	VK_BLEND_OP_ADD,
	VK_BLEND_OP_SUBTRACT,
	VK_BLEND_OP_REVERSE_SUBTRACT,
	VK_BLEND_OP_MIN,
	VK_BLEND_OP_MAX
};

static void blend_attachment_translate(const abyssal_engine_color_blend_attachment_state* state, VkPipelineColorBlendAttachmentState* out)
{
	out->blendEnable = (VkBool32)state->blend_enable;
	out->srcColorBlendFactor = k_vulkan_blend_factors[state->src_color_factor];
	out->dstColorBlendFactor = k_vulkan_blend_factors[state->dst_color_factor];
	out->colorBlendOp = k_vulkan_blend_ops[state->color_op];
	out->srcAlphaBlendFactor = k_vulkan_blend_factors[state->src_alpha_factor];
	out->dstAlphaBlendFactor = k_vulkan_blend_factors[state->dst_alpha_factor];
	out->alphaBlendOp = k_vulkan_blend_ops[state->alpha_op];
	out->colorWriteMask = (VkColorComponentFlags)state->color_write_mask;
}

void vulkan_pipeline_state_translate(const abyssal_engine_pipeline_state_desc* desc, uint32_t color_attachment_count,
                                     vulkan_pipeline_state* out)
{
	uint32_t i = 0;
	memset(out, 0, sizeof(*out));

	out->input_assembly.sType = VK_STRUCTURE_TYPE_PIPELINE_INPUT_ASSEMBLY_STATE_CREATE_INFO;
	out->input_assembly.topology = k_vulkan_topologies[desc->topology];
	out->input_assembly.primitiveRestartEnable = VK_FALSE;

	out->rasterization.sType = VK_STRUCTURE_TYPE_PIPELINE_RASTERIZATION_STATE_CREATE_INFO;
	out->rasterization.depthClampEnable = VK_FALSE;
	out->rasterization.rasterizerDiscardEnable = (VkBool32)desc->rasterization.rasterizer_discard;
	out->rasterization.polygonMode = k_vulkan_polygon_modes[desc->rasterization.polygon_mode];
	out->rasterization.cullMode = k_vulkan_cull_modes[desc->rasterization.cull_mode];
	out->rasterization.frontFace = k_vulkan_front_faces[desc->rasterization.front_face];
	out->rasterization.depthBiasEnable = VK_FALSE;
	out->rasterization.lineWidth = 1.0f;

	out->multisample.sType = VK_STRUCTURE_TYPE_PIPELINE_MULTISAMPLE_STATE_CREATE_INFO;
	// VkSampleCountFlagBits value n = n samples; 0 means the default 1
	// La valeur de VkSampleCountFlagBits est le nombre d'échantillons ; 0 = 1 par défaut
	out->multisample.rasterizationSamples = (VkSampleCountFlagBits)((0u == desc->multisample.sample_count) ? 1u : desc->multisample.sample_count);
	out->multisample.sampleShadingEnable = VK_FALSE;

	out->depth_stencil.sType = VK_STRUCTURE_TYPE_PIPELINE_DEPTH_STENCIL_STATE_CREATE_INFO;
	out->depth_stencil.depthTestEnable = (VkBool32)desc->depth.test_enable;
	out->depth_stencil.depthWriteEnable = (VkBool32)desc->depth.write_enable;
	out->depth_stencil.depthCompareOp = k_vulkan_compare_ops[desc->depth.compare_op];
	out->depth_stencil.depthBoundsTestEnable = VK_FALSE;
	out->depth_stencil.stencilTestEnable = VK_FALSE;

	out->color_blend_attachment_count = color_attachment_count;
	for(i = 0; i < color_attachment_count; i++)
	{
		if(0 == desc->color_blend_attachment_count)
		{
			// Default: no blending, every channel / défaut : pas de blend, tous les canaux
			out->color_blend_attachments[i].blendEnable = VK_FALSE;
			out->color_blend_attachments[i].colorWriteMask = (VkColorComponentFlags)ABYSSAL_COLOR_WRITE_ALL;
		}
		else
		{
			blend_attachment_translate(&(desc->color_blend_attachments[i]), &(out->color_blend_attachments[i]));
		}
	}
}

VkPipelineColorBlendStateCreateInfo vulkan_pipeline_color_blend_state(const vulkan_pipeline_state* state)
{
	VkPipelineColorBlendStateCreateInfo info;
	memset(&info, 0, sizeof(info));
	info.sType = VK_STRUCTURE_TYPE_PIPELINE_COLOR_BLEND_STATE_CREATE_INFO;
	info.logicOpEnable = VK_FALSE;
	info.logicOp = VK_LOGIC_OP_COPY;
	info.attachmentCount = state->color_blend_attachment_count;
	info.pAttachments = state->color_blend_attachments;
	return info;
}
