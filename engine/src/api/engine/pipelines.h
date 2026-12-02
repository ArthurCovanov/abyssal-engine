#ifndef ABYSSAL_ENGINE_API_PIPELINES_H
#define ABYSSAL_ENGINE_API_PIPELINES_H

#include "pipeline_types.h"

#if defined(__cplusplus) && !defined(_INC_ABYSSAL_ENGINE_H_)
extern "C"
{
#endif
/* ------------------------------------------------------------------ */
/* Graphics pipeline management                                        */
/* ------------------------------------------------------------------ */

/**
 * [engine thread, outside an acquired frame: IDLE, or inside the update
 * phase of a frame]
 * Create a graphics pipeline from desc: validate (shader set with VERTEX +
 * FRAGMENT, layout, vertex input, attachments, states, in that order), take a
 * slot of the pipeline pool (grown on demand by one block of slots through
 * config.allocator), COPY desc into one allocation of its exact size (the
 * host may free its buffers on return) and, when the device and the
 * swapchain render pass exist, build its Vulkan objects now; otherwise they
 * are built with the next swapchain. Pipelines are rebuilt from their copy
 * when the device or the swapchain format changes: the handle stays valid.
 * A build made after this call returned (next swapchain, rebuild) that fails
 * never affects the surface, the swapchain or the other pipelines: it is
 * reported once in abyssal_engine_frame_stats.pipeline_failure /
 * failed_pipeline of the frame that built it (also in
 * abyssal_engine_last_error and the log), never as a frame error; the
 * pipeline stays unbuilt (never retried, abyssal_engine_graphics_pipeline_status
 * returns the build status, binding it is a GRAPHICS_PIPELINE_UNBUILT_EXCEPTION
 * command error) until the app destroys it. Not on the frame path.
 * Errors: NULL_POINTER_EXCEPTION, ENGINE_STATE_EXCEPTION (during an acquired
 * frame), ENGINE_THREAD_EXCEPTION, the description statuses
 * (GRAPHICS_SHADER_*, GRAPHICS_PIPELINE_LAYOUT_EXCEPTION,
 * GRAPHICS_VERTEX_INPUT_EXCEPTION, GRAPHICS_PIPELINE_ATTACHMENT_EXCEPTION,
 * GRAPHICS_PIPELINE_STATE_*), MEMORY_BUDGET_EXCEEDED_EXCEPTION (CONTROLLED
 * policy: the HOST bytes of the copy or of a block of slots refused by the
 * HOST or total budget, after the reclaimers), MEMORY_ALLOCATION_EXCEPTION
 * (the allocator returned NULL for a block of slots or for the copy), and the build
 * statuses (GRAPHICS_SHADER_EXCEPTION for a module the driver rejects,
 * GRAPHICS_PIPELINE_LAYOUT_LIMIT_EXCEPTION, GRAPHICS_VERTEX_INPUT_LIMIT_EXCEPTION,
 * GRAPHICS_INIT_EXCEPTION). On error *out is { 0 } and nothing is kept.
 */
abyssal_engine_status abyssal_engine_create_graphics_pipeline(abyssal_engine* engine,
                                                              const abyssal_engine_graphics_pipeline_desc* desc,
                                                              abyssal_engine_graphics_pipeline* out);

/**
 * [engine thread, any state, even inside a pass] Destroy a pipeline created
 * with abyssal_engine_create_graphics_pipeline. DEFERRED: the handle is
 * invalid at once (status, bind and later commands of the current pass get
 * GRAPHICS_PIPELINE_HANDLE_EXCEPTION; commands already recorded stay valid),
 * while its Vulkan pipeline and layout, its copy and its slot are released
 * once the GPU finished every frame that may use it (at a later frame_begin,
 * or at once after a device wait: swapchain recreation, surface loss,
 * abyssal_engine_destroy). Never waits for the GPU, never allocates, never
 * fails for lack of memory. Errors: NULL_POINTER_EXCEPTION,
 * ENGINE_STATE_EXCEPTION (destroyed engine), ENGINE_THREAD_EXCEPTION,
 * GRAPHICS_PIPELINE_HANDLE_EXCEPTION (0, unknown or already destroyed).
 * Pipelines still alive are destroyed by abyssal_engine_destroy.
 */
abyssal_engine_status abyssal_engine_destroy_graphics_pipeline(abyssal_engine* engine,
                                                               abyssal_engine_graphics_pipeline pipeline);

/**
 * [engine thread] Usability of a pipeline: RETURN_SUCCESS when it is built
 * or will be built with the next swapchain, the status of its failed build
 * otherwise (GRAPHICS_SHADER_EXCEPTION, GRAPHICS_PIPELINE_LAYOUT_LIMIT_EXCEPTION,
 * GRAPHICS_VERTEX_INPUT_LIMIT_EXCEPTION, GRAPHICS_INIT_EXCEPTION),
 * GRAPHICS_PIPELINE_HANDLE_EXCEPTION for an invalid handle,
 * NULL_POINTER_EXCEPTION, ENGINE_THREAD_EXCEPTION. No allocation.
 */
abyssal_engine_status abyssal_engine_graphics_pipeline_status(const abyssal_engine* engine,
                                                              abyssal_engine_graphics_pipeline pipeline);

#if defined(__cplusplus) && !defined(_INC_ABYSSAL_ENGINE_H_)
}
#endif

#endif /* ABYSSAL_ENGINE_API_PIPELINES_H */
