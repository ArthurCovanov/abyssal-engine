#!/usr/bin/env bash
# Host (PC) build and run of the Android input mapping unit test.
#
# Compiles src/android_input.c + tst/010_test_android_input.c with the MSYS2 / gcc
# host compiler. Only <android/input.h> and <android/keycodes.h> constants are used:
# the NDK sysroot is added with -idirafter, after the host system headers.
#
# Environment:
#   ABYSSAL_ENGINE_DIR  engine root (default: <script dir>/../../../engine)
#   ANDROID_NDK_HOME    NDK root (default: $LOCALAPPDATA/Android/Sdk/ndk/27.0.12077973)
#   CC                  host compiler (default: gcc)
#
# Exit code = test result (0 = all checks passed).
set -eu

die() { echo "run_host_tests: error: $*" >&2; exit 1; }

# Native (Windows) path for tools that do not translate MSYS paths.
native() {
	if command -v cygpath >/dev/null 2>&1; then
		cygpath -m "$1"
	else
		printf '%s\n' "$1"
	fi
}

HERE="$(cd "$(dirname "$0")" && pwd)"
ROOT="$(cd "$HERE/.." && pwd)"

ENGINE_DIR="${ABYSSAL_ENGINE_DIR:-$HERE/../../../engine}"
[ -d "$ENGINE_DIR" ] || die "engine directory not found: $ENGINE_DIR (set ABYSSAL_ENGINE_DIR)"
ENGINE_DIR="$(cd "$ENGINE_DIR" && pwd)"
[ -f "$ENGINE_DIR/src/api/engine.h" ] || die "engine.h not found in $ENGINE_DIR/src/api (set ABYSSAL_ENGINE_DIR)"

NDK_DIR="${ANDROID_NDK_HOME:-${LOCALAPPDATA:-$HOME/AppData/Local}/Android/Sdk/ndk/27.0.12077973}"
SYSROOT_INC="$NDK_DIR/toolchains/llvm/prebuilt/windows-x86_64/sysroot/usr/include"
[ -f "$SYSROOT_INC/android/input.h" ] || die "android/input.h not found under $SYSROOT_INC (set ANDROID_NDK_HOME)"

CC="${CC:-gcc}"
OUT_DIR="$ROOT/tst/out"
mkdir -p "$OUT_DIR"
EXE="$OUT_DIR/010_test_android_input.exe"

echo "compiling with $("$CC" --version | head -n 1)"
"$CC" -std=c11 -Wall -Wextra -Werror \
	-I "$(native "$ROOT/src")" \
	-I "$(native "$ENGINE_DIR/src")" \
	-I "$(native "$ENGINE_DIR/src/api")" \
	-idirafter "$(native "$SYSROOT_INC")" \
	"$(native "$ROOT/src/android_input.c")" \
	"$(native "$ROOT/tst/010_test_android_input.c")" \
	-o "$(native "$EXE")"

echo "running $EXE"
"$(native "$EXE")"
