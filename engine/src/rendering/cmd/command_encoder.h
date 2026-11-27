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
#include "rendering/pipeline/pipeline_store.h"
#include "rendering/renderer.h"

/** Command counters of one frame, shared by the passes of the frame. */
typedef struct command_frame_counters
{
	uint32_t commands;             /**< cmd_* calls of the frame (refused ones included). */
	abyssal_engine_status error;   /**< First command error of the frame. */
	uint32_t error_index;          /**< Index of that command among the frame's commands. */
} command_frame_counters;

/** The encoder of one pass (public opaque type abyssal_engine_cmd). */
struct abyssal_engine_cmd
{
	abyssal_engine* engine;                    /**< Owner (routing of misuse, thread checks). */
	renderer* renderer;                        /**< Translation target. */
	const pipeline_store* pipelines;           /**< Handle resolution. */
	command_frame_counters* frame;             /**< Counters of the current frame. */
	const renderer_pipeline* pipeline;         /**< Bound pipeline (backend part), NULL = none. */
	const abyssal_engine_graphics_pipeline_desc* pipeline_desc; /**< Its copied description. */
	abyssal_engine_status error;               /**< First error of the pass (RETURN_SUCCESS = none). */
	uint8_t open;                              /**< Between pass_begin and pass_end. */
	uint8_t pipeline_destroyed;                /**< The bound pipeline was destroyed during the pass. */
};

/** Wire an encoder once (closed, nothing bound). */
void command_encoder_init(struct abyssal_engine_cmd* cmd, abyssal_engine* engine, renderer* r, const pipeline_store* pipelines);

/** Open it for a new pass of the frame whose counters are frame (nothing bound, no error). */
void command_encoder_open(struct abyssal_engine_cmd* cmd, command_frame_counters* frame);

/** The pipeline whose backend part is `pipeline` was destroyed: when it is the
 *  bound one, it is unbound and the next push constants / draw of the pass
 *  fail with GRAPHICS_PIPELINE_HANDLE_EXCEPTION (commands already recorded stay
 *  valid: the Vulkan objects are retired later). No Vulkan call. */
void command_encoder_forget_pipeline(struct abyssal_engine_cmd* cmd, const renderer_pipeline* pipeline);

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
