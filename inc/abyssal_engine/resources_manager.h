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
	
	AbyssalReturnInfo (*loadResourceByName)(AbyssalResourcesDatas* datas, char* name);
	AbyssalReturnInfo (*loadResourceByHash)(AbyssalResourcesDatas* datas, char* name);
	AbyssalReturnInfo (*ifResourceLoaded)(AbyssalResourcesDatas* datas, char* name);
} AbyssalResourcesManager;

typedef enum {
    RESOURCE_MAIN_CONFIGURATION,
    //RESOURCE_NEURAL_NETWORK,
    RESOURCE_TEXTURE,
    RESOURCE_MODEL,
    RESOURCE_SOUND,
    RESOURCE_SHADER,
    RESOURCE_UNKNOWN
} ResourceType;

typedef struct {
    int id;
    ResourceType type;
    char* name;
    void* datas;
} Resource;

typedef struct
{
    ResourceType type;
    Resource** resources;
    size_t count;
    size_t capacity;
} ResourcesSet;

typedef struct AbyssalResourcesDatas
{
	AbyssalResourcesManager resourcesManager;
	ResourcesSet* resourcesSets;
} AbyssalResourcesDatas;

AbyssalResourcesManager abyssalResourcesManagerCreation(AbyssalResourcesDatas* datas);

#ifdef __cplusplus
}
#endif

#endif // _INC_RESOURCES_MANAGER_H_
