/**
 * @file    spirv_module.c
 * @brief   INTERNAL: SPIR-V module header check and word copy.
 *
 * @details Reads the first word with memcpy (the file buffer may be
 *          unaligned) and compares it with the magic in both byte orders.
 *
 * @par Français
 *          Lit le premier mot par memcpy (tampon peut-être non aligné) et le
 *          compare au mot magique dans les deux ordres d'octets.
 *
 * @note    Abyssal Engine
 */

#include "resources/loader/shader/spirv_module.h"

#include <string.h>

static uint32_t spirv_swap32(uint32_t value)
{
	return ((value & 0x000000FFu) << 24) | ((value & 0x0000FF00u) << 8)
		| ((value & 0x00FF0000u) >> 8) | ((value & 0xFF000000u) >> 24);
}

spirv_module_order spirv_module_check(const void* bytes, size_t size)
{
	uint32_t magic;
	if(NULL == bytes || size < RES_SPIRV_MIN_SIZE || 0u != (size % sizeof(uint32_t)))
	{
		return SPIRV_MODULE_INVALID;
	}
	memcpy(&magic, bytes, sizeof(magic));
	if(RES_SPIRV_MAGIC == magic)
	{
		return SPIRV_MODULE_NATIVE;
	}
	if(RES_SPIRV_MAGIC_SWAPPED == magic)
	{
		return SPIRV_MODULE_SWAPPED;
	}
	return SPIRV_MODULE_INVALID;
}

void spirv_module_copy(uint32_t* words, const void* bytes, size_t size, spirv_module_order order)
{
	size_t count = size / sizeof(uint32_t);
	size_t i;
	if(NULL == words || NULL == bytes)
	{
		return;
	}
	memcpy(words, bytes, count * sizeof(uint32_t));
	if(SPIRV_MODULE_SWAPPED == order)
	{
		for(i = 0; i < count; i++)
		{
			words[i] = spirv_swap32(words[i]);
		}
	}
}
