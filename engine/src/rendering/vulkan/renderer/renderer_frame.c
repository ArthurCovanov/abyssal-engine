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

/* ------------------------------------------------------------------ */
/* Frame-path error policy (Mission 0005)                             */
/* docs/design/frame-error-policy.md: never abort, never hang, never  */
/* present a fake frame, an acquired image is always released, LOST   */
/* is sticky, completion only advances on a confirmed VK_SUCCESS.      */
/* ------------------------------------------------------------------ */

#ifdef ABYSSAL_TEST_HOOKS
/** TEST ONLY (ABYSSAL_TEST_HOOKS builds): consume one armed fault at point (1 = inject). / consomme une faute injectée. */
int vkr_takeFault(VulkanDatas *vulkanDatas, renderer_test_fault point)
{
	if((uint32_t)point >= (uint32_t)RENDERER_FAULT_COUNT || 0u == vulkanDatas->testFaults[point])
		return 0;
	vulkanDatas->testFaults[point]--;
	return 1;
}
#endif

/**
 * @brief	Enter the sticky LOST state (logged once): every later frame call
 *		returns GRAPHICS_DEVICE_LOST_EXCEPTION promptly; the host decides
 *		(shut the engine down and restart it, or exit).
 * @par Français
 *		État PERDU, définitif : les appels de frame suivants renvoient
 *		GRAPHICS_DEVICE_LOST_EXCEPTION ; l'hôte décide.
 */
AbyssalReturnInfo vkr_markLost(VulkanDatas *vulkanDatas, const char *why)
{
	if(!vulkanDatas->deviceLost)
		fprintf(stderr, "Vulkan renderer LOST: %s. Every later frame returns GRAPHICS_DEVICE_LOST_EXCEPTION.\n", why);
	vulkanDatas->deviceLost = 1;
	return CREATE_RETURN_INFO(GRAPHICS_DEVICE_LOST_EXCEPTION);
}

/**
 * @brief	Count one frame failure; renderer_lost_failures consecutive ones
 *		(engine tuning, default 3) make the renderer LOST.
 * @return	code, or GRAPHICS_DEVICE_LOST_EXCEPTION when the limit is reached.
 */
AbyssalReturnInfo vkr_noteFailure(VulkanDatas *vulkanDatas, AbyssalReturnCode code)
{
	uint32_t limit = (NULL != vulkanDatas->tuning) ? vulkanDatas->tuning->renderer_lost_failures : 3u;
	if(0u == limit)
		limit = 1u;
	vulkanDatas->consecutiveFailures++;
	if(vulkanDatas->consecutiveFailures >= limit)
		return vkr_markLost(vulkanDatas, "too many consecutive frame failures");
	return CREATE_RETURN_INFO(code);
}

/** Fence wait bound of the frame path (engine tuning, default 2 s). */
static uint64_t frameWaitTimeout(const VulkanDatas *vulkanDatas)
{
	return vkr_frameWaitTimeout(vulkanDatas);
}

/** Acquire bound (engine tuning, default 2 s). */
static uint64_t acquireTimeout(const VulkanDatas *vulkanDatas)
{
	return (NULL != vulkanDatas->tuning && 0u != vulkanDatas->tuning->acquire_timeout_ns)
	       ? vulkanDatas->tuning->acquire_timeout_ns : 2000000000ull;
}

/**
 * @brief	Map a frame-path fence wait result: VK_SUCCESS only is completion;
 *		DEVICE_LOST makes the renderer LOST; VK_TIMEOUT and the other errors
 *		are counted frame failures.
 */
static AbyssalReturnInfo mapFenceWaitResult(VulkanDatas *vulkanDatas, VkResult waitResult, const char *what)
{
	if(VK_SUCCESS == waitResult)
		return CREATE_RETURN_INFO(RETURN_SUCCESS);
	if(VK_ERROR_DEVICE_LOST == waitResult)
		return vkr_markLost(vulkanDatas, "fence wait returned VK_ERROR_DEVICE_LOST");
	if(VK_TIMEOUT == waitResult)
		fprintf(stderr, "vkWaitForFences(%s): GPU not done within the frame wait bound, frame skipped.\n", what);
	else
		fprintf(stderr, "vkWaitForFences(%s) failed (%d)\n", what, (int)waitResult);
	return vkr_noteFailure(vulkanDatas, GRAPHICS_RENDER_EXCEPTION);
}

