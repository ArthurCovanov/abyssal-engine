/**
 * @file    engine_textures.h
 * @brief   INTERNAL: textures and samplers of an engine instance through the
 *          central resource lifecycle (engine API v13, DESIGN-0003 step S6).
 *
 * @details Textures: validate -> slot + name (HOST) -> with the device: format
 *          checked against the GPU, image prepared (driver size) -> GPU
 *          reservation (budget checked BEFORE the memory exists) -> memory +
 *          view -> commit -> initial data staged (STAGING, a staging buffer
 *          per upload) or a layout initialization queued; without the device:
 *          the uncompressed size of every level is reserved in GPU (an
 *          estimate replaced by the driver size later) and the data waits in a
 *          CPU copy (STAGING). Pending uploads are recorded at the head of the
 *          next frame (or of an upload-only submit) and retired by frame
 *          serial. Destroy is deferred (retire queue, kinds TEXTURE and
 *          TEXTURE_UPLOAD) and never allocates. Samplers: slot (HOST only, no
 *          GPU memory), Vulkan object now or with the device, deferred
 *          destroy (kind SAMPLER). Every destroy moves engine->destroy_epoch
 *          so binding sets naming the resource stop being bindable. Creation
 *          paths allocate; engine_textures_record_uploads never does.
 *
 * @par Français
 *          Textures et samplers de l'instance via le cycle de vie central :
 *          envois en tête de frame, destruction différée.
 *
 * @note    Abyssal Engine
 */

#ifndef _INC_ENGINE_TEXTURES_H_
#define _INC_ENGINE_TEXTURES_H_

#include <stdint.h>

#include "core/engine_core.h"

/** Empty stores + retire handlers (no allocation). Called by engine_core_init. */
void engine_textures_init(abyssal_engine* engine);

abyssal_engine_status engine_core_create_texture(abyssal_engine* engine, const abyssal_engine_texture_desc* desc,
                                                 abyssal_engine_texture* out);
abyssal_engine_status engine_core_destroy_texture(abyssal_engine* engine, abyssal_engine_texture texture);
abyssal_engine_status engine_core_update_texture(abyssal_engine* engine, abyssal_engine_texture texture,
                                                 const abyssal_engine_texture_region* region, const void* data);
abyssal_engine_status engine_core_texture_status(const abyssal_engine* engine, abyssal_engine_texture texture);

abyssal_engine_status engine_core_create_sampler(abyssal_engine* engine, const abyssal_engine_sampler_desc* desc,
                                                 abyssal_engine_sampler* out);
abyssal_engine_status engine_core_destroy_sampler(abyssal_engine* engine, abyssal_engine_sampler sampler);
abyssal_engine_status engine_core_sampler_status(const abyssal_engine* engine, abyssal_engine_sampler sampler);

/** Device arrival: device capabilities read once, then the GPU part of every PENDING texture and sampler
 *  (a failure leaves it FAILED: its status returns it, ERROR log). */
void engine_textures_materialize_pending(abyssal_engine* engine);

/** Frame head (inside the command buffer being recorded): record the pending texture uploads, queue the
 *  records for retirement with the frame serial. No allocation. */
void engine_textures_record_uploads(abyssal_engine* engine);

/**
 * Swapchain-sized render targets (API v14) follow the swapchain extent: when it
 * changed since their last build (or one waits for its first image), each
 * gets a new image of the new size through the normal reservation (refused or
 * failed: left without image, FAILED with the status, WARNING, retried at the
 * next extent change), its old image released at once (the swapchain
 * recreation waited for the device), and the binding sets naming them are
 * rewritten. Steady state: two comparisons. Allocates only when the extent
 * changed (creation-path exception of a swapchain recreation).
 */
void engine_textures_follow_swapchain(abyssal_engine* engine);

/** Pending texture uploads (0 = nothing to record). */
uint32_t engine_textures_pending_uploads(const abyssal_engine* engine);

/** Teardown (device idle, retire queue flushed): uploads, leaked textures and samplers (WARNING each). */
void engine_textures_teardown(abyssal_engine* engine);

#endif /* _INC_ENGINE_TEXTURES_H_ */
