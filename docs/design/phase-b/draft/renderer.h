/*
 * STATUS: historical design draft (stage B1). Not built.
 * Superseded by docs/architecture.md and engine/src/api/engine.h (API v3).
 * Known differences from the code as implemented:
 *   - API version is 3 (this draft is 2 where versioned).
 *   - resources_dir removed; config.shaders (SPIR-V blobs) added.
 *   - host.read_file removed; engine does no file IO (host loads shaders).
 *   - create copies shader words into the memory block; pipeline at first
 *     ABYSSAL_EV_SURFACE_CREATED; GRAPHICS_SHADER_EXCEPTION on bad SPIR-V.
 *   - Shaders owned by apps/platform demo (build-time .spv); engine owns pipeline.
 *   - Public header: engine/src/api/engine.h -> abyssal_engine/engine.h.
 *   - Android host is Vulkan (not EGL), same engine.h API.
 *   - memory/arena (not memory_layout); input state in simulation/sim_state.
 * See docs/architecture.md, docs/engine-contract.md §8, docs/CONVENTIONS.md.
 */

/**
 * @file    renderer.h
 * @brief   DRAFT (phase B1, not built) — INTERNAL renderer boundary.
 *
 * @details Target: engine/src/rendering/renderer.h, implemented by
 *          rendering/vulkan/vulkan_renderer.c (only backend; no backend
 *          switch is introduced). `struct renderer` wraps the existing
 *          VulkanDatas; the existing setup functions (createInstance,
 *          pickPhysicalDevice, createSwapChain, ...) are re-sequenced behind
 *          these entry points and become `static`.
 *
 *          The renderer sees: render extracts, drawable sizes, the Vulkan
 *          surface bridge (extension names + create callback), settings.
 *          It never sees sim_state, GLFW, Android or OS types.
 *
 *          Object lifetimes:
 *            renderer_init              VkInstance (+ debug callback)      once, first SURFACE_CREATED
 *            renderer_create_resources  VkSurfaceKHR (host callback); on the first call also
 *                                       physical device, VkDevice, queues, command pool, sync
 *                                       objects; then swapchain, views, render pass, pipeline
 *                                       (dynamic viewport), framebuffers, command buffers
 *                                                                          every SURFACE_CREATED
 *            renderer_resize            swapchain, views, framebuffers     SURFACE_RESIZED / OUT_OF_DATE
 *            renderer_destroy_resources swapchain-level objects + surface  SURFACE_DESTROYED
 *            renderer_shutdown          everything (device, instance)      abyssal_engine_destroy
 *          Allocations are allowed in these functions only (surface
 *          (re)creation); renderer_render never allocates.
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

/** Everything the renderer needs from the outside, fixed at engine_create. */
typedef struct renderer_desc
{
	const abyssal_engine_host* host;  /**< vk_instance_extensions, vk_create_surface, read_file, log, user. */
	GpuSelection gpu_selection;       /**< From settings (gpu_id / gpu_instance / gpu). */
	int debug;                        /**< settings.debug: validation layers + debug report. */
	const char* shaders_dir;          /**< "<resources_dir>/shaders". */
} renderer_desc;

typedef struct renderer_frame_result
{
	uint8_t rendered;                 /**< An image was submitted and presented. */
	uint8_t swapchain_recreated;      /**< OUT_OF_DATE/SUBOPTIMAL handled: frame is not a normal frame. */
} renderer_frame_result;

/** sizeof(struct renderer), for the engine memory layout. */
size_t renderer_state_size(void);

/** Zero the state and keep desc. No Vulkan call (called by abyssal_engine_create). */
void renderer_setup(renderer* r, const renderer_desc* desc);

/** VkInstance with host extensions (+ VK_EXT_debug_report when debug). */
AbyssalReturnInfo renderer_init(renderer* r);

/** Attach the new surface (width/height = drawable pixels) and build GPU resources. */
AbyssalReturnInfo renderer_create_resources(renderer* r, uint32_t width_px, uint32_t height_px);

/** New drawable size; 0x0 = minimized (render skipped until a non-zero size). */
AbyssalReturnInfo renderer_resize(renderer* r, uint32_t width_px, uint32_t height_px);

/** Wait idle, destroy swapchain-level objects and the surface. Device kept. */
void renderer_destroy_resources(renderer* r);

/** acquire -> record from extracts -> submit -> vkQueuePresentKHR. No allocation. */
AbyssalReturnInfo renderer_render(renderer* r,
                                  const abyssal_engine_render_extract* previous,
                                  const abyssal_engine_render_extract* current,
                                  float alpha,
                                  renderer_frame_result* result);

/** renderer_destroy_resources if needed, then device, debug callback, instance. */
void renderer_shutdown(renderer* r);

/** Plain instance enumeration (merges abyssalListGpus + abyssal_engine_list_gpus). */
AbyssalReturnInfo renderer_list_gpus(abyssal_engine_gpu* gpus, size_t capacity, size_t* count);

#endif /* _INC_RENDERER_H_ */