/** Poll a fence without blocking: 1 only on VK_SUCCESS; DEVICE_LOST marks the renderer LOST. */
static int fenceSignalled(VulkanDatas *vulkanDatas, VkFence fence)
{
	const VkResult status = vkGetFenceStatus(vulkanDatas->logicalDevice, fence);
	if(VK_ERROR_DEVICE_LOST == status)
		(void)vkr_markLost(vulkanDatas, "vkGetFenceStatus returned VK_ERROR_DEVICE_LOST");
	return VK_SUCCESS == status;
}

/* ------------------------------------------------------------------ */
/* Frame path: wait, acquire, passes, commands, submit + present      */
/* ------------------------------------------------------------------ */

/**
 * @brief	Rebuild the swapchain-level objects on a device already confirmed
 *		idle (vkr_waitDeviceIdle returned VK_SUCCESS). Documented
 *		creation-path exception of the frame path.
 *
 * @details vkr_createSwapchainLevelObjects destroys the old swapchain after
 *          any create attempt (it is retired even by a failed create), which
 *          also releases an image acquired on it. On failure the leftovers are
 *          destroyed (valid: the device is idle), the renderer has no
 *          swapchain, the failure is counted and the next acquire retries the
 *          recreation (swapchainRetry): a recreation that keeps failing ends in
 *          LOST, never in a silent skip loop.
 * @par Français
 *		Reconstruit la swapchain sur un device inactif confirmé ; échec :
 *		restes détruits, échec compté, nouvel essai à la prochaine acquisition.
 */
static AbyssalReturnInfo rebuildSwapchainOnIdleDevice(renderer* r)
{
	VulkanDatas* vk = &(r->vk);
	int code = vkr_createSwapchainLevelObjects(vk);
	if(SWAPCHAIN_DEFERRED == code)
	{
		r->swapchainReady = 0;
		vk->swapchainRetry = 0; // rebuilt by the next non-zero resize / reconstruite au prochain redimensionnement
		return CREATE_RETURN_INFO(RETURN_SUCCESS);
	}
	if(0 != code)
	{
		// Half-built or no swapchain: never render with it / swapchain incomplète : plus de rendu
		vkr_destroySwapchainLevelObjects(vk, 1);
		r->swapchainReady = 0;
		vk->swapchainRetry = 1;
		return vkr_noteFailure(vk, vkr_stepFailureStatus(code));
	}
	r->swapchainReady = 1;
	vk->swapchainRetry = 0;
	return CREATE_RETURN_INFO(RETURN_SUCCESS);
}

/**
 * @brief	Rebuild the swapchain-level objects after OUT_OF_DATE / SUBOPTIMAL
 *		(bounded device idle first: the presentation engine is not covered
 *		by the fences). No image is held by the caller.
 *
 * @par Français
 *		Reconstruit la swapchain (attente bornée du device d'abord).
 */
static AbyssalReturnInfo recreateSwapchainInFrame(renderer* r)
{
	VulkanDatas* vk = &(r->vk);
	// Only on a confirmed idle device; a timeout made the renderer LOST / seulement sur un device inactif confirmé
	if(VK_SUCCESS != vkr_waitDeviceIdle(vk))
		return vk->deviceLost ? CREATE_RETURN_INFO(GRAPHICS_DEVICE_LOST_EXCEPTION)
		                      : vkr_noteFailure(vk, GRAPHICS_RENDER_EXCEPTION);
	return rebuildSwapchainOnIdleDevice(r);
}

/**
 * @brief	Release an image that is acquired, or may still be acquired, and
 *		will not be presented (record, submit or present-queueing failure).
 *
 * @details Steps, each one bounded:
 *          1. drain (record / submit failures only, drain != 0): an empty
 *             batch waits the acquire semaphore (no command, no signal:
 *             nothing is presented, never a fake frame) and signals the
 *             release fence. The semaphore is never destroyed with a pending
 *             signal. If even this submit fails, the renderer is LOST.
 *          2. vkr_waitDeviceIdle: bounded wait of every fence (release fence
 *             included), then the device idle. Not confirmed within
 *             frame_wait_timeout_ns: the renderer is LOST and nothing still
 *             in flight is destroyed or submitted.
 *          3. the swapchain is rebuilt on the idle device: the old swapchain
 *             is destroyed with the acquired, never-presented image (valid
 *             without VK_EXT_swapchain_maintenance1) and the per-image
 *             semaphores are recreated (a render-finished semaphore left
 *             signalled by a present that was not queued is destroyed here).
 * @return	RETURN_SUCCESS (image released, swapchain rebuilt), the counted
 *		status of a failed rebuild (image released anyway), or
 *		GRAPHICS_DEVICE_LOST_EXCEPTION.
 * @par Français
 *		Libère une image acquise non présentée : lot vide qui consomme le
 *		sémaphore (rien n'est présenté), attente bornée, puis recréation de
 *		la swapchain. Échec ou délai dépassé : renderer perdu.
 */
