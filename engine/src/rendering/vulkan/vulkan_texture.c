/**
 * @file    vulkan_texture.c
 * @brief   Vulkan textures and samplers (see vulkan_texture.h).
 *
 * @details Images: created without memory (driver size first), memory from
 *          the engine GPU allocator (OPTIMAL kind), one view of every level.
 *          Uploads are recorded in the command buffer of the frame head (or
 *          of an upload-only submit): whole-image barrier to TRANSFER_DST, a
 *          buffer-to-image copy, the optional blit chain (each level from the
 *          previous one, linear filter), then every level to
 *          SHADER_READ_ONLY_OPTIMAL. The first barrier waits for earlier
 *          shader reads of the image (frames in flight, submission order). No
 *          wait, no host allocation, except in the TEST ONLY read-back.
 *
 * @par Français
 *          Images sans mémoire puis liées à l'allocateur GPU, vue de tous les
 *          niveaux ; envois en tête de frame avec barrières, copie, chaîne de
 *          mips facultative et passage en lecture shader ; samplers.
 *
 * @note    Abyssal Engine
 */

#include <stdio.h>
#include <string.h>

#include "rendering/description/texture_description.h"
#include "rendering/vulkan/vulkan_buffer.h"
#include "rendering/vulkan/vulkan_renderer.h"
#include "rendering/vulkan/vulkan_rendering.h"
#include "rendering/vulkan/vulkan_texture.h"

/** Shader stages that may read a texture (vertex + fragment pipelines). */
#define TEXTURE_SHADER_STAGES (VK_PIPELINE_STAGE_VERTEX_SHADER_BIT | VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT)

/* ------------------------------------------------------------------ */
/* Formats and capabilities                                            */
/* ------------------------------------------------------------------ */

VkFormat vulkan_texture_format(abyssal_engine_format format)
{
	switch(format)
	{
	case ABYSSAL_FORMAT_RGBA8_UNORM:
		return VK_FORMAT_R8G8B8A8_UNORM;
	case ABYSSAL_FORMAT_RGBA8_SRGB:
		return VK_FORMAT_R8G8B8A8_SRGB;
	case ABYSSAL_FORMAT_RGBA16_FLOAT:
		return VK_FORMAT_R16G16B16A16_SFLOAT;
	case ABYSSAL_FORMAT_R32_FLOAT:
		return VK_FORMAT_R32_SFLOAT;
	case ABYSSAL_FORMAT_D32_FLOAT:
		return VK_FORMAT_D32_SFLOAT;
	case ABYSSAL_FORMAT_D24_UNORM_S8_UINT:
		return VK_FORMAT_D24_UNORM_S8_UINT;
	case ABYSSAL_FORMAT_D16_UNORM:
		return VK_FORMAT_D16_UNORM;
	case ABYSSAL_FORMAT_R8_UNORM:
		return VK_FORMAT_R8_UNORM;
	case ABYSSAL_FORMAT_RG8_UNORM:
		return VK_FORMAT_R8G8_UNORM;
	case ABYSSAL_FORMAT_BGRA8_UNORM:
		return VK_FORMAT_B8G8R8A8_UNORM;
	case ABYSSAL_FORMAT_BGRA8_SRGB:
		return VK_FORMAT_B8G8R8A8_SRGB;
	case ABYSSAL_FORMAT_RGBA32_FLOAT:
		return VK_FORMAT_R32G32B32A32_SFLOAT;
	default:
		return VK_FORMAT_UNDEFINED; // SWAPCHAIN and out of range / SWAPCHAIN et hors bornes
	}
}

/** TEXTURE_FEATURE_* bits of Vulkan format features. */
static uint32_t feature_bits(VkFormatFeatureFlags flags)
{
	uint32_t bits = 0;
	if(0u != (flags & VK_FORMAT_FEATURE_SAMPLED_IMAGE_BIT))
		bits |= TEXTURE_FEATURE_SAMPLED;
	if(0u != (flags & VK_FORMAT_FEATURE_SAMPLED_IMAGE_FILTER_LINEAR_BIT))
		bits |= TEXTURE_FEATURE_FILTER_LINEAR;
	if(0u != (flags & VK_FORMAT_FEATURE_BLIT_SRC_BIT))
		bits |= TEXTURE_FEATURE_BLIT_SRC;
	if(0u != (flags & VK_FORMAT_FEATURE_BLIT_DST_BIT))
		bits |= TEXTURE_FEATURE_BLIT_DST;
	if(0u != (flags & VK_FORMAT_FEATURE_TRANSFER_DST_BIT))
		bits |= TEXTURE_FEATURE_TRANSFER_DST;
	if(0u != (flags & VK_FORMAT_FEATURE_COLOR_ATTACHMENT_BIT))
		bits |= TEXTURE_FEATURE_COLOR_ATTACHMENT;
	if(0u != (flags & VK_FORMAT_FEATURE_DEPTH_STENCIL_ATTACHMENT_BIT))
		bits |= TEXTURE_FEATURE_DEPTH_ATTACHMENT;
	if(0u != (flags & VK_FORMAT_FEATURE_TRANSFER_SRC_BIT))
		bits |= TEXTURE_FEATURE_TRANSFER_SRC;
	return bits;
}

