/**
 * @file    frame_exceptions.h
 * @brief   X-macro exception list of the frame primitives and the command
 *          encoder (engine API v10).
 *
 * @details Aggregated by core/return_codes.h LAST, after
 *          GRAPHICS_DESCRIPTION_EXCEPTIONS, so every existing
 *          AbyssalReturnCode keeps its numeric value. New rows are only ever
 *          appended at the end of this table.
 *
 * @par Français
 *          Liste X-macro des exceptions des primitives de frame et de
 *          l'encodeur de commandes, agrégée en dernier par return_codes.h :
 *          les valeurs existantes ne bougent pas ; on n'ajoute qu'en fin de
 *          table.
 *
 * @note    Abyssal Engine
 */

#ifndef FRAME_EXCEPTIONS_H
#define FRAME_EXCEPTIONS_H

/** Frame / command encoder exception enumerators + messages. / Exceptions des frames et de l'encodeur + messages. */
#define FRAME_EXCEPTIONS \
	EXCEPTION(ENGINE_THREAD_EXCEPTION,             "Engine function called from another thread than the engine thread") \
	EXCEPTION(GRAPHICS_COMMAND_EXCEPTION,          "Invalid draw command (no pipeline bound, push constants outside the layout, viewport, scissor or draw)") \
	EXCEPTION(GRAPHICS_PIPELINE_UNBUILT_EXCEPTION, "Graphics pipeline bound while not built (its build failed)") \
	EXCEPTION(GRAPHICS_PASS_EXCEPTION,             "Pass description invalid or not supported yet")

#endif /* FRAME_EXCEPTIONS_H */
