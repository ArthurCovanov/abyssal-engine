/***********************************************************************/
/* Name        : vulkan_utils_descriptions_into_string.h               */
/* Author      : Arthur Covanov                                        */
/* Version     : 0.1                                                   */
/* Copyright   : GPL                                                   */
/* Description : Vulkan Utilitaries compatible with Vulkan >= 1.1.73.0 */
/***********************************************************************/

#ifndef INC_VULKAN_UTILS_PHYSICAL_DEVICES_UTILS_H_
#define INC_VULKAN_UTILS_PHYSICAL_DEVICES_UTILS_H_

#include <e_libs/vulkan/vulkan.h>

int vkuListPhysicalDevicesNamesIntoArray(const uint32_t physicalDevicesCount, const VkPhysicalDevice* physicalDevices, char*** target);

#endif /* INC_VULKAN_UTILS_PHYSICAL_DEVICES_UTILS_H_ */
