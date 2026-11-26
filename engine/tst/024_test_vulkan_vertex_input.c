/**
 * @file    024_test_vulkan_vertex_input.c
 * @brief   Unit tests of the Vulkan translation of the vertex input
 *          (rendering/vulkan/vulkan_vertex_input.h and .c), without a GPU.
 *
 * @details Linked with vulkan_vertex_input.c and vertex_input_description.c
 *          only: the helpers use Vulkan types and enums but make no Vulkan
 *          call, so neither a device nor the Vulkan loader is needed. Covers
 *          the format table (and its agreement with the engine format sizes),
 *          the limits copy, the empty vertex input (today's gl_VertexIndex
 *          path), an interleaved per-vertex + per-instance layout field by
 *          field, the clearing of unused entries and the maximum counts.
 *
 * @par Français
 *          Tests de la traduction Vulkan des entrées vertex, sans GPU.
 *
 * @note    Abyssal Engine
 */

#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#include "rendering/vulkan/vulkan_vertex_input.h"

#define CHECK(cond, msg) do { if(!(cond)) { fprintf(stderr, "  FAIL %s (%s:%d)\n", msg, __FILE__, __LINE__); (*failures)++; } } while(0)

/** Expected Vulkan format and byte size of one engine format. */
typedef struct
{
	abyssal_engine_vertex_format format;
	VkFormat vk_format;
	uint32_t size;
	const char* name;
} expected_format;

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

static void test_format_table(int* failures)
{
	const expected_format expected[] = {
		{ ABYSSAL_VERTEX_FORMAT_FLOAT32,   VK_FORMAT_R32_SFLOAT,          4u,  "FLOAT32" },
		{ ABYSSAL_VERTEX_FORMAT_FLOAT32X2, VK_FORMAT_R32G32_SFLOAT,       8u,  "FLOAT32X2" },
		{ ABYSSAL_VERTEX_FORMAT_FLOAT32X3, VK_FORMAT_R32G32B32_SFLOAT,    12u, "FLOAT32X3" },
		{ ABYSSAL_VERTEX_FORMAT_FLOAT32X4, VK_FORMAT_R32G32B32A32_SFLOAT, 16u, "FLOAT32X4" },
		{ ABYSSAL_VERTEX_FORMAT_UINT32,    VK_FORMAT_R32_UINT,            4u,  "UINT32" },
		{ ABYSSAL_VERTEX_FORMAT_UINT32X2,  VK_FORMAT_R32G32_UINT,         8u,  "UINT32X2" },
		{ ABYSSAL_VERTEX_FORMAT_UINT32X3,  VK_FORMAT_R32G32B32_UINT,      12u, "UINT32X3" },
		{ ABYSSAL_VERTEX_FORMAT_UINT32X4,  VK_FORMAT_R32G32B32A32_UINT,   16u, "UINT32X4" },
		{ ABYSSAL_VERTEX_FORMAT_SINT32,    VK_FORMAT_R32_SINT,            4u,  "SINT32" },
		{ ABYSSAL_VERTEX_FORMAT_SINT32X2,  VK_FORMAT_R32G32_SINT,         8u,  "SINT32X2" },
		{ ABYSSAL_VERTEX_FORMAT_SINT32X3,  VK_FORMAT_R32G32B32_SINT,      12u, "SINT32X3" },
		{ ABYSSAL_VERTEX_FORMAT_SINT32X4,  VK_FORMAT_R32G32B32A32_SINT,   16u, "SINT32X4" },
		{ ABYSSAL_VERTEX_FORMAT_UNORM8X4,  VK_FORMAT_R8G8B8A8_UNORM,      4u,  "UNORM8X4" }
	};
	const size_t count = sizeof(expected) / sizeof(expected[0]);
	size_t i = 0;
	char message[96];

	CHECK((size_t)ABYSSAL_VERTEX_FORMAT_COUNT == count, "every engine format has an expected entry");
	for(i = 0; i < count; i++)
	{
		snprintf(message, sizeof(message), "%s -> its VkFormat", expected[i].name);
		CHECK(expected[i].vk_format == vulkan_vertex_format(expected[i].format), message);
		// The engine size (used by the stride check) must be the VkFormat size
		// La taille du moteur (contrôle du stride) doit être celle du VkFormat
		snprintf(message, sizeof(message), "%s engine size = VkFormat size", expected[i].name);
		CHECK(expected[i].size == vertex_format_size(expected[i].format), message);
	}
	CHECK(VK_FORMAT_UNDEFINED == vulkan_vertex_format(ABYSSAL_VERTEX_FORMAT_COUNT), "COUNT -> VK_FORMAT_UNDEFINED");
	CHECK(VK_FORMAT_UNDEFINED == vulkan_vertex_format((abyssal_engine_vertex_format)1000), "1000 -> VK_FORMAT_UNDEFINED");
	printf("  ok format table\n");
}

