/**
 * @file    device_object_state.h
 * @brief   INTERNAL: life of the GPU part of a run-time object created
 *          before or after the graphics device exists (textures, samplers,
 *          binding sets; buffers keep their own buffer_state with the same values).
 *
 * @par Français
 *          Cycle de vie de la partie GPU d'un objet créé avant ou après
 *          l'existence du device.
 *
 * @note    Abyssal Engine
 */

#ifndef _INC_DEVICE_OBJECT_STATE_H_
#define _INC_DEVICE_OBJECT_STATE_H_

/** State of the GPU part of an object. */
typedef enum device_object_state
{
	DEVICE_OBJECT_PENDING = 0,  /**< No device yet: created on the device when it appears. */
	DEVICE_OBJECT_READY,        /**< GPU part created. */
	DEVICE_OBJECT_FAILED        /**< Its creation on the device failed: unusable until destroyed (or updated). */
} device_object_state;

#endif /* _INC_DEVICE_OBJECT_STATE_H_ */
