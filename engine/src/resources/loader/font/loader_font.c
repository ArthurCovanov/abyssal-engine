/**
 * @file    loader_font.c
 * @brief   INTERNAL: built-in RES_FONT loader (TTF/OTF bytes -> resource_font), FreeType.
 *
 * @details decode validates the file with FreeType before keeping it: a
 *          FreeType library is created for this decode only
 *          (FT_Init_FreeType: no global, no state kept in the loader), face 0
 *          is opened from the manager's bytes (FT_New_Memory_Face), its
 *          metadata (face count, glyph count, units per EM, scalable flag,
 *          family and style names truncated into fixed buffers) is read, and
 *          the face and library are closed at once (FT_Done_Face,
 *          FT_Done_FreeType). The payload then keeps a copy of the file bytes,
 *          which a later FT_New_Memory_Face (glyph rendering, GPU phase) needs
 *          alive for the whole life of the face. Glyph cache / atlas: not in
 *          this phase. FreeType allocates with its own malloc (not through
 *          the manager allocator) and frees everything in FT_Done_FreeType.
 *          A file above limits->font_max_bytes (default 64 MiB) is refused
 *          before FreeType is called. Because FreeType reads tables lazily
 *          (a TTF cut after its header tables still opens), TrueType /
 *          OpenType files and collections are also checked structurally:
 *          every table directory entry must lie inside the file.
 *
 *          Placeholder: zero-length blob flagged is_placeholder = 1: no font
 *          file is embedded in the engine, so a consumer must check
 *          is_placeholder and treat it as "no font".
 *
 * @par Français
 *          Loader RES_FONT intégré : valide le fichier avec FreeType (une
 *          bibliothèque par décodage, face 0 ouverte depuis la mémoire,
 *          métadonnées copiées, face et bibliothèque fermées aussitôt), puis
 *          garde une copie des octets. Cache de glyphes / atlas : plus tard.
 *          Placeholder : blob vide marqué is_placeholder (aucune police
 *          embarquée : le consommateur doit tester is_placeholder).
 *
 * @note    Abyssal Engine
 */

#include "resources/loader/resource_loader.h"

#include <limits.h>
#include <string.h>

#include <ft2build.h>
#include FT_FREETYPE_H

/** Metadata read from face 0. / Métadonnées lues sur la face 0. */
typedef struct font_metadata
{
	int is_scalable;
	uint32_t num_faces;
	uint32_t num_glyphs;
	uint32_t units_per_em;
	char family_name[RES_FONT_NAME_MAX];
	char style_name[RES_FONT_NAME_MAX];
} font_metadata;

static void font_copy_name(char* out, const char* name)
{
	size_t length;
	if(NULL == name)
	{
		out[0] = '\0';
		return;
	}
	length = strlen(name);
	if(length >= RES_FONT_NAME_MAX)
	{
		length = RES_FONT_NAME_MAX - 1u;
	}
	memcpy(out, name, length);
	out[length] = '\0';
}

/** Read the metadata of an opened face. 0 when the face is unusable. */
static int font_read_face(FT_Face face, font_metadata* meta)
{
	if(face->num_faces < 1 || face->num_glyphs < 1)
	{
		return 0;
	}
	meta->is_scalable = FT_IS_SCALABLE(face) ? 1 : 0;
	meta->num_faces = (uint32_t)face->num_faces;
	meta->num_glyphs = (uint32_t)face->num_glyphs;
	meta->units_per_em = (uint32_t)face->units_per_EM;
	font_copy_name(meta->family_name, face->family_name);
	font_copy_name(meta->style_name, face->style_name);
	return 1;
}

static uint32_t font_be32(const unsigned char* p)
{
	return ((uint32_t)p[0] << 24) | ((uint32_t)p[1] << 16) | ((uint32_t)p[2] << 8) | (uint32_t)p[3];
}

/** 1 when every table of the sfnt offset table at offset lies inside the file. */
static int font_sfnt_tables_inside(const unsigned char* bytes, size_t size, size_t offset)
{
	size_t count;
	size_t i;
	if(offset > size || size - offset < 12u)
	{
		return 0;
	}
	count = ((size_t)bytes[offset + 4u] << 8) | (size_t)bytes[offset + 5u];
	if(0u == count || count > (size - offset - 12u) / 16u)
	{
		return 0;
	}
	for(i = 0; i < count; i++)
	{
		const unsigned char* record = bytes + offset + 12u + i * 16u;
		uint32_t table_offset = font_be32(record + 8);
		uint32_t table_length = font_be32(record + 12);
		if((size_t)table_offset > size || (size_t)table_length > size - (size_t)table_offset)
		{
			return 0;
		}
	}
	return 1;
}

/**
 * Structural check of TrueType / OpenType files and collections: every table
 * directory entry must lie inside the file. FreeType loads tables lazily, so
 * FT_New_Memory_Face alone accepts a file truncated after its header tables.
 * Other formats (Type 1, bitmap fonts...) are left to FreeType.
 */
