/**
 * @file    graphics_pipeline_description.h
 * @brief   INTERNAL: validation and copy of a complete graphics pipeline
 *          description (shaders + layout + vertex input + attachments + states).
 *
 * @details Pure and backend-neutral (no Vulkan type, no allocation, no IO):
 *          chains the validators of the parts in the documented order and
 *          copies a validated description into an engine_arena (every array,
 *          SPIR-V word and string), measuring with the same code
 *          (base NULL) so sizes cannot diverge. Used for the pipeline of the
 *          config (abyssal_engine_create) and for the pipelines created at
 *          run time (abyssal_engine_create_graphics_pipeline).
 *
 * @par Français
 *          Validation et copie pures d'une description complète de pipeline
 *          graphique, dans l'ordre documenté ; la même fonction mesure et copie.
 *
 * @note    Abyssal Engine
 */

#ifndef _INC_GRAPHICS_PIPELINE_DESCRIPTION_H_
#define _INC_GRAPHICS_PIPELINE_DESCRIPTION_H_

#include <stddef.h>
#include <stdint.h>

#include "api/engine.h"
#include "memory/arena.h"

#ifdef __cplusplus
extern "C"
{
#endif

/**
 * @brief   Colour attachments of a pipeline (0 in the description = one
 *          swapchain attachment, or none when a depth_format is set).
 *
 * @par Français
 *          Nombre d'attachments couleur du pipeline (0 dans la description = un,
 *          ou aucun avec un format de profondeur).
 */
uint32_t graphics_pipeline_color_attachment_count(const abyssal_engine_pipeline_attachments_desc* attachments);

/** Format of colour attachment index (< graphics_pipeline_color_attachment_count) of VALID attachments. */
abyssal_engine_format graphics_pipeline_color_format(const abyssal_engine_pipeline_attachments_desc* attachments, uint32_t index);

/**
 * @brief   Check the attachment rules (API v14): depth_format NONE or a depth
 *          format; color_formats not NULL with a count, count <=
 *          ABYSSAL_ENGINE_MAX_COLOR_ATTACHMENTS, known colour formats (no depth
 *          format, SWAPCHAIN allowed).
 *
 * @par Français
 *          Contrôle des règles des attachments.
 *
 * @return  RETURN_SUCCESS or GRAPHICS_PIPELINE_ATTACHMENT_EXCEPTION.
 */
abyssal_engine_status graphics_pipeline_attachments_validate(const abyssal_engine_pipeline_attachments_desc* attachments);

/**
 * @brief   Check every structural rule of a pipeline description, in order:
 *          shader set (shader_count 0 accepted: the caller decides whether a
 *          pipeline without shaders is allowed), layout, vertex input,
 *          attachments, states (blend array against the colour attachment count).
 *
 * @par Français
 *          Contrôle toutes les règles structurelles, dans l'ordre documenté.
 *
 * @param[in] desc  Description, not NULL.
 * @return  RETURN_SUCCESS or the status of the first broken rule. GPU limits
 *          are checked when the pipeline is built.
 */
abyssal_engine_status graphics_pipeline_desc_validate(const abyssal_engine_graphics_pipeline_desc* desc);

/**
 * @brief   Copy a validated description into arena: description arrays,
 *          SPIR-V words, entry point names, set layouts and their bindings,
 *          vertex bindings and attributes, blend states, colour formats.
 *
 * @details With a measuring arena (base NULL) only the size advances and the
 *          returned pointers are NULL. Empty arrays are copied as NULL.
 *
 * @par Français
 *          Copie une description validée dans l'arène (ou mesure sa taille).
 *
 * @return  The description whose pointers all point into arena.
 */
abyssal_engine_graphics_pipeline_desc graphics_pipeline_desc_copy(engine_arena* arena, const abyssal_engine_graphics_pipeline_desc* desc);

/**
 * @brief   Bytes graphics_pipeline_desc_copy needs for desc, from an arena
 *          base aligned on alignof(max_align_t).
 *
 * @par Français
 *          Octets nécessaires à la copie de desc.
 *
 * @return  The size (0 when the measure overflows size_t).
 */
size_t graphics_pipeline_desc_copy_size(const abyssal_engine_graphics_pipeline_desc* desc);

#ifdef __cplusplus
}
#endif

#endif /* _INC_GRAPHICS_PIPELINE_DESCRIPTION_H_ */