void vulkan_texture_device_caps(VkPhysicalDevice physical_device, texture_device_caps* caps)
{
	VkPhysicalDeviceProperties properties;
	uint32_t format = 0;
	memset(caps, 0, sizeof(*caps));
	vkGetPhysicalDeviceProperties(physical_device, &properties);
	caps->max_dimension_2d = properties.limits.maxImageDimension2D;
	for(format = 1u; format < (uint32_t)ABYSSAL_FORMAT_COUNT; format++)
	{
		VkFormatProperties format_properties;
		const VkFormat vk_format = vulkan_texture_format((abyssal_engine_format)format);
		if(VK_FORMAT_UNDEFINED == vk_format)
			continue;
		vkGetPhysicalDeviceFormatProperties(physical_device, vk_format, &format_properties);
		caps->format_features[format] = feature_bits(format_properties.optimalTilingFeatures);
	}
}

/* ------------------------------------------------------------------ */
/* Textures                                                            */
/* ------------------------------------------------------------------ */

size_t renderer_texture_size(void)
{
	return sizeof(struct renderer_texture);
}

AbyssalReturnInfo renderer_texture_prepare(renderer* r, renderer_texture* texture, const renderer_texture_desc* desc,
                                           uint64_t* logical_bytes)
{
	VkImageCreateInfo info;
	VkImageMemoryRequirementsInfo2 requirements_info;
	VkMemoryDedicatedRequirements dedicated;
	VkMemoryRequirements2 requirements;
	memset(texture, 0, sizeof(*texture));
	*logical_bytes = 0;
	if(!r->deviceReady || VK_NULL_HANDLE == r->vk.logicalDevice)
		return CREATE_RETURN_INFO(ENGINE_STATE_EXCEPTION);
	texture->format = vulkan_texture_format(desc->format);
	if(VK_FORMAT_UNDEFINED == texture->format)
		return CREATE_RETURN_INFO(GRAPHICS_TEXTURE_UNSUPPORTED_EXCEPTION);
	texture->width = desc->width;
	texture->height = desc->height;
	texture->mip_levels = (0u < desc->mip_levels) ? desc->mip_levels : 1u;
	texture->texel_size = texture_format_texel_size(desc->format);
	texture->generate_mips = (uint8_t)(desc->generate_mips && 1u < texture->mip_levels);
	texture->layout = VK_IMAGE_LAYOUT_UNDEFINED;
	texture->render_target = (uint8_t)(0u != (desc->usage & ABYSSAL_TEXTURE_USAGE_RENDER_TARGET));
	texture->sampled = (uint8_t)(0u != (desc->usage & ABYSSAL_TEXTURE_USAGE_SAMPLED));
	texture->aspect = VK_IMAGE_ASPECT_COLOR_BIT;
	if(texture_format_is_depth(desc->format))
		texture->aspect = (ABYSSAL_FORMAT_D24_UNORM_S8_UINT == desc->format) ? (VK_IMAGE_ASPECT_DEPTH_BIT | VK_IMAGE_ASPECT_STENCIL_BIT)
		                                                                       : VK_IMAGE_ASPECT_DEPTH_BIT;

	memset(&info, 0, sizeof(info));
	info.sType = VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO;
	info.imageType = VK_IMAGE_TYPE_2D;
	info.format = texture->format;
	info.extent.width = desc->width;
	info.extent.height = desc->height;
	info.extent.depth = 1;
	info.mipLevels = texture->mip_levels;
	info.arrayLayers = 1;
	info.samples = VK_SAMPLE_COUNT_1_BIT;
	info.tiling = VK_IMAGE_TILING_OPTIMAL;
	info.usage = VK_IMAGE_USAGE_SAMPLED_BIT | VK_IMAGE_USAGE_TRANSFER_DST_BIT;
	if(texture->generate_mips)
		info.usage |= VK_IMAGE_USAGE_TRANSFER_SRC_BIT; // each level blitted from the previous one / blit de niveau en niveau
	if(texture->render_target)
	{
		// Written by passes only (API v14); readable back when the format allows it (tests)
		// Écrite par les passes seulement ; relisible si le format le permet (tests)
		const uint32_t features = r->vk.deviceCaps.texture.format_features[desc->format];
		info.usage = (VK_IMAGE_ASPECT_COLOR_BIT == texture->aspect) ? VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT
		                                                            : VK_IMAGE_USAGE_DEPTH_STENCIL_ATTACHMENT_BIT;
		if(texture->sampled)
			info.usage |= VK_IMAGE_USAGE_SAMPLED_BIT;
		texture->readable = (uint8_t)(0u != (features & TEXTURE_FEATURE_TRANSFER_SRC));
		if(texture->readable)
			info.usage |= VK_IMAGE_USAGE_TRANSFER_SRC_BIT;
	}
	info.sharingMode = VK_SHARING_MODE_EXCLUSIVE; // one graphics queue copies and samples / une seule file
	info.initialLayout = VK_IMAGE_LAYOUT_UNDEFINED;
	if(VK_SUCCESS != vkCreateImage(r->vk.logicalDevice, &info, NULL, &(texture->image)))
	{
		texture->image = VK_NULL_HANDLE;
		return CREATE_RETURN_INFO(GPU_OUT_OF_MEMORY_EXCEPTION);
	}
	// Vulkan 1.1 core: requirements + the driver's dedicated preference / cœur 1.1
	memset(&requirements_info, 0, sizeof(requirements_info));
	requirements_info.sType = VK_STRUCTURE_TYPE_IMAGE_MEMORY_REQUIREMENTS_INFO_2;
	requirements_info.image = texture->image;
	memset(&dedicated, 0, sizeof(dedicated));
	dedicated.sType = VK_STRUCTURE_TYPE_MEMORY_DEDICATED_REQUIREMENTS;
	memset(&requirements, 0, sizeof(requirements));
	requirements.sType = VK_STRUCTURE_TYPE_MEMORY_REQUIREMENTS_2;
	requirements.pNext = &dedicated;
	vkGetImageMemoryRequirements2(r->vk.logicalDevice, &requirements_info, &requirements);
	texture->requirements = requirements.memoryRequirements;
	texture->requires_dedicated = (uint8_t)(VK_TRUE == dedicated.requiresDedicatedAllocation);
	texture->prefers_dedicated = (uint8_t)(VK_TRUE == dedicated.prefersDedicatedAllocation);
	*logical_bytes = texture->requirements.size;
	return CREATE_RETURN_INFO(RETURN_SUCCESS);
}

