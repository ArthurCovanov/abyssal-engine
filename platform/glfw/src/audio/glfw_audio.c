/**
 * @file    glfw_audio.c
 * @brief   OpenAL audio device backend for the PC platform (Mission 0009).
 *
 * @details The host owns the audio device: start() opens the engine mixer,
 *          then the default OpenAL device (+ context, one source, N buffers),
 *          and starts ONE stream thread. The thread pulls interleaved stereo
 *          S16 PCM from abyssal_engine_audio_render into a scratch buffer
 *          allocated at start (never in the loop) and feeds OpenAL buffers.
 *          Without a device (alcOpenDevice failure) or in silent mode the
 *          thread keeps pumping the mixer in real time (clock_gettime pacing,
 *          catch up at most buffer_count buffers) into a discarded scratch
 *          buffer: voices progress and end exactly as with a device, output
 *          silent, no OpenAL call. One log line on success (stdout) or on
 *          failure (stderr); RETURN_SUCCESS in both modes.
 *          stop() joins the thread and tears down OpenAL on the calling
 *          thread; the engine mixer stays open until abyssal_engine_destroy.
 *
 * @par Français
 *          Backend audio périphérique OpenAL de la plateforme PC (Mission
 *          0009). L'hôte possède le périphérique audio : start() ouvre le
 *          mélangeur du moteur, puis le périphérique OpenAL par défaut (
 *          contexte, une source, N tampons), et lance UN thread de flux. Le
 *          thread tire du PCM stéréo S16 intercalé de abyssal_engine_audio_render
 *          dans un tampon de travail alloué au démarrage (jamais dans la
 *          boucle) et alimente les tampons OpenAL. Sans périphérique
 *          (echec d'alcOpenDevice) ou en mode silencieux le thread pompe
 *          néanmoins le mélangeur en temps réel (pacing clock_gettime,
 *          rattrapage limite buffer_count tampons) dans un tampon rejeté :
 *          les voix progressent et se terminent comme avec un périphérique,
 *          sortie silencieuse, aucun appel OpenAL. Une ligne de journal sur
 *          stdout en cas de succès, sur stderr en cas d'echec ;
 *          RETURN_SUCCESS dans les deux modes. stop() rejoint le thread et
 *          démonte OpenAL sur le thread appelant ; le mélangeur du moteur
 *          reste ouvert jusqu'à abyssal_engine_destroy.
 *
 * @note    Abyssal Engine
 */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "audio/glfw_audio.h"

/** Output format of the stream: interleaved stereo signed 16-bit, as the
 *  engine mixer produces (ABYSSAL_AUDIO_CHANNELS = 2). */
#define AUDIO_FORMAT AL_FORMAT_STEREO16
/** Sample rate when the config asks for 0. */
#define AUDIO_DEFAULT_SAMPLE_RATE 48000u
/** Frames per OpenAL buffer when the config asks for 0. */
#define AUDIO_DEFAULT_BUFFER_FRAMES 1024u
/** OpenAL buffers when the config asks for 0. */
#define AUDIO_DEFAULT_BUFFER_COUNT 4u
/** Minimum OpenAL buffer count. */
#define AUDIO_MIN_BUFFER_COUNT 2u
/** Longest single sleep while waiting for the stop flag, ns (4 ms). */
#define AUDIO_SLEEP_CHUNK_NS 4000000ull
/** Fallback sleep when a buffer duration would be 0. */
#define AUDIO_SLEEP_FALLBACK_NS 1000000ull

/** Samples (int16) per output frame. */
#define AUDIO_CHANNELS 2u

/* ------------------------------------------------------------------ */
/* Helpers                                                            */
/* ------------------------------------------------------------------ */

static uint64_t monotonic_ns(void)
{
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (uint64_t)ts.tv_sec * 1000000000ull + (uint64_t)ts.tv_nsec;
}

/** Sleep up to duration_ns, waking early when the stop flag is set. */
static void sleep_chunked(uint64_t duration_ns, const atomic_int* stop)
{
    const uint64_t deadline = monotonic_ns() + duration_ns;
    while(monotonic_ns() < deadline && 0 == atomic_load_explicit(stop, memory_order_relaxed))
    {
        uint64_t remaining = deadline - monotonic_ns();
        uint64_t chunk = remaining > AUDIO_SLEEP_CHUNK_NS ? AUDIO_SLEEP_CHUNK_NS : remaining;
        struct timespec req = { (time_t)(chunk / 1000000000ull), (long)(chunk % 1000000000ull) };
        nanosleep(&req, NULL);
    }
}

