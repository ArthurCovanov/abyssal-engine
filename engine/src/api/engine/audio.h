#ifndef ABYSSAL_ENGINE_API_AUDIO_H
#define ABYSSAL_ENGINE_API_AUDIO_H

#include "assets.h"

#if defined(__cplusplus) && !defined(_INC_ABYSSAL_ENGINE_H_)
extern "C"
{
#endif
/* ------------------------------------------------------------------ */
/* Audio (API v16, additive: Missions 0009, 0010)                      */
/* ------------------------------------------------------------------ */

/*
 * The engine owns a software MIXER. The DEVICE is opened in one of two ways,
 * always chosen by the host (no implicit fallback between them):
 *   - Engine-owned device (Mission 0010, docs/engine-contract.md §8.22):
 *     abyssal_engine_audio_open_device opens the system (miniaudio) or the
 *     clocked null device, creates the mixer at the device's actual rate and
 *     starts it; the device thread calls the mixer render. The host only
 *     opens, suspends, resumes and closes.
 *   - Manual stream (Mission 0009, unchanged): the host opens the mixer
 *     (abyssal_engine_audio_open) with the output rate of its own device,
 *     then calls abyssal_engine_audio_render from its audio thread (device
 *     callback or stream thread) to pull interleaved stereo signed 16-bit
 *     PCM. Without a device the host keeps running silently (it may pump
 *     render and discard the result); on this path the engine touches no
 *     device, thread or clock.
 *   - The application plays AUDIO assets (abyssal_engine_load_asset) on
 *     voices: one-shot or looped, volume, stereo pan, pitch, pause, stop, a
 *     master volume. A one-shot voice ends by itself at its last frame.
 *   - Threads: render runs on ONE host thread at a time (never two
 *     concurrently), any thread; it touches only the stream (no engine
 *     state), never allocates, never locks, never waits. Every other function
 *     here is an [engine thread] function like the rest of the API. Each
 *     voice slot is a lock-free mailbox between the two sides (C11 atomics,
 *     release / acquire, docs/engine-contract.md §8.21): parameter changes
 *     are seen by the next render call, the last value wins.
 *   - Voices: at most max_voices voices are live (playing or paused). When
 *     they are all live, a new play stops the live voice of the LOWEST
 *     priority that is not above its own (ties: the oldest started) and takes
 *     its place (voice stealing); when every live voice has a higher priority
 *     the play is refused (AUDIO_PLAYING_EXCEPTION).
 *   - Asset lifetime: a voice holds a reference to its asset from play until
 *     the render side has acknowledged its end (natural end, stop, steal,
 *     close). Releasing the application's reference does not stop the voice;
 *     unload_unused_assets, the cache limit and the budget eviction never free
 *     an asset a voice may still read. The render path never reads freed PCM.
 *   - Rate and format: assets are 1 or 2 channel S16 at any rate; the mixer
 *     converts with linear interpolation (step = asset rate / output rate x
 *     pitch, 32.32 fixed point). Gains: a mono asset is panned with the
 *     constant-power law (left = sqrt((1 - pan) / 2), right = sqrt((1 + pan)
 *     / 2): 0.7071 each at the centre), a stereo asset with the balance law
 *     (pan < 0 lowers the right channel to 1 + pan, pan > 0 the left one to
 *     1 - pan), then x volume, x master volume. The mix is integer (Q16
 *     gains): the same output on every platform. The output is saturated to
 *     [-32768, 32767] (counted in abyssal_engine_audio_stats.clipped_samples).
 *   - Memory: abyssal_engine_audio_open makes ONE allocation in the AUDIO
 *     category (voice tables, refusable by the CONTROLLED budget);
 *     abyssal_engine_audio_close (or abyssal_engine_destroy) frees it. Play,
 *     the setters, stop and render allocate nothing.
 *   - The application's init callback runs inside abyssal_engine_create,
 *     before the host can open the mixer: start sounds from update.
 *   - Whole-file decode only (no streaming): a long track costs
 *     frames x channels x 2 bytes of AUDIO memory while loaded.
 */

/** Voice handle: slot index (low 32 bits) and generation (high 32 bits, never
 *  0); id 0 is never valid. */
typedef struct abyssal_engine_voice
{
	uint64_t id;
} abyssal_engine_voice;

/** Render side of the mixer (abyssal_engine_audio_open): the only object the
 *  host audio thread uses. Valid until abyssal_engine_audio_close or
 *  abyssal_engine_destroy. */
typedef struct abyssal_engine_audio_stream abyssal_engine_audio_stream;

/** Output channels of abyssal_engine_audio_render (interleaved, left first). */
#define ABYSSAL_AUDIO_CHANNELS 2u
/** Lowest output rate accepted by abyssal_engine_audio_open, Hz. */
#define ABYSSAL_AUDIO_MIN_SAMPLE_RATE 8000u
/** Highest output rate accepted by abyssal_engine_audio_open, Hz. */
#define ABYSSAL_AUDIO_MAX_SAMPLE_RATE 192000u
/** Highest abyssal_engine_audio_desc.max_voices. */
#define ABYSSAL_AUDIO_MAX_VOICES 256u
/** Highest voice or master volume (1 = unity gain). */
#define ABYSSAL_AUDIO_MAX_VOLUME 4.0f
/** Lowest pitch factor (1 = original speed). */
#define ABYSSAL_AUDIO_MIN_PITCH 0.125f
/** Highest pitch factor. */
#define ABYSSAL_AUDIO_MAX_PITCH 8.0f

/** Parameters of abyssal_engine_audio_open (all zero = defaults). Input
 *  struct, frozen at 16 bytes. */
typedef struct abyssal_engine_audio_desc
{
	uint32_t sample_rate;   /**< Output rate in Hz, the rate of the host device; 0 = 48000, else
	                             [ABYSSAL_AUDIO_MIN_SAMPLE_RATE, ABYSSAL_AUDIO_MAX_SAMPLE_RATE]. */
	uint32_t max_voices;    /**< Voices live at once (playing or paused); 0 = 32, else [1, ABYSSAL_AUDIO_MAX_VOICES]. */
	uint32_t reserved[2];   /**< 0. */
} abyssal_engine_audio_desc;

/** How a voice plays (abyssal_engine_audio_play). Fill it with
 *  abyssal_engine_play_desc_init, then change what differs. Input struct,
 *  frozen at 16 bytes. */
typedef struct abyssal_engine_play_desc
{
	float volume;       /**< [0, ABYSSAL_AUDIO_MAX_VOLUME], 1 = unity. */
	float pan;          /**< [-1, 1]: -1 left, 0 centre, 1 right. */
	float pitch;        /**< [ABYSSAL_AUDIO_MIN_PITCH, ABYSSAL_AUDIO_MAX_PITCH], 1 = original speed. */
	uint8_t loop;       /**< 1 = loop until stopped, 0 = one-shot (ends by itself). */
	uint8_t paused;     /**< 1 = start paused (abyssal_engine_audio_resume starts it). */
	uint8_t priority;   /**< Voice stealing: a voice of higher priority is never stolen by a lower one. */
	uint8_t reserved;   /**< 0. */
} abyssal_engine_play_desc;

/** State of a voice (abyssal_engine_audio_voice_state). */
typedef enum abyssal_engine_voice_state
{
	ABYSSAL_VOICE_STOPPED = 0,  /**< Ended, stopped, stolen or never valid: the handle is stale. */
	ABYSSAL_VOICE_PLAYING,      /**< Live and playing. */
	ABYSSAL_VOICE_PAUSED        /**< Live and paused. */
} abyssal_engine_voice_state;

/* ------------------------------------------------------------------ */
/* Engine-owned playback device (Mission 0010, additive, API v16)       */
/* ------------------------------------------------------------------ */

/** Audio backends (abyssal_engine_audio_device_info.backend). MANUAL is selected only by
 *  abyssal_engine_audio_open (the host pulls with abyssal_engine_audio_render). */
enum
{
	ABYSSAL_AUDIO_BACKEND_MANUAL = 0, /**< Host-pulled stream (abyssal_engine_audio_open), no device. */
	ABYSSAL_AUDIO_BACKEND_SYSTEM = 1, /**< Engine-owned physical output (miniaudio; never falls back to NULL). */
	ABYSSAL_AUDIO_BACKEND_NULL   = 2  /**< Engine-owned clocked null device (tests, headless), no endpoint. */
};
/** Sticky, advisory device notifications since open (abyssal_engine_audio_device_info.events). */
enum
{
	ABYSSAL_AUDIO_DEVICE_LOST     = 1u, /**< The device stopped or was interrupted while running. */
	ABYSSAL_AUDIO_DEVICE_REROUTED = 2u  /**< The backend moved the stream to another endpoint (default device change). */
};
/** Size of abyssal_engine_audio_device_info.name (bytes, NUL included). */
#define ABYSSAL_AUDIO_DEVICE_NAME_SIZE 256
/** Size of abyssal_engine_audio_device_info.driver (bytes, NUL included). */
#define ABYSSAL_AUDIO_DRIVER_NAME_SIZE 32

/** Current audio selection and capabilities (abyssal_engine_audio_get_device_info).
 *  sample_rate 0 means no audio stream is open. */
typedef struct abyssal_engine_audio_device_info
{
	uint32_t backend;        /**< ABYSSAL_AUDIO_BACKEND_*, chosen at open. */
	uint32_t sample_rate;    /**< Mixer rate (stereo S16), the negotiated device client rate when owned. */
	uint32_t has_device;     /**< 1 when a physical endpoint is open (SYSTEM), 0 for NULL / MANUAL. */
	uint32_t events;         /**< ABYSSAL_AUDIO_DEVICE_* bits, sticky since open. */
	uint32_t backend_mask;   /**< Backends compiled in (bit k = backend k), not hardware availability. */
	char name[ABYSSAL_AUDIO_DEVICE_NAME_SIZE]; /**< NUL-terminated device name, open-time snapshot ("" when MANUAL). */
	char driver[ABYSSAL_AUDIO_DRIVER_NAME_SIZE]; /**< NUL-terminated OS audio API in use (e.g. "WASAPI", "AAudio",
	                                                  "OpenSL|ES", "Null"; "" when MANUAL), diagnostics only. */
} abyssal_engine_audio_device_info;

/**
 * [engine thread, outside a frame] Open the mixer AND an engine-owned playback
 * device, then start it. The device format is negotiated first (stereo S16,
 * desc->sample_rate requested, 0 = device default), the mixer is created at
 * the ACTUAL rate, then the device thread starts calling the mixer render. No
 * stream is returned: the host never calls abyssal_engine_audio_render on an
 * owned device. No implicit fallback: a missing device fails and the host
 * chooses (e.g. abyssal_engine_audio_open + its own clock, silent mode).
 * Close with abyssal_engine_audio_close (drains the device before freeing; it
 * returns AUDIO_PLAYING_EXCEPTION when the backend never confirmed its stop:
 * audio is closed anyway, the device block is kept, see §8.22 "Quarantine").
 * @param engine  Engine instance.
 * @param desc    Same frozen descriptor as abyssal_engine_audio_open (NULL = defaults).
 * @param backend ABYSSAL_AUDIO_BACKEND_SYSTEM or ABYSSAL_AUDIO_BACKEND_NULL.
 * @return RETURN_SUCCESS; INVALID_PARAMETER_EXCEPTION (backend, desc); ENGINE_STATE_EXCEPTION
 *         (audio already open); MEMORY_* (AUDIO budget or allocator refusal, nothing left open);
 *         AUDIO_INIT_EXCEPTION (no usable device, or start failed; nothing left open).
 */
abyssal_engine_status abyssal_engine_audio_open_device(abyssal_engine* engine, const abyssal_engine_audio_desc* desc,
                                                       uint32_t backend);
/**
 * [engine thread] Stop the owned device and wait until no render callback is
 * in flight (voices keep their positions). Idempotent. Whatever the result,
 * the mixer is never rendered again until resume.
 * @param engine Engine instance.
 * @return RETURN_SUCCESS; ENGINE_STATE_EXCEPTION when no owned device is open;
 *         AUDIO_PLAYING_EXCEPTION when the backend did not confirm its stop
 *         (device quarantined: resume refused, close it and reopen).
 */
abyssal_engine_status abyssal_engine_audio_device_suspend(abyssal_engine* engine);
/**
 * [engine thread] Restart a suspended owned device. Idempotent when running.
 * @param engine Engine instance.
 * @return RETURN_SUCCESS; ENGINE_STATE_EXCEPTION when no owned device is open; AUDIO_INIT_EXCEPTION.
 */
abyssal_engine_status abyssal_engine_audio_device_resume(abyssal_engine* engine);
/**
 * [engine thread, any state] Fill the current audio selection. size is the
 * caller's sizeof(*info), negotiated as in abyssal_engine_get_memory_stats
 * (§8.20); a refused size writes nothing.
 * @param engine Engine instance.
 * @param info   Output.
 * @param size   sizeof(*info).
 * @return RETURN_SUCCESS; NULL_POINTER_EXCEPTION; ENGINE_STATE_EXCEPTION; INVALID_PARAMETER_EXCEPTION (size).
 */
abyssal_engine_status abyssal_engine_audio_get_device_info(abyssal_engine* engine, abyssal_engine_audio_device_info* info,
                                                           uint32_t size);

/** Counters of the mixer (abyssal_engine_audio_get_stats). */
typedef struct abyssal_engine_audio_stats
{
	uint32_t sample_rate;       /**< Output rate; 0 = audio not open (then every field is 0). */
	uint32_t max_voices;        /**< Voices live at once at most. */
	uint32_t active_voices;     /**< Live voices now (playing or paused). */
	uint32_t pending_voices;    /**< Voices stopped or ended whose acknowledgement by the render side is pending
	                                 (they still hold their asset reference). */
	uint64_t voices_started;    /**< Successful plays since open. */
	uint64_t voices_ended;      /**< One-shot voices that reached their end. */
	uint64_t voices_stopped;    /**< Voices stopped by stop, stop_all or a steal (steals included). */
	uint64_t voices_stolen;     /**< Part of voices_stopped stopped by voice stealing. */
	uint64_t plays_refused;     /**< Plays refused for lack of a voice (AUDIO_PLAYING_EXCEPTION). */
	uint64_t render_calls;      /**< abyssal_engine_audio_render calls since open. */
	uint64_t frames_rendered;   /**< Output frames rendered since open. */
	uint64_t clipped_samples;   /**< Output samples saturated to [-32768, 32767] since open. */
} abyssal_engine_audio_stats;

/** Fill desc with the defaults: volume 1, pan 0, pitch 1, one-shot, not
 *  paused, priority 0. NULL = no-op. Any thread (touches only desc). */
void abyssal_engine_play_desc_init(abyssal_engine_play_desc* desc);

/**
 * [engine thread, outside an acquired frame: IDLE, or inside the update phase
 * of a frame] Open the mixer of engine: one allocation in the AUDIO category.
 * desc NULL = defaults. *stream (stream may be NULL) receives the render side
 * to hand to the host audio thread. Errors: NULL_POINTER_EXCEPTION (engine),
 * ENGINE_STATE_EXCEPTION (already open, inside an acquired frame, destroyed
 * engine), ENGINE_THREAD_EXCEPTION, INVALID_PARAMETER_EXCEPTION (sample_rate,
 * max_voices, reserved not 0), MEMORY_BUDGET_EXCEEDED_EXCEPTION (after the
 * reclaimers), MEMORY_ALLOCATION_EXCEPTION. On error *stream is NULL and
 * nothing is kept.
 */
abyssal_engine_status abyssal_engine_audio_open(abyssal_engine* engine, const abyssal_engine_audio_desc* desc,
                                                abyssal_engine_audio_stream** stream);

/**
 * [engine thread, any state] Close the mixer: every voice is stopped, its
 * asset reference released, the allocation freed. PRECONDITION: the host no
 * longer calls abyssal_engine_audio_render on its stream (device stopped,
 * stream thread joined); an engine-owned device is drained by the engine (no
 * precondition). abyssal_engine_destroy closes an open mixer itself (same
 * rules). Errors: NULL_POINTER_EXCEPTION, ENGINE_STATE_EXCEPTION (not open and
 * nothing pinned, destroyed engine), ENGINE_THREAD_EXCEPTION,
 * AUDIO_PLAYING_EXCEPTION (owned device quarantined, or the spatial generation
 * did not drain: audio IS closed, the kept blocks stay counted in AUDIO,
 * engine-contract §8.22 / §8.23). While a spatial generation is pinned a close
 * is accepted even with the mixer closed: it retries the drain (RETURN_SUCCESS
 * once it drains and everything is released).
 */
abyssal_engine_status abyssal_engine_audio_close(abyssal_engine* engine);

/**
 * [host audio thread: one thread at a time, between open and close] Mix
 * frame_count frames into out (frame_count x ABYSSAL_AUDIO_CHANNELS samples,
 * interleaved, left first, at the open sample rate): changes made by the
 * engine thread before the call are applied at its start. Never allocates,
 * never locks, never waits, touches no engine state: safe in a real-time
 * device callback. Silence (zeros) when no voice plays. Errors:
 * NULL_POINTER_EXCEPTION (stream, or out with frame_count > 0),
 * INVALID_PARAMETER_EXCEPTION (not a stream of abyssal_engine_audio_open).
 */
abyssal_engine_status abyssal_engine_audio_render(abyssal_engine_audio_stream* stream, int16_t* out, uint32_t frame_count);

/**
 * [engine thread, any state] Play an AUDIO asset on a new voice (see "Audio"
 * above for stealing and asset lifetime). desc NULL = defaults
 * (abyssal_engine_play_desc_init). *voice (voice may be NULL: fire and forget)
 * receives the handle. Never allocates. Errors: NULL_POINTER_EXCEPTION
 * (engine), ENGINE_STATE_EXCEPTION (audio not open, destroyed engine),
 * ENGINE_THREAD_EXCEPTION, INVALID_PARAMETER_EXCEPTION (a desc value out of
 * range or NaN, reserved not 0), RESOURCE_INVALID_HANDLE_EXCEPTION (asset
 * not referenced by the caller), RESOURCE_TYPE_EXCEPTION (not an AUDIO
 * asset), RESOURCE_REFCOUNT_EXCEPTION (reference count overflow),
 * AUDIO_PLAYING_EXCEPTION (no voice available: every live voice has a higher
 * priority, or the render side has not acknowledged the voices stopped since
 * its last call). On error *voice is { 0 } and nothing changed.
 */
abyssal_engine_status abyssal_engine_audio_play(abyssal_engine* engine, abyssal_engine_asset asset,
                                                const abyssal_engine_play_desc* desc, abyssal_engine_voice* voice);

/** [engine thread, any state] Stop a voice now (the next render call does not
 *  mix it). A well-formed handle of a voice that already ended is not an error
 *  (RETURN_SUCCESS, nothing done). Errors: NULL_POINTER_EXCEPTION,
 *  ENGINE_STATE_EXCEPTION (audio not open, destroyed engine),
 *  ENGINE_THREAD_EXCEPTION, RESOURCE_INVALID_HANDLE_EXCEPTION (id 0,
 *  generation 0, slot out of range). */
abyssal_engine_status abyssal_engine_audio_stop(abyssal_engine* engine, abyssal_engine_voice voice);

/** [engine thread, any state] Stop every live voice. Errors as
 *  abyssal_engine_audio_stop (no handle error). */
abyssal_engine_status abyssal_engine_audio_stop_all(abyssal_engine* engine);

/** [engine thread, any state] Pause a live voice (its position is kept);
 *  pausing a paused voice does nothing. Errors as abyssal_engine_audio_stop,
 *  and RESOURCE_INVALID_HANDLE_EXCEPTION for a voice that is not live. */
abyssal_engine_status abyssal_engine_audio_pause(abyssal_engine* engine, abyssal_engine_voice voice);

/** [engine thread, any state] Resume a paused voice where it was. Errors as
 *  abyssal_engine_audio_pause. */
abyssal_engine_status abyssal_engine_audio_resume(abyssal_engine* engine, abyssal_engine_voice voice);

/** [engine thread, any state] Volume of a live voice, [0,
 *  ABYSSAL_AUDIO_MAX_VOLUME]. Errors as abyssal_engine_audio_pause, and
 *  INVALID_PARAMETER_EXCEPTION (out of range or NaN). */
abyssal_engine_status abyssal_engine_audio_set_volume(abyssal_engine* engine, abyssal_engine_voice voice, float volume);

/** [engine thread, any state] Pan of a live voice, [-1, 1]. Errors as
 *  abyssal_engine_audio_set_volume. */
abyssal_engine_status abyssal_engine_audio_set_pan(abyssal_engine* engine, abyssal_engine_voice voice, float pan);

/** [engine thread, any state] Pitch of a live voice, [ABYSSAL_AUDIO_MIN_PITCH,
 *  ABYSSAL_AUDIO_MAX_PITCH]. Errors as abyssal_engine_audio_set_volume. */
abyssal_engine_status abyssal_engine_audio_set_pitch(abyssal_engine* engine, abyssal_engine_voice voice, float pitch);

/** [engine thread, any state] Master volume applied to the whole mix, [0,
 *  ABYSSAL_AUDIO_MAX_VOLUME] (1 at open). Errors: NULL_POINTER_EXCEPTION,
 *  ENGINE_STATE_EXCEPTION (audio not open, destroyed engine),
 *  ENGINE_THREAD_EXCEPTION, INVALID_PARAMETER_EXCEPTION (out of range or NaN). */
abyssal_engine_status abyssal_engine_audio_set_master_volume(abyssal_engine* engine, float volume);

/** [engine thread, any state] State of a voice: PLAYING, PAUSED, or STOPPED
 *  for a voice that ended, was stopped or stolen (a stale handle is not an
 *  error). Errors: NULL_POINTER_EXCEPTION (engine, state),
 *  ENGINE_STATE_EXCEPTION (audio not open, destroyed engine),
 *  ENGINE_THREAD_EXCEPTION, RESOURCE_INVALID_HANDLE_EXCEPTION (id 0,
 *  generation 0, slot out of range). On error *state is STOPPED. */
abyssal_engine_status abyssal_engine_audio_voice_state(abyssal_engine* engine, abyssal_engine_voice voice,
                                                       abyssal_engine_voice_state* state);

/** [engine thread, any state] Counters of the mixer (all zero when audio is
 *  not open). Never allocates. stats_size is the caller's sizeof(*stats),
 *  negotiated as in abyssal_engine_get_memory_stats (§8.20). Errors, checked
 *  in this order before any write: NULL_POINTER_EXCEPTION (engine),
 *  ENGINE_STATE_EXCEPTION (destroyed engine), ENGINE_THREAD_EXCEPTION,
 *  NULL_POINTER_EXCEPTION (stats), INVALID_PARAMETER_EXCEPTION (stats_size). */
abyssal_engine_status abyssal_engine_audio_get_stats(abyssal_engine* engine, abyssal_engine_audio_stats* stats,
                                                     uint32_t stats_size);

/* ------------------------------------------------------------------ */
/* Audio quality (Mission 0011, additive, API v16)                      */
/* ------------------------------------------------------------------ */

/**
 * Audio quality levels (abyssal_engine_audio_get_quality / set_quality), values
 * frozen. A level is a NAME for a bundle of abyssal_engine_audio_settings
 * (abyssal_engine_audio_get_preset); the engine applies only settings. OFF is
 * the default of every engine and the bit-exact golden path.
 */
enum
{
	ABYSSAL_AUDIO_QUALITY_OFF = 0,     /**< Integer non-spatial mixer: explicit pan / volume only, no pose processing. */
	ABYSSAL_AUDIO_QUALITY_LOW = 1,     /**< + distance attenuation and azimuth pan from poses, in our mixer (no Steam Audio). */
	ABYSSAL_AUDIO_QUALITY_MEDIUM = 2,  /**< + HRTF (binaural), + occlusion, air absorption (Steam Audio). */
	ABYSSAL_AUDIO_QUALITY_HIGH = 3,    /**< + transmission, reverb, baked reflections. */
	ABYSSAL_AUDIO_QUALITY_ULTRA = 4,   /**< + real-time reflections, pathing. */
	ABYSSAL_AUDIO_QUALITY_CUSTOM = 255 /**< get_quality only: the effective settings match no preset. */
};

/** Feature bits of abyssal_engine_audio_settings.features. Every bit other than SPATIAL needs SPATIAL. */
#define ABYSSAL_AUDIO_FEATURE_SPATIAL (1u << 0)        /**< Poses: distance attenuation and pan (LOW, our mixer). */
#define ABYSSAL_AUDIO_FEATURE_HRTF (1u << 1)           /**< Binaural rendering of spatial voices (Steam Audio). */
#define ABYSSAL_AUDIO_FEATURE_OCCLUSION (1u << 2)      /**< Direct occlusion (stage 3: not compiled in this build). */
#define ABYSSAL_AUDIO_FEATURE_AIR_ABSORPTION (1u << 3) /**< Air absorption (stage 3: not compiled in this build). */
#define ABYSSAL_AUDIO_FEATURE_TRANSMISSION (1u << 4)   /**< Transmission, needs OCCLUSION (stage 4: not compiled). */
#define ABYSSAL_AUDIO_FEATURE_REVERB (1u << 5)         /**< Reverb (stage 4: not compiled in this build). */
#define ABYSSAL_AUDIO_FEATURE_PATHING (1u << 6)        /**< Pathing (stage 5: not compiled in this build). */

/** Reflection modes (abyssal_engine_audio_settings.reflection_mode). Any mode but NONE needs a reverb mode. */
enum
{
	ABYSSAL_AUDIO_REFLECTIONS_NONE = 0,
	ABYSSAL_AUDIO_REFLECTIONS_BAKED = 1,              /**< Needs host bake bytes. */
	ABYSSAL_AUDIO_REFLECTIONS_REALTIME = 2,           /**< Needs CONVOLUTION reverb (PARAMETRIC refused). */
	ABYSSAL_AUDIO_REFLECTIONS_BAKED_THEN_REALTIME = 3 /**< Baked inside the baked region, real-time elsewhere. */
};

/** Reverb modes (abyssal_engine_audio_settings.reverb_mode). */
enum
{
	ABYSSAL_AUDIO_REVERB_NONE = 0,
	ABYSSAL_AUDIO_REVERB_PARAMETRIC = 1,
	ABYSSAL_AUDIO_REVERB_CONVOLUTION = 2
};

/** Why effective < requested (abyssal_engine_audio_capabilities.reasons): never a silent fallback. */
#define ABYSSAL_AUDIO_REASON_NOT_COMPILED (1u << 0)            /**< Feature or Steam Audio backend not in this build. */
#define ABYSSAL_AUDIO_REASON_LIBRARY_MISSING (1u << 1)         /**< Backend built, Steam Audio library not loadable. */
#define ABYSSAL_AUDIO_REASON_NO_SCENE (1u << 2)                /**< No acoustic scene (later stages). */
#define ABYSSAL_AUDIO_REASON_NO_BAKE (1u << 3)                 /**< No bake bytes (later stages). */
#define ABYSSAL_AUDIO_REASON_NO_PROBES (1u << 4)               /**< No probe batch (later stages). */
#define ABYSSAL_AUDIO_REASON_BUDGET (1u << 5)                  /**< max_simulated_sources resolved to 0, or the AUDIO
                                                                    budget refused the spatial arena at open. */
#define ABYSSAL_AUDIO_REASON_SPATIAL_CONTEXT_BUSY (1u << 6)    /**< Another engine of the process holds the single spatial
                                                                    context (or a pinned one). */
#define ABYSSAL_AUDIO_REASON_SPATIAL_MEMORY_OVERFLOW (1u << 7) /**< THIS engine's Steam Audio arena overflowed (spilled to
                                                                    the system heap): Steam Audio effects are off until
                                                                    abyssal_engine_audio_close; never set on another engine. */
