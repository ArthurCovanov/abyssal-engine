/**
 * @file    command_encoder.h
 * @brief   INTERNAL: command encoder of a pass (struct abyssal_engine_cmd).
 *
 * @details One encoder per engine, opened by pass_begin and closed by
 *          pass_end. Every command is validated with integer comparisons
 *          against the bound pipeline (handle resolved in O(1) in the
 *          pipeline store, copied description) then translated at once by
 *          the renderer (renderer_cmd_*): no command list, no allocation.
 *          The FIRST invalid command of a pass is kept (status + index among
 *          the frame's commands); the following commands of the pass have no
 *          effect. The counters of the frame (commands, first command error)
 *          live in a command_frame_counters owned by the frame orchestrator.
 *          Since API v11 the encoder also tracks the vertex / index buffers
 *          bound in the pass (buffer store handles resolved in O(1)) and
 *          checks every draw against the vertex input of the bound pipeline
 *          (bindings read by an attribute bound, ranges inside the buffers).
 *          Since API v13 it also tracks the binding sets bound per set number
 *          (with the pipeline layout they were bound with, Vulkan's
 *          disturbance rules applied), checks dynamic offsets, checks every
 *          draw against the non-empty sets of the bound pipeline layout
 *          (bound, compatible, every named resource still alive) and serves
 *          cmd_transient_alloc from the transient ring (command_ring, pure
 *          arithmetic: no allocation, a refusal is the command error).
 *          The encoder knows no engine internals: the engine pointer is only
 *          kept to route misuse (thread, closed encoder) to the frame.
 *
 * @par Français
 *          Encodeur de commandes d'une passe : validation légère (entiers)
 *          puis traduction immédiate par le renderer, sans liste ni
 *          allocation. La première erreur de la passe est conservée avec son
 *          index ; les commandes suivantes de la passe sont sans effet.
 *
 * @note    Abyssal Engine
 */

#ifndef _INC_COMMAND_ENCODER_H_
#define _INC_COMMAND_ENCODER_H_

#include <stdint.h>

#include "api/engine.h"
#include "rendering/binding/binding_set_store.h"
#include "rendering/binding/transient_ring.h"
#include "rendering/buffer/buffer_store.h"
#include "rendering/pipeline/pipeline_store.h"
#include "rendering/renderer.h"
#include "rendering/texture/sampler_store.h"
#include "rendering/texture/texture_store.h"

/** Command counters of one frame, shared by the passes of the frame. */
typedef struct command_frame_counters
{
	uint32_t commands;             /**< cmd_* calls of the frame (refused ones included). */
	abyssal_engine_status error;   /**< First command error of the frame. */
	uint32_t error_index;          /**< Index of that command among the frame's commands. */
} command_frame_counters;

/** A vertex buffer bound to one binding number of the pass. */
typedef struct command_vertex_binding
{
	const buffer_entry* entry;                 /**< CPU part (size, usage). */
	const renderer_buffer* backend;            /**< Backend part. */
	uint64_t offset;                           /**< Bind offset (< entry->size). */
} command_vertex_binding;

/** The transient uniform ring as the encoder sees it (owned and updated by core/engine_transient.c). */
typedef struct command_ring
{
	transient_ring* ring;                      /**< Arithmetic (segment of the frame already selected by frame_begin). */
	unsigned char* mapped;                     /**< CPU pointer of the start of the ring buffer (NULL = no buffer). */
	const renderer_buffer* buffer;             /**< Ring buffer (NULL = none). */
	uint64_t total_bytes;                      /**< Bytes of the whole ring buffer (every segment). */
} command_ring;

/** What the encoder resolves handles and checks against (pointers stay valid for the engine's life). */
typedef struct command_resources
{
	const pipeline_store* pipelines;
	const buffer_store* buffers;
	const texture_store* textures;
	const sampler_store* samplers;
	binding_set_store* binding_sets;           /**< Not const: the liveness cache of a set is refreshed on bind / draw. */
	const uint64_t* destroy_epoch;             /**< Moves at every buffer / texture / sampler destroy. */
	const renderer_device_caps* caps;          /**< Dynamic offset alignment (binding.min_uniform_offset_alignment). */
	command_ring* ring;                        /**< Transient ring. */
} command_resources;

