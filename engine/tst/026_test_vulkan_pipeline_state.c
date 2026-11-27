/**
 * @file    026_test_vulkan_pipeline_state.c
 * @brief   Unit tests of the Vulkan translation of the pipeline states
 *          (rendering/vulkan/vulkan_pipeline_state.h and .c), without a GPU.
 *
 * @details Linked with vulkan_pipeline_state.c only: the helpers use Vulkan
 *          types and enums but make no Vulkan call, so neither a device nor
 *          the Vulkan loader is needed. Covers the all-zero description (it
 *          must give exactly the fixed pipeline of API v6), every entry of
 *          every translation table, explicit blend states, sample counts,
 *          flags, the clearing of the output and the colour blend create info.
 *
 * @par Français
 *          Tests de la traduction Vulkan des états du pipeline, sans GPU.
 *
 * @note    Abyssal Engine
 */

#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#include "rendering/vulkan/vulkan_pipeline_state.h"

/** Colour attachments of the pipelines under test: the swapchain image only. */
#define COLOR_ATTACHMENTS 1u

#define CHECK(cond, msg) do { if(!(cond)) { fprintf(stderr, "  FAIL %s (%s:%d)\n", msg, __FILE__, __LINE__); (*failures)++; } } while(0)

/** 1 when the size bytes at data are all zero. */
static int all_zero(const void* data, size_t size)
{
	const unsigned char* bytes = (const unsigned char*)data;
	size_t i = 0;
	for(i = 0; i < size; i++)
	{
		if(0 != bytes[i])
			return 0;
	}
	return 1;
}

/** Translate desc into out after filling out with garbage (proves the clearing). */
static void translate(const abyssal_engine_pipeline_state_desc* desc, vulkan_pipeline_state* out)
{
	memset(out, 0xAB, sizeof(*out));
	vulkan_pipeline_state_translate(desc, COLOR_ATTACHMENTS, out);
}

