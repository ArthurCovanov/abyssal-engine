#include <stdio.h>

#include "abyssal_engine/abyssal_engine.h"

AbyssalReturnInfo abyssalEngineInitialize(AbyssalDatas* datas)
{
	AbyssalReturnInfo returnInfo;

	printf("Initialize AbyssalEngine\n");
    AbyssalEngine engine=datas->engine;

	returnInfo = engine.audio.initialize(NULL);
	if(RETURN_SUCCESS != returnInfo.code) return returnInfo;

	returnInfo = engine.graphic.initialize(NULL);
	if(RETURN_SUCCESS != returnInfo.code) return returnInfo;

	return CREATE_RETURN_INFO(RETURN_SUCCESS);
}

AbyssalReturnInfo abyssalEngineRun(AbyssalDatas* datas)
{
	AbyssalReturnInfo returnInfo;

	printf("Run AbyssalEngine\n");
    AbyssalEngine engine=datas->engine;

	returnInfo = engine.audio.run(NULL);
	if(RETURN_SUCCESS != returnInfo.code) return returnInfo;

	returnInfo = engine.graphic.run(NULL);
	if(RETURN_SUCCESS != returnInfo.code) return returnInfo;

	return CREATE_RETURN_INFO(RETURN_SUCCESS);
}

AbyssalReturnInfo abyssalEngineClean(AbyssalDatas* datas)
{
	AbyssalReturnInfo returnInfo;

	printf("Clean AbyssalEngine\n");
    AbyssalEngine engine=datas->engine;

	returnInfo = engine.audio.clean(NULL);
	if(RETURN_SUCCESS != returnInfo.code) return returnInfo;

	returnInfo = engine.graphic.clean(NULL);
	if(RETURN_SUCCESS != returnInfo.code) return returnInfo;

	return CREATE_RETURN_INFO(RETURN_SUCCESS);
}

AbyssalEngine abyssalEngineCreation(AbyssalDatas *datas)
{
    AbyssalEngine engine;

    engine.audio = abyssalAudioEngineCreation(&(datas->audioDatas));
    engine.graphic = abyssalGraphicEngineCreation(&(datas->graphicDatas));

    engine.initialize = abyssalEngineInitialize;
    engine.run = abyssalEngineRun;
    engine.clean = abyssalEngineClean;

	datas->engine = engine;

    return engine;
}