/** A binding set bound to one set number of the pass. */
typedef struct command_bound_set
{
	binding_set_entry* entry;                  /**< NULL = nothing bound (or disturbed). */
	const pipeline_entry* pipeline;            /**< Pipeline whose layout it was bound with (stays readable until
	                                                retired: a destroy during the pass only defers it). */
} command_bound_set;

/** Targets of the open pass as the encoder checks them (API v14). */
typedef struct command_pass
{
	uint64_t signature;                        /**< pass_signature_* of the targets (rendering/description/pass_description.h). */
	const texture_entry* targets[ABYSSAL_ENGINE_MAX_COLOR_ATTACHMENTS + 1u]; /**< Render target textures of the pass. */
	uint32_t target_count;                     /**< Entries of targets (the swapchain image is not listed). */
} command_pass;

/** The encoder of one pass (public opaque type abyssal_engine_cmd). */
struct abyssal_engine_cmd
{
	abyssal_engine* engine;                    /**< Owner (routing of misuse, thread checks). */
	renderer* renderer;                        /**< Translation target. */
	const pipeline_store* pipelines;           /**< Handle resolution. */
	const buffer_store* buffers;               /**< Buffer handle resolution. */
	command_resources resources;               /**< Every store + caps + ring (API v13). */
	command_bound_set sets[ABYSSAL_ENGINE_MAX_DESCRIPTOR_SETS]; /**< Bound binding sets (by set number). */
	uint32_t sets_destroyed;                   /**< Bit s: the set bound to s was destroyed during the pass. */
	const pipeline_entry* pipeline_entry;      /**< CPU part of the bound pipeline (cached set layouts). */
	command_vertex_binding vertex[ABYSSAL_ENGINE_MAX_VERTEX_BINDINGS]; /**< Bound vertex buffers (by binding number). */
	uint32_t vertex_bound;                     /**< Bit b: binding b is bound. */
	uint32_t vertex_destroyed;                 /**< Bit b: the buffer bound to b was destroyed during the pass. */
	const buffer_entry* index_entry;           /**< Bound index buffer (NULL = none). */
	const renderer_buffer* index_backend;
	uint64_t index_offset;
	abyssal_engine_index_type index_type;
	uint8_t index_destroyed;                   /**< The bound index buffer was destroyed during the pass. */
	command_frame_counters* frame;             /**< Counters of the current frame. */
	const renderer_pipeline* pipeline;         /**< Bound pipeline (backend part), NULL = none. */
	const abyssal_engine_graphics_pipeline_desc* pipeline_desc; /**< Its copied description. */
	abyssal_engine_status error;               /**< First error of the pass (RETURN_SUCCESS = none). */
	uint8_t open;                              /**< Between pass_begin and pass_end. */
	uint8_t pipeline_destroyed;                /**< The bound pipeline was destroyed during the pass. */
	command_pass pass;                         /**< Targets of the open pass (signature, render target textures). */
};

/** Wire an encoder once (closed, nothing bound); resources is copied. */
void command_encoder_init(struct abyssal_engine_cmd* cmd, abyssal_engine* engine, renderer* r, const command_resources* resources);

/** Open it for a new pass of the frame whose counters are frame (nothing bound, no error) on the
 *  targets described by pass (copied): a pipeline binds only when its signature equals
 *  pass->signature, a binding set only when it names none of pass->targets. */
void command_encoder_open(struct abyssal_engine_cmd* cmd, command_frame_counters* frame, const command_pass* pass);

/** The pipeline whose backend part is `pipeline` was destroyed: when it is the
 *  bound one, it is unbound and the next push constants / draw of the pass
 *  fail with GRAPHICS_PIPELINE_HANDLE_EXCEPTION (commands already recorded stay
 *  valid: the Vulkan objects are retired later). No Vulkan call. */
void command_encoder_forget_pipeline(struct abyssal_engine_cmd* cmd, const renderer_pipeline* pipeline);

/** The buffer `entry` was destroyed: every binding of it in the pass is
 *  dropped and a later draw reading it fails with
 *  RESOURCE_INVALID_HANDLE_EXCEPTION (commands already recorded stay valid).
 *  No Vulkan call. */
void command_encoder_forget_buffer(struct abyssal_engine_cmd* cmd, const buffer_entry* entry);

/** The binding set `entry` was destroyed: it is unbound from every set
 *  number of the pass and a later draw needing that set fails with
 *  RESOURCE_INVALID_HANDLE_EXCEPTION. No Vulkan call. */
