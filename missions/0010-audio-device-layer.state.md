# Mission 0010 — implementation record

Owner: claude. Started by dev-leader-astra (branch `agent/dev-leader-astra/audio-layer-1`, stopped on HTTP 429
after the spec and the first implementation commits); relayed to **dev-leader-opus** (`mission-resume`), branch
`agent/dev-leader-opus/audio-layer-2` (engine repo) and `agent/dev-leader-opus/audio-layer-2` (platform/android repo).

## Device spec (Astra, before engine implementation)

Base df0b06f; A in progress, B scratch only, C proposal pending approval. Engine graph report points to core/engine_audio, audio/audio_mixer and 061/062. Existing generation/acknowledgment protocol is unchanged. Baseline attempted on the unchanged branch; the independent launcher checkout is absent from a plain engine worktree. Stage a disposable launcher archive there for complete comparisons, never switch the workspace checkouts.

Manual open/render retains v16 exactly: host is the sole consumer, including silent hosts; pump N stereo frames to a discard buffer to advance by exactly N, never synthesize time inside the engine. Device open does not secretly fall back to manual or null; host chooses explicitly. Owner uses audio_open_device(engine, frozen desc or NULL, backend id), no stream escapes. Backend 0 manual, 1 system, 2 explicitly clocked test null. Device info uses trailing uint32_t size and the v16 zero-tail/prefix convention, returning selection, actual client rate, physical-device presence and bounded UTF-8 name; frozen descriptors unchanged. Host may close/reopen; device suspend/resume should retain the mixer. No 3D or quality code.

Private audio_device_open(memory,backend,rate,&device,&actual) negotiates stereo S16 without a mixer; owner allocates mixer at actual callback rate, then audio_device_start(device,pull,stream). Backend publishes immutable pull/context before starting. Only one library thread calls render; exclusively owner control outside acquired frames. stop_and_drain disarms, waits for admitted pulls to exit, closes device before releasing slots, pins, mixer or allocator. Roll back in reverse order including failed start. No application synchronization precondition for owned close/destroy. Library callbacks must not race non-thread-safe engine accounting: reserve on owner, use private bounded allocation storage for worker activity or defer worker frees, never call engine allocator from workers. Document library timing/reroute outside our render guarantee. No backend switch in flight.

Single device translation unit plus pinned miniaudio 0.11.26 header/license in engine/src/audio/device, static library API linkage, disabled high-level/decoder subsystems. Add source to engine CMake, engine Makefile and independent Android CMake. Test refusal, rollback, draining, overlap, silent advancement and accounting; keep 061/062 intact. Migrate GLFW then remove OpenAL only after real demo; Android source only. Gate at end. Astra owns ABI/core/build/docs; Sol private adapter + 063; Gemini rule 7 + 064; platform and Android migration delegated separately. No app/launcher UX or Steam code in this mission.

## Relay to Opus: reused vs redone

| Item | Source | Decision |
|---|---|---|
| e3d2f5b spec, abe6409 + c4af16d miniaudio adapter + 063 (Sol), 7c29fa0 + 3ea68d6 GLFW switch and OpenAL removal (Sol), a6bbb3b + ec7a563 064 / rule 7 (Gemini, Astra) | Astra branch, all sub-branches merged (`git branch --merged`) | **Reused** unchanged (no history rewrite). |
| Astra's UNCOMMITTED work in `.worktrees/audio-layer-1`: public device API (`audio.h`, `engine.c`, `engine_abi.h`, `engine_audio.{c,h}`), build lists (CMake, Makefile_engine/tests), 064 rewrite, rule 7 compiled-closure check (`check_audio_render.sh`), 065 draft | `git diff` copied into the Opus worktree (Astra's worktree untouched) | **Reused** and committed in 134b004 / 607bdf6, with fixes: engine style (tabs, bilingual comments), full Doxygen on the new API, ctest names `abyssal_engine_audio_{device,stress,owned}_tests`, 065 rewritten for the contract's test list. Note: Astra's committed branch did **not build** (7c29fa0 calls `abyssal_engine_audio_open_device`, which only existed in the uncommitted diff; `audio_device.c` was not in the engine build lists). |
| `engine/tst/run_audio_stress.sh` (Gemini) | committed in a6bbb3b | **Removed** (hard-coded scratch paths of another profile, duplicated the gate). |
| Rule 7 source-grep version of a6bbb3b (wrote a probe file into `src/audio/` at each run) | committed | **Replaced** by Astra's uncommitted nm-based check plus Opus's callback body checks (607bdf6). |
| platform/android `443101f` (Sol: remove `android_audio.*`, add `audio_device.c`) | Astra's android branch, not merged anywhere | **Reused** as the base of the Opus android branch. |
| Part B, Part C, demo, Android build/run, docs | not started | **Done by Opus** (below). Part B delegated once to dev-senior-nemotron: its license/file inventory was reused, its build attempt failed on an environment problem (`cc1` could not load `libz-1.dll`: UCRT64 `bin` not on PATH), so Opus rebuilt and measured the spike itself. |

## Part A status (as of the final commit)

