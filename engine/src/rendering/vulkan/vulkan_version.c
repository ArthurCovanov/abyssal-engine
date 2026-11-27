/**
 * @file    vulkan_version.c
 * @brief   Vulkan version negotiation and device extension check (pure).
 *
 * @details No loader call, no allocation: arithmetic on VK_MAKE_API_VERSION
 *          values and string comparisons. See vulkan_version.h.
 *
 * @par Français
 *          Négociation de version et contrôle d'extensions, sans appel Vulkan.
 *
 * @note    Abyssal Engine
 */

#include <string.h>

#include "rendering/vulkan/vulkan_version.h"

/** major.minor of a Vulkan-variant version (patch dropped), 0 for another variant. */
static uint32_t major_minor(uint32_t version)
{
	if(0u != VK_API_VERSION_VARIANT(version))
		return 0u;
	return VK_MAKE_API_VERSION(0u, VK_API_VERSION_MAJOR(version), VK_API_VERSION_MINOR(version), 0u);
}

uint32_t vulkan_version_instance_request(uint32_t loader_version)
{
	const uint32_t loader = major_minor(loader_version);
	if(loader < VULKAN_VERSION_MIN)
		return 0u;
	return (loader < VULKAN_VERSION_MAX) ? loader : VULKAN_VERSION_MAX;
}

uint32_t vulkan_version_effective(uint32_t instance_version, uint32_t device_version)
{
	const uint32_t instance = major_minor(instance_version);
	const uint32_t device = major_minor(device_version);
	return (instance < device) ? instance : device;
}

int vulkan_version_supported(uint32_t effective_version)
{
	return major_minor(effective_version) >= VULKAN_VERSION_MIN;
}

int vulkan_extensions_missing(const char* const* required, uint32_t required_count,
                              const VkExtensionProperties* available, uint32_t available_count)
{
	uint32_t i = 0;
	uint32_t j = 0;
	for(i = 0; i < required_count; i++)
	{
		int found = 0;
		for(j = 0; j < available_count && !found; j++)
			found = (0 == strcmp(available[j].extensionName, required[i]));
		if(!found)
			return (int)i;
	}
	return -1;
}
