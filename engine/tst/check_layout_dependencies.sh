#!/usr/bin/env bash
# Incremental check after unit_tests: query existing objects, never rebuild or
# touch the header. GNU make -q returns 1 for stale and 2 for an error.
set -eu
cd "$(dirname "$0")/.."
make_cmd=(make)
case $(uname -s) in MINGW*|MSYS*|CYGWIN*) make_cmd=(bash build_win.sh);; esac
check_dep() {
  local obj=$1 header=$2 rc=0
  [[ -f $obj ]] || { echo "Missing $obj: build unit_tests first" >&2; exit 1; }
  "${make_cmd[@]}" -q "$obj"
  "${make_cmd[@]}" -q -W "$header" "$obj" || rc=$?
  if [[ $rc != 1 ]]; then
    echo "Expected $header to invalidate $obj; make -q returned $rc" >&2
    exit 1
  fi
}
for unit in engine_core engine_buffers; do
  check_dep "obj/abyssal_engine/$unit.o" src/core/engine_core.h
done
for unit in device swapchain frame commands; do
  check_dep "obj/unit/test_hooks/renderer_$unit.o" src/rendering/vulkan/renderer/renderer_internal.h
done
printf '%s\n' 'Incremental dependencies: engine layout and four renderer test hooks OK'
