#include "audio/device/audio_device.h"

#include <stdbool.h>
#include <stdatomic.h>
#include <string.h>

#define MA_NO_DECODING
#define MA_NO_ENCODING
#define MA_NO_ENGINE
#define MA_NO_NODE_GRAPH
#define MA_NO_RESOURCE_MANAGER
#define MA_NO_GENERATION
#define MA_ENABLE_ONLY_SPECIFIC_BACKENDS
#define MA_ENABLE_WASAPI
#define MA_ENABLE_PULSEAUDIO
#define MA_ENABLE_ALSA
#define MA_ENABLE_AAUDIO
#define MA_ENABLE_OPENSL
#define MA_ENABLE_NULL
#define MA_API static
#define MINIAUDIO_IMPLEMENTATION
#include "vendor/miniaudio_system.h"

_Static_assert(ATOMIC_INT_LOCK_FREE == 2, "Audio callbacks require lock-free unsigned atomics");

/* The playback thread's bootstrap free, and allocation during reroute, must
 * never touch owner-only engine accounting. Reserve once on the owner and
 * let miniaudio recycle blocks here; the PCM callback never touches this arena. */
#define NULL_ARENA_BYTES (16u * 1024u)
#define SYSTEM_ARENA_BYTES (256u * 1024u)

#define PULL_ARMED 1u
#define PULL_IN_FLIGHT 2u

/* Bounded settle policy when the backend did not CONFIRM its stop (ma_device_stop failed, or an AAudio
 * stream is DISCONNECTED and miniaudio returned success without stopping anything): the backend may
 * still enter device_data. The device is considered quiescent only when no callback is running and
 * none entered during a whole window (2 periods + 10 ms), checked at most SETTLE_ATTEMPTS times.
 * Otherwise it is QUARANTINED: never uninitialised nor freed (its block stays counted in AUDIO), its
 * gate stays closed (late callbacks output silence and never reach the mixer), close reports failure. */
#define SETTLE_ATTEMPTS 10u

/* Test seam (compile time only, no symbol): a test translation unit that #includes this file may
 * replace the backend stop to inject failures (tst/066_test_audio_device_faults.c). */
#ifndef AUDIO_DEVICE_BACKEND_STOP
#define AUDIO_DEVICE_BACKEND_STOP(device) ma_device_stop(&(device)->backend)
#endif

typedef union device_block device_block;
union device_block
{
	max_align_t alignment;
	struct
	{
		device_block* next;
		size_t bytes;
		bool available;
	} info;
};

struct audio_device
{
	engine_memory* memory;
	size_t bytes;
	ma_context context;
	ma_device backend;
	ma_mutex arena_lock;
	_Alignas(max_align_t) device_block* blocks;
	atomic_uint exhausted;
	atomic_uint pull_gate;
	atomic_uint events;
	atomic_uint entered;   /* device_data entries (admitted or refused) */
	atomic_uint left;      /* device_data exits */
	void (*pull)(void*, int16_t*, uint32_t);
	void* pull_ctx;
	char name[MA_MAX_DEVICE_NAME_LENGTH + 1];
	bool arena_ready, context_ready, device_ready;
	bool quarantined;      /* stop never confirmed: the backend may still call device_data */
};

static device_block* arena_alloc(audio_device* device, size_t bytes)
{
	if(bytes < device->bytes)
	{
		const size_t alignment = ENGINE_MEMORY_DEFAULT_ALIGNMENT;
		bytes = (bytes + alignment - 1u) & ~(alignment - 1u);
		if(bytes == 0)
			bytes = alignment;
		for(device_block* block = device->blocks; block; block = block->info.next)
		{
			if(!block->info.available || block->info.bytes < bytes)
				continue;
			if(block->info.bytes - bytes > sizeof(*block))
			{
				device_block* next = (void*)((unsigned char*)(block + 1) + bytes);
				next->info.next = block->info.next;
				next->info.bytes = block->info.bytes - bytes - sizeof(*next);
				next->info.available = true;
				block->info.next = next;
				block->info.bytes = bytes;
			}
			block->info.available = false;
			return block;
		}
	}
	atomic_store_explicit(&device->exhausted, 1u, memory_order_relaxed);
	return NULL;
}

