#include <stdio.h>
#include <stdlib.h>

#include "abyssal_engine/window_layer.h"

AbyssalReturnInfo abyssalWindowLayerInitialize(AbyssalWindowDatas* datas)
{
	//AbyssalReturnInfo returnInfo;

	printf("Initialize abyssalWindowLayer\n");

	return CREATE_RETURN_INFO(RETURN_SUCCESS);
}

AbyssalReturnInfo abyssalWindowLayerRun(AbyssalWindowDatas* datas)
{
	//AbyssalReturnInfo returnInfo;

	printf("Run abyssalWindowLayer\n");

	return CREATE_RETURN_INFO(RETURN_SUCCESS);
}

AbyssalReturnInfo abyssalWindowLayerShutdown(AbyssalWindowDatas* datas)
{
	//AbyssalReturnInfo returnInfo;

	printf("Shutdown abyssalWindowLayer\n");

	return CREATE_RETURN_INFO(RETURN_SUCCESS);
}

AbyssalReturnInfo abyssalWindowLayerClean(AbyssalWindowDatas* datas)
{
	//AbyssalReturnInfo returnInfo;

	printf("Clean abyssalWindowLayer\n");

	return CREATE_RETURN_INFO(GRAPHICS_INIT_EXCEPTION);
}

AbyssalWindowLayer abyssalWindowLayerCreation(AbyssalWindowDatas *datas)
{
	AbyssalWindowLayer windowLayer;

	windowLayer.initialize = abyssalWindowLayerInitialize;
	windowLayer.run = abyssalWindowLayerRun;
	windowLayer.shutdown = abyssalWindowLayerShutdown;
	windowLayer.clean = abyssalWindowLayerClean;

	datas->windowLayer = windowLayer;

	return windowLayer;
}
