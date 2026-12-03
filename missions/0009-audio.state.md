# Mission 0009 - Audio: state (dev-leader-opus)

Branch `agent/dev-leader-opus/audio-1` (engine repo, from `agent/claude/audio-1` @ 83246b7); same-named branches in
`platform/android` (from main 0ba5632), `apps/00_Abyssal_Engine_Demo` (from main 432aaae) and `launcher` (from main
738175f, gate only, untouched). Worktrees under `<workspace>/.worktrees/opus-audio-1/` (layout mirrors the workspace).

## Step 0 - baseline gate (83246b7, before any change)

`GATE_UBSAN=1 GATE_HARDENING=1 GATE_REQUIRE_GPU=1 GATE_LAUNCHER=1 engine/tst/run_gate.sh`:

```
cmake-debug      PASS 49s  warnings=0; ctest total=63 passed=63 failed=0 skipped=0; validation unexpected=0 (all=42)
cmake-release    PASS 53s  warnings=0; ctest total=63 passed=63 failed=0 skipped=0; validation unexpected=0 (all=40)
make-debug       PASS 33s  warnings=0; unit_tests rc=0, pass lines=43, skipped=0; validation lines=0
make-release     PASS 35s  warnings=0; unit_tests rc=0, pass lines=43, skipped=0; validation lines=0
checks           PASS 11s  check_glfw_free OK, check_frame_alloc OK, validation filter self-test OK, msys2_env copies OK (apps/01 SKIP: not in the worktree layout)
ubsan            PASS 64s  warnings=0; ctest total=63 passed=63 ...
cmake-hardening  PASS 64s  warnings=0; ctest total=63 passed=63 ...
make-hardening   PASS 37s  warnings=0; unit_tests rc=0, pass lines=43 ...
launcher         PASS  6s  warnings=0; check rc=0
GATE: PASS (9 lanes)
```

Machine facts checked before promising anything:
- Audio output: OpenAL Soft enumerates `OpenAL Soft on Haut-parleurs (Cirrus Logic XU (with APO Extensions))`,
  `alcOpenDevice(NULL)` succeeds, `ALC_FREQUENCY` 48000 (probe program, scratch dir). A playback demo is possible.
- Race tooling: UCRT64 gcc 16.2 has no `libtsan` / `libasan` (`-fsanitize=thread|address`: `cannot find -ltsan|-lasan`).
  CLANG64 clang 23.1.6: `-fsanitize=thread` is "unsupported for target x86_64-w64-windows-gnu"; `-fsanitize=address`
  links and runs. No valgrind, no Dr. Memory, no WSL. => No data-race detector exists on this machine; ASan (CLANG64)
  is usable out of the gate for use-after-free evidence.

## Spec (written before implementation)

### S1. Ownership split
- **Engine** (`engine/src`): a pure software mixer, no device, no thread, no clock, no file IO. Public API in the new
  domain header `api/engine/audio.h` (included by `engine.h`). Owner side (engine thread): `core/engine_audio.{c,h}`.
  Render side (any one host thread): `audio/audio_mixer.{c,h}` - a file that includes no engine state, calls no
  allocator and takes no lock (checked by `check_frame_alloc.sh`).
- **Host** (`platform/glfw`, `platform/android`): opens the device, runs the stream (thread / device callback),
  calls `abyssal_engine_audio_render`. GLFW: OpenAL (already a project dependency). Android: AAudio (NDK, minSdk 33
  >= 26), source only.

