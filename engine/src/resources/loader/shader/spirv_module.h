/**
 * @file    spirv_module.h
 * @brief   INTERNAL: SPIR-V module header check shared by the shader loader.
 *
 * @details Same rule as the engine's shader config check (size >= 20 bytes,
 *          multiple of 4, magic word 0x07230203), mirrored here instead of
 *          included so that resources/ does not depend on core/engine_core.h,
 *          plus the byte-swapped magic (a SPIR-V module may be stored in
 *          either byte order; the loader swaps it back to host order).
 *          No external library: portable to every platform.
 *
 * @par Français
 *          Contrôle d'en-tête d'un module SPIR-V, même règle que la
 *          configuration de shaders du moteur (taille >= 20, multiple de 4,
 *          mot magique), recopiée ici pour éviter une dépendance vers
 *          core/engine_core.h, plus le magique inversé. Aucune bibliothèque.
 *
 * @note    Abyssal Engine
 */

#ifndef _INC_SPIRV_MODULE_H_
#define _INC_SPIRV_MODULE_H_

#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C"
{
#endif

/** SPIR-V magic word in host order (= ABYSSAL_SPIRV_MAGIC). / Mot magique SPIR-V. */
#define RES_SPIRV_MAGIC 0x07230203u
/** Magic word of a module stored in the other byte order. / Mot magique d'un module inversé. */
#define RES_SPIRV_MAGIC_SWAPPED 0x03022307u
/** Smallest module: 5-word header (= ABYSSAL_SPIRV_MIN_SIZE). / Plus petit module : en-tête de 5 mots. */
#define RES_SPIRV_MIN_SIZE 20u

/** Result of spirv_module_check. / Résultat de spirv_module_check. */
typedef enum
{
	SPIRV_MODULE_INVALID = 0, /**< Not a SPIR-V module. / Pas un module SPIR-V. */
	SPIRV_MODULE_NATIVE,      /**< Valid, host byte order. / Valide, ordre de l'hôte. */
	SPIRV_MODULE_SWAPPED      /**< Valid, other byte order. / Valide, ordre inversé. */
} spirv_module_order;

/**
 * @brief   Check the SPIR-V header of size bytes (bytes may be unaligned).
 *
 * @par Français
 *          Contrôle l'en-tête SPIR-V de size octets (bytes peut être non aligné).
 *
 * @return  SPIRV_MODULE_INVALID when bytes is NULL, size < RES_SPIRV_MIN_SIZE,
 *          size % 4 != 0 or the first word is neither magic; otherwise the
 *          byte order of the module.
 */
spirv_module_order spirv_module_check(const void* bytes, size_t size);

/**
 * @brief   Copy size bytes (a checked module) into words, swapping each word
 *          when order is SPIRV_MODULE_SWAPPED. size must be a multiple of 4.
 *
 * @par Français
 *          Copie size octets d'un module contrôlé dans words, en inversant
 *          chaque mot si order vaut SPIRV_MODULE_SWAPPED.
 */
void spirv_module_copy(uint32_t* words, const void* bytes, size_t size, spirv_module_order order);

#ifdef __cplusplus
}
#endif

#endif /* _INC_SPIRV_MODULE_H_ */
