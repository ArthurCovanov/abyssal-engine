#!/usr/bin/env bash
# check_frame_alloc.sh - static gate for "zero allocation in the frame path".
# Usage: check_frame_alloc.sh <engine_dir>
#  1. engine/src/{api,core,core/frame,events,memory,resources/core,rendering/description,rendering/pipeline,
#     rendering/cmd,rendering/buffer,rendering/gpu_memory}/*.c (resources/core = pool + retire queue, run by
#     frame_begin since S3; buffer + gpu_memory = buffers and the GPU allocator since S4) and the Vulkan
#     buffer / GPU memory backend files (rendering/vulkan/vulkan_buffer.c, vulkan_gpu_memory.c):
#     no malloc/calloc/realloc/
#     strdup/strndup/free call at all: every host byte goes through the host
#     allocator hook (memory/allocator.h), on the creation path only. The one
#     exception is memory/allocator.c, the engine default allocator (the C
#     library behind the hook when the host gives none).
#  2. vulkan_renderer.c: the bodies of the per-frame backend functions of
#     engine API v10 (renderer_frame_wait, renderer_frame_acquire,
#     renderer_pass_begin / _end, renderer_cmd_*, renderer_frame_end) and of
#     the deferred destruction (renderer_unregister_pipeline,
#     renderer_release_pipeline) call no
#     allocator. Swapchain recreation (recreateSwapchainInFrame ->
#     createSwapchainLevelObjects, on OUT_OF_DATE / SUBOPTIMAL / resize) is the
#     documented exception.
# The runtime counterparts are tst/016_test_frame_alloc.c (--wrap=malloc,
# headless, both frame modes) and tst/033_test_frame_state_machine.c (rendered
# frames with passes and commands on the fake renderer, both modes).
set -euo pipefail

if [ "${1:-}" = "" ]; then
	echo "usage: $0 <engine_dir>" >&2
	exit 2
fi
ENGINE_DIR=$1
# A member call (backend.free(...), backend->free(...)) is a hook, not the C library: not matched
ALLOC_RE='(^|[^A-Za-z0-9_.>])(malloc|calloc|realloc|strdup|strndup|free)[[:space:]]*\('
fail=0

# Drop comment-only lines (// ..., /* ..., * ...) before matching.
code_lines() { grep -nvE '^[[:space:]]*(//|/\*|\*)' "$1" || true; }

for dir in api core core/frame events memory resources/core rendering/description rendering/pipeline rendering/cmd            rendering/buffer rendering/gpu_memory; do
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

# S4: the Vulkan buffer + GPU memory backend never call the C library allocator
for f in "${ENGINE_DIR}/src/rendering/vulkan/vulkan_buffer.c" "${ENGINE_DIR}/src/rendering/vulkan/vulkan_gpu_memory.c"; do
	[ -f "$f" ] || { echo "$f: missing" >&2; fail=1; continue; }
	hits=$(code_lines "$f" | grep -E "${ALLOC_RE}" || true)
	if [ -n "$hits" ]; then
		fail=1
		printf '%s
' "$hits" | sed "s|^|${f}:|"
	fi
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
check_body '^AbyssalReturnInfo renderer_frame_wait[(]'
check_body '^AbyssalReturnInfo renderer_frame_acquire[(]'
check_body '^void renderer_pass_begin[(]'
check_body '^void renderer_pass_end[(]'
check_body '^void renderer_cmd_bind_pipeline[(]'
check_body '^void renderer_cmd_push_constants[(]'
check_body '^void renderer_cmd_set_viewport[(]'
check_body '^void renderer_cmd_set_scissor[(]'
check_body '^void renderer_cmd_draw[(]'
check_body '^AbyssalReturnInfo renderer_frame_end[(]'
# Deferred destruction (S3): retired by frame_begin, unregistered by a destroy inside a frame
check_body '^void renderer_unregister_pipeline[(]'
check_body '^void renderer_release_pipeline[(]'
# Buffers (S4): commands, uploads at the head of the frame, release by the retire queue
check_body '^void renderer_cmd_bind_vertex_buffers[(]'
check_body '^void renderer_cmd_bind_index_buffer[(]'
check_body '^void renderer_cmd_draw_indexed[(]'
check_body '^void renderer_cmd_upload[(]'
check_body '^void renderer_cmd_upload_finish[(]'
check_body '^AbyssalReturnInfo renderer_upload_begin[(]'
check_body '^AbyssalReturnInfo renderer_upload_submit[(]'
check_body '^void renderer_release_buffer[(]'
check_body '^void[*] renderer_buffer_mapped[(]'

if [ "$fail" -ne 0 ]; then
	echo "Frame-path allocation check: FAILED (allocation calls listed above)"
	exit 1
fi
echo "Frame-path allocation check: OK"
