/**
 * @file    shader_description.h
 * @brief   INTERNAL: validation of the application shader descriptions.
 *
 * @details Pure, backend-neutral checks of abyssal_engine_shader_desc arrays
 *          (no Vulkan type, no allocation, no IO), used by abyssal_engine_create
 *          and abyssal_engine_create_graphics_pipeline before anything is copied. The rules
 *          are those documented in api/engine.h (shader set of the graphics
 *          pipeline). The Vulkan translation lives in rendering/vulkan/.
 *
 * @par Français
 *          Contrôles purs (sans Vulkan, sans allocation) des descriptions de
 *          shaders fournies par l'application, appelés avant toute copie.
 *
 * @note    Abyssal Engine
 */

#ifndef _INC_SHADER_DESCRIPTION_H_
#define _INC_SHADER_DESCRIPTION_H_

#include <stdint.h>

#include "api/engine.h"

#ifdef __cplusplus
extern "C"
{
#endif

/** Outcome of shader_set_check, first rule broken. / Première règle enfreinte. */
typedef enum
{
	SHADER_CHECK_OK = 0,            /**< Valid set (or empty set). / Jeu valide (ou vide). */
	SHADER_CHECK_NULL_ARRAY,        /**< shaders NULL with count > 0. */
	SHADER_CHECK_TOO_MANY,          /**< count > ABYSSAL_ENGINE_MAX_SHADERS. */
	SHADER_CHECK_BAD_STAGE,         /**< stage >= ABYSSAL_SHADER_STAGE_COUNT. */
	SHADER_CHECK_UNSUPPORTED_STAGE, /**< Declared stage the engine cannot build yet. */
	SHADER_CHECK_DUPLICATE_STAGE,   /**< Same stage twice. */
	SHADER_CHECK_BAD_CODE,          /**< SPIR-V code NULL, too small, size % 4, wrong magic. */
	SHADER_CHECK_BAD_ENTRY_POINT,   /**< Entry point NULL, empty or too long. */
	SHADER_CHECK_ENTRY_POINT_NOT_FOUND, /**< No OpEntryPoint of that name for the stage (or malformed module). */
	SHADER_CHECK_MISSING_STAGE      /**< Graphics set without VERTEX or FRAGMENT. */
} shader_check;

/**
 * @brief   1 for the stages the engine can build today (VERTEX and FRAGMENT,
 *          the graphics pipeline); 0 for the other declared stages. Also
 *          applies to the stage masks of the pipeline layout.
 *
 * @par Français
 *          1 pour les étages que le moteur sait construire (VERTEX, FRAGMENT).
 *
 * @param[in] stage  Stage < ABYSSAL_SHADER_STAGE_COUNT.
 */
int shader_stage_supported(abyssal_engine_shader_stage stage);

/**
 * @brief   Check one description (stage, SPIR-V header, entry point).
 *
 * @par Français
 *          Contrôle une description (étage, en-tête SPIR-V, point d'entrée).
 *
 * @param[in] desc  Description, not NULL.
 * @return  SHADER_CHECK_OK or the first broken rule (stage, then code, then
 *          entry point name, then its OpEntryPoint in the module for the
 *          execution model of the stage).
 */
shader_check shader_desc_check(const abyssal_engine_shader_desc* desc);

/**
 * @brief   Check a shader set: count 0 = no shaders (valid here; whether a
 *          host may run without shaders is decided by the caller); otherwise
 *          every description valid, each stage once, VERTEX and FRAGMENT present.
 *
 * @par Français
 *          Contrôle un jeu de shaders : 0 = aucun shader (valide ici) ; sinon
 *          descriptions valides, chaque étage une fois, VERTEX et FRAGMENT présents.
 *
 * @param[in] shaders  count descriptions (may be NULL when count is 0).
 * @param[in] count    Number of descriptions.
 * @return  SHADER_CHECK_OK or the first broken rule.
 */
shader_check shader_set_check(const abyssal_engine_shader_desc* shaders, uint32_t count);

/**
 * @brief   Status reported for a check result: RETURN_SUCCESS,
 *          GRAPHICS_SHADER_STAGE_UNSUPPORTED_EXCEPTION or GRAPHICS_SHADER_EXCEPTION.
 *
 * @par Français
 *          Code de retour public correspondant à un résultat de contrôle.
 */
abyssal_engine_status shader_check_status(shader_check check);

#ifdef __cplusplus
}
#endif

#endif /* _INC_SHADER_DESCRIPTION_H_ */
