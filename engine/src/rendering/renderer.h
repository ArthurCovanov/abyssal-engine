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
 *            BUFFER    renderer_buffer_prepare (VkBuffer without memory: the driver's size =
 *                      the logical size the engine counts) -> renderer_buffer_bind_memory
 *                      (engine GPU allocator, rendering/gpu_memory/gpu_alloc.h, + bind) ->
 *                      renderer_release_buffer (deferred by the engine like pipelines; no
 *                      wait). Needs the device (renderer_has_device); storage owned by the
 *                      engine (pool slot or upload record). STATIC = device memory (host
 *                      visible on an integrated GPU), DYNAMIC = host-visible memory with
 *                      RENDERER_FRAMES_IN_FLIGHT copies (renderer_frame_slot selects the
 *                      one of the frame), STAGING = host-visible upload source. The GPU
 *                      allocator lives with the device and is destroyed before it.
 *            TEXTURE   renderer_texture_prepare (VkImage without memory, driver size) ->
 *                      renderer_texture_bind_memory (engine GPU allocator, OPTIMAL kind, + view)
 *                      -> uploads recorded at the head of a frame (renderer_cmd_texture_upload,
 *                      layout tracked in the backend part) -> renderer_release_texture
 *                      (deferred by the engine). SAMPLER, SET LAYOUT (created on demand from
 *                      the engine cache key, shared by pipelines and binding sets), DESCRIPTOR
 *                      POOL (the engine keeps an extensible list) and BINDING SET (descriptor
 *                      set freed back to its pool) follow the same deferred release. All need
 *                      the device and live with it.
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
#include "core/engine_tuning.h"
#include "core/return_codes.h"
#include "memory/allocator.h"
#include "rendering/binding/descriptor_pool_plan.h"
#include "rendering/description/binding_set_description.h"
#include "rendering/description/sampler_description.h"
#include "rendering/description/texture_description.h"
#include "rendering/gpu/gpu_selection.h"

typedef struct renderer renderer;  /**< Defined in rendering/vulkan/vulkan_renderer.h. */

/** Frames in flight (frame slots: command buffer, acquire semaphore, fence each). */
#define RENDERER_FRAMES_IN_FLIGHT 2u

/** Backend state of one graphics pipeline (defined in rendering/vulkan/vulkan_renderer.h);
 *  storage of renderer_pipeline_size() bytes owned by the engine, zeroed before registration. */
typedef struct renderer_pipeline renderer_pipeline;

/** Backend state of one texture (image + view + GPU allocation + current layout);
 *  storage of renderer_texture_size() bytes owned by the engine, zeroed before prepare. */
typedef struct renderer_texture renderer_texture;

/** Backend part of a cached set layout (defined by the backend; see "Set layouts" below). */
typedef struct renderer_set_layout renderer_set_layout;

