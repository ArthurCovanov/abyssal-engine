#include <stdio.h>

#include "abyssal_engine/abyssal_engine.h"

AbyssalReturnInfo abyssalEnginePreInitialize(AbyssalDatas* datas)
{
	AbyssalReturnInfo returnInfo;

	printf("PreInitialize AbyssalEngine\n");
    AbyssalEngine engine=datas->engine;

	returnInfo = engine.audioEngine.initialize(NULL);
	if(RETURN_SUCCESS != returnInfo.code) return returnInfo;

	returnInfo = engine.windowLayer.initialize(&(datas->windowDatas));
	if(RETURN_SUCCESS != returnInfo.code) return returnInfo;

	returnInfo = engine.graphicEngine.preinitialize(&(datas->graphicDatas));
	if(RETURN_SUCCESS != returnInfo.code) return returnInfo;

	return CREATE_RETURN_INFO(RETURN_SUCCESS);
}

AbyssalReturnInfo abyssalEngineInitialize(AbyssalDatas* datas)
{
	AbyssalReturnInfo returnInfo;

	printf("Initialize AbyssalEngine\n");
    AbyssalEngine engine=datas->engine;

	returnInfo = engine.audioEngine.initialize(NULL);
	if(RETURN_SUCCESS != returnInfo.code) return returnInfo;

	returnInfo = engine.windowLayer.initialize(&(datas->windowDatas));
	if(RETURN_SUCCESS != returnInfo.code) return returnInfo;

	returnInfo = engine.graphicEngine.preinitialize(&(datas->graphicDatas));
	if(RETURN_SUCCESS != returnInfo.code) return returnInfo;

	printf("A\n");
	returnInfo = engine.windowLayer.createSurface(&(datas->windowDatas), &(datas->graphicDatas));
	if(RETURN_SUCCESS != returnInfo.code) return returnInfo;

	printf("B\n");
	returnInfo = engine.graphicEngine.initialize(&(datas->graphicDatas));
	if(RETURN_SUCCESS != returnInfo.code) return returnInfo;

	return CREATE_RETURN_INFO(RETURN_SUCCESS);
}

AbyssalReturnInfo abyssalEngineRun(AbyssalDatas* datas)
{
	AbyssalReturnInfo returnInfo;

	//printf("Run AbyssalEngine\n");
    AbyssalEngine engine=datas->engine;

	returnInfo = engine.audioEngine.run(&(datas->audioDatas));
	if(RETURN_SUCCESS != returnInfo.code) return returnInfo;

	returnInfo = engine.graphicEngine.run(&(datas->graphicDatas));
	if(RETURN_SUCCESS != returnInfo.code) return returnInfo;

	returnInfo = engine.windowLayer.run(&(datas->windowDatas), &(datas->engine.graphicEngine), &(datas->graphicDatas));
	if(RETURN_SUCCESS != returnInfo.code) return returnInfo;


	return CREATE_RETURN_INFO(RETURN_SUCCESS);
}

AbyssalReturnInfo abyssalEngineShutdown(AbyssalDatas* datas)
{
	printf("Shutdown AbyssalEngine\n");

	return CREATE_RETURN_INFO(RETURN_SUCCESS);
}

AbyssalReturnInfo abyssalEngineClean(AbyssalDatas* datas)
{
	AbyssalReturnInfo returnInfo;

	printf("Clean AbyssalEngine\n");
    AbyssalEngine engine=datas->engine;

	returnInfo = engine.audioEngine.clean(&(datas->audioDatas));
	if(RETURN_SUCCESS != returnInfo.code) return returnInfo;

	returnInfo = engine.windowLayer.clean(&(datas->windowDatas));
	if(RETURN_SUCCESS != returnInfo.code) return returnInfo;

	returnInfo = engine.graphicEngine.clean(&(datas->graphicDatas));
	if(RETURN_SUCCESS != returnInfo.code) return returnInfo;

	return CREATE_RETURN_INFO(RETURN_SUCCESS);
}

AbyssalEngine abyssalEngineCreation(AbyssalDatas *datas)
{
	AbyssalEngine engine;

	engine.resourcesManager = abyssalResourcesManagerCreation(&(datas->resourcesDatas));
	engine.threadsManager   = abyssalThreadsManagerCreation(&(datas->threadsDatas));

	engine.windowLayer      = abyssalWindowLayerCreation(&(datas->windowDatas));

	engine.audioEngine      = abyssalAudioEngineCreation(&(datas->audioDatas));
	engine.graphicEngine    = abyssalGraphicEngineCreation(&(datas->graphicDatas));

	engine.preInitialize = abyssalEnginePreInitialize;
	engine.initialize = abyssalEngineInitialize;
	engine.run = abyssalEngineRun;
	engine.shutdown = abyssalEngineShutdown;
	engine.clean = abyssalEngineClean;

	datas->engine = engine;

	return engine;
}
