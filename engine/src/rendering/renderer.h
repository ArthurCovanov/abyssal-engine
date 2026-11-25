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
 *          Object lifetimes:
 *            renderer_setup             no Vulkan call (abyssal_engine_create)
 *            renderer_init              VkInstance (+ debug report)        first SURFACE_CREATED
 *            renderer_create_resources  VkSurfaceKHR (host callback); on the first call also
 *                                       physical device, VkDevice, queues, command pool, sync
 *                                       objects; then swapchain-level objects  every SURFACE_CREATED
 *            renderer_resize            swapchain-level objects            SURFACE_RESIZED / OUT_OF_DATE
 *            renderer_destroy_resources swapchain-level objects + surface  SURFACE_DESTROYED
 *            renderer_shutdown          everything (device, instance)      abyssal_engine_destroy
 *          Allocations happen in these functions only (surface (re)creation);
 *          renderer_render never allocates.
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

/** Everything the renderer needs from the outside, fixed at engine create. */
typedef struct renderer_desc
{
	const abyssal_engine_host* host;  /**< vk_instance_extensions, vk_create_surface, user (copy owned by the engine). */
	GpuSelection gpu_selection;       /**< From settings (gpu_id / gpu_instance / gpu); name points into the engine block. */
	int debug;                        /**< settings.debug: validation layers + debug report. */
	const char* shaders_dir;          /**< "<resources_dir>/shaders", in the engine block. */
} renderer_desc;

typedef struct renderer_frame_result
{
	uint8_t rendered;                 /**< An image was submitted and presented. */
	uint8_t swapchain_recreated;      /**< OUT_OF_DATE/SUBOPTIMAL handled: not a normal frame. */
} renderer_frame_result;

/** sizeof(struct renderer), for the engine memory layout. */
size_t renderer_state_size(void);

/** Zero the state and keep desc. No Vulkan call. */
void renderer_setup(renderer* r, const renderer_desc* desc);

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

/** Wait idle, destroy swapchain-level objects and the surface. */
void renderer_destroy_resources(renderer* r);

/** acquire -> record from extracts -> submit -> vkQueuePresentKHR. No allocation
 *  unless the swapchain has to be recreated. */
AbyssalReturnInfo renderer_render(renderer* r,
                                  const abyssal_engine_render_extract* previous,
                                  const abyssal_engine_render_extract* current,
                                  float alpha,
                                  renderer_frame_result* result);

/** renderer_destroy_resources if needed, then device, debug callback, instance. */
void renderer_shutdown(renderer* r);

/** Plain instance enumeration (no surface, no window). */
AbyssalReturnInfo renderer_list_gpus(abyssal_engine_gpu* gpus, size_t capacity, size_t* count);

#endif /* _INC_RENDERER_H_ */