/** Everything the renderer needs from the outside, fixed at engine create. */
typedef struct renderer_desc
{
	const abyssal_engine_host* host;  /**< vk_instance_extensions, vk_create_surface, user (copy owned by the engine). */
	engine_memory* memory;            /**< Host allocator + accounting of the engine (GPU allocator metadata, HOST). */
	const engine_tuning* tuning;      /**< Tunables of the engine (GPU allocator block sizes...). */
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

/** Backend state of one buffer (VkBuffer + GPU allocation); storage of
 *  renderer_buffer_size() bytes owned by the engine, zeroed before prepare. */
typedef struct renderer_buffer renderer_buffer;

/** Memory use of a renderer buffer (api/engine.h update rates + staging). */
typedef enum renderer_buffer_kind
{
	RENDERER_BUFFER_STATIC = 0,   /**< Device memory, filled by copies (or mapped on an integrated GPU). */
	RENDERER_BUFFER_DYNAMIC,      /**< Host-visible, RENDERER_FRAMES_IN_FLIGHT copies, persistently mapped. */
	RENDERER_BUFFER_STAGING,      /**< Host-visible upload source (transfer source only). */
	RENDERER_BUFFER_TRANSIENT     /**< Transient uniform ring: host-visible, persistently mapped, uniform usage, one copy,
	                                  STAGING category (API v13). */
} renderer_buffer_kind;

/** What renderer_buffer_prepare creates. */
typedef struct renderer_buffer_desc
{
	uint64_t size;               /**< Bytes seen by the application (one copy). */
	uint32_t usage;              /**< ABYSSAL_BUFFER_USAGE_* (ignored for STAGING). */
	renderer_buffer_kind kind;
} renderer_buffer_desc;

/** GPU memory counters of the device (diagnostics and tests; zero without device). */
typedef struct renderer_gpu_memory_counters
{
	uint64_t driver_allocations;  /**< Successful driver allocations since the device was created. */
	uint32_t device_allocations;  /**< Live driver allocations (blocks + dedicated). */
	uint32_t allocation_limit;    /**< maxMemoryAllocationCount. */
	uint64_t committed[2];        /**< Physical bytes per category (0 GPU, 1 STAGING). */
	uint64_t committed_peak[2];   /**< Highest committed per category. */
	uint64_t used[2];             /**< Sub-allocated (logical) bytes per category. */
	uint64_t used_peak[2];        /**< Highest used per category. */
	uint32_t blocks[2];           /**< Sub-allocated blocks per category. */
	uint32_t dedicated[2];        /**< Dedicated allocations per category. */
	uint8_t unified;              /**< Integrated GPU, or every heap device-local (GPU memory = system RAM). */
} renderer_gpu_memory_counters;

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
 * engine passes the handle id). set_layouts = the cached set layouts of
 * desc->layout, one per set (desc->layout.set_layout_count entries, kept
 * alive by the engine while the pipeline is registered or retired): the
 * pipeline layout is built from them (created on demand). When the render
 * pass exists its Vulkan objects are built now; otherwise with the next
 * swapchain. On a build failure now the pipeline is left unregistered.
 * Errors: GRAPHICS_SHADER_EXCEPTION, GRAPHICS_PIPELINE_LAYOUT_LIMIT_EXCEPTION,
 * GRAPHICS_VERTEX_INPUT_LIMIT_EXCEPTION, GRAPHICS_INIT_EXCEPTION.
 *
 * Later builds (next swapchain, format change) never fail the swapchain: a
 * failed pipeline stays registered but unbuilt, is skipped by every later
 * build until renderer_remove_pipeline, and is returned once by
 * renderer_take_pipeline_failure. No allocation (intrusive registration list).
 */
AbyssalReturnInfo renderer_add_pipeline(renderer* r, renderer_pipeline* pipeline, const abyssal_engine_graphics_pipeline_desc* desc,
                                        uint64_t tag, renderer_set_layout* const* set_layouts);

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

/** 1 when the renderer is LOST (sticky until shutdown: device lost, hung GPU, renderer_lost_failures
 *  consecutive frame failures or renderer_lost_acquire_timeouts acquires without an image); 0 without
 *  device. The host must shut the engine down. / 1 si le renderer est perdu (collant). */
int renderer_is_lost(const renderer* r);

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

/** One target of an application pass (API v14), resolved and checked by the engine. */
typedef struct renderer_pass_target
{
	renderer_texture* texture;      /**< READY render target texture; NULL = the swapchain image of the acquired frame. */
	abyssal_engine_load_op load;
	abyssal_engine_store_op store;
	float clear[4];                 /**< Colour clear value (load CLEAR). */
	float clear_depth;              /**< Depth clear value (load CLEAR). */
	uint32_t clear_stencil;         /**< Stencil clear value (depth formats with stencil). */
} renderer_pass_target;

/** Targets of an application pass: same size, valid usages and formats (checked by the engine). */
typedef struct renderer_pass_targets
{
	renderer_pass_target colors[ABYSSAL_ENGINE_MAX_COLOR_ATTACHMENTS];
	uint32_t color_count;
	renderer_pass_target depth;     /**< Used when has_depth. */
	uint8_t has_depth;
	uint32_t width, height;         /**< Size of every target. */
} renderer_pass_targets;

