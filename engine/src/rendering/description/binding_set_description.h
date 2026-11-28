/**
 * @file    binding_set_description.h
 * @brief   INTERNAL: pure rules of binding sets (engine API v13, DESIGN-0003
 *          step S6): normalized set layout content (key, hash, equality) for
 *          the set layout cache, entries checked against a layout, buffer
 *          ranges and dynamic offsets against the device limits, pipeline
 *          layout compatibility for a set.
 *
 * @details No Vulkan, no allocation, no engine state; everything is integer
 *          comparisons on caller data. A set layout KEY is the content of one
 *          descriptor set layout with its bindings sorted by binding number:
 *          two layouts with the same key are the same layout for Vulkan (same
 *          bindings, types, counts and stages), whatever the order the
 *          application listed them in. The engine keeps one cached layout per
 *          distinct key (rendering/binding/set_layout_cache.h).
 *
 *          Descriptor order: the descriptors of a layout are numbered in
 *          binding number order, then array element order (index of
 *          set_layout_key_descriptor_index). Dynamic descriptors
 *          (UNIFORM_BUFFER_DYNAMIC) are numbered the same way among
 *          themselves: it is the order of the dynamic offsets of
 *          vkCmdBindDescriptorSets.
 *
 * @par Français
 *          Règles pures des binding sets : clé normalisée d'un layout de set
 *          (tri par numéro de binding, hachage, égalité), entrées contrôlées
 *          contre le layout, plages et décalages dynamiques contre les limites
 *          du GPU, compatibilité de pipeline layouts pour un set.
 *
 * @note    Abyssal Engine
 */

#ifndef _INC_BINDING_SET_DESCRIPTION_H_
#define _INC_BINDING_SET_DESCRIPTION_H_

#include <stdint.h>

#include "api/engine.h"

