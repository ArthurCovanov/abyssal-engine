/**
 * @file    resources_loader.h
 * @brief   Type-dispatch helpers to load textures, shaders and related assets.
 *
 * @details Declares per-format loaders and an inline load_resource_by_type
 *          switch over ResourceType. Implementations of the individual loaders
 *          are expected elsewhere (stub / not fully implemented yet).
 *
 * @par Français
 *          Aides de dispatch par type pour textures, shaders et assets liés.
 *          Déclare les chargeurs et un switch inline load_resource_by_type.
 *          Les implémentations individuelles sont ailleurs (stub partiel).
 *
 * @note    Abyssal Engine
 *
 * @warning Include-guard #endif comment historically said
 *          _INC_RESOURCES_MANAGER_H_; normalised to this file's guard name.
 */

#ifndef _INC_RESOURCES_LOADER_H_
#define _INC_RESOURCES_LOADER_H_

#include "abyssal_engine/return_codes.h"
#include "abyssal_engine/resources_manager.h"

#ifdef __cplusplus
extern "C"
{
#endif

/**
 * @brief   Load a texture asset from path (implementation elsewhere).
 *
 * @par Français
 *          Charge une texture depuis path (implémentation ailleurs).
 */
void* load_texture(const char* path);

/**
 * @brief   Load a shader asset from path (implementation elsewhere).
 *
 * @par Français
 *          Charge un shader depuis path (implémentation ailleurs).
 */
void* load_shader(const char* path);

/**
 * @brief   Load a text asset from path (implementation elsewhere).
 *
 * @par Français
 *          Charge un texte depuis path (implémentation ailleurs).
 */
void* load_text(const char* path);

/**
 * @brief   Load an image asset from path (implementation elsewhere).
 *
 * @par Français
 *          Charge une image depuis path (implémentation ailleurs).
 */
void* load_image(const char* path);

/**
 * @brief   Dispatch load by ResourceType (inline in header).
 *
 * @par Français
 *          Dispatch de chargement selon ResourceType (inline dans l'en-tête).
 *
 * @param[in] type  Resource kind.
 * @param[in] path  Filesystem path.
 * @return  Loader result pointer, or NULL for unsupported types.
 */
void* load_resource_by_type(ResourceType type, const char* path) {
	switch (type) {
		case RESOURCE_TEXTURE: return load_texture(path);
		case RESOURCE_SHADER:  return load_shader(path);
		//case RESOURCE_TEXT:    return load_text(path);
		//case RESOURCE_IMAGE:   return load_image(path);
		// ...
		default: return NULL;
	}
}

#ifdef __cplusplus
}
#endif

#endif /* _INC_RESOURCES_LOADER_H_ */