/**
 * Begin an application pass on targets (render target textures and / or the
 * swapchain image), after a successful acquire, no pass open: barriers that
 * move each render target to its attachment layout after the earlier passes
 * that wrote or sampled it, render pass + framebuffer from the backend cache
 * (created on the first use of a combination: HOST memory, the only
 * allocation; then reused), begin, viewport and scissor = the whole target.
 * The swapchain image ends in the present layout. Errors (nothing recorded):
 * MEMORY_ALLOCATION_EXCEPTION (cache storage refused or failed),
 * GRAPHICS_RENDER_EXCEPTION (render pass / framebuffer creation failed).
 */
AbyssalReturnInfo renderer_pass_begin_targets(renderer* r, const renderer_pass_targets* targets);

/** End the render pass opened by renderer_pass_begin or renderer_pass_begin_targets.
 *  After an application pass, every SAMPLED colour render target moves to the
 *  shader-read layout (a later pass may sample it). */
void renderer_pass_end(renderer* r);

/** Extent of the current swapchain: 1 and *width / *height when a swapchain
 *  exists, 0 and 0x0 otherwise (no surface, minimized before any swapchain). */
int renderer_swapchain_extent(const renderer* r, uint32_t* width, uint32_t* height);

/** Counters of the pass cache of the backend (tests, diagnostics). */
typedef struct renderer_pass_cache_counters
{
	uint32_t render_passes;         /**< Cached render passes alive (application passes + pipeline compatibility). */
	uint32_t framebuffers;          /**< Cached framebuffers alive. */
	uint64_t render_passes_created; /**< Render passes created since the device exists. */
	uint64_t framebuffers_created;  /**< Framebuffers created since the device exists. */
} renderer_pass_cache_counters;

/** Fill counters (zero without device). */
void renderer_get_pass_cache_counters(const renderer* r, renderer_pass_cache_counters* counters);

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

/* ---- Buffers (creation path, except the commands and the upload recording) ---- */

/** Bytes of one renderer_buffer. */
size_t renderer_buffer_size(void);

/** 1 once the device exists (first successful device creation, until shutdown). */
int renderer_has_device(const renderer* r);

/** Frame slot the next / current frame records into (< RENDERER_FRAMES_IN_FLIGHT):
 *  the DYNAMIC copy written by an update of this frame. */
uint32_t renderer_frame_slot(const renderer* r);

/**
 * Create the buffer object without memory (needs the device) and report the
 * size the driver requires for it (all DYNAMIC copies included): the logical
 * size the engine counts before allocating. Errors: ENGINE_STATE_EXCEPTION (no
 * device), GPU_OUT_OF_MEMORY_EXCEPTION (vkCreateBuffer out of memory).
 * Nothing kept on error.
 */
AbyssalReturnInfo renderer_buffer_prepare(renderer* r, renderer_buffer* buffer, const renderer_buffer_desc* desc,
                                          uint64_t* logical_bytes);

/**
 * Allocate memory for a prepared buffer from the engine GPU allocator and bind
 * it (host-visible kinds are mapped). Errors: GPU_OUT_OF_MEMORY_EXCEPTION
 * (driver out of memory, allocation count limit, bind failure),
 * MEMORY_ALLOCATION_EXCEPTION (allocator metadata). On error the memory is
 * released; the caller releases the buffer (renderer_release_buffer).
 */
AbyssalReturnInfo renderer_buffer_bind_memory(renderer* r, renderer_buffer* buffer);

/** Destroy the buffer object and free its GPU allocation (safe on a partly
 *  created or zeroed buffer). The caller guarantees the GPU finished with it.
 *  No wait, no allocation. */
void renderer_release_buffer(renderer* r, renderer_buffer* buffer);

/** CPU pointer of copy `copy` of a bound host-visible buffer (DYNAMIC copy,
 *  STAGING, or STATIC on an integrated GPU), NULL otherwise. */
void* renderer_buffer_mapped(const renderer_buffer* buffer, uint32_t copy);

/** Physical counters of the device's GPU allocator. */
void renderer_get_gpu_memory_counters(const renderer* r, renderer_gpu_memory_counters* counters);

