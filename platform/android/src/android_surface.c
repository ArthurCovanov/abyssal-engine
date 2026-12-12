/**
 * @file    android_surface.c
 * @brief   vkCreateAndroidSurfaceKHR from the ANativeWindow (see android_surface.h).
 *
 * @details The only file of the Android runtime that includes Vulkan with
 *          VK_USE_PLATFORM_ANDROID_KHR. libvulkan.so (system) is linked.
 *
 * @par Français
 *          Création de la VkSurfaceKHR depuis l'ANativeWindow.
 *
 * @note    Abyssal Engine
 */

#ifndef VK_USE_PLATFORM_ANDROID_KHR
#define VK_USE_PLATFORM_ANDROID_KHR
#endif

#include <stddef.h>
#include <stdint.h>

#include <android/log.h>
#include <android/native_window.h>
#include <vulkan/vulkan.h>

#include "android_surface.h"

#define ANDROID_SURFACE_LOG_TAG "AbyssalAndroid"

static const char* const instance_extensions[] =
{
	VK_KHR_SURFACE_EXTENSION_NAME,
	VK_KHR_ANDROID_SURFACE_EXTENSION_NAME
};

const char* const* android_surface_instance_extensions(uint32_t* count)
{
	if(NULL != count)
		*count = (uint32_t)(sizeof(instance_extensions) / sizeof(instance_extensions[0]));
	return instance_extensions;
}

abyssal_engine_status android_surface_create(void* user, void* vk_instance, uint64_t* vk_surface)
{
	const android_surface* surface = (const android_surface*)user;
	VkAndroidSurfaceCreateInfoKHR info;
	VkSurfaceKHR handle = VK_NULL_HANDLE;
	VkResult result;

	if(NULL == surface || NULL == vk_instance || NULL == vk_surface)
		return NULL_POINTER_EXCEPTION;
	if(NULL == surface->window)
	{
		__android_log_print(ANDROID_LOG_ERROR, ANDROID_SURFACE_LOG_TAG,
		                    "vk_create_surface called without a native window");
		return WINDOW_LAYER_SURFACE_CREATION_EXCEPTION;
	}

	info.sType = VK_STRUCTURE_TYPE_ANDROID_SURFACE_CREATE_INFO_KHR;
	info.pNext = NULL;
	info.flags = 0;
	info.window = surface->window;

	result = vkCreateAndroidSurfaceKHR((VkInstance)vk_instance, &info, NULL, &handle);
	if(VK_SUCCESS != result)
	{
		__android_log_print(ANDROID_LOG_ERROR, ANDROID_SURFACE_LOG_TAG,
		                    "vkCreateAndroidSurfaceKHR failed (VkResult %d)", (int)result);
		return WINDOW_LAYER_SURFACE_CREATION_EXCEPTION;
	}
	*vk_surface = (uint64_t)(uintptr_t)handle;
	return RETURN_SUCCESS;
}

void android_surface_size(const android_surface* surface, uint32_t* width_px, uint32_t* height_px)
{
	int32_t w = 0;
	int32_t h = 0;

	if(NULL != surface && NULL != surface->window)
	{
		w = ANativeWindow_getWidth(surface->window);
		h = ANativeWindow_getHeight(surface->window);
	}
	if(NULL != width_px)
		*width_px = (0 < w) ? (uint32_t)w : 0u;
	if(NULL != height_px)
		*height_px = (0 < h) ? (uint32_t)h : 0u;
}
