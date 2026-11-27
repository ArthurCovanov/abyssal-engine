/**
 * @file    renderer.h
 * @brief   INTERNAL renderer boundary (never installed).
 *
 * @details Implemented by rendering/vulkan/vulkan_renderer.c (the only
 *          backend; no backend switch). `struct renderer` wraps the existing
 *          VulkanDatas. The renderer sees: render extracts, drawable sizes,
 *          the Vulkan surface bridge of abyssal_engine_host (extension names
 *          + create callback), settings. It never sees the simulation state,
 *          window toolkit, Android or OS window types.
 *
 *          Object lifetimes (groups):
 *            INSTANCE  renderer_init: VkInstance (+ debug report); destroyed in renderer_shutdown.
 *            DEVICE    first renderer_create_resources only, kept until renderer_shutdown:
 *                      physical device pick, VkDevice + queues, command pool
 *                      (RESET_COMMAND_BUFFER), frames-in-flight sync.
 *            FORMAT    render pass (swapchain format) + the Vulkan objects of every
 *                      registered pipeline (layout, pipeline; GPU limits checked first),
 *                      built with the first swapchain, rebuilt when the swapchain format
 *                      changes or the device is recreated, destroyed before the device.
 *            PIPELINE  renderer_add_pipeline registers the description of a slot (copy in
 *                      the engine block) and builds it at once when the render pass exists;
 *                      renderer_remove_pipeline waits for the GPU and destroys it. Slot 0
 *                      is the pipeline recorded every frame.
 *            SURFACE   VkSurfaceKHR from host->vk_create_surface on every
 *                      renderer_create_resources; destroyed by renderer_destroy_resources.
 *            SWAPCHAIN swapchain (+ oldSwapchain on recreation), image views, framebuffers,
 *                      per-image command buffers + render-finished semaphores —
 *                      destroyed/recreated by resize, OUT_OF_DATE/SUBOPTIMAL, destroy_resources.
 *            renderer_setup             no Vulkan call (abyssal_engine_create)
 *            renderer_resize            store drawable size; 0x0 = minimized (keep resources,
 *                                       skip render); else recreate swapchain-level objects
 *            renderer_destroy_resources swapchain-level + surface ONLY (device kept)
 *            renderer_shutdown          destroy_resources + device + instance (idempotent)
 *          Allocations happen in init/create/resize/destroy only;
 *          renderer_render never allocates (may recreate swapchain on OUT_OF_DATE).
 *
 * @par Français
 *          Frontière interne du renderer : extraits de rendu, tailles du
 *          drawable, pont de surface Vulkan de l'hôte ; jamais d'état de
 *          simulation ni de type fenêtre/Android.
 *
 * @note    Abyssal Engine
 */

#ifndef _INC_RENDERER_H_
#define _INC_RENDERER_H_

#include <stddef.h>
#include <stdint.h>

#include "api/engine.h"
#include "core/return_codes.h"
#include "rendering/gpu/gpu_selection.h"

typedef struct renderer renderer;  /**< Defined in rendering/vulkan/vulkan_renderer.h. */

/** Pipeline slot recorded every frame (config.graphics_pipeline); equals PIPELINE_TABLE_FRAME_SLOT. */
#define RENDERER_FRAME_PIPELINE_SLOT 0u

/** Everything the renderer needs from the outside, fixed at engine create. */
typedef struct renderer_desc
{
	const abyssal_engine_host* host;  /**< vk_instance_extensions, vk_create_surface, user (copy owned by the engine). */
	GpuSelection gpu_selection;       /**< From settings (gpu_id / gpu_instance / gpu); name points into the engine block. */
	int debug;                        /**< settings.debug: validation layers + debug report. */
	uint32_t pipeline_capacity;       /**< Pipeline slots (engine pipeline table size, >= 1); slot 0 is drawn every frame. */
} renderer_desc;

