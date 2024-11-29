#ifndef _INC_CONFIGURATION_LAYER_H_
#define _INC_CONFIGURATION_LAYER_H_

#include "abyssal_engine/layers/layers_exceptions.h"

#ifdef __cplusplus
extern "C"
{
#endif

typedef struct AbyssalConfigurationDatas AbyssalConfigurationDatas;

typedef AbyssalReturnInfo (*ConfigurationLayerFunction)(AbyssalConfigurationDatas* datas);

typedef struct AbyssalConfigurationLayer
{
	ConfigurationLayerFunction initialize;
	ConfigurationLayerFunction run;
	ConfigurationLayerFunction shutdown;
	ConfigurationLayerFunction clean;
} AbyssalConfigurationLayer;

typedef struct AbyssalConfigurationDatas
{
	AbyssalConfigurationLayer configurationLayer;
} AbyssalConfigurationDatas;

AbyssalConfigurationLayer AbyssalConfigurationLayerCreation(AbyssalConfigurationDatas* datas);

#ifdef __cplusplus
}
#endif

#endif // _INC_CONFIGURATION_LAYER_H_
