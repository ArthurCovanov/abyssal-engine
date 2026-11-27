/**
 * @file    engine_tuning.h
 * @brief   INTERNAL: the single place of the initial values of the engine
 *          tunable parameters.
 *
 * @details Design DESIGN-0003 A.5: numeric parameters (pool block size,
 *          later ring sizes, GPU block sizes, retire budget...) are INITIAL
 *          values to measure and adjust, never architecture constraints. They
 *          are defined once, in engine_tuning_defaults; modules receive the
 *          values from the instance's engine_tuning and tests may override
 *          any field. A field is added by the step that uses it.
 *
 * @par Français
 *          Seul endroit des valeurs initiales des paramètres réglables du
 *          moteur (valeurs de départ à mesurer, jamais structurantes).
 *
 * @note    Abyssal Engine
 */

#ifndef _INC_ENGINE_TUNING_H_
#define _INC_ENGINE_TUNING_H_

#include <stdint.h>

/** Tunable parameters of an engine instance. / Paramètres réglables. */
typedef struct engine_tuning
{
	uint32_t pool_chunk_slots;  /**< Slots per block a resource pool grows by (start: 64). */
	uint32_t retire_per_frame;  /**< Deferred destructions released per frame_begin at most (start: 64);
	                                 the rest stays queued for the next frames, never dropped. 0 = none on
	                                 the frame path (only after a device wait or at destroy). */
} engine_tuning;

/** Fill tuning with the initial values. / Valeurs initiales. */
void engine_tuning_defaults(engine_tuning* tuning);

#endif /* _INC_ENGINE_TUNING_H_ */
