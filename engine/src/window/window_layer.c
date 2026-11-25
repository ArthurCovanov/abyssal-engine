/**
 * @file    window_layer.c
 * @brief   GLFW window creation, Vulkan surface and main poll/render loop.
 *
 * @details preInitialize calls glfwInit (required before graphics extension
 *          queries). initialize creates a borderless-API window on the primary
 *          monitor and centers it. createSurface builds the VkSurfaceKHR.
 *          run polls events and invokes graphicEngine->run each frame until
 *          the window should close. clean destroys the window and terminates
 *          GLFW.
 *
 * @par Français
 *          Création de fenêtre GLFW, surface Vulkan et boucle poll/rendu.
 *          preInitialize appelle glfwInit ; initialize crée et centre la
 *          fenêtre ; createSurface produit la VkSurfaceKHR ; run boucle jusqu'à
 *          fermeture ; clean détruit la fenêtre et termine GLFW.
 *
 * @note    Abyssal Engine
 */

#include <stdio.h>
#include <stdlib.h>

#include "abyssal_engine/window_layer.h"

/**
 * @brief   Log GLFW window focus/visibility/size (diagnostics after launcher).
 *
 * @par Français
 *          Journalise focus/visibilité/taille de la fenêtre GLFW.
 *
 * @param[in] tag     Short label (e.g. "create", "frame1").
 * @param[in] window  GLFW window (may be NULL).
 */
static void logGlfwWindowState(const char* tag, GLFWwindow* window)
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
 * @brief   Create a fullscreen GLFW window on @p monitor (video-mode size).
 *
 * @par Français
 *          Crée une fenêtre GLFW plein écran sur @p monitor (taille du mode vidéo).
 *
 * @param[in] monitor  Target monitor (primary); must not be NULL for fullscreen.
 * @param[in] width    Requested width (typically the monitor video mode width).
 * @param[in] height   Requested height (typically the monitor video mode height).
 * @return  New GLFWwindow*, or NULL on failure.
 */
GLFWwindow* initGlfwWindow(GLFWmonitor* monitor, int width, int height)
{
	glfwWindowHint(GLFW_CLIENT_API, GLFW_NO_API);
	glfwWindowHint(GLFW_RESIZABLE, GLFW_FALSE);
	/* Keep fullscreen visible when focus is contested (e.g. after GTK launcher).
	 * Default AUTO_ICONIFY=true iconifies an unfocused fullscreen window on Windows.
	 * / Ne pas iconifier le plein écran si le focus n'est pas encore acquis. */
	glfwWindowHint(GLFW_AUTO_ICONIFY, GLFW_FALSE);
	glfwWindowHint(GLFW_TRANSPARENT_FRAMEBUFFER, GLFW_TRUE);
	glfwWindowHint(GLFW_DOUBLEBUFFER, GLFW_TRUE);
	glfwWindowHint(GLFW_FOCUSED, GLFW_TRUE);
	glfwWindowHint(GLFW_VISIBLE, GLFW_TRUE);

	return glfwCreateWindow(width, height, "Vulkan", monitor, NULL);
}

/**
 * @brief   Create the main fullscreen window on the primary monitor.
 *
 * @par Français
 *          Crée la fenêtre principale en plein écran sur le moniteur primaire.
 *
 * @param[in,out] glfwDatas  Receives the window handle.
 * @return  RETURN_SUCCESS, or WINDOW_LAYER_EXCEPTION on failure.
 */
AbyssalReturnInfo initGlfw(GlfwDatas* glfwDatas)
{
	GLFWmonitor* primaryMonitor = glfwGetPrimaryMonitor();
	const GLFWvidmode* vidMode = NULL;
	int width = 0;
	int height = 0;

	if(NULL == primaryMonitor)
	{
		fprintf(stderr, "failed to get primary monitor\n");
		return CREATE_RETURN_INFO(WINDOW_LAYER_EXCEPTION);
	}

	vidMode = glfwGetVideoMode(primaryMonitor);
	if(NULL == vidMode)
	{
		fprintf(stderr, "Impossible d'obtenir les informations vidéo du moniteur\n");
		return CREATE_RETURN_INFO(WINDOW_LAYER_EXCEPTION);
	}

	/* Match the monitor's current video mode (hard-coded 1920x1080 looked
	 * "small" on higher-res displays and is wrong for exclusive fullscreen).
	 * / Utiliser le mode vidéo du moniteur (pas 1920x1080 en dur). */
	width = vidMode->width;
	height = vidMode->height;
	fprintf(stderr, "glfw: primary monitor video mode %dx%d @ %dHz\n",
		width, height, vidMode->refreshRate);
	fflush(stderr);

	glfwDatas->window = initGlfwWindow(primaryMonitor, width, height);
	if(NULL == glfwDatas->window)
	{
		fprintf(stderr, "failed to init Glfw\n");
		return CREATE_RETURN_INFO(WINDOW_LAYER_EXCEPTION);
	}

	/* Fullscreen windows must not be repositioned; claim focus after create.
	 * / Ne pas repositionner le plein écran ; demander le focus. */
	glfwShowWindow(glfwDatas->window);
	glfwFocusWindow(glfwDatas->window);
	glfwRequestWindowAttention(glfwDatas->window);
	logGlfwWindowState("create", glfwDatas->window);
	return CREATE_RETURN_INFO(RETURN_SUCCESS);
}