static void test_defaults(int* failures)
{
	abyssal_engine_pipeline_state_desc desc;
	vulkan_pipeline_state state;
	memset(&desc, 0, sizeof(desc));
	translate(&desc, &state);

	// The fixed pipeline of API v6, field by field / le pipeline fixe de l'API v6
	CHECK(VK_STRUCTURE_TYPE_PIPELINE_INPUT_ASSEMBLY_STATE_CREATE_INFO == state.input_assembly.sType, "input assembly sType");
	CHECK(NULL == state.input_assembly.pNext && 0 == state.input_assembly.flags, "input assembly pNext/flags");
	CHECK(VK_PRIMITIVE_TOPOLOGY_TRIANGLE_LIST == state.input_assembly.topology, "default topology");
	CHECK(VK_FALSE == state.input_assembly.primitiveRestartEnable, "no primitive restart");

	CHECK(VK_STRUCTURE_TYPE_PIPELINE_RASTERIZATION_STATE_CREATE_INFO == state.rasterization.sType, "rasterization sType");
	CHECK(NULL == state.rasterization.pNext && 0 == state.rasterization.flags, "rasterization pNext/flags");
	CHECK(VK_FALSE == state.rasterization.depthClampEnable, "no depth clamp");
	CHECK(VK_FALSE == state.rasterization.rasterizerDiscardEnable, "rasterization on");
	CHECK(VK_POLYGON_MODE_FILL == state.rasterization.polygonMode, "fill");
	CHECK(VK_CULL_MODE_BACK_BIT == state.rasterization.cullMode, "back-face culling");
	CHECK(VK_FRONT_FACE_CLOCKWISE == state.rasterization.frontFace, "clockwise");
	CHECK(VK_FALSE == state.rasterization.depthBiasEnable, "no depth bias");
	CHECK(0.0f == state.rasterization.depthBiasConstantFactor && 0.0f == state.rasterization.depthBiasClamp
		&& 0.0f == state.rasterization.depthBiasSlopeFactor, "depth bias factors 0");
	CHECK(1.0f == state.rasterization.lineWidth, "line width 1");

	CHECK(VK_STRUCTURE_TYPE_PIPELINE_MULTISAMPLE_STATE_CREATE_INFO == state.multisample.sType, "multisample sType");
	CHECK(NULL == state.multisample.pNext && 0 == state.multisample.flags, "multisample pNext/flags");
	CHECK(VK_SAMPLE_COUNT_1_BIT == state.multisample.rasterizationSamples, "1 sample");
	CHECK(VK_FALSE == state.multisample.sampleShadingEnable && 0.0f == state.multisample.minSampleShading, "no sample shading");
	CHECK(NULL == state.multisample.pSampleMask, "no sample mask");
	CHECK(VK_FALSE == state.multisample.alphaToCoverageEnable && VK_FALSE == state.multisample.alphaToOneEnable, "no alpha to coverage/one");

	CHECK(VK_STRUCTURE_TYPE_PIPELINE_DEPTH_STENCIL_STATE_CREATE_INFO == state.depth_stencil.sType, "depth/stencil sType");
	CHECK(NULL == state.depth_stencil.pNext && 0 == state.depth_stencil.flags, "depth/stencil pNext/flags");
	CHECK(VK_FALSE == state.depth_stencil.depthTestEnable && VK_FALSE == state.depth_stencil.depthWriteEnable, "no depth test/write");
	CHECK(VK_COMPARE_OP_LESS == state.depth_stencil.depthCompareOp, "default compare op LESS");
	CHECK(VK_FALSE == state.depth_stencil.depthBoundsTestEnable && VK_FALSE == state.depth_stencil.stencilTestEnable, "no bounds/stencil test");
	CHECK(all_zero(&(state.depth_stencil.front), sizeof(state.depth_stencil.front))
		&& all_zero(&(state.depth_stencil.back), sizeof(state.depth_stencil.back)), "stencil op states zeroed");
	CHECK(0.0f == state.depth_stencil.minDepthBounds && 0.0f == state.depth_stencil.maxDepthBounds, "depth bounds 0");

	CHECK(COLOR_ATTACHMENTS == state.color_blend_attachment_count, "one blend state per colour attachment");
	CHECK(VK_FALSE == state.color_blend_attachments[0].blendEnable, "no blending");
	CHECK((VK_COLOR_COMPONENT_R_BIT | VK_COLOR_COMPONENT_G_BIT | VK_COLOR_COMPONENT_B_BIT | VK_COLOR_COMPONENT_A_BIT)
		== state.color_blend_attachments[0].colorWriteMask, "RGBA written");
	CHECK(VK_BLEND_FACTOR_ZERO == state.color_blend_attachments[0].srcColorBlendFactor
		&& VK_BLEND_FACTOR_ZERO == state.color_blend_attachments[0].dstColorBlendFactor
		&& VK_BLEND_OP_ADD == state.color_blend_attachments[0].colorBlendOp
		&& VK_BLEND_FACTOR_ZERO == state.color_blend_attachments[0].srcAlphaBlendFactor
		&& VK_BLEND_FACTOR_ZERO == state.color_blend_attachments[0].dstAlphaBlendFactor
		&& VK_BLEND_OP_ADD == state.color_blend_attachments[0].alphaBlendOp, "unused blend equation zeroed");

	VkPipelineColorBlendStateCreateInfo blend = vulkan_pipeline_color_blend_state(&state);
	CHECK(VK_STRUCTURE_TYPE_PIPELINE_COLOR_BLEND_STATE_CREATE_INFO == blend.sType, "colour blend sType");
	CHECK(NULL == blend.pNext && 0 == blend.flags, "colour blend pNext/flags");
	CHECK(VK_FALSE == blend.logicOpEnable && VK_LOGIC_OP_COPY == blend.logicOp, "no logic op");
	CHECK(COLOR_ATTACHMENTS == blend.attachmentCount, "colour blend attachment count");
	CHECK(state.color_blend_attachments == blend.pAttachments, "colour blend points into the state");
	CHECK(0.0f == blend.blendConstants[0] && 0.0f == blend.blendConstants[1]
		&& 0.0f == blend.blendConstants[2] && 0.0f == blend.blendConstants[3], "blend constants 0");
	printf("  ok all-zero states = the API v6 pipeline\n");
}

