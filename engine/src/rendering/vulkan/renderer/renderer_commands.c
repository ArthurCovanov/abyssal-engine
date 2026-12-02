/**
 * @file    renderer_commands.c
 * @brief   Command recording entry points (bind, push constants, viewport/scissor, draw), buffers and uploads, GPU memory counters.
 *
 * @details Part of the Vulkan renderer split out of vulkan_renderer.c
 *          (Mission 0005); shared declarations in renderer_internal.h.
 *
 * @par Français
 *          Enregistrement des commandes, buffers et transferts, compteurs mémoire GPU.
 *
 * @note    Abyssal Engine
 */
#include "rendering/vulkan/renderer/renderer_internal.h"

void renderer_get_pass_cache_counters(const renderer* r, renderer_pass_cache_counters* counters)
{
	memset(counters, 0, sizeof(*counters));
	counters->render_passes = r->vk.passCache.pass_count;
	counters->framebuffers = r->vk.passCache.framebuffer_count;
	counters->render_passes_created = r->vk.passCache.passes_created;
	counters->framebuffers_created = r->vk.passCache.framebuffers_created;
}

void renderer_cmd_bind_pipeline(renderer* r, const renderer_pipeline* pipeline)
{
	vkCmdBindPipeline(r->vk.frameCommandBuffer, VK_PIPELINE_BIND_POINT_GRAPHICS, pipeline->gpu.pipeline);
}

void renderer_cmd_push_constants(renderer* r, const renderer_pipeline* pipeline, uint32_t stage_flags,
                                 uint32_t offset, uint32_t size, const void* data)
{
	vkCmdPushConstants(r->vk.frameCommandBuffer, pipeline->gpu.layout.layout, vulkan_shader_stage_flags(stage_flags),
	                   offset, size, data);
}

void renderer_cmd_set_viewport(renderer* r, float x, float y, float width, float height)
{
	VkViewport viewport = { 0 };
	viewport.x = x;
	viewport.y = y;
	viewport.width = width;
	viewport.height = height;
	viewport.minDepth = 0.0f;
	viewport.maxDepth = 1.0f;
	vkCmdSetViewport(r->vk.frameCommandBuffer, 0, 1, &viewport);
}

void renderer_cmd_set_scissor(renderer* r, int32_t x, int32_t y, uint32_t width, uint32_t height)
{
	VkRect2D scissor = { 0 };
	scissor.offset.x = x;
	scissor.offset.y = y;
	scissor.extent.width = width;
	scissor.extent.height = height;
	vkCmdSetScissor(r->vk.frameCommandBuffer, 0, 1, &scissor);
}

void renderer_cmd_draw(renderer* r, uint32_t vertex_count, uint32_t instance_count,
                       uint32_t first_vertex, uint32_t first_instance)
{
	vkCmdDraw(r->vk.frameCommandBuffer, vertex_count, instance_count, first_vertex, first_instance);
}

/* ------------------------------------------------------------------ */
/* Buffers (engine API v11)                                            */
/* ------------------------------------------------------------------ */

size_t renderer_buffer_size(void)
{
	return sizeof(struct renderer_buffer);
}

int renderer_has_device(const renderer* r)
{
	return r->deviceReady;
}

uint32_t renderer_frame_slot(const renderer* r)
{
	return r->vk.currentFrame;
}

AbyssalReturnInfo renderer_buffer_prepare(renderer* r, renderer_buffer* buffer, const renderer_buffer_desc* desc,
                                          uint64_t* logical_bytes)
{
	if(!r->deviceReady || VK_NULL_HANDLE == r->vk.logicalDevice)
		return CREATE_RETURN_INFO(ENGINE_STATE_EXCEPTION);
	return CREATE_RETURN_INFO(vulkan_buffer_prepare(r->vk.logicalDevice, buffer, desc, r->vk.bufferCopyAlignment, logical_bytes));
}