static AbyssalReturnInfo releaseAcquiredImage(renderer* r, uint32_t frame, int drain, int* recreated)
{
	VulkanDatas* vk = &(r->vk);
	vk->frameAcquired = 0;
	vk->framePassOpen = 0;
	if(drain)
	{
		VkSubmitInfo batch = { 0 };
		const VkPipelineStageFlags waitStage = VK_PIPELINE_STAGE_ALL_COMMANDS_BIT;
		batch.sType = VK_STRUCTURE_TYPE_SUBMIT_INFO;
		batch.waitSemaphoreCount = 1;
		batch.pWaitSemaphores = &(vk->imageAvailableSemaphores[frame]);
		batch.pWaitDstStageMask = &waitStage;
		if(vk->releasePending || VK_NULL_HANDLE == vk->releaseFence)
			return vkr_markLost(vk, "the acquired image could not be released (release fence unavailable)");
		const VkResult drained = vkQueueSubmit(vk->graphicsQueue, 1, &batch, vk->releaseFence);
		if(VK_SUCCESS != drained)
			return vkr_markLost(vk, "the acquired image could not be released (empty submit failed)");
		vk->releasePending = 1;
	}
	if(VK_SUCCESS != vkr_waitDeviceIdle(vk))
		return vkr_markLost(vk, "the acquired image could not be released within the frame wait bound");
	*recreated = 1;
	return rebuildSwapchainOnIdleDevice(r);
}

/**
 * @brief	SURFACE_LOST seen by the frame path: same sequence as SURFACE_DESTROYED
 *		(device kept, later frames skip until SURFACE_CREATED), but only on a
 *		device confirmed idle within the bound; otherwise LOST and nothing
 *		in flight is destroyed here (left to the shutdown).
 */
static AbyssalReturnInfo surfaceLostInFrame(renderer* r)
{
	VulkanDatas* vk = &(r->vk);
	vk->frameAcquired = 0;
	vk->framePassOpen = 0;
	if(VK_SUCCESS != vkr_waitDeviceIdle(vk))
		return vk->deviceLost ? CREATE_RETURN_INFO(GRAPHICS_DEVICE_LOST_EXCEPTION)
		                      : vkr_noteFailure(vk, GRAPHICS_RENDER_EXCEPTION);
	renderer_destroy_resources(r);
	return CREATE_RETURN_INFO(GRAPHICS_SURFACE_EXCEPTION);
}

/** Frame failure after an image was acquired: release it, then count the failure once. */
static AbyssalReturnInfo failAcquiredFrame(renderer* r, uint32_t frame, int drain, int* recreated, AbyssalReturnInfo failure)
{
	const AbyssalReturnInfo released = releaseAcquiredImage(r, frame, drain, recreated);
	if(RETURN_SUCCESS != released.code)
		return released; // LOST, or the rebuild failure (already counted) / perdu, ou échec déjà compté
	return (RETURN_SUCCESS == failure.code) ? vkr_noteFailure(&(r->vk), GRAPHICS_RENDER_EXCEPTION) : failure;
}

