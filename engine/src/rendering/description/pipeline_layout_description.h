/**
 * @file    pipeline_layout_description.h
 * @brief   INTERNAL: validation of the application pipeline layout description.
 *
 * @details Pure, backend-neutral checks of abyssal_engine_pipeline_layout_desc
 *          (no Vulkan type, no allocation, no IO): the structural rules of
 *          api/engine.h, checked by abyssal_engine_create and
 *          abyssal_engine_create_graphics_pipeline before anything is copied, and the
 *          descriptor limits of a GPU (pipeline_layout_limits, filled from
 *          the device by rendering/vulkan/vulkan_pipeline_layout.c), checked
 *          when the device is created. Also decides whether the engine may
 *          push its own push-constant bytes (intermediate state until the
 *          application records its own commands).
 *
 * @par Français
 *          Contrôles purs (sans Vulkan, sans allocation) de la description du
 *          pipeline layout : règles structurelles à la création du moteur,
 *          limites de descripteurs du GPU à la création du device, et
 *          décision d'envoi des push constants du moteur.
 *
 * @note    Abyssal Engine
 */

#ifndef _INC_PIPELINE_LAYOUT_DESCRIPTION_H_
#define _INC_PIPELINE_LAYOUT_DESCRIPTION_H_

#include <stdint.h>

#include "api/engine.h"

