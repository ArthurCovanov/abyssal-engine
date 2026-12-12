#!/usr/bin/env bash
# run_device_tests.sh - cross-compile the native Android tests (arm64-v8a by default) with the NDK
# and run them on a USB device through adb (Mission 0010). No APK is installed; the binaries are
# pushed to /data/local/tmp/abyssal_tests and removed after the run.
#
# Environment (no path is hard-coded in the repository):
#   ANDROID_SDK_ROOT     Android SDK root (default: $ANDROID_HOME, then $LOCALAPPDATA/Android/Sdk)
#   ANDROID_NDK_HOME     NDK root (default: the highest version under $ANDROID_SDK_ROOT/ndk)
#   ANDROID_CMAKE        cmake executable (default: highest $ANDROID_SDK_ROOT/cmake/*/bin/cmake, then PATH)
#   ANDROID_SERIAL       adb device serial (default: the only connected device)
#   ABYSSAL_ANDROID_ABI  ABI (default arm64-v8a), ABYSSAL_ANDROID_API (default 33: app/build.gradle.kts minSdk)
#   ABYSSAL_ENGINE_DIR   engine module (default: <repo>/../../engine, i.e. the abyssal-engine checkout)
#   ABYSSAL_LIBS_DIR     workspace libs/ (default: <engine>/../../libs)
#   OUT                  build directory (default: <repo>/build-device-tests, gitignored)
#   BUILD_ONLY=1         compile only, do not run on a device
#   ABYSSAL_STEAM_AUDIO_LIBRARY_DIR  directory of the SDK's libphonon.so for this ABI (Mission 0011, optional):
#                        pushed next to the tests for 071, which then REQUIRES it; without it 071 is skipped (77)
#
# Exit code: 0 when every test built (and passed on the device unless BUILD_ONLY=1).
set -eu

