/**
 * @file    engine_audio.c
 * @brief   Owner side of the audio mixer (see engine_audio.h).
 *
 * @details Slot states seen by the owner:
 *            FREE     no voice; the renderer acknowledged the last one (or
 *                     never had one): the plain mailbox fields may be written.
 *            LIVE     published voice (playing or paused) holding one asset
 *                     reference; ends by stop / steal (-> PENDING) or by its
 *                     natural end, acknowledged by the renderer (-> FREE).
 *            PENDING  stopped by the owner, acknowledgement not seen yet; the
 *                     asset reference is still held.
 *          A slot goes back to FREE only when audio_mixer_done() (acquire)
 *          returns its generation: from then on the renderer never reads its
 *          PCM again, so the asset reference is released (the asset may be
 *          freed) and the slot reused. There are 2 x max_voices slots: up to
 *          max_voices LIVE, the rest absorbs PENDING voices so a steal never
 *          waits for the renderer.
 *
 * @par Français
 *          Côté propriétaire : états LIBRE / VIVANTE / EN ATTENTE ; une case
 *          redevient libre (référence d'asset rendue) seulement après
 *          l'acquittement du rendu.
 *
 * @note    Abyssal Engine
 */

#include <math.h>
#include <stdint.h>
#include <string.h>

#include "audio/audio_mixer.h"
#include "audio/audio_quality.h"
#include "audio/audio_spatial.h"
#include "audio/audio_spatial_render.h"
#include "audio/device/audio_device.h"
#include "audio/steam/audio_steam.h"
#include "core/engine_abi.h"
#include "core/engine_assets.h"
#include "core/engine_audio.h"
#include "core/engine_core.h"
#include "memory/allocator.h"

/** Owner state of a slot. */
typedef enum audio_slot_state
{
	AUDIO_SLOT_FREE = 0,
	AUDIO_SLOT_LIVE,
	AUDIO_SLOT_PENDING
} audio_slot_state;

/** Owner view of a slot (never read by the renderer). */
typedef struct audio_owner_slot
{
	uint32_t gen;               /**< Generation of the current / last voice (0 = never used). */
	uint8_t state;              /**< audio_slot_state. */
	uint8_t priority;
	uint8_t paused;
	uint8_t spatial;            /**< 1 = pose-driven voice (play_spatial / set_voice_pose). */
	abyssal_engine_asset asset; /**< Pinned while LIVE or PENDING. */
	uint64_t start_serial;      /**< Order of the plays (stealing: oldest first). */
	uint32_t channels;          /**< Of the asset (gain law). */
	uint32_t asset_rate;        /**< Of the asset (step). */
	float volume;
	float pan;
	float pitch;
	abyssal_engine_audio_pose pose; /**< Emitter pose when spatial. */
	uint32_t effect;            /**< Binaural effect held (index + 1), 0 = none. */
	uint32_t reserved;
} audio_owner_slot;

struct engine_audio
{
	audio_device* device;              /**< Engine-owned device (open_device), NULL for the manual stream. */
	uint32_t backend;                  /**< ABYSSAL_AUDIO_BACKEND_* chosen at open. */
	uint32_t rate;                     /**< Mixer rate (the device client rate when owned). */
	uint32_t running;                  /**< 1 while the owned device calls the render. */
	void* block;                       /**< The AUDIO allocation (this struct at its start). */
	size_t block_size;
	abyssal_engine_audio_stream* stream;
	audio_owner_slot* slots;
	uint32_t slot_count;
	uint32_t max_voices;
	uint32_t live_count;
	uint32_t pending_count;
	uint64_t serial;
	float master_volume;
	float spatial_min_distance;        /**< From engine_tuning at open. */
	float spatial_max_distance;
	abyssal_engine_audio_pose listener;
	uint64_t voices_started;
	uint64_t voices_ended;
	uint64_t voices_stopped;
	uint64_t voices_stolen;
	uint64_t plays_refused;
	/* Binaural pool (Mission 0011 stage 2): carved in the same AUDIO block, NULL / 0 without a spatial context */
	audio_spatial_stream* spatial;     /**< Render side (stream->spatial once the context is open). */
	audio_spatial_effect* effects;     /**< Render-owned effect states. */
	uint32_t* effect_owner;            /**< Owner: slot index + 1 holding each effect, 0 = free. */
	uint64_t* effect_free_after;       /**< Owner: render_calls value after which a released effect may be reused. */
	uint32_t effect_capacity;          /**< Effects carved (the open's request). */
	uint32_t holds_generation;         /**< 1 = the spatial generation (open or pinned at open) reads this block. */
};

/** Alignment of the block and of every part of it (cache line: mailboxes apart from the owner state). */
#define AUDIO_BLOCK_ALIGNMENT 64u

static size_t align64(size_t size)
{
	return (size + (AUDIO_BLOCK_ALIGNMENT - 1u)) & ~(size_t)(AUDIO_BLOCK_ALIGNMENT - 1u);
}

static int volume_ok(float volume)
{
	return volume >= 0.0f && volume <= ABYSSAL_AUDIO_MAX_VOLUME; // false for NaN / faux pour NaN
}

static int pan_ok(float pan)
{
	return pan >= -1.0f && pan <= 1.0f;
}

static int pitch_ok(float pitch)
{
	return pitch >= ABYSSAL_AUDIO_MIN_PITCH && pitch <= ABYSSAL_AUDIO_MAX_PITCH;
}

int engine_audio_is_open(const abyssal_engine* engine)
{
	return NULL != engine->audio;
}

/* ------------------------------------------------------------------ */
/* Open / close                                                         */
/* ------------------------------------------------------------------ */

