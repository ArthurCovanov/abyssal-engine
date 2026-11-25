/**
 * @file    file_loader.c
 * @brief   Whole-file reads for the host: shader SPIR-V and other app data.
 *
 * @details The engine does no file IO (docs/architecture.md): the PC
 *          platform reads the application's SPIR-V files here and the app
 *          hands the bytes to abyssal_engine_config.shaders. The Android
 *          platform will do the same with AAssetManager. Buffers come from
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

abyssal_engine_status abyssal_platform_glfw_load_shaders(const char* vertex_path,
                                                         const char* fragment_path,
                                                         abyssal_engine_shaders* shaders)
{
	void* vertex = NULL;
	void* fragment = NULL;
	size_t vertex_size = 0;
	size_t fragment_size = 0;
	abyssal_engine_status status;

	if(NULL == shaders)
		return NULL_POINTER_EXCEPTION;
	memset(shaders, 0, sizeof(*shaders));
	if(NULL == vertex_path || NULL == fragment_path)
		return NULL_POINTER_EXCEPTION;

	status = abyssal_platform_glfw_read_file(vertex_path, &vertex, &vertex_size);
	if(RETURN_SUCCESS != status)
		return status;
	status = abyssal_platform_glfw_read_file(fragment_path, &fragment, &fragment_size);
	if(RETURN_SUCCESS != status)
	{
		free(vertex);
		return status;
	}
	// SPIR-V validation (size, magic) is the engine's job: abyssal_engine_create
	// Validation SPIR-V (taille, magic) : faite par abyssal_engine_create
	shaders->vertex.code = (const uint32_t*)vertex;
	shaders->vertex.size_bytes = vertex_size;
	shaders->fragment.code = (const uint32_t*)fragment;
	shaders->fragment.size_bytes = fragment_size;
	return RETURN_SUCCESS;
}

void abyssal_platform_glfw_free_shaders(abyssal_engine_shaders* shaders)
{
	if(NULL == shaders)
		return;
	free((void*)shaders->vertex.code);
	free((void*)shaders->fragment.code);
	memset(shaders, 0, sizeof(*shaders));
}
