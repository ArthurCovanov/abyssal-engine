/**
 * @file    glfw_surface.c
 * @brief   GLFW Vulkan surface bridge (extensions + glfwCreateWindowSurface).
 *
 * @details Implements host.vk_create_surface and the WSI extension query used
 *          by abyssal_platform_glfw_fill_host. user is the opaque platform;
 *          the platform struct keeps GLFWwindow* as its first member so this
 *          file can read it without including the full private layout.
 *
 * @par Français
 *          Pont surface Vulkan GLFW : extensions WSI et glfwCreateWindowSurface.
 *
 * @note    Abyssal Engine
 */

#include <stdio.h>
#include <stdint.h>

#include <vulkan/vulkan.h>
#include <GLFW/glfw3.h>

#include "window/glfw_surface.h"

const char* const* glfw_surface_instance_extensions(uint32_t* count)
{
	uint32_t n = 0;
	const char** exts = glfwGetRequiredInstanceExtensions(&n);
	if(NULL != count)
		*count = n;
	return (const char* const*)exts;
}

abyssal_engine_status glfw_surface_create(void* user, void* vk_instance, uint64_t* vk_surface)
{
	/* platform struct begins with GLFWwindow* window (platform_glfw.c). */
	GLFWwindow* window = NULL;
	VkSurfaceKHR surface = VK_NULL_HANDLE;
	VkResult result;

	if(NULL == user || NULL == vk_instance || NULL == vk_surface)
		return NULL_POINTER_EXCEPTION;

	window = *(GLFWwindow* const*)user;
	if(NULL == window)
		return NULL_POINTER_EXCEPTION;

	result = glfwCreateWindowSurface((VkInstance)vk_instance, window, NULL, &surface);
	if(VK_SUCCESS != result)
	{
		fprintf(stderr, "failed to create window surface!\n");
		return WINDOW_LAYER_SURFACE_CREATION_EXCEPTION;
	}
	*vk_surface = (uint64_t)(uintptr_t)surface;
	return RETURN_SUCCESS;
}