/** Render one buffer into an OpenAL buffer name and queue it on the source. */
static int fill_buffer(struct abyssal_platform_glfw_audio* a, ALuint buffer)
{
    abyssal_engine_status st = abyssal_engine_audio_render(a->stream, a->scratch, a->buffer_frames);
    if(RETURN_SUCCESS != st)
    {
        memset(a->scratch, 0, (size_t)a->buffer_frames * AUDIO_CHANNELS * sizeof(int16_t));
    }
    atomic_fetch_add_explicit(&a->frames_rendered, (uint64_t)a->buffer_frames,
                              memory_order_relaxed);
    alBufferData(buffer, AUDIO_FORMAT, a->scratch,
                 (ALsizei)((size_t)a->buffer_frames * AUDIO_CHANNELS * sizeof(int16_t)),
                 (ALsizei)a->sample_rate);
    alSourceQueueBuffers(a->source, 1, &buffer);
    return AL_NO_ERROR == alGetError() ? 0 : -1;
}

/* ------------------------------------------------------------------ */
/* OpenAL teardown (calling thread, after the stream thread joined)     */
/* ------------------------------------------------------------------ */

static void openal_teardown(struct abyssal_platform_glfw_audio* a)
{
    if(0u != a->source)
    {
        alSourceStop(a->source);
        alDeleteSources(1, &a->source);
        a->source = 0u;
    }
    if(NULL != a->buffers)
    {
        alDeleteBuffers(a->buffer_count, a->buffers);
        free(a->buffers);
        a->buffers = NULL;
    }
    if(NULL != a->context || NULL != a->device)
    {
        alcMakeContextCurrent(NULL);
        if(NULL != a->context)
        {
            alcDestroyContext(a->context);
            a->context = NULL;
        }
        if(NULL != a->device)
        {
            alcCloseDevice(a->device);
            a->device = NULL;
        }
    }
}

/* ------------------------------------------------------------------ */
/* Stream thread                                                      */
/* ------------------------------------------------------------------ */

static void* stream_run(void* arg)
{
    struct abyssal_platform_glfw_audio* a = (struct abyssal_platform_glfw_audio*)arg;
    const uint64_t period_ns = (uint64_t)a->buffer_frames * 1000000000ull / (uint64_t)a->sample_rate;

    alcMakeContextCurrent(a->context);  /* OpenAL Soft: process-wide context on this thread */

    if(a->device_open)
    {
        /* Prime: one rendered buffer per OpenAL buffer, then play. */
        for(uint32_t i = 0u; i < a->buffer_count; i++)
        {
            (void)fill_buffer(a, a->buffers[i]);
            atomic_fetch_add_explicit(&a->buffers_queued, 1ull, memory_order_relaxed);
        }
        alSourcePlay(a->source);
        (void)alGetError();
    }

    for(;;)
    {
        if(0 != atomic_load_explicit(&a->stop, memory_order_relaxed))
            break;

        if(a->device_open)
        {
            ALint processed = 0;
            alGetSourcei(a->source, AL_BUFFERS_PROCESSED, &processed);
            while(processed > 0)
            {
                ALuint buffer = 0u;
                alSourceUnqueueBuffers(a->source, 1, &buffer);
                if(AL_NO_ERROR != alGetError())
                    break;
                (void)fill_buffer(a, buffer);
                alSourceQueueBuffers(a->source, 1, &buffer);
                atomic_fetch_add_explicit(&a->buffers_processed, 1ull, memory_order_relaxed);
                atomic_fetch_add_explicit(&a->buffers_queued, 1ull, memory_order_relaxed);
                processed--;
            }
            {
                ALint state = 0;
                alGetSourcei(a->source, AL_SOURCE_STATE, &state);
                if(AL_PLAYING != state)
                {
                    atomic_fetch_add_explicit(&a->underruns, 1ull, memory_order_relaxed);
                    alSourcePlay(a->source);
                }
            }
        }
        else
        {
            /* Silent mode: keep real time, render at most buffer_count buffers
             * to catch up, discard the result so voices still end on time. */
            if(0ull == a->silent_due_ns)
                a->silent_due_ns = monotonic_ns();
            {
                uint32_t catchup = 0u;
                while(monotonic_ns() >= a->silent_due_ns && catchup < a->buffer_count)
                {
                    (void)abyssal_engine_audio_render(a->stream, a->scratch, a->buffer_frames);
                    atomic_fetch_add_explicit(&a->frames_rendered, (uint64_t)a->buffer_frames,
                                              memory_order_relaxed);
                    a->silent_due_ns += period_ns;
                    catchup++;
                }
            }
        }

        /* About a quarter of one buffer duration, chunked so a stop lands fast. */
        {
            uint64_t sleep_ns = period_ns / 4u;
            if(0ull == sleep_ns)
                sleep_ns = AUDIO_SLEEP_FALLBACK_NS;
            sleep_chunked(sleep_ns, &a->stop);
        }
    }
    return NULL;
}

