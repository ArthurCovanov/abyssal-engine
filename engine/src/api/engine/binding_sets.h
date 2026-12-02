#ifndef ABYSSAL_ENGINE_API_BINDING_SETS_H
#define ABYSSAL_ENGINE_API_BINDING_SETS_H

#include "buffers.h"
#include "textures.h"

#if defined(__cplusplus) && !defined(_INC_ABYSSAL_ENGINE_H_)
extern "C"
{
#endif
/**
 * One descriptor of a binding set: array element array_element of binding
 * `binding` of the set layout. Which resource fields are read depends on the
 * descriptor type of the binding (the others must be { 0 } / 0):
 *   - UNIFORM_BUFFER, STORAGE_BUFFER: buffer (with ABYSSAL_BUFFER_USAGE_UNIFORM /
 *     _STORAGE, update rate STATIC), offset (multiple of the GPU
 *     min*BufferOffsetAlignment), range (> 0, offset + range <= buffer size,
 *     <= the GPU max*BufferRange);
 *   - UNIFORM_BUFFER_DYNAMIC: buffer as above (STATIC or DYNAMIC update rate:
 *     the engine adds the offset of the frame copy of a DYNAMIC buffer), or
 *     buffer { 0 } = THE TRANSIENT UNIFORM RING (offset must be 0); range =
 *     bytes the shader reads from each dynamic offset;
 *   - SAMPLED_IMAGE: texture (ABYSSAL_TEXTURE_USAGE_SAMPLED);
 *   - SAMPLER: sampler;
 *   - COMBINED_IMAGE_SAMPLER: texture and sampler.
 * STORAGE_IMAGE bindings are declared but not supported yet (no storage
 * texture): a layout with one cannot get a binding set
 * (GRAPHICS_BINDING_SET_EXCEPTION).
 */
typedef struct abyssal_engine_binding_set_entry
{
	uint32_t binding;                /**< Binding number of the layout. */
	uint32_t array_element;          /**< < the count of that binding. */
	abyssal_engine_buffer buffer;    /**< Buffer types ({ 0 } + UNIFORM_BUFFER_DYNAMIC = the transient ring). */
	uint64_t offset;                 /**< Buffer types: byte offset of the bound range. */
	uint64_t range;                  /**< Buffer types: bytes of the bound range. */
	abyssal_engine_texture texture;  /**< SAMPLED_IMAGE, COMBINED_IMAGE_SAMPLER. */
	abyssal_engine_sampler sampler;  /**< SAMPLER, COMBINED_IMAGE_SAMPLER. */
} abyssal_engine_binding_set_entry;

/**
 * Description of a binding set: the resources one descriptor set of a
 * pipeline layout gives to the shaders (= a Vulkan descriptor set, neutral
 * name). Its LAYOUT is either given explicitly (layout not NULL: pipeline
 * must be { 0 }) or taken from set set_index of the layout of a pipeline
 * (layout NULL: a live pipeline, set_index < its set_layout_count). The engine
 * keeps ONE set layout per distinct content (bindings compared after sorting
 * by binding number): equal layouts declared by several pipelines and binding
 * sets share it, so a binding set is compatible with every pipeline whose set
 * set_index has the same content (and, as Vulkan requires, the same push
 * constant ranges and lower sets when bound together).
 * Valid description (GRAPHICS_BINDING_SET_EXCEPTION otherwise): the layout is
 * valid (rules of abyssal_engine_pipeline_layout_desc for one set) and has no
 * STORAGE_IMAGE binding; entries not NULL when entry_count > 0; exactly one
 * entry per descriptor (binding, array_element) of the layout, in any order;
 * each entry valid for its type (abyssal_engine_binding_set_entry); updatable
 * 0 or 1. Handles that are not live give RESOURCE_INVALID_HANDLE_EXCEPTION;
 * a resource whose creation on the device failed gives
 * GRAPHICS_RESOURCE_UNREADY_EXCEPTION.
 */
typedef struct abyssal_engine_binding_set_desc
{
	const abyssal_engine_descriptor_set_layout_desc* layout; /**< Explicit layout, or NULL (layout of the pipeline set). */
	abyssal_engine_graphics_pipeline pipeline;  /**< With layout NULL: pipeline whose set set_index gives the layout. */
	uint32_t set_index;                         /**< With layout NULL: set number in that pipeline layout. */
	const abyssal_engine_binding_set_entry* entries; /**< One per descriptor of the layout. */
	uint32_t entry_count;
	uint32_t updatable;                         /**< 0 = immutable; 1 = abyssal_engine_update_binding_set allowed. */
	const char* debug_name;                     /**< Optional, copied: named in the leak report at destroy. */
} abyssal_engine_binding_set_desc;

/**
 * [engine thread, outside an acquired frame] Create a binding set: validate,
 * resolve its layout in the engine set layout cache (shared by content,
 * reference counted), take a slot, copy the entries (HOST) and, when the
 * device exists, allocate its descriptor set from the engine descriptor pools
 * (EXTENSIBLE: a new pool is created when none has room, there is no fixed
 * capacity; pools are reclaimed when empty, the engine keeps one empty pool)
 * and write the descriptors. Before the device exists the descriptor set is
 * written with the device. The set keeps NO reference on its resources:
 * destroying a buffer, texture or sampler it names makes the binding set
 * unusable (binding it fails with RESOURCE_INVALID_HANDLE_EXCEPTION) until it
 * is updated (updatable sets) or destroyed. Errors: NULL_POINTER_EXCEPTION,
 * ENGINE_STATE_EXCEPTION, ENGINE_THREAD_EXCEPTION,
 * GRAPHICS_BINDING_SET_EXCEPTION,
 * GRAPHICS_SHADER_STAGE_UNSUPPORTED_EXCEPTION (a stage of the layout the engine
 * cannot build yet), GRAPHICS_PIPELINE_HANDLE_EXCEPTION (layout
 * taken from an invalid pipeline), RESOURCE_INVALID_HANDLE_EXCEPTION,
 * GRAPHICS_RESOURCE_UNREADY_EXCEPTION, GRAPHICS_BUFFER_UNREADY_EXCEPTION,
 * MEMORY_BUDGET_EXCEEDED_EXCEPTION, MEMORY_ALLOCATION_EXCEPTION,
 * GPU_OUT_OF_MEMORY_EXCEPTION (descriptor pool or set allocation). On error
 * *out is { 0 } and nothing is kept.
 */
abyssal_engine_status abyssal_engine_create_binding_set(abyssal_engine* engine, const abyssal_engine_binding_set_desc* desc,
                                                        abyssal_engine_binding_set* out);

/**
 * [engine thread, outside an acquired frame] Replace EVERY entry of an
 * updatable binding set (same rules as the creation, entries for the same
 * layout). Frames in flight keep reading the previous descriptors: the engine
 * writes a new descriptor set (creation path) and retires the old one by
 * frame serial. Errors: those of abyssal_engine_create_binding_set, plus
 * RESOURCE_INVALID_HANDLE_EXCEPTION (set) and GRAPHICS_BINDING_SET_EXCEPTION
 * for an immutable set. On error the set keeps its previous entries.
 */
abyssal_engine_status abyssal_engine_update_binding_set(abyssal_engine* engine, abyssal_engine_binding_set set,
                                                        const abyssal_engine_binding_set_entry* entries, uint32_t entry_count);

/** [engine thread, any state] Destroy a binding set: deferred (its descriptor
 *  set is freed once the GPU finished with it), handle invalid at once, the
 *  set layout reference released. Errors and leak report as textures. */
abyssal_engine_status abyssal_engine_destroy_binding_set(abyssal_engine* engine, abyssal_engine_binding_set set);

/** [engine thread] Usability of a binding set: RETURN_SUCCESS when it can be
 *  bound, RESOURCE_INVALID_HANDLE_EXCEPTION (invalid handle, or a resource it
 *  names was destroyed), the status of its failed creation on the device
 *  otherwise, NULL_POINTER_EXCEPTION, ENGINE_THREAD_EXCEPTION. No allocation. */
abyssal_engine_status abyssal_engine_binding_set_status(const abyssal_engine* engine, abyssal_engine_binding_set set);

#if defined(__cplusplus) && !defined(_INC_ABYSSAL_ENGINE_H_)
}
#endif

#endif /* ABYSSAL_ENGINE_API_BINDING_SETS_H */
