#!/bin/bash
# Windows/MSYS2 build wrapper: overrides Makefile vars from the command line (Makefile untouched).
# Run it from an MSYS2 shell (UCRT64 by default). No machine-specific path: everything is derived
# from the running MSYS2 environment:
#   toolchain bin  = $MSYSTEM_PREFIX/bin (default /ucrt64/bin)
#   install prefix = `cygpath -m /usr/local` (native path), override with ABYSSAL_LOCAL_PREFIX=<dir>
#   temp directory = `cygpath -m /tmp` (native tools reject a POSIX TMPDIR)
# The installed libraries are -isystem: their headers stay out of the engine warning set.
MSYSTEM_PREFIX="${MSYSTEM_PREFIX:-/ucrt64}"
export PATH="$MSYSTEM_PREFIX/bin:/usr/bin:$PATH" MSYSTEM="${MSYSTEM:-UCRT64}"
unset TMPDIR
U="${ABYSSAL_LOCAL_PREFIX:-$(cygpath -m /usr/local)}"
T="$(cygpath -m /tmp)"
exec make "$@" TMP="$T" TEMP="$T" PKGCMD="pkg-config" PREFIX="$U" PC_PREFIX=/usr/local \
  PKGCCFLAGS_LOCAL="-isystem $U/include/c_utils -isystem $U/include/vulkan_utils" \
  PKGCCFLAGS_THIRD_PARTY="-isystem $U/include -isystem $U/include/sqlite -isystem $U/include/inih" \
  PKGCLIBS_LOCAL="-L$U/lib -Wl,-Bstatic -lc_utils -lvulkan_utils -Wl,-Bdynamic" \
  PKGCLIBS_THIRD_PARTY="-L$U/lib -Wl,-Bstatic -lsqlite -linih -Wl,-Bdynamic" \
  PKGCCFLAGS_CATCH2="-isystem $U/include" \
  PKGCLIBS_CATCH2="-L$U/lib -Wl,-Bstatic -lcatch2 -Wl,-Bdynamic"
