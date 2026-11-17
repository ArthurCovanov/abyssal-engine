/**
 * @file    gpu_selection.c
 * @brief   Pure GPU identity parsing and device selection helpers.
 *
 * @details Implements the "VVVV:DDDD" parser, the instance rank computation
 *          and the lookup of the requested device (id + instance first, then
 *          first exact name). Used by the configuration/CLI layer and by
 *          pickPhysicalDevice in the graphic engine.
 *
 * @par Français
 *          Analyse de l'identité GPU et aides de sélection, sans Vulkan.
 *          Implémente l'analyse "VVVV:DDDD", le calcul du rang d'instance et
 *          la recherche du périphérique demandé (id + instance d'abord, puis
 *          premier nom identique). Utilisé par la couche configuration/CLI et
 *          par pickPhysicalDevice du moteur graphique.
 *
 * @note    Abyssal Engine
 */

#include <ctype.h>
#include <stdlib.h>
#include <string.h>

#include "abyssal_engine/graphic_engine/gpu_selection.h"

/**
 * @brief   Parse 1 to 8 hexadecimal digits between begin and end.
 *
 * @par Français
 *          Analyse 1 à 8 chiffres hexadécimaux entre begin et end.
 *
 * @param[in]  begin  First character.
 * @param[in]  end    One past the last character.
 * @param[out] value  Receives the parsed value.
 * @return  1 on success, 0 on empty, too long or non-hex input.
 */
static int parseHexField(const char* begin, const char* end, uint32_t* value)
{
	size_t length = (size_t)(end - begin);
	if(0 == length || 8 < length)
		return 0;

	uint32_t result = 0;
	for(const char* c = begin; c < end; c++)
	{
		if(!isxdigit((unsigned char)*c))
			return 0;
		int digit = isdigit((unsigned char)*c) ? (*c - '0') : (tolower((unsigned char)*c) - 'a' + 10);
		result = (result << 4) | (uint32_t)digit;
	}
	*value = result;
	return 1;
}

/**
 * @brief   Parse a "VVVV:DDDD" hexadecimal GPU identity.
 *
 * @par Français
 *          Analyse une identité GPU hexadécimale "VVVV:DDDD".
 *
 * @param[in]  text      Text to parse.
 * @param[out] vendorID  Receives the vendor id on success.
 * @param[out] deviceID  Receives the device id on success.
 * @return  1 on success, 0 if malformed.
 */
int gpuSelectionParseId(const char* text, uint32_t* vendorID, uint32_t* deviceID)
{
	if(NULL == text || NULL == vendorID || NULL == deviceID)
		return 0;

	const char* colon = strchr(text, ':');
	if(NULL == colon)
		return 0;

	uint32_t vendor = 0;
	uint32_t device = 0;
	if(!parseHexField(text, colon, &vendor))
		return 0;
	if(!parseHexField(colon + 1, colon + 1 + strlen(colon + 1), &device))
		return 0;

	*vendorID = vendor;
	*deviceID = device;
	return 1;
}

/**
 * @brief   Tell whether a selection requests a specific device.
 *
 * @par Français
 *          Indique si une sélection demande un périphérique précis.
 *
 * @param[in] selection  Selection to test (may be NULL).
 * @return  1 if an id or a non-empty name is set, 0 otherwise.
 */
int gpuSelectionIsRequested(const GpuSelection* selection)
{
	if(NULL == selection)
		return 0;
	return selection->hasId || (NULL != selection->name && '\0' != selection->name[0]);
}

/**
 * @brief   Rank of a device among the devices sharing its vendor:device id.
 *
 * @par Français
 *          Rang d'un périphérique parmi ceux qui partagent son id.
 *
 * @param[in] devices  Device list in enumeration order.
 * @param[in] count    Number of devices.
 * @param[in] index    Index of the device.
 * @return  0-based instance rank (0 if index is out of range).
 */
uint32_t gpuSelectionInstanceOf(const GpuDescription* devices, uint32_t count, uint32_t index)
{
	if(NULL == devices || index >= count)
		return 0;

	uint32_t instance = 0;
	for(uint32_t i = 0; i < index; i++)
	{
		if(devices[i].vendorID == devices[index].vendorID && devices[i].deviceID == devices[index].deviceID)
			instance++;
	}
	return instance;
}

/**
 * @brief   Find the requested device in a list.
 *
 * @par Français
 *          Retrouve le périphérique demandé dans une liste.
 *
 * @param[in] devices    Device list in enumeration order.
 * @param[in] count      Number of devices.
 * @param[in] selection  Request: id + instance first, else first exact name.
 * @return  Index of the requested device, or -1 if not requested / absent.
 */
int gpuSelectionFind(const GpuDescription* devices, uint32_t count, const GpuSelection* selection)
{
	if(NULL == devices || !gpuSelectionIsRequested(selection))
		return -1;

	if(selection->hasId)
	{
		uint32_t rank = 0;
		for(uint32_t i = 0; i < count; i++)
		{
			if(devices[i].vendorID == selection->vendorID && devices[i].deviceID == selection->deviceID)
			{
				if(rank == selection->instance)
					return (int)i;
				rank++;
			}
		}
		return -1;
	}

	for(uint32_t i = 0; i < count; i++)
	{
		if(NULL != devices[i].name && 0 == strcmp(devices[i].name, selection->name))
			return (int)i;
	}
	return -1;
}
