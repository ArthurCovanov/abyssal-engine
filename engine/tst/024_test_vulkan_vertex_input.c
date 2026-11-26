/**
 * @file    024_test_vulkan_vertex_input.c
 * @brief   Unit tests of the pure Vulkan vertex input translation (no GPU).
 *
 * @details Tests the vulkan_vertex_format, vulkan_vertex_input_limits,
 *          vulkan_vertex_input_translate and vulkan_vertex_input_state
 *          functions. These are pure C translation functions that only use
 *          Vulkan types/enums - no GPU or Vulkan link required.
 *
 * @par Français
 *          Tests unitiques de la traduction Vulkan des entrées vertex (pas de GPU).
 *
 * @note    Abyssal Engine
 */

#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#include "api/engine.h"
#include "rendering/description/vertex_input_description.h"
#include "rendering/vulkan/vulkan_vertex_input.h"
#include <vulkan/vulkan.h>

#define CHECK(cond, msg) do { if (!(cond)) { fprintf(stderr, "  FAIL %s (%s:%d)\n", msg, __FILE__, __LINE__); fail_count++; } } while(0)

static unsigned fail_count = 0;

/*--------------------------------------------------------------------------
* Format table test
*--------------------------------------------------------------------------*/
static void test_format_table(void)
{
	test_verbose("Format table\n");

	/* FLOAT32..X4 -> R32_SFLOAT .. R32G32B32A32_SFLOAT */
	CHECK(VK_FORMAT_R32_SFLOAT == vulkan_vertex_format(ABYSSAL_VERTEX_FORMAT_FLOAT32),
		"FLOAT32 -> R32_SFLOAT");
	CHECK(VK_FORMAT_R32G32_SFLOAT == vulkan_vertex_format(ABYSSAL_VERTEX_FORMAT_FLOAT32X2),
		"FLOAT32X2 -> R32G32_SFLOAT");
	CHECK(VK_FORMAT_R32G32B32_SFLOAT == vulkan_vertex_format(ABYSSAL_VERTEX_FORMAT_FLOAT32X3),
		"FLOAT32X3 -> R32G32B32_SFLOAT");
	CHECK(VK_FORMAT_R32G32B32A32_SFLOAT == vulkan_vertex_format(ABYSSAL_VERTEX_FORMAT_FLOAT32X4),
		"FLOAT32X4 -> R32G32B32A32_SFLOAT");

	/* UINT32..X4 -> R32_UINT .. R32G32B32A32_UINT */
	CHECK(VK_FORMAT_R32_UINT == vulkan_vertex_format(ABYSSAL_VERTEX_FORMAT_UINT32),
		"UINT32 -> R32_UINT");
	CHECK(VK_FORMAT_R32G32_UINT == vulkan_vertex_format(ABYSSAL_VERTEX_FORMAT_UINT32X2),
		"UINT32X2 -> R32G32_UINT");
	CHECK(VK_FORMAT_R32G32B32_UINT == vulkan_vertex_format(ABYSSAL_VERTEX_FORMAT_UINT32X3),
		"UINT32X3 -> R32G32B32_UINT");
	CHECK(VK_FORMAT_R32G32B32A32_UINT == vulkan_vertex_format(ABYSSAL_VERTEX_FORMAT_UINT32X4),
		"UINT32X4 -> R32G32B32A32_UINT");

	/* SINT32..X4 -> R32_SINT .. R32G32B32A32_SINT */
	CHECK(VK_FORMAT_R32_SINT == vulkan_vertex_format(ABYSSAL_VERTEX_FORMAT_SINT32),
		"SINT32 -> R32_SINT");
	CHECK(VK_FORMAT_R32G32_SINT == vulkan_vertex_format(ABYSSAL_VERTEX_FORMAT_SINT32X2),
		"SINT32X2 -> R32G32_SINT");
	CHECK(VK_FORMAT_R32G32B32_SINT == vulkan_vertex_format(ABYSSAL_VERTEX_FORMAT_SINT32X3),
		"SINT32X3 -> R32G32B32_SINT");
	CHECK(VK_FORMAT_R32G32B32A32_SINT == vulkan_vertex_format(ABYSSAL_VERTEX_FORMAT_SINT32X4),
		"SINT32X4 -> R32G32B32A32_SINT");

	/* UNORM8X4 -> R8G8B8A8_UNORM */
	CHECK(VK_FORMAT_R8G8B8A8_UNORM == vulkan_vertex_format(ABYSSAL_VERTEX_FORMAT_UNORM8X4),
		"UNORM8X4 -> R8G8B8A8_UNORM");

	/* ABYSSAL_VERTEX_FORMAT_COUNT -> VK_FORMAT_UNDEFINED */
	CHECK(VK_FORMAT_UNDEFINED == vulkan_vertex_format(ABYSSAL_VERTEX_FORMAT_COUNT),
		"FORMAT_COUNT -> UNDEFINED");

	/* Out-of-range -> VK_FORMAT_UNDEFINED */
	CHECK(VK_FORMAT_UNDEFINED == vulkan_vertex_format((abyssal_engine_vertex_format)1000),
		"format 1000 -> UNDEFINED");

	/* Cross-check: vertex_format_size equals byte size implied by VkFormat */
	{
		unsigned expected_sizes[13] = {
			4, 8, 12, 16,   /* FLOAT32, X2, X3, X4 */
			4, 8, 12, 16,   /* UINT32, X2, X3, X4 */
			4, 8, 12, 16,   /* SINT32, X2, X3, X4 */
			4               /* UNORM8X4 */
		};
		unsigned i = 0;
		abyssal_engine_vertex_format fmts[13] = {
			ABYSSAL_VERTEX_FORMAT_FLOAT32,
			ABYSSAL_VERTEX_FORMAT_FLOAT32X2,
			ABYSSAL_VERTEX_FORMAT_FLOAT32X3,
			ABYSSAL_VERTEX_FORMAT_FLOAT32X4,
			ABYSSAL_VERTEX_FORMAT_UINT32,
			ABYSSAL_VERTEX_FORMAT_UINT32X2,
			ABYSSAL_VERTEX_FORMAT_UINT32X3,
			ABYSSAL_VERTEX_FORMAT_UINT32X4,
			ABYSSAL_VERTEX_FORMAT_SINT32,
			ABYSSAL_VERTEX_FORMAT_SINT32X2,
			ABYSSAL_VERTEX_FORMAT_SINT32X3,
			ABYSSAL_VERTEX_FORMAT_SINT32X4,
			ABYSSAL_VERTEX_FORMAT_UNORM8X4
		};
		for (i = 0; i < 13; i++) {
			uint32_t fsize = vertex_format_size(fmts[i]);
			CHECK(fsize == expected_sizes[i],
				"vertex_format_size(format[%u]) == %u", i, expected_sizes[i]);
		}
	}
}

