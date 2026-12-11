/**
 * @file    glfw_window.c
 * @brief   GLFW window creation (fullscreen / windowed) and state diagnostics.
 *
 * @details Fullscreen: primary monitor video mode, AUTO_ICONIFY false, focus
 *          and visibility hints preserved from the historical window_layer.
 *          Windowed: optional size and resizable flag for resize tests.
 *
 * @par Français
 *          Création de fenêtre GLFW (plein écran / fenêtré) et diagnostics
 *          d'état. Plein écran : mode vidéo du moniteur primaire, AUTO_ICONIFY
 *          désactivé ; fenêtré : taille et redimensionnement optionnels.
 *
 * @note    Abyssal Engine
 */

#include <stdio.h>
#include <stdlib.h>

#include "window/glfw_window.h"

#define DEFAULT_WINDOW_WIDTH 1280u
#define DEFAULT_WINDOW_HEIGHT 720u

/**
 * @brief   Log GLFW window focus/visibility/size (diagnostics after launcher).
 *
 * @par Français
 *          Journalise focus/visibilité/taille de la fenêtre GLFW.
 *
 * @param[in] tag     Short label (e.g. "create", "frame1").
 * @param[in] window  GLFW window (may be NULL).
 */
void logGlfwWindowState(const char* tag, GLFWwindow* window)
{
	int focused = 0;
	int iconified = 0;
	int visible = 0;
	int width = 0;
	int height = 0;
	int xpos = 0;
	int ypos = 0;
	GLFWmonitor* mon = NULL;
	const GLFWvidmode* mode = NULL;

	if(NULL == window)
	{
		fprintf(stderr, "glfw-window[%s]: window=NULL\n", tag ? tag : "?");
		fflush(stderr);
		return;
	}
	focused = glfwGetWindowAttrib(window, GLFW_FOCUSED);
	iconified = glfwGetWindowAttrib(window, GLFW_ICONIFIED);
	visible = glfwGetWindowAttrib(window, GLFW_VISIBLE);
	glfwGetWindowSize(window, &width, &height);
	glfwGetWindowPos(window, &xpos, &ypos);
	mon = glfwGetWindowMonitor(window);
	if(NULL != mon)
		mode = glfwGetVideoMode(mon);
	fprintf(stderr,
		"glfw-window[%s]: focused=%d iconified=%d visible=%d size=%dx%d pos=%d,%d monitor=%s mode=%dx%d\n",
		tag ? tag : "?",
		focused, iconified, visible, width, height, xpos, ypos,
		NULL != mon ? "fullscreen" : "windowed",
		(NULL != mode) ? mode->width : 0,
		(NULL != mode) ? mode->height : 0);
	fflush(stderr);
}

/**
 * @brief   Apply common window hints (NO_API, focus, double-buffer).
 *
 * @par Français
 *          Applique les hints communs (NO_API, focus, double-buffer).
 *
 * @param[in] resizable  Non-zero for a resizable window.
 */
static void apply_common_hints(int resizable)
{
	glfwWindowHint(GLFW_CLIENT_API, GLFW_NO_API);
	glfwWindowHint(GLFW_RESIZABLE, resizable ? GLFW_TRUE : GLFW_FALSE);
	/* Keep fullscreen visible when focus is contested (e.g. after GTK launcher).
	 * Default AUTO_ICONIFY=true iconifies an unfocused fullscreen window on Windows.
	 * / Ne pas iconifier le plein écran si le focus n'est pas encore acquis. */
	glfwWindowHint(GLFW_AUTO_ICONIFY, GLFW_FALSE);
	glfwWindowHint(GLFW_TRANSPARENT_FRAMEBUFFER, GLFW_TRUE);
	glfwWindowHint(GLFW_DOUBLEBUFFER, GLFW_TRUE);
	glfwWindowHint(GLFW_FOCUSED, GLFW_TRUE);
	glfwWindowHint(GLFW_VISIBLE, GLFW_TRUE);
}

/**
 * @brief   Create the main fullscreen window on the primary monitor.
 *
 * @par Français
 *          Crée la fenêtre principale en plein écran sur le moniteur primaire.
 *
 * @param[in] title  Window title.
 * @param[in] resizable  Whether the window can be resized after leaving fullscreen.
 * @return  New GLFWwindow*, or NULL on failure.
 */
static GLFWwindow* initGlfwFullscreen(const char* title, int resizable)
{
	GLFWmonitor* primaryMonitor = glfwGetPrimaryMonitor();
	const GLFWvidmode* vidMode = NULL;
	int width = 0;
	int height = 0;
	GLFWwindow* window = NULL;

	if(NULL == primaryMonitor)
	{
		fprintf(stderr, "failed to get primary monitor\n");
		return NULL;
	}

	vidMode = glfwGetVideoMode(primaryMonitor);
	if(NULL == vidMode)
	{
		fprintf(stderr, "Impossible d'obtenir les informations vidéo du moniteur\n");
		return NULL;
	}

	/* Match the monitor's current video mode (hard-coded 1920x1080 looked
	 * "small" on higher-res displays and is wrong for exclusive fullscreen).
	 * / Utiliser le mode vidéo du moniteur (pas 1920x1080 en dur). */
	width = vidMode->width;
	height = vidMode->height;
	fprintf(stderr, "glfw: primary monitor video mode %dx%d @ %dHz\n",
		width, height, vidMode->refreshRate);
	fflush(stderr);

	apply_common_hints(resizable);
	window = glfwCreateWindow(width, height, title, primaryMonitor, NULL);
	if(NULL == window)
	{
		fprintf(stderr, "failed to init Glfw\n");
		return NULL;
	}

	/* Fullscreen windows must not be repositioned; claim focus after create.
	 * / Ne pas repositionner le plein écran ; demander le focus. */
	glfwShowWindow(window);
	glfwFocusWindow(window);
	glfwRequestWindowAttention(window);
	logGlfwWindowState("create", window);
	return window;
}