/* ------------------------------------------------------------------ */
/* Public interface                                                   */
/* ------------------------------------------------------------------ */

void abyssal_platform_glfw_audio_config_init(abyssal_platform_glfw_audio_config* config)
{
    if(NULL == config)
        return;
    memset(config, 0, sizeof(*config));
    config->sample_rate = 0u;    /* 0 = 48000 */
    config->max_voices = 0u;     /* 0 = engine default (32) */
    config->buffer_frames = 0u;  /* 0 = 1024 */
    config->buffer_count = 0u;   /* 0 = 4 */
    config->silent = 0;
}

abyssal_engine_status abyssal_platform_glfw_audio_start(abyssal_engine* engine,
                                                        const abyssal_platform_glfw_audio_config* config,
                                                        abyssal_platform_glfw_audio** out)
{
    struct abyssal_platform_glfw_audio* a = NULL;
    abyssal_engine_audio_desc desc;
    abyssal_engine_status st;
    ALCdevice* device = NULL;
    ALCcontext* context = NULL;
    ALuint source = 0u;
    ALuint* buffers = NULL;
    const char* reason = NULL;

    if(NULL == out)
        return NULL_POINTER_EXCEPTION;
    *out = NULL;
    if(NULL == engine || NULL == config)
        return NULL_POINTER_EXCEPTION;

    a = (struct abyssal_platform_glfw_audio*)calloc(1, sizeof(*a));
    if(NULL == a)
        return MEMORY_ALLOCATION_EXCEPTION;
    atomic_store_explicit(&a->stop, 0, memory_order_relaxed);

    a->sample_rate = (0u == config->sample_rate) ? AUDIO_DEFAULT_SAMPLE_RATE : config->sample_rate;
    a->buffer_frames = (0u == config->buffer_frames) ? AUDIO_DEFAULT_BUFFER_FRAMES : config->buffer_frames;
    a->buffer_count = (0u == config->buffer_count) ? AUDIO_DEFAULT_BUFFER_COUNT : config->buffer_count;
    if(a->buffer_count < AUDIO_MIN_BUFFER_COUNT)
        a->buffer_count = AUDIO_MIN_BUFFER_COUNT;

    desc.sample_rate = a->sample_rate;
    desc.max_voices = config->max_voices; /* 0 = engine default (32) */
    desc.reserved[0] = 0u;
    desc.reserved[1] = 0u;
    st = abyssal_engine_audio_open(engine, &desc, &a->stream);
    if(RETURN_SUCCESS != st)
    {
        free(a);
        return st;
    }

    if(!config->silent)
    {
        device = alcOpenDevice(NULL);
        if(NULL == device)
        {
            reason = "alcOpenDevice(NULL) failed";

        }
        else
        {
            context = alcCreateContext(device, NULL);
            if(NULL == context)
            {
                reason = "alcCreateContext failed";
                alcCloseDevice(device);
                device = NULL;
    
            }
            else if(ALC_TRUE != alcMakeContextCurrent(context))
            {
                reason = "alcMakeContextCurrent failed";
                alcDestroyContext(context);
                alcCloseDevice(device);
                context = NULL;
                device = NULL;
    
            }
            else
            {
                alGenSources(1, &source);
                if(AL_NO_ERROR != alGetError() || 0u == source)
                {
                    reason = "alGenSources failed";
                    alcMakeContextCurrent(NULL);
                    alcDestroyContext(context);
                    alcCloseDevice(device);
                    context = NULL;
                    device = NULL;
                    source = 0u;
        
                }
                else
                {
                    buffers = (ALuint*)calloc(a->buffer_count, sizeof(ALuint));
                    if(NULL == buffers)
                    {
                        reason = "out of memory";
                        alDeleteSources(1, &source);
                        alcMakeContextCurrent(NULL);
                        alcDestroyContext(context);
                        alcCloseDevice(device);
                        source = 0u;
                        context = NULL;
                        device = NULL;
            
                    }
                    else
                    {
                        alGenBuffers(a->buffer_count, buffers);
                        if(AL_NO_ERROR != alGetError())
                        {
                            reason = "alGenBuffers failed";
                            alDeleteSources(1, &source);
                            free(buffers);
                            alcMakeContextCurrent(NULL);
                            alcDestroyContext(context);
                            alcCloseDevice(device);
                            source = 0u;
                            buffers = NULL;
                            context = NULL;
                            device = NULL;
                
                        }
                        else
                        {
                            a->device = device;
                            a->context = context;
                            a->source = source;
                            a->buffers = buffers;
                            a->device_open = 1;

                            {
                                const char* name = alcGetString(device, ALC_ALL_DEVICES_SPECIFIER);
                                if(NULL == name || '\0' == name[0])
                                    name = alcGetString(device, ALC_DEVICE_SPECIFIER);
                                if(NULL == name || '\0' == name[0])
                                    name = "(unknown)";
                                snprintf(a->device_name, sizeof(a->device_name), "%s", name);
                            }

                            printf("Audio: OpenAL device \"%s\" at %u Hz\n", a->device_name, a->sample_rate);
                            fflush(stdout);
                        }
                    }
                }
            }
        }
    }
    else
    {
        reason = "silent mode";
        fprintf(stderr, "Audio: no output device (%s): running silent\n", reason);
        fflush(stderr);
    }

    /* The scratch buffer is allocated at start, never in the loop. */
    a->scratch = (int16_t*)malloc((size_t)a->buffer_frames * AUDIO_CHANNELS * sizeof(int16_t));
    if(NULL == a->scratch)
    {
        openal_teardown(a);
        abyssal_engine_audio_close(engine);
        free(a);
        return MEMORY_ALLOCATION_EXCEPTION;
    }

    if(0 != pthread_create(&a->thread, NULL, stream_run, a))
    {
        openal_teardown(a);
        free(a->scratch);
        abyssal_engine_audio_close(engine);
        free(a);
        return AUDIO_INIT_EXCEPTION;
    }

    *out = a;
    return RETURN_SUCCESS;
}

