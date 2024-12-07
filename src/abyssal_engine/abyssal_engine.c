#include <stdio.h>

#include "abyssal_engine/abyssal_engine.h"

AbyssalReturnInfo abyssalEngineInitialize(AbyssalDatas* datas)
{
	AbyssalReturnInfo returnInfo;

	printf("Initialize AbyssalEngine\n");
    AbyssalEngine engine=datas->engine;

	returnInfo = engine.audioEngine.initialize(NULL);
	if(RETURN_SUCCESS != returnInfo.code) return returnInfo;

	returnInfo = engine.graphicEngine.initialize(NULL);
	if(RETURN_SUCCESS != returnInfo.code) return returnInfo;

	return CREATE_RETURN_INFO(RETURN_SUCCESS);
}

AbyssalReturnInfo abyssalEngineRun(AbyssalDatas* datas)
{
	AbyssalReturnInfo returnInfo;

	printf("Run AbyssalEngine\n");
    AbyssalEngine engine=datas->engine;

	returnInfo = engine.audioEngine.run(NULL);
	if(RETURN_SUCCESS != returnInfo.code) return returnInfo;

	returnInfo = engine.graphicEngine.run(NULL);
	if(RETURN_SUCCESS != returnInfo.code) return returnInfo;

	return CREATE_RETURN_INFO(RETURN_SUCCESS);
}

AbyssalReturnInfo abyssalEngineClean(AbyssalDatas* datas)
{
	AbyssalReturnInfo returnInfo;

	printf("Clean AbyssalEngine\n");
    AbyssalEngine engine=datas->engine;

	returnInfo = engine.audioEngine.clean(NULL);
	if(RETURN_SUCCESS != returnInfo.code) return returnInfo;

	returnInfo = engine.graphicEngine.clean(NULL);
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

	engine.initialize = abyssalEngineInitialize;
	engine.run = abyssalEngineRun;
	engine.clean = abyssalEngineClean;

	datas->engine = engine;

	return engine;
}
