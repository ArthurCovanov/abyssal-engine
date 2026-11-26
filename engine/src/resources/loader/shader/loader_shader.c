/**
 * @file    loader_shader.c
 * @brief   INTERNAL: built-in RES_SHADER loader (SPIR-V bytes -> resource_shader).
 *
 * @details decode checks the header with spirv_module_check and copies the
 *          module into one allocation (header + uint32_t words, so the words
 *          are aligned), in host byte order. No finalize: the GPU shader
 *          module is created later by the renderer (GPU phase). No external
 *          library.
 *
 *          Placeholder: the module below, compiled from this GLSL with
 *          glslangValidator 16.6.0 (MSYS2 ucrt64), command
 *          `glslangValidator -V --vn x placeholder.frag -o placeholder.h`,
 *          checked with `spirv-val` (88 words, 352 bytes):
 *
 *              #version 450
 *              layout(location = 0) out vec4 out_color;
 *              void main()
 *              {
 *                  out_color = vec4(1.0, 0.0, 1.0, 1.0);
 *              }
 *
 *          (fragment shader writing opaque magenta, the colour of the image
 *          placeholder).
 *
 * @par Français
 *          Loader RES_SHADER intégré : contrôle l'en-tête SPIR-V puis copie
 *          le module dans une allocation alignée, dans l'ordre d'octets de
 *          l'hôte. Pas de finalize (module GPU : phase GPU). Placeholder :
 *          module fragment ci-dessus (magenta opaque), généré par
 *          glslangValidator et vérifié par spirv-val.
 *
 * @note    Abyssal Engine
 */

#include "resources/loader/resource_loader.h"
#include "resources/loader/shader/spirv_module.h"

#include <string.h>

/** Placeholder module (generated, see the file header). / Module placeholder (généré). */
static const uint32_t LOADER_SHADER_PLACEHOLDER[] =
{
	0x07230203,0x00010000,0x0008000b,0x0000000d,0x00000000,0x00020011,0x00000001,0x0006000b,
	0x00000001,0x4c534c47,0x6474732e,0x3035342e,0x00000000,0x0003000e,0x00000000,0x00000001,
	0x0006000f,0x00000004,0x00000004,0x6e69616d,0x00000000,0x00000009,0x00030010,0x00000004,
	0x00000007,0x00030003,0x00000002,0x000001c2,0x00040005,0x00000004,0x6e69616d,0x00000000,
	0x00050005,0x00000009,0x5f74756f,0x6f6c6f63,0x00000072,0x00040047,0x00000009,0x0000001e,
	0x00000000,0x00020013,0x00000002,0x00030021,0x00000003,0x00000002,0x00030016,0x00000006,
	0x00000020,0x00040017,0x00000007,0x00000006,0x00000004,0x00040020,0x00000008,0x00000003,
	0x00000007,0x0004003b,0x00000008,0x00000009,0x00000003,0x0004002b,0x00000006,0x0000000a,
	0x3f800000,0x0004002b,0x00000006,0x0000000b,0x00000000,0x0007002c,0x00000007,0x0000000c,
	0x0000000a,0x0000000b,0x0000000a,0x0000000a,0x00050036,0x00000002,0x00000004,0x00000000,
	0x00000003,0x000200f8,0x00000005,0x0003003e,0x00000009,0x0000000c,0x000100fd,0x00010038
};

static AbyssalReturnCode loader_shader_build(resource_loader_ctx* ctx, const void* bytes, size_t size,
	int placeholder, void** out)
{
	resource_shader* shader;
	size_t total;
	spirv_module_order order = spirv_module_check(bytes, size);
	if(SPIRV_MODULE_INVALID == order)
	{
		return RESOURCE_DECODE_EXCEPTION;
	}
	if(size > ((size_t)-1) - sizeof(resource_shader))
	{
		return MEMORY_ALLOCATION_EXCEPTION;
	}
	total = sizeof(resource_shader) + size;
	shader = (resource_shader*)resource_loader_alloc(ctx, total);
	if(NULL == shader)
	{
		return MEMORY_ALLOCATION_EXCEPTION;
	}
	shader->size_bytes = size;
	shader->word_count = size / sizeof(uint32_t);
	shader->is_placeholder = placeholder;
	spirv_module_copy(shader->words, bytes, size, order);
	resource_loader_set_memory(ctx, total, 0);
	*out = shader;
	return RETURN_SUCCESS;
}

static AbyssalReturnCode loader_shader_decode(void* user, resource_loader_ctx* ctx, const void* bytes, size_t size,
	void** cpu_out)
{
	(void)user;
	if(NULL == cpu_out || (NULL == bytes && size > 0u))
	{
		return NULL_POINTER_EXCEPTION;
	}
	return loader_shader_build(ctx, bytes, size, 0, cpu_out);
}

static void loader_shader_destroy(void* user, resource_loader_ctx* ctx, void* payload)
{
	(void)user;
	resource_loader_free(ctx, payload);
}

static AbyssalReturnCode loader_shader_placeholder(void* user, resource_loader_ctx* ctx, void** payload_out)
{
	(void)user;
	if(NULL == payload_out)
	{
		return NULL_POINTER_EXCEPTION;
	}
	return loader_shader_build(ctx, LOADER_SHADER_PLACEHOLDER, sizeof(LOADER_SHADER_PLACEHOLDER), 1, payload_out);
}

void resource_loader_shader(resource_loader* out)
{
	if(NULL == out)
	{
		return;
	}
	memset(out, 0, sizeof(*out));
	out->type = RES_SHADER;
	out->name = "shader";
	out->decode = loader_shader_decode;
	out->destroy_cpu = loader_shader_destroy;
	out->destroy = loader_shader_destroy;
	out->make_placeholder = loader_shader_placeholder;
}