AbyssalReturnInfo renderer_buffer_bind_memory(renderer* r, renderer_buffer* buffer)
{
	return CREATE_RETURN_INFO(vulkan_buffer_bind(r->vk.logicalDevice, &(r->vk.gpuMemory), buffer));
}

void renderer_release_buffer(renderer* r, renderer_buffer* buffer)
{
	// No wait: the engine releases it once its serial is complete / pas d'attente
	// Abandoned device: host part only (allocator metadata) / device abandonné : partie hôte seulement
	if(VK_NULL_HANDLE != r->vk.logicalDevice)
		vulkan_buffer_release(vulkan_destroy_device(&(r->vk)), &(r->vk.gpuMemory), buffer);
}

void* renderer_buffer_mapped(const renderer_buffer* buffer, uint32_t copy)
{
	return vulkan_buffer_mapped(buffer, copy);
}

void renderer_get_gpu_memory_counters(const renderer* r, renderer_gpu_memory_counters* counters)
{
	const gpu_allocator* allocator = &(r->vk.gpuMemory.allocator);
	uint32_t category = 0;
	memset(counters, 0, sizeof(*counters));
	if(VK_NULL_HANDLE == r->vk.gpuMemory.device)
		return;
	counters->driver_allocations = allocator->driver_allocations;
	counters->device_allocations = allocator->device_allocations;
	counters->allocation_limit = allocator->properties.max_allocation_count;
	counters->unified = allocator->unified;
	for(category = 0; category < GPU_CATEGORY_COUNT && category < 2u; category++)
	{
		counters->committed[category] = allocator->physical[category].committed;
		counters->committed_peak[category] = allocator->physical[category].committed_peak;
		counters->used[category] = allocator->physical[category].used;
		counters->used_peak[category] = allocator->physical[category].used_peak;
		counters->blocks[category] = allocator->physical[category].block_count;
		counters->dedicated[category] = allocator->physical[category].dedicated_count;
	}
}

#ifdef ABYSSAL_TEST_HOOKS
void renderer_test_inject_fault(renderer* r, renderer_test_fault point, uint32_t count)
{
	if(RENDERER_FAULT_NONE == point)
		memset(r->vk.testFaults, 0, sizeof(r->vk.testFaults));
	else if((uint32_t)point < (uint32_t)RENDERER_FAULT_COUNT)
		r->vk.testFaults[point] = count;
}
#endif

int renderer_is_lost(const renderer* r)
{
	return r->vk.deviceLost;
}

void renderer_test_fail_gpu_allocations(renderer* r, uint32_t count)
{
	r->vk.gpuMemory.fail_next = count;
}

/** Every stage where draws use a buffer: vertex input (VERTEX / INDEX) and the shader stages the engine
 *  supports (UNIFORM / STORAGE through binding sets). / Étages où les dessins utilisent un buffer. */
#define BUFFER_DRAW_STAGES (VK_PIPELINE_STAGE_VERTEX_INPUT_BIT | VK_PIPELINE_STAGE_VERTEX_SHADER_BIT | VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT)
/** Every access of draws to a buffer at those stages. / Tous les accès des dessins à un buffer. */
#define BUFFER_DRAW_ACCESSES (VK_ACCESS_VERTEX_ATTRIBUTE_READ_BIT | VK_ACCESS_INDEX_READ_BIT | VK_ACCESS_UNIFORM_READ_BIT \
                              | VK_ACCESS_SHADER_READ_BIT | VK_ACCESS_SHADER_WRITE_BIT)

