/**
 * @file    fake_renderer.c
 * @brief   TEST FIXTURE: headless rendering/renderer.h (see fake_renderer.h).
 *
 * @par Français
 *          Fixture de test : renderer sans GPU qui trace et injecte des fautes.
 *
 * @note    Abyssal Engine
 */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "fixture/fake_renderer.h"
#include "rendering/renderer.h"
#include "rendering/description/texture_description.h"
#include "rendering/description/sampler_description.h"
#include "rendering/description/binding_set_description.h"
#include "rendering/binding/descriptor_pool_plan.h"

struct renderer_pipeline
{
	const abyssal_engine_graphics_pipeline_desc* desc;  /**< Registered description, NULL = not registered. */
	uint8_t built;
	uint8_t failure_reported;
	int build_failure;                                   /**< 1 = failed build (GRAPHICS_SHADER_EXCEPTION). */
	uint64_t tag;
	struct renderer_pipeline* previous;
	struct renderer_pipeline* next;
};

/** Fake buffer: CPU storage stands for the GPU memory (copies x stride bytes). */
struct renderer_buffer
{
	uint64_t size;            /**< Application bytes of one copy. */
	uint64_t stride;          /**< Bytes between copies (padded). */
	uint64_t logical;         /**< Reported driver size (all copies). */
	uint32_t copies;
	uint32_t kind;            /**< renderer_buffer_kind. */
	uint32_t usage;
	uint32_t id;              /**< Trace identifier (1, 2, ...). */
	unsigned char* storage;   /**< NULL until bound. */
	uint8_t prepared;
	uint8_t host_visible;
};

struct renderer
{
	renderer_desc desc;
	fake_gpu* gpu;              /**< host.user (may be NULL). */
	uint8_t instance, device, surface, swapchain;
	uint32_t width, height;     /**< Drawable size. */
	uint8_t acquired, pass_open, recreate_after_present, failure_pending;
	renderer_pipeline* pipelines;
	uint32_t slot;                                   /**< Current frame slot (advances on submit). */
	uint8_t slot_pending[RENDERER_FRAMES_IN_FLIGHT]; /**< A submit of the slot is not finished. */
	uint64_t idle_waits;                             /**< renderer_idle_count. */
	uint32_t next_buffer_id;                         /**< Trace ids of prepared buffers. */
	uint32_t fail_allocations;                       /**< renderer_test_fail_gpu_allocations. */
	uint32_t fail_descriptor_pools;                  /**< renderer_test_fail_descriptor_pools. */
	uint8_t upload_recording;                        /**< renderer_upload_begin .. renderer_upload_submit. */
	uint64_t swapchain_bytes;                        /**< GPU infrastructure bytes counted for the swapchain. */
	renderer_texture* open_targets[ABYSSAL_ENGINE_MAX_COLOR_ATTACHMENTS + 1u]; /**< Render targets of the open pass. */
	uint32_t open_target_count;
	uint64_t combinations[64];                       /**< Target combinations seen (fake render pass cache). */
	void* combination_storage[64];                   /**< HOST block of each cached combination (engine allocator, like the
	                                                      real cache entries: refusable, freed at shutdown). */
	uint32_t combination_count;
};

/* ------------------------------------------------------------------ */
/* Trace (no stdio, no allocation)                                     */
/* ------------------------------------------------------------------ */

static void trace_text(fake_gpu* gpu, const char* text)
{
	size_t length = strlen(text);
	if(NULL == gpu)
		return;
	if(gpu->trace_length + length + 1u >= FAKE_TRACE_SIZE)
	{
		gpu->trace_overflow++;
		return;
	}
	memcpy(gpu->trace + gpu->trace_length, text, length);
	gpu->trace_length += length;
	gpu->trace[gpu->trace_length] = '\0';
}

static void trace_hex(fake_gpu* gpu, uint64_t value)
{
	char digits[19];
	int i = 0;
	digits[0] = '0';
	digits[1] = 'x';
	for(i = 0; i < 16; i++)
		digits[2 + i] = "0123456789abcdef"[(value >> (60 - 4 * i)) & 0xFu];
	digits[18] = '\0';
	trace_text(gpu, digits);
}

static void trace_u32(fake_gpu* gpu, uint32_t value)
{
	char digits[11];
	int n = 10;
	digits[10] = '\0';
	do
	{
		digits[--n] = (char)('0' + (value % 10u));
		value /= 10u;
	} while(0u != value && n > 0);
	trace_text(gpu, digits + n);
}

static void trace_float(fake_gpu* gpu, float value)
{
	uint32_t bits = 0;
	memcpy(&bits, &value, sizeof(bits));
	trace_hex(gpu, bits);
}

static void trace_end(fake_gpu* gpu)
{
	trace_text(gpu, "\n");
}

abyssal_engine_status fake_gpu_create_surface(void* user, void* vk_instance, uint64_t* vk_surface)
{
	fake_gpu* gpu = (fake_gpu*)user;
	(void)vk_instance;
	*vk_surface = 1u + ((NULL != gpu) ? gpu->surfaces_created : 0u);
	return RETURN_SUCCESS;
}

void fake_gpu_clear_trace(fake_gpu* gpu)
{
	gpu->trace_length = 0;
	gpu->trace_overflow = 0;
	gpu->trace[0] = '\0';
}

/* ------------------------------------------------------------------ */
/* Pipelines                                                           */
/* ------------------------------------------------------------------ */

static void build_pipeline(renderer* r, renderer_pipeline* pipeline)
{
	if(NULL != r->gpu && 0u < r->gpu->fail_builds)
	{
		r->gpu->fail_builds--;
		pipeline->built = 0;
		pipeline->build_failure = 1;
		pipeline->failure_reported = 0;
		r->failure_pending = 1;
		trace_text(r->gpu, "build_fail ");
		trace_hex(r->gpu, pipeline->tag);
		trace_end(r->gpu);
		return;
	}
	pipeline->built = 1;
	trace_text(r->gpu, "build ");
	trace_hex(r->gpu, pipeline->tag);
	trace_end(r->gpu);
}

uint64_t fake_gpu_swapchain_bytes(uint32_t width, uint32_t height)
{
	return (uint64_t)width * (uint64_t)height * 4u * FAKE_SWAPCHAIN_IMAGES;
}

/** The swapchain images leave the GPU category (forced infrastructure, like the Vulkan estimate). */
static void drop_swapchain_bytes(renderer* r)
{
	if(0u == r->swapchain_bytes)
		return;
	engine_memory_unaccount_infra(r->desc.memory, MEMORY_CATEGORY_GPU, r->swapchain_bytes);
	r->swapchain_bytes = 0;
	if(NULL != r->gpu)
		r->gpu->swapchain_bytes = 0;
}

/** Swapchain (re)built: every registered pipeline not built and not failed gets built. */
static void build_swapchain(renderer* r)
{
	renderer_pipeline* pipeline = NULL;
	r->swapchain = 1;
	drop_swapchain_bytes(r);
	const uint64_t bytes = fake_gpu_swapchain_bytes(r->width, r->height);
	if(NULL != r->desc.memory && 0u != bytes && engine_memory_account_infra(r->desc.memory, MEMORY_CATEGORY_GPU, bytes, ENGINE_INFRA_SWAPCHAIN))
	{
		r->swapchain_bytes = bytes;
		if(NULL != r->gpu)
			r->gpu->swapchain_bytes = bytes;
	}
	for(pipeline = r->pipelines; NULL != pipeline; pipeline = pipeline->next)
	{
		if(!pipeline->built && 0 == pipeline->build_failure)
			build_pipeline(r, pipeline);
	}
}

size_t renderer_state_size(void)
{
	return sizeof(struct renderer);
}

size_t renderer_pipeline_size(void)
{
	return sizeof(struct renderer_pipeline);
}

void renderer_setup(renderer* r, const renderer_desc* desc)
{
	memset(r, 0, sizeof(*r));
	r->desc = *desc;
	r->gpu = (NULL != desc->host) ? (fake_gpu*)desc->host->user : NULL;
}

/** Remove a pipeline from the registration list. */
static void unlink_pipeline(renderer* r, renderer_pipeline* pipeline)
{
	if(NULL != pipeline->previous)
		pipeline->previous->next = pipeline->next;
	else
		r->pipelines = pipeline->next;
	if(NULL != pipeline->next)
		pipeline->next->previous = pipeline->previous;
	pipeline->previous = NULL;
	pipeline->next = NULL;
}

