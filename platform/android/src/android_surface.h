/**
 * @file    android_surface.h
 * @brief   Android Vulkan surface bridge: ANativeWindow -> VkSurfaceKHR, drawable size.
 *
 * @details Implements the Vulkan part of abyssal_engine_host for Android
 *          (no EGL: the engine backend is Vulkan and presents itself with
 *          vkQueuePresentKHR, so host.present stays NULL):
 *          - instance extensions VK_KHR_surface + VK_KHR_android_surface;
 *          - vk_create_surface = vkCreateAndroidSurfaceKHR on the current
 *            ANativeWindow (the engine destroys the VkSurfaceKHR when it
 *            processes ABYSSAL_EV_SURFACE_DESTROYED).
 *          host.user points to an android_surface; the bridge attaches the
 *          window on APP_CMD_INIT_WINDOW and detaches it on APP_CMD_TERM_WINDOW
 *          after the engine has released the Vulkan surface.
 *
 * @par Français
 *          Pont surface Vulkan Android : extensions WSI, création de la
 *          VkSurfaceKHR depuis l'ANativeWindow, taille du drawable en pixels.
 *
 * @note    Abyssal Engine
 */

#ifndef _INC_ANDROID_SURFACE_H_
#define _INC_ANDROID_SURFACE_H_

#include <stdint.h>

#include <android/native_window.h>

#include "engine.h"

#ifdef __cplusplus
extern "C"
{
#endif

/** Native window currently given to the engine (NULL = no surface). */
typedef struct android_surface
{
	ANativeWindow* window;
} android_surface;

/** Instance extensions to put in abyssal_engine_host (static array, count in *count). */
const char* const* android_surface_instance_extensions(uint32_t* count);

/** host.vk_create_surface: user = android_surface*, creates the VkSurfaceKHR of user->window. */
abyssal_engine_status android_surface_create(void* user, void* vk_instance, uint64_t* vk_surface);

/** Drawable size of the window in pixels (0x0 without window). */
void android_surface_size(const android_surface* surface, uint32_t* width_px, uint32_t* height_px);

#ifdef __cplusplus
}
#endif

#endif /* _INC_ANDROID_SURFACE_H_ */