#define ABYSSAL_AUDIO_REASON_SPATIAL_INIT_FAILED (1u << 8)     /**< The Steam Audio library is loaded but creating the
                                                                    context, the HRTF or a binaural effect failed at
                                                                    audio open: no context, spatial voices stay LOW. */

/**
 * The one validated settings struct (size-negotiated INPUT). Presets are named
 * bundles of it; CUSTOM is the same struct edited field by field. Fields left
 * at 0 take their engine_tuning default (max_simulated_sources,
 * simulation_rate_hz; reflection_rays / reflection_bounces only with a
 * real-time reflection mode). size: the caller's sizeof (a whole number of
 * 4-byte fields, at least 8); the engine reads min(size, sizeof) bytes, takes
 * missing tail fields from the currently requested settings, and requires the
 * bytes beyond its own sizeof to be 0.
 */
typedef struct abyssal_engine_audio_settings
{
	uint32_t size;                  /**< Caller's sizeof(*settings). */
	uint32_t features;              /**< ABYSSAL_AUDIO_FEATURE_* bits. */
	uint32_t max_simulated_sources; /**< Spatial voices rendered by Steam Audio at once (0 = tuning; clamped to
	                                     max_voices; above the value at audio open: reopen needed). */
	uint32_t simulation_rate_hz;    /**< Host simulation pump target, Hz (0 = tuning; later stages). */
	uint32_t reflection_rays;       /**< Real-time reflection rays (REALTIME modes only, else 0). */
	uint32_t reflection_bounces;    /**< Real-time reflection bounces (REALTIME modes only, else 0). */
	uint32_t reflection_mode;       /**< ABYSSAL_AUDIO_REFLECTIONS_*. */
	uint32_t reverb_mode;           /**< ABYSSAL_AUDIO_REVERB_*. */
	uint32_t reserved[4];           /**< 0. */
} abyssal_engine_audio_settings;