abyssal_engine_status engine_audio_open(abyssal_engine* engine, const abyssal_engine_audio_desc* desc,
                                        abyssal_engine_audio_stream** stream)
{
	abyssal_engine_audio_desc resolved;
	memset(&resolved, 0, sizeof(resolved));
	if(NULL != desc)
		resolved = *desc;
	if(NULL != engine->audio)
		return ENGINE_STATE_EXCEPTION;
	if(0u != resolved.reserved[0] || 0u != resolved.reserved[1])
		return INVALID_PARAMETER_EXCEPTION;
	if(0u == resolved.sample_rate)
		resolved.sample_rate = engine->tuning.audio_sample_rate;
	if(0u == resolved.max_voices)
		resolved.max_voices = engine->tuning.audio_max_voices;
	if(resolved.sample_rate < ABYSSAL_AUDIO_MIN_SAMPLE_RATE || resolved.sample_rate > ABYSSAL_AUDIO_MAX_SAMPLE_RATE
	   || resolved.max_voices > ABYSSAL_AUDIO_MAX_VOICES)
		return INVALID_PARAMETER_EXCEPTION;

	const uint32_t slot_count = 2u * resolved.max_voices;
	const size_t owner_bytes = align64(sizeof(engine_audio));
	const size_t slots_bytes = align64(sizeof(audio_owner_slot) * (size_t)slot_count);
	// Open-time capacity of the binaural pool (spec §5): sized from the request recorded before open
	const uint32_t effects = engine_audio_open_effects(engine, resolved.max_voices);
	const size_t spatial_bytes = (0u == effects) ? 0u
	                                             : align64(sizeof(audio_spatial_stream)) + align64(sizeof(audio_spatial_effect) * effects)
	                                                   + align64(sizeof(uint32_t) * effects) + align64(sizeof(uint64_t) * effects);
	const size_t mixer_bytes = align64(audio_mixer_size(slot_count));
	const size_t size = owner_bytes + slots_bytes + mixer_bytes + spatial_bytes;
	unsigned char* block = (unsigned char*)engine_memory_alloc(&(engine->memory), MEMORY_CATEGORY_AUDIO, size,
	                                                           AUDIO_BLOCK_ALIGNMENT);
	if(NULL == block)
		return MEMORY_ALLOCATION_EXCEPTION;
	memset(block, 0, owner_bytes + slots_bytes);
	engine_audio* audio = (engine_audio*)(void*)block;
	audio->rate = resolved.sample_rate;
	audio->block = block;
	audio->block_size = size;
	audio->slots = (audio_owner_slot*)(void*)(block + owner_bytes);
	audio->stream = audio_mixer_init(block + owner_bytes + slots_bytes, resolved.sample_rate, slot_count);
	audio->slot_count = slot_count;
	audio->max_voices = resolved.max_voices;
	audio->master_volume = 1.0f;
	audio->spatial_min_distance = engine->tuning.audio_spatial_min_distance;
	audio->spatial_max_distance = engine->tuning.audio_spatial_max_distance;
	if(!(audio->spatial_min_distance > 0.0f) || !(audio->spatial_max_distance > audio->spatial_min_distance))
	{
		audio->spatial_min_distance = 1.0f;
		audio->spatial_max_distance = 50.0f;
	}
	audio_spatial_pose_init(&audio->listener);
	engine->audio = audio;
	engine->steam.open_reason = 0u;
	if(0u != effects)
	{
		unsigned char* sp = block + owner_bytes + slots_bytes + mixer_bytes;
		audio->spatial = (audio_spatial_stream*)(void*)sp;
		sp += align64(sizeof(audio_spatial_stream));
		audio->effects = (audio_spatial_effect*)(void*)sp;
		sp += align64(sizeof(audio_spatial_effect) * effects);
		audio->effect_owner = (uint32_t*)(void*)sp;
		sp += align64(sizeof(uint32_t) * effects);
		audio->effect_free_after = (uint64_t*)(void*)sp;
		memset(audio->effect_owner, 0, sizeof(uint32_t) * effects);
		memset(audio->effect_free_after, 0, sizeof(uint64_t) * effects);
		const uint32_t reason = audio_steam_open(&(engine->steam), &(engine->memory), &(engine->tuning), resolved.sample_rate,
		                                         effects, audio->spatial, audio->effects);
		// Open, or pinned at open (partial, undrained): the generation keeps reading this block until it is retired
		audio->holds_generation = (NULL != engine->steam.arena && engine->steam.stream == audio->spatial) ? 1u : 0u;
		if(0u == reason)
		{
			audio->effect_capacity = effects;
			audio->stream->spatial = audio->spatial; // before the stream is handed out: plain store is enough
			engine_log(engine, ABYSSAL_LOG_DEBUG, "audio: Steam Audio context open (%u binaural effects)", effects);
		}
		else
		{
			engine->steam.open_reason = reason;
			audio->spatial = NULL;
			engine_log(engine, ABYSSAL_LOG_INFO, "audio: Steam Audio context not opened (reason 0x%x), spatial voices stay LOW",
			           reason);
		}
		engine_audio_sample_spill(engine);
	}
	engine_audio_recompute(engine);
	if(NULL != stream)
		*stream = audio->stream;
	engine_log(engine, ABYSSAL_LOG_DEBUG, "audio: mixer open (%u Hz, %u voices, %zu bytes)", resolved.sample_rate,
	           resolved.max_voices, size);
	return RETURN_SUCCESS;
}

/* ------------------------------------------------------------------ */
/* Engine-owned device (Mission 0010)                                   */
/* ------------------------------------------------------------------ */

/** Device-thread trampoline: the pull of the owned device is the mixer render, nothing else (rule 7). */
static void device_pull(void* stream, int16_t* out, uint32_t frames)
{
	(void)abyssal_engine_audio_render(stream, out, frames);
}

abyssal_engine_status engine_audio_device_running(abyssal_engine* engine, uint32_t run)
{
	engine_audio* audio = engine->audio;
	if(NULL == audio || NULL == audio->device)
		return ENGINE_STATE_EXCEPTION;
	if(audio->running == run)
		return RETURN_SUCCESS;
	if(0u != run)
	{
		// The stream outlives every callback: stop_and_drain runs before engine_audio_close frees it
		// Le flux survit à tout rappel : stop_and_drain passe avant la libération
		abyssal_engine_status status = audio_device_start(audio->device, device_pull, audio->stream);
		if(RETURN_SUCCESS != status)
			return status;
	}
	else if(!audio_device_stop_and_drain(audio->device))
	{
		// The mixer is safe (gate closed) but the backend did not stop: the device is quarantined
		// Le mélangeur est sûr (porte fermée) mais le backend ne s'est pas arrêté : périphérique en quarantaine
		audio->running = 0u;
		engine_log(engine, ABYSSAL_LOG_WARNING, "audio: the device did not confirm its stop, quarantined");
		return AUDIO_PLAYING_EXCEPTION;
	}
	audio->running = run;
	return RETURN_SUCCESS;
}