/** A full device wait (every submit finished), counted like the Vulkan backend. */
static void wait_device_idle(renderer* r)
{
	uint32_t slot = 0;
	for(slot = 0; slot < RENDERER_FRAMES_IN_FLIGHT; slot++)
		r->slot_pending[slot] = 0;
	r->idle_waits++;
	if(NULL != r->gpu)
		r->gpu->idle_waits = r->idle_waits;
	trace_text(r->gpu, "wait_idle\n");
}

AbyssalReturnInfo renderer_add_pipeline(renderer* r, renderer_pipeline* pipeline, const abyssal_engine_graphics_pipeline_desc* desc,
                                        uint64_t tag, renderer_set_layout* const* set_layouts)
{
	(void)set_layouts; // S6: wired with the set layout cache
	pipeline->desc = desc;
	pipeline->tag = tag;
	pipeline->built = 0;
	pipeline->build_failure = 0;
	pipeline->failure_reported = 0;
	pipeline->previous = NULL;
	pipeline->next = r->pipelines;
	if(NULL != r->pipelines)
		r->pipelines->previous = pipeline;
	r->pipelines = pipeline;
	if(!r->swapchain)
		return CREATE_RETURN_INFO(RETURN_SUCCESS);
	if(NULL != r->gpu && 0u < r->gpu->fail_builds)
	{
		// A build made now fails the create (as the Vulkan backend): unregistered
		// Une construction immédiate en échec fait échouer la création
		r->gpu->fail_builds--;
		trace_text(r->gpu, "build_fail_now ");
		trace_hex(r->gpu, tag);
		trace_end(r->gpu);
		unlink_pipeline(r, pipeline);
		memset(pipeline, 0, sizeof(*pipeline));
		return CREATE_RETURN_INFO(GRAPHICS_SHADER_EXCEPTION);
	}
	build_pipeline(r, pipeline);
	return CREATE_RETURN_INFO(RETURN_SUCCESS);
}

void renderer_unregister_pipeline(renderer* r, renderer_pipeline* pipeline)
{
	unlink_pipeline(r, pipeline);
	pipeline->desc = NULL;
	pipeline->build_failure = 0;
	pipeline->failure_reported = 0;
	trace_text(r->gpu, "unregister ");
	trace_hex(r->gpu, pipeline->tag);
	trace_end(r->gpu);
}

void renderer_release_pipeline(renderer* r, renderer_pipeline* pipeline)
{
	if(NULL != r->gpu)
		r->gpu->releases++;
	trace_text(r->gpu, "release ");
	trace_hex(r->gpu, pipeline->tag);
	trace_end(r->gpu);
	memset(pipeline, 0, sizeof(*pipeline));
}

AbyssalReturnCode renderer_pipeline_status(const renderer_pipeline* pipeline)
{
	return (0 == pipeline->build_failure) ? RETURN_SUCCESS : GRAPHICS_SHADER_EXCEPTION;
}

int renderer_pipeline_is_built(const renderer_pipeline* pipeline)
{
	return pipeline->built;
}

AbyssalReturnInfo renderer_take_pipeline_failure(renderer* r, uint64_t* tag)
{
	renderer_pipeline* pipeline = NULL;
	if(!r->failure_pending)
		return CREATE_RETURN_INFO(RETURN_SUCCESS);
	for(pipeline = r->pipelines; NULL != pipeline; pipeline = pipeline->next)
	{
		if(0 == pipeline->build_failure || pipeline->failure_reported)
			continue;
		pipeline->failure_reported = 1;
		*tag = pipeline->tag;
		return CREATE_RETURN_INFO(GRAPHICS_SHADER_EXCEPTION);
	}
	r->failure_pending = 0;
	return CREATE_RETURN_INFO(RETURN_SUCCESS);
}

/* ------------------------------------------------------------------ */
/* Lifecycle                                                          */
/* ------------------------------------------------------------------ */

AbyssalReturnInfo renderer_init(renderer* r)
{
	if(r->instance)
		return CREATE_RETURN_INFO(RETURN_SUCCESS);
	if(NULL != r->gpu && 0u < r->gpu->fail_init)
	{
		r->gpu->fail_init--;
		trace_text(r->gpu, "init_fail\n");
		return CREATE_RETURN_INFO(GRAPHICS_INIT_EXCEPTION);
	}
	r->instance = 1;
	trace_text(r->gpu, "init\n");
	return CREATE_RETURN_INFO(RETURN_SUCCESS);
}

int renderer_is_initialized(const renderer* r)
{
	return r->instance;
}

AbyssalReturnInfo renderer_create_resources(renderer* r, uint32_t width_px, uint32_t height_px)
{
	uint64_t surface = 0;
	if(!r->instance)
		return CREATE_RETURN_INFO(ENGINE_STATE_EXCEPTION);
	if(r->surface)
		renderer_destroy_resources(r);
	if(RETURN_SUCCESS != r->desc.host->vk_create_surface(r->desc.host->user, NULL, &surface))
		return CREATE_RETURN_INFO(GRAPHICS_SURFACE_EXCEPTION);
	if(NULL != r->gpu)
		r->gpu->surfaces_created++;
	r->surface = 1;
	r->device = 1;
	r->width = width_px;
	r->height = height_px;
	trace_text(r->gpu, "create_resources ");
	trace_u32(r->gpu, width_px);
	trace_text(r->gpu, "x");
	trace_u32(r->gpu, height_px);
	trace_end(r->gpu);
	if(0u != width_px && 0u != height_px)
		build_swapchain(r);
	return CREATE_RETURN_INFO(RETURN_SUCCESS);
}

int renderer_has_surface(const renderer* r)
{
	return r->swapchain;
}

AbyssalReturnInfo renderer_resize(renderer* r, uint32_t width_px, uint32_t height_px)
{
	r->width = width_px;
	r->height = height_px;
	if(0u == width_px || 0u == height_px || !r->device || !r->surface)
		return CREATE_RETURN_INFO(RETURN_SUCCESS);
	trace_text(r->gpu, "resize ");
	trace_u32(r->gpu, width_px);
	trace_text(r->gpu, "x");
	trace_u32(r->gpu, height_px);
	trace_end(r->gpu);
	wait_device_idle(r);
	build_swapchain(r);
	return CREATE_RETURN_INFO(RETURN_SUCCESS);
}

void renderer_destroy_resources(renderer* r)
{
	if(!r->surface && !r->swapchain)
		return;
	if(r->device)
		wait_device_idle(r);
	r->surface = 0;
	r->swapchain = 0;
	drop_swapchain_bytes(r);
	trace_text(r->gpu, "destroy_resources\n");
}

void renderer_wait_idle(renderer* r)
{
	if(r->device)
		wait_device_idle(r);
}

uint64_t renderer_idle_count(const renderer* r)
{
	return r->idle_waits;
}

int renderer_is_lost(const renderer* r)
{
	return NULL != r->gpu && 0 != r->gpu->device_lost;
}

/** Size of the HOST block standing for one cached render pass + framebuffer. */
#define FAKE_PASS_CACHE_ENTRY_BYTES 96u

void renderer_shutdown(renderer* r)
{
	uint32_t i = 0;
	renderer_destroy_resources(r);
	if(r->device)
		wait_device_idle(r);
	// The pass cache dies with the device / le cache de passes meurt avec le device
	for(i = 0; i < r->combination_count; i++)
	{
		if(NULL != r->desc.memory && NULL != r->combination_storage[i])
			engine_memory_free(r->desc.memory, MEMORY_CATEGORY_HOST, r->combination_storage[i], FAKE_PASS_CACHE_ENTRY_BYTES,
			                   ENGINE_MEMORY_DEFAULT_ALIGNMENT);
		r->combination_storage[i] = NULL;
	}
	r->combination_count = 0;
	if(r->instance)
		trace_text(r->gpu, "shutdown\n");
	r->device = 0;
	r->instance = 0;
}

AbyssalReturnInfo renderer_list_gpus(abyssal_engine_gpu* gpus, size_t stride, uint32_t gpu_bytes, size_t capacity,
                                     size_t* count)
{
	(void)gpus;
	(void)stride;
	(void)gpu_bytes;
	(void)capacity;
	*count = 0;
	return CREATE_RETURN_INFO(RETURN_SUCCESS);
}

/* ------------------------------------------------------------------ */
/* Frame path                                                          */
/* ------------------------------------------------------------------ */