/** What this engine can render now (abyssal_engine_audio_get_capabilities, size-negotiated OUTPUT). */
typedef struct abyssal_engine_audio_capabilities
{
	uint32_t size;                        /**< sizeof the engine's struct. */
	uint32_t features_available;          /**< Feature bits compiled in AND usable now by this engine. */
	uint32_t max_simulated_sources_limit; /**< Upper bound of max_simulated_sources (max_voices). */
	uint32_t steam_audio_version;         /**< (major << 16) | (minor << 8) | patch of the loaded library, 0 if none. */
	uint32_t reasons;                     /**< ABYSSAL_AUDIO_REASON_* of the features missing from features_available
	                                           plus those of the last effective computation. */
	uint32_t reserved[3];                 /**< 0. */
} abyssal_engine_audio_capabilities;

/**
 * [engine thread, any state] Fill out with the preset bundle of level (OFF to
 * ULTRA; CUSTOM and unknown levels: INVALID_PARAMETER_EXCEPTION). out->size is
 * the caller's sizeof(*out), negotiated like the §8.20 getters (a refused size
 * writes nothing); the filled size field is the engine's sizeof. Fields that
 * default to engine_tuning are written resolved.
 */
abyssal_engine_status abyssal_engine_audio_get_preset(abyssal_engine* engine, uint32_t level,
                                                      abyssal_engine_audio_settings* out);

