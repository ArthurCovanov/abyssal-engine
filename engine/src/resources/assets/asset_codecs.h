/**
 * @file    asset_codecs.h
 * @brief   INTERNAL: library-backed decoders the asset layer uses (PNG ->
 *          RGBA8 image, Ogg Vorbis -> 16-bit PCM), chosen at build time.
 *
 * @details Two implementations of the same functions, one per build:
 *          asset_codecs.c (PC library: libpng and vorbisfile, through the
 *          built-in loaders of resources/loader) and asset_codecs_none.c
 *          (builds without those libraries, e.g. Android: decode returns
 *          ASSET_UNSUPPORTED_EXCEPTION). No preprocessor conditional: the build selects
 *          The vtables are used for decode + destroy only (no finalize, no
 *          placeholder): the asset layer calls them with its own loader
 *          context, so their allocations go through the engine allocator.
 *
 * @par Français
 *          Décodeurs adossés à des bibliothèques (PNG, Ogg Vorbis), choisis
 *          à la compilation : asset_codecs.c (PC) ou asset_codecs_none.c
 *          (sans ces bibliothèques : ASSET_UNSUPPORTED_EXCEPTION).
 *
 * @note    Abyssal Engine
 */

#ifndef _INC_ASSET_CODECS_H_
#define _INC_ASSET_CODECS_H_

#include "resources/loader/resource_loader.h"

#ifdef __cplusplus
extern "C"
{
#endif

/** PNG decoder: decode(bytes) -> resource_image (RGBA8), destroy(image). Default limits. */
void asset_codec_image(resource_loader* out);

/** Ogg Vorbis decoder: decode(bytes) -> resource_audio_pcm, destroy(pcm). Default limits. */
void asset_codec_audio(resource_loader* out);

#ifdef __cplusplus
}
#endif

#endif /* _INC_ASSET_CODECS_H_ */
