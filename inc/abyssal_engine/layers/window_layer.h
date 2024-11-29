#ifndef _INC_WINDOW_LAYER_H_
#define _INC_WINDOW_LAYER_H_

#include "abyssal_engine/layers/layers_exceptions.h"

#ifdef __cplusplus
extern "C"
{
#endif

typedef struct AbyssalWindowDatas AbyssalWindowDatas;

typedef AbyssalReturnInfo (*WindowLayerFunction)(AbyssalWindowDatas* datas);

typedef struct AbyssalWindowLayer
{
	WindowLayerFunction initialize;
	WindowLayerFunction run;
	WindowLayerFunction shutdown;
	WindowLayerFunction clean;
} AbyssalWindowLayer;

typedef struct AbyssalWindowDatas
{
	AbyssalWindowLayer windowsLayer;
} AbyssalWindowDatas;

AbyssalWindowLayer AbyssalWindowLayerCreation(AbyssalWindowDatas* datas);

#ifdef __cplusplus
}
#endif

#endif // _INC_WINDOW_LAYER_H_