die() { echo "run_device_tests: error: $*" >&2; exit 1; }
native() { if command -v cygpath >/dev/null 2>&1; then cygpath -m "$1"; else printf '%s\n' "$1"; fi; }
exe() { if [ -x "$1.exe" ]; then printf '%s\n' "$1.exe"; else printf '%s\n' "$1"; fi; }
highest() { ls -1d "$1"/*/ 2>/dev/null | sed 's:/*$::' | sort -V | tail -1; }

HERE="$(cd "$(dirname "$0")" && pwd)"
ROOT="$(cd "$HERE/.." && pwd)"

SDK="${ANDROID_SDK_ROOT:-${ANDROID_HOME:-}}"
if [ -z "$SDK" ] && [ -n "${LOCALAPPDATA:-}" ]; then SDK="$(native "$LOCALAPPDATA")/Android/Sdk"; fi
[ -n "$SDK" ] && [ -d "$SDK" ] || die "Android SDK not found: set ANDROID_SDK_ROOT"
NDK="${ANDROID_NDK_HOME:-$(highest "$SDK/ndk")}"
[ -f "$NDK/build/cmake/android.toolchain.cmake" ] || die "NDK not found: set ANDROID_NDK_HOME"
CMAKE="${ANDROID_CMAKE:-}"
if [ -z "$CMAKE" ]; then
	sdk_cmake="$(highest "$SDK/cmake")"
	if [ -n "$sdk_cmake" ]; then CMAKE="$(exe "$sdk_cmake/bin/cmake")"; else CMAKE="$(command -v cmake || true)"; fi
fi
[ -n "$CMAKE" ] || die "cmake not found: set ANDROID_CMAKE"
NINJA="$(exe "$(dirname "$CMAKE")/ninja")"
[ -x "$NINJA" ] || NINJA="$(command -v ninja || true)"
[ -n "$NINJA" ] || die "ninja not found next to cmake or on PATH"
ADB="$(exe "$SDK/platform-tools/adb")"

ABI="${ABYSSAL_ANDROID_ABI:-arm64-v8a}"
API="${ABYSSAL_ANDROID_API:-33}"
ENGINE_DIR="${ABYSSAL_ENGINE_DIR:-$ROOT/../../engine}"
[ -f "$ENGINE_DIR/src/api/engine.h" ] || die "engine not found at $ENGINE_DIR: set ABYSSAL_ENGINE_DIR"
ENGINE_DIR="$(cd "$ENGINE_DIR" && pwd)"
LIBS_DIR="${ABYSSAL_LIBS_DIR:-$ENGINE_DIR/../../libs}"
[ -f "$LIBS_DIR/vulkan_utils/inc/vulkan_utils.h" ] || die "libs not found at $LIBS_DIR: set ABYSSAL_LIBS_DIR"
LIBS_DIR="$(cd "$LIBS_DIR" && pwd)"
OUT="${OUT:-$ROOT/build-device-tests}"

echo "NDK    : $NDK"
echo "cmake  : $CMAKE"
echo "engine : $ENGINE_DIR"
echo "ABI    : $ABI (android-$API)"

"$CMAKE" -S "$(native "$ROOT")" -B "$(native "$OUT")" -G Ninja \
	-DCMAKE_MAKE_PROGRAM="$(native "$NINJA")" \
	-DCMAKE_TOOLCHAIN_FILE="$(native "$NDK")/build/cmake/android.toolchain.cmake" \
	-DANDROID_ABI="$ABI" -DANDROID_PLATFORM="android-$API" -DCMAKE_BUILD_TYPE=Release \
	-DABYSSAL_ENGINE_DIR="$(native "$ENGINE_DIR")" -DABYSSAL_LIBS_DIR="$(native "$LIBS_DIR")" \
	-DABYSSAL_ANDROID_DEVICE_TESTS=ON
"$CMAKE" --build "$(native "$OUT")" 2>&1 | tee "$OUT/build.log"
# The engine/libs Vulkan side has known clang-only warnings (outside this test's scope): report them,
# but the audio path (engine audio, device adapter, miniaudio, these tests) must build without any.
warnings=$(grep -c "warning:" "$OUT/build.log" || true)
audio_warnings=$(grep -E "(src/audio/|core/engine_audio|/tst/)[^ ]*: warning:" "$OUT/build.log" | wc -l | tr -d ' ')
echo "build warnings: $warnings total, $audio_warnings in the audio path"
[ "$audio_warnings" = 0 ] || die "the Android audio path has warnings"

[ "${BUILD_ONLY:-0}" = 1 ] && { echo "BUILD_ONLY=1: not run"; exit 0; }
[ -x "$ADB" ] || die "adb not found in $SDK/platform-tools"
serial_args=()
if [ -n "${ANDROID_SERIAL:-}" ]; then serial_args=(-s "$ANDROID_SERIAL"); fi
state="$("$ADB" "${serial_args[@]}" get-state 2>&1 || true)"
[ "$state" = device ] || die "no authorised adb device ($state)"
echo "device : $("$ADB" "${serial_args[@]}" shell getprop ro.product.model | tr -d '\r') (Android $("$ADB" "${serial_args[@]}" shell getprop ro.build.version.release | tr -d '\r'), API $("$ADB" "${serial_args[@]}" shell getprop ro.build.version.sdk | tr -d '\r'), $("$ADB" "${serial_args[@]}" shell getprop ro.product.cpu.abi | tr -d '\r'))"

REMOTE=/data/local/tmp/abyssal_tests
"$ADB" "${serial_args[@]}" shell mkdir -p "$REMOTE"
rc=0
steam_env=""
if [ -n "${ABYSSAL_STEAM_AUDIO_LIBRARY_DIR:-}" ]; then
	[ -f "$ABYSSAL_STEAM_AUDIO_LIBRARY_DIR/libphonon.so" ] || die "no libphonon.so in $ABYSSAL_STEAM_AUDIO_LIBRARY_DIR"
	"$ADB" "${serial_args[@]}" push "$(native "$ABYSSAL_STEAM_AUDIO_LIBRARY_DIR/libphonon.so")" "$REMOTE/libphonon.so" >/dev/null
	steam_env="LD_LIBRARY_PATH=$REMOTE ABYSSAL_TEST_STEAM_AUDIO_REQUIRED=1 "
fi
for test in abyssal_android_audio_device_test abyssal_android_audio_spatial_test abyssal_android_steam_alloc_test \
            abyssal_android_steam_audio_test; do
	"$ADB" "${serial_args[@]}" push "$(native "$OUT/$test")" "$REMOTE/$test" >/dev/null
	"$ADB" "${serial_args[@]}" shell chmod 755 "$REMOTE/$test"
	echo "== $test"
	env_prefix=""
	[ "$test" = abyssal_android_steam_audio_test ] && env_prefix=$steam_env
	"$ADB" "${serial_args[@]}" shell "cd $REMOTE && ${env_prefix}$REMOTE/$test; echo exit=\$?" | tr -d '\r' | tee "$OUT/$test.log"
	if grep -qx "exit=77" "$OUT/$test.log"; then
		echo "   ($test skipped: library absent)"
	else
		grep -qx "exit=0" "$OUT/$test.log" || rc=1
	fi
done
"$ADB" "${serial_args[@]}" shell rm -rf "$REMOTE"
exit $rc
