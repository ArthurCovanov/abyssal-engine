#ifndef _INC_RESOURCES_MANAGER_H_
#define _INC_RESOURCES_MANAGER_H_

#include "abyssal_engine/return_codes.h"

#ifdef __cplusplus
extern "C"
{
#endif

typedef struct AbyssalResourcesDatas AbyssalResourcesDatas;

typedef AbyssalReturnInfo (*ResourcesManagerFunction)(AbyssalResourcesDatas* datas);

typedef struct AbyssalResourcesManager
{
	ResourcesManagerFunction initialize;
	ResourcesManagerFunction run;
	ResourcesManagerFunction shutdown;
	ResourcesManagerFunction clean;
} AbyssalResourcesManager;

typedef struct AbyssalResourcesDatas
{
	AbyssalResourcesManager resourcesManager;
} AbyssalResourcesDatas;

AbyssalResourcesManager abyssalResourcesManagerCreation(AbyssalResourcesDatas* datas);

#ifdef __cplusplus
}
#endif

#endif // _INC_RESOURCES_MANAGER_H_
