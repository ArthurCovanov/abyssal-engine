#!/usr/bin/env bash
# check_frame_alloc.sh - static gate for "zero allocation in the frame path".
# Usage: check_frame_alloc.sh <engine_dir>
#  1. engine/src/{api,core,events,simulation,memory,rendering/description,rendering/pipeline}/*.c: no malloc/calloc/realloc/
#     strdup/strndup/free call at all: every host byte goes through the host
#     allocator hook (memory/allocator.h), on the creation path only. The one
#     exception is memory/allocator.c, the engine default allocator (the C
#     library behind the hook when the host gives none).
#  2. vulkan_renderer.c: the bodies of renderer_render and recordCommandBuffer
#     (the per-frame GPU path) call no allocator. Swapchain recreation
#     (createSwapchainLevelObjects) is the documented exception.
# The runtime counterpart is tst/016_test_frame_alloc.c (--wrap=malloc...).
set -euo pipefail

if [ "${1:-}" = "" ]; then
	echo "usage: $0 <engine_dir>" >&2
	exit 2
fi
ENGINE_DIR=$1
ALLOC_RE='(^|[^A-Za-z0-9_])(malloc|calloc|realloc|strdup|strndup|free)[[:space:]]*\('
fail=0

# Drop comment-only lines (// ..., /* ..., * ...) before matching.
code_lines() { grep -nvE '^[[:space:]]*(//|/\*|\*)' "$1" || true; }

for dir in api core events simulation memory rendering/description rendering/pipeline; do
	for f in "${ENGINE_DIR}/src/${dir}"/*.c; do
		[ -f "$f" ] || continue
		case "$f" in */threads_manager.c) continue ;; esac  # kept, not wired in the frame (design D7)
		case "$f" in */memory/allocator.c) continue ;; esac   # the default allocator behind the hook (DESIGN-0003)
		hits=$(code_lines "$f" | grep -E "${ALLOC_RE}" || true)
		if [ -n "$hits" ]; then
			fail=1
			printf '%s\n' "$hits" | sed "s|^|${f}:|"
		fi
	done
done

RENDERER="${ENGINE_DIR}/src/rendering/vulkan/vulkan_renderer.c"
check_body() {
	# $1 = regex of the definition line; body = up to the first line that is exactly "}"
	local body
	body=$(awk -v re="$1" '$0 ~ re {on=1} on {print FNR": "$0} on && /^}\r?$/ {exit}' "$RENDERER")
	if [ -z "$body" ]; then
		echo "${RENDERER}: function matching '$1' not found" >&2
		fail=1
		return
	fi
	local hits
	hits=$(printf '%s\n' "$body" | grep -vE '^[0-9]+: [[:space:]]*(//|/\*|\*)' | grep -E "${ALLOC_RE}" || true)
	if [ -n "$hits" ]; then
		fail=1
		printf '%s\n' "$hits" | sed "s|^|${RENDERER}:|"
	fi
	echo "  checked $(printf '%s\n' "$body" | wc -l) lines of $(printf '%s\n' "$body" | head -1 | sed 's/^[0-9]*: //')"
}
check_body '^AbyssalReturnInfo renderer_render[(]'
check_body '^static int recordCommandBuffer[(]'

if [ "$fail" -ne 0 ]; then
	echo "Frame-path allocation check: FAILED (allocation calls listed above)"
	exit 1
fi
echo "Frame-path allocation check: OK"