void abyssal_platform_glfw_audio_stop(abyssal_platform_glfw_audio* audio)
{
    if(NULL == audio)
        return;

    atomic_store_explicit(&audio->stop, 1, memory_order_relaxed);
    if(0 != audio->thread)
        (void)pthread_join(audio->thread, NULL);

    if(audio->device_open)
    {
        alSourceStop(audio->source);
        alDeleteSources(1, &audio->source);
        alDeleteBuffers(audio->buffer_count, audio->buffers);
        alcMakeContextCurrent(NULL);
        alcDestroyContext(audio->context);
        alcCloseDevice(audio->device);
    }

    free(audio->buffers);
    free(audio->scratch);
    free(audio);
}

void abyssal_platform_glfw_audio_get_stats(const abyssal_platform_glfw_audio* audio,
                                           abyssal_platform_glfw_audio_stats* stats)
{
    if(NULL == audio || NULL == stats)
        return;

    stats->device_open = audio->device_open;
    snprintf(stats->device_name, sizeof(stats->device_name), "%s", audio->device_name);
    stats->sample_rate = audio->sample_rate;
    stats->buffers_queued = atomic_load_explicit(&audio->buffers_queued, memory_order_relaxed);
    stats->buffers_processed = atomic_load_explicit(&audio->buffers_processed, memory_order_relaxed);
    stats->underruns = atomic_load_explicit(&audio->underruns, memory_order_relaxed);
    stats->frames_rendered = atomic_load_explicit(&audio->frames_rendered, memory_order_relaxed);
}
