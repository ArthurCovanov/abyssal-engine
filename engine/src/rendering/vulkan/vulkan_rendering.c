/**
 * @file    vulkan_rendering.c
 * @brief   Classic render passes: swapchain pass, render pass / framebuffer
 *          cache, render target barriers (see vulkan_rendering.h).
 *
 * @details Allocations: the cache arrays only (engine host allocator, HOST),
 *          on the first use of a key; vkCreateRenderPass / vkCreateFramebuffer
 *          likewise. Every lookup of a known key is a linear scan without
 *          allocation (a few entries per application).
 *
 * @par Français
 *          Render passes classiques : passe swapchain, cache render pass /
 *          framebuffer, barrières des cibles de rendu.
 *
 * @note    Abyssal Engine
 */

#include <stdio.h>
#include <string.h>

#include "rendering/vulkan/vulkan_rendering.h"
#include "rendering/vulkan/vulkan_texture.h"

/** Shader stages that may sample a render target (vertex + fragment pipelines). */
#define RENDERING_SHADER_STAGES (VK_PIPELINE_STAGE_VERTEX_SHADER_BIT | VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT)
/** Depth attachment stages. */
#define RENDERING_DEPTH_STAGES (VK_PIPELINE_STAGE_EARLY_FRAGMENT_TESTS_BIT | VK_PIPELINE_STAGE_LATE_FRAGMENT_TESTS_BIT)

/* ------------------------------------------------------------------ */
/* Cache storage                                                       */
/* ------------------------------------------------------------------ */

void vulkan_rendering_init(vulkan_rendering_cache* cache, engine_memory* memory)
{
	memset(cache, 0, sizeof(*cache));
	cache->memory = memory;
}

/** Grow an array of entries to hold one more (doubling); 1 on success. Old storage freed, contents kept. */
static int grow(engine_memory* memory, void** array, uint32_t count, uint32_t* capacity, size_t entry_size)
{
	void* grown = NULL;
	const uint32_t wanted = (0u == *capacity) ? 4u : *capacity * 2u;
	if(count < *capacity)
		return 1;
	if(NULL == memory)
		return 0;
	grown = engine_memory_alloc(memory, MEMORY_CATEGORY_HOST, (size_t)wanted * entry_size, ENGINE_MEMORY_DEFAULT_ALIGNMENT);
	if(NULL == grown)
		return 0;
	if(0u < count)
		memcpy(grown, *array, (size_t)count * entry_size);
	if(NULL != *array)
		engine_memory_free(memory, MEMORY_CATEGORY_HOST, *array, (size_t)(*capacity) * entry_size, ENGINE_MEMORY_DEFAULT_ALIGNMENT);
	*array = grown;
	*capacity = wanted;
	return 1;
}

void vulkan_rendering_destroy(vulkan_rendering_cache* cache, VkDevice device)
{
	uint32_t i = 0;
	if(VK_NULL_HANDLE != device)
	{
		for(i = 0; i < cache->framebuffer_count; i++)
			vkDestroyFramebuffer(device, cache->framebuffers[i].framebuffer, NULL);
		for(i = 0; i < cache->pass_count; i++)
			vkDestroyRenderPass(device, cache->passes[i].pass, NULL);
	}
	if(NULL != cache->memory)
	{
		if(NULL != cache->framebuffers)
			engine_memory_free(cache->memory, MEMORY_CATEGORY_HOST, cache->framebuffers,
			                   (size_t)cache->framebuffer_capacity * sizeof(vulkan_framebuffer_entry), ENGINE_MEMORY_DEFAULT_ALIGNMENT);
		if(NULL != cache->passes)
			engine_memory_free(cache->memory, MEMORY_CATEGORY_HOST, cache->passes,
			                   (size_t)cache->pass_capacity * sizeof(vulkan_pass_entry), ENGINE_MEMORY_DEFAULT_ALIGNMENT);
	}
	vulkan_rendering_init(cache, cache->memory);
}