| Contract item | Status | Evidence |
|---|---|---|
| 1. Private seam `open / start / stop_and_drain / close`, open negotiates without callbacks, mixer at actual rate, drain guarantee | done | `audio/device/audio_device.h`; 063 (pull parked in flight blocks the drain), 065, Android test |
| 1. Manual sink first-class, exact N frames incl. silent | done | v16 `audio_open` + `render` unchanged; 065 (37+64+1 = 102 frames, no voice) |
| 1. One coherent silent behaviour | done | engine never synthesises time; silent hosts pump `render` (GLFW discard worker); Android bridge not wired (no silent path exists there any more) |
| 2. miniaudio vendored, one TU, `MA_NO_*`, notice kept | done (Sol) | `audio/device/vendor/{miniaudio.h,LICENSE}`, README with hashes and **local patches** (deviation: the header is patched, see below) |
| 2. Allocations through the engine AUDIO category, refusal, no leak, accounting to 0 | done | adapter + bounded arena = one AUDIO allocation; 063 (budget refusal, host-allocator failure, accounting 0), 065 (CONTROLLED budget refusal through the public API) |
| 2. Report miniaudio steady-state allocation / locks / syscalls | done | `audio/device/README.md`, engine-contract §8.22 "Real-time boundary": documented exception |
| 3. Additive API, size negotiation, capability query, device name bounded, events | done | `abyssal_engine_audio_open_device`, `_device_suspend/_resume`, `_get_device_info` (308 bytes, `name[256]`, `driver[32]`, `backend_mask`, sticky `events`); 060 covers the new getter; v16 kept |
| 4. GLFW on the engine device, OpenAL link removed, `glfw_audio.{c,h}` + tests deleted, `--no-audio` | done (Sol) | 7c29fa0, 3ea68d6; demo below. Ordering deviation: Astra's team removed OpenAL **before** the real-device demo; the demo now passes, so the outcome stands |
| 4. Android: miniaudio replaces `android_audio.c`, CMake source list | done, **and verified on a phone** (user update: NDK installed) | android `443101f` (Sol) + `0b814cc` (Opus) |
| 5. 061 / 062 unchanged and passing | done | untouched files; full gate below |
| 5. Tests: manual sink N frames, null smoke, budget refusal, rollback, threaded drain, destroy order, accounting 0 | done | 063, 065 (+ 064 PCM release stress) |
| 5. Rule 7 hardening + committed self-test | done | `tst/check_audio_render.sh` (mixer compiled alone with `-O0 -fno-builtin`: undefined symbols must be exactly `{memset}`, every helper/syscall/lock/hook shows up; split-line `nanosleep` negative control) + `check_frame_alloc.sh` body check of `device_data` and `device_pull` with its own negative control |
| Review cycle 1: unconfirmed backend stop (failed `ma_device_stop`, AAudio DISCONNECTED) | done (465c55f) | bounded settle check then quarantine (block kept, `AUDIO_PLAYING_EXCEPTION`), engine-contract §8.22 "Quarantine"; test 066 via a compile-time seam replaced only in its own TU |
| 5. Threaded stress proves overlap and frees PCM while rendering | done | 064: two looping voices, renderer thread running, asset1 released + evicted while voice 2 renders, poisoning allocator, accounting drops by the PCM size, 16 more renders, no poison read |
| 5. No new Doxygen warnings | done | engine Doxyfile: 43 warnings (baseline 43 at main), none from the new API |
| 6. Real-device demo | done | below |

### Real-device demo (apps/00, this PC)

Built from a detached worktree of `apps/00_Abyssal_Engine_Demo` (main c17f727, unchanged) against libraries built
from this branch and staged in scratch (no `/usr/local` install). Nobody listened to the output.

- Device: `Haut-parleurs (Cirrus Logic XU (with APO Extensions))`, driver `WASAPI`, 48000 Hz, `has_device=1`.
- `--max-frames 300`: mixer frames rendered 9120-11040 per run, always a multiple of 480 (10 ms WASAPI periods),
  `clipped=0`, 2 voices started. Underruns: **not measurable** (miniaudio exposes no xrun counter; the platform
  `underruns` field is a compatibility zero).
- Scene hash with vs without audio (5 runs each, step count depends on wall time): every run with 7 steps gave
  `9170f015ce4f66e7`, every run with 8 steps `6779f02ce21e9b30`, with and without `--no-audio`: identical.
- `--no-audio`: `Audio: no output device (disabled): running silent`, `device=0`, manual pump renders 1024-frame chunks.
- `main.exe` imports no OpenAL DLL (`ldd`: 0 match) although the app Makefile still asks pkg-config for `openal`
  (apps/00 not modified in this mission: see open points).

### Android (user update: SDK, NDK 30.0.16248370, SDK CMake 4.1.2, phone authorised)

`platform/android/tst/run_device_tests.sh` (all paths from the environment) cross-compiles the engine static library
and `tst/030_test_android_audio_device.c` for `arm64-v8a`, API 33 (app `minSdk`), with the NDK CMake toolchain and
`-DABYSSAL_ANDROID_DEVICE_TESTS=ON` (plain executables, GameActivity skipped), pushes to `/data/local/tmp`, runs
through `adb shell`, removes the files. Nothing installed on the PC or the phone.

