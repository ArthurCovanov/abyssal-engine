/**
 * @file    vulkan_rendering.h
 * @brief   The ONLY place that knows the classic Vulkan render pass
 *          (DESIGN-0003 3.7): swapchain pass, cache of render passes and
 *          framebuffers for application passes and pipeline compatibility,
 *          barriers and layout transitions of render targets around passes.
 *
 * @details A switch to dynamic rendering would replace this module only
 *          (begin / end + compatible pass), not the engine nor the API.
 *          Cache storage comes from the engine host allocator (HOST, normal
 *          reservation: refusable); Vulkan objects are created on the first
 *          use of a key and reused afterwards (no allocation in steady
 *          state). Framebuffers die with the views they use (texture release,
 *          swapchain teardown: the caller guarantees the GPU finished).
 *
 * @par Français
 *          Seul module qui connaît la render pass classique : passe de la
 *          swapchain, cache de render passes et framebuffers, barrières et
 *          transitions de layout des cibles autour des passes.
 *
 * @note    Abyssal Engine
 */

#ifndef _INC_VULKAN_RENDERING_H_
#define _INC_VULKAN_RENDERING_H_

#include <stdint.h>

#include <vulkan/vulkan.h>

#include "memory/allocator.h"
#include "rendering/renderer.h"

/** Attachments of one pass: the colours, then the depth. */
#define VULKAN_RENDERING_MAX_ATTACHMENTS (ABYSSAL_ENGINE_MAX_COLOR_ATTACHMENTS + 1u)

/** Step codes of the swapchain pass (kept from the renderer's init codes). */
#define VULKAN_RENDERING_PASS_FAILURE        15  /**< vkCreateRenderPass of the swapchain pass failed. */
#define VULKAN_RENDERING_FRAMEBUFFER_FAILURE 19  /**< A swapchain framebuffer could not be created. */

/** One attachment of a render pass key (uint32_t fields: memcmp-safe, zeroed first). */
typedef struct vulkan_attachment_key
{
	uint32_t format;          /**< VkFormat. */
	uint32_t load;            /**< VkAttachmentLoadOp. */
	uint32_t store;           /**< VkAttachmentStoreOp. */
	uint32_t initial_layout;  /**< VkImageLayout. */
	uint32_t final_layout;    /**< VkImageLayout. */
} vulkan_attachment_key;

/** Render pass key: one subpass, color_count colours then the depth (when has_depth). */
typedef struct vulkan_pass_key
{
	uint32_t color_count;
	uint32_t has_depth;
	vulkan_attachment_key attachments[VULKAN_RENDERING_MAX_ATTACHMENTS];
} vulkan_pass_key;

typedef struct vulkan_pass_entry
{
	vulkan_pass_key key;
	VkRenderPass pass;
} vulkan_pass_entry;

typedef struct vulkan_framebuffer_entry
{
	VkRenderPass pass;
	uint32_t view_count;
	VkImageView views[VULKAN_RENDERING_MAX_ATTACHMENTS];
	uint32_t width, height;
	VkFramebuffer framebuffer;
} vulkan_framebuffer_entry;

/** Cache of the device (lives with it). */
typedef struct vulkan_rendering_cache
{
	engine_memory* memory;                  /**< Engine host allocator (HOST category); NULL = libc-free failure. */
	vulkan_pass_entry* passes;
	uint32_t pass_count, pass_capacity;
	vulkan_framebuffer_entry* framebuffers;
	uint32_t framebuffer_count, framebuffer_capacity;
	uint64_t passes_created, framebuffers_created;
} vulkan_rendering_cache;

/** Open application pass: what renderer_pass_end needs (copy of the targets, no allocation). */
typedef struct vulkan_rendering_open_pass
{
	renderer_pass_targets targets;
	uint8_t open;
} vulkan_rendering_open_pass;

/** Empty cache (no allocation). */
void vulkan_rendering_init(vulkan_rendering_cache* cache, engine_memory* memory);

/** Destroy every cached Vulkan object and the storage (device idle). Safe on an empty cache. */
void vulkan_rendering_destroy(vulkan_rendering_cache* cache, VkDevice device);

/** Destroy the cached framebuffers that use view (GPU finished with them). No allocation. */
void vulkan_rendering_forget_view(vulkan_rendering_cache* cache, VkDevice device, VkImageView view);

/** Render pass of the default swapchain pass (infrastructure SWAPCHAIN_PASS, DESIGN-0003 A.1):
 *  one colour attachment of format, cleared, stored, UNDEFINED -> PRESENT_SRC. 0 or VULKAN_RENDERING_PASS_FAILURE. */
int vulkan_rendering_create_swapchain_pass(VkDevice device, VkFormat format, VkRenderPass* out);

/** One framebuffer per swapchain view for pass (out: count entries, VK_NULL_HANDLE on failure).
 *  0 or VULKAN_RENDERING_FRAMEBUFFER_FAILURE. */
int vulkan_rendering_create_swapchain_framebuffers(VkDevice device, VkRenderPass pass, const VkImageView* views, uint32_t count,
                                                   VkExtent2D extent, VkFramebuffer* out);

/**
 * Render pass compatible with colour formats + depth (VK_FORMAT_UNDEFINED = none),
 * one sample, from the cache (created on first use): pipelines are built
 * against it (Vulkan compatibility ignores load / store operations and
 * layouts). Returns VK_NULL_HANDLE on failure (*host_failure = 1 when the
 * cache storage could not grow).
 */
VkRenderPass vulkan_rendering_compatible_pass(vulkan_rendering_cache* cache, VkDevice device, const VkFormat* colors, uint32_t color_count,
                                              VkFormat depth, int* host_failure);

/** What vulkan_rendering_begin needs from the frame. */
typedef struct vulkan_rendering_frame
{
	VkDevice device;
	VkCommandBuffer cmd;
	VkImageView swapchain_view;    /**< View of the acquired image. */
	VkFormat swapchain_format;
	uint8_t swapchain_written;     /**< An earlier pass of this frame wrote the swapchain image (present layout). */
} vulkan_rendering_frame;

/**
 * Begin an application pass on targets: barriers (each render target to its
 * attachment layout after its earlier writes / shader reads; layouts updated
 * in the textures), render pass + framebuffer from the cache, vkCmdBeginRenderPass.
 * open receives the copy for vulkan_rendering_end. Nothing recorded on error.
 * Returns RETURN_SUCCESS, MEMORY_ALLOCATION_EXCEPTION (cache storage) or GRAPHICS_RENDER_EXCEPTION.
 */
AbyssalReturnCode vulkan_rendering_begin(vulkan_rendering_cache* cache, const vulkan_rendering_frame* frame,
                                         const renderer_pass_targets* targets, vulkan_rendering_open_pass* open);

/** vkCmdEndRenderPass, then every SAMPLED colour render target of open to the shader-read layout. */
void vulkan_rendering_end(VkCommandBuffer cmd, vulkan_rendering_open_pass* open);

/** 1 when targets include the swapchain image. */
int vulkan_rendering_uses_swapchain(const renderer_pass_targets* targets);

#endif /* _INC_VULKAN_RENDERING_H_ */
