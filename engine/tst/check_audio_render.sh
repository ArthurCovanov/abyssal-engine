#!/usr/bin/env bash
set -eu
src=$(cd "$1/src" && pwd)
# Use native paths for UCRT64 compiler arguments.
if command -v cygpath >/dev/null; then src=$(cygpath -m "$src"); fi
tmp=$(mktemp -d); trap 'rm -f "$tmp/mixer.o" "$tmp/control.c"; rmdir "$tmp"' EXIT
check() (
    cd "$tmp"
    "${CC:-cc}" -std=c11 -O0 -fno-builtin -I"$src" -c "$1" -o mixer.o || exit 2
    symbols=$(nm -u mixer.o) || exit 2
    bad=$(printf '%s\n' "$symbols" | awk 'NF && $NF !~ /^_?memset$/ { print $NF }')
    if [ -n "$bad" ]; then printf 'unaudited render dependency: %s\n' "$bad"; exit 1; fi
)
check "$src/audio/audio_mixer.c"
printf '%s\n' '#include "audio/audio_mixer.c"' 'extern int nanosleep(const void*, void*);' 'int injected(void) { return nanosleep' '(0,0); }' > "$tmp/control.c"
rc=0; message=$(check control.c) || rc=$?
[ "$rc" = 1 ] && [[ "$message" == *nanosleep* ]] || { echo 'rule 7 negative control failed'; exit 1; }
echo 'rule 7: compiled mixer closure clean; split-line nanosleep rejected'