AbyssalReturnInfo renderer_texture_bind_memory(renderer* r, renderer_texture* texture)
{
	gpu_memory_request request;
	VkImageViewCreateInfo view;
	VkDeviceMemory memory = VK_NULL_HANDLE;
	memset(&request, 0, sizeof(request));
	request.size = texture->requirements.size;
	request.alignment = texture->requirements.alignment;
	request.type_bits = texture->requirements.memoryTypeBits;
	request.kind = GPU_KIND_OPTIMAL;
	request.intent = GPU_INTENT_GPU_ONLY;
	request.category = GPU_CATEGORY_GPU;
	request.requires_dedicated = texture->requires_dedicated;
	request.prefers_dedicated = texture->prefers_dedicated;
	request.dedicated.image = vulkan_handle_to_u64(&(texture->image), sizeof(texture->image));
	const gpu_alloc_result result = gpu_alloc_allocate(&(r->vk.gpuMemory.allocator), &request, &(texture->allocation));
	if(GPU_ALLOC_HOST_OOM == result)
		return CREATE_RETURN_INFO(MEMORY_ALLOCATION_EXCEPTION);
	if(GPU_ALLOC_OK != result)
		return CREATE_RETURN_INFO(GPU_OUT_OF_MEMORY_EXCEPTION);
	memcpy(&memory, &(texture->allocation.memory), sizeof(memory));
	if(VK_SUCCESS != vkBindImageMemory(r->vk.logicalDevice, texture->image, memory, texture->allocation.offset))
	{
		// The GPU never saw it: freed at once (A.5) / jamais vue par le GPU : libérée tout de suite
		gpu_alloc_free(&(r->vk.gpuMemory.allocator), &(texture->allocation));
		return CREATE_RETURN_INFO(GPU_OUT_OF_MEMORY_EXCEPTION);
	}
	memset(&view, 0, sizeof(view));
	view.sType = VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO;
	view.image = texture->image;
	view.viewType = VK_IMAGE_VIEW_TYPE_2D;
	view.format = texture->format;
	view.components.r = VK_COMPONENT_SWIZZLE_IDENTITY;
	view.components.g = VK_COMPONENT_SWIZZLE_IDENTITY;
	view.components.b = VK_COMPONENT_SWIZZLE_IDENTITY;
	view.components.a = VK_COMPONENT_SWIZZLE_IDENTITY;
	view.subresourceRange.aspectMask = texture->aspect;
	view.subresourceRange.baseMipLevel = 0;
	view.subresourceRange.levelCount = texture->mip_levels;
	view.subresourceRange.baseArrayLayer = 0;
	view.subresourceRange.layerCount = 1;
	if(VK_SUCCESS != vkCreateImageView(r->vk.logicalDevice, &view, NULL, &(texture->view)))
	{
		texture->view = VK_NULL_HANDLE;
		gpu_alloc_free(&(r->vk.gpuMemory.allocator), &(texture->allocation));
		return CREATE_RETURN_INFO(GPU_OUT_OF_MEMORY_EXCEPTION);
	}
	return CREATE_RETURN_INFO(RETURN_SUCCESS);
}

