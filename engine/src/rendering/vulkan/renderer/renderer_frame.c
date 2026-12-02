/**
 * @file    renderer_frame.c
 * @brief   Frame path: slot fence wait, image acquire, swapchain passes, submit and present, in-frame swapchain recreation.
 *
 * @details Part of the Vulkan renderer split out of vulkan_renderer.c
 *          (Mission 0005); shared declarations in renderer_internal.h.
 *
 * @par Français
 *          Chemin de frame : attente de créneau, acquisition, passes swapchain, soumission et présentation.
 *
 * @note    Abyssal Engine
 */
#include "rendering/vulkan/renderer/renderer_internal.h"

/**
 * @brief	Recreate one frame's image-available binary semaphore.
 *
 * Used after a successful acquire that is not consumed by a queue submit
 * (OUT_OF_DATE bail, record failure, submit failure). Binary semaphores must
 * not be left signalled, and some drivers leave the handle in an undefined
 * wait state after OUT_OF_DATE.
 *
 * @return	0 on success, non-zero on failure.
 */
static int recreateImageAvailableSemaphore(VulkanDatas *vulkanDatas, uint32_t frame)
{
	VkSemaphoreCreateInfo semaphoreInfo = { };
	semaphoreInfo.sType = VK_STRUCTURE_TYPE_SEMAPHORE_CREATE_INFO;

	if(VK_NULL_HANDLE != vulkanDatas->imageAvailableSemaphores[frame])
	{
		vkDestroySemaphore(vulkanDatas->logicalDevice,
		                   vulkanDatas->imageAvailableSemaphores[frame], NULL);
		vulkanDatas->imageAvailableSemaphores[frame] = VK_NULL_HANDLE;
	}
	if(vkCreateSemaphore(vulkanDatas->logicalDevice, &semaphoreInfo, NULL,
	                     &vulkanDatas->imageAvailableSemaphores[frame]) != VK_SUCCESS)
	{
		fprintf(stderr, "failed to recreate image available semaphore!\n");
		return 1;
	}
	return 0;
}

/**
 * @brief	Recreate one in-flight fence already signalled (failure recovery).
 *
 * Call only when the previous fence handle is unsignalled and not pending on
 * the queue (reset without a successful submit). The submit serials need no
 * update: the failed submit took no serial, the last serial of this slot was
 * already complete (its fence was waited before the reset).
 *
 * @return	0 on success, non-zero on failure.
 */
int vkr_recreateInFlightFenceSignaled(VulkanDatas *vulkanDatas, uint32_t frame)
{
	VkFence oldFence = vulkanDatas->inFlightFences[frame];
	VkFenceCreateInfo fenceInfo = { };

	fenceInfo.sType = VK_STRUCTURE_TYPE_FENCE_CREATE_INFO;
	fenceInfo.flags = VK_FENCE_CREATE_SIGNALED_BIT;

	if(VK_NULL_HANDLE != oldFence)
	{
		vkDestroyFence(vulkanDatas->logicalDevice, oldFence, NULL);
		vulkanDatas->inFlightFences[frame] = VK_NULL_HANDLE;
	}
	if(vkCreateFence(vulkanDatas->logicalDevice, &fenceInfo, NULL,
	                 &vulkanDatas->inFlightFences[frame]) != VK_SUCCESS)
	{
		fprintf(stderr, "failed to recreate in-flight fence!\n");
		return 1;
	}
	return 0;
}

/**
 * @brief	Map vkWaitForFences result to a renderer return code.
 */
static AbyssalReturnInfo mapFenceWaitResult(VkResult waitResult, const char *what)
{
	if(VK_SUCCESS == waitResult)
		return CREATE_RETURN_INFO(RETURN_SUCCESS);
	if(VK_ERROR_DEVICE_LOST == waitResult)
		return CREATE_RETURN_INFO(GRAPHICS_DEVICE_LOST_EXCEPTION);
	fprintf(stderr, "vkWaitForFences(%s) failed (%d)\n", what, (int)waitResult);
	return CREATE_RETURN_INFO(GRAPHICS_RENDER_EXCEPTION);
}

/* ------------------------------------------------------------------ */
/* Frame path: wait, acquire, passes, commands, submit + present      */
/* ------------------------------------------------------------------ */

/**
 * @brief	Rebuild the swapchain-level objects after OUT_OF_DATE / SUBOPTIMAL
 *		(device idle first: the presentation engine is not covered by the
 *		fences). Documented creation-path exception of the frame path.
 *
 * @par Français
 *		Reconstruit la swapchain (device inactif d'abord) ; exception
 *		documentée du chemin de frame.
 */