### S2. Public API (`api/engine/audio.h`, engine API **v16, additive**)
```c
typedef struct abyssal_engine_voice { uint64_t id; } abyssal_engine_voice;      /* slot (low 32) + generation (high 32, never 0) */
typedef struct abyssal_engine_audio_stream abyssal_engine_audio_stream;       /* opaque render side */

#define ABYSSAL_AUDIO_CHANNELS            2u       /* output: interleaved stereo S16, left first */
#define ABYSSAL_AUDIO_MIN_SAMPLE_RATE  8000u
#define ABYSSAL_AUDIO_MAX_SAMPLE_RATE 192000u
#define ABYSSAL_AUDIO_MAX_VOICES        256u
#define ABYSSAL_AUDIO_MAX_VOLUME        4.0f       /* voice and master gain range [0, 4] */
#define ABYSSAL_AUDIO_MIN_PITCH       0.125f
#define ABYSSAL_AUDIO_MAX_PITCH         8.0f

typedef struct abyssal_engine_audio_desc {   /* input, frozen 16 bytes (_Static_assert) */
	uint32_t sample_rate;   /* output Hz, 0 = 48000 (tuning), else [MIN, MAX] */
	uint32_t max_voices;    /* voices mixed at once, 0 = 32 (tuning), else [1, MAX_VOICES] */
	uint32_t reserved[2];   /* 0 */
} abyssal_engine_audio_desc;

typedef struct abyssal_engine_play_desc {    /* input, frozen 16 bytes */
	float volume;       /* [0, MAX_VOLUME], 1 = unity */
	float pan;          /* [-1, 1], 0 = centre */
	float pitch;        /* [MIN_PITCH, MAX_PITCH], 1 = original speed */
	uint8_t loop;       /* 1 = loop until stopped */
	uint8_t paused;     /* 1 = start paused */
	uint8_t priority;   /* stealing: a higher value is kept */
	uint8_t reserved;   /* 0 */
} abyssal_engine_play_desc;

typedef enum abyssal_engine_voice_state { ABYSSAL_VOICE_STOPPED = 0, ABYSSAL_VOICE_PLAYING, ABYSSAL_VOICE_PAUSED } abyssal_engine_voice_state;

typedef struct abyssal_engine_audio_stats {  /* engine-filled: size-negotiated (stats_size), v16 snapshot = its size */
	uint32_t sample_rate;       /* 0 = audio not open (every other field 0) */
	uint32_t max_voices;
	uint32_t active_voices;     /* playing or paused, owner view */
	uint32_t pending_voices;    /* stopped / ended voices waiting for the render acknowledgement */
	uint64_t voices_started;
	uint64_t voices_ended;      /* natural end of a one-shot, seen by the owner */
	uint64_t voices_stopped;    /* stop / stop_all / close */
	uint64_t voices_stolen;
	uint64_t plays_refused;     /* no voice available (AUDIO_PLAYING_EXCEPTION) */
	uint64_t render_calls;      /* render side (relaxed atomics) */
	uint64_t frames_rendered;
	uint64_t clipped_samples;   /* output samples saturated to [-32768, 32767] */
} abyssal_engine_audio_stats;

void abyssal_engine_play_desc_init(abyssal_engine_play_desc* desc);   /* volume 1, pan 0, pitch 1, rest 0 */
abyssal_engine_status abyssal_engine_audio_open(abyssal_engine* engine, const abyssal_engine_audio_desc* desc /* NULL = defaults */,
                                                abyssal_engine_audio_stream** stream /* may be NULL */);
abyssal_engine_status abyssal_engine_audio_close(abyssal_engine* engine);
abyssal_engine_status abyssal_engine_audio_render(abyssal_engine_audio_stream* stream, int16_t* out, uint32_t frame_count);
abyssal_engine_status abyssal_engine_audio_play(abyssal_engine* engine, abyssal_engine_asset asset,
                                                const abyssal_engine_play_desc* desc /* NULL = defaults */,
                                                abyssal_engine_voice* voice /* may be NULL: fire and forget */);
abyssal_engine_status abyssal_engine_audio_stop(abyssal_engine* engine, abyssal_engine_voice voice);
abyssal_engine_status abyssal_engine_audio_stop_all(abyssal_engine* engine);
abyssal_engine_status abyssal_engine_audio_pause(abyssal_engine* engine, abyssal_engine_voice voice);
abyssal_engine_status abyssal_engine_audio_resume(abyssal_engine* engine, abyssal_engine_voice voice);
abyssal_engine_status abyssal_engine_audio_set_volume(abyssal_engine* engine, abyssal_engine_voice voice, float volume);
abyssal_engine_status abyssal_engine_audio_set_pan(abyssal_engine* engine, abyssal_engine_voice voice, float pan);
abyssal_engine_status abyssal_engine_audio_set_pitch(abyssal_engine* engine, abyssal_engine_voice voice, float pitch);
abyssal_engine_status abyssal_engine_audio_set_master_volume(abyssal_engine* engine, float volume);
abyssal_engine_status abyssal_engine_audio_voice_state(abyssal_engine* engine, abyssal_engine_voice voice,
                                                       abyssal_engine_voice_state* state);
abyssal_engine_status abyssal_engine_audio_get_stats(abyssal_engine* engine, abyssal_engine_audio_stats* stats, uint32_t stats_size);
```
Errors (existing vocabulary only, no new status): `NULL_POINTER_EXCEPTION`, `ENGINE_STATE_EXCEPTION` (destroyed engine;
audio not open; open twice; open inside an acquired frame), `ENGINE_THREAD_EXCEPTION`, `INVALID_PARAMETER_EXCEPTION`
(desc ranges, NaN, reserved != 0, stats_size), `RESOURCE_INVALID_HANDLE_EXCEPTION` (asset not referenced / voice not
live), `RESOURCE_TYPE_EXCEPTION` (asset not AUDIO), `RESOURCE_REFCOUNT_EXCEPTION` (asset count overflow),
`MEMORY_BUDGET_EXCEEDED_EXCEPTION` / `MEMORY_ALLOCATION_EXCEPTION` (open only), and the existing
`AUDIO_PLAYING_EXCEPTION` ("Failed to play an audio") when no voice is available (every voice busy with a higher
priority, or the render side stalled with every slot waiting for its acknowledgement). `AUDIO_INIT_EXCEPTION` stays in
the table (enum values are frozen) and is used by the platform backends only for a stream thread that cannot start.

