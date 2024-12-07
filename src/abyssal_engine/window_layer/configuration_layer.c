#include <stdio.h>
#include <stdlib.h>

#include "abyssal_engine/layers/configuration_layer.h"

AbyssalReturnInfo AbyssalConfigurationLayerInitialize(AbyssalConfigurationDatas* datas)
{
	//AbyssalReturnInfo returnInfo;

	printf("Initialize AbyssalConfigurationLayer\n");

	return CREATE_RETURN_INFO(RETURN_SUCCESS);
}

AbyssalReturnInfo AbyssalConfigurationLayereRun(AbyssalConfigurationDatas* datas)
{
	//AbyssalReturnInfo returnInfo;

	printf("Run AbyssalConfigurationLayer\n");

	return CREATE_RETURN_INFO(RETURN_SUCCESS);
}

AbyssalReturnInfo AbyssalConfigurationLayerShutdown(AbyssalConfigurationDatas* datas)
{
	//AbyssalReturnInfo returnInfo;

	printf("Shutdown AbyssalConfigurationLayer\n");

	return CREATE_RETURN_INFO(RETURN_SUCCESS);
}

AbyssalReturnInfo AbyssalConfigurationLayerClean(AbyssalConfigurationDatas* datas)
{
	//AbyssalReturnInfo returnInfo;

	printf("Clean AbyssalConfigurationLayer\n");

	return CREATE_RETURN_INFO(GRAPHICS_INIT_EXCEPTION);
}

AbyssalConfigurationLayer AbyssalConfigurationLayerCreation(AbyssalConfigurationDatas *datas)
{
	AbyssalConfigurationLayer configurationLayer;

	configurationLayer.initialize = AbyssalConfigurationLayerInitialize;
	configurationLayer.run = AbyssalConfigurationLayereRun;
	configurationLayer.shutdown = AbyssalConfigurationLayerShutdown;
	configurationLayer.clean = AbyssalConfigurationLayerClean;

	datas->configurationLayer = configurationLayer;

	return configurationLayer;
}