AbyssalReturnInfo renderer_frame_wait(renderer* r, uint32_t* signalled_mask)
{
	uint32_t slot = 0;
	*signalled_mask = (1u << RENDERER_FRAMES_IN_FLIGHT) - 1u;
	if(!r->device)
		return CREATE_RETURN_INFO(RETURN_SUCCESS);
	*signalled_mask = 0;
	trace_text(r->gpu, "wait\n");
	if(NULL != r->gpu && RETURN_SUCCESS != r->gpu->fence_error)
	{
		AbyssalReturnCode code = r->gpu->fence_error;
		r->gpu->fence_error = RETURN_SUCCESS;
		if(GRAPHICS_DEVICE_LOST_EXCEPTION == code)
			r->gpu->device_lost = 1; // sticky, as the Vulkan backend / collant
		return CREATE_RETURN_INFO(code);
	}
	// Blocking wait of the current slot, non-blocking reads of the others
	// Attente bloquante du créneau courant, lecture non bloquante des autres
	r->slot_pending[r->slot] = 0;
	for(slot = 0; slot < RENDERER_FRAMES_IN_FLIGHT; slot++)
	{
		if(slot != r->slot && (NULL == r->gpu || 0u == r->gpu->hold_fences))
			r->slot_pending[slot] = 0;
		if(!r->slot_pending[slot])
			*signalled_mask |= 1u << slot;
	}
	return CREATE_RETURN_INFO(RETURN_SUCCESS);
}

AbyssalReturnInfo renderer_frame_acquire(renderer* r, renderer_acquire_result* result)
{
	memset(result, 0, sizeof(*result));
	if(!r->swapchain)
	{
		result->status = RENDERER_SKIP_NO_SURFACE;
		return CREATE_RETURN_INFO(RETURN_SUCCESS);
	}
	if(0u == r->width || 0u == r->height)
	{
		result->status = RENDERER_SKIP_MINIMIZED;
		return CREATE_RETURN_INFO(RETURN_SUCCESS);
	}
	if(NULL != r->gpu && RETURN_SUCCESS != r->gpu->acquire_error)
	{
		AbyssalReturnCode code = r->gpu->acquire_error;
		r->gpu->acquire_error = RETURN_SUCCESS;
		trace_text(r->gpu, "acquire_error\n");
		result->status = RENDERER_SKIP_ERROR;
		// Surface lost: same sequence as the Vulkan backend (wait idle, swapchain + surface destroyed)
		if(GRAPHICS_SURFACE_EXCEPTION == code)
			renderer_destroy_resources(r);
		return CREATE_RETURN_INFO(code);
	}
	if(NULL != r->gpu && 0u < r->gpu->acquire_out_of_date)
	{
		r->gpu->acquire_out_of_date--;
		trace_text(r->gpu, "acquire_out_of_date recreate\n");
		wait_device_idle(r);
		result->swapchain_recreated = 1;
		result->status = RENDERER_SKIP_RECREATED;
		build_swapchain(r);
		return CREATE_RETURN_INFO(RETURN_SUCCESS);
	}
	r->recreate_after_present = 0;
	if(NULL != r->gpu && 0u < r->gpu->acquire_suboptimal)
	{
		r->gpu->acquire_suboptimal--;
		r->recreate_after_present = 1;
	}
	r->acquired = 1;
	result->status = RENDERER_ACQUIRED;
	result->width_px = r->width;
	result->height_px = r->height;
	trace_text(r->gpu, "acquire ");
	trace_u32(r->gpu, r->width);
	trace_text(r->gpu, "x");
	trace_u32(r->gpu, r->height);
	trace_end(r->gpu);
	return CREATE_RETURN_INFO(RETURN_SUCCESS);
}

void renderer_pass_begin(renderer* r, const float clear[4])
{
	r->pass_open = 1;
	trace_text(r->gpu, "pass_begin ");
	trace_float(r->gpu, clear[0]);
	trace_text(r->gpu, " ");
	trace_float(r->gpu, clear[1]);
	trace_text(r->gpu, " ");
	trace_float(r->gpu, clear[2]);
	trace_text(r->gpu, " ");
	trace_float(r->gpu, clear[3]);
	trace_end(r->gpu);
	renderer_cmd_set_viewport(r, 0.0f, 0.0f, (float)r->width, (float)r->height);
	renderer_cmd_set_scissor(r, 0, 0, r->width, r->height);
}

/** Fake texture (defined before the passes that write render targets). */
struct renderer_texture
{
	renderer_texture_desc desc;
	uint32_t levels;
	uint64_t logical_bytes;
	unsigned char* storage;
	uint32_t level_offsets[32];
	uint32_t level_sizes[32];
	uint32_t layout_state;  /**< 0 = undefined, 1 = shader read. */
	uint32_t pass_state;    /**< fake_texture_pass_state. */
	uint8_t prepared;
	uint8_t bound;
};

void renderer_pass_end(renderer* r)
{
	uint32_t i = 0;
	// Render targets leave the attachment layout: shader read when sampled / lecture shader si échantillonnées
	for(i = 0; i < r->open_target_count; i++)
	{
		renderer_texture* texture = r->open_targets[i];
		texture->pass_state = 2u;
		if(0u != (texture->desc.usage & ABYSSAL_TEXTURE_USAGE_SAMPLED))
			texture->layout_state = 1u;
	}
	r->open_target_count = 0;
	r->pass_open = 0;
	trace_text(r->gpu, "pass_end\n");
}

/** One byte of a clear value (0..1 -> 0..255). */
static unsigned char clear_byte(float value)
{
	const float clamped = (value < 0.0f) ? 0.0f : ((value > 1.0f) ? 1.0f : value);
	return (unsigned char)(clamped * 255.0f + 0.5f);
}

/** Fill a colour target with its clear value (RGBA8 / BGRA8 / R8 formats; 0xCD otherwise). */
static void clear_color_target(renderer_texture* texture, const float clear[4])
{
	const abyssal_engine_format format = texture->desc.format;
	const uint32_t texel = texture_format_texel_size(format);
	const uint64_t bytes = texture->level_sizes[0];
	unsigned char value[4];
	uint64_t offset = 0;
	value[0] = clear_byte(clear[0]);
	value[1] = clear_byte(clear[1]);
	value[2] = clear_byte(clear[2]);
	value[3] = clear_byte(clear[3]);
	if(ABYSSAL_FORMAT_BGRA8_UNORM == format || ABYSSAL_FORMAT_BGRA8_SRGB == format)
	{
		value[0] = clear_byte(clear[2]);
		value[2] = clear_byte(clear[0]);
	}
	const int known = 4u == texel || 1u == texel;
	if(NULL == texture->storage)
		return;
	if(ABYSSAL_FORMAT_RGBA16_FLOAT == format || ABYSSAL_FORMAT_RGBA32_FLOAT == format || ABYSSAL_FORMAT_R32_FLOAT == format)
	{
		memset(texture->storage, 0xCD, (size_t)bytes);
		return;
	}
	for(offset = 0; known && offset + texel <= bytes; offset += texel)
		memcpy(texture->storage + offset, value, texel);
	if(!known)
		memset(texture->storage, 0xCD, (size_t)bytes);
}

/** One open target: attachment layout, cleared on load CLEAR. */
static void open_target(renderer* r, const renderer_pass_target* target, int depth)
{
	renderer_texture* texture = target->texture;
	if(NULL == texture)
		return;
	if(ABYSSAL_LOAD_CLEAR == target->load && NULL != texture->storage)
	{
		if(depth && ABYSSAL_FORMAT_D32_FLOAT == texture->desc.format)
		{
			// D32: every texel holds the clear depth (float) / chaque texel contient la profondeur d'effacement
			for(uint64_t offset = 0; offset + sizeof(float) <= texture->level_sizes[0]; offset += sizeof(float))
				memcpy(texture->storage + offset, &(target->clear_depth), sizeof(float));
		}
		else if(depth)
			memset(texture->storage, 0xDE, (size_t)texture->level_sizes[0]);
		else
			clear_color_target(texture, target->clear);
	}
	texture->pass_state = 1u;
	texture->layout_state = 0u;
	r->open_targets[r->open_target_count++] = texture;
}

