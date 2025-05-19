#ifndef _INC_RESOURCES_LOADER_H_
#define _INC_RESOURCES_LOADER_H_

#include "abyssal_engine/return_codes.h"
#include "abyssal_engine/resources_manager.h"

#ifdef __cplusplus
extern "C"
{
#endif

void* load_texture(const char* path);
void* load_shader(const char* path);
void* load_text(const char* path);
void* load_image(const char* path);

void* load_resource_by_type(ResourceType type, const char* path) {
    switch (type) {
        case RESOURCE_TEXTURE: return load_texture(path);
        case RESOURCE_SHADER:  return load_shader(path);
        //case RESOURCE_TEXT:    return load_text(path);
        //case RESOURCE_IMAGE:   return load_image(path);
        // ...
        default: return NULL;
    }
}

#ifdef __cplusplus
}
#endif

#endif // _INC_RESOURCES_MANAGER_H_