/**
 * [engine thread, any state] Validate requested and apply it (one call, one
 * whole struct, no per-toggle setter). Validation order: ABI fields (size,
 * reserved, unknown feature bits, unknown modes), dependency rows (feature
 * without SPATIAL, TRANSMISSION without OCCLUSION, reflections without reverb,
 * REALTIME reflections with PARAMETRIC reverb, rays / bounces without a
 * real-time mode), then clamps. An invalid request returns
 * INVALID_PARAMETER_EXCEPTION and changes nothing. A valid one is stored as the
 * REQUESTED settings and the EFFECTIVE settings are recomputed (requested AND
 * available AND clamped); unavailability (build, library, busy context, budget,
 * this engine's arena overflow) never makes a request invalid, it lowers the
 * effective settings and sets reason bits (abyssal_engine_audio_get_capabilities).
 * Before audio open the request sizes the open; while open, a request that
 * would need a Steam Audio context the open did not create (or more simulated
 * sources than it created) returns ENGINE_STATE_EXCEPTION (close and reopen).
 * Feature and mode changes within the opened capacity apply at the next render.
 * Errors: NULL_POINTER_EXCEPTION, ENGINE_STATE_EXCEPTION, ENGINE_THREAD_EXCEPTION,
 * INVALID_PARAMETER_EXCEPTION.
 */
