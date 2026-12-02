#!/bin/bash
# Windows/MSYS2 UCRT64 build wrapper: overrides Makefile vars from the command line (Makefile untouched)
_usr_local=$(command -v cygpath >/dev/null 2>&1 && cygpath -m /usr/local || echo "${MSYSTEM_PREFIX:-C:/msys64/usr/local}")
_tmp_dir=$(command -v cygpath >/dev/null 2>&1 && cygpath -m /tmp || echo "/tmp")
_ucrt_bin=$(command -v cygpath >/dev/null 2>&1 && cygpath -m "${MSYSTEM_PREFIX:-/ucrt64}/bin" || echo "/c/msys64/ucrt64/bin")

export PATH="${_ucrt_bin}:/usr/bin:$PATH" MSYSTEM=UCRT64
unset TMPDIR
U="${ABYSSAL_LOCAL_PREFIX:-$_usr_local}"
TMP="${TMP:-$_tmp_dir}"
TEMP="${TEMP:-$_tmp_dir}"
PREFIX="$U"

exec make "$@" TMP="$TMP" TEMP="$TEMP" PKGCMD="pkg-config" PREFIX="$PREFIX" PC_PREFIX="/usr/local" \
  PKGCCFLAGS_LOCAL="-I$U/include/c_utils -I$U/include/vulkan_utils" \
  PKGCCFLAGS_THIRD_PARTY="-I$U/include -I$U/include -I$U/include/sqlite -I$U/include/inih" \
  PKGCLIBS_LOCAL="-L$U/lib -Wl,-Bstatic -lc_utils -lvulkan_utils -Wl,-Bdynamic" \
  PKGCLIBS_THIRD_PARTY="-L$U/lib -Wl,-Bstatic -lsqlite -linih -Wl,-Bdynamic" \
  PKGCCFLAGS_CATCH2="-I$U/include" \
  PKGCLIBS_CATCH2="-L$U/lib -Wl,-Bstatic -lcatch2 -Wl,-Bdynamic"
