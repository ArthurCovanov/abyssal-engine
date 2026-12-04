# Optional Steam Audio 4.8.1 verification

This standalone test links the unmodified SDK, not the engine. It does not
require or implement X6/X8, a C++ shim, an APK installation, or a CMake option.
The diagnostic callbacks deliberately use locks, tracing, and aligned heap
helpers. Do not copy them into the engine.

From the repo root, supply an extracted 4.8.1 SDK and an existing scratch root
(Python 3.11+). For Windows use native paths and put UCRT64 `bin` on `PATH` so
GCC's subprocesses can load their DLLs. For Android use the NDK host clang
and an authorized arm64 device; the runner uses API 33 and pushes only two
files into its own unique `/data/local/tmp/aq-sol-sdk.*` directory, then
removes it. Each case gets a new process and its own local log. The NULL and
heap-failure cases intentionally crash their child; run on a test device.

```sh
python engine/tst/probes/run_steam_audio_sdk.py windows \
  --sdk "$STEAMAUDIO_SDK" --scratch "$SCRATCH" --cc "$GCC"
python engine/tst/probes/run_steam_audio_sdk.py android \
  --sdk "$STEAMAUDIO_SDK" --scratch "$SCRATCH" --cc "$NDK_CLANG" \
  --adb "$ADB" --serial "$ANDROID_SERIAL"
```

## Observations

GCC 16.2.0 UCRT64 x64 (AVX2 ceiling), and NDK 30.0.16248370 on A065,
Android 16 arm64 (NEON). All observed SDK callback requests asked for 64-byte
alignment; alloc/free were on the caller's thread through setup, CPU default
scene/mesh commits with four configured simulator threads, runs and teardown.
This does not prove that the simulator never uses workers or that callback
lifetimes are safe for concurrent callers. At 48 kHz / 512 samples / 16
effects, Windows requested zero bytes 18 times; A065 did not. The simulator
fixture had one zero-size Windows request and none on A065. The harness
normalizes zero to one byte without aliasing simultaneously live blocks.

Synthetic requests exercise actual callback arguments 16, 32, 64, 128, 256,
512, 1024, 2048 and 4096 with a skewed arena and all-spill, simultaneous
writable zero-size pointers and canaries. The SDK chooses its arguments; the
real effect sweep returns pointers aligned to at least those boundaries
without weakening the SDK's 64-byte requirement, so 16/32 are not genuine SDK
requests. For one mono direct effect and one mono-to-stereo bilinear binaural
effect, all arena and all-spill runs processed 400 blocks of 512 samples with
no alloc/free callbacks in either Apply. Same-target PCM fingerprints matched
across each sweep. Allocate/free counts in all-spill were 92/92 on Windows
and 95/95 on A065. This is not a test of heap failure during Apply or a test of
native SDK locks, system calls or allocator calls that bypass the callbacks.

### Bump sizing for Stage 2 HRTF only

Fresh process, default HRTF shared by all effects, no direct effect or
simulator. `used` is the maximum non-reusing bump cursor including alignment
padding and temporary workspace, not live requested payload. The sweep
covers 44.1/48 kHz × 256/512/1024 samples × 1/16/32/64 effects, 400 blocks each.
Representative 48 kHz / 512 sample results (bytes):

| Binaural effects | Windows bump | A065 bump |
|---:|---:|---:|
| 1 | 15,425,360 | 15,435,152 |
| 16 | 16,471,760 | 16,557,392 |
| 32 | 17,587,920 | 17,754,448 |
| 64 | 19,820,240 | 20,148,560 |

- OFF and LOW need zero SDK bytes by design; this is not a measurement of
  their engine memory use. For MEDIUM, HIGH and ULTRA the measured Stage 2
  HRTF subset costs the same at the same effect count. With a provisional cap
  of 16 effects and 44.1/48 kHz, fix the DSP block size at 512 (256 was also
  tested) and start with **18 MiB usable** for each HRTF-enabled preset. If
  enabling 32 or 64 effects at those rates/block sizes, start at 20 or 24 MiB
  respectively. Budget backing alignment and non-SDK engine buffers separately.
- At 48 kHz / 1024, the 16-effect bump peaks were 27,954,640 B (Windows) and
  28,149,072 B (A065); 64 effects on A065 used 35,254,608 B. Do not use the
  512-sample budget there. These are starting points, not a proof of maximum
  demand across targets, driver rates, SIMD paths, HRTFs, or custom settings.
  The engine accepts a wider sample-rate range than this probe exercises.
- No complete MEDIUM/HIGH/ULTRA budgets: production scene/source limits,
  reflection DSP, bake, pathing, Embree, OpenCL, TAN and custom ray backends
  are unverified. Keep such paths and unmeasured DSP configurations disabled.
  The wall fixture below probes failure behaviour, not a simulator budget.

### Child-process tests

One source, one two-triangle wall, default CPU scene, convolution simulator
(128 rays, four bounces, order 1, 0.25-second IR, 48 kHz / 512 samples). The
runner derives its cap from the uninterrupted control trace immediately
before the first reflections call; the first 48-byte/64-aligned request in
that call must spill or be denied, not one from earlier setup. It requires the
same five occlusion/transmission outputs and non-null 4-channel × 12,000 IR
handles in control and spill (does not compare IR samples). It checks no
alloc/free on repeated runs and requires all handles cleared and zero live
bytes on normal exit.

| Target | Control bump / live payload peak | Forced cap / callback | Spill alloc/free; all alloc/free | NULL child |
|---|---:|---:|---:|---|
| Windows | 1,976,392 / 1,973,016 B | 1,975,328 B / #112 | 11/11; 122/122 | `0xE06D7363` |
| A065 | 1,954,568 / 1,951,760 B | 1,953,760 B / #101 | 10/10; 110/110 | `ipl::Exception`, `SIGABRT` (134) |

Neither NULL child reached the first output or teardown. Both targets return
`IPL_STATUS_OUTOFMEMORY` and a NULL handle for the first two context-creation
refusals; the second case leaves one callback allocation unreleased, so the
caller must reclaim that failed generation's backing storage. Injected heap
failure at the reflection spill emits `Steam Audio spill allocation failed.`
and aborts instead of returning NULL (Windows CRT exit 3, Android 134).
The earlier Windows SSE2-ceiling trace used a different cap and refused a
later callback in the same call; do not reuse that cap for an AVX2 run.

The original NULL-only arena is a no-go. The spill observations support
continuing implementation for the measured HRTF subset under the corrected
spill design; they do not sign off the production allocator, budget ledger,
render admission, release/drain protocol or race detector requirements.