static void test_limits(int* failures)
{
	VkPhysicalDeviceLimits device_limits;
	vertex_input_limits limits;
	memset(&device_limits, 0, sizeof(device_limits));
	device_limits.maxVertexInputBindings = 17u;
	device_limits.maxVertexInputAttributes = 29u;
	device_limits.maxVertexInputBindingStride = 2048u;
	device_limits.maxVertexInputAttributeOffset = 2047u;
	device_limits.maxPushConstantsSize = 999u; // unrelated / sans rapport
	memset(&limits, 0xFF, sizeof(limits));
	vulkan_vertex_input_limits(&device_limits, &limits);
	CHECK(17u == limits.max_bindings, "max_bindings = maxVertexInputBindings");
	CHECK(29u == limits.max_attributes, "max_attributes = maxVertexInputAttributes");
	CHECK(2048u == limits.max_binding_stride, "max_binding_stride = maxVertexInputBindingStride");
	CHECK(2047u == limits.max_attribute_offset, "max_attribute_offset = maxVertexInputAttributeOffset");
	printf("  ok limits\n");
}

static void test_translate_empty(int* failures)
{
	abyssal_engine_vertex_input_desc desc;
	vulkan_vertex_input input;
	memset(&desc, 0, sizeof(desc));
	memset(&input, 0xFF, sizeof(input));
	vulkan_vertex_input_translate(&desc, &input);
	CHECK(0u == input.binding_count && 0u == input.attribute_count, "empty: counts 0");
	CHECK(all_zero(&input, sizeof(input)), "empty: whole struct zeroed");

	VkPipelineVertexInputStateCreateInfo state = vulkan_vertex_input_state(&input);
	CHECK(VK_STRUCTURE_TYPE_PIPELINE_VERTEX_INPUT_STATE_CREATE_INFO == state.sType, "empty state: sType");
	CHECK(NULL == state.pNext && 0u == state.flags, "empty state: pNext NULL, flags 0");
	CHECK(0u == state.vertexBindingDescriptionCount && NULL == state.pVertexBindingDescriptions, "empty state: no binding");
	CHECK(0u == state.vertexAttributeDescriptionCount && NULL == state.pVertexAttributeDescriptions, "empty state: no attribute");
	printf("  ok empty vertex input\n");
}

static void test_translate_interleaved_instance(int* failures)
{
	// Per vertex: position, normal, uv, colour (36 bytes); per instance: offset + id
	// Par vertex : position, normale, uv, couleur ; par instance : décalage + id
	const abyssal_engine_vertex_binding_desc bindings[] = {
		{ 2u, 36u, ABYSSAL_VERTEX_INPUT_RATE_VERTEX },
		{ 5u, 20u, ABYSSAL_VERTEX_INPUT_RATE_INSTANCE }
	};
	const abyssal_engine_vertex_attribute_desc attributes[] = {
		{ 0u, 2u, ABYSSAL_VERTEX_FORMAT_FLOAT32X3, 0u },
		{ 1u, 2u, ABYSSAL_VERTEX_FORMAT_FLOAT32X3, 12u },
		{ 3u, 2u, ABYSSAL_VERTEX_FORMAT_FLOAT32X2, 24u },
		{ 2u, 2u, ABYSSAL_VERTEX_FORMAT_UNORM8X4, 32u },
		{ 7u, 5u, ABYSSAL_VERTEX_FORMAT_FLOAT32X4, 0u },
		{ 8u, 5u, ABYSSAL_VERTEX_FORMAT_UINT32, 16u }
	};
	const VkFormat formats[] = {
		VK_FORMAT_R32G32B32_SFLOAT, VK_FORMAT_R32G32B32_SFLOAT, VK_FORMAT_R32G32_SFLOAT,
		VK_FORMAT_R8G8B8A8_UNORM, VK_FORMAT_R32G32B32A32_SFLOAT, VK_FORMAT_R32_UINT
	};
	abyssal_engine_vertex_input_desc desc;
	vulkan_vertex_input input;
	uint32_t i = 0;
	int fields_ok = 1;

	desc.bindings = bindings;
	desc.binding_count = 2u;
	desc.attributes = attributes;
	desc.attribute_count = 6u;
	CHECK(VERTEX_INPUT_CHECK_OK == vertex_input_desc_check(&desc), "interleaved + instance: valid description");
	vulkan_vertex_input_translate(&desc, &input);

	CHECK(2u == input.binding_count && 6u == input.attribute_count, "interleaved + instance: counts 2 / 6");
	CHECK(2u == input.bindings[0].binding && 36u == input.bindings[0].stride
		&& VK_VERTEX_INPUT_RATE_VERTEX == input.bindings[0].inputRate, "binding 0: number, stride, rate VERTEX");
	CHECK(5u == input.bindings[1].binding && 20u == input.bindings[1].stride
		&& VK_VERTEX_INPUT_RATE_INSTANCE == input.bindings[1].inputRate, "binding 1: number, stride, rate INSTANCE");
	for(i = 0; i < 6u; i++)
	{
		if(attributes[i].location != input.attributes[i].location || attributes[i].binding != input.attributes[i].binding
			|| formats[i] != input.attributes[i].format || attributes[i].offset != input.attributes[i].offset)
			fields_ok = 0;
	}
	CHECK(fields_ok, "attributes: location, binding, format, offset in description order");

	VkPipelineVertexInputStateCreateInfo state = vulkan_vertex_input_state(&input);
	CHECK(2u == state.vertexBindingDescriptionCount && input.bindings == state.pVertexBindingDescriptions,
		"state: binding count and array");
	CHECK(6u == state.vertexAttributeDescriptionCount && input.attributes == state.pVertexAttributeDescriptions,
		"state: attribute count and array");
	printf("  ok interleaved + instance layout\n");
}