Stale voice handles: `stop` on a well-formed handle whose voice already ended returns `RETURN_SUCCESS` (idempotent: a
one-shot may end at any time); `pause` / `resume` / `set_*` return `RESOURCE_INVALID_HANDLE_EXCEPTION`;
`voice_state` returns `RETURN_SUCCESS` with `ABYSSAL_VOICE_STOPPED`. A handle with generation 0 or a slot out of range
is `RESOURCE_INVALID_HANDLE_EXCEPTION` everywhere.

### S3. Threading model and memory ordering (option (a), per-slot lock-free mailboxes)
Two roles: the **owner** (engine thread: every function except render) and the **renderer** (at most one thread at a
time calls `abyssal_engine_audio_render`; the host guarantees it, e.g. the device thread or callback; option (b) - the
host pumps render on the engine thread - is the same function and stays valid). No lock anywhere, no allocation in
render, no syscall in render.

Instead of one command FIFO, each voice slot is a mailbox (no queue that can fill up; setters coalesce, which is what
volume fades want). Slot count = 2 x max_voices: max_voices voices may be live, the other half absorbs voices stopped
or stolen whose acknowledgement is pending (so stealing never waits for the renderer).

Per slot `i`, shared fields (C11 `<stdatomic.h>`, all lock-free 32/64-bit, asserted with `ATOMIC_*_LOCK_FREE == 2`):
- `play_gen` (u32): owner publishes a new voice: writes the plain fields (PCM pointer, frames, channels, loop), the
  parameter atomics (relaxed), then `store(play_gen, g, release)`. Renderer: `load(play_gen, acquire)`; when it differs
  from its private `gen`, it adopts the voice (reads the plain fields, position 0).
- `stop_gen` (u32): owner `store(stop_gen, g, release)`; renderer `load(acquire)` == its gen -> voice off.
- `done_gen` (u32): renderer `store(done_gen, g, release)` AFTER its last read of that voice's PCM (natural end, stop,
  or a voice stopped before it was ever adopted). Owner `load(done_gen, acquire)` == g -> releases the asset reference
  (which may free the PCM) and the slot becomes FREE.