void vulkan_rendering_forget_view(vulkan_rendering_cache* cache, VkDevice device, VkImageView view)
{
	uint32_t i = 0;
	uint32_t v = 0;
	if(VK_NULL_HANDLE == view)
		return;
	while(i < cache->framebuffer_count)
	{
		vulkan_framebuffer_entry* entry = &(cache->framebuffers[i]);
		int uses = 0;
		for(v = 0; v < entry->view_count; v++)
			uses |= (entry->views[v] == view);
		if(!uses)
		{
			i++;
			continue;
		}
		if(VK_NULL_HANDLE != device)
			vkDestroyFramebuffer(device, entry->framebuffer, NULL);
		// Swap with the last entry (order does not matter) / échange avec la dernière entrée
		cache->framebuffers[i] = cache->framebuffers[cache->framebuffer_count - 1u];
		cache->framebuffer_count--;
	}
}

/* ------------------------------------------------------------------ */
/* Render passes                                                       */
/* ------------------------------------------------------------------ */

static int has_stencil(VkFormat format)
{
	return VK_FORMAT_D24_UNORM_S8_UINT == format || VK_FORMAT_D32_SFLOAT_S8_UINT == format || VK_FORMAT_D16_UNORM_S8_UINT == format;
}

/** vkCreateRenderPass of a key: one subpass, an external dependency covering earlier attachment writes
 *  (other passes, the acquire of the swapchain image) before this pass's attachment reads and writes. */
static VkResult create_pass(VkDevice device, const vulkan_pass_key* key, VkRenderPass* out)
{
	VkAttachmentDescription attachments[VULKAN_RENDERING_MAX_ATTACHMENTS];
	VkAttachmentReference colors[ABYSSAL_ENGINE_MAX_COLOR_ATTACHMENTS];
	VkAttachmentReference depth;
	VkSubpassDescription subpass;
	VkSubpassDependency dependency;
	VkRenderPassCreateInfo info;
	const uint32_t count = key->color_count + (key->has_depth ? 1u : 0u);
	uint32_t i = 0;
	memset(attachments, 0, sizeof(attachments));
	for(i = 0; i < count; i++)
	{
		const vulkan_attachment_key* a = &(key->attachments[i]);
		const int depth_attachment = key->has_depth && i == key->color_count;
		attachments[i].format = (VkFormat)a->format;
		attachments[i].samples = VK_SAMPLE_COUNT_1_BIT;
		attachments[i].loadOp = (VkAttachmentLoadOp)a->load;
		attachments[i].storeOp = (VkAttachmentStoreOp)a->store;
		// The stencil aspect follows the depth operations / l'aspect stencil suit la profondeur
		attachments[i].stencilLoadOp = (depth_attachment && has_stencil((VkFormat)a->format)) ? (VkAttachmentLoadOp)a->load
		                                                                                       : VK_ATTACHMENT_LOAD_OP_DONT_CARE;
		attachments[i].stencilStoreOp = (depth_attachment && has_stencil((VkFormat)a->format)) ? (VkAttachmentStoreOp)a->store
		                                                                                        : VK_ATTACHMENT_STORE_OP_DONT_CARE;
		attachments[i].initialLayout = (VkImageLayout)a->initial_layout;
		attachments[i].finalLayout = (VkImageLayout)a->final_layout;
	}
	for(i = 0; i < key->color_count; i++)
	{
		colors[i].attachment = i;
		colors[i].layout = VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL;
	}
	depth.attachment = key->color_count;
	depth.layout = VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL;
	memset(&subpass, 0, sizeof(subpass));
	subpass.pipelineBindPoint = VK_PIPELINE_BIND_POINT_GRAPHICS;
	subpass.colorAttachmentCount = key->color_count;
	subpass.pColorAttachments = (0u < key->color_count) ? colors : NULL;
	subpass.pDepthStencilAttachment = key->has_depth ? &depth : NULL;
	memset(&dependency, 0, sizeof(dependency));
	dependency.srcSubpass = VK_SUBPASS_EXTERNAL;
	dependency.dstSubpass = 0;
	dependency.srcStageMask = VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT | RENDERING_DEPTH_STAGES;
	dependency.srcAccessMask = VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT | VK_ACCESS_DEPTH_STENCIL_ATTACHMENT_WRITE_BIT;
	dependency.dstStageMask = VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT | RENDERING_DEPTH_STAGES;
	dependency.dstAccessMask = VK_ACCESS_COLOR_ATTACHMENT_READ_BIT | VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT
	                           | VK_ACCESS_DEPTH_STENCIL_ATTACHMENT_READ_BIT | VK_ACCESS_DEPTH_STENCIL_ATTACHMENT_WRITE_BIT;
	memset(&info, 0, sizeof(info));
	info.sType = VK_STRUCTURE_TYPE_RENDER_PASS_CREATE_INFO;
	info.attachmentCount = count;
	info.pAttachments = attachments;
	info.subpassCount = 1;
	info.pSubpasses = &subpass;
	info.dependencyCount = 1;
	info.pDependencies = &dependency;
	return vkCreateRenderPass(device, &info, NULL, out);
}

