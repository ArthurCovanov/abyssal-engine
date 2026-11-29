/**
 * @file    submit_serials.h
 * @brief   INTERNAL: serials of the renderer queue submits and the wait an
 *          acquired swapchain image needs (pure bookkeeping, no Vulkan).
 *
 * @details Same rules as the engine frame serials (core/frame/frame_serial.h,
 *          DESIGN-0003 S3), at the level of the backend that owns the fences
 *          and the swapchain images. One graphics queue, one fence per frame
 *          slot, every submit of a slot signals its fence:
 *            submitted   serial of the last successful submit (0 = none);
 *                        each submit takes submitted + 1.
 *            slot        serial of the last submit of each slot (the one its
 *                        fence will signal).
 *            completed   every serial <= completed is finished on the GPU
 *                        (a signalled fence covers every earlier submit).
 *          A slot is reused only after its fence was waited (frame wait), so
 *          a serial that is no longer the last one of its slot is complete.
 *
 *          Swapchain images: the backend stores, per image, the serial of the
 *          last submit that rendered to it (0 = never used: a new swapchain
 *          starts with zeros). Before reusing an acquired image it waits only
 *          for THAT submit: submit_serials_image_wait() returns the slot whose
 *          fence signals it, or SUBMIT_SERIALS_NO_WAIT when it is already
 *          complete. Storing the fence handle instead (classic per-image
 *          fence table) is wrong with more images than slots: the slot fence
 *          is re-submitted meanwhile, so the wait covers a LATER frame (with
 *          3 images and 2 slots, the previous one) and frames do not overlap.
 *
 * @par Français
 *          Numéros de série des soumissions du renderer et attente nécessaire
 *          pour réutiliser une image de swapchain : seulement la soumission
 *          qui l'a utilisée en dernier, jamais une frame plus récente.
 *
 * @note    Abyssal Engine
 */

#ifndef _INC_SUBMIT_SERIALS_H_
#define _INC_SUBMIT_SERIALS_H_

#include <stdint.h>

/** Frame slots tracked (= ABYSSAL_MAX_FRAMES_IN_FLIGHT, checked by the Vulkan renderer). */
#define SUBMIT_SERIALS_SLOTS 2u

/** submit_serials_image_wait: the image needs no wait. */
#define SUBMIT_SERIALS_NO_WAIT UINT32_MAX

/** Submit serial state of one device. Fields are read by tests. */
typedef struct submit_serials
{
	uint64_t submitted;                   /**< Last submitted serial (0 = none). */
	uint64_t completed;                   /**< Every serial <= completed is finished. */
	uint64_t slot[SUBMIT_SERIALS_SLOTS];  /**< Last serial submitted on each slot (0 = none). */
} submit_serials;

/** Zero state (new device): nothing submitted, serial 0 complete. */
void submit_serials_init(submit_serials* serials);

/**
 * @brief   A submit on `slot` succeeded (its fence will signal it).
 * @return  The serial of that submit (> 0), 0 when slot is out of range
 *          (nothing recorded).
 */
uint64_t submit_serials_submit(submit_serials* serials, uint32_t slot);

/** The fence of `slot` was seen signalled (waited or polled): its last
 *  submit, and every earlier one, is complete. Out of range: ignored. */
void submit_serials_slot_signalled(submit_serials* serials, uint32_t slot);

/** The device was waited idle: every submit is complete. */
void submit_serials_device_idle(submit_serials* serials);

/** 1 when `serial` is complete (0 = never submitted: complete). */
int submit_serials_is_complete(const submit_serials* serials, uint64_t serial);

/**
 * @brief   Wait needed before reusing a swapchain image whose last submit has
 *          serial image_serial (0 = never used).
 * @return  The slot whose fence must be waited, or SUBMIT_SERIALS_NO_WAIT when
 *          that submit is complete (or was superseded on its slot, which
 *          implies the slot fence was waited before the reuse).
 */
uint32_t submit_serials_image_wait(const submit_serials* serials, uint64_t image_serial);

/** Slots whose last submit is not known complete (0..SUBMIT_SERIALS_SLOTS). */
uint32_t submit_serials_pending(const submit_serials* serials);

#endif /* _INC_SUBMIT_SERIALS_H_ */
