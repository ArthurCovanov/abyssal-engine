/**
 * @file    031_test_vulkan_version.c
 * @brief   Unit tests of the Vulkan 1.1 version negotiation and of the device
 *          extension check (rendering/vulkan/vulkan_version.h).
 *
 * @details Pure: Vulkan headers only, no loader, no GPU (design DESIGN-0003
 *          A.7). Instance apiVersion = min(loader, 1.1) and a loader below
 *          1.1 refused; device effective version = min(instance, device), a
 *          device below 1.1 refused; patch numbers never matter; a non-zero
 *          variant (not the Vulkan API) is never supported; only required
 *          device extensions are checked (extra available ones are ignored,
 *          never enabled). Every expected value is an exact version.
 *
 * @par Français
 *          Tests de la négociation de version Vulkan (socle 1.1) et du
 *          contrôle des extensions device, sans loader ni GPU.
 *
 * @note    Abyssal Engine
 */

#include <stdint.h>
#include <stdio.h>
#include <string.h>

#include <vulkan/vulkan.h>

#include "rendering/vulkan/vulkan_version.h"

#define CHECK(cond, msg) do { if(!(cond)) { fprintf(stderr, "  FAIL %s (%s:%d)\n", msg, __FILE__, __LINE__); (*failures)++; } } while(0)

/** Vulkan-variant version major.minor.patch. */
#define VERSION(major, minor, patch) VK_MAKE_API_VERSION(0u, (major), (minor), (patch))

static void test_bounds(int* failures)
{
	CHECK(VERSION(1, 1, 0) == VULKAN_VERSION_MIN, "minimum version is 1.1");
	CHECK(VERSION(1, 1, 0) == VULKAN_VERSION_MAX, "instance cap is 1.1 (no higher-version code path yet)");
	printf("  ok version bounds\n");
}

static void test_instance_request(int* failures)
{
	CHECK(0u == vulkan_version_instance_request(VERSION(1, 0, 0)), "loader 1.0.0 refused");
	CHECK(0u == vulkan_version_instance_request(VERSION(1, 0, 290)), "loader 1.0.290 refused (patch does not lift it)");
	CHECK(0u == vulkan_version_instance_request(0u), "loader version 0 refused");
	CHECK(VERSION(1, 1, 0) == vulkan_version_instance_request(VERSION(1, 1, 0)), "loader 1.1.0 -> 1.1.0");
	CHECK(VERSION(1, 1, 0) == vulkan_version_instance_request(VERSION(1, 1, 130)), "loader 1.1.130 -> 1.1.0 (patch dropped)");
	CHECK(VERSION(1, 1, 0) == vulkan_version_instance_request(VERSION(1, 2, 0)), "loader 1.2.0 -> capped to 1.1.0");
	CHECK(VERSION(1, 1, 0) == vulkan_version_instance_request(VERSION(1, 3, 290)), "loader 1.3.290 -> capped to 1.1.0");
	CHECK(VERSION(1, 1, 0) == vulkan_version_instance_request(VERSION(2, 0, 0)), "loader 2.0.0 -> capped to 1.1.0");
	CHECK(0u == vulkan_version_instance_request(VK_MAKE_API_VERSION(1u, 1u, 3u, 0u)), "variant 1 loader refused");
	CHECK(0u == vulkan_version_instance_request(VK_MAKE_API_VERSION(7u, 1u, 3u, 0u)), "variant 7 loader refused");
	printf("  ok instance request\n");
}

static void test_effective(int* failures)
{
	CHECK(VERSION(1, 0, 0) == vulkan_version_effective(VERSION(1, 1, 0), VERSION(1, 0, 250)), "instance 1.1 + device 1.0.250 -> 1.0.0");
	CHECK(VERSION(1, 1, 0) == vulkan_version_effective(VERSION(1, 1, 0), VERSION(1, 1, 200)), "instance 1.1 + device 1.1.200 -> 1.1.0");
	CHECK(VERSION(1, 1, 0) == vulkan_version_effective(VERSION(1, 1, 0), VERSION(1, 3, 290)), "instance 1.1 + device 1.3.290 -> 1.1.0");
	CHECK(VERSION(1, 1, 0) == vulkan_version_effective(VERSION(1, 1, 0), VERSION(1, 2, 5)), "instance 1.1 + device 1.2.5 -> 1.1.0");
	CHECK(VERSION(1, 2, 0) == vulkan_version_effective(VERSION(1, 3, 0), VERSION(1, 2, 9)), "instance 1.3 + device 1.2.9 -> 1.2.0 (min, both ways)");
	CHECK(VERSION(1, 2, 0) == vulkan_version_effective(VERSION(1, 2, 9), VERSION(1, 3, 0)), "instance 1.2.9 + device 1.3 -> 1.2.0");
	CHECK(0u == vulkan_version_effective(VK_MAKE_API_VERSION(1u, 1u, 1u, 0u), VERSION(1, 3, 0)), "variant instance -> 0");
	CHECK(0u == vulkan_version_effective(VERSION(1, 1, 0), VK_MAKE_API_VERSION(1u, 1u, 3u, 0u)), "variant device -> 0");
	printf("  ok effective version\n");
}

