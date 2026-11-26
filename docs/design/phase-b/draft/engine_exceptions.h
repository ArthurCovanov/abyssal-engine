/*
 * STATUS: historical design draft (stage B1). Not built.
 * Superseded by docs/architecture.md and engine/src/api/engine.h (API v3).
 * Known differences from the code as implemented:
 *   - API version is 3 (this draft is 2 where versioned).
 *   - resources_dir removed; config.shaders (SPIR-V blobs) added.
 *   - host.read_file removed; engine does no file IO (host loads shaders).
 *   - create copies shader words into the memory block; pipeline at first
 *     ABYSSAL_EV_SURFACE_CREATED; GRAPHICS_SHADER_EXCEPTION on bad SPIR-V.
 *   - Shaders owned by apps/platform demo (build-time .spv); engine owns pipeline.
 *   - Public header: engine/src/api/engine.h -> abyssal_engine/engine.h.
 *   - Android host is Vulkan (not EGL), same engine.h API.
 *   - memory/arena (not memory_layout); input state in simulation/sim_state.
 * See docs/architecture.md, docs/engine-contract.md §8, docs/CONVENTIONS.md.
 */

/**
 * @file    engine_exceptions.h
 * @brief   DRAFT (phase B1, not built) — new X-macro rows for the engine API.
 *
 * @details Target: engine/src/core/engine_exceptions.h, aggregated by
 *          core/return_codes.h AFTER GRAPHICS_EXCEPTIONS so that every
 *          existing AbyssalReturnCode keeps its numeric value. All phase B
 *          additions (engine and graphics) are grouped in this one table.
 *
 *          Existing rows reused as-is by the new API: RETURN_SUCCESS,
 *          RETURN_ERROR, NULL_POINTER_EXCEPTION, MEMORY_ALLOCATION_EXCEPTION,
 *          INVALID_PARAMETER_EXCEPTION, FILE_NOT_FOUND_EXCEPTION,
 *          WINDOW_LAYER_EXCEPTION / WINDOW_LAYER_SURFACE_CREATION_EXCEPTION
 *          (platform/glfw), GRAPHICS_INIT_EXCEPTION, GRAPHICS_RENDER_EXCEPTION.
 *
 * @note    Abyssal Engine
 */

#ifndef ENGINE_EXCEPTIONS_H
#define ENGINE_EXCEPTIONS_H

#define ENGINE_EXCEPTIONS \
	EXCEPTION(ENGINE_MEMORY_EXCEPTION,       "Engine memory block missing, too small or misaligned") \
	EXCEPTION(ENGINE_STATE_EXCEPTION,        "Engine call not allowed in the current state") \
	EXCEPTION(GRAPHICS_SURFACE_EXCEPTION,    "Graphic surface lost or unusable") \
	EXCEPTION(GRAPHICS_DEVICE_LOST_EXCEPTION, "Graphic device lost")

#endif /* ENGINE_EXCEPTIONS_H */