void renderer_cmd_upload(renderer* r, const renderer_buffer* staging, const renderer_buffer* target, uint64_t offset,
                         uint64_t size, int first)
{
	VkMemoryBarrier barrier = { 0 };
	VkBufferCopy region = { 0 };
	barrier.sType = VK_STRUCTURE_TYPE_MEMORY_BARRIER;
	// First copy: after every earlier use by draws and copies (earlier submissions included: frames in
	// flight on the same queue). Write-after-read needs an execution dependency only, so the source
	// STAGES list every reader (vertex input AND the shader stages reading UNIFORM / STORAGE buffers);
	// the source ACCESSES list only writes (copies, shader storage writes): read bits there would make
	// nothing available. Next copies: after the previous copies of the batch (overlapping ranges).
	// Première copie : après tous les usages antérieurs (étages de tous les lecteurs, accès = écritures
	// seulement) ; suivantes : après les copies précédentes du lot
	barrier.srcAccessMask = first ? (VK_ACCESS_TRANSFER_WRITE_BIT | VK_ACCESS_SHADER_WRITE_BIT) : VK_ACCESS_TRANSFER_WRITE_BIT;
	barrier.dstAccessMask = VK_ACCESS_TRANSFER_WRITE_BIT;
	vkCmdPipelineBarrier(r->vk.frameCommandBuffer,
	                     first ? (BUFFER_DRAW_STAGES | VK_PIPELINE_STAGE_TRANSFER_BIT) : VK_PIPELINE_STAGE_TRANSFER_BIT,
	                     VK_PIPELINE_STAGE_TRANSFER_BIT, 0, 1, &barrier, 0, NULL, 0, NULL);
	region.srcOffset = 0;
	region.dstOffset = offset;
	region.size = size;
	vkCmdCopyBuffer(r->vk.frameCommandBuffer, staging->buffer, target->buffer, 1, &region);
}

void renderer_cmd_upload_finish(renderer* r)
{
	VkMemoryBarrier barrier = { 0 };
	barrier.sType = VK_STRUCTURE_TYPE_MEMORY_BARRIER;
	// The copies visible to every use by the draws of the frame (vertex input AND shader reads of
	// UNIFORM / STORAGE buffers) / copies visibles pour tous les usages des dessins de la frame
	barrier.srcAccessMask = VK_ACCESS_TRANSFER_WRITE_BIT;
	barrier.dstAccessMask = BUFFER_DRAW_ACCESSES;
	vkCmdPipelineBarrier(r->vk.frameCommandBuffer, VK_PIPELINE_STAGE_TRANSFER_BIT, BUFFER_DRAW_STAGES,
	                     0, 1, &barrier, 0, NULL, 0, NULL);
}

AbyssalReturnInfo renderer_upload_begin(renderer* r)
{
	VulkanDatas* vk = &(r->vk);
	VkCommandBufferBeginInfo beginInfo = { 0 };
	if(!r->deviceReady || vk->frameAcquired || vk->uploadRecording)
		return CREATE_RETURN_INFO(ENGINE_STATE_EXCEPTION);
	if(vk->deviceLost)
		return CREATE_RETURN_INFO(GRAPHICS_DEVICE_LOST_EXCEPTION);
	// The slot fence was not confirmed: its command buffer may be in flight / fence non confirmée
	if(!vk->slotReady)
		return CREATE_RETURN_INFO(GRAPHICS_RENDER_EXCEPTION);
	// The fence of this slot was waited by renderer_frame_wait / fence du créneau attendue
	VkCommandBuffer cmd = vk->frameSlotCommandBuffers[vk->currentFrame];
	beginInfo.sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO;
	beginInfo.flags = VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT;
	vkResetCommandBuffer(cmd, 0);
	if(VK_SUCCESS != vkBeginCommandBuffer(cmd, &beginInfo))
	{
		fprintf(stderr, "failed to begin the upload command buffer!\n");
		return CREATE_RETURN_INFO(GRAPHICS_RENDER_EXCEPTION);
	}
	vk->frameCommandBuffer = cmd;
	vk->uploadRecording = 1;
	return CREATE_RETURN_INFO(RETURN_SUCCESS);
}

