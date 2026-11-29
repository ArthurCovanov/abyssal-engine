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

/** Byte offsets of the fields of both 32-byte headers (little-endian uint32 each). */
#define ASSET_OFF_MAGIC          0u
#define ASSET_OFF_VERSION        4u
#define ASSET_OFF_FORMAT         8u   /* texture */
#define ASSET_OFF_WIDTH          12u  /* texture */
#define ASSET_OFF_HEIGHT         16u  /* texture */
#define ASSET_OFF_MIP_LEVELS     20u  /* texture */
#define ASSET_OFF_STRIDE         8u   /* mesh */
#define ASSET_OFF_VERTEX_COUNT   12u  /* mesh */
#define ASSET_OFF_INDEX_COUNT    16u  /* mesh */
#define ASSET_OFF_INDEX_TYPE     20u  /* mesh */
#define ASSET_OFF_RESERVED_0     24u  /* both */
#define ASSET_OFF_RESERVED_1     28u  /* both */

/** PNG signature: 0x89 'P' 'N' 'G' 0x0D 0x0A 0x1A 0x0A. */
static const unsigned char ASSET_PNG_SIGNATURE[8] = { 0x89u, 'P', 'N', 'G', 0x0Du, 0x0Au, 0x1Au, 0x0Au };

/** Ogg capture pattern. */
static const unsigned char ASSET_OGG_SIGNATURE[4] = { 'O', 'g', 'g', 'S' };

/** Read a little-endian uint32 byte by byte (no alignment requirement). */
static uint32_t read_u32(const unsigned char* p)
{
	return (uint32_t)p[0] | ((uint32_t)p[1] << 8) | ((uint32_t)p[2] << 16) | ((uint32_t)p[3] << 24);
}

abyssal_engine_status asset_parse_texture_file(const void* bytes, size_t size, asset_texture_file* out)
{
	const unsigned char* p = (const unsigned char*)bytes;
	uint32_t format = 0u;
	uint32_t width = 0u;
	uint32_t height = 0u;
	uint32_t mip_levels = 0u;
	uint32_t texel = 0u;
	uint64_t texel_bytes = 0u;

	if(NULL == out)
		return NULL_POINTER_EXCEPTION;
	memset(out, 0, sizeof(*out));
	if(NULL == bytes || size < ASSET_FILE_HEADER_BYTES)
		return RESOURCE_DECODE_EXCEPTION;
	if(ABYSSAL_ASSET_TEXTURE_MAGIC != read_u32(p + ASSET_OFF_MAGIC))
		return RESOURCE_DECODE_EXCEPTION;
	if(ABYSSAL_ASSET_FILE_VERSION != read_u32(p + ASSET_OFF_VERSION))
		return RESOURCE_DECODE_EXCEPTION;
	if(0u != read_u32(p + ASSET_OFF_RESERVED_0) || 0u != read_u32(p + ASSET_OFF_RESERVED_1))
		return RESOURCE_DECODE_EXCEPTION;

	format = read_u32(p + ASSET_OFF_FORMAT);
	if(format >= (uint32_t)ABYSSAL_FORMAT_COUNT)
		return RESOURCE_DECODE_EXCEPTION;
	if(ABYSSAL_FORMAT_SWAPCHAIN == (abyssal_engine_format)format)
		return RESOURCE_DECODE_EXCEPTION;
	if(0 != texture_format_is_depth((abyssal_engine_format)format))
		return RESOURCE_DECODE_EXCEPTION;

	width = read_u32(p + ASSET_OFF_WIDTH);
	height = read_u32(p + ASSET_OFF_HEIGHT);
	if(0u == width || width > ASSET_TEXTURE_MAX_DIMENSION)
		return RESOURCE_DECODE_EXCEPTION;
	if(0u == height || height > ASSET_TEXTURE_MAX_DIMENSION)
		return RESOURCE_DECODE_EXCEPTION;

	mip_levels = read_u32(p + ASSET_OFF_MIP_LEVELS);
	if(mip_levels > texture_full_mip_count(width, height))
		return RESOURCE_DECODE_EXCEPTION;

	texel = texture_format_texel_size((abyssal_engine_format)format);
	if(0u == texel)
		return RESOURCE_DECODE_EXCEPTION;
	// 16384 x 16384 x 16 fits in 64 bits / le produit tient sur 64 bits
	texel_bytes = (uint64_t)width * (uint64_t)height * (uint64_t)texel;
	if((uint64_t)size != (uint64_t)ASSET_FILE_HEADER_BYTES + texel_bytes)
		return RESOURCE_DECODE_EXCEPTION;

	out->format = (abyssal_engine_format)format;
	out->width = width;
	out->height = height;
	out->mip_levels = mip_levels;
	out->texels = p + ASSET_FILE_HEADER_BYTES;
	out->texel_bytes = texel_bytes;
	return RETURN_SUCCESS;
}