/*--------------------------------------------------------------------------
* Limits test
*--------------------------------------------------------------------------*/
static void test_limits(void)
{
	test_verbose("Limits\n");

	/* VkPhysicalDeviceLimits with known values + garbage in an unrelated field */
	VkPhysicalDeviceLimits device_limits;
	memset(&device_limits, 0, sizeof(device_limits));
	device_limits.maxVertexInputBindings = 17;
	device_limits.maxVertexInputAttributes = 29;
	device_limits.maxVertexInputBindingStride = 2048;
	device_limits.maxVertexInputAttributeOffset = 2047;
	/* Set a different value in an unrelated field */
	device_limits.limits.maxImageDimension1D = 4096;

	vertex_input_limits limits;
	vulkan_vertex_input_limits(&device_limits, &limits);

	CHECK(17 == limits.max_bindings, "max_bindings == 17");
	CHECK(29 == limits.max_attributes, "max_attributes == 29");
	CHECK(2048 == limits.max_binding_stride, "max_binding_stride == 2048");
	CHECK(2047 == limits.max_attribute_offset, "max_attribute_offset == 2047");
}

/*--------------------------------------------------------------------------
* Translate empty (all-zero desc) test
*--------------------------------------------------------------------------*/
static void test_translate_empty(void)
{
	test_verbose("Translate empty (all-zero desc)\n");

	vulkan_vertex_input translated;
	memset(&translated, 0, sizeof(translated));

	/* Describe empty vertex input */
	abyssal_engine_vertex_input_desc desc = { 0 };
	vulkan_vertex_input_translate(&desc, &translated);

	CHECK(0 == translated.binding_count, "binding_count == 0");
	CHECK(0 == translated.attribute_count, "attribute_count == 0");

	/* vulkan_vertex_input_state with empty input */
	VkPipelineVertexInputStateCreateInfo state = vulkan_vertex_input_state(&translated);

	CHECK(VK_STRUCTURE_TYPE_PIPELINE_VERTEX_INPUT_STATE_CREATE_INFO == state.sType,
		"sType == VK_STRUCTURE_TYPE_PIPELINE_VERTEX_INPUT_STATE_CREATE_INFO");
	CHECK(NULL == state.pNext, "pNext == NULL");
	CHECK(0 == state.flags, "flags == 0");
	CHECK(0 == state.vertexBindingDescriptionCount, "vertexBindingDescriptionCount == 0");
	CHECK(NULL == state.pVertexBindingDescriptions, "pVertexBindingDescriptions == NULL");
	CHECK(0 == state.vertexAttributeDescriptionCount, "vertexAttributeDescriptionCount == 0");
	CHECK(NULL == state.pVertexAttributeDescriptions, "pVertexAttributeDescriptions == NULL");
}

