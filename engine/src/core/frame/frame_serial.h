/**
 * @file    frame_serial.h
 * @brief   INTERNAL: GPU frame serial numbers (pure bookkeeping, no Vulkan).
 *
 * @details Design DESIGN-0003 §3.1 and A.4. One graphics queue and one fence
 *          per frame in flight: a signalled fence covers everything submitted
 *          before it, so the completed serial is monotonic.
 *            recording   serial of the open frame; between frames, the serial
 *                        of the last frame (0 before the first). A destroyed
 *                        resource is queued with it: it is >= every submit
 *                        that may have referenced the resource.
 *            submitted   serial of the last successful submit (0 = none).
 *            slot_serial serial of the last submit of each frame-in-flight
 *                        slot (the one its fence will signal).
 *            completed   every serial <= completed is finished on the GPU.
 *          A frame without a submit (skipped, failed recording or submit)
 *          still consumes its number: it has no GPU work, so it is finished as
 *          soon as every submit before it is (completed >= submitted), and no
 *          entry can stay blocked behind it.
 *
 * @par Français
 *          Numéros de série GPU des frames : en cours d'enregistrement,
 *          soumis, terminé (monotone) ; une frame sans soumission consomme
 *          son numéro et se termine avec la précédente.
 *
 * @note    Abyssal Engine
 */

#ifndef _INC_FRAME_SERIAL_H_
#define _INC_FRAME_SERIAL_H_

#include <stdint.h>

/** Frame-in-flight slots tracked (= RENDERER_FRAMES_IN_FLIGHT, checked by the engine core). */
#define FRAME_SERIAL_SLOTS 2u

/** Serial state of an engine instance. Fields are read by tests. */
typedef struct frame_serial
{
	uint64_t recording;                        /**< Open frame, or last frame when none is open. */
	uint64_t submitted;                        /**< Last submitted serial (0 = none). */
	uint64_t completed;                        /**< Every serial <= completed is finished. */
	uint64_t slot_serial[FRAME_SERIAL_SLOTS];  /**< Last serial submitted on each slot. */
	uint8_t open;                              /**< A frame is open (between begin and end). */
} frame_serial;

/** Zero state: nothing recorded, nothing submitted, serial 0 complete. */
void frame_serial_init(frame_serial* serials);

/** A frame opens: recording + 1. @return the new recording serial. */
uint64_t frame_serial_begin(frame_serial* serials);

/** The open frame was submitted on frame slot `slot` (< FRAME_SERIAL_SLOTS). */
void frame_serial_submitted(frame_serial* serials, uint32_t slot);

/**
 * @brief   Fence states read at frame_begin: bit k of signalled_mask = the
 *          fence of slot k is signalled. completed = max(completed, the serial
 *          of every signalled slot), then the serials without GPU work are
 *          completed when nothing submitted is pending.
 *
 * @par Français
 *          État des fences : met à jour le numéro terminé.
 */
void frame_serial_fences(frame_serial* serials, uint32_t signalled_mask);

/** The whole device was waited idle (swapchain recreation, surface loss,
 *  teardown): every submit is finished. */
void frame_serial_device_idle(frame_serial* serials);

/** The open frame ends (its serial stays the destroy serial until the next begin). */
void frame_serial_end(frame_serial* serials);

/** Serial a resource destroyed now must wait for (= recording). */
uint64_t frame_serial_destroy_serial(const frame_serial* serials);

#endif /* _INC_FRAME_SERIAL_H_ */
