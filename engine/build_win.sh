#!/bin/bash
# Windows/MSYS2 build wrapper: overrides Makefile vars from the command line (Makefile untouched).
# Run it from any bash on Windows (see below) or Linux. No machine-specific path: everything is derived
# from the running MSYS2 environment:
#   toolchain bin  = $MSYSTEM_PREFIX/bin (genuine MSYS2 UCRT64 shell, checked by bld/msys2_env.sh)
#   install prefix = `cygpath -m /usr/local` (native path), override with ABYSSAL_LOCAL_PREFIX=<dir>
#   temp directory = `cygpath -m /tmp` (native tools reject a POSIX TMPDIR)
# The installed libraries are -isystem: their headers stay out of the engine warning set.
# Outside a genuine MSYS2 UCRT64 shell (Git Bash, MSYS...) the script re-executes itself there, or stops
# with an actionable message (bld/msys2_env.sh). Linux: unchanged, native tools.
. "$(dirname "$0")/bld/msys2_env.sh" && msys2_enter "$0" "$@" || exit 2
unset TMPDIR
# Native path when cygpath exists (MSYS2/Cygwin); the POSIX path as-is elsewhere (Linux, other shells)
native_path() { if command -v cygpath >/dev/null 2>&1; then cygpath -m "$1"; else printf '%s\n' "$1"; fi; }
U="${ABYSSAL_LOCAL_PREFIX:-$(native_path /usr/local)}"
T="$(native_path "${TMPDIR:-/tmp}")"
exec make "$@" TMP="$T" TEMP="$T" PKGCMD="pkg-config" PREFIX="$U" PC_PREFIX=/usr/local \
  PKGCCFLAGS_LOCAL="-isystem $U/include/c_utils -isystem $U/include/vulkan_utils" \
  PKGCCFLAGS_THIRD_PARTY="-isystem $U/include -isystem $U/include/sqlite -isystem $U/include/inih" \
  PKGCLIBS_LOCAL="-L$U/lib -Wl,-Bstatic -lc_utils -lvulkan_utils -Wl,-Bdynamic" \
  PKGCLIBS_THIRD_PARTY="-L$U/lib -Wl,-Bstatic -lsqlite -linih -Wl,-Bdynamic" \
  PKGCCFLAGS_CATCH2="-isystem $U/include" \
  PKGCLIBS_CATCH2="-L$U/lib -Wl,-Bstatic -lcatch2 -Wl,-Bdynamic"