abyssal_engine_status abyssal_engine_audio_set_settings(abyssal_engine* engine,
                                                        const abyssal_engine_audio_settings* requested);

/** [engine thread, any state] = abyssal_engine_audio_get_preset + abyssal_engine_audio_set_settings (CUSTOM refused). */
abyssal_engine_status abyssal_engine_audio_set_quality(abyssal_engine* engine, uint32_t level);

/**
 * [engine thread, any state] The requested and the effective settings (either
 * pointer may be NULL). Each non-NULL output's size field is the caller's
 * sizeof, negotiated like the §8.20 getters; both sizes are checked before any
 * write.
 */
abyssal_engine_status abyssal_engine_audio_get_settings(abyssal_engine* engine,
                                                        abyssal_engine_audio_settings* requested,
                                                        abyssal_engine_audio_settings* effective);

/**
 * [engine thread, any state] Quality level DERIVED from the effective settings
 * (fields resolved to their tuning defaults, compared field by field with each
 * resolved preset; no match = CUSTOM). Never stored, so it cannot disagree.
 */
abyssal_engine_status abyssal_engine_audio_get_quality(abyssal_engine* engine, uint32_t* level);

/**
 * [engine thread, any state] What this engine can render now and why not the
 * rest. size is the caller's sizeof(*caps) (§8.20 rules). May load the optional
 * Steam Audio library once to answer (owner thread, never on the render path).
 */