AbyssalReturnInfo renderer_upload_submit(renderer* r, renderer_frame_result* result)
{
	VulkanDatas* vk = &(r->vk);
	const uint32_t frame = vk->currentFrame;
	VkSubmitInfo submitInfo = { 0 };
	memset(result, 0, sizeof(*result));
	result->slot = frame;
	if(!vk->uploadRecording)
		return CREATE_RETURN_INFO(ENGINE_STATE_EXCEPTION);
	vk->uploadRecording = 0;
	if(VK_SUCCESS != vkEndCommandBuffer(vk->frameCommandBuffer))
	{
		fprintf(stderr, "failed to record the upload command buffer!\n");
		return CREATE_RETURN_INFO(GRAPHICS_RENDER_EXCEPTION);
	}
	submitInfo.sType = VK_STRUCTURE_TYPE_SUBMIT_INFO;
	submitInfo.commandBufferCount = 1;
	submitInfo.pCommandBuffers = &vk->frameCommandBuffer;
	// Reset only right before the submit; on failure restore a signalled fence (as renderer_frame_end)
	// Remise à zéro juste avant la soumission ; en cas d'échec, fence recréée signalée
	vkResetFences(vk->logicalDevice, 1, &vk->inFlightFences[frame]);
	VkResult submitResult = vkQueueSubmit(vk->graphicsQueue, 1, &submitInfo, vk->inFlightFences[frame]);
	if(VK_SUCCESS != submitResult)
	{
		if(0 != vkr_recreateInFlightFenceSignaled(vk, frame))
			return vkr_markLost(vk, "the upload fence could not be recreated after a failed submit");
		if(VK_ERROR_DEVICE_LOST == submitResult)
			return vkr_markLost(vk, "vkQueueSubmit (uploads) returned VK_ERROR_DEVICE_LOST");
		fprintf(stderr, "failed to submit the upload command buffer!\n");
		return CREATE_RETURN_INFO(GRAPHICS_RENDER_EXCEPTION);
	}
	(void)submit_serials_submit(&(vk->submitSerials), frame);
	result->submitted = 1;
	vk->currentFrame = (frame + 1) % ABYSSAL_MAX_FRAMES_IN_FLIGHT;
	vk->slotReady = 0; // the next slot's fence is waited by the next renderer_frame_wait
	return CREATE_RETURN_INFO(RETURN_SUCCESS);
}

void renderer_cmd_bind_vertex_buffers(renderer* r, uint32_t first, uint32_t count, const renderer_buffer* const* buffers,
                                      const uint64_t* offsets)
{
	VkBuffer handles[ABYSSAL_ENGINE_MAX_VERTEX_BINDINGS];
	VkDeviceSize byteOffsets[ABYSSAL_ENGINE_MAX_VERTEX_BINDINGS];
	uint32_t i = 0;
	for(i = 0; i < count && i < ABYSSAL_ENGINE_MAX_VERTEX_BINDINGS; i++)
	{
		handles[i] = buffers[i]->buffer;
		// DYNAMIC: the copy of this frame slot / copie du créneau de la frame
		byteOffsets[i] = offsets[i] + vulkan_buffer_copy_offset(buffers[i], r->vk.currentFrame);
	}
	vkCmdBindVertexBuffers(r->vk.frameCommandBuffer, first, i, handles, byteOffsets);
}

void renderer_cmd_bind_index_buffer(renderer* r, const renderer_buffer* buffer, uint64_t offset, abyssal_engine_index_type type)
{
	vkCmdBindIndexBuffer(r->vk.frameCommandBuffer, buffer->buffer, offset + vulkan_buffer_copy_offset(buffer, r->vk.currentFrame),
	                     (ABYSSAL_INDEX_TYPE_UINT32 == type) ? VK_INDEX_TYPE_UINT32 : VK_INDEX_TYPE_UINT16);
}

void renderer_cmd_draw_indexed(renderer* r, uint32_t index_count, uint32_t instance_count, uint32_t first_index,
                               int32_t vertex_offset, uint32_t first_instance)
{
	vkCmdDrawIndexed(r->vk.frameCommandBuffer, index_count, instance_count, first_index, vertex_offset, first_instance);
}
