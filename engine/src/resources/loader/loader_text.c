/**
 * @file    loader_text.c
 * @brief   INTERNAL: built-in RES_TEXT loader (bytes -> NUL-terminated resource_text).
 *
 * @details decode copies the file into one allocation (header + bytes +
 *          NUL) made through the manager allocator; no finalize step. The
 *          placeholder is the text "<missing text>".
 *
 * @par Français
 *          Loader RES_TEXT intégré : copie le fichier dans une allocation
 *          (en-tête + octets + NUL) ; pas d'étape finalize. Placeholder :
 *          "<missing text>".
 *
 * @note    Abyssal Engine
 */

#include "resources/loader/resource_loader.h"

#include <string.h>

/** Placeholder text of the RES_TEXT type. / Texte placeholder du type RES_TEXT. */
static const char LOADER_TEXT_PLACEHOLDER[] = "<missing text>";

static AbyssalReturnCode loader_text_build(resource_loader_ctx* ctx, const void* bytes, size_t size, void** out)
{
	resource_text* text;
	size_t total;
	if(size > ((size_t)-1) - sizeof(resource_text) - 1u)
	{
		return MEMORY_ALLOCATION_EXCEPTION;
	}
	total = sizeof(resource_text) + size + 1u;
	text = (resource_text*)resource_loader_alloc(ctx, total);
	if(NULL == text)
	{
		return MEMORY_ALLOCATION_EXCEPTION;
	}
	text->length = size;
	if(size > 0u)
	{
		memcpy(text->text, bytes, size);
	}
	text->text[size] = '\0';
	resource_loader_set_memory(ctx, total, 0);
	*out = text;
	return RETURN_SUCCESS;
}

static AbyssalReturnCode loader_text_decode(void* user, resource_loader_ctx* ctx, const void* bytes, size_t size,
	void** cpu_out)
{
	(void)user;
	if(NULL == cpu_out || (NULL == bytes && size > 0u))
	{
		return NULL_POINTER_EXCEPTION;
	}
	return loader_text_build(ctx, bytes, size, cpu_out);
}

static void loader_text_destroy(void* user, resource_loader_ctx* ctx, void* payload)
{
	(void)user;
	resource_loader_free(ctx, payload);
}

static AbyssalReturnCode loader_text_placeholder(void* user, resource_loader_ctx* ctx, void** payload_out)
{
	(void)user;
	if(NULL == payload_out)
	{
		return NULL_POINTER_EXCEPTION;
	}
	return loader_text_build(ctx, LOADER_TEXT_PLACEHOLDER, sizeof(LOADER_TEXT_PLACEHOLDER) - 1u, payload_out);
}

void resource_loader_text(resource_loader* out)
{
	if(NULL == out)
	{
		return;
	}
	memset(out, 0, sizeof(*out));
	out->type = RES_TEXT;
	out->name = "text";
	out->decode = loader_text_decode;
	out->destroy_cpu = loader_text_destroy;
	out->destroy = loader_text_destroy;
	out->make_placeholder = loader_text_placeholder;
}