AbyssalReturnInfo renderer_frame_wait(renderer* r, uint32_t* signalled_mask)
{
	VulkanDatas* vk = &(r->vk);
	uint32_t slot = 0;
	*signalled_mask = (1u << ABYSSAL_MAX_FRAMES_IN_FLIGHT) - 1u;
	if(!r->deviceReady || VK_NULL_HANDLE == vk->logicalDevice)
		return CREATE_RETURN_INFO(RETURN_SUCCESS);
	*signalled_mask = 0;
	// LOST: nothing completes any more, answer at once / perdu : réponse immédiate
	if(vk->deviceLost)
		return CREATE_RETURN_INFO(GRAPHICS_DEVICE_LOST_EXCEPTION);
	// The fence is created signalled and re-signalled by the submit of this slot; the wait is bounded
	// La fence est créée signalée puis re-signalée par la soumission de ce créneau ; attente bornée
	VkResult waitResult = vkr_takeFault(vk, RENDERER_FAULT_FENCE_TIMEOUT)
	                      ? VK_TIMEOUT
	                      : vkWaitForFences(vk->logicalDevice, 1, &vk->inFlightFences[vk->currentFrame], VK_TRUE, frameWaitTimeout(vk));
	AbyssalReturnInfo info = mapFenceWaitResult(vk, waitResult, "inFlight");
	vk->slotReady = (RETURN_SUCCESS == info.code) ? 1u : 0u;
	if(RETURN_SUCCESS != info.code)
		return info;
	// The other slots are read without blocking (VK_SUCCESS only): retirement progresses during skipped frames too
	// Les autres créneaux sont lus sans bloquer (VK_SUCCESS seulement)
	for(slot = 0; slot < ABYSSAL_MAX_FRAMES_IN_FLIGHT; slot++)
	{
		if(slot == vk->currentFrame || fenceSignalled(vk, vk->inFlightFences[slot]))
		{
			*signalled_mask |= 1u << slot;
			submit_serials_slot_signalled(&(vk->submitSerials), slot);
		}
	}
	if(vk->deviceLost)
	{
		*signalled_mask = 0;
		return CREATE_RETURN_INFO(GRAPHICS_DEVICE_LOST_EXCEPTION);
	}
	return info;
}