#ifdef __cplusplus
extern "C"
{
#endif

/** "Not found" index of the lookups below. */
#define BINDING_NOT_FOUND UINT32_MAX

/** Normalized content of one descriptor set layout. */
typedef struct set_layout_key
{
	abyssal_engine_descriptor_binding bindings[ABYSSAL_ENGINE_MAX_SET_BINDINGS]; /**< Sorted by binding number (ascending);
	                                                                                  entries >= binding_count are zero. */
	uint32_t binding_count;
	uint32_t descriptor_count;                              /**< Sum of the counts (0 for an empty layout). */
	uint32_t dynamic_count;                                 /**< Sum of the counts of UNIFORM_BUFFER_DYNAMIC bindings. */
	uint32_t type_counts[ABYSSAL_DESCRIPTOR_TYPE_COUNT];    /**< Descriptors per type. */
	uint64_t hash;                                          /**< FNV-1a 64-bit over binding_count then, per sorted binding,
	                                                             binding, type, count, stage_flags (each as 4 little-endian
	                                                             bytes): equal keys have equal hashes. */
} set_layout_key;

/**
 * @brief   Build the key of one set layout: check it with the rules of a
 *          pipeline layout set (pipeline_layout_desc_check on a layout holding
 *          only this set), then sort the bindings, fill the counters and the
 *          hash. Overflow of the counters (sums above UINT32_MAX) is refused.
 *
 * @par Français
 *          Construit la clé d'un layout de set (contrôle, tri, compteurs, hachage).
 *
 * @param[in]  layout  Set layout (binding_count 0 = empty set, valid).
 * @param[out] out     Key (fully written on success, zeroed on error).
 * @return  RETURN_SUCCESS, NULL_POINTER_EXCEPTION (layout or out NULL),
 *          GRAPHICS_SHADER_STAGE_UNSUPPORTED_EXCEPTION (a declared but
 *          unsupported stage bit) or GRAPHICS_BINDING_SET_EXCEPTION (any other
 *          broken rule).
 */
abyssal_engine_status set_layout_key_build(const abyssal_engine_descriptor_set_layout_desc* layout, set_layout_key* out);

/** 1 when a and b describe the same layout (hash, counts and every binding field equal), 0 otherwise. */
int set_layout_key_equal(const set_layout_key* a, const set_layout_key* b);

/** Index in key->bindings of binding number `binding`, BINDING_NOT_FOUND when absent. */
uint32_t set_layout_key_find(const set_layout_key* key, uint32_t binding);

/** Flattened index (binding order, then array element) of descriptor
 *  (binding, array_element), BINDING_NOT_FOUND when the binding is absent or
 *  array_element >= its count. */
uint32_t set_layout_key_descriptor_index(const set_layout_key* key, uint32_t binding, uint32_t array_element);

/** Index among the dynamic descriptors (dynamic offset order) of
 *  (binding, array_element), BINDING_NOT_FOUND when it is not a descriptor of
 *  an UNIFORM_BUFFER_DYNAMIC binding. */
uint32_t set_layout_key_dynamic_index(const set_layout_key* key, uint32_t binding, uint32_t array_element);

/**
 * @brief   Check the entries of a binding set against a layout key, without
 *          resolving any handle: entries not NULL when count > 0; count ==
 *          key->descriptor_count; every (binding, array_element) names a
 *          descriptor of the layout, at most once (O(count^2), no allocation);
 *          the layout has no STORAGE_IMAGE binding (not supported yet); the
 *          fields of each entry match the type of its binding:
 *            UNIFORM_BUFFER, STORAGE_BUFFER: buffer.id != 0, range > 0,
 *              texture.id == 0, sampler.id == 0;
 *            UNIFORM_BUFFER_DYNAMIC: range > 0, texture and sampler 0; buffer
 *              0 (the transient ring) requires offset 0;
 *            SAMPLED_IMAGE: texture != 0, buffer == 0, sampler == 0, offset == range == 0;
 *            SAMPLER: sampler != 0, buffer == 0, texture == 0, offset == range == 0;
 *            COMBINED_IMAGE_SAMPLER: texture != 0, sampler != 0, buffer == 0,
 *              offset == range == 0.
 *
 * @par Français
 *          Contrôle des entrées d'un binding set contre la clé de son layout.
 *
 * @return  RETURN_SUCCESS or GRAPHICS_BINDING_SET_EXCEPTION.
 */
abyssal_engine_status binding_entries_check(const set_layout_key* key, const abyssal_engine_binding_set_entry* entries,
                                            uint32_t count);

/** Buffer limits of the picked GPU (backend neutral). */
typedef struct binding_device_limits
{
	uint64_t min_uniform_offset_alignment;   /**< minUniformBufferOffsetAlignment (power of two). */
	uint64_t min_storage_offset_alignment;   /**< minStorageBufferOffsetAlignment (power of two). */
	uint64_t max_uniform_range;              /**< maxUniformBufferRange. */
	uint64_t max_storage_range;              /**< maxStorageBufferRange. */
} binding_device_limits;

/**
 * @brief   Range of a buffer descriptor: type UNIFORM_BUFFER or
 *          UNIFORM_BUFFER_DYNAMIC (uniform limits) or STORAGE_BUFFER (storage
 *          limits); offset a multiple of the matching alignment, 0 < range <=
 *          the matching max range, offset + range <= buffer_size
 *          (overflow-safe). Any other type is refused.
 *
 * @return  RETURN_SUCCESS or GRAPHICS_BINDING_SET_EXCEPTION.
 */
abyssal_engine_status binding_buffer_range_check(abyssal_engine_descriptor_type type, uint64_t buffer_size, uint64_t offset,
                                                 uint64_t range, const binding_device_limits* limits);

/**
 * @brief   One dynamic offset at bind time: dynamic_offset a multiple of
 *          alignment (minUniformBufferOffsetAlignment) and entry_offset +
 *          dynamic_offset + range <= buffer_size (overflow-safe).
 *
 * @return  RETURN_SUCCESS or GRAPHICS_BINDING_SET_INCOMPATIBLE_EXCEPTION.
 */
abyssal_engine_status binding_dynamic_offset_check(uint64_t alignment, uint64_t buffer_size, uint64_t entry_offset, uint64_t range,
                                                   uint32_t dynamic_offset);

/**
 * @brief   Vulkan "pipeline layout compatibility for set N": two layouts are
 *          compatible for set `set` when set < both set_layout_counts, their
 *          push constant ranges are identical (same count, same ranges in the
 *          same order) and the set layouts 0 .. set are the same objects
 *          (a_sets[i] == b_sets[i]: identities of cached layouts, equal
 *          pointers = equal content).
 *
 * @par Français
 *          Compatibilité de deux pipeline layouts pour le set N (règle Vulkan).
 *
 * @return  1 when compatible, 0 otherwise.
 */
int binding_layouts_compatible(const abyssal_engine_pipeline_layout_desc* a, const void* const* a_sets,
                               const abyssal_engine_pipeline_layout_desc* b, const void* const* b_sets, uint32_t set);

#ifdef __cplusplus
}
#endif

#endif /* _INC_BINDING_SET_DESCRIPTION_H_ */