- Build: 0 warnings in the audio path (engine audio, adapter, miniaudio, test); 22 pre-existing clang-only warnings in
  the Vulkan side and `libs/vulkan_utils` (`-Wstrict-prototypes`, `-Wformat-nonliteral`, `-Wswitch`...), unrelated.
  First attempt at API 26 failed to link (`vkGet*MemoryRequirements2` is in the API 28+ `libvulkan.so`): API 33 it is.
- Phone: Nothing Phone A065 (SoC SM8475), Android 16, API 36, arm64-v8a.
- NULL backend: 48000 Hz, 480-frame callbacks, frames/wall-clock 0.993; suspend 0 frames; resume ok; accounting 0.
- SYSTEM backend: **driver `AAudio`**, name `Default Playback Device`, 48000 Hz, **96-frame callbacks** (756 callbacks
  in 1.5 s), frames/wall-clock 1.007, events 0; suspend 0 frames in 0.3 s; resume ok; close, AUDIO accounting 0;
  destroy with a running SYSTEM device ok. All checks passed (exit 0). Silence was rendered (no voice).
- Not verified: the Gradle/GameActivity APK build (`libabyssal_android.so`), `android_bridge.c` wiring (out of scope),
  reroute/hot-plug (headset, Bluetooth), the OpenSL ES fallback, x86_64.

### Deviations from claude's starting position

1. The manual sink is not an adapter of the device seam: it is the unchanged v16 `audio_open` / `render` path
   (`backend = MANUAL` in the info). A seam adapter would have needed an engine clock (forbidden: passive engine).
2. miniaudio allocations go to a bounded arena reserved once in AUDIO (not one engine allocation per miniaudio
   allocation): miniaudio allocates/frees on its own threads, and the engine accounting is owner-thread only.
3. The vendored `miniaudio.h` carries small local patches (partial-init rollbacks, one internal-linkage fix),
   listed in `audio/device/README.md` with the upstream hash. A future upgrade must re-apply or drop them.
4. Device loss / reroute: no new status and no engine event; sticky bits polled with `get_device_info` (the device
   thread may not touch the engine event queue).
5. `driver[32]` added to the device info (which OS API SYSTEM picked): needed to report the backend honestly.
6. `--max-frames` demos cannot compare hashes at a fixed step count (variable wall-clock steps): compared at equal steps.

## Part B — Steam Audio feasibility spike (scratch only, nothing committed)

Scratch: `dev-leader-opus/cache/scratch/sa-spike/` (`orbit.c`, `iat_probe.c`) and the SDK extracted by
dev-senior-nemotron (`steamaudio_4.8.1.zip`, GitHub release v4.8.1). Host CPU: Intel Core Ultra 7 265HX; phone SM8475.

**B1 License and redistribution.** Steam Audio: Apache-2.0 (repository `LICENSE.md` read; per-file headers, e.g.
`include/phonon_version.h`). The release zip has no LICENSE/NOTICE file, only `THIRDPARTY.md`, which lists bundled
code with obligations: Intel IPP (Intel Simplified Software License: reproduce notice and terms, no reverse
engineering, binary only), FFTS (BSD), PFFFT (MIT-style), MySOFA (BSD-3), Embree (Apache-2.0), Google spherical
harmonics (Apache-2.0), AMD Radeon Rays and TrueAudio Next (MIT), CIPIC HRTF database (UC Regents notice). The default
HRTF is embedded in the library (`IPL_HRTFTYPE_DEFAULT`, no data file); SOFA files are optional host data. Files to
ship on Windows x64: `phonon.dll` (52,950,168 bytes) plus the Apache-2.0 text and the THIRDPARTY notices;
`GPUUtilities.dll` / `TrueAudioNext.dll` only for the AMD GPU paths (not to be used). Android: `libphonon.so` per ABI
(arm64 21,522,384 bytes), Linux x64 ~38.6 MB. Not legal advice; obligations listed from the files read.

**B2 Toolchain.** Linking with MSYS2 UCRT64 gcc 16.2.0 **works** both directly against `phonon.dll` and through the
shipped MSVC import library (`-L<sdk>/lib/windows-x64 -lphonon`); the program ran. Android: the same source built
with NDK 30 clang (`--target=aarch64-linux-android33`) against `libphonon.so` and **ran on the phone** via adb.
Source build: CMake + Python, documented with Visual Studio on Windows; not attempted (UNVERIFIED with MinGW).

