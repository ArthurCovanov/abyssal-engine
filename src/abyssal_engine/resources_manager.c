#include <stdio.h>
#include <stdlib.h>

#include "abyssal_engine/resources_manager.h"

AbyssalReturnInfo abyssalResourcesManagerInitialize(AbyssalResourcesDatas* datas)
{
	//AbyssalReturnInfo returnInfo;

	printf("Initialize abyssalResourcesManager\n");

	return CREATE_RETURN_INFO(RETURN_SUCCESS);
}

AbyssalReturnInfo abyssalResourcesManagerRun(AbyssalResourcesDatas* datas)
{
	//AbyssalReturnInfo returnInfo;

	printf("Run abyssalResourcesManager\n");

	return CREATE_RETURN_INFO(RETURN_SUCCESS);
}

AbyssalReturnInfo abyssalResourcesManagerShutdown(AbyssalResourcesDatas* datas)
{
	//AbyssalReturnInfo returnInfo;

	printf("Shutdown abyssalResourcesManager\n");

	return CREATE_RETURN_INFO(RETURN_SUCCESS);
}

AbyssalReturnInfo abyssalResourcesManagerClean(AbyssalResourcesDatas* datas)
{
	//AbyssalReturnInfo returnInfo;

	printf("Clean abyssalResourcesManager\n");

	return CREATE_RETURN_INFO(GRAPHICS_INIT_EXCEPTION);
}

AbyssalResourcesManager abyssalResourcesManagerCreation(AbyssalResourcesDatas *datas)
{
	AbyssalResourcesManager resourcesManager;

	resourcesManager.initialize = abyssalResourcesManagerInitialize;
	resourcesManager.run = abyssalResourcesManagerRun;
	resourcesManager.shutdown = abyssalResourcesManagerShutdown;
	resourcesManager.clean = abyssalResourcesManagerClean;

	datas->resourcesManager = resourcesManager;

	return resourcesManager;
}
