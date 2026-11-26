/**
 * @file    loader_font.c
 * @brief   INTERNAL: built-in RES_FONT loader (TTF/OTF bytes -> resource_font).
 *
 * @details Phase 2 keeps the raw font file as the payload, like the DATA
 *          loader: FreeType's FT_New_Memory_Face needs the bytes to stay
 *          alive for the whole life of the face, so the resource owns them.
 *          No FreeType call here (portable core, no link dependency). The
 *          placeholder is a zero-length blob flagged is_placeholder = 1: no
 *          font file is embedded in the engine. Phase 3: FreeType face from
 *          memory, size-specific glyph cache / atlas, GPU atlas texture
 *          through the GPU backend.
 *
 * @par Français
 *          Loader RES_FONT intégré : garde le fichier de police brut comme
 *          charge utile (FT_New_Memory_Face exige que les octets survivent à
 *          la face). Aucun appel FreeType en phase 2. Placeholder : blob
 *          vide marqué is_placeholder (aucune police embarquée).
 *
 * @note    Abyssal Engine
 */

#include "resources/loader/resource_loader.h"

#include <string.h>

static AbyssalReturnCode loader_font_build(resource_loader_ctx* ctx, const void* bytes, size_t size, int placeholder,
	void** out)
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
	font->size = size;
	font->is_placeholder = placeholder;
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
	(void)user;
	if(NULL == cpu_out || (NULL == bytes && size > 0u))
	{
		return NULL_POINTER_EXCEPTION;
	}
	if(0u == size)
	{
		return EMPTY_DATAS_EXCEPTION;
	}
	return loader_font_build(ctx, bytes, size, 0, cpu_out);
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
	return loader_font_build(ctx, NULL, 0, 1, payload_out);
}

void resource_loader_font(resource_loader* out)
{
	if(NULL == out)
	{
		return;
	}
	memset(out, 0, sizeof(*out));
	out->type = RES_FONT;
	out->name = "font";
	out->decode = loader_font_decode;
	out->destroy_cpu = loader_font_destroy;
	out->destroy = loader_font_destroy;
	out->make_placeholder = loader_font_placeholder;
}
