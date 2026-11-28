/**
 * @file    pipeline_state_description.h
 * @brief   INTERNAL: validation of the application pipeline states.
 *
 * @details Pure, backend-neutral checks of abyssal_engine_pipeline_state_desc
 *          (no Vulkan type, no allocation, no IO): the rules of api/engine.h,
 *          checked by abyssal_engine_create and
 *          abyssal_engine_create_graphics_pipeline before anything is copied. No GPU limit is involved: every
 *          accepted state is core Vulkan without device feature.
 *
 * @par Français
 *          Contrôles purs (sans Vulkan, sans allocation) des états du pipeline
 *          décrits par l'application, à la création du moteur.
 *
 * @note    Abyssal Engine
 */

#ifndef _INC_PIPELINE_STATE_DESCRIPTION_H_
#define _INC_PIPELINE_STATE_DESCRIPTION_H_

#include <stdint.h>

#include "api/engine.h"

#ifdef __cplusplus
extern "C"
{
#endif

/** Outcome of a pipeline state check, first rule broken. / Première règle enfreinte. */
typedef enum
{
	PIPELINE_STATE_CHECK_OK = 0,                     /**< Valid states. / États valides. */
	PIPELINE_STATE_CHECK_BAD_TOPOLOGY,               /**< topology >= ABYSSAL_PRIMITIVE_TOPOLOGY_COUNT. */
	PIPELINE_STATE_CHECK_BAD_POLYGON_MODE,           /**< polygon_mode >= ABYSSAL_POLYGON_MODE_COUNT. */
	PIPELINE_STATE_CHECK_UNSUPPORTED_POLYGON_MODE,   /**< LINE or POINT (fillModeNonSolid not enabled). */
	PIPELINE_STATE_CHECK_BAD_CULL_MODE,              /**< cull_mode >= ABYSSAL_CULL_MODE_COUNT. */
	PIPELINE_STATE_CHECK_BAD_FRONT_FACE,             /**< front_face >= ABYSSAL_FRONT_FACE_COUNT. */
	PIPELINE_STATE_CHECK_BAD_RASTERIZER_DISCARD,     /**< rasterizer_discard not 0 or 1. */
	PIPELINE_STATE_CHECK_UNSUPPORTED_RASTERIZER_DISCARD, /**< rasterizer_discard = 1: needs a pipeline without fragment stage. */
	PIPELINE_STATE_CHECK_BAD_DEPTH_FLAG,             /**< depth test_enable or write_enable not 0 or 1. */
	PIPELINE_STATE_CHECK_DEPTH_WRITE_WITHOUT_TEST,   /**< write_enable = 1 with test_enable = 0. */
	PIPELINE_STATE_CHECK_BAD_COMPARE_OP,             /**< compare_op >= ABYSSAL_COMPARE_OP_COUNT. */
	PIPELINE_STATE_CHECK_DEPTH_TEST_WITHOUT_ATTACHMENT, /**< test_enable = 1 in a pipeline without depth attachment (API v14). */
	PIPELINE_STATE_CHECK_NULL_ARRAY,                 /**< color_blend_attachments NULL with a count > 0. */
	PIPELINE_STATE_CHECK_BAD_BLEND_COUNT,            /**< Count neither 0 nor the colour attachment count of the pipeline. */
	PIPELINE_STATE_CHECK_BAD_BLEND_ENABLE,           /**< blend_enable not 0 or 1. */
	PIPELINE_STATE_CHECK_BAD_BLEND_FACTOR,           /**< A factor >= ABYSSAL_BLEND_FACTOR_COUNT. */
	PIPELINE_STATE_CHECK_BAD_BLEND_OP,               /**< An operation >= ABYSSAL_BLEND_OP_COUNT. */
	PIPELINE_STATE_CHECK_BAD_WRITE_MASK,             /**< color_write_mask bits above ABYSSAL_COLOR_WRITE_ALL. */
	PIPELINE_STATE_CHECK_BAD_SAMPLE_COUNT,           /**< sample_count not 0, 1, 2, 4, 8, 16, 32 or 64. */
	PIPELINE_STATE_CHECK_UNSUPPORTED_SAMPLE_COUNT    /**< sample_count above 1: 1-sample attachment only. */
} pipeline_state_check;

/**
 * @brief   Check the pipeline state rules of api/engine.h in their documented
 *          order: topology, rasterization, depth, colour blend, multisample.
 *
 * @par Français
 *          Contrôle les règles des états du pipeline dans l'ordre documenté.
 *
 * @param[in] desc                    States, not NULL (all zero = defaults, valid).
 * @param[in] color_attachment_count  Colour attachments of the pipeline (an
 *                                    explicit blend array has one state per attachment).
 * @param[in] has_depth_attachment    1 when the pipeline has a depth attachment
 *                                    (a depth test needs one).
 * @return  PIPELINE_STATE_CHECK_OK or the first broken rule (blend states in
 *          array order).
 */
pipeline_state_check pipeline_state_desc_check(const abyssal_engine_pipeline_state_desc* desc, uint32_t color_attachment_count,
                                               int has_depth_attachment);

/**
 * @brief   Status reported for a check result: RETURN_SUCCESS,
 *          GRAPHICS_PIPELINE_STATE_UNSUPPORTED_EXCEPTION (the UNSUPPORTED_*
 *          results) or GRAPHICS_PIPELINE_STATE_EXCEPTION.
 *
 * @par Français
 *          Code de retour public correspondant à un résultat de contrôle.
 */
abyssal_engine_status pipeline_state_check_status(pipeline_state_check check);

#ifdef __cplusplus
}
#endif

#endif /* _INC_PIPELINE_STATE_DESCRIPTION_H_ */