abyssal_engine_status engine_audio_open_device(abyssal_engine* engine, const abyssal_engine_audio_desc* desc,
                                               uint32_t backend)
{
	abyssal_engine_audio_desc resolved;
	memset(&resolved, 0, sizeof(resolved));
	if(NULL != desc)
		resolved = *desc;
	if(NULL != engine->audio)
		return ENGINE_STATE_EXCEPTION;
	if(0u != resolved.reserved[0] || 0u != resolved.reserved[1] || resolved.max_voices > ABYSSAL_AUDIO_MAX_VOICES
	   || (0u != resolved.sample_rate && (resolved.sample_rate < ABYSSAL_AUDIO_MIN_SAMPLE_RATE
	                                      || resolved.sample_rate > ABYSSAL_AUDIO_MAX_SAMPLE_RATE)))
		return INVALID_PARAMETER_EXCEPTION;
	// 1. Negotiate the device format without callbacks, 2. mixer at the ACTUAL rate, 3. start
	// 1. Format négocié sans rappel, 2. mélangeur au débit RÉEL, 3. démarrage
	audio_device* device = NULL;
	abyssal_engine_status status = audio_device_open(&(engine->memory), backend, resolved.sample_rate, &device,
	                                                 &(resolved.sample_rate));
	if(RETURN_SUCCESS != status)
		return status;
	status = engine_audio_open(engine, &resolved, NULL);
	if(RETURN_SUCCESS != status)
	{
		(void)audio_device_close(device); // never started: no callback, always closes
		return status;
	}
	engine->audio->device = device;
	engine->audio->backend = backend;
	status = engine_audio_device_running(engine, 1u);
	if(RETURN_SUCCESS != status)
		(void)engine_audio_close(engine); // closes (drains) the device, then frees the mixer
	return status;
}

/** Copy a NUL-terminated string into a fixed buffer, truncated, always terminated (dst zeroed by the caller). */
static void copy_name(char* dst, size_t size, const char* src)
{
	size_t n = strlen(src);
	if(n >= size)
		n = size - 1u;
	memcpy(dst, src, n);
}

void engine_audio_device_info(abyssal_engine* engine, abyssal_engine_audio_device_info* info)
{
	engine_audio* audio = engine->audio;
	memset(info, 0, sizeof(*info));
	info->backend_mask = (1u << ABYSSAL_AUDIO_BACKEND_MANUAL) | (1u << ABYSSAL_AUDIO_BACKEND_SYSTEM)
	                     | (1u << ABYSSAL_AUDIO_BACKEND_NULL);
	if(NULL == audio)
		return;
	info->backend = audio->backend;
	info->sample_rate = audio->rate;
	info->has_device = (ABYSSAL_AUDIO_BACKEND_SYSTEM == audio->backend) ? 1u : 0u;
	info->events = audio_device_events(audio->device);
	copy_name(info->name, sizeof(info->name), audio_device_name(audio->device));
	copy_name(info->driver, sizeof(info->driver), audio_device_driver(audio->device));
}

/** Release the asset of a slot leaving LIVE / PENDING and mark it FREE. */
static void release_effect(engine_audio* audio, audio_owner_slot* slot);

static void free_slot(abyssal_engine* engine, audio_owner_slot* slot)
{
	if(NULL != engine->audio)
		release_effect(engine->audio, slot);
	// A release never allocates; at 0 references the asset enters the cache / jamais d'allocation
	(void)engine_assets_release(engine, slot->asset);
	slot->asset.id = 0;
	slot->state = AUDIO_SLOT_FREE;
}

/**
 * Drain and retire the spatial generation (if any). Once it is retired, the closed mixer block a pinned generation
 * was still reading (engine->audio_pinned, kept by an earlier close that did not drain) is freed too.
 * @return 1 no generation left; 0 still pinned (an admitted call never left).
 */
static int close_spatial(abyssal_engine* engine)
{
	engine_audio_sample_spill(engine);
	const int closed = audio_steam_close(&(engine->steam), &(engine->memory), &(engine->tuning));
	engine_audio_sample_spill(engine);
	if(closed && NULL != engine->audio_pinned)
	{
		engine_audio* pinned = engine->audio_pinned;
		engine->audio_pinned = NULL;
		engine_memory_free(&(engine->memory), MEMORY_CATEGORY_AUDIO, pinned->block, pinned->block_size, AUDIO_BLOCK_ALIGNMENT);
		engine_log(engine, ABYSSAL_LOG_DEBUG, "audio: the pinned spatial generation drained; its storage is released");
	}
	return closed;
}

abyssal_engine_status engine_audio_close(abyssal_engine* engine)
{
	engine_audio* audio = engine->audio;
	uint32_t i = 0;
	uint32_t live = 0;
	if(NULL == audio)
	{
		// Mixer already closed: retry the drain of a generation an earlier close had to pin
		// Mélangeur déjà fermé : nouvelle tentative de vidange d'une génération épinglée
		if(NULL == engine->audio_pinned)
			return RETURN_SUCCESS;
		const int retried = close_spatial(engine);
		engine_audio_recompute(engine);
		if(!retried)
		{
			engine_log(engine, ABYSSAL_LOG_WARNING, "audio: the spatial generation still did not drain; it stays pinned");
			return AUDIO_PLAYING_EXCEPTION;
		}
		return RETURN_SUCCESS;
	}
	// After close (any status) no pull enters the mixer: freeing the mixer below is safe. A quarantined
	// device block is kept (still counted in AUDIO) because its backend may still call its gate.
	// Après close (tout statut) aucun rappel n'entre dans le mélangeur ; un bloc en quarantaine est conservé
	const abyssal_engine_status device_status = audio_device_close(audio->device);
	if(RETURN_SUCCESS != device_status)
		engine_log(engine, ABYSSAL_LOG_WARNING,
		           "audio: the device did not confirm its stop; its block is kept (quarantined), the mixer is closed");
	// The renderer is stopped (precondition): every slot can be released now
	// Le rendu est arrêté (précondition) : toutes les cases peuvent être libérées
	for(i = 0; i < audio->slot_count; i++)
	{
		audio_owner_slot* slot = &(audio->slots[i]);
		if(AUDIO_SLOT_FREE == slot->state)
			continue;
		if(AUDIO_SLOT_LIVE == slot->state)
			live++;
		free_slot(engine, slot);
	}
	if(0u < live)
		engine_log(engine, ABYSSAL_LOG_DEBUG, "audio: %u voice(s) still live at close stopped", live);
	// Spatial generation: cut admission, drain, ordered release, unpublish, arena freed, slot released
	const int spatial_closed = close_spatial(engine);
	audio_mixer_shutdown(audio->stream);
	engine->audio = NULL;
	if(!spatial_closed)
	{
		// An admitted call never left: the generation stays pinned (counted). Its mixer block stays reachable
		// (engine->audio_pinned) so the next audio close (or destroy) retries the drain and then frees it.
		// Un appel admis n'est jamais sorti : la génération reste épinglée, son bloc reste atteignable
		engine_log(engine, ABYSSAL_LOG_WARNING, "audio: the spatial generation did not drain; its storage is kept (pinned)");
		if(audio->holds_generation)
			engine->audio_pinned = audio; // never two: an open while pinned gets SPATIAL_CONTEXT_BUSY
		else
			engine_memory_free(&(engine->memory), MEMORY_CATEGORY_AUDIO, audio->block, audio->block_size,
			                   AUDIO_BLOCK_ALIGNMENT); // an earlier block is the pinned one, not this
		engine_audio_recompute(engine);
		return AUDIO_PLAYING_EXCEPTION;
	}
	engine_memory_free(&(engine->memory), MEMORY_CATEGORY_AUDIO, audio->block, audio->block_size, AUDIO_BLOCK_ALIGNMENT);
	engine_audio_recompute(engine);
	return device_status;
}

