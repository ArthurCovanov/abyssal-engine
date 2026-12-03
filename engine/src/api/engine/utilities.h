#ifndef ABYSSAL_ENGINE_API_UTILITIES_H
#define ABYSSAL_ENGINE_API_UTILITIES_H

#include "core.h"

#if defined(__cplusplus) && !defined(_INC_ABYSSAL_ENGINE_H_)
extern "C"
{
#endif
/* ------------------------------------------------------------------ */
/* Stateless utilities                                                 */
/* ------------------------------------------------------------------ */

#define ABYSSAL_ENGINE_GPU_NAME_SIZE 256

typedef struct abyssal_engine_gpu
{
	uint32_t vendor_id;                          /**< VkPhysicalDeviceProperties::vendorID. */
	uint32_t device_id;                          /**< VkPhysicalDeviceProperties::deviceID. */
	char name[ABYSSAL_ENGINE_GPU_NAME_SIZE];     /**< deviceName (UTF-8). */
} abyssal_engine_gpu;

/** Enumerate the Vulkan physical devices (plain instance, no surface), in
 *  enumeration order; *count = total even when > capacity. Every device is
 *  listed, including those below Vulkan 1.1 that the engine refuses to use.
 *  gpu_size is the caller's sizeof(gpus[0]) (size negotiation, API v16,
 *  docs/engine-contract.md §8.20): element i is written at
 *  (char*)gpus + i * gpu_size, each with the engine's struct when gpu_size >=
 *  sizeof(it) (the bytes after it untouched) or exactly a published snapshot
 *  prefix (none below v16); any other size is refused before Vulkan is
 *  touched. gpus NULL with capacity 0 only counts (gpu_size ignored).
 *  Errors: NULL_POINTER_EXCEPTION (count NULL, or gpus NULL with capacity > 0),
 *  INVALID_PARAMETER_EXCEPTION (gpu_size refused, nothing written),
 *  GRAPHICS_VULKAN_VERSION_EXCEPTION (Vulkan loader below 1.1),
 *  GRAPHICS_INIT_EXCEPTION (Vulkan unavailable). */
abyssal_engine_status abyssal_engine_list_gpus(abyssal_engine_gpu* gpus, uint32_t gpu_size, size_t capacity, size_t* count);

/** Library version string ("1.0.0"). */
const char* abyssal_engine_version(void);

#if defined(__cplusplus) && !defined(_INC_ABYSSAL_ENGINE_H_)
}
#endif

#endif /* ABYSSAL_ENGINE_API_UTILITIES_H */
