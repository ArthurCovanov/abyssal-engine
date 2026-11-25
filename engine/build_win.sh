#!/bin/bash
# Windows/MSYS2 UCRT64 build wrapper: overrides Makefile vars from the command line (Makefile untouched)
export PATH=/c/msys64/ucrt64/bin:/c/msys64/usr/bin:$PATH MSYSTEM=UCRT64
unset TMPDIR
U=C:/msys64/usr/local
exec make "$@" TMP=C:/msys64/tmp TEMP=C:/msys64/tmp PKGCMD="pkg-config" PREFIX=C:/msys64/usr/local PC_PREFIX=/usr/local   PKGCCFLAGS_LOCAL="-I$U/include/c_utils -I$U/include/vulkan_utils"   PKGCCFLAGS_THIRD_PARTY="-I$U/include -I$U/include -I$U/include/sqlite -I$U/include/inih"   PKGCLIBS_LOCAL="-L$U/lib -Wl,-Bstatic -lc_utils -lvulkan_utils -Wl,-Bdynamic"   PKGCLIBS_THIRD_PARTY="-L$U/lib -Wl,-Bstatic -lsqlite -linih -Wl,-Bdynamic"   PKGCCFLAGS_CATCH2="-I$U/include"   PKGCLIBS_CATCH2="-L$U/lib -Wl,-Bstatic -lcatch2 -Wl,-Bdynamic"