AbyssalReturnInfo renderer_pass_begin_targets(renderer* r, const renderer_pass_targets* targets)
{
	uint32_t i = 0;
	uint64_t combination = 0;
	uint8_t swapchain = 0;
	if(NULL != r->gpu && 0u < r->gpu->fail_pass_begins)
	{
		r->gpu->fail_pass_begins--;
		trace_text(r->gpu, "pass_targets_fail\n");
		return CREATE_RETURN_INFO(GPU_OUT_OF_MEMORY_EXCEPTION);
	}
	for(i = 0; i < targets->color_count; i++)
	{
		const renderer_texture* texture = targets->colors[i].texture;
		combination = combination * 31u + ((NULL == texture) ? 1u : (uint64_t)texture->desc.format + 2u);
		combination = combination * 7u + (uint64_t)targets->colors[i].load * 3u + (uint64_t)targets->colors[i].store;
		if(NULL == texture)
			swapchain = 1;
	}
	if(targets->has_depth)
		combination = combination * 131u + (uint64_t)targets->depth.texture->desc.format + 1000u;
	// The fake render pass cache: a new combination is a new render pass + framebuffer, one HOST block from the
	// engine allocator (refusable, like the real cache); nothing recorded when it is refused
	// Le faux cache : une nouvelle combinaison = un bloc HOST de l'allocateur de l'engine ; rien d'enregistré si refusé
	for(i = 0; i < r->combination_count && r->combinations[i] != combination; i++)
		;
	if(i == r->combination_count && r->combination_count < 64u)
	{
		void* block = (NULL != r->desc.memory) ? engine_memory_alloc(r->desc.memory, MEMORY_CATEGORY_HOST, FAKE_PASS_CACHE_ENTRY_BYTES,
		                                                              ENGINE_MEMORY_DEFAULT_ALIGNMENT)
		                                       : NULL;
		if(NULL != r->desc.memory && NULL == block)
			return CREATE_RETURN_INFO(MEMORY_ALLOCATION_EXCEPTION); // nothing recorded / rien d'enregistré
		r->combination_storage[r->combination_count] = block;
		r->combinations[r->combination_count++] = combination;
	}
	r->open_target_count = 0;
	for(i = 0; i < targets->color_count; i++)
		open_target(r, &(targets->colors[i]), 0);
	if(targets->has_depth)
		open_target(r, &(targets->depth), 1);
	r->pass_open = 1;
	if(NULL != r->gpu)
	{
		r->gpu->target_passes++;
		r->gpu->pass_combinations = r->combination_count;
		r->gpu->last_target_count = targets->color_count;
		r->gpu->last_target_width = targets->width;
		r->gpu->last_target_height = targets->height;
		r->gpu->last_has_depth = targets->has_depth;
		r->gpu->last_used_swapchain = swapchain;
	}
	trace_text(r->gpu, "pass_targets ");
	trace_u32(r->gpu, targets->color_count);
	trace_text(r->gpu, targets->has_depth ? " depth " : " ");
	trace_u32(r->gpu, targets->width);
	trace_text(r->gpu, "x");
	trace_u32(r->gpu, targets->height);
	trace_text(r->gpu, swapchain ? " swapchain" : "");
	trace_end(r->gpu);
	renderer_cmd_set_viewport(r, 0.0f, 0.0f, (float)targets->width, (float)targets->height);
	renderer_cmd_set_scissor(r, 0, 0, targets->width, targets->height);
	return CREATE_RETURN_INFO(RETURN_SUCCESS);
}

int renderer_swapchain_extent(const renderer* r, uint32_t* width, uint32_t* height)
{
	const int exists = r->swapchain && 0u != r->width && 0u != r->height;
	*width = exists ? r->width : 0u;
	*height = exists ? r->height : 0u;
	return exists;
}

void renderer_get_pass_cache_counters(const renderer* r, renderer_pass_cache_counters* counters)
{
	memset(counters, 0, sizeof(*counters));
	counters->render_passes = r->combination_count;
	counters->render_passes_created = r->combination_count;
}

int fake_texture_pass_state(const struct renderer_texture* t)
{
	return (NULL != t) ? (int)t->pass_state : 0;
}

void renderer_cmd_bind_pipeline(renderer* r, const renderer_pipeline* pipeline)
{
	trace_text(r->gpu, "bind ");
	trace_hex(r->gpu, pipeline->tag);
	trace_end(r->gpu);
}

void renderer_cmd_push_constants(renderer* r, const renderer_pipeline* pipeline, uint32_t stage_flags,
                                 uint32_t offset, uint32_t size, const void* data)
{
	const unsigned char* bytes = (const unsigned char*)data;
	uint32_t i = 0;
	trace_text(r->gpu, "push ");
	trace_hex(r->gpu, pipeline->tag);
	trace_text(r->gpu, " stages=");
	trace_u32(r->gpu, stage_flags);
	trace_text(r->gpu, " offset=");
	trace_u32(r->gpu, offset);
	trace_text(r->gpu, " size=");
	trace_u32(r->gpu, size);
	trace_text(r->gpu, " data=");
	for(i = 0; i < size; i++)
	{
		char hex[3] = { "0123456789abcdef"[bytes[i] >> 4], "0123456789abcdef"[bytes[i] & 0xFu], '\0' };
		trace_text(r->gpu, hex);
	}
	trace_end(r->gpu);
}

void renderer_cmd_set_viewport(renderer* r, float x, float y, float width, float height)
{
	trace_text(r->gpu, "viewport ");
	trace_float(r->gpu, x);
	trace_text(r->gpu, " ");
	trace_float(r->gpu, y);
	trace_text(r->gpu, " ");
	trace_float(r->gpu, width);
	trace_text(r->gpu, " ");
	trace_float(r->gpu, height);
	trace_end(r->gpu);
}

void renderer_cmd_set_scissor(renderer* r, int32_t x, int32_t y, uint32_t width, uint32_t height)
{
	trace_text(r->gpu, "scissor ");
	trace_u32(r->gpu, (uint32_t)x);
	trace_text(r->gpu, " ");
	trace_u32(r->gpu, (uint32_t)y);
	trace_text(r->gpu, " ");
	trace_u32(r->gpu, width);
	trace_text(r->gpu, " ");
	trace_u32(r->gpu, height);
	trace_end(r->gpu);
}

void renderer_cmd_draw(renderer* r, uint32_t vertex_count, uint32_t instance_count,
                       uint32_t first_vertex, uint32_t first_instance)
{
	if(NULL != r->gpu)
		r->gpu->draws++;
	trace_text(r->gpu, "draw ");
	trace_u32(r->gpu, vertex_count);
	trace_text(r->gpu, " ");
	trace_u32(r->gpu, instance_count);
	trace_text(r->gpu, " ");
	trace_u32(r->gpu, first_vertex);
	trace_text(r->gpu, " ");
	trace_u32(r->gpu, first_instance);
	trace_end(r->gpu);
}

AbyssalReturnInfo renderer_frame_end(renderer* r, renderer_frame_result* result)
{
	result->rendered = 0;
	result->swapchain_recreated = 0;
	result->submitted = 0;
	result->slot = r->slot;
	if(!r->acquired)
		return CREATE_RETURN_INFO(RETURN_SUCCESS);
	r->acquired = 0;
	if(r->pass_open)
		renderer_pass_end(r);
	if(NULL != r->gpu && RETURN_SUCCESS != r->gpu->submit_error)
	{
		AbyssalReturnCode code = r->gpu->submit_error;
		r->gpu->submit_error = RETURN_SUCCESS;
		if(GRAPHICS_DEVICE_LOST_EXCEPTION == code)
			r->gpu->device_lost = 1; // sticky, as the Vulkan backend / collant
		trace_text(r->gpu, "submit_error\n");
		return CREATE_RETURN_INFO(code);
	}
	trace_text(r->gpu, "submit_present\n");
	if(NULL != r->gpu)
	{
		r->gpu->presents++;
		r->gpu->submits++;
	}
	result->rendered = 1;
	result->submitted = 1;
	r->slot_pending[r->slot] = 1;
	r->slot = (r->slot + 1u) % RENDERER_FRAMES_IN_FLIGHT;
	if(NULL != r->gpu && RETURN_SUCCESS != r->gpu->present_error)
	{
		AbyssalReturnCode code = r->gpu->present_error;
		r->gpu->present_error = RETURN_SUCCESS;
		if(GRAPHICS_DEVICE_LOST_EXCEPTION == code)
			r->gpu->device_lost = 1; // sticky, as the Vulkan backend / collant
		return CREATE_RETURN_INFO(code);
	}
	if(r->recreate_after_present)
	{
		r->recreate_after_present = 0;
		result->swapchain_recreated = 1;
		trace_text(r->gpu, "recreate_after_present\n");
		wait_device_idle(r);
		build_swapchain(r);
	}
	return CREATE_RETURN_INFO(RETURN_SUCCESS);
}