void renderer_release_texture(renderer* r, renderer_texture* texture)
{
	// No wait: the engine releases it once its serial is complete / pas d'attente
	if(VK_NULL_HANDLE != r->vk.logicalDevice)
	{
		// Abandoned device (LOST at teardown): host parts only / device abandonné : parties hôte seulement
		const VkDevice device = vulkan_destroy_device(&(r->vk));
		// Cached framebuffers of its view first (render targets) / framebuffers de sa vue d'abord
		vulkan_rendering_forget_view(&(r->vk.passCache), device, texture->view);
		if(VK_NULL_HANDLE != texture->view && VK_NULL_HANDLE != device)
			vkDestroyImageView(device, texture->view, NULL);
		if(VK_NULL_HANDLE != texture->image && VK_NULL_HANDLE != device)
			vkDestroyImage(device, texture->image, NULL);
		gpu_alloc_free(&(r->vk.gpuMemory.allocator), &(texture->allocation));
	}
	memset(texture, 0, sizeof(*texture));
}

/** One layout transition of levels [base, base + count) of image. */
static void image_barrier_aspect(VkCommandBuffer cmd, VkImage image, VkImageAspectFlags aspect, uint32_t base, uint32_t count,
                                 VkImageLayout from, VkImageLayout to, VkAccessFlags src_access, VkAccessFlags dst_access,
                                 VkPipelineStageFlags src_stage, VkPipelineStageFlags dst_stage)
{
	VkImageMemoryBarrier barrier;
	memset(&barrier, 0, sizeof(barrier));
	barrier.sType = VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER;
	barrier.srcAccessMask = src_access;
	barrier.dstAccessMask = dst_access;
	barrier.oldLayout = from;
	barrier.newLayout = to;
	barrier.srcQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
	barrier.dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
	barrier.image = image;
	barrier.subresourceRange.aspectMask = aspect;
	barrier.subresourceRange.baseMipLevel = base;
	barrier.subresourceRange.levelCount = count;
	barrier.subresourceRange.baseArrayLayer = 0;
	barrier.subresourceRange.layerCount = 1;
	vkCmdPipelineBarrier(cmd, src_stage, dst_stage, 0, 0, NULL, 0, NULL, 1, &barrier);
}

/** One layout transition of colour levels [base, base + count) of image. */
static void image_barrier(VkCommandBuffer cmd, VkImage image, uint32_t base, uint32_t count, VkImageLayout from, VkImageLayout to,
                          VkAccessFlags src_access, VkAccessFlags dst_access, VkPipelineStageFlags src_stage, VkPipelineStageFlags dst_stage)
{
	image_barrier_aspect(cmd, image, VK_IMAGE_ASPECT_COLOR_BIT, base, count, from, to, src_access, dst_access, src_stage, dst_stage);
}