static void test_tables(int* failures)
{
	const VkPrimitiveTopology topologies[ABYSSAL_PRIMITIVE_TOPOLOGY_COUNT] = {
		VK_PRIMITIVE_TOPOLOGY_TRIANGLE_LIST, VK_PRIMITIVE_TOPOLOGY_TRIANGLE_STRIP, VK_PRIMITIVE_TOPOLOGY_LINE_LIST,
		VK_PRIMITIVE_TOPOLOGY_LINE_STRIP, VK_PRIMITIVE_TOPOLOGY_POINT_LIST };
	const VkPolygonMode polygon_modes[ABYSSAL_POLYGON_MODE_COUNT] = { VK_POLYGON_MODE_FILL, VK_POLYGON_MODE_LINE, VK_POLYGON_MODE_POINT };
	const VkCullModeFlags cull_modes[ABYSSAL_CULL_MODE_COUNT] = {
		VK_CULL_MODE_BACK_BIT, VK_CULL_MODE_NONE, VK_CULL_MODE_FRONT_BIT, VK_CULL_MODE_FRONT_AND_BACK };
	const VkFrontFace front_faces[ABYSSAL_FRONT_FACE_COUNT] = { VK_FRONT_FACE_CLOCKWISE, VK_FRONT_FACE_COUNTER_CLOCKWISE };
	const VkCompareOp compare_ops[ABYSSAL_COMPARE_OP_COUNT] = {
		VK_COMPARE_OP_LESS, VK_COMPARE_OP_LESS_OR_EQUAL, VK_COMPARE_OP_EQUAL, VK_COMPARE_OP_GREATER,
		VK_COMPARE_OP_GREATER_OR_EQUAL, VK_COMPARE_OP_NOT_EQUAL, VK_COMPARE_OP_ALWAYS, VK_COMPARE_OP_NEVER };
	abyssal_engine_pipeline_state_desc desc;
	vulkan_pipeline_state state;
	uint32_t i = 0;

	for(i = 0; i < (uint32_t)ABYSSAL_PRIMITIVE_TOPOLOGY_COUNT; i++)
	{
		memset(&desc, 0, sizeof(desc));
		desc.topology = (abyssal_engine_primitive_topology)i;
		translate(&desc, &state);
		CHECK(topologies[i] == state.input_assembly.topology, "topology table");
	}
	// LINE / POINT are rejected by the validator but translate like FILL
	// LINE / POINT sont refusés par le validateur mais se traduisent comme FILL
	for(i = 0; i < (uint32_t)ABYSSAL_POLYGON_MODE_COUNT; i++)
	{
		memset(&desc, 0, sizeof(desc));
		desc.rasterization.polygon_mode = (abyssal_engine_polygon_mode)i;
		translate(&desc, &state);
		CHECK(polygon_modes[i] == state.rasterization.polygonMode, "polygon mode table");
	}
	for(i = 0; i < (uint32_t)ABYSSAL_CULL_MODE_COUNT; i++)
	{
		memset(&desc, 0, sizeof(desc));
		desc.rasterization.cull_mode = (abyssal_engine_cull_mode)i;
		translate(&desc, &state);
		CHECK(cull_modes[i] == state.rasterization.cullMode, "cull mode table");
	}
	for(i = 0; i < (uint32_t)ABYSSAL_FRONT_FACE_COUNT; i++)
	{
		memset(&desc, 0, sizeof(desc));
		desc.rasterization.front_face = (abyssal_engine_front_face)i;
		translate(&desc, &state);
		CHECK(front_faces[i] == state.rasterization.frontFace, "front face table");
	}
	for(i = 0; i < (uint32_t)ABYSSAL_COMPARE_OP_COUNT; i++)
	{
		memset(&desc, 0, sizeof(desc));
		desc.depth.compare_op = (abyssal_engine_compare_op)i;
		translate(&desc, &state);
		CHECK(compare_ops[i] == state.depth_stencil.depthCompareOp, "compare op table");
	}
	printf("  ok topology, polygon mode, cull mode, front face and compare op tables\n");
}

