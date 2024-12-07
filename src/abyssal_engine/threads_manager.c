#include <stdio.h>
#include <stdlib.h>

#include "abyssal_engine/threads_manager.h"

AbyssalReturnInfo abyssalThreadsManagerInitialize(AbyssalThreadsDatas* datas)
{
	//AbyssalReturnInfo returnInfo;

	printf("Initialize AbyssalThreadsManager\n");

	return CREATE_RETURN_INFO(RETURN_SUCCESS);
}

AbyssalReturnInfo abyssalThreadsManagerRun(AbyssalThreadsDatas* datas)
{
	//AbyssalReturnInfo returnInfo;

	printf("Run AbyssalThreadsManager\n");

	return CREATE_RETURN_INFO(RETURN_SUCCESS);
}

AbyssalReturnInfo abyssalThreadsManagerShutdown(AbyssalThreadsDatas* datas)
{
	//AbyssalReturnInfo returnInfo;

	printf("Shutdown AbyssalThreadsManager\n");

	return CREATE_RETURN_INFO(RETURN_SUCCESS);
}

AbyssalReturnInfo abyssalThreadsManagerClean(AbyssalThreadsDatas* datas)
{
	//AbyssalReturnInfo returnInfo;

	printf("Clean AbyssalThreadsManager\n");

	return CREATE_RETURN_INFO(GRAPHICS_INIT_EXCEPTION);
}

AbyssalThreadsManager abyssalThreadsManagerCreation(AbyssalThreadsDatas *datas)
{
	AbyssalThreadsManager threadsManager;

	threadsManager.initialize = abyssalThreadsManagerInitialize;
	threadsManager.run = abyssalThreadsManagerRun;
	threadsManager.shutdown = abyssalThreadsManagerShutdown;
	threadsManager.clean = abyssalThreadsManagerClean;

	datas->threadsManager = threadsManager;

	return threadsManager;
}