/** Cached render pass of key (created on first use); VK_NULL_HANDLE on failure (*host_failure set for storage). */
static VkRenderPass get_pass(vulkan_rendering_cache* cache, VkDevice device, const vulkan_pass_key* key, int* host_failure)
{
	uint32_t i = 0;
	VkRenderPass pass = VK_NULL_HANDLE;
	*host_failure = 0;
	for(i = 0; i < cache->pass_count; i++)
	{
		if(0 == memcmp(&(cache->passes[i].key), key, sizeof(*key)))
			return cache->passes[i].pass;
	}
	// Creation path: first use of this combination / première utilisation de cette combinaison
	if(!grow(cache->memory, (void**)&(cache->passes), cache->pass_count, &(cache->pass_capacity), sizeof(vulkan_pass_entry)))
	{
		*host_failure = 1;
		return VK_NULL_HANDLE;
	}
	if(VK_SUCCESS != create_pass(device, key, &pass))
		return VK_NULL_HANDLE;
	cache->passes[cache->pass_count].key = *key;
	cache->passes[cache->pass_count].pass = pass;
	cache->pass_count++;
	cache->passes_created++;
	return pass;
}

/** Cached framebuffer of pass + views + extent (created on first use); VK_NULL_HANDLE on failure. */
static VkFramebuffer get_framebuffer(vulkan_rendering_cache* cache, VkDevice device, VkRenderPass pass, const VkImageView* views,
                                     uint32_t count, uint32_t width, uint32_t height, int* host_failure)
{
	vulkan_framebuffer_entry entry;
	VkFramebufferCreateInfo info;
	uint32_t i = 0;
	*host_failure = 0;
	memset(&entry, 0, sizeof(entry));
	entry.pass = pass;
	entry.view_count = count;
	memcpy(entry.views, views, (size_t)count * sizeof(VkImageView));
	entry.width = width;
	entry.height = height;
	for(i = 0; i < cache->framebuffer_count; i++)
	{
		const vulkan_framebuffer_entry* known = &(cache->framebuffers[i]);
		if(known->pass == pass && known->view_count == count && known->width == width && known->height == height
		   && 0 == memcmp(known->views, views, (size_t)count * sizeof(VkImageView)))
			return known->framebuffer;
	}
	if(!grow(cache->memory, (void**)&(cache->framebuffers), cache->framebuffer_count, &(cache->framebuffer_capacity),
	         sizeof(vulkan_framebuffer_entry)))
	{
		*host_failure = 1;
		return VK_NULL_HANDLE;
	}
	memset(&info, 0, sizeof(info));
	info.sType = VK_STRUCTURE_TYPE_FRAMEBUFFER_CREATE_INFO;
	info.renderPass = pass;
	info.attachmentCount = count;
	info.pAttachments = views;
	info.width = width;
	info.height = height;
	info.layers = 1;
	if(VK_SUCCESS != vkCreateFramebuffer(device, &info, NULL, &(entry.framebuffer)))
		return VK_NULL_HANDLE;
	cache->framebuffers[cache->framebuffer_count++] = entry;
	cache->framebuffers_created++;
	return entry.framebuffer;
}