static void test_blend(int* failures)
{
	const VkBlendFactor factors[ABYSSAL_BLEND_FACTOR_COUNT] = {
		VK_BLEND_FACTOR_ZERO, VK_BLEND_FACTOR_ONE, VK_BLEND_FACTOR_SRC_COLOR, VK_BLEND_FACTOR_ONE_MINUS_SRC_COLOR,
		VK_BLEND_FACTOR_DST_COLOR, VK_BLEND_FACTOR_ONE_MINUS_DST_COLOR, VK_BLEND_FACTOR_SRC_ALPHA,
		VK_BLEND_FACTOR_ONE_MINUS_SRC_ALPHA, VK_BLEND_FACTOR_DST_ALPHA, VK_BLEND_FACTOR_ONE_MINUS_DST_ALPHA,
		VK_BLEND_FACTOR_SRC_ALPHA_SATURATE };
	const VkBlendOp ops[ABYSSAL_BLEND_OP_COUNT] = {
		VK_BLEND_OP_ADD, VK_BLEND_OP_SUBTRACT, VK_BLEND_OP_REVERSE_SUBTRACT, VK_BLEND_OP_MIN, VK_BLEND_OP_MAX };
	abyssal_engine_color_blend_attachment_state blend;
	abyssal_engine_pipeline_state_desc desc;
	vulkan_pipeline_state state;
	uint32_t i = 0;

	memset(&desc, 0, sizeof(desc));
	desc.color_blend_attachments = &blend;
	desc.color_blend_attachment_count = 1;

	// Each factor in each of the 4 factor fields, the others held at a different value
	// Chaque facteur dans chacun des 4 champs, les autres à une valeur différente
	for(i = 0; i < (uint32_t)ABYSSAL_BLEND_FACTOR_COUNT; i++)
	{
		const abyssal_engine_blend_factor other = (0u == i) ? ABYSSAL_BLEND_FACTOR_ONE : ABYSSAL_BLEND_FACTOR_ZERO;
		const VkBlendFactor vk_other = (0u == i) ? VK_BLEND_FACTOR_ONE : VK_BLEND_FACTOR_ZERO;
		memset(&blend, 0, sizeof(blend));
		blend.src_color_factor = (abyssal_engine_blend_factor)i;
		blend.dst_color_factor = other;
		blend.src_alpha_factor = other;
		blend.dst_alpha_factor = other;
		translate(&desc, &state);
		CHECK(factors[i] == state.color_blend_attachments[0].srcColorBlendFactor && vk_other == state.color_blend_attachments[0].dstColorBlendFactor
			&& vk_other == state.color_blend_attachments[0].srcAlphaBlendFactor && vk_other == state.color_blend_attachments[0].dstAlphaBlendFactor,
			"factor table (src colour)");
		memset(&blend, 0, sizeof(blend));
		blend.src_color_factor = other;
		blend.dst_color_factor = (abyssal_engine_blend_factor)i;
		blend.src_alpha_factor = other;
		blend.dst_alpha_factor = other;
		translate(&desc, &state);
		CHECK(factors[i] == state.color_blend_attachments[0].dstColorBlendFactor && vk_other == state.color_blend_attachments[0].srcColorBlendFactor,
			"factor table (dst colour)");
		memset(&blend, 0, sizeof(blend));
		blend.src_color_factor = other;
		blend.dst_color_factor = other;
		blend.src_alpha_factor = (abyssal_engine_blend_factor)i;
		blend.dst_alpha_factor = other;
		translate(&desc, &state);
		CHECK(factors[i] == state.color_blend_attachments[0].srcAlphaBlendFactor && vk_other == state.color_blend_attachments[0].dstAlphaBlendFactor,
			"factor table (src alpha)");
		memset(&blend, 0, sizeof(blend));
		blend.src_color_factor = other;
		blend.dst_color_factor = other;
		blend.src_alpha_factor = other;
		blend.dst_alpha_factor = (abyssal_engine_blend_factor)i;
		translate(&desc, &state);
		CHECK(factors[i] == state.color_blend_attachments[0].dstAlphaBlendFactor && vk_other == state.color_blend_attachments[0].srcAlphaBlendFactor,
			"factor table (dst alpha)");
	}
	for(i = 0; i < (uint32_t)ABYSSAL_BLEND_OP_COUNT; i++)
	{
		const abyssal_engine_blend_op other = (0u == i) ? ABYSSAL_BLEND_OP_MAX : ABYSSAL_BLEND_OP_ADD;
		const VkBlendOp vk_other = (0u == i) ? VK_BLEND_OP_MAX : VK_BLEND_OP_ADD;
		memset(&blend, 0, sizeof(blend));
		blend.color_op = (abyssal_engine_blend_op)i;
		blend.alpha_op = other;
		translate(&desc, &state);
		CHECK(ops[i] == state.color_blend_attachments[0].colorBlendOp && vk_other == state.color_blend_attachments[0].alphaBlendOp, "op table (colour)");
		blend.color_op = other;
		blend.alpha_op = (abyssal_engine_blend_op)i;
		translate(&desc, &state);
		CHECK(ops[i] == state.color_blend_attachments[0].alphaBlendOp && vk_other == state.color_blend_attachments[0].colorBlendOp, "op table (alpha)");
	}

	// Typical alpha blending / blend alpha classique
	memset(&blend, 0, sizeof(blend));
	blend.blend_enable = 1;
	blend.src_color_factor = ABYSSAL_BLEND_FACTOR_SRC_ALPHA;
	blend.dst_color_factor = ABYSSAL_BLEND_FACTOR_ONE_MINUS_SRC_ALPHA;
	blend.color_op = ABYSSAL_BLEND_OP_ADD;
	blend.src_alpha_factor = ABYSSAL_BLEND_FACTOR_ONE;
	blend.dst_alpha_factor = ABYSSAL_BLEND_FACTOR_ZERO;
	blend.alpha_op = ABYSSAL_BLEND_OP_ADD;
	blend.color_write_mask = ABYSSAL_COLOR_WRITE_ALL;
	translate(&desc, &state);
	CHECK(VK_TRUE == state.color_blend_attachments[0].blendEnable, "blend enabled");
	CHECK(VK_BLEND_FACTOR_SRC_ALPHA == state.color_blend_attachments[0].srcColorBlendFactor
		&& VK_BLEND_FACTOR_ONE_MINUS_SRC_ALPHA == state.color_blend_attachments[0].dstColorBlendFactor
		&& VK_BLEND_OP_ADD == state.color_blend_attachments[0].colorBlendOp
		&& VK_BLEND_FACTOR_ONE == state.color_blend_attachments[0].srcAlphaBlendFactor
		&& VK_BLEND_FACTOR_ZERO == state.color_blend_attachments[0].dstAlphaBlendFactor
		&& VK_BLEND_OP_ADD == state.color_blend_attachments[0].alphaBlendOp, "alpha blending equation");
	CHECK(0xFu == (uint32_t)state.color_blend_attachments[0].colorWriteMask, "alpha blending writes RGBA");
	CHECK(1u == state.color_blend_attachment_count, "explicit state count");

	// An explicit state counts as is: mask 0 writes nothing / un état explicite compte tel quel
	blend.color_write_mask = 0;
	translate(&desc, &state);
	CHECK(0u == (uint32_t)state.color_blend_attachments[0].colorWriteMask, "explicit mask 0 writes nothing");
	blend.color_write_mask = ABYSSAL_COLOR_WRITE_R | ABYSSAL_COLOR_WRITE_A;
	translate(&desc, &state);
	CHECK((VK_COLOR_COMPONENT_R_BIT | VK_COLOR_COMPONENT_A_BIT) == state.color_blend_attachments[0].colorWriteMask, "partial mask R|A");
	CHECK(ABYSSAL_COLOR_WRITE_R == (uint32_t)VK_COLOR_COMPONENT_R_BIT && ABYSSAL_COLOR_WRITE_G == (uint32_t)VK_COLOR_COMPONENT_G_BIT
		&& ABYSSAL_COLOR_WRITE_B == (uint32_t)VK_COLOR_COMPONENT_B_BIT && ABYSSAL_COLOR_WRITE_A == (uint32_t)VK_COLOR_COMPONENT_A_BIT,
		"write bits are the Vulkan component bits");
	printf("  ok blend factor and operation tables, explicit blend states, write masks\n");
}