/** TEST ONLY (white box, never used by the engine): the next count driver
 *  allocations of the GPU allocator fail as VK_ERROR_OUT_OF_DEVICE_MEMORY. */
void renderer_test_fail_gpu_allocations(renderer* r, uint32_t count);

/* ---- Uploads (frame path: no allocation) ---- */

/** Record a copy of size bytes from the start of staging into target at
 *  offset, in the command buffer of the acquired frame or of
 *  renderer_upload_begin, outside any pass. The first copy of a batch
 *  (first != 0) is preceded by a barrier against earlier reads and writes of
 *  vertex / index data; later copies by a transfer barrier (overlapping copies
 *  stay ordered). */
void renderer_cmd_upload(renderer* r, const renderer_buffer* staging, const renderer_buffer* target, uint64_t offset,
                         uint64_t size, int first);

/** End a batch of copies: barrier making them visible to vertex input (index
 *  and vertex attribute reads). */
void renderer_cmd_upload_finish(renderer* r);

/** Frame without acquired image but with pending uploads: begin the command
 *  buffer of the current frame slot (its fence was waited by
 *  renderer_frame_wait). Errors: ENGINE_STATE_EXCEPTION (no device or a frame
 *  is acquired), GRAPHICS_RENDER_EXCEPTION. */
AbyssalReturnInfo renderer_upload_begin(renderer* r);

/** End and submit the command buffer of renderer_upload_begin (no present, no
 *  semaphore) with the slot fence; the slot advances like a rendered frame.
 *  result->submitted / slot as renderer_frame_end. */
AbyssalReturnInfo renderer_upload_submit(renderer* r, renderer_frame_result* result);

/* ---- Buffer commands (already validated by the encoder) ---- */

/** Bind buffers[i] at offsets[i] (within the copy of the frame for DYNAMIC) to binding first + i. */
void renderer_cmd_bind_vertex_buffers(renderer* r, uint32_t first, uint32_t count, const renderer_buffer* const* buffers,
                                      const uint64_t* offsets);
void renderer_cmd_bind_index_buffer(renderer* r, const renderer_buffer* buffer, uint64_t offset, abyssal_engine_index_type type);
void renderer_cmd_draw_indexed(renderer* r, uint32_t index_count, uint32_t instance_count, uint32_t first_index,
                               int32_t vertex_offset, uint32_t first_instance);

/* ---- Device capabilities (S6: textures, samplers, binding sets) ---- */

/** What the device supports for the S6 resources (backend neutral, filled
 *  once when the device is created). */
typedef struct renderer_device_caps
{
	texture_device_caps texture;    /**< maxImageDimension2D + format features per abyssal_engine_format. */
	uint32_t max_color_attachments; /**< maxColorAttachments (>= 4, API v14). */
	sampler_device_caps sampler;    /**< samplerAnisotropy (enabled only when supported) + its maximum. */
	binding_device_limits binding;  /**< Uniform / storage buffer offset alignments and ranges. */
} renderer_device_caps;

/** Capabilities of the device: 1 and *caps when the device exists, 0 and *caps zeroed otherwise. */
int renderer_get_device_caps(const renderer* r, renderer_device_caps* caps);

/** Byte offset of copy `copy` inside a bound buffer (DYNAMIC: copy x stride; 0 for single-copy kinds):
 *  added to the dynamic offset of a DYNAMIC buffer bound through UNIFORM_BUFFER_DYNAMIC. */
uint64_t renderer_buffer_copy_offset(const renderer_buffer* buffer, uint32_t copy);

/* ---- Textures (creation path, except the upload recording) ---- */

/* renderer_texture: backend state of one texture, declared above ("Backend state of one texture"). */

/** What renderer_texture_prepare creates (a description validated by the engine). */
typedef struct renderer_texture_desc
{
	abyssal_engine_format format;
	uint32_t width, height;
	uint32_t mip_levels;          /**< Resolved level count (>= 1). */
	uint32_t usage;               /**< ABYSSAL_TEXTURE_USAGE_* mask. */
	uint8_t generate_mips;        /**< Levels > 0 are blitted from level 0 (adds the transfer source usage). */
} renderer_texture_desc;

