/**
 * @file    asset_formats.c
 * @brief   Pure parsing of the engine raw texture / mesh files and content
 *          sniffing (see asset_formats.h).
 *
 * @par Français
 *          Lecture pure des fichiers bruts texture / maillage du moteur et
 *          reconnaissance des signatures.
 *
 * @note    Abyssal Engine
 */

#include <string.h>

#include "resources/assets/asset_formats.h"
#include "rendering/description/texture_description.h"

abyssal_engine_status asset_parse_texture_file(const void* bytes, size_t size, asset_texture_file* out)
{
	(void)bytes;
	(void)size;
	if(NULL == out)
		return NULL_POINTER_EXCEPTION;
	memset(out, 0, sizeof(*out));
	return RESOURCE_DECODE_EXCEPTION; // TODO(dev1): implement per asset_formats.h
}

abyssal_engine_status asset_parse_mesh_file(const void* bytes, size_t size, asset_mesh_file* out)
{
	(void)bytes;
	(void)size;
	if(NULL == out)
		return NULL_POINTER_EXCEPTION;
	memset(out, 0, sizeof(*out));
	return RESOURCE_DECODE_EXCEPTION; // TODO(dev1): implement per asset_formats.h
}

int asset_is_png(const void* bytes, size_t size)
{
	(void)bytes;
	(void)size;
	return 0; // TODO(dev1)
}

int asset_is_ogg(const void* bytes, size_t size)
{
	(void)bytes;
	(void)size;
	return 0; // TODO(dev1)
}

int asset_is_raw_texture(const void* bytes, size_t size)
{
	(void)bytes;
	(void)size;
	return 0; // TODO(dev1)
}