/* ------------------------------------------------------------------ */
/* Buffers (engine API v11)                                            */
/* ------------------------------------------------------------------ */

void fake_gpu_log(void* user, abyssal_engine_log_level level, const char* message)
{
	fake_gpu* gpu = (fake_gpu*)user;
	if(NULL == gpu)
		return;
	if(ABYSSAL_LOG_WARNING == level)
		gpu->log_warnings++;
	if(ABYSSAL_LOG_WARNING == level && NULL != strstr(message, "out of balance"))
		gpu->log_unbalanced++;
	else if(ABYSSAL_LOG_ERROR == level)
		gpu->log_errors++;
	else if(ABYSSAL_LOG_INFO == level)
		gpu->log_infos++;
	snprintf(gpu->last_log, sizeof(gpu->last_log), "%s", message);
}

const unsigned char* fake_buffer_bytes(const struct renderer_buffer* buffer, uint32_t copy)
{
	if(NULL == buffer->storage || copy >= buffer->copies)
		return NULL;
	return buffer->storage + buffer->stride * copy;
}

uint64_t fake_gpu_logical_size(uint64_t size, uint32_t copies)
{
	return ((size + 255u) & ~(uint64_t)255u) * copies;
}

size_t renderer_buffer_size(void)
{
	return sizeof(struct renderer_buffer);
}

int renderer_has_device(const renderer* r)
{
	return r->device;
}

uint32_t renderer_frame_slot(const renderer* r)
{
	return r->slot;
}

AbyssalReturnInfo renderer_buffer_prepare(renderer* r, renderer_buffer* buffer, const renderer_buffer_desc* desc,
                                          uint64_t* logical_bytes)
{
	if(!r->device)
		return CREATE_RETURN_INFO(ENGINE_STATE_EXCEPTION);
	if(NULL != r->gpu && 0u < r->gpu->fail_buffer_prepares)
	{
		r->gpu->fail_buffer_prepares--;
		trace_text(r->gpu, "buffer_prepare_fail\n");
		return CREATE_RETURN_INFO(GPU_OUT_OF_MEMORY_EXCEPTION);
	}
	memset(buffer, 0, sizeof(*buffer));
	buffer->size = desc->size;
	buffer->kind = (uint32_t)desc->kind;
	buffer->usage = desc->usage;
	if(RENDERER_BUFFER_TRANSIENT == desc->kind)
	{
		buffer->copies = 1u;
		buffer->stride = (desc->size + 255u) & ~(uint64_t)255u;
		buffer->logical = fake_gpu_logical_size(desc->size, 1u);
		buffer->host_visible = 1;
	}
	else
	{
		buffer->copies = (RENDERER_BUFFER_DYNAMIC == desc->kind) ? RENDERER_FRAMES_IN_FLIGHT : 1u;
		buffer->stride = (desc->size + 255u) & ~(uint64_t)255u;
		buffer->logical = fake_gpu_logical_size(desc->size, buffer->copies);
		buffer->host_visible = (uint8_t)(RENDERER_BUFFER_STATIC != desc->kind || (NULL != r->gpu && r->gpu->uma));
	}
	buffer->id = ++r->next_buffer_id;
	buffer->prepared = 1;
	if(NULL != r->gpu)
		r->gpu->buffers_prepared++;
	*logical_bytes = buffer->logical;
	trace_text(r->gpu, "buffer_prepare ");
	trace_u32(r->gpu, buffer->id);
	trace_text(r->gpu, (RENDERER_BUFFER_STATIC == desc->kind) ? " static " : (RENDERER_BUFFER_DYNAMIC == desc->kind) ? " dynamic " : (RENDERER_BUFFER_TRANSIENT == desc->kind) ? " transient " : " staging ");
	trace_u32(r->gpu, (uint32_t)desc->size);
	trace_end(r->gpu);
	return CREATE_RETURN_INFO(RETURN_SUCCESS);
}

AbyssalReturnInfo renderer_buffer_bind_memory(renderer* r, renderer_buffer* buffer)
{
	if(NULL != r->gpu && 0u < r->gpu->fail_buffer_binds && 0u < r->gpu->fail_buffer_binds_after)
		r->gpu->fail_buffer_binds_after--;
	else if(0u < r->fail_allocations || (NULL != r->gpu && 0u < r->gpu->fail_buffer_binds))
	{
		if(0u < r->fail_allocations)
			r->fail_allocations--;
		else
			r->gpu->fail_buffer_binds--;
		trace_text(r->gpu, "buffer_bind_fail\n");
		return CREATE_RETURN_INFO(GPU_OUT_OF_MEMORY_EXCEPTION);
	}
	buffer->storage = (unsigned char*)calloc(1u, (size_t)(buffer->stride * buffer->copies));
	if(NULL == buffer->storage)
		return CREATE_RETURN_INFO(GPU_OUT_OF_MEMORY_EXCEPTION);
	if(NULL != r->gpu)
	{
		r->gpu->buffers_live++;
		r->gpu->buffer_bytes_live += buffer->logical;
		if(r->gpu->buffer_bytes_live > r->gpu->buffer_bytes_peak)
			r->gpu->buffer_bytes_peak = r->gpu->buffer_bytes_live;
		r->gpu->driver_allocations++;
	}
	return CREATE_RETURN_INFO(RETURN_SUCCESS);
}

void renderer_release_buffer(renderer* r, renderer_buffer* buffer)
{
	if(!buffer->prepared)
		return;
	if(NULL != r->gpu)
		r->gpu->buffers_prepared--;
	trace_text(r->gpu, "buffer_release ");
	trace_u32(r->gpu, buffer->id);
	trace_end(r->gpu);
	if(NULL != buffer->storage)
	{
		free(buffer->storage);
		if(NULL != r->gpu)
		{
			r->gpu->buffers_live--;
			r->gpu->buffer_bytes_live -= buffer->logical;
		}
	}
	memset(buffer, 0, sizeof(*buffer));
}

void* renderer_buffer_mapped(const renderer_buffer* buffer, uint32_t copy)
{
	if(NULL == buffer->storage || !buffer->host_visible || copy >= buffer->copies)
		return NULL;
	return buffer->storage + buffer->stride * copy;
}

void renderer_get_gpu_memory_counters(const renderer* r, renderer_gpu_memory_counters* counters)
{
	memset(counters, 0, sizeof(*counters));
	if(NULL == r->gpu)
		return;
	counters->driver_allocations = r->gpu->driver_allocations;
	counters->device_allocations = r->gpu->buffers_live;
	// The fake has no blocks: one driver allocation per buffer, committed = used (both categories in [0])
	// Le faux n'a pas de blocs : committed = used
	counters->used[0] = r->gpu->buffer_bytes_live;
	counters->used_peak[0] = r->gpu->buffer_bytes_peak;
	counters->committed[0] = r->gpu->buffer_bytes_live;
	counters->committed_peak[0] = r->gpu->buffer_bytes_peak;
	counters->dedicated[0] = r->gpu->buffers_live;
}

void renderer_test_fail_gpu_allocations(renderer* r, uint32_t count)
{
	r->fail_allocations = count;
}

/** Simulated GPU copy: the bytes really move, so tests can read the target. */
void renderer_cmd_upload(renderer* r, const renderer_buffer* staging, const renderer_buffer* target, uint64_t offset,
                         uint64_t size, int first)
{
	memcpy(target->storage + offset, staging->storage, (size_t)size);
	if(NULL != r->gpu)
		r->gpu->uploads++;
	trace_text(r->gpu, first ? "upload_barrier\n" : "upload_transfer_barrier\n");
	trace_text(r->gpu, "upload ");
	trace_u32(r->gpu, staging->id);
	trace_text(r->gpu, " -> ");
	trace_u32(r->gpu, target->id);
	trace_text(r->gpu, " offset=");
	trace_u32(r->gpu, (uint32_t)offset);
	trace_text(r->gpu, " size=");
	trace_u32(r->gpu, (uint32_t)size);
	trace_end(r->gpu);
}

void renderer_cmd_upload_finish(renderer* r)
{
	trace_text(r->gpu, "upload_finish\n");
}