static AbyssalReturnInfo recreateSwapchainInFrame(renderer* r)
{
	VulkanDatas* vk = &(r->vk);
	vkr_waitDeviceIdle(vk);
	int code = vkr_createSwapchainLevelObjects(vk);
	if(SWAPCHAIN_DEFERRED == code)
	{
		r->swapchainReady = 0;
		return CREATE_RETURN_INFO(RETURN_SUCCESS);
	}
	if(0 != code)
	{
		// Half-built swapchain: never render with it / swapchain incomplète : plus de rendu
		vkr_destroySwapchainLevelObjects(vk, 1);
		r->swapchainReady = 0;
		return CREATE_RETURN_INFO(vkr_stepFailureStatus(code));
	}
	r->swapchainReady = 1;
	return CREATE_RETURN_INFO(RETURN_SUCCESS);
}

AbyssalReturnInfo renderer_frame_wait(renderer* r, uint32_t* signalled_mask)
{
	VulkanDatas* vk = &(r->vk);
	uint32_t slot = 0;
	*signalled_mask = (1u << ABYSSAL_MAX_FRAMES_IN_FLIGHT) - 1u;
	if(!r->deviceReady || VK_NULL_HANDLE == vk->logicalDevice)
		return CREATE_RETURN_INFO(RETURN_SUCCESS);
	*signalled_mask = 0;
	// The fence is created signalled and re-signalled by the submit of this slot
	// La fence est créée signalée puis re-signalée par la soumission de ce créneau
	VkResult waitResult = vkWaitForFences(vk->logicalDevice, 1, &vk->inFlightFences[vk->currentFrame], VK_TRUE, UINT64_MAX);
	AbyssalReturnInfo info = mapFenceWaitResult(waitResult, "inFlight");
	if(RETURN_SUCCESS != info.code)
		return info;
	// The other slots are read without blocking: retirement progresses during skipped frames too
	// Les autres créneaux sont lus sans bloquer : le retrait progresse aussi pendant les frames ignorées
	for(slot = 0; slot < ABYSSAL_MAX_FRAMES_IN_FLIGHT; slot++)
	{
		if(slot == vk->currentFrame || VK_SUCCESS == vkGetFenceStatus(vk->logicalDevice, vk->inFlightFences[slot]))
		{
			*signalled_mask |= 1u << slot;
			submit_serials_slot_signalled(&(vk->submitSerials), slot);
		}
	}
	return info;
}

