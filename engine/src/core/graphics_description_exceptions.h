/**
 * @file    graphics_description_exceptions.h
 * @brief   X-macro exception list of the application graphics descriptions
 *          (shader stages, pipeline layout).
 *
 * @details Aggregated by core/return_codes.h LAST, after RESOURCES_EXCEPTIONS,
 *          so every existing AbyssalReturnCode keeps its numeric value. New
 *          rows are only ever appended at the end of this table.
 *
 * @par Français
 *          Liste X-macro des exceptions des descriptions graphiques fournies
 *          par l'application (étages de shaders, pipeline layout), agrégée en
 *          dernier par return_codes.h : les valeurs existantes ne bougent pas ;
 *          on n'ajoute qu'en fin de table.
 *
 * @note    Abyssal Engine
 */

#ifndef GRAPHICS_DESCRIPTION_EXCEPTIONS_H
#define GRAPHICS_DESCRIPTION_EXCEPTIONS_H

/** Graphics description exception enumerators + messages. / Exceptions des descriptions graphiques + messages. */
#define GRAPHICS_DESCRIPTION_EXCEPTIONS \
	EXCEPTION(GRAPHICS_SHADER_STAGE_UNSUPPORTED_EXCEPTION, "Shader stage declared but not supported by the engine yet") \
	EXCEPTION(GRAPHICS_PIPELINE_LAYOUT_EXCEPTION,          "Pipeline layout description invalid (push constant range, descriptor set layout or binding)") \
	EXCEPTION(GRAPHICS_PIPELINE_LAYOUT_LIMIT_EXCEPTION,    "Pipeline layout exceeds the descriptor limits of the graphics device")

#endif /* GRAPHICS_DESCRIPTION_EXCEPTIONS_H */
