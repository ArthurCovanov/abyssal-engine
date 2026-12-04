# Mission 0011 - correction cycle 1: retained gate and device log excerpts

Raw logs (not versioned, Opus scratch `dev-leader-opus/cache/scratch/aq2/`): `gate-final-c1.log`,
`build-gate-final-c1/logs/*.log`, `gate-nosdk-demo.log`, `build-gate-nosdk-demo/logs/cmake-debug.ctest.log`,
`android-run-c1.log`. Paths below shortened to `<scratch>/`.

## 1. Full gate, engine `2a01291` (code-final; later commits touch `missions/` only)

`GATE_UBSAN=1 GATE_HARDENING=1 GATE_REQUIRE_GPU=1 GATE_LAUNCHER=1 ABYSSAL_STEAM_AUDIO_LIBRARY_DIR=<sdk 4.8.1>/windows-x64`,
started with the Git Bash itself (`"$BASH" engine/tst/run_gate.sh`).

```
================================================================ Quality Gate summary
repo     : /home/Abyssal/workspace/AbyssalEngine/abyssal-engine/.worktrees/audio-quality-2 (2a01291 agent/dev-leader-opus/audio-quality-2)
env      : MINGW64_NT-10.0-26200 MSYSTEM=UCRT64 gcc 16.2.0
layer    : VK_ADD_LAYER_PATH=C:\msys64\ucrt64\bin  GATE_REQUIRE_GPU=1
settings : GATE_HARDENING=1 GATE_LAUNCHER=1 GATE_OUT=<scratch>/build-gate-final-c1 GATE_REQUIRE_GPU=1 GATE_UBSAN=1 
logs     : <scratch>/build-gate-final-c1/logs
sdk      : Steam Audio SDK lane (071) ran with the library in 4 CMake lanes (ABYSSAL_STEAM_AUDIO_LIBRARY_DIR=C:/Users/Abyssal/AppData/Local/hermes/profiles/dev-leader-opus/cache/scratch/aq2/sdk/windows-x64)
  cmake-debug      PASS     80s  build ok, warnings=0; ctest total=81 passed=81 failed=0 skipped=0 (platform-only=0, steam-audio 071: ran); validation lines unexpected=0 (all=44)
  cmake-release    PASS     84s  build ok, warnings=0; ctest total=81 passed=81 failed=0 skipped=0 (platform-only=0, steam-audio 071: ran); validation lines unexpected=0 (all=44)
  make-debug       PASS     54s  build ok, warnings=0; unit_tests rc=0, pass lines=52, skipped=0 (platform-only=0); validation lines=0
  make-release     PASS     46s  build ok, warnings=0; unit_tests rc=0, pass lines=52, skipped=0 (platform-only=0); validation lines=0
  checks           PASS     18s  check_glfw_free OK (archive lib/libabyssal_engine.a), check_frame_alloc OK, validation filter self-test OK, gate rules self-test OK, msys2_env.sh copies: launcher OK, apps/00_Abyssal_Engine_Demo SKIP, apps/01_Abysm_Labyrinth_of_Despair SKIP
  ubsan            PASS     83s  build ok, warnings=0; ctest total=81 passed=81 failed=0 skipped=0 (platform-only=0, steam-audio 071: ran); validation lines unexpected=0 (all=44)
  cmake-hardening  PASS     82s  build ok, warnings=0; ctest total=81 passed=81 failed=0 skipped=0 (platform-only=0, steam-audio 071: ran); validation lines unexpected=0 (all=44)
  make-hardening   PASS     48s  build ok, warnings=0; unit_tests rc=0, pass lines=52, skipped=0 (platform-only=0); validation lines=0
  launcher         PASS      5s  build ok, warnings=0; check rc=0: All tests passed
GATE: PASS (9 lanes: cmake-debug cmake-release make-debug make-release checks ubsan cmake-hardening make-hardening launcher)
```

Test 071 in the cmake-debug lane (identical figures in cmake-release, ubsan, cmake-hardening). The forced 4 KiB arena
run checks, silently on success: the second engine gets SPATIAL_CONTEXT_BUSY and no inherited overflow, and after
close spill current is 0 and frees == allocations (all 16,448,396 live spill bytes freed).

