#include <stdio.h>

#include "abyssal_engine/abyssal_engine.h"

void abyssalEngineInitialize(AbyssalDatas* datas)
{
	printf("Initialize AbyssalEngine\n");
    AbyssalEngine engine=datas->engine;
	engine.audio.initialize(NULL);
	engine.graphic.initialize(NULL);
}

void abyssalEngineRun(AbyssalDatas* datas)
{
	printf("Run AbyssalEngine\n");
}

void abyssalEngineClean(AbyssalDatas* datas)
{
	printf("Clean AbyssalEngine\n");
}

AbyssalEngine abyssalEngineCreation(AbyssalDatas *datas)
{
    AbyssalEngine engine;

    engine.audio = abyssalAudioEngineCreation();
    engine.graphic = abyssalGraphicEngineCreation();

    engine.initialize = abyssalEngineInitialize;
    engine.run = abyssalEngineRun;
    engine.clean = abyssalEngineClean;

	datas->engine = engine;
    return engine;
}