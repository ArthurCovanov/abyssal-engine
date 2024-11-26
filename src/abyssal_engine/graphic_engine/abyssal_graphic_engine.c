#include <stdio.h>
#include <stdlib.h>

#include "abyssal_engine/graphic_engine/abyssal_graphic_engine.h"

void abyssalGraphicEngineInitialize(AbyssalGraphicDatas* datas)
{
	printf("Initialize AbyssalGraphicEngine\n");
}

void abyssalGraphicEngineeRun(AbyssalGraphicDatas* datas)
{
	printf("Run AbyssalGraphicEngine\n");
}

void abyssalGraphicEngineShutdown(AbyssalGraphicDatas* datas)
{
	printf("Shutdown AbyssalGraphicEngine\n");
}

void abyssalGraphicEngineClean(AbyssalGraphicDatas* datas)
{
	printf("Clean AbyssalGraphicEngine\n");
}

AbyssalGraphicEngine abyssalGraphicEngineCreation()
{
	AbyssalGraphicEngine graphicEngine;
	graphicEngine.initialize = abyssalGraphicEngineInitialize;
	graphicEngine.run = abyssalGraphicEngineeRun;
	graphicEngine.shutdown = abyssalGraphicEngineShutdown;
	graphicEngine.clean = abyssalGraphicEngineClean;
	return graphicEngine;
}