#ifndef _INC_ABYSSAL_PNG_H_
#define _INC_ABYSSAL_PNG_H_

#include "abyssal_engine/return_codes.h"

#ifdef __cplusplus
extern "C"
{
#endif

/*typedef struct AbyssalResourcesDatas AbyssalResourcesDatas;

typedef AbyssalReturnInfo (*ResourcesManagerFunction)(AbyssalResourcesDatas* datas);

typedef struct AbyssalResourcesManager
{
	ResourcesManagerFunction initialize;
	ResourcesManagerFunction run;
	ResourcesManagerFunction shutdown;
	ResourcesManagerFunction clean;
} AbyssalResourcesManager;
*/
typedef struct AbyssalPngResource
{
	char* filename;
	int width;
	int height
	int channels;
	unsigned char* bitmap;
	
} AbyssalPngResource;

unsigned char* load_png_image(const char* filename, int* width, int* height, int* channels)

#ifdef __cplusplus
}
#endif

#endif // _INC_ABYSSAL_PNG_H_
