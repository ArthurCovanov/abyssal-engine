#!/usr/bin/env bash
# Headless incremental-build regression: these two units must agree on the
# private engine layout, even if only the defining header changes.
set -eu
cd "$(dirname "$0")/.."
make_cmd=(make)
case $(uname -s) in MINGW*|MSYS*|CYGWIN*) make_cmd=(bash build_win.sh);; esac
for unit in engine_core engine_buffers; do
  obj="obj/abyssal_engine/$unit.o"
  "${make_cmd[@]}" "$obj"
  "${make_cmd[@]}" -q "$obj" # baseline up to date
  rc=0
  "${make_cmd[@]}" -q -W src/core/engine_core.h "$obj" || rc=$?
  if [[ $rc != 1 ]]; then
    echo "Expected engine_core.h to invalidate $obj; make -q returned $rc" >&2
    exit 1
  fi
done
printf '%s\n' 'engine layout header invalidates both translation units: OK'
