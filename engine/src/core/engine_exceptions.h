/**
 * @file    engine_exceptions.h
 * @brief   X-macro exception list of the frame API (phase B additions).
 *
 * @details Aggregated by core/return_codes.h AFTER GRAPHICS_EXCEPTIONS, so
 *          every existing AbyssalReturnCode keeps its numeric value. New rows
 *          are only ever appended at the end of this table.
 *
 * @par Français
 *          Liste X-macro des exceptions de l'API frame (ajouts phase B),
 *          agrégée en dernier par return_codes.h : les valeurs existantes ne
 *          bougent pas ; on n'ajoute qu'en fin de table.
 *
 * @note    Abyssal Engine
 */

/* ENGINE_MEMORY_EXCEPTION is no longer returned since engine API v9 (no host
 * memory block: allocation failures are MEMORY_ALLOCATION_EXCEPTION); the row
 * stays so that the following values do not move. */

#ifndef ENGINE_EXCEPTIONS_H
#define ENGINE_EXCEPTIONS_H

/** Engine API exception enumerators + messages. / Exceptions de l'API moteur + messages. */
#define ENGINE_EXCEPTIONS \
	EXCEPTION(ENGINE_MEMORY_EXCEPTION,        "Engine memory block missing, too small or misaligned") \
	EXCEPTION(ENGINE_STATE_EXCEPTION,         "Engine call not allowed in the current state") \
	EXCEPTION(GRAPHICS_SURFACE_EXCEPTION,     "Graphic surface lost or unusable") \
	EXCEPTION(GRAPHICS_DEVICE_LOST_EXCEPTION, "Graphic device lost") \
	EXCEPTION(GRAPHICS_SHADER_EXCEPTION,      "Shader description invalid (SPIR-V code, stage, entry point or stage set)")

#endif /* ENGINE_EXCEPTIONS_H */