static void arena_release(audio_device* device, device_block* block)
{
	block->info.available = true;
	/* Merge adjacent free blocks so reroutes can repeatedly reuse storage. */
	for(device_block* at = device->blocks; at->info.next; )
	{
		device_block* next = at->info.next;
		if(at->info.available && next->info.available)
		{
			at->info.bytes += sizeof(*next) + next->info.bytes;
			at->info.next = next->info.next;
		}
		else
			at = next;
	}
}

static void* device_allocate(size_t bytes, void* ctx)
{
	audio_device* device = ctx;
	ma_mutex_lock(&device->arena_lock);
	device_block* block = arena_alloc(device, bytes);
	ma_mutex_unlock(&device->arena_lock);
	return block ? block + 1 : NULL;
}

static void device_release(void* pointer, void* ctx)
{
	if(pointer)
	{
		audio_device* device = ctx;
		ma_mutex_lock(&device->arena_lock);
		arena_release(device, (device_block*)pointer - 1);
		ma_mutex_unlock(&device->arena_lock);
	}
}

static void* device_resize(void* pointer, size_t bytes, void* ctx)
{
	if(!pointer)
		return device_allocate(bytes, ctx);
	if(!bytes)
	{
		device_release(pointer, ctx);
		return NULL;
	}
	audio_device* device = ctx;
	device_block* old = (device_block*)pointer - 1;
	ma_mutex_lock(&device->arena_lock);
	if(bytes <= old->info.bytes)
	{
		ma_mutex_unlock(&device->arena_lock);
		return pointer;
	}
	device_block* block = arena_alloc(device, bytes);
	if(block)
	{
		memcpy(block + 1, pointer, old->info.bytes);
		arena_release(device, old);
	}
	ma_mutex_unlock(&device->arena_lock);
	return block ? block + 1 : NULL;
}

static void device_data(ma_device* backend, void* output, const void* input, ma_uint32 frames)
{
	(void)input;
	audio_device* device = backend->pUserData;
	unsigned expected = PULL_ARMED;
	atomic_fetch_add_explicit(&device->entered, 1u, memory_order_relaxed);
	/* One RMW admits a single pull and acquires the owner's immutable pair.
	 * Once the owner clears ARMED, no future callback can enter the mixer.
	 * Miniaudio pre-silences output, including when admission is refused. */
	if(atomic_compare_exchange_strong_explicit(&device->pull_gate, &expected,
		PULL_ARMED | PULL_IN_FLIGHT, memory_order_acquire, memory_order_relaxed))
	{
		device->pull(device->pull_ctx, output, frames);
		atomic_fetch_and_explicit(&device->pull_gate, ~PULL_IN_FLIGHT, memory_order_release);
	}
	atomic_fetch_add_explicit(&device->left, 1u, memory_order_release);
}

static void device_notification(const ma_device_notification* notification)
{
	audio_device* device = notification->pDevice->pUserData;
	if(notification->type == ma_device_notification_type_rerouted)
		atomic_fetch_or_explicit(&device->events, AUDIO_DEVICE_EVENT_REROUTED, memory_order_relaxed);
	else if((notification->type == ma_device_notification_type_stopped ||
		notification->type == ma_device_notification_type_interruption_began) &&
		(atomic_load_explicit(&device->pull_gate, memory_order_relaxed) & PULL_ARMED))
		atomic_fetch_or_explicit(&device->events, AUDIO_DEVICE_EVENT_LOST, memory_order_relaxed);
}

