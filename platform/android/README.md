# Android runtime — Abyssal Engine

## What it is

The Android platform layer of the Abyssal Engine: a C runtime (NDK) that drives the **same engine
through the same public API** (`abyssal-engine/engine/src/api/engine.h`) as the PC runtime
(`platform/glfw`). It owns the window, the surface lifecycle, input, time and the frame loop; the
engine stays passive (CPU state at create, GPU work only between surface events, one
`abyssal_engine_frame` per displayed frame). Since engine API v10 the engine has no simulation and
draws nothing by itself: the **application** provides its callbacks through the symbol
`abyssal_android_app` (`src/android_app.h`, Q11 of DESIGN-0003); the demo application is
`demo/android_demo_app.c` (rotating triangle, its own pipeline and push constants).

> **Français** : depuis l'API moteur v10, le moteur n'a ni simulation ni dessin intégré :
> l'application fournit ses callbacks via le symbole `abyssal_android_app` (`src/android_app.h`) ;
> le pont garde la boucle Android et appelle `abyssal_engine_frame` (mode piloté par l'engine).

Kotlin is glue only: `MainActivity` is an empty `GameActivity` subclass that loads
`libabyssal_android.so`. No JNI method, no rendering and no engine call in Kotlin.

This directory is an independent git repository nested in `abyssal-engine/platform/android`.

## Layout

```
src/                          C runtime (headers next to their sources)
  android_bridge.c            android_main, lifecycle -> engine events, frame loop, engine create/destroy
  android_app.h               abyssal_android_app: the symbol the application provides (engine callbacks)
  android_surface.c/.h        VK_KHR_surface + VK_KHR_android_surface, vkCreateAndroidSurfaceKHR, drawable size
  android_input.c/.h          pure key/pointer -> engine event mapping (no NDK call: unit tested on the PC)
  android_assets.c/.h         SPIR-V shader descriptions read from the APK assets with AAssetManager
  android_stdio.c/.h          Debug builds: stdout/stderr -> logcat (tag AbyssalStdout)
demo/android_demo_app.c       the demo application (abyssal_android_app: scene, pipeline, draws)
java/abyssal/graphics/mobile/vulkan_engine/MainActivity.kt   thin GameActivity host
tst/010_test_android_input.c  host unit test of android_input.c
tst/run_host_tests.sh         builds and runs it with MSYS2 UCRT64 gcc
CMakeLists.txt                libabyssal_android.so = engine core (unmodified sources) + platform layer
app/build.gradle.kts          Android application module (externalNativeBuild -> ../CMakeLists.txt,
                              Kotlin/Java sources from ../java, shader compile task)
app/src/main/AndroidManifest.xml   MainActivity, lib_name = abyssal_android, configChanges
buildSrc/                     CompileAbyssalShadersTask (glslc -> generated assets)
```

## Architecture

### Who owns what

| Layer | Owns |
|---|---|
| Kotlin `MainActivity` (`java/`) | Nothing but the activity: extends `com.google.androidgamesdk.GameActivity`, loads the `.so` |
| GameActivity native glue | Java <-> native bridge, runs `android_main` on its own thread, buffers input |
| Android runtime (`src/`) | `android_main`, window/surface lifecycle, input mapping, monotonic clock, frame loop, shader loading |
| Engine (`abyssal-engine/engine`) | Simulation (fixed step), render extract, Vulkan device/swapchain/pipeline, presentation |
| App (`apps/00_Abyssal_Engine_Demo`) | Shader **source** (GLSL); compiled to SPIR-V at build time |

The `android_main` thread is the only thread that calls the engine (create, every frame,
destroy). In Debug builds `android_stdio.c` adds one platform thread that copies stdout/stderr to
logcat; it never calls the engine.

### Why Vulkan and not EGL

The mission text mentions "GameActivity and EGL". The engine backend is **Vulkan** (kept for v0) and
it presents itself with `vkQueuePresentKHR` inside `abyssal_engine_frame`, so an EGL context would
not be connected to anything. The host therefore passes:

- `vk_instance_extensions = { VK_KHR_surface, VK_KHR_android_surface }`
- `vk_create_surface` = `vkCreateAndroidSurfaceKHR` on the current `ANativeWindow`
  (the engine destroys the `VkSurfaceKHR` when it processes `ABYSSAL_EV_SURFACE_DESTROYED`)
- `present = NULL` (a non-NULL present would be a second swap)
- `log` -> `__android_log_write` (tag `AbyssalEngine`)

### Lifecycle mapping

| Android (native_app_glue) | Runtime action / engine event |
|---|---|
| `android_main` start | `abyssal_android_app` fills `config.app`; `abyssal_engine_create` (CPU only) runs the app's `init` (shaders read from assets, `abyssal_engine_create_graphics_pipeline`, shader buffers freed) |
| `APP_CMD_INIT_WINDOW` | `ABYSSAL_EV_SURFACE_CREATED` with `ANativeWindow_getWidth/Height` (pixels) |
| `APP_CMD_TERM_WINDOW` | `ABYSSAL_EV_SURFACE_DESTROYED`, delivered by an **immediate** `abyssal_engine_handle_events` (no frame, no step) inside the command handler, so the engine releases the swapchain and `VkSurfaceKHR` while the `ANativeWindow` still exists |
| `APP_CMD_WINDOW_RESIZED`, `APP_CMD_CONTENT_RECT_CHANGED`, `APP_CMD_CONFIG_CHANGED`, plus a size check every loop iteration | `ABYSSAL_EV_SURFACE_RESIZED` when the window size differs from the last size sent |
| `APP_CMD_PAUSE` / `APP_CMD_RESUME` | frames stop / restart; the engine is **not** destroyed (the time gap is absorbed by the engine's catch-up clamp) |
| Back key | `ABYSSAL_EV_QUIT` -> `stats.quit_requested` -> `GameActivity_finish` |
| `android_main` returns (`destroyRequested`) | `abyssal_engine_destroy` (runs the app's `shutdown`, then the engine releases every byte through its host allocator) |

`configChanges` in the manifest keeps the activity alive on rotation / resize: those arrive as
window resizes (`SURFACE_RESIZED`) instead of a full destroy/recreate.

### Frame loop

Owned by the platform (`android_main`):

1. `ALooper_pollOnce` until the queue is empty (timeout 0 when resumed with a window and an engine,
   blocking `-1` otherwise, so a paused app does not spin);
2. GameActivity input buffers -> `android_input.c` -> batch of up to 256 `abyssal_engine_event`;
3. window size check;
4. `abyssal_engine_frame(engine, now_ns, events, count, &stats)` with `now_ns` from
   `clock_gettime(CLOCK_MONOTONIC)`. Inside the call the engine runs the app's `update` per fixed
   step, acquires the image, runs the app's `render` (passes, commands) unless the frame is
   skipped, submits and presents.

A frame is also run while inactive when surface events are pending, so the engine sees them
promptly. A failed frame (status not `RETURN_SUCCESS`) is logged (status +
`abyssal_engine_last_error`) and finishes the activity; skipped frames and a deferred pipeline
build failure (reported once in `stats.pipeline_failure` with a frame status `RETURN_SUCCESS`) are
logged and do not finish it. `host.thread_id` = `gettid()` (engine debug thread check).

### Input (v0)

| Android | Engine event |
|---|---|
| Keyboard keys (letters, digits, Enter, Escape, Del, Tab, Space, F1-F12, arrows, Ctrl/Shift/Alt) | `ABYSSAL_EV_KEY_DOWN/UP`, USB HID usage, `ABYSSAL_MOD_*`, repeat flag |
| D-pad of a non-gamepad device | arrow keys, `DPAD_CENTER` = Enter |
| Gamepad buttons (`BUTTON_*`, D-pad of a gamepad) | `ABYSSAL_EV_GAMEPAD_BUTTON_DOWN/UP`, slot 0, preceded once by `ABYSSAL_EV_GAMEPAD_CONNECTED` |
| First touch pointer (touch screen, mouse, stylus) | left mouse button: `MOUSE_MOVE` + `MOUSE_BUTTON_DOWN`, `MOUSE_MOVE`, `MOUSE_BUTTON_UP` (also on cancel) |
| Mouse hover | `MOUSE_MOVE` |

Not mapped in v0: gamepad axes, scroll, other touch pointers (`engine.h` has no touch event).

## Engine on Android

`CMakeLists.txt` compiles the engine **from its unmodified sources** into the static target
`abyssal_engine_android`:

- engine: `core/return_codes.c`, `core/engine_core.c`, `core/engine_tuning.c`, `core/timing.c`,
  `events/event_queue.c`, `memory/arena.c`, `memory/memory_accounting.c`, `memory/allocator.c`,
  `resources/core/resource_pool.c`, `resources/core/retire_queue.c`, `core/frame/engine_frame.c`,
  `core/frame/frame_serial.c`, `rendering/cmd/command_encoder.c`,
  `api/engine.c`, the `rendering/vulkan/` translation units (renderer, shader, pipeline layout,
  vertex input, pipeline state, graphics pipeline, `vulkan_version.c`), the
  `rendering/description/` validators, `rendering/pipeline/pipeline_store.c`,
  `rendering/gpu/gpu_selection.c` (keep this list in sync with `engine/CMakeLists.txt` and
  `engine/bld/Makefile_engine`);
- not built (not reachable from `engine.h`, desktop-only libraries): `core/threads_manager.c`,
  the library-backed loaders `resources/loader/{png,ogg,font}`, `resources/loader/builtin` and
  `resources/assets/asset_codecs.c` (PC codecs; Android uses `asset_codecs_none.c`). The audio
  side (`audio/audio_mixer.c`, `core/engine_audio.c` and, since Mission 0010, the engine-owned device
  adapter `audio/device/audio_device.c` with the vendored miniaudio) **is** compiled into the Android
  library; `android_bridge.c` does not open audio yet (see the Audio section below).
- from `libs/vulkan_utils`: `vulkan_utils.c` (debug report callback), `vulkan_utils_getters.c`,
  `vulkan_utils_significations.c`. The last one uses enum names removed from modern Vulkan headers
  (`*_RANGE_SIZE`, `*_KHX`): CMake defines them with their historical values for that file only.
  `libs/c_utils` is not needed.


## Audio (Missions 0009, 0010)

Since Mission 0010 the engine owns the audio device: `abyssal_engine_audio_open_device(engine, desc,
ABYSSAL_AUDIO_BACKEND_SYSTEM)` opens a miniaudio playback device (AAudio, else OpenSL ES, both loaded
dynamically by miniaudio: no `aaudio` link) and its data callback only calls the engine mixer render.
The former platform backend `src/android_audio.{c,h}` is removed. `android_bridge.c` still does **not**
open audio (wiring it around `abyssal_engine_create` / `abyssal_engine_destroy` and the activity
pause/resume is a later mission), and there is **no Ogg codec on Android** (`asset_codecs_none.c`),
so no playable audio asset exists there yet. Out of scope: streaming, spatial 3D, effects, buses
(`engine-contract.md` §8.21).

### On-device native test (no APK)

`tst/run_device_tests.sh` cross-compiles the engine and `tst/030_test_android_audio_device.c` with
the NDK CMake toolchain (`-DABYSSAL_ANDROID_DEVICE_TESTS=ON`: plain executables, the GameActivity
library is not built in this mode), pushes them to `/data/local/tmp/abyssal_tests` with `adb`, runs
them and removes them. Nothing is installed on the phone. Paths come from the environment only:
`ANDROID_SDK_ROOT` (default `$LOCALAPPDATA/Android/Sdk`), `ANDROID_NDK_HOME` (default: highest NDK
of the SDK), `ANDROID_CMAKE` (default: highest SDK CMake), `ANDROID_SERIAL`, `ABYSSAL_ANDROID_ABI`
(default `arm64-v8a`), `ABYSSAL_ANDROID_API` (default 33 = `minSdk`), `ABYSSAL_ENGINE_DIR`,
`ABYSSAL_LIBS_DIR`, `OUT`, `BUILD_ONLY=1`. Requirements on the PC: SDK platform-tools, an NDK and
the SDK CMake (Android Studio SDK Manager); on the phone: USB debugging authorised.

The test opens a headless engine, then the NULL and SYSTEM devices through the public API: device
name, driver, actual rate, frames rendered by the device thread against the wall clock, no frame
while suspended, frames again after resume, AUDIO accounting back to 0 after close, destroy with a
running device. It renders silence (no voice). Mission 0010 result on a Nothing Phone A065
(Android 16, API 36, arm64-v8a, NDK 30.0.16248370): SYSTEM = `AAudio`, 48000 Hz, 96-frame
callbacks, frames/wall-clock ratio 1.007, all checks passed. Not verified: the GameActivity APK
(Gradle) build, reroute/hot-plug (headset, Bluetooth), OpenSL ES fallback, other ABIs.

Vulkan 1.1 is the minimum: the manifest declares `android.hardware.vulkan.version` `0x00401000`
(required, so stores filter older devices) and the engine refuses a loader or a GPU below 1.1 at
the first surface (`GRAPHICS_VULKAN_VERSION_EXCEPTION`).

Vulkan headers come from the NDK sysroot; the system loader `libvulkan.so` is linked. The `.so`
needs only `libandroid`, `liblog`, `libvulkan`, `libm`, `libdl`, `libc`. No GLFW anywhere.
GameActivity's glue comes from the prefab module `game-activity_static` (C++, hence
`ANDROID_STL=c++_static`), linked with `-Wl,-u,GameActivity_onCreate` so the symbol the Java side
looks up is kept.

## Build

Requirements: Android SDK with NDK **27.0.12077973** (pinned `ndkVersion`), CMake 3.22.1,
JDK 17+ (Android Studio's `jbr`), network or a warm Gradle cache (AGP 8.10.1, Gradle 8.11.1,
`androidx.games:games-activity:1.2.2`). compileSdk 35, minSdk 33, ABIs `arm64-v8a` and `x86_64`.
The workspace must contain `abyssal-engine/`, `libs/vulkan_utils/` and
`apps/00_Abyssal_Engine_Demo/src/shaders/`.

```bash
cd abyssal-engine/platform/android
./gradlew assembleDebug            # APK: app/build/outputs/apk/debug/app-debug.apk
```

On MSYS2 the `gradlew` script may not detect the shell (`uname` = `MSYS_NT`) and fail with
`ClassNotFoundException: org.gradle.wrapper.GradleWrapperMain`; launch the wrapper jar directly:

```bash
JAVA_HOME="C:/Program Files/Android/Android Studio/jbr" \
"$JAVA_HOME/bin/java" -classpath "$(cygpath -m "$PWD")/gradle/wrapper/gradle-wrapper.jar" \
    org.gradle.wrapper.GradleWrapperMain assembleDebug
```

Android Studio: open this directory and build/run normally.

Gradle properties:

- `-Pabyssal.workspaceDir=<path>`: workspace root (default `../../..` from this repo; needed when
  building from a checkout outside the workspace, e.g. a git worktree);
- `-Pabyssal.shaderDir=<path>`: GLSL directory (default
  `<workspace>/apps/00_Abyssal_Engine_Demo/src/shaders`).

### Shaders

The application owns the shader code; the engine owns the pipeline and has no GLSL compiler and no
file IO. Workspace canonical policy (PC `glslangValidator`, generated `.spv` not committed): `abyssal-engine/docs/CONVENTIONS.md` §6 (SPIR-V build policy). `compileAbyssalShaders` (`buildSrc/`) runs the NDK's
`shader-tools/<host>/glslc --target-env=vulkan1.0` on `triangle.vert` and `base.frag` and registers
the output as generated assets, packaged as `assets/shaders/triangle.vert.spv` and
`assets/shaders/base.frag.spv`. Nothing generated is committed. The demo application's `init`
(`demo/android_demo_app.c`, run inside `abyssal_engine_create`) lists them in a table
(`android_shader_asset`: stage, asset path, entry point `main`), `android_assets_load_shaders` reads
each one with `AAssetManager` (the bridge passes the `AAssetManager` in `abyssal_android_context`)
into one `abyssal_engine_shader_desc` and creates the application's pipeline with
`abyssal_engine_create_graphics_pipeline` (engine API v10: no `config.graphics_pipeline`): one push
constant range, VERTEX stage, offset 0, 8 bytes (`angle`, `aspect` of `triangle.vert`, pushed by
the app's `render`), no descriptor set, no vertex input (`gl_VertexIndex` only), default states
(triangle list, fill, back-face culling, clockwise, no depth test, no blending, 1 sample), one
swapchain colour attachment. The engine copies the whole description, SPIR-V and entry points
included (the buffers are freed right after); `config.allocator` stays zero (engine default host
allocator).

## Testing

Host unit test of the input mapping (PC, MSYS2 UCRT64 gcc, NDK headers via `-idirafter`):

```bash
export PATH=/c/msys64/ucrt64/bin:$PATH; unset TMPDIR; export TMP=$LOCALAPPDATA/Temp TEMP=$LOCALAPPDATA/Temp
bash tst/run_host_tests.sh         # ABYSSAL_ENGINE_DIR / ANDROID_NDK_HOME override the defaults
```

Device or emulator:

```bash
adb install -r app/build/outputs/apk/debug/app-debug.apk
adb shell am start -n abyssal.graphics.mobile.vulkan_engine/.MainActivity
adb logcat -s AbyssalAndroid AbyssalEngine AbyssalStdout
```

Expected log: `engine ... created`, `APP_CMD_INIT_WINDOW -> SURFACE_CREATED WxH`,
`first frame rendered`, periodic `stats:` lines; on Home: `APP_CMD_PAUSE`,
`APP_CMD_TERM_WINDOW -> SURFACE_DESTROYED`; on Back: `finishing activity (quit requested)`,
`engine destroyed`, `android_main: end`.

## Verification status (2026-11-25)

Emulator `Medium_Phone_API_36.1` (Android 16, x86_64, gfxstream Vulkan on the host NVIDIA GPU):
install + start OK; engine created; first frame rendered; ~600 frames/s; triangle visible and
rotating (screenshots); Enter changes the clear colour and Space pauses the rotation (key input
path); Home -> `SURFACE_DESTROYED`, relaunch -> `SURFACE_CREATED` and rendering again; rotation ->
`SURFACE_RESIZED` 2400x1080 and back, no crash; Back -> quit -> engine destroyed. No
`VUID`/`VK_ERROR` in logcat (validation layers are not packaged, `settings.debug = 0`).
Not run on a physical ARM device.

## Known limits (v0)

- **Landscape is distorted** (no swapchain pre-rotation): after a rotation the engine recreates the
  swapchain from `currentExtent`/`currentTransform`, but the image stays in the panel's native
  (portrait) size and is stretched to the landscape window (emulator SurfaceFlinger:
  layer bounds 1080x2400, display scale 2.22 x 0.45). A correct fix needs the renderer to handle
  `currentTransform` (swap extent + rotate clip space), i.e. an engine/shader-contract change.
- The demo triangle is sized for landscape windows: in portrait its vertices go past the left/right
  edges (aspect = width/height < 1).
- Gamepad axes, scroll and multi-touch are not mapped.
- Renderer diagnostics use `printf`: visible in logcat only in Debug builds (`android_stdio.c`).
- The present mode is chosen by the engine; on the emulator the frame rate is not vsync-limited.
