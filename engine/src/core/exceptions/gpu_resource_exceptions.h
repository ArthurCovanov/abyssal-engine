/**
 * @file    gpu_resource_exceptions.h
 * @brief   X-macro exception list of the GPU resources: GPU memory and
 *          buffers (engine API v11, DESIGN-0003 step S4), memory budgets
 *          (API v12, step S5), textures, samplers, binding sets and the
 *          transient uniform ring (API v13, step S6).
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
	EXCEPTION(MEMORY_BUDGET_EXCEEDED_EXCEPTION,  "Memory request refused by the controlled memory policy (category or total budget exceeded)") \
	EXCEPTION(GRAPHICS_TEXTURE_EXCEPTION,        "Texture description or update invalid (format, size, mip levels, usage, mip generation, data or region)") \
	EXCEPTION(GRAPHICS_TEXTURE_UNSUPPORTED_EXCEPTION, "Texture format, usage or mip generation not supported by the engine yet or by the graphics device") \
	EXCEPTION(GRAPHICS_SAMPLER_EXCEPTION,        "Sampler description invalid (filter, mipmap mode, address mode, anisotropy, LOD range or bias)") \
	EXCEPTION(GRAPHICS_BINDING_SET_EXCEPTION,    "Binding set description or update invalid (layout, missing or extra entry, resource type, usage, offset or range)") \
	EXCEPTION(GRAPHICS_BINDING_SET_INCOMPATIBLE_EXCEPTION, "Binding set not compatible with the bound pipeline layout, required set not bound, or dynamic offsets invalid") \
	EXCEPTION(GRAPHICS_RESOURCE_UNREADY_EXCEPTION, "Texture, sampler or binding set has no GPU object (no graphics device yet, or its creation on the device failed)") \
	EXCEPTION(TRANSIENT_RING_EXHAUSTED_EXCEPTION, "Transient uniform ring full for this frame (request refused whole), ring ceiling reached, or no ring") \
	EXCEPTION(GRAPHICS_PASS_INCOMPATIBLE_EXCEPTION, "Pipeline attachments (colour formats, depth format, sample count) differ from the targets of the current pass") \
	EXCEPTION(GRAPHICS_PASS_TARGET_SAMPLED_EXCEPTION, "Binding set names a render target of the current pass (a pass cannot sample its own targets)") \
	EXCEPTION(ASSET_UNSUPPORTED_EXCEPTION,       "Asset content not supported by this build (no codec for its format, e.g. PNG or Ogg Vorbis) or not usable as the requested asset type") \
	EXCEPTION(GRAPHICS_SAMPLER_UNSUPPORTED_EXCEPTION, "Sampler anisotropy (max_anisotropy above 1) requested but the graphics device has no samplerAnisotropy feature")

#endif /* GPU_RESOURCE_EXCEPTIONS_H */
