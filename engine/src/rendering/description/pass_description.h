/**
 * @file    pass_description.h
 * @brief   Pure checks of pass descriptions and pass / pipeline target
 *          signatures (API v14: render targets and application passes).
 *
 * @details No allocation, no Vulkan, no engine state. The engine resolves the
 *          texture handles of a pass into pass_target_info (its texture
 *          store) and calls these checks; the encoder compares the signature
 *          of the bound pipeline with the one of the open pass (two integers,
 *          DESIGN-0003 3.7). Rules and their order: api/engine.h,
 *          abyssal_engine_pass_desc.
 *
 * @par Français
 *          Contrôles purs des descriptions de passes et signatures de cibles
 *          passe / pipeline (comparaison de deux entiers dans l'encodeur).
 *
 * @note    Abyssal Engine
 */

#ifndef _INC_PASS_DESCRIPTION_H_
#define _INC_PASS_DESCRIPTION_H_

#include <stdint.h>

#include "api/engine.h"

#ifdef __cplusplus
extern "C"
{
#endif

/** Targets of one pass: the colours, then the depth target. */
#define PASS_MAX_TARGETS (ABYSSAL_ENGINE_MAX_COLOR_ATTACHMENTS + 1u)

/** One target of a pass as the engine resolved it (pure input of pass_targets_check). */
typedef struct pass_target_info
{
	uint64_t id;                          /**< Texture handle id (0 = the swapchain image). */
	abyssal_engine_format format;         /**< Texture format; ABYSSAL_FORMAT_SWAPCHAIN for the swapchain image. */
	uint32_t usage;                       /**< ABYSSAL_TEXTURE_USAGE_* of the texture (unused for the swapchain image). */
	uint32_t width, height;               /**< Current size (the swapchain extent for the swapchain image). */
	abyssal_engine_status unready_status; /**< Status when the texture has no image (ready == 0). */
	uint8_t swapchain;                    /**< 1 = the swapchain image of the frame. */
	uint8_t found;                        /**< 1 = the handle resolved to a live texture (always 1 for the swapchain). */
	uint8_t ready;                        /**< 1 = the texture has its image (always 1 for the swapchain). */
} pass_target_info;

/**
 * @brief   Structural rules of a pass description, in this order:
 *          color_count <= ABYSSAL_ENGINE_MAX_COLOR_ATTACHMENTS, colors not NULL
 *          when color_count > 0, at least one target; every load / store
 *          operation below its COUNT; a cleared depth has a finite clear_depth
 *          in [0, 1]; at most one swapchain colour target, stored with
 *          ABYSSAL_STORE_KEEP; a depth target names a texture (id != 0).
 *
 * @par Français
 *          Règles structurelles d'une description de passe, dans l'ordre.
 *
 * @return  RETURN_SUCCESS, NULL_POINTER_EXCEPTION (pass NULL) or GRAPHICS_PASS_EXCEPTION.
 */
abyssal_engine_status pass_desc_check(const abyssal_engine_pass_desc* pass);

/**
 * @brief   1 when pass is the default pass shape: NULL, or one swapchain
 *          colour target cleared and stored, no depth (the engine routes it to
 *          the swapchain pass of the renderer). pass must be NULL or valid.
 */
int pass_desc_is_default(const abyssal_engine_pass_desc* pass);

/** Targets of a VALID pass description: color_count + (depth ? 1 : 0). */
uint32_t pass_target_count(const abyssal_engine_pass_desc* pass);

/**
 * @brief   Rules on the resolved targets of a VALID pass description:
 *          targets[0 .. color_count) = colours, targets[color_count] = the
 *          depth (when pass->depth). For each target in that order: found
 *          (RESOURCE_INVALID_HANDLE_EXCEPTION), ready (its unready_status),
 *          a texture has RENDER_TARGET usage, a colour format for colours and
 *          a depth format for the depth, and is not named twice
 *          (GRAPHICS_PASS_EXCEPTION). Then every target of the same size and
 *          color_count <= max_color_attachments (GRAPHICS_PASS_EXCEPTION).
 *
 * @par Français
 *          Règles sur les cibles résolues d'une passe valide.
 *
 * @param pass                 Pass description whose resolved targets are checked.
 * @param targets              Resolved targets (colour entries, then depth).
 * @param max_color_attachments  Maximum colour targets allowed.
 * @param[out] width, height  Size of the targets on success (may be NULL).
 * @return  RETURN_SUCCESS or the status of the first broken rule.
 */
abyssal_engine_status pass_targets_check(const abyssal_engine_pass_desc* pass, const pass_target_info* targets,
                                         uint32_t max_color_attachments, uint32_t* width, uint32_t* height);

/**
 * @brief   Signature of a set of targets: colour formats in order, depth
 *          format (ABYSSAL_FORMAT_NONE = none), sample count. Two signatures
 *          are equal exactly when a pipeline of one can draw in a pass of the
 *          other. Packed in 64 bits: count 4 bits, depth 5, samples 7, then 5
 *          bits per colour format. color_count is clamped to
 *          ABYSSAL_ENGINE_MAX_COLOR_ATTACHMENTS.
 */
uint64_t pass_signature_make(const abyssal_engine_format* color_formats, uint32_t color_count, abyssal_engine_format depth_format,
                             uint32_t sample_count);

/** Signature of VALID pipeline attachments (all zero = one swapchain colour, no depth). */
uint64_t pass_signature_of_pipeline(const abyssal_engine_pipeline_attachments_desc* attachments);

/** Signature of the resolved targets of a VALID pass (see pass_targets_check for the layout). */
uint64_t pass_signature_of_targets(const abyssal_engine_pass_desc* pass, const pass_target_info* targets);

/** Signature of the default pass (one swapchain colour, no depth, one sample). */
uint64_t pass_signature_default(void);

#ifdef __cplusplus
}
#endif

#endif /* _INC_PASS_DESCRIPTION_H_ */