/* ------------------------------------------------------------------ */
/* Reclaim                                                              */
/* ------------------------------------------------------------------ */

void engine_audio_collect(abyssal_engine* engine)
{
	engine_audio* audio = engine->audio;
	uint32_t i = 0;
	if(NULL == audio)
		return;
	for(i = 0; i < audio->slot_count; i++)
	{
		audio_owner_slot* slot = &(audio->slots[i]);
		if(AUDIO_SLOT_FREE == slot->state || audio_mixer_done(audio->stream, i) != slot->gen)
			continue;
		if(AUDIO_SLOT_LIVE == slot->state)
		{
			// Natural end of a one-shot / fin naturelle d'une voix unique
			audio->live_count--;
			audio->voices_ended++;
		}
		else
			audio->pending_count--;
		free_slot(engine, slot);
	}
}

/* ------------------------------------------------------------------ */
/* Voices                                                               */
/* ------------------------------------------------------------------ */

/** Slot of a well-formed handle (generation != 0, slot in range), else NULL. */
static audio_owner_slot* handle_slot(const engine_audio* audio, abyssal_engine_voice voice, uint32_t* index)
{
	const uint32_t slot = (uint32_t)(voice.id & 0xFFFFFFFFu);
	const uint32_t gen = (uint32_t)(voice.id >> 32);
	if(0u == gen || slot >= audio->slot_count)
		return NULL;
	*index = slot;
	return &(audio->slots[slot]);
}

/** LIVE slot of a handle, else NULL. */
static audio_owner_slot* live_slot(const engine_audio* audio, abyssal_engine_voice voice, uint32_t* index)
{
	audio_owner_slot* slot = handle_slot(audio, voice, index);
	if(NULL == slot || AUDIO_SLOT_LIVE != slot->state || slot->gen != (uint32_t)(voice.id >> 32))
		return NULL;
	return slot;
}

/** LIVE -> PENDING: the renderer stops it at its next call; the asset stays pinned until acknowledged. */
static void stop_slot(engine_audio* audio, audio_owner_slot* slot, uint32_t index)
{
	audio_mixer_publish_stop(audio->stream, index, slot->gen);
	slot->state = AUDIO_SLOT_PENDING;
	audio->live_count--;
	audio->pending_count++;
	audio->voices_stopped++;
}

/** Live voice to steal for a play of priority (lowest priority <= it, then oldest), or UINT32_MAX. */
static uint32_t steal_candidate(const engine_audio* audio, uint8_t priority)
{
	uint32_t best = UINT32_MAX;
	uint32_t i = 0;
	for(i = 0; i < audio->slot_count; i++)
	{
		const audio_owner_slot* slot = &(audio->slots[i]);
		if(AUDIO_SLOT_LIVE != slot->state || slot->priority > priority)
			continue;
		if(UINT32_MAX == best || slot->priority < audio->slots[best].priority
		   || (slot->priority == audio->slots[best].priority && slot->start_serial < audio->slots[best].start_serial))
			best = i;
	}
	return best;
}

/** A FREE slot, or UINT32_MAX. */
static uint32_t free_slot_index(const engine_audio* audio)
{
	uint32_t i = 0;
	for(i = 0; i < audio->slot_count; i++)
	{
		if(AUDIO_SLOT_FREE == audio->slots[i].state)
			return i;
	}
	return UINT32_MAX;
}

static abyssal_engine_status check_play_desc(const abyssal_engine_play_desc* desc)
{
	if(!volume_ok(desc->volume) || !pan_ok(desc->pan) || !pitch_ok(desc->pitch) || desc->loop > 1u || desc->paused > 1u
	   || 0u != desc->reserved)
		return INVALID_PARAMETER_EXCEPTION;
	return RETURN_SUCCESS;
}

/* ------------------------------------------------------------------ */
/* Spatial rendering of a slot (owner side)                             */
/* ------------------------------------------------------------------ */

/** SPATIAL / HRTF bits of the effective settings. */
static uint32_t effective_features(const abyssal_engine* engine)
{
	return engine->effective_audio_settings.features;
}

/** Give back the binaural effect of a slot; reusable only after two more render calls (no same-call sharing). */
static void release_effect(engine_audio* audio, audio_owner_slot* slot)
{
	if(0u == slot->effect)
		return;
	audio_mixer_counters counters;
	audio_mixer_read_counters(audio->stream, &counters);
	audio->effect_owner[slot->effect - 1u] = 0u;
	audio->effect_free_after[slot->effect - 1u] = counters.render_calls + 2u;
	slot->effect = 0u;
}

/** A free binaural effect for slot index (index + 1), or 0 when the pool is exhausted (the voice stays LOW). */
static uint32_t acquire_effect(engine_audio* audio, abyssal_engine* engine, uint32_t index)
{
	audio_mixer_counters counters;
	uint32_t e = 0;
	const uint32_t limit = engine->effective_audio_settings.max_simulated_sources;
	uint32_t used = 0;
	for(e = 0; e < audio->effect_capacity; e++)
		used += (0u != audio->effect_owner[e]) ? 1u : 0u;
	if(used >= limit)
		return 0u;
	audio_mixer_read_counters(audio->stream, &counters);
	for(e = 0; e < audio->effect_capacity; e++)
	{
		if(0u == audio->effect_owner[e] && counters.render_calls >= audio->effect_free_after[e])
		{
			audio->effect_owner[e] = index + 1u;
			return e + 1u;
		}
	}
	return 0u;
}

/** Unit direction of the emitter in the listener frame (Steam Audio axes: +x right, +y up, -z ahead); distance out. */
static float listener_direction(const abyssal_engine_audio_pose* listener, const abyssal_engine_audio_pose* emitter, float out[3])
{
	const float* f = listener->forward;
	const float* u = listener->up;
	const float right[3] = { f[1] * u[2] - f[2] * u[1], f[2] * u[0] - f[0] * u[2], f[0] * u[1] - f[1] * u[0] };
	const float to[3] = { emitter->position[0] - listener->position[0], emitter->position[1] - listener->position[1],
		                  emitter->position[2] - listener->position[2] };
	const float x = to[0] * right[0] + to[1] * right[1] + to[2] * right[2];
	const float y = to[0] * u[0] + to[1] * u[1] + to[2] * u[2];
	const float z = -(to[0] * f[0] + to[1] * f[1] + to[2] * f[2]);
	const float distance = sqrtf(to[0] * to[0] + to[1] * to[1] + to[2] * to[2]);
	const float len = sqrtf(x * x + y * y + z * z);
	if(!(len > 1.0e-6f))
	{
		out[0] = 0.0f;
		out[1] = 0.0f;
		out[2] = -1.0f; // coincident: straight ahead
		return distance;
	}
	out[0] = x / len;
	out[1] = y / len;
	out[2] = z / len;
	return distance;
}

