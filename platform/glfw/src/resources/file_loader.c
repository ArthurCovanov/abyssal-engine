/**
 * @file    file_loader.c
 * @brief   Whole-file reads for the host: shader SPIR-V and other app data.
 *
 * @details The engine does no file IO (docs/architecture.md): the PC
 *          platform reads the application's SPIR-V files here and the app
 *          hands the bytes to abyssal_engine_create_graphics_pipeline
 *          (abyssal_engine_graphics_pipeline_desc.shaders, one shader
 *          description per file), typically in its init callback. The Android platform does the same with
 *          AAssetManager. Buffers come from
 *          malloc, so they are aligned for uint32_t (SPIR-V words).
 *
 * @par Français
 *          Lecture de fichiers entiers pour l'hôte (SPIR-V de l'application) :
 *          le moteur ne fait aucune E/S fichier, la plateforme lit et
 *          l'application transmet les octets au moteur.
 *
 * @note    Abyssal Engine
 */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "api/platform_glfw.h"

abyssal_engine_status abyssal_platform_glfw_read_file(const char* path, void** data, size_t* size)
{
	FILE* file = NULL;
	long length = 0;
	void* buffer = NULL;

	if(NULL != data)
		*data = NULL;
	if(NULL != size)
		*size = 0;
	if(NULL == path || NULL == data || NULL == size)
		return NULL_POINTER_EXCEPTION;

	file = fopen(path, "rb");
	if(NULL == file)
	{
		fprintf(stderr, "Platform: unable to open '%s'\n", path);
		return FILE_NOT_FOUND_EXCEPTION;
	}
	if(0 != fseek(file, 0, SEEK_END) || 0 > (length = ftell(file)) || 0 != fseek(file, 0, SEEK_SET))
	{
		fprintf(stderr, "Platform: unable to size '%s'\n", path);
		fclose(file);
		return FILE_NOT_FOUND_EXCEPTION;
	}
	if(0 == length)
	{
		fprintf(stderr, "Platform: '%s' is empty\n", path);
		fclose(file);
		return EMPTY_DATAS_EXCEPTION;
	}
	buffer = malloc((size_t)length);
	if(NULL == buffer)
	{
		fclose(file);
		return MEMORY_ALLOCATION_EXCEPTION;
	}
	if((size_t)length != fread(buffer, 1, (size_t)length, file))
	{
		fprintf(stderr, "Platform: short read on '%s'\n", path);
		free(buffer);
		fclose(file);
		return FILE_NOT_FOUND_EXCEPTION;
	}
	fclose(file);
	*data = buffer;
	*size = (size_t)length;
	return RETURN_SUCCESS;
}

void abyssal_platform_glfw_free_file(void* data)
{
	free(data);
}

static abyssal_engine_status file_source_read(void* user, const char* path, void** data, size_t* size)
{
	(void)user;
	return abyssal_platform_glfw_read_file(path, data, size);
}

static void file_source_release(void* user, void* data, size_t size)
{
	(void)user;
	(void)size;
	free(data);
}

void abyssal_platform_glfw_file_source(abyssal_engine_file_source* out)
{
	if(NULL == out)
		return;
	out->user = NULL;
	out->read = file_source_read;
	out->release = file_source_release;
}

abyssal_engine_status abyssal_platform_glfw_load_shaders(const abyssal_platform_glfw_shader_file* files,
                                                         uint32_t count,
                                                         abyssal_engine_shader_desc* shaders)
{
	uint32_t i = 0;
	if(0 == count)
		return RETURN_SUCCESS;
	if(NULL == files || NULL == shaders)
		return NULL_POINTER_EXCEPTION;
	memset(shaders, 0, (size_t)count * sizeof(*shaders));
	for(i = 0; i < count; i++)
	{
		void* code = NULL;
		size_t size = 0;
		abyssal_engine_status status = (NULL == files[i].path)
			? NULL_POINTER_EXCEPTION
			: abyssal_platform_glfw_read_file(files[i].path, &code, &size);
		if(RETURN_SUCCESS != status)
		{
			abyssal_platform_glfw_free_shaders(shaders, i);
			return status;
		}
		// Description checks (stage, SPIR-V, entry point) are the engine's job: abyssal_engine_create
		// Contrôles de la description (étage, SPIR-V, point d'entrée) : faits par abyssal_engine_create
		shaders[i].stage = files[i].stage;
		shaders[i].code = (const uint32_t*)code;
		shaders[i].size_bytes = size;
		shaders[i].entry_point = files[i].entry_point;
	}
	return RETURN_SUCCESS;
}

void abyssal_platform_glfw_free_shaders(abyssal_engine_shader_desc* shaders, uint32_t count)
{
	uint32_t i = 0;
	if(NULL == shaders)
		return;
	for(i = 0; i < count; i++)
		free((void*)shaders[i].code);
	memset(shaders, 0, (size_t)count * sizeof(*shaders));
}