AbyssalReturnInfo renderer_upload_begin(renderer* r)
{
	if(!r->device || r->acquired)
		return CREATE_RETURN_INFO(ENGINE_STATE_EXCEPTION);
	if(NULL != r->gpu && RETURN_SUCCESS != r->gpu->upload_begin_error)
	{
		AbyssalReturnCode code = r->gpu->upload_begin_error;
		r->gpu->upload_begin_error = RETURN_SUCCESS;
		trace_text(r->gpu, "upload_begin_error\n");
		return CREATE_RETURN_INFO(code);
	}
	r->upload_recording = 1;
	trace_text(r->gpu, "upload_begin\n");
	return CREATE_RETURN_INFO(RETURN_SUCCESS);
}

AbyssalReturnInfo renderer_upload_submit(renderer* r, renderer_frame_result* result)
{
	memset(result, 0, sizeof(*result));
	result->slot = r->slot;
	if(!r->upload_recording)
		return CREATE_RETURN_INFO(ENGINE_STATE_EXCEPTION);
	r->upload_recording = 0;
	trace_text(r->gpu, "upload_submit\n");
	if(NULL != r->gpu)
	{
		r->gpu->submits++;
		r->gpu->upload_submits++;
	}
	result->submitted = 1;
	r->slot_pending[r->slot] = 1;
	r->slot = (r->slot + 1u) % RENDERER_FRAMES_IN_FLIGHT;
	return CREATE_RETURN_INFO(RETURN_SUCCESS);
}

void renderer_cmd_bind_vertex_buffers(renderer* r, uint32_t first, uint32_t count, const renderer_buffer* const* buffers,
                                      const uint64_t* offsets)
{
	uint32_t i = 0;
	trace_text(r->gpu, "bind_vertex first=");
	trace_u32(r->gpu, first);
	for(i = 0; i < count; i++)
	{
		trace_text(r->gpu, " ");
		trace_u32(r->gpu, buffers[i]->id);
		trace_text(r->gpu, "@");
		// DYNAMIC: the copy of the frame slot / copie du créneau de la frame
		trace_u32(r->gpu, (uint32_t)(offsets[i] + ((RENDERER_BUFFER_DYNAMIC == buffers[i]->kind) ? buffers[i]->stride * r->slot : 0u)));
	}
	trace_end(r->gpu);
}

void renderer_cmd_bind_index_buffer(renderer* r, const renderer_buffer* buffer, uint64_t offset, abyssal_engine_index_type type)
{
	trace_text(r->gpu, "bind_index ");
	trace_u32(r->gpu, buffer->id);
	trace_text(r->gpu, "@");
	trace_u32(r->gpu, (uint32_t)offset);
	trace_text(r->gpu, (ABYSSAL_INDEX_TYPE_UINT16 == type) ? " u16" : " u32");
	trace_end(r->gpu);
}

void renderer_cmd_draw_indexed(renderer* r, uint32_t index_count, uint32_t instance_count, uint32_t first_index,
                               int32_t vertex_offset, uint32_t first_instance)
{
	if(NULL != r->gpu)
		r->gpu->indexed_draws++;
	trace_text(r->gpu, "draw_indexed ");
	trace_u32(r->gpu, index_count);
	trace_text(r->gpu, " ");
	trace_u32(r->gpu, instance_count);
	trace_text(r->gpu, " ");
	trace_u32(r->gpu, first_index);
	trace_text(r->gpu, " ");
	trace_u32(r->gpu, (uint32_t)vertex_offset);
	trace_text(r->gpu, " ");
	trace_u32(r->gpu, first_instance);
	trace_end(r->gpu);
}

/* ------------------------------------------------------------------ */
/* S6: textures, samplers, set layouts, descriptor pools, binding sets */
/* ------------------------------------------------------------------ */

struct renderer_sampler
{
	abyssal_engine_sampler_desc desc;
	float anisotropy;
	uint32_t live;
};

struct renderer_set_layout
{
	const set_layout_key* key;
	uint32_t created;
};

struct renderer_descriptor_pool
{
	descriptor_pool_counts capacity;
	descriptor_pool_counts used;
	uint32_t live;
};

#define FAKE_MAX_WRITES 16u

struct renderer_binding_set
{
	renderer_descriptor_pool* pool;
	const set_layout_key* key;
	descriptor_pool_counts need;
	uint32_t live;
	renderer_descriptor_write writes[FAKE_MAX_WRITES];
	uint32_t write_count;
};

int renderer_get_device_caps(const renderer* r, renderer_device_caps* caps)
{
	memset(caps, 0, sizeof(*caps));
	if(NULL == r || !r->device)
		return 0;
	{
		fake_gpu* gpu = r->gpu;
		uint32_t max_dim = (NULL != gpu && 0u != gpu->max_texture_dimension) ? gpu->max_texture_dimension : 4096u;
		caps->texture.max_dimension_2d = max_dim;
		for(uint32_t f = 0; f < ABYSSAL_FORMAT_COUNT; f++)
		{
			if(f == ABYSSAL_FORMAT_SWAPCHAIN || f == ABYSSAL_FORMAT_NONE)
			{
				caps->texture.format_features[f] = 0;
			}
			else if(texture_format_is_depth((abyssal_engine_format)f))
			{
				// Depth formats: depth attachment only (API v14) / attachment de profondeur seulement
				const int lost = NULL != gpu && 0 != gpu->no_attachment_format && (abyssal_engine_format)f == gpu->no_attachment_format;
				caps->texture.format_features[f] = lost ? 0u : TEXTURE_FEATURE_DEPTH_ATTACHMENT;
			}
			else if(NULL != gpu && gpu->unsupported_format != 0 && (abyssal_engine_format)f == gpu->unsupported_format)
			{
				caps->texture.format_features[f] = 0;
			}
			else
			{
				uint32_t feats = TEXTURE_FEATURE_SAMPLED | TEXTURE_FEATURE_FILTER_LINEAR |
				                 TEXTURE_FEATURE_BLIT_SRC | TEXTURE_FEATURE_BLIT_DST |
				                 TEXTURE_FEATURE_TRANSFER_DST | TEXTURE_FEATURE_TRANSFER_SRC |
				                 TEXTURE_FEATURE_COLOR_ATTACHMENT;
				if(NULL != gpu && 0 != gpu->no_attachment_format && (abyssal_engine_format)f == gpu->no_attachment_format)
					feats &= ~TEXTURE_FEATURE_COLOR_ATTACHMENT;
				if(NULL != gpu && gpu->no_blit_format != 0 && (abyssal_engine_format)f == gpu->no_blit_format)
				{
					feats &= ~(TEXTURE_FEATURE_BLIT_SRC | TEXTURE_FEATURE_BLIT_DST | TEXTURE_FEATURE_FILTER_LINEAR);
				}
				caps->texture.format_features[f] = feats;
			}
		}
		caps->sampler.anisotropy = (NULL != gpu && gpu->no_anisotropy != 0) ? 0 : 1;
		caps->sampler.max_anisotropy = 16.0f;
		caps->binding.min_uniform_offset_alignment = (NULL != gpu && gpu->uniform_alignment != 0) ? gpu->uniform_alignment : 256u;
		caps->binding.min_storage_offset_alignment = 64u;
		caps->binding.max_uniform_range = 65536u;
		caps->binding.max_storage_range = 1u << 27;
		caps->max_color_attachments = (NULL != gpu && 0u != gpu->max_color_attachments) ? gpu->max_color_attachments : 8u;
	}
	return 1;
}

uint64_t renderer_buffer_copy_offset(const renderer_buffer* buffer, uint32_t copy)
{
	return (RENDERER_BUFFER_DYNAMIC == buffer->kind) ? buffer->stride * copy : 0u;
}

/** Public description equivalent of a resolved renderer one (the two structs differ: never cast). */
static abyssal_engine_texture_desc public_texture_desc(const renderer_texture_desc* desc)
{
	abyssal_engine_texture_desc out;
	memset(&out, 0, sizeof(out));
	out.format = desc->format;
	out.width = desc->width;
	out.height = desc->height;
	out.mip_levels = desc->mip_levels;
	out.usage = desc->usage;
	out.generate_mips = desc->generate_mips;
	out.size_mode = ABYSSAL_TEXTURE_SIZE_FIXED; // resolved size / taille résolue
	return out;
}