size_t renderer_texture_size(void);

/** Create the image without memory (optimal tiling; sampled + transfer destination
 *  usages for uploaded textures; colour or depth attachment usage, + sampled when
 *  SAMPLED, + transfer source when the format allows it, for render targets)
 *  and report the size the driver requires (every level): the logical GPU size
 *  counted before allocating. Errors: ENGINE_STATE_EXCEPTION (no device),
 *  GPU_OUT_OF_MEMORY_EXCEPTION, GRAPHICS_TEXTURE_UNSUPPORTED_EXCEPTION (format
 *  without Vulkan equivalent). Nothing kept on error. */
AbyssalReturnInfo renderer_texture_prepare(renderer* r, renderer_texture* texture, const renderer_texture_desc* desc,
                                           uint64_t* logical_bytes);

/** Allocate memory from the engine GPU allocator (OPTIMAL kind, GPU category),
 *  bind it and create the view of every level. Errors: GPU_OUT_OF_MEMORY_EXCEPTION,
 *  MEMORY_ALLOCATION_EXCEPTION. On error the memory is released; the caller
 *  releases the texture (renderer_release_texture). */
AbyssalReturnInfo renderer_texture_bind_memory(renderer* r, renderer_texture* texture);

/** Destroy view, image and allocation (safe on a partly created or zeroed
 *  texture), and the cached framebuffers that use its view. The caller
 *  guarantees the GPU finished with it. No wait, no allocation. */
void renderer_release_texture(renderer* r, renderer_texture* texture);

/** Record (frame head, outside any pass, in the command buffer of the acquired
 *  frame or of renderer_upload_begin) a copy of region->width x region->height
 *  texels from the start of staging into region of texture, then, when
 *  regenerate_mips, the blit chain of every level from level 0, and the
 *  transition of the whole image to the shader-read layout. The barriers
 *  before the copy order it after earlier shader reads of the texture. */
void renderer_cmd_texture_upload(renderer* r, const renderer_buffer* staging, renderer_texture* texture,
                                 const abyssal_engine_texture_region* region, int regenerate_mips);

/** Record the transition of a texture never written to its rest layout
 *  (contents undefined): the shader-read layout for a SAMPLED texture (a
 *  texture without initial data can be bound at once), the attachment layout
 *  for a render target that is not sampled. No-op when the texture already
 *  left the initial layout. */
void renderer_cmd_texture_initialize(renderer* r, renderer_texture* texture);

/* ---- Samplers ---- */

typedef struct renderer_sampler renderer_sampler;   /**< Backend state of one sampler (engine-owned storage). */

size_t renderer_sampler_size(void);

/** Create the sampler of a validated description; anisotropy = the effective
 *  value (1 = off). Errors: ENGINE_STATE_EXCEPTION (no device), GPU_OUT_OF_MEMORY_EXCEPTION. */
AbyssalReturnInfo renderer_sampler_create(renderer* r, renderer_sampler* sampler, const abyssal_engine_sampler_desc* desc,
                                          float anisotropy);

/** Destroy the sampler (safe on a zeroed one). The caller guarantees the GPU finished with it. */
void renderer_release_sampler(renderer* r, renderer_sampler* sampler);

/* ---- Set layouts (one per distinct content, cached by the engine) ---- */

size_t renderer_set_layout_size(void);

/** Bind a zeroed backend part to its content (key owned by the engine, stable
 *  while the part lives). No Vulkan call: the object is created on demand. */
void renderer_set_layout_init(renderer_set_layout* layout, const set_layout_key* key);

/** Create the Vulkan object of the layout when it does not exist yet (device
 *  required). Errors: ENGINE_STATE_EXCEPTION (no device), GPU_OUT_OF_MEMORY_EXCEPTION.
 *  Also called by the pipeline builds. */
AbyssalReturnInfo renderer_set_layout_ensure(renderer* r, renderer_set_layout* layout);

/** Destroy the Vulkan object (no-op when never created). The caller
 *  guarantees no descriptor set of it is in use and no pipeline will be built from it. */
void renderer_release_set_layout(renderer* r, renderer_set_layout* layout);