/*--------------------------------------------------------------------------
* Translate interleaved + instance test
*--------------------------------------------------------------------------*/
static void test_translate_interleaved_instance(void)
{
	test_verbose("Translate interleaved + instance\n");

	/* Vertex input desc (validated with vertex_input_desc_check) */
	abyssal_engine_vertex_binding_desc bindings[2] = {
		{binding: 2, stride: 36, input_rate: ABYSSAL_VERTEX_INPUT_RATE_VERTEX},
		{binding: 5, stride: 16, input_rate: ABYSSAL_VERTEX_INPUT_RATE_INSTANCE}
	};
	abyssal_engine_vertex_attribute_desc attributes[6] = {
		{location: 0, binding: 2, format: ABYSSAL_VERTEX_FORMAT_FLOAT32X3, offset: 0},
		{location: 1, binding: 2, format: ABYSSAL_VERTEX_FORMAT_FLOAT32X3, offset: 12},
		{location: 3, binding: 2, format: ABYSSAL_VERTEX_FORMAT_FLOAT32X2, offset: 24},
		{location: 2, binding: 2, format: ABYSSAL_VERTEX_FORMAT_UNORM8X4, offset: 32},
		{location: 7, binding: 5, format: ABYSSAL_VERTEX_FORMAT_FLOAT32X4, offset: 0},
		{location: 8, binding: 5, format: ABYSSAL_VERTEX_FORMAT_UINT32, offset: 0}
	};
	abyssal_engine_vertex_input_desc desc = {
		bindings: bindings,
		binding_count: 2,
		attributes: attributes,
		attribute_count: 6
	};

	CHECK(VERTEX_INPUT_CHECK_OK == vertex_input_desc_check(&desc), "vertex_input_desc_check OK");

	vulkan_vertex_input translated;
	memset(&translated, 0, sizeof(translated));
	vulkan_vertex_input_translate(&desc, &translated);

	/* Check binding counts */
	CHECK(2 == translated.binding_count, "binding_count == 2");
	CHECK(6 == translated.attribute_count, "attribute_count == 6");

	/* Check binding fields in description order */
	CHECK(2 == translated.bindings[0].binding, "bindings[0].binding == 2");
	CHECK(36 == translated.bindings[0].stride, "bindings[0].stride == 36");
	CHECK(VK_VERTEX_INPUT_RATE_VERTEX == translated.bindings[0].inputRate, "bindings[0].inputRate == VK_VERTEX_INPUT_RATE_VERTEX");
	CHECK(5 == translated.bindings[1].binding, "bindings[1].binding == 5");
	CHECK(16 == translated.bindings[1].stride, "bindings[1].stride == 16");
	CHECK(VK_VERTEX_INPUT_RATE_INSTANCE == translated.bindings[1].inputRate, "bindings[1].inputRate == VK_VERTEX_INPUT_RATE_INSTANCE");

	/* Check attribute fields in description order: location, binding, format, offset */
	CHECK(0 == translated.attributes[0].location, "attributes[0].location == 0");
	CHECK(2 == translated.attributes[0].binding, "attributes[0].binding == 2");
	CHECK(VK_FORMAT_R32G32B32_SFLOAT == translated.attributes[0].format, "attributes[0].format == R32G32B32_SFLOAT (FLOAT32X3)");
	CHECK(12 == translated.attributes[0].offset, "attributes[0].offset == 12");
	CHECK(1 == translated.attributes[1].location, "attributes[1].location == 1");
	CHECK(2 == translated.attributes[1].binding, "attributes[1].binding == 2");
	CHECK(VK_FORMAT_R32G32B32_SFLOAT == translated.attributes[1].format, "attributes[1].format == R32G32B32_SFLOAT (FLOAT32X3)");
	CHECK(12 == translated.attributes[1].offset, "attributes[1].offset == 12");
	CHECK(3 == translated.attributes[2].location, "attributes[2].location == 3");
	CHECK(2 == translated.attributes[2].binding, "attributes[2].binding == 2");
	CHECK(VK_FORMAT_R8G8B8A8_UNORM == translated.attributes[2].format, "attributes[2].format == R8G8B8A8_UNORM (UNORM8X4)");
	CHECK(24 == translated.attributes[2].offset, "attributes[2].offset == 24");
	CHECK(2 == translated.attributes[3].location, "attributes[3].location == 2");
	CHECK(2 == translated.attributes[3].binding, "attributes[3].binding == 2");
	CHECK(VK_FORMAT_R8G8B8A8_UNORM == translated.attributes[3].format, "attributes[3].format == R8G8B8A8_UNORM (UNORM8X4)");
	CHECK(32 == translated.attributes[3].offset, "attributes[3].offset == 32");
	CHECK(7 == translated.attributes[4].location, "attributes[4].location == 7");
	CHECK(5 == translated.attributes[4].binding, "attributes[4].binding == 5");
	CHECK(VK_FORMAT_R32G32B32A32_SFLOAT == translated.attributes[4].format, "attributes[4].format == R32G32B32A32_SFLOAT (FLOAT32X4)");
	CHECK(0 == translated.attributes[4].offset, "attributes[4].offset == 0");
	CHECK(8 == translated.attributes[5].location, "attributes[5].location == 8");
	CHECK(5 == translated.attributes[5].binding, "attributes[5].binding == 5");
	CHECK(VK_FORMAT_R32_UINT == translated.attributes[5].format, "attributes[5].format == R32_UINT (UINT32)");
	CHECK(0 == translated.attributes[5].offset, "attributes[5].offset == 0");

	/* Check state pointers equal out.bindings / out.attributes */
	VkPipelineVertexInputStateCreateInfo state = vulkan_vertex_input_state(&translated);
	CHECK(state.pVertexBindingDescriptions == translated.bindings,
		"state.pVertexBindingDescriptions == translated.bindings");
	CHECK(state.pVertexAttributeDescriptions == translated.attributes,
		"state.pVertexAttributeDescriptions == translated.attributes");
	CHECK(2 == state.vertexBindingDescriptionCount, "state.vertexBindingDescriptionCount == 2");
	CHECK(6 == state.vertexAttributeDescriptionCount, "state.vertexAttributeDescriptionCount == 6");
}