**B3 Allocation and locks.** `IPLContextSettings` has `allocateCallback` / `freeCallback` (`phonon.h` lines 150-174),
**but `IPLAllocateFunction` is `void* (size, alignment)` with no user pointer**: routing to one engine instance
needs process-wide state (CONVENTIONS 7.2 conflict, see part C). Measured (counting callbacks + an IAT hook of
`phonon.dll`'s imports of HeapAlloc/HeapReAlloc/HeapFree, SRW/critical-section locks, waits, VirtualAlloc,
CreateThread, with a positive control: a context created WITHOUT callbacks shows 61 HeapAlloc / 61 HeapFree):
with callbacks, setup routes everything through them (85 / 253 / 829 allocations for 1 / 8 / 32 binaural effects) and
**steady-state `iplBinauralEffectApply` (400 blocks) made 0 callback allocations, 0 HeapAlloc, 0 locks, 0 waits,
0 VirtualAlloc, 0 thread creations**, on every source count. Limits: only the binaural effect was measured (direct
effect, reflections, simulator not measured); inlined atomics/spins are invisible to an IAT hook; Android steady
state measured with callbacks only (0). `iplHRTFCreate` is documented expensive and not thread-safe; the
simulator's `RunDirect` (with occlusion/transmission), `RunReflections`, `RunPathing` are documented as NOT for the
audio thread.

**B4 Integration shape in our mixer.** Per voice, before the sum: the mixer resamples the voice to a mono float
block, `iplBinauralEffectApply` (pre-created per voice slot at open, at most `max_simulated_sources`, never on the
render thread) writes stereo float, which is scaled to Q15 and added to the same int32 chunk accumulator, then
saturated as today. Parameters (direction, gains, occlusion) come from the owner thread through the existing
per-slot relaxed mailbox (one more 64-bit snapshot), simulation results from a host-pumped simulation step (part C).
Allocation-free and lock-free in steady state per B3. Determinism: float + SIMD path; measured hashes are stable
run to run on the same machine and SIMD level, but differ between SIMD levels (AVX2 vs SSE4.2 hashes differ on the
same CPU) and between x86 and ARM: spatialized voices lose bit-exactness, the integer path keeps it. Goldens 061/062
stay valid because the spatial hook is compiled out / bypassed for non-spatial voices and 061/062 never link phonon.

**B5 Measured program** (one mono 440 Hz source per effect orbiting the listener, built-in HRTF, bilinear
interpolation, 48 kHz, 512-frame blocks, 400 blocks; budget per block 10,667 us; FNV-1a over the float output, two
runs each):

| Sources | Windows x64 AVX2 us/block | Windows SSE4.2 us/block | Phone arm64 NEON us/block | Hash run 1 = run 2 |
|---|---|---|---|---|
| 1 | 3.2-4.1 | 4.9-5.1 | 19-20 | yes (each platform/SIMD) |
| 8 | 26.7-27.3 | 37.9-39.8 | 149-150 | yes |
| 32 | 109.7-115.5 | 156-159 | 607 | yes |

32 binaural sources cost ~1% of a block on the PC and ~5.7% on the phone (binaural only, no simulation).

**B6 Comparison and recommendation.**

| Criterion | Steam Audio 4.8.1 | OpenAL Soft HRTF (DLL in the platform) |
|---|---|---|
| License | Apache-2.0 + permissive third-party notices (IPP terms) | LGPL-2 library (dynamic linking, relink obligation); `makemhr` GPL tool never shipped |
| HRTF data | embedded default, SOFA optional | MHR data files (default built in) |
| Allocation control | context callbacks, **no user pointer** | none at the device boundary |
| Steady-state RT behaviour | binaural: 0 alloc / 0 lock measured | own mixer thread, not our render |
| Determinism | lost for spatial voices only, integer path kept | whole mix owned by OpenAL (loopback hash stable on one machine) |
| Fits our mixer | yes: buffer in / buffer out per voice, our mixer keeps the sum | no: voice-level API, replaces our mixer (not swappable) |
| Android | prebuilt arm64/armv7/x86/x64 `.so`, ran on the phone | buildable, not tried here |
| Size | 50 MB DLL (Windows), 21 MB `.so` (arm64) | ~1-2 MB (UNVERIFIED here) |
| Occlusion / reflections / pathing | yes (simulator, off the audio thread) | EFX parametric only |

**Recommendation: GO for mission 0011, staged**, conditional on the user accepting (a) the process-wide allocator
exception X6 (part C §8) and (b) the binary size (50 MB on Windows). Effort estimate: stage 0+1 (quality API,
Low in our mixer, pose API) 4-6 d; stage 2 (Steam Audio optional build + HRTF) 4-6 d; stage 3 (direct simulation:
occlusion, air absorption, distance, host-pumped simulation) 5-8 d; stage 4 (transmission, reverb, baked
reflections, scene/material/bake bytes) 8-12 d; Ultra (dynamic reflections, pathing) later, separate decision. Total
for Low..High about 4-6 weeks of one developer, each stage gated.

## Quality API spec

Status: **proposal for review** (reviewer, then claude/user) before mission 0011. No code in 0010. Every claim below
was checked in the source of this branch (CONVENTIONS §7, engine-contract §8.20-8.22, `engine_abi.h`, `audio.h`,
`audio_mixer.c`, `launcher/etc/config.ini`) or measured in part B.

### 1. Model: one settings struct, presets are named bundles

- One validated struct `abyssal_engine_audio_settings` (size-negotiated, `uint32_t` everywhere, no `bool`), the ONLY
  thing applied. A preset is a `static const` table entry of that struct. **Custom** is not a stored mode: it is the
  same struct edited field by field by the application.
