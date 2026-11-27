/**
 * @file    engine_tuning.c
 * @brief   Initial values of the engine tunable parameters (only place).
 *
 * @par Français
 *          Valeurs initiales des paramètres réglables (seul endroit).
 *
 * @note    Abyssal Engine
 */

#include "core/engine_tuning.h"

void engine_tuning_defaults(engine_tuning* tuning)
{
	tuning->pool_chunk_slots = 64u;
	tuning->retire_per_frame = 64u;
}