/* ---- Descriptor pools and binding sets ---- */

typedef struct renderer_descriptor_pool renderer_descriptor_pool;  /**< Backend part of one descriptor pool. */
typedef struct renderer_binding_set renderer_binding_set;          /**< Backend part of one descriptor set. */

size_t renderer_descriptor_pool_size(void);
size_t renderer_binding_set_size(void);

/** Create a pool of capacity (sets that can be freed one by one). Errors:
 *  ENGINE_STATE_EXCEPTION (no device), GPU_OUT_OF_MEMORY_EXCEPTION (also the
 *  test hook renderer_test_fail_descriptor_pools). */
AbyssalReturnInfo renderer_descriptor_pool_create(renderer* r, renderer_descriptor_pool* pool,
                                                  const descriptor_pool_counts* capacity);

/** Destroy a pool whose sets were all released (safe on a zeroed one). */
void renderer_release_descriptor_pool(renderer* r, renderer_descriptor_pool* pool);

/** Allocate a descriptor set of layout (ensured) from pool. *pool_full = 1
 *  when the pool has no room (out of pool memory / fragmented: not an error,
 *  the caller tries another pool); errors: GPU_OUT_OF_MEMORY_EXCEPTION. */
AbyssalReturnInfo renderer_binding_set_allocate(renderer* r, renderer_binding_set* set, renderer_descriptor_pool* pool,
                                                renderer_set_layout* layout, int* pool_full);

/** One descriptor to write (resources already resolved and ready). */
typedef struct renderer_descriptor_write
{
	uint32_t binding;
	uint32_t array_element;
	abyssal_engine_descriptor_type type;
	const renderer_buffer* buffer;      /**< Buffer types: the buffer (the ring buffer for a ring entry). */
	uint64_t offset;                    /**< Buffer types: offset in the buffer (copy 0 for DYNAMIC buffers). */
	uint64_t range;                     /**< Buffer types: bytes. */
	const renderer_texture* texture;    /**< Image types. */
	const renderer_sampler* sampler;    /**< Sampler types. */
} renderer_descriptor_write;

/** Write count descriptors into an allocated set (never fails; creation path). */
void renderer_binding_set_write(renderer* r, renderer_binding_set* set, const renderer_descriptor_write* writes, uint32_t count);

/** Free the set back to its pool (safe on a zeroed one). The caller guarantees the GPU finished with it. */
void renderer_release_binding_set(renderer* r, renderer_binding_set* set);

/** Bind set at set_index with the layout of pipeline and count dynamic offsets
 *  (already validated, frame copies included). No allocation. */
void renderer_cmd_bind_binding_set(renderer* r, const renderer_pipeline* pipeline, uint32_t set_index,
                                   const renderer_binding_set* set, uint32_t dynamic_offset_count, const uint32_t* dynamic_offsets);

/** TEST ONLY (white box, never used by the engine): the next count descriptor
 *  pool creations fail as VK_ERROR_OUT_OF_DEVICE_MEMORY. */
void renderer_test_fail_descriptor_pools(renderer* r, uint32_t count);

/** TEST ONLY (white box): copy the texels of level `level` of a READY colour
 *  texture (uploaded, or render target with the transfer source usage) into
 *  out (size bytes = the tightly packed level), waiting for the device.
 *  Errors: ENGINE_STATE_EXCEPTION, INVALID_PARAMETER_EXCEPTION, GRAPHICS_RENDER_EXCEPTION. */
AbyssalReturnInfo renderer_test_read_texture(renderer* r, const renderer_texture* texture, uint32_t level, void* out, uint64_t size);

/** Plain instance enumeration (no surface, no window), same instance version negotiation as renderer_init.
 *  Element i is written at (char*)gpus + i * stride, gpu_bytes bytes of it (the caller's element size and the
 *  negotiated prefix, core/engine_abi.h); nothing is written when capacity is 0. */
AbyssalReturnInfo renderer_list_gpus(abyssal_engine_gpu* gpus, size_t stride, uint32_t gpu_bytes, size_t capacity,
                                     size_t* count);

#endif /* _INC_RENDERER_H_ */