- `abyssal_engine_audio_get_quality(engine, &level)` is **derived** from the **EFFECTIVE** settings (never the
  requested ones): every field left at 0 ("default") is first resolved to its `engine_tuning` value, in the
  effective struct AND in each preset, then they are compared field by field (budgets included); no match =
  `CUSTOM`. So a request for HIGH that falls back for lack of a bake reports what is really rendered. No enum is stored next to the struct, so they can
  never disagree.
- No per-toggle setter (`set_hrtf`, `set_occlusion`...): a toggle-by-toggle path crosses illegal intermediate states
  (transmission on while occlusion off). One call applies one whole validated struct.
- Levels (`abyssal_engine_audio_quality`, values frozen):

| Level | Meaning | Implemented by |
|---|---|---|
| `OFF` (0) | today's integer non-spatial mixer: explicit pan/volume only, no pose processing | our mixer, bit-exact (goldens 061/062) |
| `LOW` (1) | 3D positional: distance attenuation + azimuth to pan from listener/emitter poses, no HRTF | **our mixer**: the owner thread converts pose to the existing Q16 gains (constant-power pan law, isqrt), render path unchanged; no Steam Audio needed; `ma_engine` not used |
| `MEDIUM` (2) | + HRTF (binaural), + direct simulation: occlusion, air absorption | Steam Audio binaural + direct effect |
| `HIGH` (3) | + transmission, + reverb (parametric or convolution), + baked reflections | Steam Audio, host-supplied scene and bake bytes |
| `ULTRA` (4) | + real-time reflections, + pathing | Steam Audio CPU ray tracer only (Radeon Rays / TrueAudio Next never required) |
| `CUSTOM` (255) | returned by `get_quality` only; refused by `set_quality` | - |

`OFF` is added (not in the PDF) because it is the only level whose output is bit-exact and the one the goldens and
headless tests use; it is also the default at open (no behaviour change for existing hosts).

### 2. Public API (additive, API v16, every call takes the engine)

```c
typedef struct abyssal_engine_audio_settings      /* size-negotiated in, §8.20 rules for inputs */
{
	uint32_t size;                   /* sizeof(*settings): new fields only at the tail */
	uint32_t features;               /* ABYSSAL_AUDIO_FEATURE_* bits */
	uint32_t max_simulated_sources;  /* clamped to max_voices */
	uint32_t simulation_rate_hz;     /* host pump target; 0 = engine_tuning default */
	uint32_t reflection_rays;        /* ULTRA real-time reflections */
	uint32_t reflection_bounces;
	uint32_t reflection_mode;        /* ABYSSAL_AUDIO_REFLECTIONS_{NONE,BAKED,REALTIME,BAKED_THEN_REALTIME} */
	uint32_t reverb_mode;            /* ABYSSAL_AUDIO_REVERB_{NONE,PARAMETRIC,CONVOLUTION} */
	uint32_t reserved[4];            /* 0 */
} abyssal_engine_audio_settings;
/* features: SPATIAL(1) HRTF(2) OCCLUSION(4) AIR_ABSORPTION(8) TRANSMISSION(16) REVERB(32) PATHING(64) */

abyssal_engine_status abyssal_engine_audio_get_preset(abyssal_engine* engine, uint32_t level,
	abyssal_engine_audio_settings* out);                               /* CUSTOM refused */
abyssal_engine_status abyssal_engine_audio_set_settings(abyssal_engine* engine,
	const abyssal_engine_audio_settings* requested);                   /* validate + apply, see 4 */
abyssal_engine_status abyssal_engine_audio_set_quality(abyssal_engine* engine, uint32_t level); /* = get_preset + set_settings */
abyssal_engine_status abyssal_engine_audio_get_settings(abyssal_engine* engine,
	abyssal_engine_audio_settings* requested, abyssal_engine_audio_settings* effective);
abyssal_engine_status abyssal_engine_audio_get_quality(abyssal_engine* engine, uint32_t* level);  /* derived */
abyssal_engine_status abyssal_engine_audio_get_capabilities(abyssal_engine* engine,
	abyssal_engine_audio_capabilities* caps, uint32_t size);
```

- The PDF's global `audio_set_quality(void)` is rejected: CONVENTIONS 7.2 (no mutable global) and every engine call
  takes `abyssal_engine*`.
- `abyssal_engine_audio_capabilities` (size-negotiated out): `features_available` (bits compiled in AND usable now:
  Steam Audio library loaded, HRTF created, scene present, bake present), `max_simulated_sources_limit`,
  `steam_audio_version`, `reasons` bitmask per missing feature (`NOT_COMPILED`, `LIBRARY_MISSING`, `NO_SCENE`,
  `NO_BAKE`, `NO_PROBES`, `BUDGET`, `SPATIAL_CONTEXT_BUSY` = another engine instance of the process already holds
the single spatial context of §8, distinct from `LIBRARY_MISSING`).
- The frozen 16-byte `audio_desc` / `play_desc` and their reserved fields are NOT used. New per-voice data goes
  through new calls (below), never through `play_desc.reserved`.
