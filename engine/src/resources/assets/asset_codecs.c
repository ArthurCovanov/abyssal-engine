/**
 * @file    asset_codecs.c
 * @brief   Asset codecs of the PC library: the built-in libpng and vorbisfile
 *          loaders (see asset_codecs.h).
 *
 * @par Français
 *          Codecs des assets de la bibliothèque PC : loaders intégrés libpng
 *          et vorbisfile.
 *
 * @note    Abyssal Engine
 */

#include <stddef.h>

#include "resources/assets/asset_codecs.h"

void asset_codec_image(resource_loader* out)
{
	resource_loader_image(out, NULL);
	out->make_placeholder = NULL;
}

void asset_codec_audio(resource_loader* out)
{
	resource_loader_audio(out, NULL);
	out->make_placeholder = NULL;
}