uint64_t fake_gpu_texture_logical_size(const renderer_texture_desc* desc)
{
	const abyssal_engine_texture_desc public_desc = public_texture_desc(desc);
	uint32_t levels = texture_mip_count(&public_desc);
	uint32_t w = desc->width;
	uint32_t h = desc->height;
	uint32_t texel_size = texture_format_texel_size(desc->format);
	uint64_t total = 0;
	for(uint32_t i = 0; i < levels; i++)
	{
		uint32_t lw = texture_level_extent(w, i);
		uint32_t lh = texture_level_extent(h, i);
		uint64_t reg = (uint64_t)texel_size * lw * lh;
		total += (reg + 255u) & ~(uint64_t)255u;
	}
	return total;
}

size_t renderer_texture_size(void)
{
	return sizeof(struct renderer_texture);
}

AbyssalReturnInfo renderer_texture_prepare(renderer* r, renderer_texture* texture, const renderer_texture_desc* desc,
                                           uint64_t* logical_bytes)
{
	if(NULL == r || !r->device)
		return CREATE_RETURN_INFO(ENGINE_STATE_EXCEPTION);
	if(NULL != r->gpu && 0u < r->gpu->fail_texture_prepares)
	{
		r->gpu->fail_texture_prepares--;
		return CREATE_RETURN_INFO(GPU_OUT_OF_MEMORY_EXCEPTION);
	}
	{
		renderer_device_caps caps;
		renderer_get_device_caps(r, &caps);
		const abyssal_engine_texture_desc public_desc = public_texture_desc(desc);
		AbyssalReturnCode st = texture_desc_validate(&public_desc);
		if(RETURN_SUCCESS != st)
			return CREATE_RETURN_INFO(st);
		st = texture_desc_check_device(&public_desc, &caps.texture);
		if(RETURN_SUCCESS != st)
			return CREATE_RETURN_INFO(st);
	}
	memset(texture, 0, sizeof(*texture));
	texture->desc = *desc;
	texture->levels = desc->mip_levels; // resolved by the engine (>= 1) / résolu par le moteur
	texture->logical_bytes = fake_gpu_texture_logical_size(desc);
	texture->prepared = 1;
	*logical_bytes = texture->logical_bytes;
	if(NULL != r->gpu)
	{
		r->gpu->textures_prepared++;
		r->gpu->texture_prepare_calls++;
	}
	return CREATE_RETURN_INFO(RETURN_SUCCESS);
}

AbyssalReturnInfo renderer_texture_bind_memory(renderer* r, renderer_texture* texture)
{
	if(NULL == r || !r->device)
		return CREATE_RETURN_INFO(ENGINE_STATE_EXCEPTION);
	if(NULL != r->gpu && 0u < r->gpu->fail_texture_binds)
	{
		r->gpu->fail_texture_binds--;
		return CREATE_RETURN_INFO(GPU_OUT_OF_MEMORY_EXCEPTION);
	}
	texture->storage = (unsigned char*)malloc((size_t)texture->logical_bytes);
	if(NULL == texture->storage)
		return CREATE_RETURN_INFO(MEMORY_ALLOCATION_EXCEPTION);

	{
		uint64_t off = 0;
		for(uint32_t i = 0; i < texture->levels; i++)
		{
			uint32_t lw = texture_level_extent(texture->desc.width, i);
			uint32_t lh = texture_level_extent(texture->desc.height, i);
			uint64_t sz = texture_region_bytes(texture->desc.format, lw, lh);
			texture->level_offsets[i] = (uint32_t)off;
			texture->level_sizes[i] = (uint32_t)sz;
			off += (sz + 255u) & ~(uint64_t)255u;
		}
	}
	texture->bound = 1;
	if(NULL != r->gpu)
	{
		r->gpu->textures_live++;
		r->gpu->texture_bytes_live += texture->logical_bytes;
		r->gpu->driver_allocations++;
	}
	return CREATE_RETURN_INFO(RETURN_SUCCESS);
}

void renderer_release_texture(renderer* r, renderer_texture* texture)
{
	(void)r;
	if(NULL == texture)
		return;
	if(texture->bound)
	{
		if(NULL != r->gpu)
		{
			r->gpu->textures_live--;
			r->gpu->texture_bytes_live -= texture->logical_bytes;
		}
		free(texture->storage);
		texture->storage = NULL;
		texture->bound = 0;
	}
	if(texture->prepared)
	{
		if(NULL != r->gpu)
		{
			r->gpu->textures_prepared--;
		}
		texture->prepared = 0;
	}
	memset(texture, 0, sizeof(*texture));
}

void renderer_cmd_texture_upload(renderer* r, const renderer_buffer* staging, renderer_texture* texture,
                                 const abyssal_engine_texture_region* region, int regenerate_mips)
{
	const unsigned char* src = fake_buffer_bytes(staging, 0);
	if(NULL != src && NULL != texture->storage)
	{
		uint32_t target_level = region->mip_level;
		uint32_t lw = texture_level_extent(texture->desc.width, target_level);
		uint32_t lh = texture_level_extent(texture->desc.height, target_level);
		uint32_t texel_size = texture_format_texel_size(texture->desc.format);
		uint64_t level_bytes = texture_region_bytes(texture->desc.format, lw, lh);
		unsigned char* dst = texture->storage + texture->level_offsets[target_level];

		if(region->width == lw && region->height == lh && region->x == 0 && region->y == 0)
		{
			memcpy(dst, src, (size_t)level_bytes);
		}
		else
		{
			uint32_t row_bytes = region->width * texel_size;
			uint32_t full_w = lw;
			for(uint32_t ry = 0; ry < region->height; ry++)
			{
				uint32_t dst_y = region->y + ry;
				if(dst_y >= lh)
					break;
				unsigned char* row_dst = dst + (dst_y * full_w + region->x) * texel_size;
				const unsigned char* row_src = src + ry * row_bytes;
				uint32_t copy_bytes = (region->x + region->width <= full_w) ? row_bytes : (full_w > region->x ? (full_w - region->x) * texel_size : 0);
				if(copy_bytes > 0)
					memcpy(row_dst, row_src, copy_bytes);
			}
		}

		if(regenerate_mips && target_level == 0 && texture->levels > 1)
		{
			for(uint32_t i = 1; i < texture->levels; i++)
			{
				uint32_t prev_w = texture_level_extent(texture->desc.width, i - 1);
				uint32_t prev_h = texture_level_extent(texture->desc.height, i - 1);
				uint32_t curr_w = texture_level_extent(texture->desc.width, i);
				uint32_t curr_h = texture_level_extent(texture->desc.height, i);
				const unsigned char* prev_data = texture->storage + texture->level_offsets[i - 1];
				unsigned char* curr_data = texture->storage + texture->level_offsets[i];

				for(uint32_t y = 0; y < curr_h; y++)
				{
					for(uint32_t x = 0; x < curr_w; x++)
					{
						uint32_t src_x = (2 * x < prev_w) ? (2 * x) : (prev_w - 1);
						uint32_t src_y = (2 * y < prev_h) ? (2 * y) : (prev_h - 1);
						const unsigned char* src_texel = prev_data + (src_y * prev_w + src_x) * texel_size;
						unsigned char* dst_texel = curr_data + (y * curr_w + x) * texel_size;
						memcpy(dst_texel, src_texel, texel_size);
					}
				}
			}
		}
	}
	texture->layout_state = 1;
	if(NULL != r->gpu)
	{
		r->gpu->texture_uploads++;
	}
	trace_text(r->gpu, "texture_upload\n");
}

void renderer_cmd_texture_initialize(renderer* r, renderer_texture* texture)
{
	if(NULL != texture && texture->layout_state == 0)
	{
		texture->layout_state = 1;
		if(NULL != r->gpu)
		{
			r->gpu->texture_initializes++;
		}
		trace_text(r->gpu, "texture_initialize\n");
	}
}

const unsigned char* fake_texture_level(const struct renderer_texture* t, uint32_t level)
{
	if(NULL == t || NULL == t->storage || level >= t->levels)
		return NULL;
	return t->storage + t->level_offsets[level];
}

int fake_texture_layout_ready(const struct renderer_texture* t)
{
	return (NULL != t && t->layout_state == 1) ? 1 : 0;
}

size_t renderer_sampler_size(void)
{
	return sizeof(struct renderer_sampler);
}