AbyssalReturnInfo renderer_frame_acquire(renderer* r, renderer_acquire_result* result)
{
	VulkanDatas* vk = &(r->vk);
	uint32_t imageIndex = 0;
	const uint32_t frame = vk->currentFrame;
	AbyssalReturnInfo waitInfo;

	memset(result, 0, sizeof(*result));
	if(!r->swapchainReady)
	{
		result->status = RENDERER_SKIP_NO_SURFACE;
		return CREATE_RETURN_INFO(RETURN_SUCCESS);
	}
	if(0 == vk->drawableExtent.width || 0 == vk->drawableExtent.height)
	{
		result->status = RENDERER_SKIP_MINIMIZED;
		return CREATE_RETURN_INFO(RETURN_SUCCESS);
	}

	/*
	 * Frame-loop order (imageCount may be <= or > ABYSSAL_MAX_FRAMES_IN_FLIGHT):
	 *  1) the fence of this slot was waited by renderer_frame_wait (its serial is complete)
	 *  2) acquire
	 *  3) wait only for the submit that rendered to this image LAST, through the fence of
	 *     the slot that made it, and only while that serial is not complete
	 *     (rendering/sync/submit_serials.h). A fence HANDLE per image would be re-submitted
	 *     meanwhile (3 images, 2 slots: the previous frame), and frames would not overlap.
	 *  4) begin the command buffer of the slot
	 *  5) (passes and commands) 6) renderer_frame_end resets the fence only
	 *     immediately before vkQueueSubmit and records the image's serial
	 */
	result->status = RENDERER_SKIP_ERROR;
	VkResult acquireResult = vkAcquireNextImageKHR(vk->logicalDevice, vk->swapChain, UINT64_MAX,
	                                               vk->imageAvailableSemaphores[frame], VK_NULL_HANDLE, &imageIndex);
	if(VK_ERROR_OUT_OF_DATE_KHR == acquireResult)
	{
		/*
		 * Acquire failed: fence stays signalled. Recreate the frame acquire
		 * semaphore so a driver-side signalled/pending binary handle cannot
		 * poison the next successful acquire on this slot.
		 */
		vkr_waitDeviceIdle(vk);
		if(0 != recreateImageAvailableSemaphore(vk, frame))
			return CREATE_RETURN_INFO(GRAPHICS_RENDER_EXCEPTION);
		result->swapchain_recreated = 1;
		AbyssalReturnInfo info = recreateSwapchainInFrame(r);
		if(RETURN_SUCCESS == info.code)
			result->status = RENDERER_SKIP_RECREATED;
		return info;
	}
	if(VK_ERROR_SURFACE_LOST_KHR == acquireResult)
	{
		// Surface loss: same sequence as SURFACE_DESTROYED (device kept), later frames skip
		// Perte de surface : même séquence que SURFACE_DESTROYED, les frames suivantes sont ignorées
		renderer_destroy_resources(r);
		return CREATE_RETURN_INFO(GRAPHICS_SURFACE_EXCEPTION);
	}
	if(VK_ERROR_DEVICE_LOST == acquireResult)
		return CREATE_RETURN_INFO(GRAPHICS_DEVICE_LOST_EXCEPTION);
	if(VK_SUCCESS != acquireResult && VK_SUBOPTIMAL_KHR != acquireResult)
	{
		fprintf(stderr, "vkAcquireNextImageKHR failed (%d)\n", (int)acquireResult);
		return CREATE_RETURN_INFO(GRAPHICS_RENDER_EXCEPTION);
	}

	/* The image may still be used by an earlier submit of the other slot. */
	const uint32_t waitSlot = (NULL != vk->imageSubmitSerials)
	                          ? submit_serials_image_wait(&(vk->submitSerials), vk->imageSubmitSerials[imageIndex])
	                          : SUBMIT_SERIALS_NO_WAIT;
	if(SUBMIT_SERIALS_NO_WAIT != waitSlot)
	{
		if(VK_NOT_READY == vkGetFenceStatus(vk->logicalDevice, vk->inFlightFences[waitSlot]))
			vk->imageWaitsBlocked++;
		VkResult waitResult = vkWaitForFences(vk->logicalDevice, 1, &vk->inFlightFences[waitSlot], VK_TRUE, UINT64_MAX);
		waitInfo = mapFenceWaitResult(waitResult, "swapchain image");
		if(RETURN_SUCCESS != waitInfo.code)
		{
			/* Acquire already signalled this slot's semaphore; drop it. */
			(void)recreateImageAvailableSemaphore(vk, frame);
			return waitInfo;
		}
		submit_serials_slot_signalled(&(vk->submitSerials), waitSlot);
	}

	// Command buffer of the frame slot: its fence was waited by renderer_frame_wait
	// Command buffer du créneau : sa fence a été attendue par renderer_frame_wait
	VkCommandBuffer cmd = vk->frameSlotCommandBuffers[frame];
	VkCommandBufferBeginInfo beginInfo = { 0 };
	beginInfo.sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO;
	beginInfo.flags = VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT;
	vkResetCommandBuffer(cmd, 0);
	if(VK_SUCCESS != vkBeginCommandBuffer(cmd, &beginInfo))
	{
		fprintf(stderr, "failed to begin command buffer!\n");
		/* Acquire succeeded but no submit will consume the semaphore. */
		(void)recreateImageAvailableSemaphore(vk, frame);
		return CREATE_RETURN_INFO(GRAPHICS_RENDER_EXCEPTION);
	}

	vk->frameAcquired = 1;
	vk->framePassOpen = 0;
	vk->frameSwapchainWritten = 0;
	vk->frameOpenPass.open = 0;
	vk->frameRecreateAfterPresent = (VK_SUBOPTIMAL_KHR == acquireResult) ? 1u : 0u;
	vk->frameImageIndex = imageIndex;
	vk->frameCommandBuffer = cmd;
	result->status = RENDERER_ACQUIRED;
	result->width_px = vk->swapChainExtent.width;
	result->height_px = vk->swapChainExtent.height;
	return CREATE_RETURN_INFO(RETURN_SUCCESS);
}