/**
 * @brief   Create a windowed GLFW window (optional resizable).
 *
 * @par Français
 *          Crée une fenêtre GLFW fenêtrée (redimensionnable optionnel).
 *
 * @param[in] title      Window title.
 * @param[in] width      Window width in screen coordinates.
 * @param[in] height     Window height in screen coordinates.
 * @param[in] resizable  Non-zero to allow resize.
 * @return  New GLFWwindow*, or NULL on failure.
 */
static GLFWwindow* initGlfwWindowed(const char* title, int width, int height, int resizable)
{
	GLFWwindow* window = NULL;
	GLFWmonitor* primary = NULL;
	const GLFWvidmode* mode = NULL;
	int xpos = 0;
	int ypos = 0;

	apply_common_hints(resizable);
	window = glfwCreateWindow(width, height, title, NULL, NULL);
	if(NULL == window)
	{
		fprintf(stderr, "failed to init Glfw windowed\n");
		return NULL;
	}

	/* Center on the primary monitor when possible. / Centrer sur le moniteur primaire. */
	primary = glfwGetPrimaryMonitor();
	if(NULL != primary)
	{
		mode = glfwGetVideoMode(primary);
		if(NULL != mode)
		{
			xpos = (mode->width - width) / 2;
			ypos = (mode->height - height) / 2;
			if(0 > xpos)
				xpos = 0;
			if(0 > ypos)
				ypos = 0;
			glfwSetWindowPos(window, xpos, ypos);
		}
	}

	glfwShowWindow(window);
	glfwFocusWindow(window);
	logGlfwWindowState("create", window);
	return window;
}

GLFWwindow* glfw_window_create(const glfw_window_params* params)
{
	const char* title = "Abyssal";
	uint32_t width = DEFAULT_WINDOW_WIDTH;
	uint32_t height = DEFAULT_WINDOW_HEIGHT;

	if(NULL == params)
		return NULL;
	if(NULL != params->title && '\0' != params->title[0])
		title = params->title;
	if(0u != params->width)
		width = params->width;
	if(0u != params->height)
		height = params->height;

	if(params->fullscreen)
		return initGlfwFullscreen(title, params->resizable);
	return initGlfwWindowed(title, (int)width, (int)height, params->resizable);
}

void glfw_window_mode_apply(GLFWwindow* window, glfw_window_mode* state,
                            uint32_t width, uint32_t height)
{
	GLFWmonitor* monitor;
	const GLFWvidmode* mode;

	if(!state->toggle_pending || glfwGetWindowAttrib(window, GLFW_ICONIFIED)
	   || !glfwGetWindowAttrib(window, GLFW_FOCUSED))
		return;
	state->toggle_pending = 0;

	/* Read live GLFW state; a failed request (or monitor disconnect) must not
	 * leave a cached fullscreen flag out of sync. */
	monitor = glfwGetWindowMonitor(window);
	if(NULL == monitor)
	{
		int w = 0, h = 0;
		monitor = glfwGetPrimaryMonitor();
		mode = (NULL != monitor) ? glfwGetVideoMode(monitor) : NULL;
		if(NULL == mode)
			return;
		glfwGetWindowSize(window, &w, &h);
		if(w > 0 && h > 0)
		{
			glfwGetWindowPos(window, &state->x, &state->y);
			state->width = w;
			state->height = h;
		}
		glfwSetWindowMonitor(window, monitor, 0, 0, mode->width, mode->height, mode->refreshRate);
	}
	else if(state->width > 0 && state->height > 0)
		glfwSetWindowMonitor(window, NULL, state->x, state->y, state->width, state->height, GLFW_DONT_CARE);
	else
	{
		int x = 0, y = 0, available_w = 0, available_h = 0;
		glfwGetMonitorWorkarea(monitor, &x, &y, &available_w, &available_h);
		if(available_w <= 0 || available_h <= 0)
			return;
		width = width ? width : DEFAULT_WINDOW_WIDTH;
		height = height ? height : DEFAULT_WINDOW_HEIGHT;
		const int w = width > (uint32_t)available_w ? available_w : (int)width;
		const int h = height > (uint32_t)available_h ? available_h : (int)height;
		glfwSetWindowMonitor(window, NULL, x + (available_w - w) / 2,
		                     y + (available_h - h) / 2, w, h, GLFW_DONT_CARE);
	}
}

void glfw_window_destroy(GLFWwindow* window)
{
	if(NULL != window)
		glfwDestroyWindow(window);
}
