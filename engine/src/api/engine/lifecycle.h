#ifndef ABYSSAL_ENGINE_API_LIFECYCLE_H
#define ABYSSAL_ENGINE_API_LIFECYCLE_H

#include "config.h"

#if defined(__cplusplus) && !defined(_INC_ABYSSAL_ENGINE_H_)
extern "C"
{
#endif
/* ------------------------------------------------------------------ */
/* Lifecycle                                                           */
/* ------------------------------------------------------------------ */

/**
 * [engine thread: the calling thread becomes the engine thread]
 * Prepare CPU state only: no Vulkan call, no file IO. ONE allocation from
 * config.allocator holds the central state with the copies of the settings
 * strings; the allocator is kept for every later allocation of the instance.
 * Then config.app->init runs (when set). On success *out points to the state.
 * Vulkan objects are created at the first ABYSSAL_EV_SURFACE_CREATED (a
 * Vulkan loader or GPU below Vulkan 1.1 fails that event with
 * GRAPHICS_VULKAN_VERSION_EXCEPTION).
 * Errors: NULL_POINTER_EXCEPTION, INVALID_PARAMETER_EXCEPTION (api_version,
 * max_pending_events > 65536, allocator with only one callback set, state
 * size overflow, extension count without names), MEMORY_ALLOCATION_EXCEPTION
 * (the allocator returned NULL; nothing is kept), or the status of a failed
 * app->init (the instance is then destroyed, nothing is kept).
 */
abyssal_engine_status abyssal_engine_create(const abyssal_engine_host* host,
                                            const abyssal_engine_config* config,
                                            abyssal_engine** out);

/**
 * [engine thread, any state] config.app->shutdown (when init succeeded),
 * then wait for the device, release every destroyed object still waiting for
 * the GPU, destroy the pipelines still alive (one WARNING log line each: a
 * leak of the application), release every GPU object (swapchain, surface,
 * device, instance), then release every host allocation through
 * config.allocator, the central state last. A frame left open is abandoned
 * (nothing presented). Call it while the native window still exists. The
 * engine pointer is invalid afterwards (like a freed pointer). NULL is a no-op.
 * With the debug thread check, a call from another thread is refused (nothing
 * is released, abyssal_engine_last_error = ENGINE_THREAD_EXCEPTION, ERROR log).
 */
void abyssal_engine_destroy(abyssal_engine* engine);

/** File/line/code of the last failure of this instance (code RETURN_SUCCESS if none). */
AbyssalReturnInfo abyssal_engine_last_error(const abyssal_engine* engine);

#if defined(__cplusplus) && !defined(_INC_ABYSSAL_ENGINE_H_)
}
#endif

#endif /* ABYSSAL_ENGINE_API_LIFECYCLE_H */