AbyssalReturnInfo renderer_frame_acquire(renderer* r, renderer_acquire_result* result)
{
	VulkanDatas* vk = &(r->vk);
	uint32_t imageIndex = 0;
	const uint32_t frame = vk->currentFrame;
	AbyssalReturnInfo waitInfo;
	int recreated = 0;

	memset(result, 0, sizeof(*result));
	if(vk->deviceLost)
	{
		result->status = RENDERER_SKIP_ERROR;
		return CREATE_RETURN_INFO(GRAPHICS_DEVICE_LOST_EXCEPTION);
	}
	if(0 == vk->drawableExtent.width || 0 == vk->drawableExtent.height)
	{
		result->status = r->swapchainReady ? RENDERER_SKIP_MINIMIZED : RENDERER_SKIP_NO_SURFACE;
		return CREATE_RETURN_INFO(RETURN_SUCCESS);
	}
	if(!r->swapchainReady)
	{
		// A failed frame-path recreation is retried here, each failure counted (ends in LOST, never a silent loop)
		// Une recréation en échec est retentée ici, chaque échec compté
		if(vk->swapchainRetry && VK_NULL_HANDLE != vk->surface)
		{
			result->status = RENDERER_SKIP_ERROR;
			result->swapchain_recreated = 1;
			AbyssalReturnInfo info = recreateSwapchainInFrame(r);
			if(RETURN_SUCCESS == info.code)
				result->status = r->swapchainReady ? RENDERER_SKIP_RECREATED : RENDERER_SKIP_NO_SURFACE;
			return info;
		}
		result->status = RENDERER_SKIP_NO_SURFACE;
		return CREATE_RETURN_INFO(RETURN_SUCCESS);
	}
	// The slot fence was not confirmed (renderer_frame_wait reported it): its command buffer may
	// still be in flight, nothing is acquired / fence du créneau non confirmée : rien n'est acquis
	if(!vk->slotReady)
	{
		result->status = RENDERER_SKIP_ERROR;
		return CREATE_RETURN_INFO(RETURN_SUCCESS);
	}

	/*
	 * Frame-loop order (imageCount may be <= or > ABYSSAL_MAX_FRAMES_IN_FLIGHT):
	 *  1) the fence of this slot was waited by renderer_frame_wait (its serial is complete)
	 *  2) acquire (bounded wait)
	 *  3) wait only for the submit that rendered to this image LAST, through the fence of
	 *     the slot that made it, and only while that serial is not complete
	 *     (rendering/sync/submit_serials.h). A fence HANDLE per image would be re-submitted
	 *     meanwhile (3 images, 2 slots: the previous frame), and frames would not overlap.
	 *  4) begin the command buffer of the slot
	 *  5) (passes and commands) 6) renderer_frame_end resets the fence only
	 *     immediately before vkQueueSubmit and records the image's serial
	 */
	result->status = RENDERER_SKIP_ERROR;
	VkResult acquireResult = vkr_takeFault(vk, RENDERER_FAULT_ACQUIRE_TIMEOUT)
	                         ? VK_TIMEOUT
	                         : vkAcquireNextImageKHR(vk->logicalDevice, vk->swapChain, acquireTimeout(vk),
	                                                 vk->imageAvailableSemaphores[frame], VK_NULL_HANDLE, &imageIndex);
	if(VK_TIMEOUT == acquireResult || VK_NOT_READY == acquireResult)
	{
		// No image, semaphore untouched: frame skipped, not a frame failure (occluded window...), but
		// renderer_lost_acquire_timeouts in a row (default 15) make the renderer LOST: never a silent skip loop
		// Pas d'image : frame ignorée ; trop d'échecs consécutifs : renderer perdu
		const uint32_t limit = (NULL != vk->tuning && 0u != vk->tuning->renderer_lost_acquire_timeouts)
		                       ? vk->tuning->renderer_lost_acquire_timeouts : 15u;
		vk->acquireTimeouts++;
		fprintf(stderr, "vkAcquireNextImageKHR: no image within the acquire bound, frame skipped (%u in a row).\n",
		        (unsigned)vk->acquireTimeouts);
		if(vk->acquireTimeouts >= limit)
			return vkr_markLost(vk, "no swapchain image within the acquire bound for too many consecutive frames");
		return CREATE_RETURN_INFO(GRAPHICS_RENDER_EXCEPTION);
	}
	vk->acquireTimeouts = 0;
	if(VK_ERROR_OUT_OF_DATE_KHR == acquireResult)
	{
		/*
		 * Acquire failed: fence stays signalled, the semaphore was not signalled (no pending
		 * operation). Bounded device idle first (checked), then a fresh semaphore and the swapchain.
		 */
		if(VK_SUCCESS != vkr_waitDeviceIdle(vk))
			return vk->deviceLost ? CREATE_RETURN_INFO(GRAPHICS_DEVICE_LOST_EXCEPTION)
			                      : vkr_noteFailure(vk, GRAPHICS_RENDER_EXCEPTION);
		// A NULL acquire semaphore would make every later acquire invalid / sans sémaphore, plus d'acquisition
		if(0 != recreateImageAvailableSemaphore(vk, frame))
			return vkr_markLost(vk, "the image-available semaphore could not be recreated");
		result->swapchain_recreated = 1;
		AbyssalReturnInfo info = rebuildSwapchainOnIdleDevice(r);
		if(RETURN_SUCCESS == info.code)
			result->status = RENDERER_SKIP_RECREATED;
		return info;
	}
	if(VK_ERROR_SURFACE_LOST_KHR == acquireResult)
	{
		// Surface loss: same sequence as SURFACE_DESTROYED (device kept), later frames skip
		// Perte de surface : même séquence que SURFACE_DESTROYED, les frames suivantes sont ignorées
		return surfaceLostInFrame(r);
	}
	if(VK_ERROR_DEVICE_LOST == acquireResult)
		return vkr_markLost(vk, "vkAcquireNextImageKHR returned VK_ERROR_DEVICE_LOST");
	if(VK_SUCCESS != acquireResult && VK_SUBOPTIMAL_KHR != acquireResult)
	{
		fprintf(stderr, "vkAcquireNextImageKHR failed (%d)\n", (int)acquireResult);
		return vkr_noteFailure(vk, GRAPHICS_RENDER_EXCEPTION);
	}

	/* The image may still be used by an earlier submit of the other slot (bounded wait). */
	const uint32_t waitSlot = (NULL != vk->imageSubmitSerials)
	                          ? submit_serials_image_wait(&(vk->submitSerials), vk->imageSubmitSerials[imageIndex])
	                          : SUBMIT_SERIALS_NO_WAIT;
	const int forcedImageTimeout = vkr_takeFault(vk, RENDERER_FAULT_IMAGE_FENCE_TIMEOUT);
	if(forcedImageTimeout || SUBMIT_SERIALS_NO_WAIT != waitSlot)
	{
		VkResult waitResult = VK_TIMEOUT;
		if(!forcedImageTimeout)
		{
			if(VK_NOT_READY == vkGetFenceStatus(vk->logicalDevice, vk->inFlightFences[waitSlot]))
				vk->imageWaitsBlocked++;
			waitResult = vkWaitForFences(vk->logicalDevice, 1, &vk->inFlightFences[waitSlot], VK_TRUE, frameWaitTimeout(vk));
		}
		waitInfo = mapFenceWaitResult(vk, waitResult, "swapchain image"); // counted, or LOST
		if(RETURN_SUCCESS != waitInfo.code)
		{
			/* Acquire signalled this slot's semaphore: release the image within the bound (never an unbounded
			   wait after this timeout, never destroy a pending semaphore); not released in time: LOST. */
			if(vk->deviceLost)
				return waitInfo;
			AbyssalReturnInfo released = releaseAcquiredImage(r, frame, 1, &recreated);
			result->swapchain_recreated = (uint8_t)recreated;
			return (RETURN_SUCCESS != released.code) ? released : waitInfo;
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
	const VkResult beginResult = vkr_takeFault(vk, RENDERER_FAULT_BEGIN) ? VK_ERROR_OUT_OF_HOST_MEMORY
	                                                                       : vkBeginCommandBuffer(cmd, &beginInfo);
	if(VK_SUCCESS != beginResult)
	{
		fprintf(stderr, "failed to begin command buffer!\n");
		/* Acquire succeeded but no submit will consume the semaphore: release the image. */
		AbyssalReturnInfo failed = failAcquiredFrame(r, frame, 1, &recreated, CREATE_RETURN_INFO(RETURN_SUCCESS));
		result->swapchain_recreated = (uint8_t)recreated;
		return failed;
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
	int recreated = 0;

	result->rendered = 0;
	result->swapchain_recreated = 0;
	result->submitted = 0;
	result->slot = frame;
	if(!vk->frameAcquired)
		return CREATE_RETURN_INFO(RETURN_SUCCESS);
	vk->frameAcquired = 0;
	if(vk->framePassOpen)
		renderer_pass_end(r);
	const VkResult endResult = vkr_takeFault(vk, RENDERER_FAULT_END) ? VK_ERROR_OUT_OF_HOST_MEMORY
	                                                                   : vkEndCommandBuffer(vk->frameCommandBuffer);
	if(VK_SUCCESS != endResult)
	{
		fprintf(stderr, "failed to record command buffer!\n");
		/* Acquire succeeded but no submit will consume the semaphore: release the image (frame skipped). */
		AbyssalReturnInfo failed = failAcquiredFrame(r, frame, 1, &recreated, CREATE_RETURN_INFO(RETURN_SUCCESS));
		result->swapchain_recreated = (uint8_t)recreated;
		return failed;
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
	   (only slots whose last serial is not known complete are polled; VK_SUCCESS only completes) */
	uint32_t pendingSlots = 0;
	for(uint32_t slot = 0; slot < ABYSSAL_MAX_FRAMES_IN_FLIGHT; slot++)
	{
		if(slot == frame || submit_serials_is_complete(&(vk->submitSerials), vk->submitSerials.slot[slot]))
			continue;
		if(fenceSignalled(vk, vk->inFlightFences[slot]))
			submit_serials_slot_signalled(&(vk->submitSerials), slot);
		else
			pendingSlots++;
	}

	/* Reset only immediately before submit; on failure restore signalled. */
	vkResetFences(vk->logicalDevice, 1, &vk->inFlightFences[frame]);
	VkResult submitResult = VK_SUCCESS;
	if(vkr_takeFault(vk, RENDERER_FAULT_SUBMIT))
		submitResult = VK_ERROR_OUT_OF_DEVICE_MEMORY;
	else if(vkr_takeFault(vk, RENDERER_FAULT_SUBMIT_DEVICE_LOST))
		submitResult = VK_ERROR_DEVICE_LOST;
	else
		submitResult = vkQueueSubmit(vk->graphicsQueue, 1, &submitInfo, vk->inFlightFences[frame]);
	if(VK_SUCCESS != submitResult)
	{
		/*
		 * Fence was reset but never queued: leave it signalled again so the next frame cannot
		 * wait on it forever. A failed vkQueueSubmit leaves the semaphores unaffected: the acquire
		 * semaphore still holds its signal, released by an empty batch (+ swapchain recreation).
		 */
		if(0 != vkr_recreateInFlightFenceSignaled(vk, frame))
			return vkr_markLost(vk, "the frame fence could not be recreated after a failed submit");
		if(VK_ERROR_DEVICE_LOST == submitResult)
			return vkr_markLost(vk, "vkQueueSubmit returned VK_ERROR_DEVICE_LOST");
		fprintf(stderr, "failed to submit draw command buffer (%d)!\n", (int)submitResult);
		AbyssalReturnInfo failed = failAcquiredFrame(r, frame, 1, &recreated, CREATE_RETURN_INFO(RETURN_SUCCESS));
		result->swapchain_recreated = (uint8_t)recreated;
		return failed;
	}
	/*
	 * The submit succeeded: its bookkeeping is complete BEFORE the present, whatever the present
	 * returns (the slot fence is pending on this submit, the image's serial is this submit's, the
	 * next frame uses the next slot). A failed present only decides the swapchain/semaphore handling.
	 * La soumission a réussi : son suivi est complet avant la présentation, quel qu'en soit le résultat.
	 */
	const uint64_t serial = submit_serials_submit(&(vk->submitSerials), frame);
	if(NULL != vk->imageSubmitSerials && imageIndex < vk->swapChainImagesCount)
		vk->imageSubmitSerials[imageIndex] = serial;
	result->rendered = 1;
	result->submitted = 1;
	vk->frameSubmits++;
	if(0u < pendingSlots)
		vk->overlappedSubmits++;
	vk->currentFrame = (frame + 1) % ABYSSAL_MAX_FRAMES_IN_FLIGHT;
	vk->slotReady = 0; // the next slot's fence is waited by the next renderer_frame_wait

	VkPresentInfoKHR presentInfo = { 0 };
	VkSwapchainKHR swapChains[] = { vk->swapChain };
	presentInfo.sType = VK_STRUCTURE_TYPE_PRESENT_INFO_KHR;
	presentInfo.waitSemaphoreCount = 1;
	presentInfo.pWaitSemaphores = signalSemaphores;
	presentInfo.swapchainCount = 1;
	presentInfo.pSwapchains = swapChains;
	presentInfo.pImageIndices = &imageIndex;
	// Fault point: the request is not queued at all (call skipped) / requête non mise en file
	presentResult = vkr_takeFault(vk, RENDERER_FAULT_PRESENT) ? VK_ERROR_OUT_OF_HOST_MEMORY
	                                                          : vkQueuePresentKHR(vk->presentationQueue, &presentInfo);

	// OUT_OF_DATE and SURFACE_LOST requests are still queued (their semaphore wait executes)
	// Les requêtes OUT_OF_DATE et SURFACE_LOST restent en file (l'attente du sémaphore s'exécute)
	if(VK_ERROR_OUT_OF_DATE_KHR == presentResult || VK_SUBOPTIMAL_KHR == presentResult || vk->frameRecreateAfterPresent)
	{
		vk->frameRecreateAfterPresent = 0;
		vk->consecutiveFailures = 0;
		result->swapchain_recreated = 1;
		return recreateSwapchainInFrame(r);
	}
	if(VK_ERROR_SURFACE_LOST_KHR == presentResult)
	{
		return surfaceLostInFrame(r);
	}
	if(VK_ERROR_DEVICE_LOST == presentResult)
		return vkr_markLost(vk, "vkQueuePresentKHR returned VK_ERROR_DEVICE_LOST");
	if(VK_SUCCESS != presentResult)
	{
		/*
		 * Any other error (OUT_OF_HOST/DEVICE_MEMORY...) may be returned before the request is queued:
		 * the image may still be acquired and renderFinishedSemaphores[image] may stay signalled (the
		 * next submit on it would signal a signalled binary semaphore). Bounded device idle, then the
		 * swapchain and its per-image semaphores are rebuilt (image released, semaphores fresh); not
		 * confirmed within the bound: LOST.
		 * Erreur autre : requête peut-être pas en file ; attente bornée puis swapchain et sémaphores recréés.
		 */
		fprintf(stderr, "vkQueuePresentKHR failed (%d): swapchain rebuilt\n", (int)presentResult);
		AbyssalReturnInfo failed = failAcquiredFrame(r, frame, 0, &recreated, CREATE_RETURN_INFO(RETURN_SUCCESS));
		result->swapchain_recreated = (uint8_t)recreated;
		return failed;
	}
	vk->consecutiveFailures = 0;
	return CREATE_RETURN_INFO(RETURN_SUCCESS);
}