static int font_structure_ok(const unsigned char* bytes, size_t size)
{
	uint32_t tag;
	if(size < 12u)
	{
		return 1; /* FreeType decides */
	}
	tag = font_be32(bytes);
	if(0x00010000u == tag || 0x4F54544Fu == tag || 0x74727565u == tag) /* 1.0, 'OTTO', 'true' */
	{
		return font_sfnt_tables_inside(bytes, size, 0u);
	}
	if(0x74746366u == tag) /* 'ttcf' collection */
	{
		size_t fonts = font_be32(bytes + 8);
		size_t i;
		if(0u == fonts || fonts > (size - 12u) / 4u)
		{
			return 0;
		}
		for(i = 0; i < fonts; i++)
		{
			if(!font_sfnt_tables_inside(bytes, size, font_be32(bytes + 12u + i * 4u)))
			{
				return 0;
			}
		}
	}
	return 1;
}

/** Open face 0 of the bytes with a temporary FreeType library. */
static AbyssalReturnCode font_validate(const void* bytes, size_t size, font_metadata* meta)
{
	FT_Library library = NULL;
	FT_Face face = NULL;
	int usable;
	if(size > (size_t)LONG_MAX || !font_structure_ok((const unsigned char*)bytes, size))
	{
		return RESOURCE_DECODE_EXCEPTION;
	}
	if(0 != FT_Init_FreeType(&library))
	{
		return MEMORY_ALLOCATION_EXCEPTION;
	}
	if(0 != FT_New_Memory_Face(library, (const FT_Byte*)bytes, (FT_Long)size, 0, &face))
	{
		FT_Done_FreeType(library);
		return RESOURCE_DECODE_EXCEPTION;
	}
	usable = font_read_face(face, meta);
	FT_Done_Face(face);
	FT_Done_FreeType(library);
	return usable ? RETURN_SUCCESS : RESOURCE_DECODE_EXCEPTION;
}

static AbyssalReturnCode loader_font_build(resource_loader_ctx* ctx, const void* bytes, size_t size,
	const font_metadata* meta, void** out)
{
	resource_font* font;
	size_t total;
	if(size > ((size_t)-1) - sizeof(resource_font))
	{
		return MEMORY_ALLOCATION_EXCEPTION;
	}
	total = sizeof(resource_font) + size;
	font = (resource_font*)resource_loader_alloc(ctx, total);
	if(NULL == font)
	{
		return MEMORY_ALLOCATION_EXCEPTION;
	}
	memset(font, 0, sizeof(*font));
	font->size = size;
	if(NULL == meta)
	{
		font->is_placeholder = 1;
	}
	else
	{
		font->is_scalable = meta->is_scalable;
		font->num_faces = meta->num_faces;
		font->num_glyphs = meta->num_glyphs;
		font->units_per_em = meta->units_per_em;
		memcpy(font->family_name, meta->family_name, sizeof(font->family_name));
		memcpy(font->style_name, meta->style_name, sizeof(font->style_name));
	}
	if(size > 0u)
	{
		memcpy(font->bytes, bytes, size);
	}
	resource_loader_set_memory(ctx, total, 0);
	*out = font;
	return RETURN_SUCCESS;
}

static AbyssalReturnCode loader_font_decode(void* user, resource_loader_ctx* ctx, const void* bytes, size_t size,
	void** cpu_out)
{
	const resource_loader_limits* limits = (const resource_loader_limits*)user;
	size_t max_bytes = (NULL == limits || 0u == limits->font_max_bytes) ? RES_FONT_MAX_BYTES_DEFAULT
		: limits->font_max_bytes;
	font_metadata meta;
	AbyssalReturnCode code;
	if(NULL == cpu_out || (NULL == bytes && size > 0u))
	{
		return NULL_POINTER_EXCEPTION;
	}
	if(0u == size)
	{
		return EMPTY_DATAS_EXCEPTION;
	}
	if(size > max_bytes)
	{
		return RESOURCE_DECODE_EXCEPTION; /* checked before FreeType and before any allocation */
	}
	memset(&meta, 0, sizeof(meta));
	code = font_validate(bytes, size, &meta);
	if(RETURN_SUCCESS != code)
	{
		return code;
	}
	return loader_font_build(ctx, bytes, size, &meta, cpu_out);
}

static void loader_font_destroy(void* user, resource_loader_ctx* ctx, void* payload)
{
	(void)user;
	resource_loader_free(ctx, payload);
}

static AbyssalReturnCode loader_font_placeholder(void* user, resource_loader_ctx* ctx, void** payload_out)
{
	(void)user;
	if(NULL == payload_out)
	{
		return NULL_POINTER_EXCEPTION;
	}
	return loader_font_build(ctx, NULL, 0, NULL, payload_out);
}

void resource_loader_font(resource_loader* out, const resource_loader_limits* limits)
{
	if(NULL == out)
	{
		return;
	}
	memset(out, 0, sizeof(*out));
	out->type = RES_FONT;
	out->name = "font";
	out->user = (void*)limits;
	out->user_size = (NULL != limits) ? sizeof(*limits) : 0u; /* copied by the manager at registration */
	out->decode = loader_font_decode;
	out->destroy_cpu = loader_font_destroy;
	out->destroy = loader_font_destroy;
	out->make_placeholder = loader_font_placeholder;
}