static ma_result device_open_backend(audio_device* device, ma_backend backend, uint32_t rate)
{
	ma_context_config context = ma_context_config_init();
	context.allocationCallbacks = (ma_allocation_callbacks){ device, device_allocate, device_resize, device_release };
	ma_result result = ma_context_init(&backend, 1, &context, &device->context);
	if(result != MA_SUCCESS)
		return result;

	ma_device_config config = ma_device_config_init(ma_device_type_playback);
	config.playback.format = ma_format_s16;
	config.playback.channels = 2;
	config.sampleRate = rate;
	config.noFixedSizedCallback = MA_TRUE;
	config.dataCallback = device_data;
	config.notificationCallback = device_notification;
	config.pUserData = device;
	result = ma_device_init(&device->context, &config, &device->backend);
	if(result == MA_SUCCESS)
	{
		device->context_ready = true;
		device->device_ready = true;
	}
	else
		ma_context_uninit(&device->context);
	return result;
}

abyssal_engine_status audio_device_open(engine_memory* memory, uint32_t backend,
	uint32_t requested_rate, audio_device** out, uint32_t* rate)
{
	if(out)
		*out = NULL;
	if(rate)
		*rate = 0;
	if(!memory || !out || !rate)
		return NULL_POINTER_EXCEPTION;
	if(backend != 1u && backend != 2u)
		return INVALID_PARAMETER_EXCEPTION;

	const size_t arena_bytes = backend == 2u ? NULL_ARENA_BYTES : SYSTEM_ARENA_BYTES;
	const size_t bytes = sizeof(audio_device) + arena_bytes;
	audio_device* device = engine_memory_alloc(memory, MEMORY_CATEGORY_AUDIO, bytes, _Alignof(audio_device));
	if(!device)
		return MEMORY_ALLOCATION_EXCEPTION;
	memset(device, 0, sizeof(*device));
	device->memory = memory;
	device->bytes = bytes;
	device->blocks = (void*)(device + 1);
	device->blocks->info.next = NULL;
	device->blocks->info.bytes = arena_bytes - sizeof(device_block);
	device->blocks->info.available = true;
	atomic_init(&device->exhausted, 0u);
	atomic_init(&device->pull_gate, 0u);
	atomic_init(&device->events, 0u);
	atomic_init(&device->entered, 0u);
	atomic_init(&device->left, 0u);
	if(ma_mutex_init(&device->arena_lock) != MA_SUCCESS)
	{
		audio_device_close(device);
		return AUDIO_INIT_EXCEPTION;
	}
	device->arena_ready = true;

	ma_result result = MA_NO_BACKEND;
	if(backend == 2u)
		result = device_open_backend(device, ma_backend_null, requested_rate);
	else
	{
		/* Miniaudio's enum order is its default priority order. Never let a
		 * system-device request silently succeed via the null backend. */
		for(ma_backend candidate = ma_backend_wasapi; candidate < ma_backend_null; ++candidate)
		{
			if(ma_is_backend_enabled(candidate))
			{
				result = device_open_backend(device, candidate, requested_rate);
				if(result == MA_SUCCESS || result == MA_OUT_OF_MEMORY ||
					atomic_load_explicit(&device->exhausted, memory_order_relaxed))
					break;
			}
		}
	}
	const bool oom = result == MA_OUT_OF_MEMORY || atomic_load_explicit(&device->exhausted, memory_order_relaxed);
	if(result != MA_SUCCESS || oom)
	{
		audio_device_close(device);
		return oom ? MEMORY_ALLOCATION_EXCEPTION : AUDIO_INIT_EXCEPTION;
	}
	memcpy(device->name, device->backend.playback.name, sizeof(device->name));
	*rate = device->backend.sampleRate;
	*out = device;
	return RETURN_SUCCESS;
}

abyssal_engine_status audio_device_start(audio_device* device,
	void (*pull)(void*, int16_t*, uint32_t), void* ctx)
{
	if(!device || !pull)
		return NULL_POINTER_EXCEPTION;
	if(device->quarantined || atomic_load_explicit(&device->pull_gate, memory_order_relaxed) != 0)
		return AUDIO_INIT_EXCEPTION;
	device->pull = pull;
	device->pull_ctx = ctx;
	atomic_store_explicit(&device->pull_gate, PULL_ARMED, memory_order_release);
	if(ma_device_start(&device->backend) != MA_SUCCESS)
	{
		audio_device_stop_and_drain(device);
		return AUDIO_INIT_EXCEPTION;
	}
	return RETURN_SUCCESS;
}

