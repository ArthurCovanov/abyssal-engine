/**
 * @file    raw_audio_codec.h
 * @brief   TEST codecs of the audio tests: raw PCM audio files (see
 *          raw_audio_codec.c) and the helper that writes one.
 *
 * @par Français
 *          Codecs de test : fichiers PCM bruts et leur écriture.
 *
 * @note    Abyssal Engine
 */

#ifndef _INC_RAW_AUDIO_CODEC_H_
#define _INC_RAW_AUDIO_CODEC_H_

#include <stddef.h>
#include <stdint.h>

/** Bytes of the raw header ("OggS" capture pattern, channels, rate, frames). */
#define RAW_AUDIO_HEADER_BYTES 16u

/** Write a raw PCM file into out (capacity bytes); returns its size, 0 when it does not fit. */
size_t raw_audio_file(unsigned char* out, size_t capacity, uint32_t channels, uint32_t rate, const int16_t* samples,
                      uint32_t frames);

#endif /* _INC_RAW_AUDIO_CODEC_H_ */
