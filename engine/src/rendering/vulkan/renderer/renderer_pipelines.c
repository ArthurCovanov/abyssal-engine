/**
 * @file    renderer_pipelines.c
 * @brief   Graphics pipeline registration and build against the current render pass (step-code to public status mapping).
 *
 * @details Part of the Vulkan renderer split out of vulkan_renderer.c
 *          (Mission 0005); shared declarations in renderer_internal.h.
 *
 * @par Français
 *          Enregistrement et construction des pipelines graphiques contre la render pass courante.
 *
 * @note    Abyssal Engine
 */
#include "rendering/vulkan/renderer/renderer_internal.h"


/* ------------------------------------------------------------------ */
/* Graphics pipelines (EN / FR)                                       */
/* ------------------------------------------------------------------ */

/**
 * @brief	Public status of a failed device/swapchain/pipeline step code.
 *
 * @par Français
 *		Code de retour public d'une étape device/swapchain/pipeline en échec.
 */
AbyssalReturnCode vkr_stepFailureStatus(int code)
{
	if(RENDERER_VULKAN_VERSION_FAILURE == code)
		return GRAPHICS_VULKAN_VERSION_EXCEPTION;
	if(VULKAN_PIPELINE_SHADER_FAILURE == code)
		return GRAPHICS_SHADER_EXCEPTION;
	if(VULKAN_PIPELINE_LAYOUT_LIMIT_FAILURE == code)
		return GRAPHICS_PIPELINE_LAYOUT_LIMIT_EXCEPTION;
	if(VULKAN_PIPELINE_VERTEX_LIMIT_FAILURE == code)
		return GRAPHICS_VERTEX_INPUT_LIMIT_EXCEPTION;
	if(VULKAN_PIPELINE_ATTACHMENT_LIMIT_FAILURE == code)
		return GRAPHICS_PIPELINE_ATTACHMENT_EXCEPTION;
	return GRAPHICS_INIT_EXCEPTION;
}

/**
 * @brief	Build the Vulkan objects of a registered pipeline slot for the
 *		current render pass (rendering/vulkan/vulkan_graphics_pipeline.c:
 *		one code path for every pipeline).
 *
 * @par Français
 *		Construit les objets Vulkan d'un emplacement de pipeline enregistré.
 *
 * @return	0 on success or a VULKAN_PIPELINE_* step code.
 */
static int buildPipeline(VulkanDatas *vulkanDatas, renderer_pipeline *pipeline)
{
	VkPhysicalDeviceProperties properties;
	VkDescriptorSetLayout shared[ABYSSAL_ENGINE_MAX_DESCRIPTOR_SETS];
	const VkDescriptorSetLayout* sets = NULL;
	uint32_t i = 0;
	vkGetPhysicalDeviceProperties(vulkanDatas->physicalDevices[vulkanDatas->pickedPhysicalDevice], &properties);
	// Set layouts of the engine cache (one object per distinct content), created on demand
	// Layouts de sets du cache de l'engine (un objet par contenu distinct), créés à la demande
	if(0u < pipeline->desc->layout.set_layout_count && NULL != pipeline->set_layouts[0])
	{
		for(i = 0; i < pipeline->desc->layout.set_layout_count; i++)
		{
			shared[i] = vulkan_set_layout_handle(vulkanDatas->logicalDevice, pipeline->set_layouts[i]);
			if(VK_NULL_HANDLE == shared[i])
				return VULKAN_PIPELINE_LAYOUT_FAILURE;
		}
		sets = shared;
	}
	// Built against a render pass compatible with its attachments (the swapchain pass for the default ones)
	// Construit contre une render pass compatible avec ses attachments (la passe swapchain par défaut)
	VkRenderPass pass = vulkanDatas->renderPass;
	const abyssal_engine_pipeline_attachments_desc* attachments = &(pipeline->desc->attachments);
	const uint32_t color_count = graphics_pipeline_color_attachment_count(attachments);
	const int default_attachments = 1u == color_count && ABYSSAL_FORMAT_SWAPCHAIN == graphics_pipeline_color_format(attachments, 0)
	                                && ABYSSAL_FORMAT_NONE == attachments->depth_format;
	if(!default_attachments && color_count <= properties.limits.maxColorAttachments)
	{
		VkFormat colors[ABYSSAL_ENGINE_MAX_COLOR_ATTACHMENTS];
		int host_failure = 0;
		for(i = 0; i < color_count && i < ABYSSAL_ENGINE_MAX_COLOR_ATTACHMENTS; i++)
		{
			const abyssal_engine_format format = graphics_pipeline_color_format(attachments, i);
			colors[i] = (ABYSSAL_FORMAT_SWAPCHAIN == format) ? vulkanDatas->swapChainImageFormat : vulkan_texture_format(format);
		}
		pass = vulkan_rendering_compatible_pass(&(vulkanDatas->passCache), vulkanDatas->logicalDevice, colors, color_count,
		                                        (ABYSSAL_FORMAT_NONE == attachments->depth_format) ? VK_FORMAT_UNDEFINED
		                                                                                            : vulkan_texture_format(attachments->depth_format),
		                                        &host_failure);
		if(VK_NULL_HANDLE == pass)
			return VULKAN_PIPELINE_PASS_FAILURE;
	}
	return vulkan_graphics_pipeline_create(vulkanDatas->logicalDevice, vulkanDatas->pipelineCache, &(properties.limits), pass,
	                                       pipeline->desc, sets, &(pipeline->gpu));
}

