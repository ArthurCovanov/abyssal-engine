/**
 * @file    resource_builtin_loaders.h
 * @brief   INTERNAL: single entry point registering every built-in loader.
 *
 * @details resource_register_builtin_loaders registers, in this order,
 *          text, data, font (FreeType), image (libpng), audio (vorbisfile)
 *          and shader (SPIR-V), each with its placeholder. It lives outside
 *          the manager core so the core (registry, manager, placeholders,
 *          text / data / shader loaders) stays free of libpng, vorbis and
 *          FreeType: a platform that does not link them (Android today)
 *          registers the loaders it wants one by one with
 *          resource_manager_register_loader and leaves this file out.
 *
 * @par Français
 *          Point d'entrée unique qui enregistre tous les loaders intégrés
 *          (texte, données, police, image, audio, shader) avec leurs
 *          placeholders. Séparé du cœur pour que celui-ci reste sans libpng /
 *          vorbis / FreeType : une plateforme sans ces bibliothèques enregistre
 *          ses loaders un par un et n'inclut pas ce fichier.
 *
 * @note    Abyssal Engine
 */

#ifndef _INC_RESOURCE_BUILTIN_LOADERS_H_
#define _INC_RESOURCE_BUILTIN_LOADERS_H_

#include "resources/manager/resource_manager.h"

#ifdef __cplusplus
extern "C"
{
#endif

/**
 * @brief   Register the six built-in loaders (text, data, font, image, audio,
 *          shader) and build their placeholders. Stops at the first error
 *          (loaders registered before stay registered; shutdown frees them).
 *
 * @par Français
 *          Enregistre les six loaders intégrés et construit leurs
 *          placeholders. S'arrête à la première erreur.
 *
 * @param[in] manager  Manager (required).
 * @param[in] limits   Decoder limits, NULL = defaults. The values are
 *                     copied into the manager's loader slots at
 *                     registration (resource_loader.user_size), so the
 *                     struct may be a short-lived local; changing it later
 *                     has no effect.
 * @return  RETURN_SUCCESS, NULL_POINTER_EXCEPTION, or the error of
 *          resource_manager_register_loader (duplicate type ->
 *          INVALID_PARAMETER_EXCEPTION, placeholder allocation failure...).
 */
AbyssalReturnCode resource_register_builtin_loaders(resource_manager* manager, const resource_loader_limits* limits);

#ifdef __cplusplus
}
#endif

#endif /* _INC_RESOURCE_BUILTIN_LOADERS_H_ */