AbyssalReturnInfo renderer_sampler_create(renderer* r, renderer_sampler* sampler, const abyssal_engine_sampler_desc* desc,
                                          float anisotropy)
{
	if(NULL == r || !r->device)
		return CREATE_RETURN_INFO(ENGINE_STATE_EXCEPTION);
	if(NULL != r->gpu && 0u < r->gpu->fail_sampler_creates)
	{
		r->gpu->fail_sampler_creates--;
		return CREATE_RETURN_INFO(GPU_OUT_OF_MEMORY_EXCEPTION);
	}
	memset(sampler, 0, sizeof(*sampler));
	sampler->desc = *desc;
	sampler->anisotropy = anisotropy;
	sampler->live = 1;
	if(NULL != r->gpu)
	{
		r->gpu->samplers_live++;
		r->gpu->last_sampler_anisotropy = anisotropy;
	}
	return CREATE_RETURN_INFO(RETURN_SUCCESS);
}

void renderer_release_sampler(renderer* r, renderer_sampler* sampler)
{
	(void)r;
	if(NULL == sampler)
		return;
	if(sampler->live)
	{
		sampler->live = 0;
		if(NULL != r->gpu)
		{
			r->gpu->samplers_live--;
		}
	}
	memset(sampler, 0, sizeof(*sampler));
}

size_t renderer_set_layout_size(void)
{
	return sizeof(struct renderer_set_layout);
}

void renderer_set_layout_init(renderer_set_layout* layout, const set_layout_key* key)
{
	layout->key = key;
	layout->created = 0;
}

AbyssalReturnInfo renderer_set_layout_ensure(renderer* r, renderer_set_layout* layout)
{
	if(NULL == r || !r->device)
		return CREATE_RETURN_INFO(ENGINE_STATE_EXCEPTION);
	if(layout->created)
		return CREATE_RETURN_INFO(RETURN_SUCCESS);
	if(NULL != r->gpu && 0u < r->gpu->fail_set_layouts)
	{
		r->gpu->fail_set_layouts--;
		return CREATE_RETURN_INFO(GPU_OUT_OF_MEMORY_EXCEPTION);
	}
	layout->created = 1;
	if(NULL != r->gpu)
	{
		r->gpu->set_layouts_created++;
		r->gpu->set_layouts_live++;
	}
	return CREATE_RETURN_INFO(RETURN_SUCCESS);
}

void renderer_release_set_layout(renderer* r, renderer_set_layout* layout)
{
	(void)r;
	if(NULL == layout)
		return;
	if(layout->created)
	{
		layout->created = 0;
		if(NULL != r->gpu)
		{
			r->gpu->set_layouts_live--;
		}
	}
}

size_t renderer_descriptor_pool_size(void)
{
	return sizeof(struct renderer_descriptor_pool);
}

size_t renderer_binding_set_size(void)
{
	return sizeof(struct renderer_binding_set);
}

AbyssalReturnInfo renderer_descriptor_pool_create(renderer* r, renderer_descriptor_pool* pool, const descriptor_pool_counts* capacity)
{
	if(NULL == r || !r->device)
		return CREATE_RETURN_INFO(ENGINE_STATE_EXCEPTION);
	if(0u < r->fail_descriptor_pools)
	{
		r->fail_descriptor_pools--;
		return CREATE_RETURN_INFO(GPU_OUT_OF_MEMORY_EXCEPTION);
	}
	if(NULL != r->gpu && 0u < r->gpu->fail_descriptor_pools)
	{
		r->gpu->fail_descriptor_pools--;
		return CREATE_RETURN_INFO(GPU_OUT_OF_MEMORY_EXCEPTION);
	}
	memset(pool, 0, sizeof(*pool));
	pool->capacity = *capacity;
	pool->live = 1;
	if(NULL != r->gpu)
	{
		r->gpu->descriptor_pools_created++;
		r->gpu->descriptor_pools_live++;
	}
	return CREATE_RETURN_INFO(RETURN_SUCCESS);
}

void renderer_release_descriptor_pool(renderer* r, renderer_descriptor_pool* pool)
{
	(void)r;
	if(NULL == pool)
		return;
	if(pool->live)
	{
		pool->live = 0;
		if(NULL != r->gpu)
		{
			r->gpu->descriptor_pools_live--;
		}
	}
	memset(pool, 0, sizeof(*pool));
}

AbyssalReturnInfo renderer_binding_set_allocate(renderer* r, renderer_binding_set* set, renderer_descriptor_pool* pool,
                                                renderer_set_layout* layout, int* pool_full)
{
	*pool_full = 0;
	if(NULL == r || !r->device)
		return CREATE_RETURN_INFO(ENGINE_STATE_EXCEPTION);
	{
		AbyssalReturnInfo info = renderer_set_layout_ensure(r, layout);
		if(RETURN_SUCCESS != info.code)
			return info;
	}
	{
		descriptor_pool_counts need;
		descriptor_pool_need(layout->key->type_counts, &need);
		if(!descriptor_pool_fits(&(pool->capacity), &(pool->used), &need))
		{
			*pool_full = 1;
			return CREATE_RETURN_INFO(RETURN_SUCCESS);
		}
		if(NULL != r->gpu && 0u < r->gpu->fail_binding_set_allocs)
		{
			r->gpu->fail_binding_set_allocs--;
			return CREATE_RETURN_INFO(GPU_OUT_OF_MEMORY_EXCEPTION);
		}
		descriptor_pool_take(&(pool->used), &need);
		memset(set, 0, sizeof(*set));
		set->pool = pool;
		set->key = layout->key;
		set->need = need;
		set->live = 1;
		if(NULL != r->gpu)
		{
			r->gpu->binding_sets_live++;
		}
	}
	return CREATE_RETURN_INFO(RETURN_SUCCESS);
}

void renderer_binding_set_write(renderer* r, renderer_binding_set* set, const renderer_descriptor_write* writes, uint32_t count)
{
	uint32_t n = (count < FAKE_MAX_WRITES) ? count : FAKE_MAX_WRITES;
	uint32_t i = 0;
	for(i = 0; i < n; i++)
		set->writes[i] = writes[i];
	set->write_count = n;
	if(NULL != r->gpu)
	{
		r->gpu->descriptor_writes += count;
	}
}

const renderer_descriptor_write* fake_binding_set_writes(const struct renderer_binding_set* set, uint32_t* count)
{
	if(NULL == set)
	{
		*count = 0;
		return NULL;
	}
	*count = set->write_count;
	return set->writes;
}

void renderer_release_binding_set(renderer* r, renderer_binding_set* set)
{
	(void)r;
	if(NULL == set || !set->live)
		return;
	descriptor_pool_give(&(set->pool->used), &(set->need));
	set->live = 0;
	if(NULL != r->gpu)
	{
		r->gpu->binding_sets_live--;
	}
	memset(set, 0, sizeof(*set));
}

void renderer_cmd_bind_binding_set(renderer* r, const renderer_pipeline* pipeline, uint32_t set_index,
                                   const renderer_binding_set* set, uint32_t dynamic_offset_count, const uint32_t* dynamic_offsets)
{
	(void)pipeline;
	if(NULL != r->gpu)
	{
		uint32_t i = 0;
		r->gpu->binding_set_binds++;
		r->gpu->last_bind_set_index = set_index;
		r->gpu->last_bind_set = set;
		r->gpu->last_dynamic_offset_count = (dynamic_offset_count < 16) ? dynamic_offset_count : 16u;
		for(i = 0; i < r->gpu->last_dynamic_offset_count; i++)
		{
			r->gpu->last_dynamic_offsets[i] = dynamic_offsets[i];
		}
	}
	trace_text(r->gpu, "bind_set ");
	trace_u32(r->gpu, set_index);
	if(NULL != dynamic_offsets)
	{
		uint32_t i = 0;
		for(i = 0; i < dynamic_offset_count; i++)
		{
			trace_text(r->gpu, " ");
			trace_u32(r->gpu, dynamic_offsets[i]);
		}
	}
	trace_end(r->gpu);
}

void renderer_test_fail_descriptor_pools(renderer* r, uint32_t count)
{
	r->fail_descriptor_pools = count;
}

AbyssalReturnInfo renderer_test_read_texture(renderer* r, const renderer_texture* texture, uint32_t level, void* out, uint64_t size)
{
	if(NULL == r || !r->device)
		return CREATE_RETURN_INFO(ENGINE_STATE_EXCEPTION);
	if(NULL == texture || level >= texture->levels || texture->layout_state != 1 || size != texture->level_sizes[level] || NULL == texture->storage)
		return CREATE_RETURN_INFO(INVALID_PARAMETER_EXCEPTION);
	memcpy(out, texture->storage + texture->level_offsets[level], (size_t)size);
	return CREATE_RETURN_INFO(RETURN_SUCCESS);
}