abyssal_engine_status asset_parse_mesh_file(const void* bytes, size_t size, asset_mesh_file* out)
{
	const unsigned char* p = (const unsigned char*)bytes;
	uint32_t stride = 0u;
	uint32_t vertex_count = 0u;
	uint32_t index_count = 0u;
	uint32_t index_type = 0u;
	uint32_t index_size = 0u;
	uint64_t vertex_bytes = 0u;
	uint64_t index_bytes = 0u;
	uint64_t available = 0u;
	uint32_t i = 0u;

	if(NULL == out)
		return NULL_POINTER_EXCEPTION;
	memset(out, 0, sizeof(*out));
	if(NULL == bytes || size < ASSET_FILE_HEADER_BYTES)
		return RESOURCE_DECODE_EXCEPTION;
	if(ABYSSAL_ASSET_MESH_MAGIC != read_u32(p + ASSET_OFF_MAGIC))
		return RESOURCE_DECODE_EXCEPTION;
	if(ABYSSAL_ASSET_FILE_VERSION != read_u32(p + ASSET_OFF_VERSION))
		return RESOURCE_DECODE_EXCEPTION;
	if(0u != read_u32(p + ASSET_OFF_RESERVED_0) || 0u != read_u32(p + ASSET_OFF_RESERVED_1))
		return RESOURCE_DECODE_EXCEPTION;

	stride = read_u32(p + ASSET_OFF_STRIDE);
	vertex_count = read_u32(p + ASSET_OFF_VERTEX_COUNT);
	if(0u == stride || 0u == vertex_count)
		return RESOURCE_DECODE_EXCEPTION;

	index_count = read_u32(p + ASSET_OFF_INDEX_COUNT);
	index_type = read_u32(p + ASSET_OFF_INDEX_TYPE);
	if(index_type >= (uint32_t)ABYSSAL_INDEX_TYPE_COUNT)
		return RESOURCE_DECODE_EXCEPTION;
	if(0u == index_count && 0u != index_type)
		return RESOURCE_DECODE_EXCEPTION;
	index_size = (ABYSSAL_INDEX_TYPE_UINT32 == (abyssal_engine_index_type)index_type) ? 4u : 2u;

	// Each size is compared with the bytes left before any sum: an overflowing product is above them / un produit débordant dépasse le reste
	available = (uint64_t)size - ASSET_FILE_HEADER_BYTES;
	vertex_bytes = (uint64_t)stride * (uint64_t)vertex_count;
	if(vertex_bytes > available)
		return RESOURCE_DECODE_EXCEPTION;
	index_bytes = (uint64_t)index_count * (uint64_t)index_size;
	if(index_bytes != available - vertex_bytes)
		return RESOURCE_DECODE_EXCEPTION;

	// Every index addresses an existing vertex / chaque index désigne un sommet existant
	if(0u != index_count)
	{
		const unsigned char* indices = p + ASSET_FILE_HEADER_BYTES + vertex_bytes;

		for(i = 0u; i < index_count; i++)
		{
			uint32_t value = 0u;

			if(ABYSSAL_INDEX_TYPE_UINT32 == (abyssal_engine_index_type)index_type)
			{
				uint32_t v32 = 0u;

				memcpy(&v32, indices + (size_t)i * 4u, 4u);
				value = v32;
			}
			else
			{
				uint16_t v16 = 0u;

				memcpy(&v16, indices + (size_t)i * 2u, 2u);
				value = v16;
			}
			if(value >= vertex_count)
				return RESOURCE_DECODE_EXCEPTION;
		}
	}

	out->vertex_stride = stride;
	out->vertex_count = vertex_count;
	out->index_count = index_count;
	out->index_type = (abyssal_engine_index_type)index_type;
	out->vertices = p + ASSET_FILE_HEADER_BYTES;
	out->vertex_bytes = vertex_bytes;
	if(0u != index_count)
	{
		out->indices = p + ASSET_FILE_HEADER_BYTES + vertex_bytes;
		out->index_bytes = index_bytes;
	}
	else
	{
		out->index_type = ABYSSAL_INDEX_TYPE_UINT16;
	}
	return RETURN_SUCCESS;
}

int asset_is_png(const void* bytes, size_t size)
{
	if(NULL == bytes || size < sizeof(ASSET_PNG_SIGNATURE))
		return 0;
	return 0 == memcmp(bytes, ASSET_PNG_SIGNATURE, sizeof(ASSET_PNG_SIGNATURE));
}

int asset_is_ogg(const void* bytes, size_t size)
{
	if(NULL == bytes || size < sizeof(ASSET_OGG_SIGNATURE))
		return 0;
	return 0 == memcmp(bytes, ASSET_OGG_SIGNATURE, sizeof(ASSET_OGG_SIGNATURE));
}

int asset_is_raw_texture(const void* bytes, size_t size)
{
	if(NULL == bytes || size < 4u)
		return 0;
	return ABYSSAL_ASSET_TEXTURE_MAGIC == read_u32((const unsigned char*)bytes);
}
