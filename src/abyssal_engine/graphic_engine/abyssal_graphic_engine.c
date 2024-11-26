#include <stdio.h>
#include <stdlib.h>

#include "abyssal_engine/graphic_engine/abyssal_graphic_engine.h"

AbyssalReturnInfo abyssalGraphicEngineInitialize(AbyssalGraphicDatas* datas)
{
	//AbyssalReturnInfo returnInfo;

	printf("Initialize AbyssalGraphicEngine\n");

	return CREATE_RETURN_INFO(RETURN_SUCCESS);
}

AbyssalReturnInfo abyssalGraphicEngineeRun(AbyssalGraphicDatas* datas)
{
	//AbyssalReturnInfo returnInfo;

	printf("Run AbyssalGraphicEngine\n");

	return CREATE_RETURN_INFO(RETURN_SUCCESS);
}

AbyssalReturnInfo abyssalGraphicEngineShutdown(AbyssalGraphicDatas* datas)
{
	//AbyssalReturnInfo returnInfo;

	printf("Shutdown AbyssalGraphicEngine\n");

	return CREATE_RETURN_INFO(RETURN_SUCCESS);
}

AbyssalReturnInfo abyssalGraphicEngineClean(AbyssalGraphicDatas* datas)
{
	//AbyssalReturnInfo returnInfo;

	printf("Clean AbyssalGraphicEngine\n");

	return CREATE_RETURN_INFO(GRAPHICS_INIT_EXCEPTION);
}

AbyssalGraphicEngine abyssalGraphicEngineCreation(AbyssalGraphicDatas *datas)
{
	AbyssalGraphicEngine graphicEngine;

	graphicEngine.initialize = abyssalGraphicEngineInitialize;
	graphicEngine.run = abyssalGraphicEngineeRun;
	graphicEngine.shutdown = abyssalGraphicEngineShutdown;
	graphicEngine.clean = abyssalGraphicEngineClean;

	datas->graphicEngine = graphicEngine;

	return graphicEngine;
}