/**
 * Owner: gains and binaural word of a LIVE slot from the effective settings.
 * OFF: explicit pan / volume (no pose processing). LOW: pose to Q16 gains. HRTF: a binaural effect when one is
 * free (distance attenuation in the gain, direction in the word), else LOW.
 */
static void slot_render_params(abyssal_engine* engine, engine_audio* audio, audio_owner_slot* slot, uint32_t index,
                               uint64_t* gains, uint64_t* word)
{
	const uint32_t features = effective_features(engine);
	*word = 0u;
	if(0u == slot->spatial || 0u == (features & ABYSSAL_AUDIO_FEATURE_SPATIAL))
	{
		release_effect(audio, slot);
		*gains = audio_mixer_gains(slot->channels, slot->volume, slot->pan);
		return;
	}
	if(0u != (features & ABYSSAL_AUDIO_FEATURE_HRTF) && NULL != audio->stream->spatial)
	{
		if(0u == slot->effect)
			slot->effect = acquire_effect(audio, engine, index);
		if(0u != slot->effect)
		{
			float direction[3];
			const float distance = listener_direction(&(audio->listener), &(slot->pose), direction);
			float g = slot->volume * audio_spatial_distance_atten(distance, audio->spatial_min_distance, audio->spatial_max_distance);
			if(g > ABYSSAL_AUDIO_MAX_VOLUME)
				g = ABYSSAL_AUDIO_MAX_VOLUME;
			const uint64_t q = audio_mixer_q16(g);
			*gains = q | (q << 32); // mono gain into the effect (no pan law: the HRTF places the source)
			*word = audio_spatial_word(slot->effect - 1u, direction[0], direction[1], direction[2]);
			return;
		}
	}
	release_effect(audio, slot);
	*gains = audio_spatial_gains(slot->channels, slot->volume, &audio->listener, &slot->pose, audio->spatial_min_distance,
	                             audio->spatial_max_distance);
}

/** Owner: publish the render parameters of a LIVE slot (relaxed mailboxes, adopted at the next render). */
static void publish_slot(abyssal_engine* engine, engine_audio* audio, audio_owner_slot* slot, uint32_t index)
{
	uint64_t gains = 0;
	uint64_t word = 0;
	slot_render_params(engine, audio, slot, index, &gains, &word);
	audio_mixer_set_spatial(audio->stream, index, word);
	audio_mixer_set_gains(audio->stream, index, gains);
}

/** Owner: republish every LIVE slot (listener moved, effective settings changed). */
static void refresh_slots(abyssal_engine* engine, engine_audio* audio)
{
	uint32_t i = 0;
	for(i = 0; i < audio->slot_count; i++)
	{
		audio_owner_slot* slot = &(audio->slots[i]);
		if(AUDIO_SLOT_LIVE == slot->state)
			publish_slot(engine, audio, slot, i);
	}
}

abyssal_engine_status engine_audio_play(abyssal_engine* engine, abyssal_engine_asset asset, const abyssal_engine_play_desc* desc,
                                        abyssal_engine_voice* voice)
{
	engine_audio* audio = engine->audio;
	abyssal_engine_play_desc resolved;
	abyssal_engine_audio_asset pcm;
	uint32_t victim = UINT32_MAX;
	abyssal_engine_play_desc_init(&resolved);
	if(NULL != desc)
		resolved = *desc;
	abyssal_engine_status status = check_play_desc(&resolved);
	if(RETURN_SUCCESS != status)
		return status;
	if(RETURN_SUCCESS != (status = engine_assets_audio(engine, asset, &pcm)))
		return status;
	if(0u == pcm.frames || pcm.frames > AUDIO_MIXER_MAX_FRAMES || NULL == pcm.samples || (1u != pcm.channels && 2u != pcm.channels)
	   || 0u == pcm.sample_rate)
		return INVALID_PARAMETER_EXCEPTION;

	engine_audio_collect(engine);
	// Every check before any change: a refused play changes nothing / tout est vérifié avant tout changement
	if(audio->live_count >= audio->max_voices)
	{
		victim = steal_candidate(audio, resolved.priority);
		if(UINT32_MAX == victim)
		{
			audio->plays_refused++;
			return AUDIO_PLAYING_EXCEPTION;
		}
	}
	const uint32_t index = free_slot_index(audio);
	if(UINT32_MAX == index)
	{
		audio->plays_refused++;
		return AUDIO_PLAYING_EXCEPTION;
	}
	if(RETURN_SUCCESS != (status = engine_assets_retain(engine, asset)))
		return status;
	if(UINT32_MAX != victim)
	{
		stop_slot(audio, &(audio->slots[victim]), victim);
		audio->voices_stolen++;
	}

	audio_owner_slot* slot = &(audio->slots[index]);
	slot->gen = (UINT32_MAX == slot->gen) ? 1u : slot->gen + 1u; // never 0 / jamais 0
	slot->state = AUDIO_SLOT_LIVE;
	slot->priority = resolved.priority;
	slot->paused = resolved.paused;
	slot->spatial = 0u;
	slot->effect = 0u;
	slot->asset = asset;
	slot->start_serial = ++audio->serial;
	slot->channels = pcm.channels;
	slot->asset_rate = pcm.sample_rate;
	slot->volume = resolved.volume;
	slot->pan = resolved.pan;
	slot->pitch = resolved.pitch;
	audio_spatial_pose_init(&slot->pose);
	audio_mixer_set_spatial(audio->stream, index, 0u); // the free slot's word of a previous voice: integer path
	audio_mixer_publish_play(audio->stream, index, slot->gen, pcm.samples, pcm.frames, pcm.channels, resolved.loop,
	                         audio_mixer_gains(pcm.channels, resolved.volume, resolved.pan),
	                         audio_mixer_step(pcm.sample_rate, audio->stream->sample_rate, resolved.pitch), resolved.paused);
	audio->live_count++;
	audio->voices_started++;
	if(NULL != voice)
		voice->id = ((uint64_t)slot->gen << 32) | (uint64_t)index;
	return RETURN_SUCCESS;
}