/** Stage and access of the last use of a texture in layout (source / destination scope of a barrier). */
static void layout_scope(VkImageLayout layout, VkPipelineStageFlags* stage, VkAccessFlags* access)
{
	switch(layout)
	{
	case VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL:
		*stage = VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT;
		*access = VK_ACCESS_COLOR_ATTACHMENT_READ_BIT | VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT;
		break;
	case VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL:
		*stage = VK_PIPELINE_STAGE_EARLY_FRAGMENT_TESTS_BIT | VK_PIPELINE_STAGE_LATE_FRAGMENT_TESTS_BIT;
		*access = VK_ACCESS_DEPTH_STENCIL_ATTACHMENT_READ_BIT | VK_ACCESS_DEPTH_STENCIL_ATTACHMENT_WRITE_BIT;
		break;
	default:
		*stage = TEXTURE_SHADER_STAGES;
		*access = VK_ACCESS_SHADER_READ_BIT;
		break;
	}
}

/** Size of level `level` along one axis, as a signed blit offset. */
static int32_t level_extent(uint32_t size, uint32_t level)
{
	return (int32_t)texture_level_extent(size, level);
}

void renderer_cmd_texture_upload(renderer* r, const renderer_buffer* staging, renderer_texture* texture,
                                 const abyssal_engine_texture_region* region, int regenerate_mips)
{
	const VkCommandBuffer cmd = r->vk.frameCommandBuffer;
	VkPipelineStageFlags src_stage = VK_PIPELINE_STAGE_TOP_OF_PIPE_BIT;
	VkAccessFlags src_access = 0;
	VkBufferImageCopy copy;
	uint32_t level = 0;
	// Source scope from the layout the texture was left in (never a render target: the engine refuses
	// their updates and their image has no TRANSFER_DST usage) + the earlier uploads (same frame or
	// earlier submissions): stages of every earlier use, accesses = its WRITES only (a read needs an
	// execution dependency only). Contents kept when defined.
	// Portée source d'après le layout courant + les envois antérieurs : étages de tous les usages,
	// accès = ses écritures seulement
	if(VK_IMAGE_LAYOUT_UNDEFINED != texture->layout)
	{
		layout_scope(texture->layout, &src_stage, &src_access);
		src_stage |= VK_PIPELINE_STAGE_TRANSFER_BIT;
		src_access = (src_access & (VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT | VK_ACCESS_DEPTH_STENCIL_ATTACHMENT_WRITE_BIT))
		             | VK_ACCESS_TRANSFER_WRITE_BIT;
	}
	// Every level to TRANSFER_DST / tous les niveaux en TRANSFER_DST
	image_barrier(cmd, texture->image, 0, texture->mip_levels, texture->layout, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL,
	              src_access, VK_ACCESS_TRANSFER_WRITE_BIT, src_stage, VK_PIPELINE_STAGE_TRANSFER_BIT);
	memset(&copy, 0, sizeof(copy));
	copy.bufferOffset = 0;
	copy.bufferRowLength = 0;   // tightly packed rows / lignes contiguës
	copy.bufferImageHeight = 0;
	copy.imageSubresource.aspectMask = VK_IMAGE_ASPECT_COLOR_BIT;
	copy.imageSubresource.mipLevel = region->mip_level;
	copy.imageSubresource.baseArrayLayer = 0;
	copy.imageSubresource.layerCount = 1;
	copy.imageOffset.x = (int32_t)region->x;
	copy.imageOffset.y = (int32_t)region->y;
	copy.imageOffset.z = 0;
	copy.imageExtent.width = region->width;
	copy.imageExtent.height = region->height;
	copy.imageExtent.depth = 1;
	vkCmdCopyBufferToImage(cmd, staging->buffer, texture->image, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, 1, &copy);
	if(regenerate_mips && texture->generate_mips && 1u < texture->mip_levels)
	{
		// Each level from the previous one: previous -> TRANSFER_SRC, blit, previous -> SHADER_READ
		// Chaque niveau depuis le précédent : précédent en TRANSFER_SRC, blit, précédent en lecture shader
		for(level = 1; level < texture->mip_levels; level++)
		{
			VkImageBlit blit;
			image_barrier(cmd, texture->image, level - 1u, 1, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL,
			              VK_ACCESS_TRANSFER_WRITE_BIT, VK_ACCESS_TRANSFER_READ_BIT, VK_PIPELINE_STAGE_TRANSFER_BIT,
			              VK_PIPELINE_STAGE_TRANSFER_BIT);
			memset(&blit, 0, sizeof(blit));
			blit.srcSubresource.aspectMask = VK_IMAGE_ASPECT_COLOR_BIT;
			blit.srcSubresource.mipLevel = level - 1u;
			blit.srcSubresource.layerCount = 1;
			blit.srcOffsets[1].x = level_extent(texture->width, level - 1u);
			blit.srcOffsets[1].y = level_extent(texture->height, level - 1u);
			blit.srcOffsets[1].z = 1;
			blit.dstSubresource.aspectMask = VK_IMAGE_ASPECT_COLOR_BIT;
			blit.dstSubresource.mipLevel = level;
			blit.dstSubresource.layerCount = 1;
			blit.dstOffsets[1].x = level_extent(texture->width, level);
			blit.dstOffsets[1].y = level_extent(texture->height, level);
			blit.dstOffsets[1].z = 1;
			vkCmdBlitImage(cmd, texture->image, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, texture->image, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL,
			               1, &blit, VK_FILTER_LINEAR);
			image_barrier(cmd, texture->image, level - 1u, 1, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL,
			              VK_ACCESS_TRANSFER_READ_BIT, VK_ACCESS_SHADER_READ_BIT, VK_PIPELINE_STAGE_TRANSFER_BIT, TEXTURE_SHADER_STAGES);
		}
		// The last level was only written / le dernier niveau n'a été qu'écrit
		image_barrier(cmd, texture->image, texture->mip_levels - 1u, 1, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL,
		              VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL, VK_ACCESS_TRANSFER_WRITE_BIT, VK_ACCESS_SHADER_READ_BIT,
		              VK_PIPELINE_STAGE_TRANSFER_BIT, TEXTURE_SHADER_STAGES);
	}
	else
	{
		image_barrier(cmd, texture->image, 0, texture->mip_levels, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL,
		              VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL, VK_ACCESS_TRANSFER_WRITE_BIT, VK_ACCESS_SHADER_READ_BIT,
		              VK_PIPELINE_STAGE_TRANSFER_BIT, TEXTURE_SHADER_STAGES);
	}
	texture->layout = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL;
}