static void test_flags_and_samples(int* failures)
{
	abyssal_engine_pipeline_state_desc desc;
	vulkan_pipeline_state state;

	memset(&desc, 0, sizeof(desc));
	desc.multisample.sample_count = 1;
	translate(&desc, &state);
	CHECK(VK_SAMPLE_COUNT_1_BIT == state.multisample.rasterizationSamples, "sample count 1");
	// Numeric translation (the validator rejects > 1 today) / traduction numérique
	desc.multisample.sample_count = 4;
	translate(&desc, &state);
	CHECK(VK_SAMPLE_COUNT_4_BIT == state.multisample.rasterizationSamples, "sample count 4");
	desc.multisample.sample_count = 64;
	translate(&desc, &state);
	CHECK(VK_SAMPLE_COUNT_64_BIT == state.multisample.rasterizationSamples, "sample count 64");

	memset(&desc, 0, sizeof(desc));
	desc.rasterization.rasterizer_discard = 1;
	desc.depth.test_enable = 1;
	desc.depth.write_enable = 1;
	desc.depth.compare_op = ABYSSAL_COMPARE_OP_GREATER;
	translate(&desc, &state);
	CHECK(VK_TRUE == state.rasterization.rasterizerDiscardEnable, "rasterizer discard");
	CHECK(VK_TRUE == state.depth_stencil.depthTestEnable && VK_TRUE == state.depth_stencil.depthWriteEnable, "depth test/write");
	CHECK(VK_COMPARE_OP_GREATER == state.depth_stencil.depthCompareOp, "depth compare op");
	CHECK(VK_FALSE == state.depth_stencil.stencilTestEnable, "stencil stays off");
	desc.depth.write_enable = 0;
	translate(&desc, &state);
	CHECK(VK_TRUE == state.depth_stencil.depthTestEnable && VK_FALSE == state.depth_stencil.depthWriteEnable, "depth test without write");
	printf("  ok sample counts, rasterizer discard, depth flags\n");
}

int main(void)
{
	int count = 0;
	int* failures = &count;
	printf("Abyssal Engine Vulkan pipeline state translation tests\n");
	test_defaults(failures);
	test_tables(failures);
	test_blend(failures);
	test_flags_and_samples(failures);
	if(0 != count)
	{
		fprintf(stderr, "%d Vulkan pipeline state translation check(s) failed\n", count);
		return 1;
	}
	printf("All Vulkan pipeline state translation tests passed\n");
	return 0;
}