abyssal_engine_status engine_audio_play_spatial(abyssal_engine* engine, abyssal_engine_asset asset,
                                                const abyssal_engine_play_desc* desc, const abyssal_engine_audio_pose* pose,
                                                abyssal_engine_voice* voice)
{
	engine_audio* audio = engine->audio;
	abyssal_engine_play_desc resolved;
	abyssal_engine_audio_asset pcm;
	uint32_t victim = UINT32_MAX;
	abyssal_engine_play_desc_init(&resolved);
	if(NULL != desc)
		resolved = *desc;
	if(NULL == pose || !audio_spatial_pose_valid(pose))
		return INVALID_PARAMETER_EXCEPTION;
	abyssal_engine_status status = check_play_desc(&resolved);
	if(RETURN_SUCCESS != status)
		return status;
	if(RETURN_SUCCESS != (status = engine_assets_audio(engine, asset, &pcm)))
		return status;
	if(0u == pcm.frames || pcm.frames > AUDIO_MIXER_MAX_FRAMES || NULL == pcm.samples || (1u != pcm.channels && 2u != pcm.channels)
	   || 0u == pcm.sample_rate)
		return INVALID_PARAMETER_EXCEPTION;

	engine_audio_collect(engine);
	if(audio->live_count >= audio->max_voices)
	{
		victim = steal_candidate(audio, resolved.priority);
		if(UINT32_MAX == victim)
		{
			audio->plays_refused++;
			return AUDIO_PLAYING_EXCEPTION;
		}
	}
	const uint32_t index = free_slot_index(audio);
	if(UINT32_MAX == index)
	{
		audio->plays_refused++;
		return AUDIO_PLAYING_EXCEPTION;
	}
	if(RETURN_SUCCESS != (status = engine_assets_retain(engine, asset)))
		return status;
	if(UINT32_MAX != victim)
	{
		stop_slot(audio, &(audio->slots[victim]), victim);
		audio->voices_stolen++;
	}

	audio_owner_slot* slot = &(audio->slots[index]);
	slot->gen = (UINT32_MAX == slot->gen) ? 1u : slot->gen + 1u;
	slot->state = AUDIO_SLOT_LIVE;
	slot->priority = resolved.priority;
	slot->paused = resolved.paused;
	slot->spatial = 1u;
	slot->effect = 0u;
	slot->asset = asset;
	slot->start_serial = ++audio->serial;
	slot->channels = pcm.channels;
	slot->asset_rate = pcm.sample_rate;
	slot->volume = resolved.volume;
	slot->pan = resolved.pan; // used only while SPATIAL is not effective (OFF: no pose processing)
	slot->pitch = resolved.pitch;
	slot->pose = *pose;
	uint64_t gains = 0;
	uint64_t word = 0;
	slot_render_params(engine, audio, slot, index, &gains, &word);
	audio_mixer_set_spatial(audio->stream, index, word); // slot free: adopted with the play below (release)
	audio_mixer_publish_play(audio->stream, index, slot->gen, pcm.samples, pcm.frames, pcm.channels, resolved.loop,
	                         gains,
	                         audio_mixer_step(pcm.sample_rate, audio->stream->sample_rate, resolved.pitch), resolved.paused);
	audio->live_count++;
	audio->voices_started++;
	if(NULL != voice)
		voice->id = ((uint64_t)slot->gen << 32) | (uint64_t)index;
	return RETURN_SUCCESS;
}

abyssal_engine_status engine_audio_stop(abyssal_engine* engine, abyssal_engine_voice voice)
{
	engine_audio* audio = engine->audio;
	uint32_t index = 0;
	engine_audio_collect(engine);
	if(NULL == handle_slot(audio, voice, &index))
		return RESOURCE_INVALID_HANDLE_EXCEPTION;
	audio_owner_slot* slot = live_slot(audio, voice, &index);
	if(NULL != slot)
		stop_slot(audio, slot, index);
	return RETURN_SUCCESS; // an ended voice: nothing to do / voix terminée : rien à faire
}

void engine_audio_stop_all(abyssal_engine* engine)
{
	engine_audio* audio = engine->audio;
	uint32_t i = 0;
	engine_audio_collect(engine);
	for(i = 0; i < audio->slot_count; i++)
	{
		if(AUDIO_SLOT_LIVE == audio->slots[i].state)
			stop_slot(audio, &(audio->slots[i]), i);
	}
}

abyssal_engine_status engine_audio_set_paused(abyssal_engine* engine, abyssal_engine_voice voice, uint32_t paused)
{
	engine_audio* audio = engine->audio;
	uint32_t index = 0;
	engine_audio_collect(engine);
	audio_owner_slot* slot = live_slot(audio, voice, &index);
	if(NULL == slot)
		return RESOURCE_INVALID_HANDLE_EXCEPTION;
	slot->paused = (uint8_t)paused;
	audio_mixer_set_paused(audio->stream, index, paused);
	return RETURN_SUCCESS;
}

abyssal_engine_status engine_audio_set_volume(abyssal_engine* engine, abyssal_engine_voice voice, float volume)
{
	engine_audio* audio = engine->audio;
	uint32_t index = 0;
	engine_audio_collect(engine);
	audio_owner_slot* slot = live_slot(audio, voice, &index);
	if(NULL == slot)
		return RESOURCE_INVALID_HANDLE_EXCEPTION;
	if(!volume_ok(volume))
		return INVALID_PARAMETER_EXCEPTION;
	slot->volume = volume;
	publish_slot(engine, audio, slot, index);
	return RETURN_SUCCESS;
}

abyssal_engine_status engine_audio_set_pan(abyssal_engine* engine, abyssal_engine_voice voice, float pan)
{
	engine_audio* audio = engine->audio;
	uint32_t index = 0;
	engine_audio_collect(engine);
	audio_owner_slot* slot = live_slot(audio, voice, &index);
	if(NULL == slot)
		return RESOURCE_INVALID_HANDLE_EXCEPTION;
	if(!pan_ok(pan))
		return INVALID_PARAMETER_EXCEPTION;
	slot->pan = pan;
	slot->spatial = 0u; /* explicit pan clears spatial mode */
	publish_slot(engine, audio, slot, index);
	return RETURN_SUCCESS;
}

abyssal_engine_status engine_audio_set_pitch(abyssal_engine* engine, abyssal_engine_voice voice, float pitch)
{
	engine_audio* audio = engine->audio;
	uint32_t index = 0;
	engine_audio_collect(engine);
	audio_owner_slot* slot = live_slot(audio, voice, &index);
	if(NULL == slot)
		return RESOURCE_INVALID_HANDLE_EXCEPTION;
	if(!pitch_ok(pitch))
		return INVALID_PARAMETER_EXCEPTION;
	slot->pitch = pitch;
	audio_mixer_set_step(audio->stream, index, audio_mixer_step(slot->asset_rate, audio->stream->sample_rate, pitch));
	return RETURN_SUCCESS;
}