/*--------------------------------------------------------------------------
* Translate clears stale entries test
*--------------------------------------------------------------------------*/
static void test_translate_clears_stale(void)
{
	test_verbose("Translate clears stale entries\n");

	/* Prefill with 0xFF */
	vulkan_vertex_input translated;
	memset(&translated, 0xFF, sizeof(translated));

	/* 1-binding/1-attribute input */
	abyssal_engine_vertex_binding_desc binding = {binding: 0, stride: 12, input_rate: ABYSSAL_VERTEX_INPUT_RATE_VERTEX};
	abyssal_engine_vertex_attribute_desc attribute = {
		location: 0, binding: 0, format: ABYSSAL_VERTEX_FORMAT_FLOAT32, offset: 0
	};
	abyssal_engine_vertex_input_desc desc = {
		bindings: &binding,
		binding_count: 1,
		attributes: &attribute,
		attribute_count: 1
	};

	vulkan_vertex_input_translate(&desc, &translated);

	/* Check entries [1..15] of both arrays are all-zero bytes */
	{
		unsigned i = 0;
		for (i = 1; i <= 15; i++) {
			CHECK(0 == translated.bindings[i].binding,
				"bindings[%u] cleared to 0 after translate", i);
			CHECK(0 == translated.bindings[i].stride,
				"bindings[%u].stride cleared to 0 after translate", i);
			CHECK(0 == translated.bindings[i].inputRate,
				"bindings[%u].inputRate cleared to 0 after translate", i);
		}
	}
	{
		unsigned i = 0;
		for (i = 1; i <= 15; i++) {
			CHECK(0 == translated.attributes[i].location,
				"attributes[%u] cleared to 0 after translate", i);
			CHECK(0 == translated.attributes[i].binding,
				"attributes[%u].binding cleared to 0 after translate", i);
			CHECK(0 == translated.attributes[i].format,
				"attributes[%u].format cleared to 0 after translate", i);
			CHECK(0 == translated.attributes[i].offset,
				"attributes[%u].offset cleared to 0 after translate", i);
		}
	}
}