- `gains` (u64 = left Q16 | right Q16 << 32, one atomic so the pair never tears), `step` (u64, 32.32 fixed point),
  `paused` (u32): relaxed; latest value wins, read once per render call.
- master gain (u32 Q16): relaxed.
Plain slot fields are written by the owner only while the slot is FREE (its previous voice acknowledged by
`done_gen`), and read by the renderer only between its acquire of `play_gen == g` and its release of
`done_gen = g`: no plain field is ever accessed concurrently (happens-before through the release/acquire pairs).
The renderer's private voice state (position, cached PCM pointer) is touched only by the renderer. Render-side
counters (render_calls, frames_rendered, clipped) are single-writer relaxed atomics read by the owner for stats.
`open` / `close`: the host must not call render before open returns the stream nor after it calls close / destroy
(the host's thread start / join gives the happens-before; documented as a precondition).

Reclaim (owner): every audio call and every `frame_begin` scans the slots (O(2 x max_voices), no allocation) and
turns acknowledged slots FREE (asset reference released). Until then an ended voice keeps its asset alive.

### S4. Voice model, stealing
- `play` validates and pins the asset (`engine_assets_audio` + `engine_assets_retain`: no allocation), takes a FREE
  slot, publishes it. `voice` may be NULL (fire and forget). A one-shot ends by itself at its last frame.
- Live voices (playing + paused) <= max_voices. When full: victim = live voice with the LOWEST priority that is
  <= the new voice's priority, ties -> the OLDEST started; the victim is stopped (stats.voices_stolen) and the new voice
  takes a free slot. No victim (all live voices have a higher priority) or no FREE slot (renderer stalled) ->
  `AUDIO_PLAYING_EXCEPTION`, `*voice = {0}`, stats.plays_refused++, nothing changed.
- pause / resume: a flag (the position is kept). stop: stop_gen; the handle is invalid at once for the owner.

### S5. Sample format, rate conversion, gains, mix
- Output: interleaved stereo S16 at desc.sample_rate. Input: the asset PCM (S16, 1 or 2 channels, any rate).
- Step = asset_rate / output_rate x pitch, computed in double on the owner thread, stored as 32.32 fixed point.
  **Linear interpolation** between frame k and k+1 with a 16-bit fraction (integer arithmetic): nearest gives audible
  aliasing / zipper for pitch changes, linear is cheap and deterministic. At the last frame the "next" frame is frame
  0 for a loop and the last frame itself otherwise. Step 1.0 with fraction 0 reproduces the input bit-exactly.
- Loop wrap: position -= frames (fixed point) when it passes the end, the fraction is kept (no click, no drift).
- Gains in Q16 integers, computed on the owner thread: mono source -> constant-power pan
  `gl = sqrt((1-pan)/2), gr = sqrt((1+pan)/2)` (centre = 0.7071 each: equal loudness across the field); stereo source ->
  balance `pan <= 0: (1, 1+pan)`, `pan >= 0: (1-pan, 1)` (centre = unity, no -3 dB on stereo music). Then x volume.
  sqrt is correctly rounded in IEEE 754: gains are identical on every platform.
- The whole render path is integer: deterministic bit-exact output across -O0/-O3/UBSan/hardening (golden tests).
  Per chunk of at most 256 frames: int32 accumulator on the stack (2 KiB, no heap), each voice adds
  `(sample x gain) >> 16` (product in int64), then `(acc x master) >> 16` in int64 and **saturation** to int16
  (counted in clipped_samples).

### S6. Asset lifetime (pinning) - unload while playing
Each voice holds one asset reference from play until its slot is reclaimed (after the renderer's acknowledgement).
So: `release_asset` by the application does not stop its voices (the reference model of the asset layer: a holder
keeps it alive); `unload_unused_assets` / the cache limit / budget eviction never evict an asset that a voice plays;
the PCM is freed only after the renderer published `done_gen` for every voice that read it. The render path therefore
never reads freed PCM. To cut a sound, the application stops it (or `stop_all`). `close` (and `abyssal_engine_destroy`,
which closes the audio before the asset layer) releases every voice reference. Deviation from claude's "(stop voice)":
pinning instead of stop-on-unload, argued above (no surprise cut, no new unload hook in the asset layer, the render path
is safe by construction).

### S7. Memory accounting
`open` makes ONE allocation through the engine allocator in `ABYSSAL_MEMORY_AUDIO` (refusable by the CONTROLLED budget,
with the refusal sequence and reclaimers like any creation): the stream (renderer state), the owner slot table and the
shared atomics, 64-byte aligned. `close` frees it: AUDIO returns to its pre-open value (0 without audio assets).
`play`, setters, `stop`, reclaim and `render` allocate nothing (proved by `--wrap=malloc` counting and by a counting
host allocator). The voice table is fixed at open (deviation from CONVENTIONS 7.8 "tables grow on demand", asked by the
contract: the real-time render path cannot follow a moving table without locks or deferred reclamation; max_voices is a
CPU bound of the audio thread, not a capacity guess). Defaults (48000 Hz, 32 voices) live in `engine_tuning`.

### S8. Configuration and API version
- No field added to `abyssal_engine_config` (frozen 208 bytes, no size argument): audio parameters are given to
  `abyssal_engine_audio_open` by the host, which knows the device rate. Consequence: `app.init` (called inside
  `abyssal_engine_create`) runs before the host opens audio -> applications start sounds from `update` (documented).
- **Stay v16**: only new functions and new types; no existing signature, struct or enum value changes; a v16 binary
  keeps linking and running. A bump would only refuse every existing binary (`api_version` must match exactly) for no
  compatibility gain, and the contract makes a bump a user decision. Inputs `audio_desc` / `play_desc` are frozen with
  `_Static_assert` (16 bytes) and carry reserved fields; the one engine-filled struct, `audio_stats`, takes `stats_size`
  (rule 8.20; plain link name: a new function has no stale object to break, so no `_v16` alias is needed).

### S9. Platform backend interface
GLFW (`platform/glfw/src/audio/glfw_audio.{c,h}`, public in `platform_glfw.h`):
```c
typedef struct abyssal_platform_glfw_audio abyssal_platform_glfw_audio;
typedef struct abyssal_platform_glfw_audio_config { uint32_t sample_rate; uint32_t max_voices; uint32_t buffer_frames;
                                                    uint32_t buffer_count; int silent; } abyssal_platform_glfw_audio_config;
typedef struct abyssal_platform_glfw_audio_stats { int device_open; char device_name[256]; uint32_t sample_rate;
	uint64_t buffers_queued; uint64_t buffers_processed; uint64_t underruns; uint64_t frames_rendered; } ...;
void abyssal_platform_glfw_audio_config_init(abyssal_platform_glfw_audio_config* config);
abyssal_engine_status abyssal_platform_glfw_audio_start(abyssal_engine* engine, const abyssal_platform_glfw_audio_config* config,
                                                        abyssal_platform_glfw_audio** out);
void abyssal_platform_glfw_audio_stop(abyssal_platform_glfw_audio* audio);
void abyssal_platform_glfw_audio_get_stats(const abyssal_platform_glfw_audio* audio, abyssal_platform_glfw_audio_stats* stats);
```
`start` opens the engine mixer, then the default OpenAL device + context + one source + N buffers, and starts one
stream thread (refill processed buffers with `abyssal_engine_audio_render`, restart the source after an underrun).
No device (or `silent`, or `--no-audio`): one log line `Audio: no output device (...): running silent`, a null stream
thread renders in real time into a scratch buffer and discards it (voices progress and end as with a device; no device
call; output silent). Returns RETURN_SUCCESS in both cases; the engine and the app never see the difference.
`stop` (engine thread, before `abyssal_engine_destroy`): joins the thread, closes the device; the engine mixer stays
open until destroy (so `app.shutdown` can still call the audio API). `run_app` starts audio after create (option
`--no-audio`), stops it after the loop, prints the backend stats with `--stats`.
Android (`platform/android/src/android_audio.{c,h}`): AAudio stream (I16, stereo, low latency, data callback calling
`abyssal_engine_audio_render`), the engine mixer opened at the stream's actual rate; start after engine create,
stop + close before destroy; open failure -> log + silent (no mixer pump: voices are refused once full, documented).
Unbuildable here (no NDK): unverified.

### S10. Removal of the legacy module
`engine/src/audio/audio_engine.{c,h}` and the OpenAL link of the ENGINE (CMake `ABYSSAL_AUDIO` keeps vorbis only,
Makefile `PKGCLIBS`/cflags, `.pc` `Requires.private`), the legacy OpenAL test programs of `engine/tst` that only exist to
exercise OpenAL (`006_test_openal.cpp`, `al.c`, `al_vorbis.c`, Makefile target `al.exe`) - separate `refactor:` commit
before the new code. platform/glfw keeps OpenAL (its own backend).

### S11. Tests (headless, no device)
- `061_test_audio_mixer.c` (render side alone, synthetic PCM): golden PCM for mono / stereo, volume, both pan laws,
  loop wrap-around, saturation + clipped counter, pause/resume, stop, rate conversion (2:1, 1:2, 44100->48000 checks),
  master volume, determinism.
- `062_test_audio.c` (engine API on the fake renderer, a raw test codec instead of Ogg so the PCM is exact, `--wrap`
  malloc): open/close argument checks, handle staleness, voice stealing (priority, oldest), refusals, unload while
  playing (release + unload_unused_assets while a voice plays: asset stays; a poisoning allocator proves no freed read),
  OOM injection on open (allocator failing, budget refusal; nothing kept), zero allocation on play/setters/render,
  AUDIO accounting back to its pre-open value at close and destroy, size negotiation of audio_stats, threaded stress
  (pthread renderer vs owner issuing commands; invariants checked; in every gate lane incl. UBSan / hardening).
- `060` canary extended to `abyssal_engine_audio_stats`; `032` C++ header test covers the new header via `engine.h`.
- `check_frame_alloc.sh`: `src/audio/*.c` added to the no-libc-allocator rule; new rule: `audio/audio_mixer.c` calls no
  allocator hook and no lock / thread / sleep primitive.

## Progress
- [x] Step 0 baseline (9c72fd6)
- [x] Spec (9c72fd6, before any code)
- [x] Legacy removal + build files (424f29b, separate `refactor:` commit: -1009 lines, no OpenAL in the engine build)
- [x] Mixer + API (3de6c63) + docs (f3542e8: engine-contract §8.21, architecture, CONVENTIONS, READMEs)
- [x] Tests (bfefeda: 061 mixer golden PCM, 062 API / stealing / unload-while-playing / OOM / zero alloc / threaded
      stress, 060 canary for audio_stats, check_frame_alloc rule 7)
- [x] GLFW backend (senior a73ae87..2cd2247, review fixes 7215551) + run on this machine
- [x] Android backend, SOURCE ONLY (platform/android `agent/dev-leader-opus/audio-1`: 48374a6, 951336c junior; 742a776,
      cd654ea Opus fixes; syntax-checked against an AAudio stub, never built with the NDK nor run)
- [x] Demo apps/00 (`agent/dev-leader-opus/audio-1` 750f2b0)
- [x] Final gate

## Final gate (f3542e8, `GATE_UBSAN=1 GATE_HARDENING=1 GATE_REQUIRE_GPU=1 GATE_LAUNCHER=1 engine/tst/run_gate.sh`)

```
cmake-debug      PASS 59s  warnings=0; ctest total=66 passed=66 failed=0 skipped=0; validation unexpected=0 (all=40)
cmake-release    PASS 57s  warnings=0; ctest total=66 passed=66 failed=0 skipped=0; validation unexpected=0 (all=42)
make-debug       PASS 32s  warnings=0; unit_tests rc=0, pass lines=45, skipped=0; validation lines=0
make-release     PASS 33s  warnings=0; unit_tests rc=0, pass lines=45, skipped=0; validation lines=0
checks           PASS 10s  check_glfw_free OK, check_frame_alloc OK, validation filter self-test OK, msys2_env copies OK (apps/01 SKIP)
ubsan            PASS 59s  warnings=0; ctest total=66 passed=66 ...
cmake-hardening  PASS 68s  warnings=0; ctest total=66 passed=66 ...
make-hardening   PASS 33s  warnings=0; unit_tests rc=0, pass lines=45 ...
launcher         PASS  4s  warnings=0; check rc=0
GATE: PASS (9 lanes)
```
ctest 63 -> 66: +abyssal_engine_audio_mixer_tests (061), +abyssal_engine_audio_tests (062),
+abyssal_platform_glfw_audio_tests (glfw 061); minus none (the legacy OpenAL programs were Makefile-only / unregistered).
Makefile unit_tests pass lines 43 -> 45.

## Evidence
- Golden PCM (061): every case bit-exact; mixed scenario hash `dfefc34fae434a47`, 158 clipped samples, identical at
  -O0, -O3 -DNDEBUG, every gate lane and CLANG64 ASan+UBSan.
- 062: golden renders through the API (pan laws 707/1414/2121, balance, 24000->48000 midpoints, pitch 0.5 / 2,
  pause keeps position, volume x master), stale handles, desc ranges, stealing (priority, then age; refusal when
  every live voice has a higher priority or the renderer has not acknowledged), unload while playing with an
  allocator that poisons released blocks (PCM pinned until acknowledged, never a poison sample, AUDIO drops after),
  OOM on open and AUDIO budget refusal (nothing kept, failure names AUDIO), zero allocation over 50 rounds of
  play / setters / stop / render / frame (`--wrap` malloc 0 calls, host allocator 0 calls), audio_stats size negotiation,
  two-thread stress 40000 ops (~5000 voices, ~700 renders, invariants and counters consistent).
- CLANG64 ASan + UBSan build of 061 and 062 (outside the gate): all pass, no report.
- Race tooling: no TSan on Windows (gcc: no libtsan; clang: unsupported target), no valgrind / Dr. Memory / WSL.
  The protocol is checked by the stress test (behavioural) and by review; not by a race detector.
- check_frame_alloc rule 7 negative control: a `nanosleep` injected into audio_mixer.c makes the check FAIL.
- Doxygen (scratch run, same Doxyfiles): engine 46 -> 42 warnings (the 4 went with the legacy module), platform/glfw
  60 -> 60, platform/android 1 (none in android_audio.*): 0 new warning.
- Demo (apps/00, scratch install prefix, never /usr/local): `--max-frames 25000` ->
  `Audio: device=1 name="OpenAL Soft on Haut-parleurs (Cirrus Logic XU (with APO Extensions))" rate=48000 buffers
  processed=105 underruns=0`, `voices started=2 ended=1 ... frames=111616 clipped=0`; `--no-audio` -> `Audio: no output
  device (silent mode): running silent`, `frames=107520`, same scene hash `f3924c1cd63895fb`. Audibility itself was
  not checked by a human.

## Deviations from claude's starting position
- Asset unload while playing: the voice PINS the asset (one reference) instead of being stopped by the unload; the
  application's release never cuts a sound and the PCM is freed after the render side acknowledged (S6).
- Fixed voice table at open (CONVENTIONS 7.8 "grow on demand" exception): a real-time render thread cannot follow a
  table that grows; one AUDIO allocation, refusable by budgets (S7).
- No `abyssal_engine_config` field: config is frozen without a size argument; the host passes rate / voices to
  `audio_open`. Consequence: `app.init` runs before the mixer is open, sounds start from `update` (S8).
- Android silent path: the mixer is opened but nothing renders it (no pump thread), so voices never end there.