/* ------------------------------------------------------------------ */
/* Pipeline helpers that need push constants / dynamic viewport       */
/* ------------------------------------------------------------------ */

/**
 * @brief	Destroy the Vulkan objects of every registered pipeline (pipeline,
 *		then layout), then the render pass. The pipelines stay registered:
 *		their descriptions rebuild them with the next render pass / device.
 */
void vkr_destroyRenderPassAndPipelines(VulkanDatas *vulkanDatas)
{
	renderer_pipeline* pipeline = NULL;
	// No device, or an abandoned one (no Vulkan call) / pas de device, ou abandonné
	if(VK_NULL_HANDLE == vulkan_destroy_device(vulkanDatas))
		return;
	for(pipeline = vulkanDatas->pipelines; NULL != pipeline; pipeline = pipeline->next)
		vulkan_graphics_pipeline_destroy(vulkanDatas->logicalDevice, &(pipeline->gpu));
	if(VK_NULL_HANDLE != vulkanDatas->renderPass)
	{
		vkDestroyRenderPass(vulkanDatas->logicalDevice, vulkanDatas->renderPass, NULL);
		vulkanDatas->renderPass = VK_NULL_HANDLE;
	}
	vulkanDatas->renderPassFormat = VK_FORMAT_UNDEFINED;
}

/**
 * @brief	Ensure the render pass matches the swapchain format and every
 *		registered pipeline is built for it.
 *
 * @details	Format change: every pipeline and the render pass are destroyed
 *		and rebuilt from the copied descriptions. Same format: only the
 *		pipelines registered while no render pass existed are built.
 *		A pipeline whose build fails never fails the swapchain: it is
 *		marked (build_failure, reported once by
 *		renderer_take_pipeline_failure) and skipped until removed.
 *
 * @par Français
 *		Render pass au format de la swapchain et pipelines enregistrés
 *		construits pour elle (tous reconstruits si le format change). Un
 *		pipeline en échec est marqué et ignoré, il ne fait jamais échouer
 *		la swapchain.
 *
 * @return	0 on success; the step code of the render pass failure.
 */
int vkr_ensureRenderPassAndPipelines(VulkanDatas *vulkanDatas)
{
	int code = 0;
	renderer_pipeline* pipeline = NULL;
	if(VK_NULL_HANDLE == vulkanDatas->renderPass || vulkanDatas->renderPassFormat != vulkanDatas->swapChainImageFormat)
	{
		vkr_destroyRenderPassAndPipelines(vulkanDatas);
		if(0 != (code = vkr_createRenderPass(vulkanDatas)))
			return code;
		vulkanDatas->renderPassFormat = vulkanDatas->swapChainImageFormat;
	}
	for(pipeline = vulkanDatas->pipelines; NULL != pipeline; pipeline = pipeline->next)
	{
		if(VK_NULL_HANDLE != pipeline->gpu.pipeline || 0 != pipeline->build_failure)
			continue;
		if(0 == (code = buildPipeline(vulkanDatas, pipeline)))
			continue;
		// Keep the swapchain, report the failure once / la swapchain reste, échec signalé une fois
		fprintf(stderr, "graphics pipeline 0x%016llx build failed (step code %d): not built until destroyed.\n",
		        (unsigned long long)pipeline->tag, code);
		pipeline->build_failure = code;
		pipeline->failure_reported = 0;
		vulkanDatas->pipelineFailurePending = 1;
	}
	return 0;
}

