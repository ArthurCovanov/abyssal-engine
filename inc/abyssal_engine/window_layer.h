#ifndef _INC_WINDOW_LAYER_H_
#define _INC_WINDOW_LAYER_H_

#include <e_libs/vulkan/vulkan.h>
#include <e_libs/GLFW/glfw3.h>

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

typedef AbyssalReturnInfo (*WindowLayerFunction)(AbyssalWindowDatas* datas);

typedef struct AbyssalWindowLayer
{
	WindowLayerFunction preInitialize;
	WindowLayerFunction initialize;
	//WindowLayerFunction run;
	AbyssalReturnInfo (*createSurface)(AbyssalWindowDatas* windowDatas, AbyssalGraphicDatas* datas);
	AbyssalReturnInfo (*run)(AbyssalWindowDatas* datas, AbyssalGraphicEngine *graphicEngine, AbyssalGraphicDatas* graphicDatas);
	WindowLayerFunction shutdown;
	WindowLayerFunction clean;
} AbyssalWindowLayer;

typedef struct
{
	GLFWwindow* window;
} GlfwDatas;

typedef struct AbyssalWindowDatas
{
	AbyssalWindowLayer windowLayer;

	GlfwDatas glfwDatas;
} AbyssalWindowDatas;

AbyssalWindowLayer abyssalWindowLayerCreation(AbyssalWindowDatas* datas);

#ifdef __cplusplus
}
#endif

#endif // _INC_WINDOW_LAYER_H_