/* True when miniaudio reported success but nothing was stopped (AAudio stream DISCONNECTED). */
static bool backend_stop_unconfirmed(audio_device* device)
{
#ifdef MA_HAS_AAUDIO
	if(device->context.backend == ma_backend_aaudio && device->backend.aaudio.pStreamPlayback)
	{
		const ma_aaudio_stream_state_t state = ((MA_PFN_AAudioStream_getState)device->context.aaudio.AAudioStream_getState)(
			(ma_AAudioStream*)device->backend.aaudio.pStreamPlayback);
		return state == MA_AAUDIO_STREAM_STATE_DISCONNECTED;
	}
#else
	(void)device;
#endif
	return false;
}

/* Bounded settle check (see SETTLE_ATTEMPTS): no callback running and none entered for a whole window. */
static bool backend_settled(audio_device* device)
{
	uint32_t period = device->backend.playback.internalPeriodSizeInFrames;
	uint32_t rate = device->backend.sampleRate ? device->backend.sampleRate : 48000u;
	const uint32_t window_ms = 2u * (uint32_t)(((uint64_t)period * 1000u + rate - 1u) / rate) + 10u;
	unsigned before = atomic_load_explicit(&device->entered, memory_order_acquire);
	for(uint32_t attempt = 0; attempt < SETTLE_ATTEMPTS; ++attempt)
	{
		ma_sleep(window_ms);
		const unsigned after = atomic_load_explicit(&device->entered, memory_order_acquire);
		if(after == before && atomic_load_explicit(&device->left, memory_order_acquire) == after)
			return true;
		before = after;
	}
	return false;
}

bool audio_device_stop_and_drain(audio_device* device)
{
	if(!device || !device->device_ready)
		return true;
	if(device->quarantined)
		return false;
	const unsigned was = atomic_fetch_and_explicit(&device->pull_gate, ~PULL_ARMED, memory_order_acq_rel);
	bool confirmed = true;
	if(was & PULL_ARMED)
		confirmed = AUDIO_DEVICE_BACKEND_STOP(device) == MA_SUCCESS && !backend_stop_unconfirmed(device);
	/* The gate, not the backend's stop status, owns the pull lifetime: once ARMED is clear and
	 * IN_FLIGHT drained, the mixer is never entered again, whatever the backend does. */
	while(atomic_load_explicit(&device->pull_gate, memory_order_acquire) & PULL_IN_FLIGHT)
		ma_sleep(1);
	/* The device block itself (gate, ma_device) must outlive every callback: an unconfirmed stop is
	 * NOT drained until the bounded settle check proves the backend went quiet. */
	if(!confirmed && !backend_settled(device))
	{
		device->quarantined = true;
		atomic_fetch_or_explicit(&device->events, AUDIO_DEVICE_EVENT_LOST, memory_order_relaxed);
		return false;
	}
	return true;
}

abyssal_engine_status audio_device_close(audio_device* device)
{
	if(!device)
		return RETURN_SUCCESS;
	if(device->device_ready)
	{
		if(!audio_device_stop_and_drain(device))
			return AUDIO_PLAYING_EXCEPTION; /* quarantined: leaked on purpose, never freed under a callback */
		ma_device_uninit(&device->backend);
	}
	if(device->context_ready)
		ma_context_uninit(&device->context);
	if(device->arena_ready)
		ma_mutex_uninit(&device->arena_lock);
	engine_memory_free(device->memory, MEMORY_CATEGORY_AUDIO, device, device->bytes, _Alignof(audio_device));
	return RETURN_SUCCESS;
}

const char* audio_device_name(const audio_device* device)
{
	return device ? device->name : "";
}

const char* audio_device_driver(const audio_device* device)
{
	return device ? ma_get_backend_name(device->context.backend) : "";
}

uint32_t audio_device_events(const audio_device* device)
{
	return device ? atomic_load_explicit(&device->events, memory_order_relaxed) : 0u;
}
