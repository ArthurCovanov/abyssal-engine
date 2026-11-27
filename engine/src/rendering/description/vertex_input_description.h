/**
 * @file    vertex_input_description.h
 * @brief   INTERNAL: validation of the application vertex input description.
 *
 * @details Pure, backend-neutral checks of abyssal_engine_vertex_input_desc
 *          (no Vulkan type, no allocation, no IO): the structural rules of
 *          api/engine.h, checked by abyssal_engine_create and
 *          abyssal_engine_create_graphics_pipeline before anything is copied, and the
 *          vertex input limits of a GPU (vertex_input_limits, filled from the
 *          device by rendering/vulkan/vulkan_vertex_input.c), checked when
 *          the device is created. Also gives the byte size of each engine
 *          vertex format.
 *
 * @par Français
 *          Contrôles purs (sans Vulkan, sans allocation) de la description des
 *          entrées vertex : règles structurelles à la création du moteur,
 *          limites du GPU à la création du device, taille des formats.
 *
 * @note    Abyssal Engine
 */

#ifndef _INC_VERTEX_INPUT_DESCRIPTION_H_
#define _INC_VERTEX_INPUT_DESCRIPTION_H_

#include <stdint.h>

#include "api/engine.h"

#ifdef __cplusplus
extern "C"
{
#endif

/** Outcome of a vertex input check, first rule broken. / Première règle enfreinte. */
typedef enum
{
	VERTEX_INPUT_CHECK_OK = 0,                  /**< Valid vertex input (or empty). / Entrées valides (ou vides). */
	VERTEX_INPUT_CHECK_NULL_ARRAY,              /**< bindings or attributes NULL with a count > 0. */
	VERTEX_INPUT_CHECK_TOO_MANY_BINDINGS,       /**< binding_count > ABYSSAL_ENGINE_MAX_VERTEX_BINDINGS. */
	VERTEX_INPUT_CHECK_BAD_BINDING,             /**< Binding number >= ABYSSAL_ENGINE_MAX_VERTEX_BINDINGS. */
	VERTEX_INPUT_CHECK_DUPLICATE_BINDING,       /**< Same binding number twice. */
	VERTEX_INPUT_CHECK_BAD_INPUT_RATE,          /**< input_rate >= ABYSSAL_VERTEX_INPUT_RATE_COUNT. */
	VERTEX_INPUT_CHECK_TOO_MANY_ATTRIBUTES,     /**< attribute_count > ABYSSAL_ENGINE_MAX_VERTEX_ATTRIBUTES. */
	VERTEX_INPUT_CHECK_BAD_LOCATION,            /**< Location >= ABYSSAL_ENGINE_MAX_VERTEX_ATTRIBUTES. */
	VERTEX_INPUT_CHECK_DUPLICATE_LOCATION,      /**< Same location twice. */
	VERTEX_INPUT_CHECK_BAD_FORMAT,              /**< format >= ABYSSAL_VERTEX_FORMAT_COUNT. */
	VERTEX_INPUT_CHECK_UNDEFINED_BINDING,       /**< Attribute reading a binding the vertex input does not declare. */
	VERTEX_INPUT_CHECK_OUTSIDE_STRIDE,          /**< Attribute offset + format size > stride of its binding. */
	VERTEX_INPUT_CHECK_DEVICE_LIMIT             /**< Above a GPU limit (vertex_input_check_limits). */
} vertex_input_check;

/**
 * Vertex input limits of a GPU, backend neutral (filled from
 * VkPhysicalDeviceLimits by the Vulkan side).
 */
typedef struct vertex_input_limits
{
	uint32_t max_bindings;           /**< Binding numbers are < this. */
	uint32_t max_attributes;         /**< Attribute locations are < this. */
	uint32_t max_binding_stride;     /**< Largest stride of a binding. */
	uint32_t max_attribute_offset;   /**< Largest offset of an attribute. */
} vertex_input_limits;

/**
 * @brief   Byte size of one element of a vertex format.
 *
 * @par Français
 *          Taille en octets d'un élément d'un format vertex.
 *
 * @param[in] format  Any value.
 * @return  Size in bytes; 0 when format is not an abyssal_engine_vertex_format.
 */
uint32_t vertex_format_size(abyssal_engine_vertex_format format);

/**
 * @brief   Check the structural rules of a vertex input (api/engine.h):
 *          array pointers, counts, bindings, then attributes.
 *
 * @par Français
 *          Contrôle les règles structurelles des entrées vertex (tableaux,
 *          nombres, bindings puis attributs).
 *
 * @param[in] desc  Vertex input, not NULL (all zero = empty, valid).
 * @return  VERTEX_INPUT_CHECK_OK or the first broken rule (bindings in order,
 *          then attributes in order).
 */
vertex_input_check vertex_input_desc_check(const abyssal_engine_vertex_input_desc* desc);

/**
 * @brief   Check a structurally valid vertex input against the limits of a
 *          GPU (binding numbers, locations, strides, offsets).
 *
 * @par Français
 *          Contrôle des entrées vertex valides contre les limites d'un GPU.
 *
 * @param[in] desc    Vertex input accepted by vertex_input_desc_check.
 * @param[in] limits  GPU limits.
 * @return  VERTEX_INPUT_CHECK_OK or VERTEX_INPUT_CHECK_DEVICE_LIMIT.
 */
vertex_input_check vertex_input_check_limits(const abyssal_engine_vertex_input_desc* desc,
                                             const vertex_input_limits* limits);

/**
 * @brief   Status reported for a check result: RETURN_SUCCESS,
 *          GRAPHICS_VERTEX_INPUT_LIMIT_EXCEPTION or GRAPHICS_VERTEX_INPUT_EXCEPTION.
 *
 * @par Français
 *          Code de retour public correspondant à un résultat de contrôle.
 */
abyssal_engine_status vertex_input_check_status(vertex_input_check check);

#ifdef __cplusplus
}
#endif

#endif /* _INC_VERTEX_INPUT_DESCRIPTION_H_ */