void renderer_cmd_texture_initialize(renderer* r, renderer_texture* texture)
{
	VkImageLayout to = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL;
	VkPipelineStageFlags stage = 0;
	VkAccessFlags access = 0;
	if(VK_IMAGE_LAYOUT_UNDEFINED != texture->layout)
		return;
	// Rest layout: shader read when sampled, else the attachment layout of a render target (API v14)
	// Layout de repos : lecture shader si échantillonnée, sinon le layout d'attachement de la cible
	if(texture->render_target && !texture->sampled)
		to = (VK_IMAGE_ASPECT_COLOR_BIT == texture->aspect) ? VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL
		                                                    : VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL;
	layout_scope(to, &stage, &access);
	image_barrier_aspect(r->vk.frameCommandBuffer, texture->image, texture->aspect, 0, texture->mip_levels, VK_IMAGE_LAYOUT_UNDEFINED,
	                     to, 0u, access, VK_PIPELINE_STAGE_TOP_OF_PIPE_BIT, stage);
	texture->layout = to;
}

/* ------------------------------------------------------------------ */
/* Samplers                                                            */
/* ------------------------------------------------------------------ */

static VkFilter filter_of(abyssal_engine_filter filter)
{
	return (ABYSSAL_FILTER_NEAREST == filter) ? VK_FILTER_NEAREST : VK_FILTER_LINEAR;
}

static VkSamplerAddressMode address_of(abyssal_engine_address_mode mode)
{
	switch(mode)
	{
	case ABYSSAL_ADDRESS_MODE_MIRRORED_REPEAT:
		return VK_SAMPLER_ADDRESS_MODE_MIRRORED_REPEAT;
	case ABYSSAL_ADDRESS_MODE_CLAMP_TO_EDGE:
		return VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE;
	default:
		return VK_SAMPLER_ADDRESS_MODE_REPEAT;
	}
}