abyssal_engine_status abyssal_engine_audio_get_capabilities(abyssal_engine* engine,
                                                            abyssal_engine_audio_capabilities* caps, uint32_t size);

/* ------------------------------------------------------------------ */
/* LOW spatial poses (Mission 0011 stage 1, additive, API v16)          */
/* ------------------------------------------------------------------ */

/**
 * Listener or emitter pose in metres, right-handed, Y up. Forward and up must
 * be finite unit vectors and nearly orthonormal (owner validates). Emitter
 * orientation is reserved for later cones; LOW uses position only for pan and
 * distance. Units match the future acoustic scene.
 */
typedef struct abyssal_engine_audio_pose
{
	float position[3]; /**< World position (x, y, z). */
	float forward[3];  /**< Look direction, unit. */
	float up[3];       /**< Up direction, unit, nearly orthogonal to forward. */
} abyssal_engine_audio_pose;

/** Fill pose with the default listener: origin, forward (0,0,-1), up (0,1,0). NULL = no-op. Any thread. */
void abyssal_engine_audio_pose_init(abyssal_engine_audio_pose* pose);

/**
 * [engine thread, any state] Set the listener pose used by spatial voices.
 * Gains of every live spatial voice are recomputed (owner thread; next render
 * adopts them). Errors: NULL_POINTER_EXCEPTION, ENGINE_STATE_EXCEPTION (audio
 * not open), ENGINE_THREAD_EXCEPTION, INVALID_PARAMETER_EXCEPTION (non-finite
 * or non-orthonormal axes).
 */
