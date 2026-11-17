/**
 * @file    png.h
 * @brief   PNG resource descriptor and load_png_image declaration.
 *
 * @details Declares AbyssalPngResource (filename, dimensions, channels,
 *          bitmap) and the libpng-based loader used by the resources path.
 *
 * @par Français
 *          Descripteur de ressource PNG et déclaration de load_png_image.
 *          AbyssalPngResource (fichier, dimensions, canaux, bitmap) et le
 *          chargeur basé sur libpng.
 *
 * @note    Abyssal Engine
 */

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

/**
 * @brief   In-memory PNG resource handle.
 *
 * @par Français
 *          Poignée de ressource PNG en mémoire.
 *
 * @warning Missing semicolon after the height field (pre-existing syntax
 *          issue; not fixed in comments-only pass).
 * @warning Function prototype below may lack a terminating semicolon.
 */
typedef struct AbyssalPngResource
{
	char* filename;          /**< Source path. / Chemin source. */
	int width;               /**< Pixel width. / Largeur en pixels. */
	int height
	int channels;            /**< Components per pixel after load. / Composantes par pixel. */
	unsigned char* bitmap;   /**< Interleaved pixel bytes. / Octets pixels entrelacés. */

} AbyssalPngResource;

/**
 * @brief   Load a PNG file into an 8-bit RGBA (or expanded) bitmap.
 *
 * @par Français
 *          Charge un fichier PNG en bitmap 8 bits RGBA (ou étendu).
 *
 * @param[in]  filename  Path to the PNG file.
 * @param[out] width     Image width in pixels.
 * @param[out] height    Image height in pixels.
 * @param[out] channels  Channel count after conversion.
 * @return  malloc'd pixel buffer, or NULL on failure (caller frees).
 */
unsigned char* load_png_image(const char* filename, int* width, int* height, int* channels)

#ifdef __cplusplus
}
#endif

#endif /* _INC_ABYSSAL_PNG_H_ */