void command_encoder_forget_binding_set(struct abyssal_engine_cmd* cmd, const binding_set_entry* entry);

/** Close it; returns the first error of the pass. */
abyssal_engine_status command_encoder_close(struct abyssal_engine_cmd* cmd);

/** Record status as the error of the command being counted (first one only;
 *  the command is counted by the caller through command_encoder_count). */
void command_encoder_fail(struct abyssal_engine_cmd* cmd, abyssal_engine_status status);

/** Count one command of the frame; returns 1 when it may run (pass open, no
 *  earlier error in the pass), 0 when it must have no effect. */
int command_encoder_count(struct abyssal_engine_cmd* cmd);

/* Commands on an OPEN encoder (the caller checked open + thread and counted the command) */
void command_encoder_bind_pipeline(struct abyssal_engine_cmd* cmd, abyssal_engine_graphics_pipeline pipeline);
void command_encoder_push_constants(struct abyssal_engine_cmd* cmd, uint32_t stage_flags, uint32_t offset, uint32_t size, const void* data);
void command_encoder_set_viewport(struct abyssal_engine_cmd* cmd, float x, float y, float width, float height);
void command_encoder_set_scissor(struct abyssal_engine_cmd* cmd, int32_t x, int32_t y, uint32_t width, uint32_t height);
void command_encoder_draw(struct abyssal_engine_cmd* cmd, uint32_t vertex_count, uint32_t instance_count,
                          uint32_t first_vertex, uint32_t first_instance);
void command_encoder_bind_vertex_buffers(struct abyssal_engine_cmd* cmd, uint32_t first_binding, uint32_t count,
                                         const abyssal_engine_buffer* buffers, const uint64_t* offsets);
void command_encoder_bind_index_buffer(struct abyssal_engine_cmd* cmd, abyssal_engine_buffer buffer, uint64_t offset,
                                       abyssal_engine_index_type type);
void command_encoder_draw_indexed(struct abyssal_engine_cmd* cmd, uint32_t index_count, uint32_t instance_count,
                                  uint32_t first_index, int32_t vertex_offset, uint32_t first_instance);
void command_encoder_bind_binding_set(struct abyssal_engine_cmd* cmd, uint32_t set_index, abyssal_engine_binding_set set,
                                      uint32_t dynamic_offset_count, const uint32_t* dynamic_offsets);
/** *data / *dynamic_offset written (NULL / 0 on refusal); copy not NULL = also copy size bytes there. */
void command_encoder_transient_alloc(struct abyssal_engine_cmd* cmd, uint32_t size, void** data, uint32_t* dynamic_offset,
                                     const void* copy);

/**
 * @brief   Pure check of the vertex buffers bound for a draw against a
 *          vertex input: every binding that an attribute reads is bound
 *          (RESOURCE_INVALID_HANDLE_EXCEPTION when its buffer was destroyed in
 *          the pass, GRAPHICS_VERTEX_BINDING_EXCEPTION when never bound) and
 *          holds the elements read: offset + (elements - 1) x stride + end of
 *          its last attribute <= buffer size, elements = vertex_elements for a
 *          per-vertex binding, instance_elements for a per-instance one (0 =
 *          nothing read). Overflow-safe.
 *
 * @return  RETURN_SUCCESS or the status of the first failing binding (vertex input order).
 */
abyssal_engine_status command_vertex_ranges_check(const abyssal_engine_vertex_input_desc* input,
                                                  const command_vertex_binding* bindings, uint32_t bound_mask,
                                                  uint32_t destroyed_mask, uint64_t vertex_elements, uint64_t instance_elements);

/**
 * @brief   Pure push constant check (Vulkan rules VUID-vkCmdPushConstants-*):
 *          stage_flags not 0 with supported stage bits only, offset and size
 *          multiples of 4, size > 0, end <= ABYSSAL_ENGINE_MAX_PUSH_CONSTANT_BYTES,
 *          every byte covered for every stage of stage_flags by a range with
 *          that stage, every range overlapping the bytes fully named by
 *          stage_flags.
 *
 * @return  1 when valid for layout, 0 otherwise.
 */
int command_push_constants_valid(const abyssal_engine_pipeline_layout_desc* layout, uint32_t stage_flags,
                                 uint32_t offset, uint32_t size);

#endif /* _INC_COMMAND_ENCODER_H_ */