/** Insert a pipeline at the head of the registration list (no allocation). */
static void linkPipeline(VulkanDatas *vulkanDatas, renderer_pipeline *pipeline)
{
	pipeline->previous = NULL;
	pipeline->next = vulkanDatas->pipelines;
	if(NULL != vulkanDatas->pipelines)
		vulkanDatas->pipelines->previous = pipeline;
	vulkanDatas->pipelines = pipeline;
}

/** Remove a pipeline from the registration list. */
static void unlinkPipeline(VulkanDatas *vulkanDatas, renderer_pipeline *pipeline)
{
	if(NULL != pipeline->previous)
		pipeline->previous->next = pipeline->next;
	else
		vulkanDatas->pipelines = pipeline->next;
	if(NULL != pipeline->next)
		pipeline->next->previous = pipeline->previous;
	pipeline->previous = NULL;
	pipeline->next = NULL;
}

AbyssalReturnInfo renderer_add_pipeline(renderer* r, renderer_pipeline* pipeline, const abyssal_engine_graphics_pipeline_desc* desc,
                                        uint64_t tag, renderer_set_layout* const* set_layouts)
{
	uint32_t i = 0;
	pipeline->desc = desc;
	for(i = 0; i < ABYSSAL_ENGINE_MAX_DESCRIPTOR_SETS; i++)
		pipeline->set_layouts[i] = (NULL != set_layouts && i < desc->layout.set_layout_count) ? set_layouts[i] : NULL;
	pipeline->build_failure = 0;
	pipeline->failure_reported = 0;
	pipeline->tag = tag;
	linkPipeline(&(r->vk), pipeline);
	// No render pass yet (no device, no swapchain): built with the next swapchain
	// Pas encore de render pass : construit avec la prochaine swapchain
	if(VK_NULL_HANDLE == r->vk.renderPass)
		return CREATE_RETURN_INFO(RETURN_SUCCESS);
	int code = buildPipeline(&(r->vk), pipeline);
	if(0 != code)
	{
		fprintf(stderr, "graphics pipeline build failed (step code %d).\n", code);
		unlinkPipeline(&(r->vk), pipeline);
		pipeline->desc = NULL;
		return CREATE_RETURN_INFO(vkr_stepFailureStatus(code));
	}
	return CREATE_RETURN_INFO(RETURN_SUCCESS);
}

void renderer_unregister_pipeline(renderer* r, renderer_pipeline* pipeline)
{
	// The Vulkan objects stay: in-flight command buffers may use them (retire queue)
	// Les objets Vulkan restent : des command buffers en vol peuvent les utiliser
	unlinkPipeline(&(r->vk), pipeline);
	pipeline->desc = NULL;
	pipeline->build_failure = 0;
	pipeline->failure_reported = 0;
}

void renderer_release_pipeline(renderer* r, renderer_pipeline* pipeline)
{
	// No wait: the engine retires it once its serial is complete / pas d'attente : retiré par numéro de série
	if(VK_NULL_HANDLE != vulkan_destroy_device(&(r->vk)))
		vulkan_graphics_pipeline_destroy(r->vk.logicalDevice, &(pipeline->gpu));
}

AbyssalReturnCode renderer_pipeline_status(const renderer_pipeline* pipeline)
{
	return (0 == pipeline->build_failure) ? RETURN_SUCCESS : vkr_stepFailureStatus(pipeline->build_failure);
}

int renderer_pipeline_is_built(const renderer_pipeline* pipeline)
{
	return VK_NULL_HANDLE != pipeline->gpu.pipeline;
}

AbyssalReturnInfo renderer_take_pipeline_failure(renderer* r, uint64_t* tag)
{
	renderer_pipeline* pipeline = NULL;
	if(!r->vk.pipelineFailurePending)
		return CREATE_RETURN_INFO(RETURN_SUCCESS);
	for(pipeline = r->vk.pipelines; NULL != pipeline; pipeline = pipeline->next)
	{
		if(0 == pipeline->build_failure || pipeline->failure_reported)
			continue;
		pipeline->failure_reported = 1;
		*tag = pipeline->tag;
		return CREATE_RETURN_INFO(vkr_stepFailureStatus(pipeline->build_failure));
	}
	r->vk.pipelineFailurePending = 0;
	return CREATE_RETURN_INFO(RETURN_SUCCESS);
}