static void test_translate_clears_stale(int* failures)
{
	const abyssal_engine_vertex_binding_desc binding = { 0u, 8u, ABYSSAL_VERTEX_INPUT_RATE_VERTEX };
	const abyssal_engine_vertex_attribute_desc attribute = { 0u, 0u, ABYSSAL_VERTEX_FORMAT_FLOAT32X2, 0u };
	abyssal_engine_vertex_input_desc desc;
	vulkan_vertex_input input;
	desc.bindings = &binding;
	desc.binding_count = 1u;
	desc.attributes = &attribute;
	desc.attribute_count = 1u;
	memset(&input, 0xFF, sizeof(input));
	vulkan_vertex_input_translate(&desc, &input);
	CHECK(all_zero(&(input.bindings[1]), sizeof(input.bindings) - sizeof(input.bindings[0])), "unused bindings zeroed");
	CHECK(all_zero(&(input.attributes[1]), sizeof(input.attributes) - sizeof(input.attributes[0])), "unused attributes zeroed");
	CHECK(VK_FORMAT_R32G32_SFLOAT == input.attributes[0].format && 8u == input.bindings[0].stride, "used entries translated");
	printf("  ok stale entries cleared\n");
}

static void test_translate_maxima(int* failures)
{
	abyssal_engine_vertex_binding_desc bindings[ABYSSAL_ENGINE_MAX_VERTEX_BINDINGS];
	abyssal_engine_vertex_attribute_desc attributes[ABYSSAL_ENGINE_MAX_VERTEX_ATTRIBUTES];
	abyssal_engine_vertex_input_desc desc;
	vulkan_vertex_input input;
	uint32_t i = 0;
	int fields_ok = 1;
	for(i = 0; i < ABYSSAL_ENGINE_MAX_VERTEX_BINDINGS; i++)
	{
		bindings[i].binding = ABYSSAL_ENGINE_MAX_VERTEX_BINDINGS - 1u - i;
		bindings[i].stride = 16u;
		bindings[i].input_rate = (0u == (i % 2u)) ? ABYSSAL_VERTEX_INPUT_RATE_VERTEX : ABYSSAL_VERTEX_INPUT_RATE_INSTANCE;
	}
	for(i = 0; i < ABYSSAL_ENGINE_MAX_VERTEX_ATTRIBUTES; i++)
	{
		attributes[i].location = i;
		attributes[i].binding = i % ABYSSAL_ENGINE_MAX_VERTEX_BINDINGS;
		attributes[i].format = ABYSSAL_VERTEX_FORMAT_SINT32X4;
		attributes[i].offset = 0u;
	}
	desc.bindings = bindings;
	desc.binding_count = ABYSSAL_ENGINE_MAX_VERTEX_BINDINGS;
	desc.attributes = attributes;
	desc.attribute_count = ABYSSAL_ENGINE_MAX_VERTEX_ATTRIBUTES;
	CHECK(VERTEX_INPUT_CHECK_OK == vertex_input_desc_check(&desc), "maxima: valid description");
	vulkan_vertex_input_translate(&desc, &input);
	CHECK(ABYSSAL_ENGINE_MAX_VERTEX_BINDINGS == input.binding_count, "maxima: 16 bindings");
	CHECK(ABYSSAL_ENGINE_MAX_VERTEX_ATTRIBUTES == input.attribute_count, "maxima: 16 attributes");
	for(i = 0; i < ABYSSAL_ENGINE_MAX_VERTEX_BINDINGS; i++)
	{
		VkVertexInputRate rate = (0u == (i % 2u)) ? VK_VERTEX_INPUT_RATE_VERTEX : VK_VERTEX_INPUT_RATE_INSTANCE;
		if(bindings[i].binding != input.bindings[i].binding || rate != input.bindings[i].inputRate)
			fields_ok = 0;
	}
	for(i = 0; i < ABYSSAL_ENGINE_MAX_VERTEX_ATTRIBUTES; i++)
	{
		if(i != input.attributes[i].location || VK_FORMAT_R32G32B32A32_SINT != input.attributes[i].format)
			fields_ok = 0;
	}
	CHECK(fields_ok, "maxima: every entry translated");
	printf("  ok maxima\n");
}

int main(void)
{
	int failures = 0;
	printf("Abyssal Engine Vulkan vertex input translation tests\n");
	test_format_table(&failures);
	test_limits(&failures);
	test_translate_empty(&failures);
	test_translate_interleaved_instance(&failures);
	test_translate_clears_stale(&failures);
	test_translate_maxima(&failures);
	if(0 != failures)
	{
		fprintf(stderr, "%d failure(s)\n", failures);
		return 1;
	}
	printf("All Vulkan vertex input translation tests passed\n");
	return 0;
}
