/**
 * @file    gpu_resource_exceptions.h
 * @brief   X-macro exception list of the GPU resources: GPU memory and
 *          buffers (engine API v11, DESIGN-0003 step S4), memory budgets
 *          (API v12, step S5).
 *
 * @details Aggregated by core/return_codes.h LAST, after FRAME_EXCEPTIONS,
 *          so every existing AbyssalReturnCode keeps its numeric value. New
 *          rows are only ever appended at the end of this table.
 *
 * @par Français
 *          Liste X-macro des exceptions des ressources GPU (mémoire GPU,
 *          buffers), agrégée en dernier par return_codes.h : les valeurs
 *          existantes ne bougent pas ; on n'ajoute qu'en fin de table.
 *
 * @note    Abyssal Engine
 */

#ifndef GPU_RESOURCE_EXCEPTIONS_H
#define GPU_RESOURCE_EXCEPTIONS_H

/** GPU resource exception enumerators + messages. / Exceptions des ressources GPU + messages. */
#define GPU_RESOURCE_EXCEPTIONS \
	EXCEPTION(GPU_OUT_OF_MEMORY_EXCEPTION,       "GPU memory allocation failed (driver out of device or host memory, or allocation count limit)") \
	EXCEPTION(GRAPHICS_BUFFER_EXCEPTION,         "Buffer description or update invalid (size, usage, update rate, data or range)") \
	EXCEPTION(GRAPHICS_BUFFER_UNREADY_EXCEPTION, "Buffer has no GPU storage (no graphics device yet, or its creation on the device failed)") \
	EXCEPTION(GRAPHICS_VERTEX_BINDING_EXCEPTION, "Vertex or index buffer binding invalid or not matching the bound pipeline (binding, usage, offset, index type or range)") \
	EXCEPTION(MEMORY_BUDGET_EXCEEDED_EXCEPTION,  "Memory request refused by the controlled memory policy (category or total budget exceeded)")

#endif /* GPU_RESOURCE_EXCEPTIONS_H */
