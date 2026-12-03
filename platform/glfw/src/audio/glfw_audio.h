/**
 * @file    glfw_audio.h
 * @brief   Private state of the OpenAL audio backend (glfw_audio.c).
 *
 * @details Defines the full (opaque to users of platform_glfw.h) backend
 *          state: one OpenAL device/context/source/buffer set, one stream
 *          thread, one scratch buffer never allocated inside the loop, and
 *          relaxed atomics read by abyssal_platform_glfw_audio_get_stats.
 *          No mutable global, no static state with storage duration: every
 *          backend instance lives in its own structure.
 *
 * @par Français
 *          État privé du backend audio OpenAL (glfw_audio.c) : définition
 *          complète (opaque pour les utilisateurs de platform_glfw.h) de
 *          l'état du backend : un contexte/source/tampons OpenAL, un thread
 *          de flux, un tampon de travail jamais alloué dans la boucle, et
 *          des atomiques détendus lus par abyssal_platform_glfw_audio_get_stats.
 *          Aucun mutable global, aucun état statique : chaque instance du
 *          backend vit dans sa propre structure.
 *
 * @note    Abyssal Engine
 */

#ifndef _INC_GLFW_AUDIO_H_
#define _INC_GLFW_AUDIO_H_

#include <stdatomic.h>
#include <stddef.h>
#include <stdint.h>
#include <pthread.h>

#include <AL/al.h>
#include <AL/alc.h>

#include "platform_glfw.h"

/** Opaque-to-users backend state (the full definition lives here). */
struct abyssal_platform_glfw_audio
{
    abyssal_engine* engine;             /**< Engine instance (mixer client). */
    abyssal_engine_audio_stream* stream; /**< Render side of the opened mixer. */

    pthread_t thread;                   /**< Stream thread (always created on start). */
    atomic_int stop;                    /**< 1 = the stream thread must finish. */

    /* OpenAL (NULL / 0 when silent). Touched only by the stream thread,
     * torn down on the calling thread after the join. */
    ALCdevice* device;
    ALCcontext* context;
    ALuint source;
    ALuint* buffers;                    /**< buffer_count names, or NULL. */
    uint32_t buffer_count;
    uint32_t buffer_frames;
    uint32_t sample_rate;
    int device_open;                    /**< 1 = device open, 0 = silent. */
    char device_name[256];              /**< Device name, "" when silent. */

    int16_t* scratch;                   /**< buffer_frames x 2 samples, allocated at start. */

    /* Silent-mode real-time pacing (touched by the stream thread only). */
    uint64_t silent_due_ns;             /**< Next render deadline (monotonic ns), 0 = not armed. */

    /* Counters: single writer (stream thread), relaxed readers (engine thread);
     * the join at stop gives happens-before. */
    atomic_uint_least64_t buffers_queued;
    atomic_uint_least64_t buffers_processed;
    atomic_uint_least64_t underruns;
    atomic_uint_least64_t frames_rendered;
};

#endif /* _INC_GLFW_AUDIO_H_ */