/**
 * @brief   Create a Vulkan surface for the GLFW window.
 *
 * @par Français
 *          Crée une surface Vulkan pour la fenêtre GLFW.
 *
 * @param[in]     windowDatas  Source of the GLFW window.
 * @param[in,out] datas        Graphic datas whose vulkanDatas.surface is set.
 * @return  RETURN_SUCCESS, or WINDOW_LAYER_SURFACE_CREATION_EXCEPTION.
 */
AbyssalReturnInfo createSurface(AbyssalWindowDatas* windowDatas, AbyssalGraphicDatas* datas)
{
	GlfwDatas* glfwDatas = &(windowDatas->glfwDatas);
	VulkanDatas* vulkanDatas = &(datas->vulkanDatas);

	if(glfwCreateWindowSurface(vulkanDatas->instance, glfwDatas->window, NULL, &(vulkanDatas->surface)) != VK_SUCCESS)
	{
		fprintf(stderr, "failed to create window surface!\n");
		return CREATE_RETURN_INFO(WINDOW_LAYER_SURFACE_CREATION_EXCEPTION);
	}
	return CREATE_RETURN_INFO(RETURN_SUCCESS);
}

/**
 * @brief   Call glfwInit before graphics preinitialize.
 *
 * @par Français
 *          Appelle glfwInit avant le preinitialize graphique.
 *
 * @param[in,out] datas  Window datas (unused beyond logging).
 * @return  RETURN_SUCCESS, or WINDOW_LAYER_EXCEPTION if glfwInit fails.
 */
AbyssalReturnInfo abyssalWindowLayerPreInitialize(AbyssalWindowDatas* datas)
{
	//AbyssalReturnInfo returnInfo;

	printf("Initialize abyssalWindowLayer\n");
	if(!glfwInit())
	{
		fprintf(stderr, "failed to init Glfw\n");
		return CREATE_RETURN_INFO(WINDOW_LAYER_EXCEPTION);
	}
	return CREATE_RETURN_INFO(RETURN_SUCCESS);
	//return CREATE_RETURN_INFO(RETURN_SUCCESS);
}

/**
 * @brief   Create and center the application GLFW window.
 *
 * @par Français
 *          Crée et centre la fenêtre GLFW de l'application.
 *
 * @param[in,out] datas  Window datas holding glfwDatas.
 * @return  Result of initGlfw.
 */
AbyssalReturnInfo abyssalWindowLayerInitialize(AbyssalWindowDatas* datas)
{
	//AbyssalReturnInfo returnInfo;

	printf("Initialize abyssalWindowLayer\n");
	return initGlfw(&(datas->glfwDatas));
	//return CREATE_RETURN_INFO(RETURN_SUCCESS);
}

/**
 * @brief   Window layer loop hook (stub / not implemented yet).
 *
 * @par Français
 *          Hook de boucle de la couche fenêtre (stub / pas encore
 *          implémenté).
 *
 * @param[in,out] datas  Window datas (unused).
 * @return  RETURN_SUCCESS.
 *
 * @note    Not wired in abyssalWindowLayerCreation; run() is used instead.
 */
AbyssalReturnInfo abyssalWindowLayerLoop(AbyssalWindowDatas* datas)
{
	//AbyssalReturnInfo returnInfo;

	printf("Loop abyssalWindowLayer\n");

	return CREATE_RETURN_INFO(RETURN_SUCCESS);
}

/**
 * @brief   Poll GLFW events and run the graphic engine until window close.
 *
 * @par Français
 *          Interroge les événements GLFW et exécute le moteur graphique
 *          jusqu'à fermeture de la fenêtre.
 *
 * @param[in,out] datas          Window datas (GLFW window).
 * @param[in]     graphicEngine  Graphic engine vtable (run each frame).
 * @param[in,out] graphicDatas   Graphic engine state.
 * @return  RETURN_SUCCESS when the loop exits.
 */