abyssal_engine_status engine_audio_set_master_volume(abyssal_engine* engine, float volume)
{
	engine_audio* audio = engine->audio;
	if(!volume_ok(volume))
		return INVALID_PARAMETER_EXCEPTION;
	engine_audio_collect(engine);
	audio->master_volume = volume;
	audio_mixer_set_master(audio->stream, audio_mixer_q16(volume));
	return RETURN_SUCCESS;
}

abyssal_engine_status engine_audio_set_listener(abyssal_engine* engine, const abyssal_engine_audio_pose* pose)
{
	engine_audio* audio = engine->audio;
	if(NULL == pose)
		return NULL_POINTER_EXCEPTION;
	if(!audio_spatial_pose_valid(pose))
		return INVALID_PARAMETER_EXCEPTION;
	engine_audio_collect(engine);
	audio->listener = *pose;
	refresh_slots(engine, audio);
	return RETURN_SUCCESS;
}

abyssal_engine_status engine_audio_set_voice_pose(abyssal_engine* engine, abyssal_engine_voice voice,
                                                  const abyssal_engine_audio_pose* pose)
{
	engine_audio* audio = engine->audio;
	uint32_t index = 0;
	engine_audio_collect(engine);
	audio_owner_slot* slot = live_slot(audio, voice, &index);
	if(NULL == slot)
		return RESOURCE_INVALID_HANDLE_EXCEPTION;
	if(NULL == pose || !audio_spatial_pose_valid(pose))
		return INVALID_PARAMETER_EXCEPTION;
	slot->pose = *pose;
	slot->spatial = 1u;
	publish_slot(engine, audio, slot, index);
	return RETURN_SUCCESS;
}

abyssal_engine_status engine_audio_voice_state(abyssal_engine* engine, abyssal_engine_voice voice, abyssal_engine_voice_state* state)
{
	engine_audio* audio = engine->audio;
	uint32_t index = 0;
	*state = ABYSSAL_VOICE_STOPPED;
	engine_audio_collect(engine);
	if(NULL == handle_slot(audio, voice, &index))
		return RESOURCE_INVALID_HANDLE_EXCEPTION;
	const audio_owner_slot* slot = live_slot(audio, voice, &index);
	if(NULL != slot)
		*state = slot->paused ? ABYSSAL_VOICE_PAUSED : ABYSSAL_VOICE_PLAYING;
	return RETURN_SUCCESS;
}

void engine_audio_stats(abyssal_engine* engine, abyssal_engine_audio_stats* stats)
{
	engine_audio* audio = engine->audio;
	audio_mixer_counters counters;
	memset(stats, 0, sizeof(*stats));
	if(NULL == audio)
		return;
	engine_audio_collect(engine);
	audio_mixer_read_counters(audio->stream, &counters);
	stats->sample_rate = audio->stream->sample_rate;
	stats->max_voices = audio->max_voices;
	stats->active_voices = audio->live_count;
	stats->pending_voices = audio->pending_count;
	stats->voices_started = audio->voices_started;
	stats->voices_ended = audio->voices_ended;
	stats->voices_stopped = audio->voices_stopped;
	stats->voices_stolen = audio->voices_stolen;
	stats->plays_refused = audio->plays_refused;
	stats->render_calls = counters.render_calls;
	stats->frames_rendered = counters.frames_rendered;
	stats->clipped_samples = counters.clipped_samples;
}

/* ------------------------------------------------------------------ */
/* Quality (Mission 0011): requested vs effective, spill sampling       */
/* ------------------------------------------------------------------ */

/** Availability inputs of the effective computation (owner thread; probes the library only when HRTF is asked). */
static void gather_availability(abyssal_engine* engine, const abyssal_engine_audio_settings* request,
                                audio_quality_availability* avail)
{
	memset(avail, 0, sizeof(*avail));
	avail->steam_compiled = audio_steam_compiled();
	if(avail->steam_compiled && 0u != (request->features & ABYSSAL_AUDIO_FEATURE_HRTF))
		avail->steam_library = audio_steam_probe(&(engine->steam));
	else
		avail->steam_library = engine->steam.library_ok;
	avail->overflow_latched = engine->steam.overflow_latched;
	avail->context_open = (NULL != engine->steam.arena) ? 1u : 0u;
	avail->context_sources = engine->steam.effect_count;
	// Busy: the process slot is held by someone else (another engine, or this engine's pinned generation)
	avail->context_busy = (engine->steam.pinned || (!avail->context_open && steam_alloc_claimed())) ? 1u : 0u;
	avail->audio_open = (NULL != engine->audio) ? 1u : 0u;
	avail->open_reason = engine->steam.open_reason;
	avail->max_voices = (NULL != engine->audio) ? engine->audio->max_voices : engine->tuning.audio_max_voices;
	if(avail->max_voices > ABYSSAL_AUDIO_MAX_VOICES)
		avail->max_voices = ABYSSAL_AUDIO_MAX_VOICES;
}

uint32_t engine_audio_open_effects(abyssal_engine* engine, uint32_t max_voices)
{
	audio_quality_availability avail;
	const abyssal_engine_audio_settings* request = &(engine->requested_audio_settings);
	gather_availability(engine, request, &avail);
	avail.audio_open = 0u; // sizing the open itself
	avail.max_voices = max_voices;
	if(!audio_quality_needs_context(request, &avail))
		return 0u;
	return (request->max_simulated_sources < max_voices) ? request->max_simulated_sources : max_voices;
}

void engine_audio_recompute(abyssal_engine* engine)
{
	audio_quality_availability avail;
	abyssal_engine_audio_settings effective;
	uint32_t reasons = 0;
	gather_availability(engine, &(engine->requested_audio_settings), &avail);
	audio_quality_effective(&(engine->requested_audio_settings), &avail, &(engine->tuning), &effective, &reasons);
	const int changed = 0 != memcmp(&effective, &(engine->effective_audio_settings), sizeof(effective));
	engine->effective_audio_settings = effective;
	engine->audio_reasons = reasons;
	if(changed && NULL != engine->audio)
		refresh_slots(engine, engine->audio); // adopted by the next render (relaxed mailboxes)
}

