/**
 * @file    graphics_description_exceptions.h
 * @brief   X-macro exception list of the application graphics descriptions
 *          (shader stages, pipeline layout, vertex input, pipeline states,
 *          graphics pipelines) and of the Vulkan version requirement.
 *
 * @details Aggregated by core/return_codes.h LAST, after RESOURCES_EXCEPTIONS,
 *          so every existing AbyssalReturnCode keeps its numeric value. New
 *          rows are only ever appended at the end of this table.
 *          GRAPHICS_PIPELINE_CAPACITY_EXCEPTION is no longer returned since
 *          engine API v9 (pipelines are allocated on demand); its row stays
 *          so that the following values do not move.
 *
 * @par Français
 *          Liste X-macro des exceptions des descriptions graphiques fournies
 *          par l'application (étages de shaders, pipeline layout, entrées vertex, états du pipeline, pipelines graphiques), agrégée en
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
	EXCEPTION(GRAPHICS_PIPELINE_LAYOUT_LIMIT_EXCEPTION,    "Pipeline layout exceeds the descriptor limits of the graphics device") \
	EXCEPTION(GRAPHICS_VERTEX_INPUT_EXCEPTION,             "Vertex input description invalid (vertex buffer binding or vertex attribute)") \
	EXCEPTION(GRAPHICS_VERTEX_INPUT_LIMIT_EXCEPTION,       "Vertex input exceeds the vertex input limits of the graphics device") \
	EXCEPTION(GRAPHICS_PIPELINE_STATE_EXCEPTION,           "Pipeline state description invalid (topology, rasterization, depth, blending or multisampling)") \
	EXCEPTION(GRAPHICS_PIPELINE_STATE_UNSUPPORTED_EXCEPTION, "Pipeline state declared but not supported by the engine yet") \
	EXCEPTION(GRAPHICS_PIPELINE_ATTACHMENT_EXCEPTION,      "Graphics pipeline attachments invalid (colour attachment count or format)") \
	EXCEPTION(GRAPHICS_PIPELINE_CAPACITY_EXCEPTION,        "No free graphics pipeline slot, or description larger than the per-pipeline memory") \
	EXCEPTION(GRAPHICS_PIPELINE_HANDLE_EXCEPTION,          "Unknown or destroyed graphics pipeline handle") \
	EXCEPTION(GRAPHICS_VULKAN_VERSION_EXCEPTION,           "Vulkan 1.1 is required: the Vulkan loader or every graphics device is older")

#endif /* GRAPHICS_DESCRIPTION_EXCEPTIONS_H */