void vulkan_sampler_info(const abyssal_engine_sampler_desc* desc, float anisotropy, VkSamplerCreateInfo* out)
{
	memset(out, 0, sizeof(*out));
	out->sType = VK_STRUCTURE_TYPE_SAMPLER_CREATE_INFO;
	out->magFilter = filter_of(desc->mag_filter);
	out->minFilter = filter_of(desc->min_filter);
	out->mipmapMode = (ABYSSAL_MIPMAP_MODE_NEAREST == desc->mipmap_mode) ? VK_SAMPLER_MIPMAP_MODE_NEAREST : VK_SAMPLER_MIPMAP_MODE_LINEAR;
	out->addressModeU = address_of(desc->address_u);
	out->addressModeV = address_of(desc->address_v);
	out->addressModeW = address_of(desc->address_w);
	out->mipLodBias = desc->mip_lod_bias;
	out->anisotropyEnable = (anisotropy > 1.0f) ? VK_TRUE : VK_FALSE;
	out->maxAnisotropy = (anisotropy > 1.0f) ? anisotropy : 1.0f;
	out->compareEnable = VK_FALSE;
	out->compareOp = VK_COMPARE_OP_ALWAYS;
	out->minLod = desc->min_lod;
	out->maxLod = (0.0f == desc->max_lod) ? VK_LOD_CLAMP_NONE : desc->max_lod; // 0 = every level / tous les niveaux
	out->borderColor = VK_BORDER_COLOR_FLOAT_TRANSPARENT_BLACK;
	out->unnormalizedCoordinates = VK_FALSE;
}

size_t renderer_sampler_size(void)
{
	return sizeof(struct renderer_sampler);
}

AbyssalReturnInfo renderer_sampler_create(renderer* r, renderer_sampler* sampler, const abyssal_engine_sampler_desc* desc,
                                          float anisotropy)
{
	VkSamplerCreateInfo info;
	memset(sampler, 0, sizeof(*sampler));
	if(!r->deviceReady || VK_NULL_HANDLE == r->vk.logicalDevice)
		return CREATE_RETURN_INFO(ENGINE_STATE_EXCEPTION);
	vulkan_sampler_info(desc, anisotropy, &info);
	if(VK_SUCCESS != vkCreateSampler(r->vk.logicalDevice, &info, NULL, &(sampler->sampler)))
	{
		sampler->sampler = VK_NULL_HANDLE;
		return CREATE_RETURN_INFO(GPU_OUT_OF_MEMORY_EXCEPTION);
	}
	return CREATE_RETURN_INFO(RETURN_SUCCESS);
}

void renderer_release_sampler(renderer* r, renderer_sampler* sampler)
{
	if(VK_NULL_HANDLE != sampler->sampler && VK_NULL_HANDLE != vulkan_destroy_device(&(r->vk)))
		vkDestroySampler(r->vk.logicalDevice, sampler->sampler, NULL);
	memset(sampler, 0, sizeof(*sampler));
}

/* ------------------------------------------------------------------ */
/* TEST ONLY: read back one level (waits for the device, allocates)    */
/* ------------------------------------------------------------------ */

/** One-time command buffer: level of texture copied into buffer (layout restored). 1 on success (queue idle). */
static int read_level(renderer* r, const renderer_texture* texture, uint32_t level, VkBuffer buffer)
{
	VulkanDatas* vk = &(r->vk);
	VkCommandBufferAllocateInfo allocate;
	VkCommandBufferBeginInfo begin;
	VkSubmitInfo submit;
	VkBufferImageCopy copy;
	VkCommandBuffer cmd = VK_NULL_HANDLE;
	int ok = 0;
	memset(&allocate, 0, sizeof(allocate));
	allocate.sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO;
	allocate.commandPool = vk->commandPool;
	allocate.level = VK_COMMAND_BUFFER_LEVEL_PRIMARY;
	allocate.commandBufferCount = 1;
	if(VK_SUCCESS != vkAllocateCommandBuffers(vk->logicalDevice, &allocate, &cmd))
		return 0;
	memset(&begin, 0, sizeof(begin));
	begin.sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO;
	begin.flags = VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT;
	VkPipelineStageFlags stage = 0;
	VkAccessFlags access = 0;
	// Read from the layout it was left in (uploaded texture or render target) / depuis son layout courant
	layout_scope(texture->layout, &stage, &access);
	if(VK_SUCCESS == vkBeginCommandBuffer(cmd, &begin))
	{
		image_barrier(cmd, texture->image, level, 1, texture->layout, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL,
		              access, VK_ACCESS_TRANSFER_READ_BIT, stage | VK_PIPELINE_STAGE_TRANSFER_BIT, VK_PIPELINE_STAGE_TRANSFER_BIT);
		memset(&copy, 0, sizeof(copy));
		copy.imageSubresource.aspectMask = VK_IMAGE_ASPECT_COLOR_BIT;
		copy.imageSubresource.mipLevel = level;
		copy.imageSubresource.layerCount = 1;
		copy.imageExtent.width = texture_level_extent(texture->width, level);
		copy.imageExtent.height = texture_level_extent(texture->height, level);
		copy.imageExtent.depth = 1;
		vkCmdCopyImageToBuffer(cmd, texture->image, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, buffer, 1, &copy);
		image_barrier(cmd, texture->image, level, 1, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, texture->layout,
		              VK_ACCESS_TRANSFER_READ_BIT, access, VK_PIPELINE_STAGE_TRANSFER_BIT, stage);
		if(VK_SUCCESS == vkEndCommandBuffer(cmd))
		{
			memset(&submit, 0, sizeof(submit));
			submit.sType = VK_STRUCTURE_TYPE_SUBMIT_INFO;
			submit.commandBufferCount = 1;
			submit.pCommandBuffers = &cmd;
			ok = VK_SUCCESS == vkQueueSubmit(vk->graphicsQueue, 1, &submit, VK_NULL_HANDLE) && VK_SUCCESS == vkQueueWaitIdle(vk->graphicsQueue);
		}
	}
	vkFreeCommandBuffers(vk->logicalDevice, vk->commandPool, 1, &cmd);
	return ok;
}

