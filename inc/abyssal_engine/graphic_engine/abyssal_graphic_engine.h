#ifndef _INC_ABYSSAL_GRAPHIC_ENGINE_H_
#define _INC_ABYSSAL_GRAPHIC_ENGINE_H_

#include "abyssal_engine/return_codes.h"

#ifdef __cplusplus
extern "C"
{
#endif

typedef struct AbyssalGraphicDatas AbyssalGraphicDatas;

typedef AbyssalReturnInfo (*GraphicEngineFunction)(AbyssalGraphicDatas* datas);

typedef struct AbyssalGraphicEngine
{
	GraphicEngineFunction initialize;
	GraphicEngineFunction run;
	GraphicEngineFunction shutdown;
	GraphicEngineFunction clean;
} AbyssalGraphicEngine;

typedef struct AbyssalGraphicDatas
{
	AbyssalGraphicEngine graphicEngine;
} AbyssalGraphicDatas;

AbyssalGraphicEngine abyssalGraphicEngineCreation(AbyssalGraphicDatas *datas);

#ifdef __cplusplus
}
#endif

#endif /* INC_ABYSSAL_GRAPHIC_ENGINE_H_ */