int vulkan_rendering_create_swapchain_pass(VkDevice device, VkFormat format, VkRenderPass* out)
{
	VkAttachmentDescription color;
	VkAttachmentReference reference;
	VkSubpassDescription subpass;
	VkSubpassDependency dependency;
	VkRenderPassCreateInfo info;
	memset(&color, 0, sizeof(color));
	color.format = format;
	color.samples = VK_SAMPLE_COUNT_1_BIT;
	color.loadOp = VK_ATTACHMENT_LOAD_OP_CLEAR;
	color.storeOp = VK_ATTACHMENT_STORE_OP_STORE;
	color.stencilLoadOp = VK_ATTACHMENT_LOAD_OP_DONT_CARE;
	color.stencilStoreOp = VK_ATTACHMENT_STORE_OP_DONT_CARE;
	color.initialLayout = VK_IMAGE_LAYOUT_UNDEFINED;
	color.finalLayout = VK_IMAGE_LAYOUT_PRESENT_SRC_KHR;
	reference.attachment = 0;
	reference.layout = VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL;
	memset(&subpass, 0, sizeof(subpass));
	subpass.pipelineBindPoint = VK_PIPELINE_BIND_POINT_GRAPHICS;
	subpass.colorAttachmentCount = 1;
	subpass.pColorAttachments = &reference;
	// After the acquire (semaphore wait stage) and the earlier passes of the frame on this image
	// Après l'acquisition (étage d'attente du sémaphore) et les passes précédentes sur cette image
	memset(&dependency, 0, sizeof(dependency));
	dependency.srcSubpass = VK_SUBPASS_EXTERNAL;
	dependency.dstSubpass = 0;
	dependency.srcStageMask = VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT;
	dependency.srcAccessMask = VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT;
	dependency.dstStageMask = VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT;
	dependency.dstAccessMask = VK_ACCESS_COLOR_ATTACHMENT_READ_BIT | VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT;
	memset(&info, 0, sizeof(info));
	info.sType = VK_STRUCTURE_TYPE_RENDER_PASS_CREATE_INFO;
	info.attachmentCount = 1;
	info.pAttachments = &color;
	info.subpassCount = 1;
	info.pSubpasses = &subpass;
	info.dependencyCount = 1;
	info.pDependencies = &dependency;
	if(VK_SUCCESS != vkCreateRenderPass(device, &info, NULL, out))
	{
		*out = VK_NULL_HANDLE;
		fprintf(stderr, "failed to create render pass!\n");
		return VULKAN_RENDERING_PASS_FAILURE;
	}
	return 0;
}

int vulkan_rendering_create_swapchain_framebuffers(VkDevice device, VkRenderPass pass, const VkImageView* views, uint32_t count,
                                                   VkExtent2D extent, VkFramebuffer* out)
{
	uint32_t i = 0;
	for(i = 0; i < count; i++)
		out[i] = VK_NULL_HANDLE;
	for(i = 0; i < count; i++)
	{
		VkFramebufferCreateInfo info;
		memset(&info, 0, sizeof(info));
		info.sType = VK_STRUCTURE_TYPE_FRAMEBUFFER_CREATE_INFO;
		info.renderPass = pass;
		info.attachmentCount = 1;
		info.pAttachments = &(views[i]);
		info.width = extent.width;
		info.height = extent.height;
		info.layers = 1;
		if(VK_SUCCESS != vkCreateFramebuffer(device, &info, NULL, &(out[i])))
		{
			out[i] = VK_NULL_HANDLE;
			fprintf(stderr, "failed to create framebuffer!\n");
			return VULKAN_RENDERING_FRAMEBUFFER_FAILURE;
		}
	}
	return 0;
}