```
39:  ABYSSAL_TEST_STEAM_AUDIO_REQUIRED=1
39:  PATH=path_list_prepend:<sdk 4.8.1>\windows-x64
39: 071 Steam Audio backend (run-time library)
39: SDK create failure with the library loaded (stub entry points, no SDK needed)
39:   drained
39:   undrained: a callback stays inside the allocator gate
39:   library loaded: Steam Audio 4.8.1
39: binaural render (measured arena, 16 effects)
39:   energy left 1.38e+10 right 4.22e+10
39: forced exhaustion (4 KiB arena): spill, sticky LOW, no NULL to the SDK
39:   spill: 421 allocations, 16448396 live bytes, peak 16448396
39: All 071 Steam Audio tests passed (0 failures)
39/81 Test #39: abyssal_engine_steam_audio_tests .......................   Passed    0.09 sec
```

## 2. Focused demonstration without the SDK (`GATE_LANES=cmake-debug GATE_REQUIRE_GPU=1 GATE_LAUNCHER=1`, no library dir)

```
   skipped tests:
     39/81 Test #39: abyssal_engine_steam_audio_tests .......................***Skipped   0.03 sec

================================================================ Quality Gate summary
repo     : /home/Abyssal/workspace/AbyssalEngine/abyssal-engine/.worktrees/audio-quality-2 (2a01291 agent/dev-leader-opus/audio-quality-2)
env      : MINGW64_NT-10.0-26200 MSYSTEM=UCRT64 gcc 16.2.0
layer    : VK_ADD_LAYER_PATH=C:\msys64\ucrt64\bin  GATE_REQUIRE_GPU=1
settings : GATE_LANES=cmake-debug GATE_LAUNCHER=1 GATE_OUT=<scratch>/build-gate-nosdk-demo GATE_REQUIRE_GPU=1 
logs     : <scratch>/build-gate-nosdk-demo/logs
sdk      : Steam Audio SDK lane (071) SKIPPED - SDK absent (ABYSSAL_STEAM_AUDIO_LIBRARY_DIR not configured), allowed; the real-SDK cases did NOT run (lanes: cmake-debug)
  cmake-debug      PASS     75s  build ok, warnings=0; ctest total=81 passed=80 failed=0 skipped=1 (platform-only=0, steam-audio 071: absent); validation lines unexpected=0 (all=44)
GATE: PASS (1 lanes: cmake-debug) - Steam Audio SDK lane (071) SKIPPED - SDK absent (ABYSSAL_STEAM_AUDIO_LIBRARY_DIR not configured), allowed; the real-SDK cases did NOT run
```

```
39: 071 Steam Audio backend (run-time library)
39: SDK create failure with the library loaded (stub entry points, no SDK needed)
39:   drained
39:   undrained: a callback stays inside the allocator gate
39:   library not found (reasons 0x3)
39: SKIPPED (library absent: real-SDK cases skipped)
39/81 Test #39: abyssal_engine_steam_audio_tests .......................***Skipped   0.03 sec
```

## 3. Stripped environment refused (Git Bash, `GATE_UBSAN=1 GATE_HARDENING=1` exported)

`<msys2>/usr/bin/bash.exe engine/tst/run_gate.sh`, `PATH=<msys2>/usr/bin:$PATH bash engine/tst/run_gate.sh` and
`MSYSTEM=UCRT64 <msys2>/usr/bin/bash.exe -lc 'bash tst/run_gate.sh'` all printed, exit 2:

```
run_gate: REFUSED - stripped environment (no COMSPEC / USERPROFILE): this process was started by an
  MSYS2 program from Git Bash (two msys runtimes), so every GATE_* / ABYSSAL_* export was lost and
  the gate would run its default lanes only. Run it with the Git Bash itself ("$BASH" run_gate.sh:
  it re-executes in MSYS2 and forwards GATE_* / ABYSSAL_*), from an MSYS2 UCRT64 shell opened from
  Windows, or pass the settings as arguments: run_gate.sh GATE_UBSAN=1 GATE_HARDENING=1 ...
```

## 4. A065 (serial 003036c9), Android `0579571`, engine `2a01291`

`ANDROID_SERIAL=003036c9 ABYSSAL_STEAM_AUDIO_LIBRARY_DIR=<sdk>/lib/android-armv8 ABYSSAL_LIBS_DIR=<workspace>/libs
ABYSSAL_ENGINE_DIR=<engine worktree> OUT=<scratch>/android-build tst/run_device_tests.sh` (rc 0). The build tree was
compiled by a preceding `BUILD_ONLY=1` run on the same sources (23 compiler warnings, all in pre-existing non-audio
code: `vulkan_utils.h`, `vulkan_utils_allocator.h`, `renderer_instance.c`, `renderer_device.c`, `engine_core.c:67`);
this run found no work, hence `0 total` below.

