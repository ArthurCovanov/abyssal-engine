/**
 * @file    renderer.h
 * @brief   INTERNAL renderer boundary (never installed).
 *
 * @details Implemented by rendering/vulkan/vulkan_renderer.c (the only
 *          backend; no backend switch; tests link a fake one,
 *          engine/tst/fixture/fake_renderer.c). `struct renderer` wraps the
 *          existing VulkanDatas. The renderer sees: drawable sizes, the
 *          Vulkan surface bridge of abyssal_engine_host (extension names +
 *          create callback), settings, the registered pipeline descriptions
 *          and the already validated commands of the encoder
 *          (rendering/cmd/command_encoder.c). It never sees the application,
 *          window toolkit, Android or OS window types.
 *
 *          Object lifetimes (groups):
 *            INSTANCE  renderer_init: VkInstance (+ debug report); destroyed in renderer_shutdown.
 *                      Vulkan 1.1 required: apiVersion = min(loader version, 1.1), a loader
 *                      below 1.1 fails with GRAPHICS_VULKAN_VERSION_EXCEPTION.
 *            DEVICE    first renderer_create_resources only, kept until renderer_shutdown:
 *                      physical device pick (a device whose effective version
 *                      min(instance, device) is below 1.1 is not suitable), VkDevice +
 *                      queues, command pool (RESET_COMMAND_BUFFER), frames-in-flight sync.
 *            FORMAT    render pass (swapchain format) + the Vulkan objects of every
 *                      registered pipeline (layout, pipeline; GPU limits checked first),
 *                      built with the first swapchain, rebuilt when the swapchain format
 *                      changes or the device is recreated, destroyed before the device.
 *            PIPELINE  renderer_add_pipeline registers a renderer_pipeline (storage owned by
 *                      the engine: pool slot; never moves while registered) with its
 *                      description (copy owned by the engine) and builds it at once when the
 *                      render pass exists. Destruction is DEFERRED by the engine (retire
 *                      queue, serials): renderer_unregister_pipeline at destroy (no Vulkan
 *                      call), renderer_release_pipeline once the GPU finished every frame
 *                      that may use it (no wait). A later failed build never fails the swapchain.
 *            SURFACE   VkSurfaceKHR from host->vk_create_surface on every
 *                      renderer_create_resources; destroyed by renderer_destroy_resources.
 *            SWAPCHAIN swapchain (+ oldSwapchain on recreation), image views, framebuffers,
 *                      render-finished semaphores (per image) — destroyed/recreated by resize,
 *                      OUT_OF_DATE/SUBOPTIMAL, destroy_resources.
 *            FRAME SLOT RENDERER_FRAMES_IN_FLIGHT slots (DEVICE group): command buffer,
 *                      image-available semaphore, in-flight fence each; the engine numbers
 *                      the submits (core/frame/frame_serial.h) with the slot reported by
 *                      renderer_frame_end and the fence states of renderer_frame_wait.
 *            FRAME     renderer_frame_wait (fence of the frame slot) -> renderer_frame_acquire
 *                      (image + begin of the slot command buffer) -> renderer_pass_begin /
 *                      renderer_cmd_* / renderer_pass_end -> renderer_frame_end (end, submit,
 *                      present, recreation when SUBOPTIMAL / OUT_OF_DATE). The engine calls
 *                      them in order (core/frame/engine_frame.c checks the sequence).
 *            renderer_setup             no Vulkan call (abyssal_engine_create)
 *            renderer_resize            store drawable size; 0x0 = minimized (keep resources,
 *                                       skip render); else recreate swapchain-level objects
 *            renderer_destroy_resources swapchain-level + surface ONLY (device kept)
 *            renderer_shutdown          destroy_resources + device + instance (idempotent)
 *          Allocations happen in init/create/resize/destroy only; the FRAME
 *          functions never allocate (they may recreate the swapchain on
 *          OUT_OF_DATE / SUBOPTIMAL: documented creation-path exception).
 *          Full device waits (vkDeviceWaitIdle) happen ONLY for swapchain
 *          recreation (resize, OUT_OF_DATE / SUBOPTIMAL), surface loss
 *          (destroy_resources, VK_ERROR_SURFACE_LOST_KHR) and teardown
 *          (renderer_wait_idle, shutdown); each one is counted
 *          (renderer_idle_count): the engine then retires its queue.
 *
 * @par Français
 *          Frontière interne du renderer : tailles du drawable, pont de
 *          surface Vulkan de l'hôte, pipelines enregistrés, commandes déjà
 *          validées par l'encodeur ; jamais l'application ni un type
 *          fenêtre/Android.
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

/** Frames in flight (frame slots: command buffer, acquire semaphore, fence each). */
#define RENDERER_FRAMES_IN_FLIGHT 2u