void renderer_pass_begin(renderer* r, const float clear[4])
{
	VulkanDatas* vk = &(r->vk);
	VkClearValue clearColor = { 0 };
	clearColor.color.float32[0] = clear[0];
	clearColor.color.float32[1] = clear[1];
	clearColor.color.float32[2] = clear[2];
	clearColor.color.float32[3] = clear[3];

	VkRenderPassBeginInfo renderPassInfo = { 0 };
	renderPassInfo.sType = VK_STRUCTURE_TYPE_RENDER_PASS_BEGIN_INFO;
	renderPassInfo.renderPass = vk->renderPass;
	renderPassInfo.framebuffer = vk->swapChainFramebuffers[vk->frameImageIndex];
	renderPassInfo.renderArea.extent = vk->swapChainExtent;
	renderPassInfo.clearValueCount = 1;
	renderPassInfo.pClearValues = &clearColor;
	vkCmdBeginRenderPass(vk->frameCommandBuffer, &renderPassInfo, VK_SUBPASS_CONTENTS_INLINE);
	vk->framePassOpen = 1;
	vk->frameSwapchainWritten = 1;
	vk->frameOpenPass.open = 0;

	// Whole target by default (dynamic states of every pipeline) / cible entière par défaut
	renderer_cmd_set_viewport(r, 0.0f, 0.0f, (float)vk->swapChainExtent.width, (float)vk->swapChainExtent.height);
	renderer_cmd_set_scissor(r, 0, 0, vk->swapChainExtent.width, vk->swapChainExtent.height);
}

AbyssalReturnInfo renderer_pass_begin_targets(renderer* r, const renderer_pass_targets* targets)
{
	VulkanDatas* vk = &(r->vk);
	vulkan_rendering_frame frame;
	frame.device = vk->logicalDevice;
	frame.cmd = vk->frameCommandBuffer;
	frame.swapchain_view = vk->swapChainImageViews[vk->frameImageIndex];
	frame.swapchain_format = vk->swapChainImageFormat;
	frame.swapchain_written = vk->frameSwapchainWritten;
	// A new combination of targets creates its cached objects here (creation-path exception, HOST)
	// Une nouvelle combinaison de cibles crée ses objets en cache ici (exception documentée)
	const AbyssalReturnCode code = vulkan_rendering_begin(&(vk->passCache), &frame, targets, &(vk->frameOpenPass));
	if(RETURN_SUCCESS != code)
		return CREATE_RETURN_INFO(code);
	vk->framePassOpen = 1;
	if(vulkan_rendering_uses_swapchain(targets))
		vk->frameSwapchainWritten = 1;
	renderer_cmd_set_viewport(r, 0.0f, 0.0f, (float)targets->width, (float)targets->height);
	renderer_cmd_set_scissor(r, 0, 0, targets->width, targets->height);
	return CREATE_RETURN_INFO(RETURN_SUCCESS);
}

void renderer_pass_end(renderer* r)
{
	// Application pass: sampled render targets to the shader-read layout / cibles échantillonnées en lecture shader
	vulkan_rendering_end(r->vk.frameCommandBuffer, &(r->vk.frameOpenPass));
	r->vk.framePassOpen = 0;
}

int renderer_swapchain_extent(const renderer* r, uint32_t* width, uint32_t* height)
{
	const int exists = r->swapchainReady && VK_NULL_HANDLE != r->vk.swapChain;
	*width = exists ? r->vk.swapChainExtent.width : 0u;
	*height = exists ? r->vk.swapChainExtent.height : 0u;
	return exists;
}

