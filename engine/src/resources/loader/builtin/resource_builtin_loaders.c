/**
 * @file    resource_builtin_loaders.c
 * @brief   INTERNAL: registration of every built-in loader (needs libpng, vorbisfile, FreeType).
 *
 * @details Fills each loader vtable with its constructor and registers it
 *          through resource_manager_register_loader (which copies the vtable,
 *          copies the limits values into the loader slot because the
 *          constructors set user_size, and builds the placeholder). No state
 *          is kept here; the caller's limits struct may be short-lived.
 *
 * @par Français
 *          Enregistre chaque loader intégré via
 *          resource_manager_register_loader, qui copie les limites dans le
 *          slot du loader : la struct de l'appelant peut être temporaire.
 *
 * @note    Abyssal Engine
 */

#include "resources/loader/builtin/resource_builtin_loaders.h"

_Static_assert(sizeof(resource_loader_limits) <= RES_LOADER_USER_COPY_MAX, "limits fit the loader slot copy");

/** Fill out with the loader at index (0..5); 0 when index is past the end. */
static int builtin_loader_at(uint32_t index, resource_loader_limits* limits, resource_loader* out)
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
		resource_loader_font(out, limits);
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
	/* Mutable copy so loader constructors can store limits as void* user without
	 * dropping const; register_loader memcpy's user_size bytes before return.
	 * / copie mutable : user void* sans jeter le const ; memcpy à l'enregistrement */
	resource_loader_limits limits_mut;
	resource_loader_limits* limits_user = NULL;
	if(NULL == manager)
	{
		return NULL_POINTER_EXCEPTION;
	}
	if(NULL != limits)
	{
		limits_mut = *limits;
		limits_user = &limits_mut;
	}
	while(builtin_loader_at(index, limits_user, &loader))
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
