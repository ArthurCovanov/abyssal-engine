#include <stdio.h>
#include <stdlib.h>

#include "abyssal_engine/window_layer.h"

/*const int WIDTH = 800;
const int HEIGHT = 600;*/
static const int WIDTH = 1920;
static const int HEIGHT = 1080;

GLFWwindow* initGlfwWindow(GLFWmonitor* monitor)
{
	glfwWindowHint(GLFW_CLIENT_API, GLFW_NO_API);
	glfwWindowHint(GLFW_RESIZABLE, GLFW_FALSE);

	glfwWindowHint(GLFW_CLIENT_API, GLFW_NO_API);
	glfwWindowHint(GLFW_RESIZABLE, GLFW_FALSE);
	//glfwWindowHint(GLFW_CENTER_CURSOR, GLFW_TRUE);
	glfwWindowHint(GLFW_TRANSPARENT_FRAMEBUFFER, GLFW_TRUE);
	glfwWindowHint(GLFW_DOUBLEBUFFER, GLFW_TRUE);
	glfwWindowHint(GLFW_FOCUSED, GLFW_TRUE);

	return glfwCreateWindow(WIDTH, HEIGHT, "Vulkan", monitor, NULL);
}

AbyssalReturnInfo initGlfw(GlfwDatas* glfwDatas)
{

	// Obtenir le moniteur principal et ses dimensions
	GLFWmonitor* primaryMonitor = glfwGetPrimaryMonitor();
	glfwDatas->window = initGlfwWindow(primaryMonitor);
	//glfwDatas->window = initGlfwWindow(NULL);
	if(NULL == glfwDatas->window)
	{
		fprintf(stderr, "failed to init Glfw\n");
		return CREATE_RETURN_INFO(WINDOW_LAYER_EXCEPTION);
	}

	//glfwMakeContextCurrent(glfwDatas->window);
	//glfwFocusWindow(glfwDatas->window);

	const GLFWvidmode* vidMode = glfwGetVideoMode(primaryMonitor);

	if(!vidMode)
	{
		fprintf(stderr, "Impossible d'obtenir les informations vidéo du moniteur\n");
		glfwDestroyWindow(glfwDatas->window);
		glfwTerminate();
		return CREATE_RETURN_INFO(WINDOW_LAYER_EXCEPTION);
	}

	// Calculer la position pour centrer la fenêtre
	int windowPosX = (vidMode->width -WIDTH) / 2;
	int windowPosY = (vidMode->height - HEIGHT) / 2;

	// Positionner la fenêtre
	glfwSetWindowPos(glfwDatas->window, windowPosX, windowPosY);
	return CREATE_RETURN_INFO(RETURN_SUCCESS);
}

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

AbyssalReturnInfo abyssalWindowLayerInitialize(AbyssalWindowDatas* datas)
{
	//AbyssalReturnInfo returnInfo;

	printf("Initialize abyssalWindowLayer\n");
	return initGlfw(&(datas->glfwDatas));
	//return CREATE_RETURN_INFO(RETURN_SUCCESS);
}

AbyssalReturnInfo abyssalWindowLayerLoop(AbyssalWindowDatas* datas)
{
	//AbyssalReturnInfo returnInfo;

	printf("Loop abyssalWindowLayer\n");

	return CREATE_RETURN_INFO(RETURN_SUCCESS);
}

AbyssalReturnInfo abyssalWindowLayerRun(AbyssalWindowDatas* datas, AbyssalGraphicEngine *graphicEngine, AbyssalGraphicDatas* graphicDatas)
{
	//AbyssalReturnInfo returnInfo;

	//printf("Run abyssalWindowLayer\n");
	while(!glfwWindowShouldClose(datas->glfwDatas.window))
	{
		glfwPollEvents();
		graphicEngine->run(graphicDatas);
	}

	return CREATE_RETURN_INFO(RETURN_SUCCESS);
}

AbyssalReturnInfo abyssalWindowLayerShutdown(AbyssalWindowDatas* datas)
{
	//AbyssalReturnInfo returnInfo;

	printf("Shutdown abyssalWindowLayer\n");

	return CREATE_RETURN_INFO(RETURN_SUCCESS);
}

void destroyGlfwWindow(GLFWwindow* window)
{
	glfwDestroyWindow(window);
	glfwTerminate();
}

void destroyGlfwDatas(GlfwDatas *glfwDatas)
{
	destroyGlfwWindow(glfwDatas->window);
}

AbyssalReturnInfo abyssalWindowLayerClean(AbyssalWindowDatas* datas)
{
	//AbyssalReturnInfo returnInfo;

	printf("Clean abyssalWindowLayer\n");
	destroyGlfwDatas(&(datas->glfwDatas));
	return CREATE_RETURN_INFO(RETURN_SUCCESS);
	//return CREATE_RETURN_INFO(GRAPHICS_INIT_EXCEPTION);
}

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
