/**
 * @file    window_layer.h
 * @brief   GLFW window layer vtable, GlfwDatas and AbyssalWindowDatas.
 *
 * @details Owns the application window (no client API — Vulkan surface) and
 *          exposes preInitialize (glfwInit), initialize (create/center window),
 *          createSurface, the poll/render run loop, shutdown and clean.
 *          AbyssalGraphicEngine is a forward type unless NEED_G_DEFINITION.
 *
 * @par Français
 *          Couche fenêtre GLFW : vtable, GlfwDatas et AbyssalWindowDatas.
 *          Fenêtre sans API client (surface Vulkan) : preInitialize
 *          (glfwInit), initialize (création/centrage), createSurface, boucle
 *          run, shutdown et clean.
 *
 * @note    Abyssal Engine
 */

#ifndef _INC_WINDOW_LAYER_H_
#define _INC_WINDOW_LAYER_H_

#include <vulkan/vulkan.h>
#include <GLFW/glfw3.h>

#include "abyssal_engine/return_codes.h"

#ifdef __cplusplus
extern "C"
{
#endif

#ifdef NEED_G_DEFINITION
	#include "abyssal_engine/abyssal_graphic_engine.h"
#else
	typedef struct AbyssalGraphicEngine AbyssalGraphicEngine;
	typedef struct AbyssalGraphicDatas AbyssalGraphicDatas;
#endif
typedef struct AbyssalWindowDatas AbyssalWindowDatas;

/** Lifecycle callback on window datas. / Callback de cycle de vie fenêtre. */
typedef AbyssalReturnInfo (*WindowLayerFunction)(AbyssalWindowDatas* datas);

/**
 * @brief   Window layer function-pointer table.
 *
 * @par Français
 *          Table de pointeurs de fonctions de la couche fenêtre.
 */
typedef struct AbyssalWindowLayer
{
	WindowLayerFunction preInitialize; /**< glfwInit before graphics. / glfwInit avant le graphique. */
	WindowLayerFunction initialize;    /**< Create and place the window. / Crée et place la fenêtre. */
	//WindowLayerFunction run;
	AbyssalReturnInfo (*createSurface)(AbyssalWindowDatas* windowDatas, AbyssalGraphicDatas* datas); /**< VkSurfaceKHR via GLFW. / Surface Vulkan via GLFW. */
	AbyssalReturnInfo (*run)(AbyssalWindowDatas* datas, AbyssalGraphicEngine *graphicEngine, AbyssalGraphicDatas* graphicDatas); /**< Poll + render loop. / Boucle poll + rendu. */
	WindowLayerFunction shutdown; /**< Orderly stop (stub). / Arrêt ordonné (stub). */
	WindowLayerFunction clean;    /**< Destroy window / terminate GLFW. / Détruit la fenêtre / termine GLFW. */
} AbyssalWindowLayer;

/**
 * @brief   GLFW-specific window handle storage.
 *
 * @par Français
 *          Stockage du handle de fenêtre GLFW.
 */
typedef struct
{
	GLFWwindow* window; /**< Main application window. / Fenêtre principale. */
} GlfwDatas;

/**
 * @brief   Window layer state held in AbyssalDatas.
 *
 * @par Français
 *          État de la couche fenêtre dans AbyssalDatas.
 */
typedef struct AbyssalWindowDatas
{
	AbyssalWindowLayer windowLayer; /**< Owned vtable copy. / Copie de vtable. */

	GlfwDatas glfwDatas; /**< GLFW window handle. / Handle fenêtre GLFW. */
	unsigned long maxFrames; /**< Stop the loop after this many frames (0 = until the window is closed). / Arrêt après ce nombre d'images (0 = jusqu'à fermeture). */
} AbyssalWindowDatas;

/**
 * @brief   Wire window-layer function pointers and store on datas.
 *
 * @par Français
 *          Branche les pointeurs de la couche fenêtre et stocke dans datas.
 *
 * @param[in,out] datas  Window datas to initialize.
 * @return  Configured AbyssalWindowLayer by value.
 */
AbyssalWindowLayer abyssalWindowLayerCreation(AbyssalWindowDatas* datas);

#ifdef __cplusplus
}
#endif

#endif /* _INC_WINDOW_LAYER_H_ */
