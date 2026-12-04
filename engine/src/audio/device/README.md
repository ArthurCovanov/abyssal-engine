# Device adapter and vendor pin

`vendor/miniaudio.h` and `vendor/LICENSE` are from [miniaudio 0.11.26](https://github.com/mackron/miniaudio/tree/0.11.26), dual-licensed MIT No Attribution or Unlicense. The upstream header SHA-256 is `6b376c7fbb1352ba1e0e432ab66069b335ea9405e45cb6c30b97ef0f3c9c3e0e`; the unmodified license SHA-256 is `457f1b500e0adf6bc059edddfa78a2f62012e7c3bb43476c20e0bd23b25ba0eb`.

Local changes to the header:

- Roll back partially initialized null backend events and semaphore; close the common stop event if backend init fails.
- Share the common device cleanup between normal uninit and errors after backend init but before the generic worker exists. Normal uninit checks the state and joins the worker; neither operation is appropriate during this partial init.
- Unwind context log and native API initialization on failure; release the WASAPI AVRT module if the command-thread setup fails.
- Give the upstream atomic fallback lock internal linkage; it was the only external `ma_*` symbol in the UCRT64 object despite `MA_API static`.

## Ownership and real-time boundary

The owner reserves one AUDIO allocation: adapter plus a 16 KiB null / 256 KiB system arena. Miniaudio allocation callbacks use that bounded, mutex-protected arena. They never enter engine accounting, even when a worker frees its thread bootstrap or allocates during reroute. Arena exhaustion fails open (including allocation failures miniaudio might otherwise ignore); there is no spill into libc. Native services and driver allocations are not part of this reservation. Those services allocate independently of miniaudio's hooks.

The PCM callback only admits one pull via a lock-free atomic, invokes it, and clears the in-flight bit. Miniaudio pre-silences refused buffers. Owner stop disarms before calling the backend and observes completion before releasing the pull context. It can block and must never run from the pull. These guarantees do not extend to miniaudio's device internals: WASAPI waits on device events; the clocked null backend uses timers/events; converters and OS services may run outside the mixer. UCRT64 observations during 200 ms of steady null and WASAPI playback showed no miniaudio allocator-hook calls; both had worker frees during open. This is not a universal real-time guarantee.

System open tries compiled physical backends in miniaudio priority order, never null; the selected backend is not switched in flight. Library reroutes within that backend remain enabled. The name is an open-time snapshot and the rate is the application callback rate, not necessarily the physical endpoint's rate. Events are sticky, advisory bits: an unexpected `stopped` or interruption when armed sets loss, `rerouted` sets reroute, so a transient stop followed by a successful reroute can set both. Owner stop does not set loss. WASAPI implements default-endpoint notifications and can rebuild the stream; AAudio queues a job to reopen/reconfigure the stream, potentially allocating against the arena. Backends differ in what notifications they report; absence of a bit is not proof of device presence. Physical hot-plug behavior and Linux are unverified here; Android (AAudio) was exercised on one phone by `platform/android/tst/run_device_tests.sh` (no hot-plug).

## Unconfirmed stop: bounded settle, then quarantine

`stop_and_drain` treats a failed `ma_device_stop`, and an AAudio stream already `DISCONNECTED` (miniaudio returns success there without stopping), as NOT drained. The gate still keeps the pull out. The callback counts entries/exits; the device is considered quiescent only when no callback is running and none entered during 2 periods + 10 ms, checked at most 10 times. Otherwise it is quarantined: LOST event, restart refused, close returns `AUDIO_PLAYING_EXCEPTION` and keeps the block (never `ma_device_uninit` or free under a possible callback). `AUDIO_DEVICE_BACKEND_STOP` is a compile-time seam replaced only by `tst/066_test_audio_device_faults.c`, which #includes this file.
