#ifndef AUDIO_DEVICE_H
#define AUDIO_DEVICE_H

#include <stdbool.h>
#include <stdint.h>

#include "memory/allocator.h"

typedef struct audio_device audio_device;

enum
{
	AUDIO_DEVICE_EVENT_LOST = 1u,
	AUDIO_DEVICE_EVENT_REROUTED = 2u
};

/* Owner thread only. Backend 1 is system (never null); 2 is clocked null.
 * Open negotiates interleaved stereo S16 without invoking the pull. */
abyssal_engine_status audio_device_open(engine_memory* memory, uint32_t backend,
	uint32_t requested_rate, audio_device** out, uint32_t* rate);

/* Pull fills every sample and may run before start returns. Its context must
 * remain valid until stop_and_drain returns, including on a failed start. */
abyssal_engine_status audio_device_start(audio_device* device,
	void (*pull)(void*, int16_t*, uint32_t), void* ctx);
/* Disarm the gate, stop the backend, wait for an admitted pull to leave. After it returns the pull is
 * never entered again (any return value). true = the backend is quiescent (stop confirmed, or the
 * bounded settle check saw no callback); false = QUARANTINED: callbacks may still enter the gate, so
 * the device can be neither restarted nor freed. Idempotent. */
bool audio_device_stop_and_drain(audio_device* device);
/* stop_and_drain, then uninit and free. RETURN_SUCCESS, or AUDIO_PLAYING_EXCEPTION when quarantined:
 * the device block is intentionally kept (still counted in AUDIO) rather than freed under a callback. */
abyssal_engine_status audio_device_close(audio_device* device);

/* Open-time name snapshot; events are sticky for this device's lifetime. */
const char* audio_device_name(const audio_device* device);
/* Name of the OS audio API the device runs on ("WASAPI", "AAudio", "Null"...); "" for NULL. */
const char* audio_device_driver(const audio_device* device);
uint32_t audio_device_events(const audio_device* device);

#endif