VkRenderPass vulkan_rendering_compatible_pass(vulkan_rendering_cache* cache, VkDevice device, const VkFormat* colors, uint32_t color_count,
                                              VkFormat depth, int* host_failure)
{
	vulkan_pass_key key;
	uint32_t i = 0;
	memset(&key, 0, sizeof(key));
	key.color_count = (color_count > ABYSSAL_ENGINE_MAX_COLOR_ATTACHMENTS) ? ABYSSAL_ENGINE_MAX_COLOR_ATTACHMENTS : color_count;
	key.has_depth = (VK_FORMAT_UNDEFINED != depth) ? 1u : 0u;
	for(i = 0; i < key.color_count; i++)
	{
		key.attachments[i].format = (uint32_t)colors[i];
		key.attachments[i].load = (uint32_t)VK_ATTACHMENT_LOAD_OP_DONT_CARE;
		key.attachments[i].store = (uint32_t)VK_ATTACHMENT_STORE_OP_DONT_CARE;
		key.attachments[i].initial_layout = (uint32_t)VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL;
		key.attachments[i].final_layout = (uint32_t)VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL;
	}
	if(key.has_depth)
	{
		vulkan_attachment_key* a = &(key.attachments[key.color_count]);
		a->format = (uint32_t)depth;
		a->load = (uint32_t)VK_ATTACHMENT_LOAD_OP_DONT_CARE;
		a->store = (uint32_t)VK_ATTACHMENT_STORE_OP_DONT_CARE;
		a->initial_layout = (uint32_t)VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL;
		a->final_layout = (uint32_t)VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL;
	}
	return get_pass(cache, device, &key, host_failure);
}

/* ------------------------------------------------------------------ */
/* Recording                                                           */
/* ------------------------------------------------------------------ */

static VkAttachmentLoadOp load_of(abyssal_engine_load_op op)
{
	switch(op)
	{
	case ABYSSAL_LOAD_KEEP:
		return VK_ATTACHMENT_LOAD_OP_LOAD;
	case ABYSSAL_LOAD_DONT_CARE:
		return VK_ATTACHMENT_LOAD_OP_DONT_CARE;
	default:
		return VK_ATTACHMENT_LOAD_OP_CLEAR;
	}
}

static VkAttachmentStoreOp store_of(abyssal_engine_store_op op)
{
	return (ABYSSAL_STORE_DONT_CARE == op) ? VK_ATTACHMENT_STORE_OP_DONT_CARE : VK_ATTACHMENT_STORE_OP_STORE;
}

/** Stage and access of the last use of an image in layout (source scope of a barrier). */
static void last_use_of(VkImageLayout layout, VkPipelineStageFlags* stage, VkAccessFlags* access)
{
	switch(layout)
	{
	case VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL:
		*stage = RENDERING_SHADER_STAGES;
		*access = 0; // write-after-read: an execution dependency suffices / une dépendance d'exécution suffit
		break;
	case VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL:
		*stage = VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT;
		*access = VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT;
		break;
	case VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL:
		*stage = RENDERING_DEPTH_STAGES;
		*access = VK_ACCESS_DEPTH_STENCIL_ATTACHMENT_WRITE_BIT;
		break;
	default:
		*stage = VK_PIPELINE_STAGE_TOP_OF_PIPE_BIT;
		*access = 0;
		break;
	}
}

int vulkan_rendering_uses_swapchain(const renderer_pass_targets* targets)
{
	uint32_t i = 0;
	for(i = 0; i < targets->color_count; i++)
	{
		if(NULL == targets->colors[i].texture)
			return 1;
	}
	return 0;
}