- API version stays 16 (new functions and types only). The settings struct carries `size` because, unlike the
  getters, it is an INPUT that will grow: the engine reads `min(size, sizeof)` and treats missing tail fields as the
  preset defaults of the current level (documented rule, tested like §8.20).

### 3. Requested vs effective, never a silent lie

`set_settings` stores the **requested** struct and computes the **effective** one: requested AND available AND
valid (after clamping). It returns `RETURN_SUCCESS` when effective < requested only because something is unavailable
(no Steam Audio build, library failed to load, no scene, no bake, budget), and the reason bits say why; the host shows
the fallback (PDF: "indiquer clairement le repli"). It returns `INVALID_PARAMETER_EXCEPTION`, nothing changed, for an
invalid combination (section 4). `get_quality` is derived from the EFFECTIVE settings. When availability changes later
(scene loaded, bake supplied), the effective settings are recomputed from the stored requested ones at the next
`frame_begin`.

### 4. Validation matrix

| Combination | Rule | Result |
|---|---|---|
| any feature bit without `SPATIAL` | HRTF, occlusion, air absorption, transmission, reverb, pathing need poses | invalid |
| `TRANSMISSION` without `OCCLUSION` | transmission is computed on occluded paths | invalid |
| `PATHING` without a scene and probes | needs geometry + probe batch | valid, not effective (`NO_SCENE` / `NO_PROBES`) |
| `reflection_mode` BAKED without a bake | needs host bake bytes | valid, not effective (`NO_BAKE`) |
| `reflection_mode` BAKED_THEN_REALTIME | baked reflections for sources inside the baked region, real-time for the others; never both summed on one source | valid only with REVERB or reflections enabled |
| `reflection_mode` != NONE and `reverb_mode` = NONE | reflections are rendered through the reverb/convolution path | invalid |
| `reflection_mode` REALTIME (or BAKED_THEN_REALTIME) with `reverb_mode` PARAMETRIC | in this API PARAMETRIC means the cheap fixed parametric room reverb (no simulation input); real-time ray-traced reflections fed into it would pay the ULTRA ray budget and throw the result away. Steam Audio itself would accept the pair (parametric reflection effect): refusing it is OUR rule, to keep the bundle meaningful | invalid (use CONVOLUTION) |
| `reflection_rays` / `reflection_bounces` != 0 without REALTIME | meaningless | invalid |
| `max_simulated_sources` > `max_voices` | sources beyond the voice table cannot exist | clamped, reported in effective |
| `max_simulated_sources` = 0 with any simulated feature | nothing to simulate | effective = LOW behaviour, reason `BUDGET` |
| bake effect type vs reflection mode (convolution / parametric / hybrid) | Steam Audio requires matching bake and effect types | mismatch = not effective (`NO_BAKE`) |
| `HRTF` on a mono output device | binaural needs stereo (our output is always stereo) | always valid today |
| `reserved` != 0, unknown feature bits | ABI hygiene | invalid |

Voices beyond `max_simulated_sources` keep the LOW rendering (PDF: "les sources hors budget gardent un rendu de base"),
chosen by voice priority then distance at each simulation step.

Validation order: ABI fields (`size`, reserved, unknown bits) -> dependency rows -> clamps; the first invalid row
is reported by the status (INVALID_PARAMETER_EXCEPTION) and in the log; availability (scene, bake, library,
spatial context) never makes a request invalid, only not effective.

### 5. Hot change rules and threads

- Open-time only (need `audio_close` + reopen, the call returns `ENGINE_STATE_EXCEPTION` while open):
  `max_simulated_sources` above the value given at open (effect tables are allocated once, CONVENTIONS 7.8
  exception like `max_voices`), loading the Steam Audio library, HRTF creation (expensive, not thread-safe).
  Proposal: an optional size-negotiated `abyssal_engine_audio_open_ex` is NOT needed: `set_settings` before
  `open_device` / `audio_open` records the request, and open sizes the tables from it.
- Adopted at the next render (no reopen): feature bits within the opened capacity, reverb/reflection modes, rates,
  rays, bounces. The owner thread builds a new immutable parameter snapshot; the render side adopts it with one
  acquire load at the start of a render call (same discipline as `play_gen`); the previous snapshot is reclaimed by
  the owner after the render side acknowledged it (generation counter, like `done_gen`). No lock, no allocation on
  the render thread; snapshots live in a fixed double/triple buffer allocated at open (AUDIO).
- Simulation never runs in the render callback (B3: documented as not audio-thread safe). Architecture §7: no engine
  thread. The **host pumps** it: `abyssal_engine_audio_simulate(engine, budget_ns)` on the engine thread (simplest,
  deterministic order, e.g. once per frame for `simulation_rate_hz`), or on a host worker thread via a separate
  `abyssal_engine_audio_simulator*` handle that touches only simulation state (option for ULTRA). Results are
  published to the render side by the same snapshot mechanism. The engine creates no thread.