#ifdef __cplusplus
extern "C"
{
#endif

/** Outcome of a pipeline layout check, first rule broken. / Première règle enfreinte. */
typedef enum
{
	PIPELINE_LAYOUT_CHECK_OK = 0,              /**< Valid layout (or empty layout). / Layout valide (ou vide). */
	PIPELINE_LAYOUT_CHECK_NULL_ARRAY,          /**< ranges, set layouts or bindings NULL with a count > 0. */
	PIPELINE_LAYOUT_CHECK_TOO_MANY_RANGES,     /**< push_constant_range_count > ABYSSAL_ENGINE_MAX_PUSH_CONSTANT_RANGES. */
	PIPELINE_LAYOUT_CHECK_BAD_STAGES,          /**< Stage mask 0 or with a bit >= ABYSSAL_SHADER_STAGE_COUNT. */
	PIPELINE_LAYOUT_CHECK_UNSUPPORTED_STAGE,   /**< Stage mask with a declared stage the engine cannot build yet. */
	PIPELINE_LAYOUT_CHECK_BAD_RANGE,           /**< Offset/size not a multiple of 4, size 0 or end > ABYSSAL_ENGINE_MAX_PUSH_CONSTANT_BYTES. */
	PIPELINE_LAYOUT_CHECK_SHARED_STAGE,        /**< Same stage in two push constant ranges. */
	PIPELINE_LAYOUT_CHECK_TOO_MANY_SETS,       /**< set_layout_count > ABYSSAL_ENGINE_MAX_DESCRIPTOR_SETS. */
	PIPELINE_LAYOUT_CHECK_TOO_MANY_BINDINGS,   /**< binding_count > ABYSSAL_ENGINE_MAX_SET_BINDINGS. */
	PIPELINE_LAYOUT_CHECK_BAD_BINDING,         /**< Binding number >= ABYSSAL_ENGINE_MAX_SET_BINDINGS. */
	PIPELINE_LAYOUT_CHECK_DUPLICATE_BINDING,   /**< Same binding number twice in a set. */
	PIPELINE_LAYOUT_CHECK_BAD_TYPE,            /**< Descriptor type >= ABYSSAL_DESCRIPTOR_TYPE_COUNT. */
	PIPELINE_LAYOUT_CHECK_BAD_COUNT,           /**< Descriptor count 0. */
	PIPELINE_LAYOUT_CHECK_DEVICE_LIMIT         /**< Descriptor counts above a GPU limit (pipeline_layout_check_limits). */
} pipeline_layout_check;

/**
 * Descriptor limits of a GPU, backend neutral (filled from
 * VkPhysicalDeviceLimits by the Vulkan side). Index = abyssal_engine_descriptor_type.
 * Push constant size and set count need no entry: the engine maxima are the
 * values every Vulkan device supports.
 *
 * Entries read by pipeline_layout_check_limits (Vulkan 1.1 groups, see its .c):
 * - per stage: [UNIFORM_BUFFER] (UB + UBD together), [UNIFORM_BUFFER_DYNAMIC] (UBD alone,
 *   mirror of the UB limit: adds nothing), [SAMPLER] (SAMPLER + COMBINED),
 *   [SAMPLED_IMAGE] (SAMPLED + COMBINED), [STORAGE_BUFFER], [STORAGE_IMAGE];
 * - per layout: the same, with [UNIFORM_BUFFER_DYNAMIC] a real Vulkan limit
 *   (maxDescriptorSetUniformBuffersDynamic).
 * Not read (informative mirror of the sampler limit, filled for consistency):
 * [COMBINED_IMAGE_SAMPLER] per stage and per layout. COMBINED is checked through the
 * SAMPLER entry and the SAMPLED_IMAGE entry, never through its own entry.
 *
 * Entries de limites de groupe (Vulkan 1.1) lues par la vérification : par étage
 * [UNIFORM_BUFFER] (UB + UBD ensemble), [UNIFORM_BUFFER_DYNAMIC] (UBD seul, miroir de la
 * limite UB : n'ajoute rien), [SAMPLER], [SAMPLED_IMAGE], [STORAGE_BUFFER], [STORAGE_IMAGE] ;
 * par layout les mêmes, [UNIFORM_BUFFER_DYNAMIC] étant une vraie limite Vulkan.
 * Non lues (miroir informatif, renseigné par cohérence) : [COMBINED_IMAGE_SAMPLER] par étage
 * et par layout. COMBINED est contrôlé via les entrées SAMPLER et SAMPLED_IMAGE.
 */
typedef struct pipeline_layout_limits
{
	uint32_t max_per_stage_descriptors[ABYSSAL_DESCRIPTOR_TYPE_COUNT]; /**< Descriptors of a type one stage may access (groups: see above). */
	uint32_t max_per_layout_descriptors[ABYSSAL_DESCRIPTOR_TYPE_COUNT]; /**< Descriptors of a type in the whole layout (groups: see above). */
	uint32_t max_per_stage_resources;  /**< Buffers + images one stage may access (samplers excluded, fragment colour attachment included). */
} pipeline_layout_limits;

/**
 * @brief   Check the structural rules of a layout (api/engine.h): array
 *          pointers, counts, stage masks, push constant ranges, set layouts
 *          and bindings.
 *
 * @par Français
 *          Contrôle les règles structurelles d'un layout (tableaux, nombres,
 *          masques d'étages, plages de push constants, bindings).
 *
 * @param[in] desc  Layout, not NULL (all zero = empty layout, valid).
 * @return  PIPELINE_LAYOUT_CHECK_OK or the first broken rule (push constant
 *          ranges first, then set layouts in order).
 */
pipeline_layout_check pipeline_layout_desc_check(const abyssal_engine_pipeline_layout_desc* desc);

/**
 * @brief   Check a structurally valid layout against the descriptor limits
 *          of a GPU (per stage and type, resources per stage, per layout and type).
 *
 * @par Français
 *          Contrôle un layout valide contre les limites de descripteurs d'un GPU.
 *
 * @param[in] desc    Layout accepted by pipeline_layout_desc_check.
 * @param[in] limits  GPU limits.
 * @return  PIPELINE_LAYOUT_CHECK_OK or PIPELINE_LAYOUT_CHECK_DEVICE_LIMIT.
 */
pipeline_layout_check pipeline_layout_check_limits(const abyssal_engine_pipeline_layout_desc* desc,
                                                   const pipeline_layout_limits* limits);

/**
 * @brief   Status reported for a check result: RETURN_SUCCESS,
 *          GRAPHICS_SHADER_STAGE_UNSUPPORTED_EXCEPTION,
 *          GRAPHICS_PIPELINE_LAYOUT_LIMIT_EXCEPTION or GRAPHICS_PIPELINE_LAYOUT_EXCEPTION.
 *
 * @par Français
 *          Code de retour public correspondant à un résultat de contrôle.
 */
abyssal_engine_status pipeline_layout_check_status(pipeline_layout_check check);

#ifdef __cplusplus
}
#endif

#endif /* _INC_PIPELINE_LAYOUT_DESCRIPTION_H_ */
