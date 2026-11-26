/**
 * @file    resource_builtin_loaders.c
 * @brief   INTERNAL: registration of every built-in loader (needs libpng, vorbisfile, FreeType).
 *
 * @details Fills each loader vtable with its constructor and registers it
 *          through resource_manager_register_loader (which copies the vtable
 *          and builds the placeholder). The only state is the caller-owned
 *          limits pointer stored as the image / audio loader user pointer.
 *
 * @par Français
 *          Enregistre chaque loader intégré via
 *          resource_manager_register_loader. Seul état : le pointeur de
 *          limites de l'appelant, gardé comme pointeur utilisateur.
 *
 * @note    Abyssal Engine
 */

#include "resources/loader/builtin/resource_builtin_loaders.h"

/** Fill out with the loader at index (0..5); 0 when index is past the end. */
static int builtin_loader_at(uint32_t index, const resource_loader_limits* limits, resource_loader* out)
{
	switch(index)
	{
	case 0u:
		resource_loader_text(out);
		return 1;
	case 1u:
		resource_loader_data(out);
		return 1;
	case 2u:
		resource_loader_font(out);
		return 1;
	case 3u:
		resource_loader_image(out, limits);
		return 1;
	case 4u:
		resource_loader_audio(out, limits);
		return 1;
	case 5u:
		resource_loader_shader(out);
		return 1;
	default:
		return 0;
	}
}

AbyssalReturnCode resource_register_builtin_loaders(resource_manager* manager, const resource_loader_limits* limits)
{
	resource_loader loader;
	uint32_t index = 0;
	if(NULL == manager)
	{
		return NULL_POINTER_EXCEPTION;
	}
	while(builtin_loader_at(index, limits, &loader))
	{
		AbyssalReturnCode code = resource_manager_register_loader(manager, &loader);
		if(RETURN_SUCCESS != code)
		{
			return code;
		}
		index++;
	}
	return RETURN_SUCCESS;
}