void engine_audio_sample_spill(abyssal_engine* engine)
{
	audio_steam_state* steam = &(engine->steam);
	steam_spill_sample sample;
	uint64_t live = 0;
	if(NULL != steam->arena)
	{
		steam_alloc_sample(steam->arena, &sample);
		live = sample.current;
		if(sample.peak > steam->spill_peak)
			steam->spill_peak = sample.peak;
		if(sample.overflow && !steam->overflow_latched)
		{
			// Sticky for this generation: effects off at the next recompute, one log line per generation
			steam->overflow_latched = 1u;
			if(!steam->overflow_logged)
			{
				steam->overflow_logged = 1u;
				engine_log(engine, ABYSSAL_LOG_WARNING, "Steam Audio arena overflow; disabling Steam Audio effects.");
			}
			engine_audio_recompute(engine);
		}
	}
	else
		steam->overflow_latched = 0u; // a closed generation: a later explicit open starts fresh
	// Mirror the live spill into the AUDIO accounting (sampled: episodes per sampled crossing, cause "spill")
	if(live != steam->spill_mirrored)
		memory_external_update(&(engine->memory.accounting), MEMORY_CATEGORY_AUDIO, &(steam->spill_mirrored), live);
}

void engine_audio_spill_stats(const abyssal_engine* engine, engine_audio_spill* out)
{
	const audio_steam_state* steam = &(engine->steam);
	memset(out, 0, sizeof(*out));
	out->total = steam->closed_total;
	out->allocations = steam->closed_allocations;
	out->frees = steam->closed_frees;
	out->failures = steam->closed_failures;
	out->peak = steam->spill_peak;
	out->mirrored = steam->spill_mirrored;
	if(NULL != steam->arena)
	{
		steam_spill_sample sample;
		steam_alloc_sample(steam->arena, &sample);
		out->current = sample.current;
		out->total += sample.total;
		out->allocations += sample.allocations;
		out->frees += sample.frees;
		out->failures += sample.failures;
		if(sample.peak > out->peak)
			out->peak = sample.peak;
	}
	if(out->current > out->peak)
		out->peak = out->current;
}

void engine_audio_reset_spill_peak(abyssal_engine* engine)
{
	audio_steam_state* steam = &(engine->steam);
	if(NULL != steam->arena)
		steam_alloc_reset_peak(steam->arena);
	steam->spill_peak = 0u;
	if(NULL != steam->arena)
	{
		steam_spill_sample sample;
		steam_alloc_sample(steam->arena, &sample);
		steam->spill_peak = sample.current; // seeded with the live charge at the cut
	}
}

/** Output size of a settings getter: the caller's out->size (§8.20 rules). */
static uint32_t settings_out_size(const abyssal_engine_audio_settings* out)
{
	return ENGINE_ABI_OUT_SIZE(abyssal_engine_audio_settings, out->size);
}

abyssal_engine_status engine_audio_get_preset(abyssal_engine* engine, uint32_t level, abyssal_engine_audio_settings* out)
{
	abyssal_engine_audio_settings preset;
	const uint32_t bytes = settings_out_size(out);
	if(0u == bytes)
		return INVALID_PARAMETER_EXCEPTION;
	if(!audio_quality_get_preset(level, &(engine->tuning), &preset))
		return INVALID_PARAMETER_EXCEPTION;
	engine_abi_copy_out(out, &preset, bytes);
	return RETURN_SUCCESS;
}

abyssal_engine_status engine_audio_set_settings(abyssal_engine* engine, const abyssal_engine_audio_settings* requested)
{
	abyssal_engine_audio_settings request;
	audio_quality_availability avail;
	int status = audio_quality_read_request(requested, &(engine->requested_audio_settings), &request);
	if((int)RETURN_SUCCESS == status)
		status = audio_quality_validate(&request);
	if((int)RETURN_SUCCESS != status)
	{
		engine_log(engine, ABYSSAL_LOG_WARNING, "audio: quality settings refused (invalid combination), nothing changed");
		return (abyssal_engine_status)status;
	}
	audio_quality_resolve(&request, &(engine->tuning));
	gather_availability(engine, &request, &avail);
	if(avail.audio_open && audio_quality_needs_context(&request, &avail))
	{
		// Open-time only (spec §5): the context, the HRTF and the effect pool are created by audio open
		const uint32_t asked = (request.max_simulated_sources < avail.max_voices) ? request.max_simulated_sources : avail.max_voices;
		if(!avail.context_open || asked > avail.context_sources)
			return ENGINE_STATE_EXCEPTION;
	}
	engine->requested_audio_settings = request;
	engine_audio_recompute(engine);
	return RETURN_SUCCESS;
}

abyssal_engine_status engine_audio_set_quality(abyssal_engine* engine, uint32_t level)
{
	abyssal_engine_audio_settings preset;
	if(!audio_quality_get_preset(level, &(engine->tuning), &preset))
		return INVALID_PARAMETER_EXCEPTION;
	return engine_audio_set_settings(engine, &preset);
}

abyssal_engine_status engine_audio_get_settings(abyssal_engine* engine, abyssal_engine_audio_settings* requested,
                                                abyssal_engine_audio_settings* effective)
{
	const uint32_t req_bytes = (NULL != requested) ? settings_out_size(requested) : 1u;
	const uint32_t eff_bytes = (NULL != effective) ? settings_out_size(effective) : 1u;
	if(0u == req_bytes || 0u == eff_bytes)
		return INVALID_PARAMETER_EXCEPTION; // both sizes checked before any write
	if(NULL != requested)
		engine_abi_copy_out(requested, &(engine->requested_audio_settings), req_bytes);
	if(NULL != effective)
		engine_abi_copy_out(effective, &(engine->effective_audio_settings), eff_bytes);
	return RETURN_SUCCESS;
}

uint32_t engine_audio_get_quality(const abyssal_engine* engine)
{
	return audio_quality_derive_level(&(engine->effective_audio_settings), &(engine->tuning));
}

void engine_audio_get_capabilities(abyssal_engine* engine, abyssal_engine_audio_capabilities* caps)
{
	audio_quality_availability avail;
	abyssal_engine_audio_settings all;
	abyssal_engine_audio_settings effective;
	uint32_t reasons = 0;
	memset(caps, 0, sizeof(*caps));
	caps->size = (uint32_t)sizeof(*caps);
	// What would an all-features request get now? (probes the library once)
	(void)audio_quality_get_preset((uint32_t)ABYSSAL_AUDIO_QUALITY_ULTRA, &(engine->tuning), &all);
	all.max_simulated_sources = (0u != engine->requested_audio_settings.max_simulated_sources)
	                                ? engine->requested_audio_settings.max_simulated_sources
	                                : all.max_simulated_sources;
	gather_availability(engine, &all, &avail);
	audio_quality_effective(&all, &avail, &(engine->tuning), &effective, &reasons);
	caps->features_available = effective.features;
	caps->max_simulated_sources_limit = avail.max_voices;
	caps->steam_audio_version = engine->steam.library_ok ? engine->steam.version : 0u;
	caps->reasons = reasons | engine->audio_reasons;
}