AbyssalReturnInfo abyssalWindowLayerRun(AbyssalWindowDatas* datas, AbyssalGraphicEngine *graphicEngine, AbyssalGraphicDatas* graphicDatas)
{
	unsigned long frames = 0;

	/* Re-assert focus once the loop starts (after launcher→engine hand-off).
	 * / Réaffirmer le focus au démarrage de la boucle. */
	if(NULL != datas->glfwDatas.window)
	{
		glfwShowWindow(datas->glfwDatas.window);
		glfwFocusWindow(datas->glfwDatas.window);
		logGlfwWindowState("run-start", datas->glfwDatas.window);
	}

	while(!glfwWindowShouldClose(datas->glfwDatas.window))
	{
		glfwPollEvents();
		graphicEngine->run(graphicDatas);
		++frames;
		if(1 == frames || 30 == frames || 120 == frames)
			logGlfwWindowState(1 == frames ? "frame1" : (30 == frames ? "frame30" : "frame120"),
				datas->glfwDatas.window);
		/* Optional bounded run (tests, demos) / Exécution bornée optionnelle */
		if(0 < datas->maxFrames && frames >= datas->maxFrames)
			glfwSetWindowShouldClose(datas->glfwDatas.window, GLFW_TRUE);
	}

	return CREATE_RETURN_INFO(RETURN_SUCCESS);
}

/**
 * @brief   Shut down the window layer (stub / not implemented yet).
 *
 * @par Français
 *          Arrête la couche fenêtre (stub / pas encore implémenté).
 *
 * @param[in,out] datas  Window datas (unused).
 * @return  RETURN_SUCCESS.
 */
AbyssalReturnInfo abyssalWindowLayerShutdown(AbyssalWindowDatas* datas)
{
	//AbyssalReturnInfo returnInfo;

	printf("Shutdown abyssalWindowLayer\n");

	return CREATE_RETURN_INFO(RETURN_SUCCESS);
}

/**
 * @brief   Destroy a GLFW window and terminate the library.
 *
 * @par Français
 *          Détruit une fenêtre GLFW et termine la bibliothèque.
 *
 * @param[in] window  Window to destroy (may be NULL — GLFW-defined).
 */
void destroyGlfwWindow(GLFWwindow* window)
{
	glfwDestroyWindow(window);
	glfwTerminate();
}

/**
 * @brief   Destroy window resources held in GlfwDatas.
 *
 * @par Français
 *          Détruit les ressources fenêtre détenues dans GlfwDatas.
 *
 * @param[in,out] glfwDatas  Wrapper containing the window pointer.
 */
void destroyGlfwDatas(GlfwDatas *glfwDatas)
{
	destroyGlfwWindow(glfwDatas->window);
}

/**
 * @brief   Clean window layer: destroy GLFW window and terminate.
 *
 * @par Français
 *          Nettoie la couche fenêtre : détruit la fenêtre GLFW et termine.
 *
 * @param[in,out] datas  Window datas.
 * @return  RETURN_SUCCESS.
 */
AbyssalReturnInfo abyssalWindowLayerClean(AbyssalWindowDatas* datas)
{
	//AbyssalReturnInfo returnInfo;

	printf("Clean abyssalWindowLayer\n");
	destroyGlfwDatas(&(datas->glfwDatas));
	return CREATE_RETURN_INFO(RETURN_SUCCESS);
	//return CREATE_RETURN_INFO(GRAPHICS_INIT_EXCEPTION);
}

/**
 * @brief   Create the window layer vtable and attach it to datas.
 *
 * @par Français
 *          Crée la vtable de la couche fenêtre et l'attache à datas.
 *
 * @param[in,out] datas  Destination window datas.
 * @return  Wired AbyssalWindowLayer by value.
 */
AbyssalWindowLayer abyssalWindowLayerCreation(AbyssalWindowDatas *datas)
{
	AbyssalWindowLayer windowLayer;

	windowLayer.preInitialize = abyssalWindowLayerPreInitialize;
	windowLayer.initialize = abyssalWindowLayerInitialize;
	windowLayer.createSurface = createSurface;
	windowLayer.run = abyssalWindowLayerRun;
	windowLayer.shutdown = abyssalWindowLayerShutdown;
	windowLayer.clean = abyssalWindowLayerClean;

	datas->windowLayer = windowLayer;

	return windowLayer;
}