- Listener/emitter pose API (missing from the PDF):
  `abyssal_engine_audio_set_listener(engine, const abyssal_engine_audio_pose*)` (position, forward, up, float x3 each,
  validated: finite, orthonormal within tolerance) and `abyssal_engine_audio_set_voice_pose(engine, voice, pose)` +
  `abyssal_engine_play_spatial(engine, asset, desc, pose, &voice)` (new call: `play_desc` is frozen). Units: metres,
  right-handed, Y up (to be fixed with the scene team). Poses are owner-thread inputs, published per voice in a 64-bit
  mailbox like gains.
- Acoustic scene and materials (missing from the PDF), passive engine, bytes from the host:
  `abyssal_engine_audio_create_scene(engine, const abyssal_engine_audio_mesh_desc*, &scene)` (vertices, triangles,
  per-triangle material index, material table: absorption[3], scattering, transmission[3]),
  `abyssal_engine_audio_scene_set_static_transform`, `abyssal_engine_audio_set_bake(engine, scene, const void* bytes,
  size_t size)` (Steam Audio serialized probe batch / baked data, loaded from memory, never `fopen`), destroy calls.
  The asset layer can later deliver these bytes as `ABYSSAL_ASSET_DATA`.

### 6. Budgets

Every default lives in `core/engine_tuning.{h,c}` as a measured starting value (CONVENTIONS 7.9), never in a public
header: per level `max_simulated_sources`, `simulation_rate_hz`, `reflection_rays`, `reflection_bounces`, plus the
CPU guard. Part B gives the first real data point: 32 binaural voices = 110 us per 512-frame block on the PC, 607 us on
the phone; the PDF's 16/32/64 sources, 10/20/30 Hz, 4096 rays, 8 bounces are placeholders until stage 3/4 measure the
simulator. Presets reference the tuning values, so changing a budget is a tuning change, not an API change.

### 7. Goldens, gate rule 7, determinism

- 061/062 stay on `OFF`, never link Steam Audio, unchanged hashes. `OFF` output is bit-exact; `LOW` is integer on the
  render side (gains computed on the owner thread; pose to pan uses float on the owner thread: deterministic per
  build, to be made integer/fixed-point if cross-CPU replay must hold: decision for 0011).
- Spatial voices (MEDIUM+) are float + SIMD: not bit-exact across SIMD levels or CPUs (B5). Tests compare them with a
  tolerance and check energy/ITD properties, not hashes.
- Rule 7 must cover the spatial hook BEFORE it lands: Steam Audio code is a library exception like miniaudio
  (documented, not grep-able); our hook TU (spatial mixing glue) is added to `check_audio_render.sh`'s
  compiled-closure list with an explicit allow-list of the `ipl*Apply` symbols, and a runtime test reuses the part B
  IAT probe idea (0 HeapAlloc / 0 locks during N steady blocks) on Windows.
- Build: Steam Audio is optional at build time (`ABYSSAL_AUDIO_STEAM=OFF` by default in CMake/Makefile/Android);
  without it, MEDIUM+ are valid requests with effective = LOW and reason `NOT_COMPILED`.

### 8. Allocator bridge (decision needed)

