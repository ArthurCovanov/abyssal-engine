/**
 * @file    binding_set_description.c
 * @brief   Pure rules of binding sets (see binding_set_description.h).
 *
 * @details STUB written by the lead to fix the build wiring: the
 *          implementation is delegated (DESIGN-0003 step S6).
 *
 * @par Français
 *          Règles pures des binding sets.
 *
 * @note    Abyssal Engine
 */

#include "rendering/description/binding_set_description.h"

abyssal_engine_status set_layout_key_build(const abyssal_engine_descriptor_set_layout_desc* layout, set_layout_key* out)
{ (void)layout; (void)out; return GRAPHICS_BINDING_SET_EXCEPTION; }
int set_layout_key_equal(const set_layout_key* a, const set_layout_key* b) { (void)a; (void)b; return 0; }
uint32_t set_layout_key_find(const set_layout_key* key, uint32_t binding) { (void)key; (void)binding; return BINDING_NOT_FOUND; }
uint32_t set_layout_key_descriptor_index(const set_layout_key* key, uint32_t binding, uint32_t array_element)
{ (void)key; (void)binding; (void)array_element; return BINDING_NOT_FOUND; }
uint32_t set_layout_key_dynamic_index(const set_layout_key* key, uint32_t binding, uint32_t array_element)
{ (void)key; (void)binding; (void)array_element; return BINDING_NOT_FOUND; }
abyssal_engine_status binding_entries_check(const set_layout_key* key, const abyssal_engine_binding_set_entry* entries, uint32_t count)
{ (void)key; (void)entries; (void)count; return GRAPHICS_BINDING_SET_EXCEPTION; }
abyssal_engine_status binding_buffer_range_check(abyssal_engine_descriptor_type type, uint64_t buffer_size, uint64_t offset,
                                                 uint64_t range, const binding_device_limits* limits)
{ (void)type; (void)buffer_size; (void)offset; (void)range; (void)limits; return GRAPHICS_BINDING_SET_EXCEPTION; }
abyssal_engine_status binding_dynamic_offset_check(uint64_t alignment, uint64_t buffer_size, uint64_t entry_offset, uint64_t range,
                                                   uint32_t dynamic_offset)
{ (void)alignment; (void)buffer_size; (void)entry_offset; (void)range; (void)dynamic_offset; return GRAPHICS_BINDING_SET_INCOMPATIBLE_EXCEPTION; }
int binding_layouts_compatible(const abyssal_engine_pipeline_layout_desc* a, const void* const* a_sets,
                               const abyssal_engine_pipeline_layout_desc* b, const void* const* b_sets, uint32_t set)
{ (void)a; (void)a_sets; (void)b; (void)b_sets; (void)set; return 0; }