AbyssalReturnInfo renderer_frame_end(renderer* r, renderer_frame_result* result)
{
	VulkanDatas* vk = &(r->vk);
	const uint32_t frame = vk->currentFrame;
	const uint32_t imageIndex = vk->frameImageIndex;
	VkResult presentResult;

	result->rendered = 0;
	result->swapchain_recreated = 0;
	result->submitted = 0;
	result->slot = frame;
	if(!vk->frameAcquired)
		return CREATE_RETURN_INFO(RETURN_SUCCESS);
	vk->frameAcquired = 0;
	if(vk->framePassOpen)
		renderer_pass_end(r);
	if(VK_SUCCESS != vkEndCommandBuffer(vk->frameCommandBuffer))
	{
		fprintf(stderr, "failed to record command buffer!\n");
		/* Acquire succeeded but no submit will consume the semaphore. */
		(void)recreateImageAvailableSemaphore(vk, frame);
		return CREATE_RETURN_INFO(GRAPHICS_RENDER_EXCEPTION);
	}

	VkSubmitInfo submitInfo = { 0 };
	VkSemaphore waitSemaphores[] = { vk->imageAvailableSemaphores[frame] };
	VkPipelineStageFlags waitStages[] = { VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT };
	VkSemaphore signalSemaphores[] = { vk->renderFinishedSemaphores[imageIndex] };
	submitInfo.sType = VK_STRUCTURE_TYPE_SUBMIT_INFO;
	submitInfo.waitSemaphoreCount = 1;
	submitInfo.pWaitSemaphores = waitSemaphores;
	submitInfo.pWaitDstStageMask = waitStages;
	submitInfo.commandBufferCount = 1;
	submitInfo.pCommandBuffers = &vk->frameCommandBuffer;
	submitInfo.signalSemaphoreCount = 1;
	submitInfo.pSignalSemaphores = signalSemaphores;

	/* Overlap measurement: a submit of another slot still running when this one is issued
	   (only slots whose last serial is not known complete are polled) */
	uint32_t pendingSlots = 0;
	for(uint32_t slot = 0; slot < ABYSSAL_MAX_FRAMES_IN_FLIGHT; slot++)
	{
		if(slot == frame || submit_serials_is_complete(&(vk->submitSerials), vk->submitSerials.slot[slot]))
			continue;
		if(VK_NOT_READY == vkGetFenceStatus(vk->logicalDevice, vk->inFlightFences[slot]))
			pendingSlots++;
		else
			submit_serials_slot_signalled(&(vk->submitSerials), slot);
	}

	/* Reset only immediately before submit; on failure restore signalled. */
	vkResetFences(vk->logicalDevice, 1, &vk->inFlightFences[frame]);
	VkResult submitResult = vkQueueSubmit(vk->graphicsQueue, 1, &submitInfo, vk->inFlightFences[frame]);
	if(VK_SUCCESS != submitResult)
	{
		/*
		 * Fence was reset but never queued: leave it signalled again so the
		 * next frame cannot hang on vkWaitForFences. Acquire semaphore was
		 * not waited — recreate it.
		 */
		if(0 != vkr_recreateInFlightFenceSignaled(vk, frame))
			return CREATE_RETURN_INFO(GRAPHICS_RENDER_EXCEPTION);
		if(0 != recreateImageAvailableSemaphore(vk, frame))
			return CREATE_RETURN_INFO(GRAPHICS_RENDER_EXCEPTION);
		if(VK_ERROR_DEVICE_LOST == submitResult)
			return CREATE_RETURN_INFO(GRAPHICS_DEVICE_LOST_EXCEPTION);
		fprintf(stderr, "failed to submit draw command buffer!\n");
		return CREATE_RETURN_INFO(GRAPHICS_RENDER_EXCEPTION);
	}
	// The image is used by this submit until its serial completes / l'image appartient à cette soumission
	const uint64_t serial = submit_serials_submit(&(vk->submitSerials), frame);
	if(NULL != vk->imageSubmitSerials && imageIndex < vk->swapChainImagesCount)
		vk->imageSubmitSerials[imageIndex] = serial;

	VkPresentInfoKHR presentInfo = { 0 };
	VkSwapchainKHR swapChains[] = { vk->swapChain };
	presentInfo.sType = VK_STRUCTURE_TYPE_PRESENT_INFO_KHR;
	presentInfo.waitSemaphoreCount = 1;
	presentInfo.pWaitSemaphores = signalSemaphores;
	presentInfo.swapchainCount = 1;
	presentInfo.pSwapchains = swapChains;
	presentInfo.pImageIndices = &imageIndex;
	presentResult = vkQueuePresentKHR(vk->presentationQueue, &presentInfo);

	result->rendered = 1;
	result->submitted = 1;
	vk->frameSubmits++;
	if(0u < pendingSlots)
		vk->overlappedSubmits++;
	vk->currentFrame = (frame + 1) % ABYSSAL_MAX_FRAMES_IN_FLIGHT;

	if(VK_ERROR_OUT_OF_DATE_KHR == presentResult || VK_SUBOPTIMAL_KHR == presentResult || vk->frameRecreateAfterPresent)
	{
		vk->frameRecreateAfterPresent = 0;
		result->swapchain_recreated = 1;
		return recreateSwapchainInFrame(r);
	}
	if(VK_ERROR_SURFACE_LOST_KHR == presentResult)
	{
		renderer_destroy_resources(r);
		return CREATE_RETURN_INFO(GRAPHICS_SURFACE_EXCEPTION);
	}
	if(VK_ERROR_DEVICE_LOST == presentResult)
		return CREATE_RETURN_INFO(GRAPHICS_DEVICE_LOST_EXCEPTION);
	if(VK_SUCCESS != presentResult)
	{
		fprintf(stderr, "vkQueuePresentKHR failed (%d)\n", (int)presentResult);
		return CREATE_RETURN_INFO(GRAPHICS_RENDER_EXCEPTION);
	}
	return CREATE_RETURN_INFO(RETURN_SUCCESS);
}
