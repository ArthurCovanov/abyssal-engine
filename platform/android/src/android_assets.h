/**
 * @file    android_assets.h
 * @brief   APK asset reads for the host: the application's SPIR-V shaders.
 *
 * @details Android counterpart of platform/glfw resources/file_loader.c. The
 *          engine does no file IO: the platform reads the SPIR-V modules from
 *          the APK with AAssetManager into shader descriptions that the
 *          application passes to abyssal_engine_create_graphics_pipeline (in
 *          its init callback); the engine copies them, so the caller frees
 *          them right after (android_assets_free_shaders).
 *          Buffers come from malloc (aligned for uint32_t SPIR-V words).
 *
 * @par Français
 *          Lecture des assets de l'APK (SPIR-V de l'application) avec
 *          AAssetManager, transmis au moteur à la création du pipeline.
 *
 * @note    Abyssal Engine
 */

#ifndef _INC_ANDROID_ASSETS_H_
#define _INC_ANDROID_ASSETS_H_

#include <stddef.h>
#include <stdint.h>

#include <android/asset_manager.h>

#include "engine.h"

#ifdef __cplusplus
extern "C"
{
#endif

/** Read a whole asset (path relative to the APK assets/ root) into a malloc'd buffer. */
abyssal_engine_status android_assets_read(AAssetManager* manager, const char* path, void** data, size_t* size);

/** Fill out with the host file source of the engine asset layer (engine API
 *  v15, abyssal_engine_config.assets.source): read = android_assets_read on
 *  manager (paths relative to the APK assets/ root), release = free. manager
 *  must outlive the engine. */
void android_assets_file_source(AAssetManager* manager, abyssal_engine_file_source* out);

/** One SPIR-V asset of the application and how the engine uses it. */
typedef struct android_shader_asset
{
	abyssal_engine_shader_stage stage;  /**< Pipeline stage of the module. */
	const char* path;                   /**< Asset path, relative to the APK assets/ root. */
	const char* entry_point;            /**< Entry point name (stored as is in the description). */
} android_shader_asset;

/** Read count SPIR-V assets into shaders[0..count-1] (stage and entry point
 *  from assets[i], code owned by the caller). All or none: on error the
 *  buffers already read are freed and shaders[] is zeroed. The engine checks
 *  and copies the descriptions at abyssal_engine_create. */
abyssal_engine_status android_assets_load_shaders(AAssetManager* manager,
                                                  const android_shader_asset* assets,
                                                  uint32_t count,
                                                  abyssal_engine_shader_desc* shaders);

/** Free the code buffers of android_assets_load_shaders and zero shaders[0..count-1]. */
void android_assets_free_shaders(abyssal_engine_shader_desc* shaders, uint32_t count);

#ifdef __cplusplus
}
#endif

#endif /* _INC_ANDROID_ASSETS_H_ */