/** Backend state of one graphics pipeline (defined in rendering/vulkan/vulkan_renderer.h);
 *  storage of renderer_pipeline_size() bytes owned by the engine, zeroed before registration. */
typedef struct renderer_pipeline renderer_pipeline;

/** Everything the renderer needs from the outside, fixed at engine create. */
typedef struct renderer_desc
{
	const abyssal_engine_host* host;  /**< vk_instance_extensions, vk_create_surface, user (copy owned by the engine). */
	GpuSelection gpu_selection;       /**< From settings (gpu_id / gpu_instance / gpu); name points into the engine state. */
	int debug;                        /**< settings.debug: validation layers + debug report. */
} renderer_desc;

/** Outcome of renderer_frame_acquire. / Résultat de l'acquisition. */
typedef enum renderer_acquire_status
{
	RENDERER_ACQUIRED = 0,          /**< Image acquired, its command buffer is recording. */
	RENDERER_SKIP_NO_SURFACE,       /**< No swapchain. */
	RENDERER_SKIP_MINIMIZED,        /**< Drawable 0x0. */
	RENDERER_SKIP_RECREATED,        /**< OUT_OF_DATE: swapchain recreated, nothing acquired. */
	RENDERER_SKIP_ERROR             /**< Acquire / begin failed (status returned). */
} renderer_acquire_status;

/** Result of renderer_frame_acquire. */
typedef struct renderer_acquire_result
{
	renderer_acquire_status status;
	uint32_t width_px, height_px;   /**< Extent of the acquired image (0 when not acquired). */
	uint8_t swapchain_recreated;    /**< The swapchain was recreated during the call. */
} renderer_acquire_result;

typedef struct renderer_frame_result
{
	uint8_t rendered;                 /**< An image was submitted and presented. */
	uint8_t swapchain_recreated;      /**< OUT_OF_DATE/SUBOPTIMAL handled: not a normal frame. */
	uint8_t submitted;                /**< vkQueueSubmit succeeded: the fence of `slot` will signal it. */
	uint32_t slot;                    /**< Frame slot of the submit (< RENDERER_FRAMES_IN_FLIGHT). */
} renderer_frame_result;

/** Bytes of the renderer state, for the engine central state layout. */
size_t renderer_state_size(void);

/** Bytes of one renderer_pipeline (pool slot backend part). */
size_t renderer_pipeline_size(void);

/** Zero the state (renderer_state_size() bytes) and keep desc. No Vulkan call. */
void renderer_setup(renderer* r, const renderer_desc* desc);

/**
 * Register pipeline (zeroed storage that must not move until
 * renderer_remove_pipeline) with the validated description desc (must stay
 * valid as long); tag identifies it in renderer_take_pipeline_failure (the
 * engine passes the handle id). When the render pass exists its Vulkan
 * objects are built now; otherwise with the next swapchain. On a build
 * failure now the pipeline is left unregistered.
 * Errors: GRAPHICS_SHADER_EXCEPTION, GRAPHICS_PIPELINE_LAYOUT_LIMIT_EXCEPTION,
 * GRAPHICS_VERTEX_INPUT_LIMIT_EXCEPTION, GRAPHICS_INIT_EXCEPTION.
 *
 * Later builds (next swapchain, format change) never fail the swapchain: a
 * failed pipeline stays registered but unbuilt, is skipped by every later
 * build until renderer_remove_pipeline, and is returned once by
 * renderer_take_pipeline_failure. No allocation (intrusive registration list).
 */
AbyssalReturnInfo renderer_add_pipeline(renderer* r, renderer_pipeline* pipeline, const abyssal_engine_graphics_pipeline_desc* desc,
                                        uint64_t tag);

/** Build state of a registered pipeline: RETURN_SUCCESS when built or not
 *  built yet (no render pass), the status of its failed build otherwise.
 *  No allocation, no Vulkan call. */
AbyssalReturnCode renderer_pipeline_status(const renderer_pipeline* pipeline);

/** 1 when the Vulkan pipeline object exists (it can be bound). */
int renderer_pipeline_is_built(const renderer_pipeline* pipeline);

/** Unregister pipeline (no rebuild any more, failure no longer reported). Its
 *  Vulkan objects stay alive: the command buffers in flight may use them.
 *  No Vulkan call, no wait, no allocation. */
void renderer_unregister_pipeline(renderer* r, renderer_pipeline* pipeline);

/** Destroy the Vulkan objects of an unregistered pipeline (pipeline, then
 *  layout). The caller guarantees the GPU finished every submit that may use
 *  them (retire queue, or after renderer_wait_idle). No wait, no allocation. */
void renderer_release_pipeline(renderer* r, renderer_pipeline* pipeline);

/**
 * Status of a RUNTIME pipeline whose later build failed and that was not
 * reported yet (marked reported), RETURN_SUCCESS when there is none. *tag
 * receives its tag. No allocation, no Vulkan call (frame path).
 */