```
NDK    : C:/Users/Abyssal/AppData/Local/Android/Sdk/ndk/30.0.16248370
cmake  : C:/Users/Abyssal/AppData/Local/Android/Sdk/cmake/4.1.2/bin/cmake.exe
engine : /c/msys64/home/Abyssal/workspace/AbyssalEngine/abyssal-engine/.worktrees/audio-quality-2/engine
ABI    : arm64-v8a (android-33)
ninja: no work to do.
build warnings: 0 total, 0 in the audio path
device : A065 (Android 16, API 36, arm64-v8a)
== abyssal_android_audio_device_test
Android native audio device test (engine-owned miniaudio)
  ok   headless engine created
  ok   device info before open
  compiled backends mask=0x7
NULL backend
audio: mixer open (48000 Hz, 32 voices, 14720 bytes)
  ok   open_device(NULL): Success
  ok   get_device_info
  device: backend=2 driver=Null has_device=0 rate=48000 events=0x0 mask=0x7 name="NULL Playback Device"
  ok   selection and actual rate reported
  ok   has_device matches the backend
  running: 71520 frames in 149 callbacks over 1.500 s (wall clock expects 72006, ratio 0.993, 480.0 frames/callback)
  ok   device thread rendered more than 1 s of frames in 1.5 s
  ok   suspend (drains in-flight callbacks)
  suspended: 0 frames in 0 callbacks over 0.300 s (wall clock expects 14405, ratio 0.000, 0.0 frames/callback)
  ok   no frame rendered while suspended
  ok   resume
  resumed: 24000 frames in 50 callbacks over 0.501 s (wall clock expects 24061, ratio 0.997, 480.0 frames/callback)
  ok   frames rendered again after resume
  events after run: 0x0
  ok   close (stop_and_drain before free)
  ok   AUDIO accounting back to 0
SYSTEM backend
audio: mixer open (48000 Hz, 32 voices, 14720 bytes)
  ok   open_device(SYSTEM): Success
  ok   get_device_info
  device: backend=1 driver=AAudio has_device=1 rate=48000 events=0x0 mask=0x7 name="Default Playback Device"
  ok   selection and actual rate reported
  ok   has_device matches the backend
  running: 72672 frames in 757 callbacks over 1.501 s (wall clock expects 72066, ratio 1.008, 96.0 frames/callback)
  ok   device thread rendered more than 1 s of frames in 1.5 s
  ok   suspend (drains in-flight callbacks)
  suspended: 0 frames in 0 callbacks over 0.301 s (wall clock expects 14460, ratio 0.000, 0.0 frames/callback)
  ok   no frame rendered while suspended
  ok   resume
  resumed: 24480 frames in 255 callbacks over 0.500 s (wall clock expects 24005, ratio 1.020, 96.0 frames/callback)
  ok   frames rendered again after resume
  events after run: 0x0
  ok   close (stop_and_drain before free)
  ok   AUDIO accounting back to 0
destroy with a running SYSTEM device
audio: mixer open (48000 Hz, 32 voices, 14720 bytes)
  ok   reopen SYSTEM
  ok   destroy returned
All Android audio device tests passed (0 failures)
exit=0
== abyssal_android_audio_spatial_test
031 android LOW spatial (A065 proof)
  ok   default listener pose valid
  ok   non-unit forward refused
  ok   d=min full
  ok   d=max silent
  ok   farther quieter
  ok   pure right pan
  ok   pure left pan
  ok   near-right: right gain > left
  ok   near louder than far
  ok   mixer fits block
  ok   mixer init
  ok   render near-right
  ok   right channel audible
  ok   right louder than left
  ok   render centre
  ok   non-spatial centre bit-exact
All 031 android spatial checks passed (0 failures)
exit=0
== abyssal_android_steam_alloc_test
  overlap: 4 workers max 4, spills 14410, arena 1590, owner polls 7546534
  child oom: signal 6
  child size: signal 6
  child align: signal 6
070_test_steam_alloc: all checks passed
exit=0
== abyssal_android_steam_audio_test
071 Steam Audio backend (run-time library)
SDK create failure with the library loaded (stub entry points, no SDK needed)
  drained
  undrained: a callback stays inside the allocator gate
  library loaded: Steam Audio 4.8.1
binaural render (measured arena, 16 effects)
  energy left 7.95e+09 right 4.5e+10
forced exhaustion (4 KiB arena): spill, sticky LOW, no NULL to the SDK
  spill: 439 allocations, 16537336 live bytes, peak 16537336
All 071 Steam Audio tests passed (0 failures)
exit=0
```
