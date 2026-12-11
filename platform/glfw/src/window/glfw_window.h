/**
 * @file    glfw_window.h
 * @brief   PRIVATE (platform/glfw): GLFW window create/destroy and state log.
 *
 * @details Owns the application window (no client API — Vulkan surface).
 *          Fullscreen uses the primary monitor video mode with AUTO_ICONIFY
 *          disabled and focus hints (historical behaviour). Windowed mode
 *          supports optional resizable windows for resize tests.
 *
 * @par Français
 *          Privé : création/destruction de la fenêtre GLFW et journal d'état.
 *          Plein écran (mode vidéo du moniteur, AUTO_ICONIFY off) ou fenêtré
 *          (optionnellement redimensionnable).
 *
 * @note    Abyssal Engine
 */

#ifndef _INC_GLFW_WINDOW_H_
#define _INC_GLFW_WINDOW_H_

#include <stdint.h>

#include <GLFW/glfw3.h>

#ifdef __cplusplus
extern "C"
{
#endif

/**
 * @brief   Window creation parameters (from abyssal_platform_glfw_config).
 *
 * @par Français
 *          Paramètres de création de fenêtre.
 */
typedef struct glfw_window_params
{
	const char* title;      /**< Window title; NULL = "Abyssal". */
	int fullscreen;         /**< 1 = primary monitor video mode. */
	uint32_t width;         /**< Windowed width; 0 = 1280. */
	uint32_t height;        /**< Windowed height; 0 = 720. */
	int resizable;          /**< Windowed only. */
} glfw_window_params;

/** Deferred mode request and the last usable windowed client rectangle. */
typedef struct glfw_window_mode
{
	int toggle_pending; /**< One coalesced request. */
	int x, y;           /**< Windowed client origin in screen coordinates. */
	int width, height;  /**< Windowed client size; zero if not yet captured. */
} glfw_window_mode;

/** Consume a pending toggle if the window is focused and not iconified.
 *  Width/height are the windowed config defaults for a fullscreen launch. */
void glfw_window_mode_apply(GLFWwindow* window, glfw_window_mode* state,
                            uint32_t width, uint32_t height);

/**
 * @brief   Log GLFW window focus/visibility/size (diagnostics).
 *
 * @par Français
 *          Journalise focus/visibilité/taille de la fenêtre GLFW.
 *
 * @param[in] tag     Short label (e.g. "create", "frame1").
 * @param[in] window  GLFW window (may be NULL).
 */
void logGlfwWindowState(const char* tag, GLFWwindow* window);

/**
 * @brief   Create a GLFW window (NO_API) from params. glfwInit must already succeed.
 *
 * @par Français
 *          Crée une fenêtre GLFW (NO_API). glfwInit doit déjà avoir réussi.
 *
 * @param[in] params  Creation parameters (must not be NULL).
 * @return  New GLFWwindow*, or NULL on failure.
 */
GLFWwindow* glfw_window_create(const glfw_window_params* params);

/**
 * @brief   Destroy a GLFW window (does not call glfwTerminate).
 *
 * @par Français
 *          Détruit une fenêtre GLFW (sans glfwTerminate).
 *
 * @param[in] window  Window to destroy (NULL = no-op).
 */
void glfw_window_destroy(GLFWwindow* window);

#ifdef __cplusplus
}
#endif

#endif /* _INC_GLFW_WINDOW_H_ */