AbyssalReturnInfo renderer_take_pipeline_failure(renderer* r, uint64_t* tag);

/** VkInstance with the host surface extensions (+ VK_EXT_debug_report when debug).
 *  Errors: GRAPHICS_VULKAN_VERSION_EXCEPTION (loader below Vulkan 1.1), GRAPHICS_INIT_EXCEPTION. */
AbyssalReturnInfo renderer_init(renderer* r);

/** 1 when renderer_init succeeded and renderer_shutdown was not called. */
int renderer_is_initialized(const renderer* r);

/** Attach the new surface (width/height = drawable pixels) and build GPU resources.
 *  The first call picks the device: GRAPHICS_VULKAN_VERSION_EXCEPTION when no device reaches Vulkan 1.1. */
AbyssalReturnInfo renderer_create_resources(renderer* r, uint32_t width_px, uint32_t height_px);

/** 1 while a surface and its swapchain-level resources exist. */
int renderer_has_surface(const renderer* r);

/** New drawable size; 0x0 = minimized (render skipped until a non-zero size). */
AbyssalReturnInfo renderer_resize(renderer* r, uint32_t width_px, uint32_t height_px);

/** Wait idle, destroy swapchain-level objects and the surface; keep the device. */
void renderer_destroy_resources(renderer* r);

/** Wait until the device is idle (teardown only; counted). No-op without device. */
void renderer_wait_idle(renderer* r);

/** Full device waits made so far (every vkDeviceWaitIdle of the backend): the
 *  engine compares it around renderer calls to retire after a wait; tests
 *  assert that destroying a resource adds none. */
uint64_t renderer_idle_count(const renderer* r);

/* ---- Frame path (no allocation; swapchain recreation is the documented exception) ---- */

/** Wait for the fence of the current frame slot (previous submit of this
 *  slot) when a device exists, then read the other slots' fences without
 *  blocking. *signalled_mask: bit k = the fence of slot k is signalled (every
 *  bit without device: nothing is in flight).
 *  Errors: GRAPHICS_DEVICE_LOST_EXCEPTION, GRAPHICS_RENDER_EXCEPTION (mask 0). */
AbyssalReturnInfo renderer_frame_wait(renderer* r, uint32_t* signalled_mask);

/** Skip (no swapchain / minimized), or acquire the next image (recreating the
 *  swapchain on OUT_OF_DATE: SKIP_RECREATED) and begin the command buffer of
 *  the frame slot. VK_ERROR_SURFACE_LOST_KHR: surface loss (wait idle,
 *  swapchain + surface destroyed, device kept), GRAPHICS_SURFACE_EXCEPTION.
 *  result->status = RENDERER_SKIP_ERROR with an error status on failure. */
AbyssalReturnInfo renderer_frame_acquire(renderer* r, renderer_acquire_result* result);

/** Begin the swapchain render pass on the acquired image with clear colour
 *  clear (RGBA), viewport and scissor = the whole image. Called only after a
 *  successful acquire, never twice without renderer_pass_end. */
void renderer_pass_begin(renderer* r, const float clear[4]);

/** End the render pass opened by renderer_pass_begin. */
void renderer_pass_end(renderer* r);

/* Commands, already validated by the encoder (rendering/cmd/command_encoder.c) */
void renderer_cmd_bind_pipeline(renderer* r, const renderer_pipeline* pipeline);
/** stage_flags = ABYSSAL_SHADER_STAGE_BIT mask; layout = the one of pipeline. */
void renderer_cmd_push_constants(renderer* r, const renderer_pipeline* pipeline, uint32_t stage_flags,
                                 uint32_t offset, uint32_t size, const void* data);
void renderer_cmd_set_viewport(renderer* r, float x, float y, float width, float height);
void renderer_cmd_set_scissor(renderer* r, int32_t x, int32_t y, uint32_t width, uint32_t height);
void renderer_cmd_draw(renderer* r, uint32_t vertex_count, uint32_t instance_count,
                       uint32_t first_vertex, uint32_t first_instance);

/** When an image is acquired: end its command buffer, submit, present, and
 *  recreate the swapchain on SUBOPTIMAL / OUT_OF_DATE. No-op otherwise
 *  (result zeroed). */
AbyssalReturnInfo renderer_frame_end(renderer* r, renderer_frame_result* result);

/** destroy_resources if needed, then device-level objects, debug callback, instance. */
void renderer_shutdown(renderer* r);

/** Plain instance enumeration (no surface, no window), same instance version negotiation as renderer_init. */
AbyssalReturnInfo renderer_list_gpus(abyssal_engine_gpu* gpus, size_t capacity, size_t* count);

#endif /* _INC_RENDERER_H_ */