abyssal_engine_status abyssal_engine_audio_set_listener(abyssal_engine* engine, const abyssal_engine_audio_pose* pose);

/**
 * [engine thread, any state] Set the emitter pose of a live voice and mark it
 * spatial (distance attenuation + azimuth pan replace the explicit pan until
 * abyssal_engine_audio_set_pan clears spatial mode). Errors as set_volume, and
 * INVALID_PARAMETER_EXCEPTION for a bad pose.
 */
abyssal_engine_status abyssal_engine_audio_set_voice_pose(abyssal_engine* engine, abyssal_engine_voice voice,
                                                         const abyssal_engine_audio_pose* pose);

/**
 * [engine thread, any state] Play an AUDIO asset as a spatial voice at pose.
 * While the effective settings have SPATIAL (LOW and up) the owner converts the
 * pose to Q16 gains (distance attenuation, azimuth pan; desc->pan ignored); with
 * HRTF effective and a free binaural effect (max_simulated_sources) the voice is
 * rendered binaurally by Steam Audio, the others keep the LOW rendering. While
 * SPATIAL is not effective (OFF, the default) the voice plays exactly like
 * abyssal_engine_audio_play with desc->pan (no pose processing); its pose is kept
 * and used as soon as SPATIAL becomes effective. desc NULL = defaults. *voice may be NULL.
 * Never allocates. Errors as abyssal_engine_audio_play, plus
 * INVALID_PARAMETER_EXCEPTION for a bad pose. On error *voice is { 0 }.
 */
abyssal_engine_status abyssal_engine_play_spatial(abyssal_engine* engine, abyssal_engine_asset asset,
                                                 const abyssal_engine_play_desc* desc,
                                                 const abyssal_engine_audio_pose* pose, abyssal_engine_voice* voice);

#if defined(__cplusplus) && !defined(_INC_ABYSSAL_ENGINE_H_)
}
#endif

#endif /* ABYSSAL_ENGINE_API_AUDIO_H */