AbyssalReturnInfo renderer_test_read_texture(renderer* r, const renderer_texture* texture, uint32_t level, void* out, uint64_t size)
{
	VulkanDatas* vk = &(r->vk);
	VkBufferCreateInfo info;
	VkMemoryRequirements requirements;
	gpu_memory_request request;
	gpu_allocation allocation;
	VkBuffer buffer = VK_NULL_HANDLE;
	VkDeviceMemory memory = VK_NULL_HANDLE;
	AbyssalReturnCode code = GRAPHICS_RENDER_EXCEPTION;
	if(!r->deviceReady || vk->frameAcquired || vk->uploadRecording)
		return CREATE_RETURN_INFO(ENGINE_STATE_EXCEPTION);
	const int readable_layout = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL == texture->layout
	                            || (texture->readable && VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL == texture->layout);
	if(level >= texture->mip_levels || !readable_layout || VK_IMAGE_ASPECT_COLOR_BIT != texture->aspect
	   || (texture->render_target && !texture->readable)
	   || size != (uint64_t)texture->texel_size * texture_level_extent(texture->width, level) * texture_level_extent(texture->height, level))
		return CREATE_RETURN_INFO(INVALID_PARAMETER_EXCEPTION);
	memset(&info, 0, sizeof(info));
	info.sType = VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO;
	info.size = size;
	info.usage = VK_BUFFER_USAGE_TRANSFER_DST_BIT;
	info.sharingMode = VK_SHARING_MODE_EXCLUSIVE;
	if(VK_SUCCESS != vkCreateBuffer(vk->logicalDevice, &info, NULL, &buffer))
		return CREATE_RETURN_INFO(GRAPHICS_RENDER_EXCEPTION);
	vkGetBufferMemoryRequirements(vk->logicalDevice, buffer, &requirements);
	memset(&request, 0, sizeof(request));
	memset(&allocation, 0, sizeof(allocation));
	request.size = requirements.size;
	request.alignment = requirements.alignment;
	request.type_bits = requirements.memoryTypeBits;
	request.kind = GPU_KIND_LINEAR;
	request.intent = GPU_INTENT_UPLOAD; // host visible / visible par l'hôte
	request.category = GPU_CATEGORY_STAGING;
	if(GPU_ALLOC_OK == gpu_alloc_allocate(&(vk->gpuMemory.allocator), &request, &allocation))
	{
		memcpy(&memory, &(allocation.memory), sizeof(memory));
		if(NULL != allocation.mapped && VK_SUCCESS == vkBindBufferMemory(vk->logicalDevice, buffer, memory, allocation.offset)
		   && read_level(r, texture, level, buffer))
		{
			// The allocator maps coherent memory for the upload intent / mémoire cohérente pour l'intention UPLOAD
			memcpy(out, allocation.mapped, (size_t)size);
			code = RETURN_SUCCESS;
		}
	}
	vkDestroyBuffer(vk->logicalDevice, buffer, NULL);
	gpu_alloc_free(&(vk->gpuMemory.allocator), &allocation); // safe on an empty allocation / sûr sur une allocation vide
	return CREATE_RETURN_INFO(code);
}