typedef struct renderer_frame_result
{
	uint8_t rendered;                 /**< An image was submitted and presented. */
	uint8_t swapchain_recreated;      /**< OUT_OF_DATE/SUBOPTIMAL handled: not a normal frame. */
} renderer_frame_result;

/** Bytes of the renderer state with pipeline_capacity GPU pipeline slots, for the engine memory layout. */
size_t renderer_state_size(uint32_t pipeline_capacity);

/** Zero the state (renderer_state_size(desc->pipeline_capacity) bytes) and keep desc. No Vulkan call. */
void renderer_setup(renderer* r, const renderer_desc* desc);

/**
 * Register the validated description of a free slot (it must stay valid until
 * renderer_remove_pipeline) and, when the render pass exists, build its Vulkan
 * objects now; otherwise they are built with the next swapchain. On a build
 * failure now the slot is left unregistered. Errors: GRAPHICS_SHADER_EXCEPTION,
 * GRAPHICS_PIPELINE_LAYOUT_LIMIT_EXCEPTION, GRAPHICS_VERTEX_INPUT_LIMIT_EXCEPTION,
 * GRAPHICS_INIT_EXCEPTION.
 *
 * Later builds (next swapchain, format change): a failure of the frame slot
 * fails the swapchain (create_resources / resize / render return its status);
 * a failure of any other slot never does: the slot stays registered but
 * unbuilt, is skipped by every later build until renderer_remove_pipeline,
 * and is returned once by renderer_take_pipeline_failure.
 */
AbyssalReturnInfo renderer_add_pipeline(renderer* r, uint32_t slot, const abyssal_engine_graphics_pipeline_desc* desc);

/** Wait until the GPU is idle, destroy the Vulkan objects of slot (pipeline, then layout) and unregister it. */
void renderer_remove_pipeline(renderer* r, uint32_t slot);

/**
 * Status of a run-time slot whose later build failed and that was not
 * reported yet (marked reported), RETURN_SUCCESS when there is none. *slot
 * receives its index. No allocation, no Vulkan call (frame path).
 */
AbyssalReturnInfo renderer_take_pipeline_failure(renderer* r, uint32_t* slot);

/** VkInstance with the host surface extensions (+ VK_EXT_debug_report when debug). */
AbyssalReturnInfo renderer_init(renderer* r);

/** 1 when renderer_init succeeded and renderer_shutdown was not called. */
int renderer_is_initialized(const renderer* r);

/** Attach the new surface (width/height = drawable pixels) and build GPU resources. */
AbyssalReturnInfo renderer_create_resources(renderer* r, uint32_t width_px, uint32_t height_px);

/** 1 while a surface and its swapchain-level resources exist. */
int renderer_has_surface(const renderer* r);

/** New drawable size; 0x0 = minimized (render skipped until a non-zero size). */
AbyssalReturnInfo renderer_resize(renderer* r, uint32_t width_px, uint32_t height_px);

/** Wait idle, destroy swapchain-level objects and the surface; keep the device. */
void renderer_destroy_resources(renderer* r);

/** acquire -> record from extracts (clear, bind the slot 0 pipeline, engine push constants when
 *  its layout declares them + the 3-vertex draw when its vertex input has no attribute) -> submit -> present.
 *  No allocation unless the swapchain has to be recreated (OUT_OF_DATE/SUBOPTIMAL). */
AbyssalReturnInfo renderer_render(renderer* r,
                                  const abyssal_engine_render_extract* previous,
                                  const abyssal_engine_render_extract* current,
                                  float alpha,
                                  renderer_frame_result* result);

/** destroy_resources if needed, then device-level objects, debug callback, instance. */
void renderer_shutdown(renderer* r);

/** Plain instance enumeration (no surface, no window). */
AbyssalReturnInfo renderer_list_gpus(abyssal_engine_gpu* gpus, size_t capacity, size_t* count);

#endif /* _INC_RENDERER_H_ */