/** Key attachment + view of one target. */
static void target_attachment(const vulkan_rendering_frame* frame, const renderer_pass_target* target, int depth,
                              vulkan_attachment_key* key, VkImageView* view)
{
	memset(key, 0, sizeof(*key));
	key->load = (uint32_t)load_of(target->load);
	key->store = (uint32_t)store_of(target->store);
	if(NULL == target->texture)
	{
		// The presented image: kept content only when an earlier pass of the frame wrote it
		// L'image présentée : contenu conservé seulement si une passe précédente l'a écrite
		key->format = (uint32_t)frame->swapchain_format;
		key->initial_layout = (uint32_t)((ABYSSAL_LOAD_KEEP == target->load && frame->swapchain_written) ? VK_IMAGE_LAYOUT_PRESENT_SRC_KHR
		                                                                                                  : VK_IMAGE_LAYOUT_UNDEFINED);
		key->final_layout = (uint32_t)VK_IMAGE_LAYOUT_PRESENT_SRC_KHR;
		*view = frame->swapchain_view;
		return;
	}
	key->format = (uint32_t)target->texture->format;
	key->initial_layout = (uint32_t)(depth ? VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL : VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL);
	key->final_layout = key->initial_layout;
	*view = target->texture->view;
}

AbyssalReturnCode vulkan_rendering_begin(vulkan_rendering_cache* cache, const vulkan_rendering_frame* frame,
                                         const renderer_pass_targets* targets, vulkan_rendering_open_pass* open)
{
	vulkan_pass_key key;
	VkImageView views[VULKAN_RENDERING_MAX_ATTACHMENTS];
	VkClearValue clears[VULKAN_RENDERING_MAX_ATTACHMENTS];
	VkImageMemoryBarrier barriers[VULKAN_RENDERING_MAX_ATTACHMENTS];
	const renderer_pass_target* list[VULKAN_RENDERING_MAX_ATTACHMENTS];
	VkPipelineStageFlags src_stages = 0;
	VkPipelineStageFlags dst_stages = 0;
	VkRenderPassBeginInfo begin;
	uint32_t barrier_count = 0;
	uint32_t count = 0;
	uint32_t i = 0;
	int host_failure = 0;
	memset(&key, 0, sizeof(key));
	memset(clears, 0, sizeof(clears));
	key.color_count = targets->color_count;
	key.has_depth = targets->has_depth ? 1u : 0u;
	for(i = 0; i < targets->color_count; i++)
		list[count++] = &(targets->colors[i]);
	if(targets->has_depth)
		list[count++] = &(targets->depth);
	for(i = 0; i < count; i++)
	{
		const int depth = targets->has_depth && i == targets->color_count;
		target_attachment(frame, list[i], depth, &(key.attachments[i]), &(views[i]));
		if(depth)
		{
			clears[i].depthStencil.depth = list[i]->clear_depth;
			clears[i].depthStencil.stencil = list[i]->clear_stencil & 0xFFu;
		}
		else
			memcpy(clears[i].color.float32, list[i]->clear, sizeof(clears[i].color.float32));
	}
	// Cache lookups first: on failure nothing is recorded / recherches d'abord : rien d'enregistré en cas d'échec
	const VkRenderPass pass = get_pass(cache, frame->device, &key, &host_failure);
	if(VK_NULL_HANDLE == pass)
		return host_failure ? MEMORY_ALLOCATION_EXCEPTION : GRAPHICS_RENDER_EXCEPTION;
	const VkFramebuffer framebuffer = get_framebuffer(cache, frame->device, pass, views, count, targets->width, targets->height,
	                                                  &host_failure);
	if(VK_NULL_HANDLE == framebuffer)
		return host_failure ? MEMORY_ALLOCATION_EXCEPTION : GRAPHICS_RENDER_EXCEPTION;

	// Each render target to its attachment layout, after its earlier writes or shader reads (contents
	// discarded when not loaded) / chaque cible vers son layout d'attachement, après ses usages précédents
	for(i = 0; i < count; i++)
	{
		renderer_texture* texture = list[i]->texture;
		VkPipelineStageFlags stage = 0;
		VkAccessFlags access = 0;
		if(NULL == texture)
			continue;
		const int depth = targets->has_depth && i == targets->color_count;
		const VkImageLayout to = depth ? VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL : VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL;
		last_use_of(texture->layout, &stage, &access);
		VkImageMemoryBarrier* barrier = &(barriers[barrier_count++]);
		memset(barrier, 0, sizeof(*barrier));
		barrier->sType = VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER;
		barrier->srcAccessMask = access;
		barrier->dstAccessMask = depth ? (VK_ACCESS_DEPTH_STENCIL_ATTACHMENT_READ_BIT | VK_ACCESS_DEPTH_STENCIL_ATTACHMENT_WRITE_BIT)
		                               : (VK_ACCESS_COLOR_ATTACHMENT_READ_BIT | VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT);
		barrier->oldLayout = (ABYSSAL_LOAD_KEEP == list[i]->load) ? texture->layout : VK_IMAGE_LAYOUT_UNDEFINED;
		barrier->newLayout = to;
		barrier->srcQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
		barrier->dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
		barrier->image = texture->image;
		barrier->subresourceRange.aspectMask = texture->aspect;
		barrier->subresourceRange.levelCount = 1;
		barrier->subresourceRange.layerCount = 1;
		src_stages |= stage;
		dst_stages |= depth ? RENDERING_DEPTH_STAGES : VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT;
		texture->layout = to;
	}
	if(0u < barrier_count)
		vkCmdPipelineBarrier(frame->cmd, src_stages, dst_stages, 0, 0, NULL, 0, NULL, barrier_count, barriers);

	memset(&begin, 0, sizeof(begin));
	begin.sType = VK_STRUCTURE_TYPE_RENDER_PASS_BEGIN_INFO;
	begin.renderPass = pass;
	begin.framebuffer = framebuffer;
	begin.renderArea.extent.width = targets->width;
	begin.renderArea.extent.height = targets->height;
	begin.clearValueCount = count;
	begin.pClearValues = clears;
	vkCmdBeginRenderPass(frame->cmd, &begin, VK_SUBPASS_CONTENTS_INLINE);
	open->targets = *targets;
	open->open = 1;
	return RETURN_SUCCESS;
}