`IPLAllocateFunction` / `IPLFreeFunction` carry no user pointer (`phonon.h` 150-174, part B3), so a callback cannot
know which engine instance it serves. **Reviewer recommendation (adopted in this spec, pending the user's decision):**

- A documented **audit exception X6** (CONVENTIONS 7.4, `audit-globals-and-jumps.md`, next to X1-X5): exactly
  **one spatial context per process**. The process-wide state is one pointer (the owning engine's spatial
  allocator) plus its lock-free owner flag, written only on the owner thread when the spatial context is created
  or destroyed.
- The static **trampoline allocates only from a bounded AUDIO arena reserved at spatial open, on the owner
  thread** (one `engine_memory_alloc` in AUDIO at that moment, refusable by the CONTROLLED budget), exactly like the
  miniaudio arena of §8.22. The trampoline itself **never calls `engine_memory_alloc`** (Steam Audio may allocate
  from its own threads; engine accounting is owner-thread only). Arena exhaustion fails the Steam Audio call
  cleanly; nothing spills to libc. Measured: binaural allocations happen at setup only (B3), so the arena is not
  touched on the render path; the arena size per level is an `engine_tuning` value measured in stage 2.
- A second engine instance asking for MEDIUM+ while the context is held gets `effective < requested` with reason
  `SPATIAL_CONTEXT_BUSY` (not `LIBRARY_MISSING`); it renders LOW.
- **Rejected:** (b) letting Steam Audio use its own heap (bypasses the single allocation point and the AUDIO budget,
  unaccounted memory); (c) a thread-local "current engine" set around every `ipl*` call (still process-wide
  mechanics, breaks as soon as Steam Audio allocates from its own worker threads, which never see the TLS value).

**User decision required** before stage 2 of mission 0011: accept exception X6 (one spatial context per process,
bounded arena trampoline).

### 9. How the application chooses (contract for a later launcher/app mission, nothing changed in 0010)

The engine never reads the INI. Today `launcher/etc/config.ini` has `[app]`, `[graphics]` (GPU selection only:
`gpu`, `gpu_id`, `gpu_instance`, `gpu_calculation`) and `[locales]`; there is no video quality system to mirror.
Proposed keys:

```ini
[audio]
device=system            ; system | none   (none = --no-audio)
quality=low              ; off | low | medium | high | ultra | custom
; read only when quality=custom; absent keys take the LOW preset values
spatial=1
hrtf=0
occlusion=0
air_absorption=0
transmission=0
reverb=none              ; none | parametric | convolution
reflections=none         ; none | baked | realtime | baked_then_realtime
pathing=0
max_simulated_sources=0
```

Flow: launcher (GTK4) writes the INI -> app reads it -> `get_preset` + edits (custom) -> `set_settings` ->
`get_settings` (effective) + `get_capabilities` -> the launcher/menu shows the effective values and the fallback
reason next to each toggle (PDF mock-up: preset selector, toggles enabled only in Custom, "Default" / "Apply"). The
estimated-cost gauge is derived from the tuning budgets, labelled as an estimate.

### 10. Proposed split and go / no-go

0011 = quality API + Steam Audio, staged, each stage behind the full gate:
0. settings/preset/capabilities API, `OFF` default, tuning budgets, tests of validation and derivation (no Steam);
1. LOW in our mixer: listener/voice poses, distance attenuation, pose to pan, `play_spatial`;
2. optional Steam Audio build + HRTF (binaural hook, allocator bridge, rule 7 extension, runtime probe);
3. direct simulation: occlusion, air absorption, distance model, host-pumped `simulate`, scene/material bytes;
4. HIGH: transmission, reverb, baked reflections (bake bytes, probe batches);
5. ULTRA (real-time reflections, pathing): separate go/no-go after stage 4 measurements.
Estimate: stages 0-4 about 4-6 weeks (see B6). **Go**, with two user decisions first: allocator exception X6 (§8),
and acceptance of the 50 MB Windows / 21 MB arm64 library size (optional component).

## Toolchain notes for the user (Android)

Installed by the user and used here (nothing installed by the agents): Android SDK platform-tools (adb), NDK
30.0.16248370 (side by side), SDK CMake 4.1.2 (with ninja). Still needed for the full APK path (not run in 0010): a
JDK for Gradle and the Gradle wrapper download (`./gradlew` fetches Gradle and the GameActivity prefab), then
`android_bridge.c` audio wiring in a later mission.

## Gate

Baseline (contract step 0, main df0b06f, `GATE_UBSAN=1 GATE_HARDENING=1 GATE_REQUIRE_GPU=1 GATE_LAUNCHER=1`):
**PASS, 9 lanes** (run by Opus on a detached worktree with a launcher worktree; not previously recorded):
cmake-debug / cmake-release / ubsan / cmake-hardening ctest 66/66, make-debug / make-release / make-hardening 45 pass
lines, checks OK, launcher OK, 0 warnings, 0 unexpected validation messages.

Final (this branch, same flags): **PASS, 9 lanes** on baa7611 (code-final; the commit adding this file is docs only, not re-gated):
cmake-debug / cmake-release / ubsan / cmake-hardening ctest **68/68** (66 - glfw OpenAL test + 063 device, 064 stress,
065 owned), make-debug / make-release / make-hardening **47** pass lines, checks OK (check_glfw_free on the archive,
check_frame_alloc with the rule 7 compiled-closure check and both negative controls), launcher OK, 0 warnings,
0 unexpected validation messages. Engine Doxygen: 43 warnings (= main). Android: `run_device_tests.sh` PASS on the
phone (see Part A). Logs: `dev-leader-opus/cache/scratch/gate-{baseline,final}.log`.

Review cycle 1 (reviewer: APPROVED WITH MINOR ISSUES), on ea81c27, same flags, run once: **PASS, 9 lanes**:
cmake-debug / cmake-release / ubsan / cmake-hardening ctest **69/69** (+066), make-debug / make-release /
make-hardening **48** pass lines (066 built from the Makefile too), checks OK, launcher OK, 0 warnings, 0 unexpected
validation messages. Targeted runs before it: `ctest -R audio` 6/6 (061 mixer, 062, 063, 064, 065, 066: 0.58 s, the
quarantine case runs the full 10-window settle), `check_audio_render.sh` and `check_frame_alloc.sh` OK.
Log: `dev-leader-opus/cache/scratch/gate-final-2.log`. The Android on-phone test was not re-run for this fix.

## Open points

- apps/00 Makefile still asks pkg-config for `openal` (and `vorbis`...) although nothing imports OpenAL now: drop it in
  an apps mission (out of the 0010 file scope).
- `platform_glfw` audio stats keep `buffers_queued/processed/underruns` as compatibility zeros (Sol's choice); a
  real underrun counter needs miniaudio xrun reporting (not exposed by 0.11.26).
- Linux: miniaudio needs `-lpthread -ldl -lm`; neither the engine `.pc` nor the CMake target adds them yet (Linux
  build unverified in this mission).
- Device loss is advisory polling only; a host-facing event would need a thread-safe engine notification path.
- The vendored miniaudio has local patches: upgrading it means re-applying or dropping them (README list).
- Android: APK build and `android_bridge.c` wiring, reroute/hot-plug, OpenSL ES fallback unverified.
- Part C needs the reviewer pass and the two user decisions of §8 and §10.