/*--------------------------------------------------------------------------
* Max sizes test
*--------------------------------------------------------------------------*/
static void test_max_sizes(void)
{
	test_verbose("Max sizes\n");

	/* 16 bindings */
	{
		abyssal_engine_vertex_binding_desc bindings[16];
		unsigned i = 0;
		for (i = 0; i < 16; i++) {
			bindings[i].binding = i;
			bindings[i].stride = 32;
			bindings[i].input_rate = ABYSSAL_VERTEX_INPUT_RATE_VERTEX;
		}
		abyssal_engine_vertex_input_desc desc = {
			bindings: bindings,
			binding_count: 16,
			attributes: NULL,
			attribute_count: 0
		};
		vulkan_vertex_input translated;
		memset(&translated, 0, sizeof(translated));
		vulkan_vertex_input_translate(&desc, &translated);
		CHECK(16 == translated.binding_count, "16 bindings -> binding_count == 16");
	}

	/* 16 attributes */
	{
		abyssal_engine_vertex_attribute_desc attributes[16];
		unsigned i = 0;
		for (i = 0; i < 16; i++) {
			attributes[i].location = i;
			attributes[i].binding = 0;
			attributes[i].format = ABYSSAL_VERTEX_FORMAT_FLOAT32;
			attributes[i].offset = (uint32_t)i * 16;
		}
		abyssal_engine_vertex_input_desc desc = {
			bindings: NULL,
			binding_count: 0,
			attributes: attributes,
			attribute_count: 16
		};
		vulkan_vertex_input translated;
		memset(&translated, 0, sizeof(translated));
		vulkan_vertex_input_translate(&desc, &translated);
		CHECK(16 == translated.attribute_count, "16 attributes -> attribute_count == 16");
	}
}

/*--------------------------------------------------------------------------
* Main
*--------------------------------------------------------------------------*/
int main(void)
{
	test_verbose("024: Vulkan vertex input translation tests\n");
	fail_count = 0;

	test_format_table();
	test_limits();
	test_translate_empty();
	test_translate_interleaved_instance();
	test_translate_clears_stale();
	test_max_sizes();

	if (0 != fail_count) {
		fprintf(stderr, "%u test%s FAILED\n", fail_count, 1 == fail_count ? "" : "s");
		return 1;
	}
	return 0;
}
