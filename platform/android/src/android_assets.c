/**
 * @file    android_assets.c
 * @brief   AAssetManager whole-asset reads and SPIR-V loading (see android_assets.h).
 *
 * @par Français
 *          Lecture d'assets entiers et chargement des SPIR-V via AAssetManager.
 *
 * @note    Abyssal Engine
 */

#include <stdint.h>
#include <stdlib.h>
#include <string.h>

#include <android/asset_manager.h>
#include <android/log.h>

#include "android_assets.h"

#define ANDROID_ASSETS_LOG_TAG "AbyssalAndroid"

abyssal_engine_status android_assets_read(AAssetManager* manager, const char* path, void** data, size_t* size)
{
	AAsset* asset = NULL;
	off_t length = 0;
	void* buffer = NULL;
	int got = 0;

	if(NULL != data)
		*data = NULL;
	if(NULL != size)
		*size = 0;
	if(NULL == manager || NULL == path || NULL == data || NULL == size)
		return NULL_POINTER_EXCEPTION;

	asset = AAssetManager_open(manager, path, AASSET_MODE_BUFFER);
	if(NULL == asset)
	{
		__android_log_print(ANDROID_LOG_ERROR, ANDROID_ASSETS_LOG_TAG, "asset '%s' not found in the APK", path);
		return FILE_NOT_FOUND_EXCEPTION;
	}
	length = AAsset_getLength(asset);
	if(0 >= length)
	{
		__android_log_print(ANDROID_LOG_ERROR, ANDROID_ASSETS_LOG_TAG, "asset '%s' is empty", path);
		AAsset_close(asset);
		return EMPTY_DATAS_EXCEPTION;
	}
	buffer = malloc((size_t)length);
	if(NULL == buffer)
	{
		AAsset_close(asset);
		return MEMORY_ALLOCATION_EXCEPTION;
	}
	got = AAsset_read(asset, buffer, (size_t)length);
	AAsset_close(asset);
	if(got != (int)length)
	{
		__android_log_print(ANDROID_LOG_ERROR, ANDROID_ASSETS_LOG_TAG, "short read on asset '%s'", path);
		free(buffer);
		return FILE_NOT_FOUND_EXCEPTION;
	}
	*data = buffer;
	*size = (size_t)length;
	return RETURN_SUCCESS;
}

static abyssal_engine_status file_source_read(void* user, const char* path, void** data, size_t* size)
{
	return android_assets_read((AAssetManager*)user, path, data, size);
}

static void file_source_release(void* user, void* data, size_t size)
{
	(void)user;
	(void)size;
	free(data);
}

void android_assets_file_source(AAssetManager* manager, abyssal_engine_file_source* out)
{
	if(NULL == out)
		return;
	out->user = manager;
	out->read = file_source_read;
	out->release = file_source_release;
}

abyssal_engine_status android_assets_load_shaders(AAssetManager* manager,
                                                  const android_shader_asset* assets,
                                                  uint32_t count,
                                                  abyssal_engine_shader_desc* shaders)
{
	uint32_t i = 0;
	if(0 == count)
		return RETURN_SUCCESS;
	if(NULL == assets || NULL == shaders)
		return NULL_POINTER_EXCEPTION;
	memset(shaders, 0, (size_t)count * sizeof(*shaders));
	for(i = 0; i < count; i++)
	{
		void* code = NULL;
		size_t size = 0;
		abyssal_engine_status status = android_assets_read(manager, assets[i].path, &code, &size);
		if(RETURN_SUCCESS != status)
		{
			android_assets_free_shaders(shaders, i);
			return status;
		}
		/* Description checks (stage, SPIR-V, entry point): abyssal_engine_create */
		shaders[i].stage = assets[i].stage;
		shaders[i].code = (const uint32_t*)code;
		shaders[i].size_bytes = size;
		shaders[i].entry_point = assets[i].entry_point;
	}
	return RETURN_SUCCESS;
}

void android_assets_free_shaders(abyssal_engine_shader_desc* shaders, uint32_t count)
{
	uint32_t i = 0;
	if(NULL == shaders)
		return;
	for(i = 0; i < count; i++)
		free((void*)shaders[i].code);
	memset(shaders, 0, (size_t)count * sizeof(*shaders));
}