static void test_supported(int* failures)
{
	CHECK(0 == vulkan_version_supported(0u), "0 not supported");
	CHECK(0 == vulkan_version_supported(VERSION(1, 0, 0)), "1.0.0 not supported");
	CHECK(0 == vulkan_version_supported(VERSION(1, 0, 999)), "1.0.999 not supported (patch does not count)");
	CHECK(1 == vulkan_version_supported(VERSION(1, 1, 0)), "1.1.0 supported");
	CHECK(1 == vulkan_version_supported(VERSION(1, 1, 7)), "1.1.7 supported");
	CHECK(1 == vulkan_version_supported(VERSION(1, 3, 0)), "1.3.0 supported");
	CHECK(0 == vulkan_version_supported(VK_MAKE_API_VERSION(1u, 1u, 3u, 0u)), "variant 1 not supported");
	printf("  ok supported\n");
}

/** Renderer decision chain: 1 and *effective when the device is accepted, 0 when refused. */
static int decide(uint32_t loader, uint32_t device, uint32_t* effective)
{
	const uint32_t request = vulkan_version_instance_request(loader);
	*effective = 0u;
	if(0u == request)
		return 0;
	*effective = vulkan_version_effective(request, device);
	return vulkan_version_supported(*effective);
}

static void test_decisions(int* failures)
{
	uint32_t effective = 0xFFFFFFFFu;
	CHECK(0 == decide(VERSION(1, 0, 0), VERSION(1, 3, 0), &effective) && 0u == effective, "loader 1.0: refused before any device");
	CHECK(0 == decide(VERSION(1, 3, 290), VERSION(1, 0, 0), &effective) && VERSION(1, 0, 0) == effective, "device 1.0 refused");
	CHECK(1 == decide(VERSION(1, 3, 290), VERSION(1, 1, 0), &effective) && VERSION(1, 1, 0) == effective, "device 1.1 accepted, effective 1.1");
	CHECK(1 == decide(VERSION(1, 3, 290), VERSION(1, 3, 260), &effective) && VERSION(1, 1, 0) == effective,
	      "device 1.3 with the instance capped at 1.1: accepted, effective 1.1");
	printf("  ok renderer decisions\n");
}

/** Fill one VkExtensionProperties. */
static VkExtensionProperties extension(const char* name)
{
	VkExtensionProperties properties;
	memset(&properties, 0, sizeof(properties));
	snprintf(properties.extensionName, sizeof(properties.extensionName), "%s", name);
	properties.specVersion = 1u;
	return properties;
}

static void test_extensions(int* failures)
{
	const char* const swapchain[] = { VK_KHR_SWAPCHAIN_EXTENSION_NAME };
	const char* const three[] = { "A_ext", "B_ext", "C_ext" };
	VkExtensionProperties available[3];

	available[0] = extension(VK_KHR_SWAPCHAIN_EXTENSION_NAME);
	CHECK(-1 == vulkan_extensions_missing(swapchain, 1u, available, 1u), "swapchain available -> none missing");
	CHECK(0 == vulkan_extensions_missing(swapchain, 1u, NULL, 0u), "nothing available -> index 0 missing");

	available[0] = extension("VK_KHR_maintenance1");
	available[1] = extension(VK_KHR_SWAPCHAIN_EXTENSION_NAME);
	available[2] = extension("VK_EXT_memory_budget");
	CHECK(-1 == vulkan_extensions_missing(swapchain, 1u, available, 3u), "extra available extensions are ignored");

	available[0] = extension("A_ext");
	available[1] = extension("C_ext");
	CHECK(1 == vulkan_extensions_missing(three, 3u, available, 2u), "first missing is B_ext (index 1)");
	available[0] = extension("B_ext");
	CHECK(0 == vulkan_extensions_missing(three, 3u, available, 1u), "first missing is A_ext (index 0)");
	available[0] = extension("C_ext");
	available[1] = extension("B_ext");
	available[2] = extension("A_ext");
	CHECK(-1 == vulkan_extensions_missing(three, 3u, available, 3u), "order of the available list does not matter");
	CHECK(2 == vulkan_extensions_missing(three, 3u, available + 1, 2u), "last missing is C_ext (index 2)");

	available[0] = extension("VK_KHR_swap");
	CHECK(0 == vulkan_extensions_missing(swapchain, 1u, available, 1u), "a prefix of the name does not match");
	available[0] = extension("VK_KHR_swapchain_mutable_format");
	CHECK(0 == vulkan_extensions_missing(swapchain, 1u, available, 1u), "a longer name starting with it does not match");
	CHECK(-1 == vulkan_extensions_missing(swapchain, 0u, NULL, 0u), "no required extension -> none missing");
	printf("  ok device extensions\n");
}

int main(void)
{
	int failure_count = 0;
	int* failures = &failure_count;

	printf("Abyssal Engine Vulkan version tests\n");
	test_bounds(failures);
	test_instance_request(failures);
	test_effective(failures);
	test_supported(failures);
	test_decisions(failures);
	test_extensions(failures);

	if(0 != failure_count)
	{
		fprintf(stderr, "%d failure(s)\n", failure_count);
		return 1;
	}
	printf("All Vulkan version tests passed\n");
	return 0;
}
