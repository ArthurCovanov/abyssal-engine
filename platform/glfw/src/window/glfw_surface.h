/**
 * @file    glfw_surface.h
 * @brief   PRIVATE (platform/glfw): VkSurfaceKHR creation and WSI extensions.
 *
 * @details Provides the host.vk_create_surface callback (glfwCreateWindowSurface)
 *          and the instance extension list from glfwGetRequiredInstanceExtensions.
 *          user must be an abyssal_platform_glfw* (window is the first field).
 *
 * @par Français
 *          Privé : création de VkSurfaceKHR et extensions d'instance WSI via GLFW.
 *
 * @note    Abyssal Engine
 */

#ifndef _INC_GLFW_SURFACE_H_
#define _INC_GLFW_SURFACE_H_

#include <stdint.h>

#include "engine.h"

typedef struct GLFWwindow GLFWwindow;  /* same typedef as <GLFW/glfw3.h> */

#ifdef __cplusplus
extern "C"
{
#endif

/**
 * @brief   WSI instance extensions required by GLFW (valid until glfwTerminate).
 *
 * @par Français
 *          Extensions d'instance WSI requises par GLFW (valides jusqu'à glfwTerminate).
 *
 * @param[out] count  Number of extension name pointers (may be NULL).
 * @return  Array of extension names (may be NULL if count is 0).
 */
const char* const* glfw_surface_instance_extensions(uint32_t* count);

/**
 * @brief   host.vk_create_surface: create a VkSurfaceKHR for the platform window.
 *
 * @par Français
 *          Callback host.vk_create_surface : crée la VkSurfaceKHR de la fenêtre.
 *
 * @param[in]  user         abyssal_platform_glfw* (opaque, see abyssal_platform_glfw_window_of).
 * @param[in]  vk_instance  VkInstance as void*.
 * @param[out] vk_surface   Receives VkSurfaceKHR as uint64_t.
 * @return  RETURN_SUCCESS, or WINDOW_LAYER_SURFACE_CREATION_EXCEPTION.
 */
abyssal_engine_status glfw_surface_create(void* user, void* vk_instance, uint64_t* vk_surface);

/** Window of the platform given as host user pointer (implemented in platform_glfw.c). */
GLFWwindow* abyssal_platform_glfw_window_of(void* user);

#ifdef __cplusplus
}
#endif

#endif /* _INC_GLFW_SURFACE_H_ */
