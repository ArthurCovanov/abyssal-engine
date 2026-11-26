/**
 * @file    loader_data.c
 * @brief   INTERNAL: built-in RES_DATA loader (raw blob copy -> resource_data).
 *
 * @details decode copies the file into one allocation (header + bytes) made
 *          through the manager allocator; no finalize step. The placeholder
 *          is a zero-length blob.
 *
 * @par Français
 *          Loader RES_DATA intégré : copie brute du fichier dans une
 *          allocation (en-tête + octets) ; pas d'étape finalize.
 *          Placeholder : blob de taille nulle.
 *
 * @note    Abyssal Engine
 */

#include "resources/loader/resource_loader.h"

#include <string.h>

static AbyssalReturnCode loader_data_build(resource_loader_ctx* ctx, const void* bytes, size_t size, void** out)
{
	resource_data* data;
	size_t total;
	if(size > ((size_t)-1) - sizeof(resource_data))
	{
		return MEMORY_ALLOCATION_EXCEPTION;
	}
	total = sizeof(resource_data) + size;
	data = (resource_data*)resource_loader_alloc(ctx, total);
	if(NULL == data)
	{
		return MEMORY_ALLOCATION_EXCEPTION;
	}
	data->size = size;
	if(size > 0u)
	{
		memcpy(data->bytes, bytes, size);
	}
	resource_loader_set_memory(ctx, total, 0);
	*out = data;
	return RETURN_SUCCESS;
}

static AbyssalReturnCode loader_data_decode(void* user, resource_loader_ctx* ctx, const void* bytes, size_t size,
	void** cpu_out)
{
	(void)user;
	if(NULL == cpu_out || (NULL == bytes && size > 0u))
	{
		return NULL_POINTER_EXCEPTION;
	}
	return loader_data_build(ctx, bytes, size, cpu_out);
}

static void loader_data_destroy(void* user, resource_loader_ctx* ctx, void* payload)
{
	(void)user;
	resource_loader_free(ctx, payload);
}

static AbyssalReturnCode loader_data_placeholder(void* user, resource_loader_ctx* ctx, void** payload_out)
{
	(void)user;
	if(NULL == payload_out)
	{
		return NULL_POINTER_EXCEPTION;
	}
	return loader_data_build(ctx, NULL, 0, payload_out);
}

void resource_loader_data(resource_loader* out)
{
	if(NULL == out)
	{
		return;
	}
	memset(out, 0, sizeof(*out));
	out->type = RES_DATA;
	out->name = "data";
	out->decode = loader_data_decode;
	out->destroy_cpu = loader_data_destroy;
	out->destroy = loader_data_destroy;
	out->make_placeholder = loader_data_placeholder;
}