void vulkan_rendering_end(VkCommandBuffer cmd, vulkan_rendering_open_pass* open)
{
	VkImageMemoryBarrier barriers[ABYSSAL_ENGINE_MAX_COLOR_ATTACHMENTS];
	uint32_t count = 0;
	uint32_t i = 0;
	vkCmdEndRenderPass(cmd);
	if(!open->open)
		return;
	// SAMPLED colour targets become readable by the next passes / lisibles par les passes suivantes
	for(i = 0; i < open->targets.color_count; i++)
	{
		renderer_texture* texture = open->targets.colors[i].texture;
		if(NULL == texture || !texture->sampled)
			continue;
		VkImageMemoryBarrier* barrier = &(barriers[count++]);
		memset(barrier, 0, sizeof(*barrier));
		barrier->sType = VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER;
		barrier->srcAccessMask = VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT;
		barrier->dstAccessMask = VK_ACCESS_SHADER_READ_BIT;
		barrier->oldLayout = VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL;
		barrier->newLayout = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL;
		barrier->srcQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
		barrier->dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
		barrier->image = texture->image;
		barrier->subresourceRange.aspectMask = VK_IMAGE_ASPECT_COLOR_BIT;
		barrier->subresourceRange.levelCount = 1;
		barrier->subresourceRange.layerCount = 1;
		texture->layout = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL;
	}
	if(0u < count)
		vkCmdPipelineBarrier(cmd, VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT, RENDERING_SHADER_STAGES, 0, 0, NULL, 0, NULL, count,
		                     barriers);
	open->open = 0;
}
