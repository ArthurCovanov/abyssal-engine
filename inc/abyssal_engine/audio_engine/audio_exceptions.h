/**
 * @file    audio_exceptions.h
 * @brief   X-macro exception list for the audio engine.
 *
 * @details Defines AUDIO_EXCEPTIONS (init / playback failures) included by
 *          return_codes.h into AbyssalReturnCode.
 *
 * @par Français
 *          Liste X-macro d'exceptions du moteur audio. AUDIO_EXCEPTIONS
 *          (init / lecture) est inclus dans AbyssalReturnCode.
 *
 * @note    Abyssal Engine
 */

#ifndef AUDIO_EXCEPTIONS_H
#define AUDIO_EXCEPTIONS_H

/** Audio-domain exception enumerators + messages. / Exceptions audio + messages. */
#define AUDIO_EXCEPTIONS \
	EXCEPTION(AUDIO_INIT_EXCEPTION,    "Failed to init the audio engine") \
	EXCEPTION(AUDIO_PLAYING_EXCEPTION, "Failed to play an audio")

#endif /* AUDIO_EXCEPTIONS_H */
