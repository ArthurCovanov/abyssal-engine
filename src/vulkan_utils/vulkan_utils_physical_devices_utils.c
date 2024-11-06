/***********************************************************************/
/* Name        : vulkan_utils_getters.c                                */
/* Author      : Arthur Covanov                                        */
/* Version     : 0.1                                                   */
/* Copyright   : GPL                                                   */
/* Description : Vulkan Utilitaries compatible with Vulkan >= 1.1.73.0 */
/***********************************************************************/

#include <vulkan/vulkan.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "c_utils.h"
#include "vulkan_utils.h"

int vkuListPhysicalDevicesNamesIntoArray(const uint32_t physicalDevicesCount, const VkPhysicalDevice* physicalDevices, char*** target)
{
	//int length = 0;
	*target = NULL;
	*target = (char**)malloc(physicalDevicesCount * sizeof(char*));

	unsigned int i = 0;
	for(i = 0; i < physicalDevicesCount; i++)
	{
		/*const char physicalDeviceLabel[] = "physical_device_";
		char* physicalDeviceName = (char*) malloc((strlen(physicalDeviceLabel) + 3 + 32) * sizeof(char));
		sprintf(physicalDeviceName, "%s(%i)", physicalDeviceLabel, i);*/

		//char* deviceName;
		//int deviceNameSize;

		VkPhysicalDeviceProperties physicalDeviceProperties;
		vkGetPhysicalDeviceProperties(physicalDevices[i], &physicalDeviceProperties);
		/*deviceNameSize = */stprintf(&((*target)[i]), "%s\0", physicalDeviceProperties.deviceName);
		
		/*if(deviceNameSize < 0)
		{
			*target = NULL;
			free(physicalDeviceName);
			return deviceNameSize;
		}

		free(physicalDeviceName);
		*target = (char*) realloc(*target, (length+(deviceNameSize)+1)*sizeof(char));
		(*target)[length] = '\0';

		strcat(*target, deviceName);

		free(deviceName);

		length+=(deviceNameSize);*/
	}
	return physicalDevicesCount;
}
