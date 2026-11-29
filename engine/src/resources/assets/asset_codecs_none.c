/**
 * @file    asset_codecs_none.c
 * @brief   Asset codecs of builds without libpng / vorbisfile (Android): every
 *          decode returns ASSET_UNSUPPORTED_EXCEPTION (see asset_codecs.h).
 *          The engine raw texture / mesh formats, SPIR-V and raw data still
 *          load: they need no codec library.
 *
 * @par Français
 *          Codecs des builds sans libpng / vorbisfile (Android) : chaque
 *          décodage rend ASSET_UNSUPPORTED_EXCEPTION. Les formats bruts du
 *          moteur, le SPIR-V et les données brutes restent chargeables.
 *
 * @note    Abyssal Engine
 */

#include <stddef.h>
#include <string.h>

#include "resources/assets/asset_codecs.h"

static AbyssalReturnCode codec_none_decode(void* user, resource_loader_ctx* ctx, const void* bytes, size_t size, void** cpu_out)
{
	(void)user;
	(void)ctx;
	(void)bytes;
	(void)size;
	*cpu_out = NULL;
	return ASSET_UNSUPPORTED_EXCEPTION;
}

static void codec_none_destroy(void* user, resource_loader_ctx* ctx, void* payload)
{
	(void)user;
	(void)ctx;
	(void)payload;
}

static void codec_none(resource_loader* out, resource_type type, const char* name)
{
	memset(out, 0, sizeof(*out));
	out->type = type;
	out->name = name;
	out->decode = codec_none_decode;
	out->destroy = codec_none_destroy;
}

void asset_codec_image(resource_loader* out)
{
	codec_none(out, RES_IMAGE, "image (no codec)");
}

void asset_codec_audio(resource_loader* out)
{
	codec_none(out, RES_AUDIO, "audio (no codec)");
}
