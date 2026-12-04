#!/usr/bin/env bash
# check_frame_alloc.sh - static gate for "zero allocation in the frame path".
# Usage: check_frame_alloc.sh <engine_dir>
#  1. engine/src/{api,core,core/frame,events,memory,resources/core,rendering/description,rendering/pipeline,
#     rendering/cmd,rendering/buffer,rendering/gpu_memory,rendering/texture,rendering/binding}/*.c
#     (resources/core = pool + retire queue, run by frame_begin since S3; buffer + gpu_memory = buffers
#     and the GPU allocator since S4; texture + binding = texture / sampler / binding set stores, set
#     layout cache, ring arithmetic since S6) and the Vulkan backend files of resources
#     (rendering/vulkan/vulkan_buffer.c, vulkan_gpu_memory.c, vulkan_texture.c, vulkan_binding.c):
#     no malloc/calloc/realloc/
#     strdup/strndup/free call at all: every host byte goes through the host
#     allocator hook (memory/allocator.h), on the creation path only. The one
#     exception is memory/allocator.c, the engine default allocator (the C
#     library behind the hook when the host gives none).
#  2. vulkan_renderer.c + renderer/renderer_{frame,commands,pipelines}.c: the bodies of the per-frame backend functions of
#     engine API v10 (renderer_frame_wait, renderer_frame_acquire,
#     renderer_pass_begin / _end, renderer_cmd_*, renderer_frame_end) and of
#     the deferred destruction (renderer_unregister_pipeline,
#     renderer_release_pipeline) call no
#     allocator. Swapchain recreation (recreateSwapchainInFrame ->
#     createSwapchainLevelObjects, on OUT_OF_DATE / SUBOPTIMAL / resize) is the
#     documented exception.
#  3. S5 (controlled memory): the bodies of the engine frame primitives and of
#     the memory functions they call on the frame path (budget checks, overrun
#     reports, statistics) never call the host allocator hook
#     (engine_memory_alloc*): budgets are numbers compared, nothing allocated.
#  4. S5 (DESIGN-0003 A.1): the forced (never refused) memory functions
#     (engine_memory_alloc_infra, engine_memory_account_infra,
#     memory_reserve_forced) are called only from the whitelisted
#     file:function pairs below; a new caller fails the gate (the
#     infrastructure list is closed).
#  5. S6 (DESIGN-0003 A.3): the transient ring growth is the ONLY documented
#     allocation of the frame path: in core/engine_transient.c the host
#     allocator hook is called only by create_buffer (reached from
#     engine_transient_grow, called by engine_transient_frame_begin when a
#     growth is due, and by abyssal_engine_reserve_transient); the frame-head
#     texture upload recording and the ring frame functions are hook-free.
#  6. S7 (render targets and passes): rendering/vulkan/vulkan_rendering.c (render
#     pass / framebuffer cache, barriers) never calls the C library allocator;
#     the host allocator hook is called only by its `grow` (cache storage of a
#     NEW combination of targets, first use only: documented creation-path
#     exception of pass_begin); pass recording, pass end, view forgetting, the
#     encoder pipeline check and the swapchain-sized target follow-up call no
#     hook directly (a target rebuilt after a swapchain recreation goes through
#     the normal creation path, like the recreation itself).
#  7. Mission 0009/0010 (audio): src/audio/*.c and core/engine_audio.c are in the rule 1 scan (no C library
#     allocator). The render side (audio/audio_mixer.c and helpers) runs on the host audio thread (a real-time device
#     callback): it calls no allocator hook (engine_memory_*), takes no lock and makes no system call
#     (pthread_* / mtx_* / cnd_* / Critical sections / sleeps / stdio / host logs / clock_gettime / read / mmap / write),
#     covering split-line calls and all helper functions. Narrow vendor exclusions applied.
#     Plus a committed negative-control self-test.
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

for dir in api audio core core/frame events memory resources/core rendering/description rendering/pipeline rendering/cmd \
           rendering/buffer rendering/gpu_memory rendering/texture rendering/binding; do
	for f in "${ENGINE_DIR}/src/${dir}"/*.c; do
		[ -f "$f" ] || continue
		case "$f" in */threads_manager.c) continue ;; esac  # kept, not wired in the frame (design D7)
		case "$f" in */memory/allocator.c) continue ;; esac   # the default allocator behind the hook (DESIGN-0003)
		case "$f" in */miniaudio.h|*/miniaudio_system.h) continue ;; esac # narrow vendor exclusions
		hits=$(code_lines "$f" | grep -E "${ALLOC_RE}" || true)
		if [ -n "$hits" ]; then
			fail=1
			printf '%s\n' "$hits" | sed "s|^|${f}:|"
		fi
	done
done

# S4 / S6: the Vulkan resource backends never call the C library allocator
for f in "${ENGINE_DIR}/src/rendering/vulkan/vulkan_buffer.c" "${ENGINE_DIR}/src/rendering/vulkan/vulkan_gpu_memory.c" \
         "${ENGINE_DIR}/src/rendering/vulkan/vulkan_texture.c" "${ENGINE_DIR}/src/rendering/vulkan/vulkan_binding.c" \
         "${ENGINE_DIR}/src/rendering/vulkan/vulkan_rendering.c"; do
	[ -f "$f" ] || { echo "$f: missing" >&2; fail=1; continue; }
	hits=$(code_lines "$f" | grep -E "${ALLOC_RE}" || true)
	if [ -n "$hits" ]; then
		fail=1
		printf '%s\n' "$hits" | sed "s|^|${f}:|"
	fi
done

RENDERER_DIR="${ENGINE_DIR}/src/rendering/vulkan"
RENDERER_FILES="${RENDERER_DIR}/vulkan_renderer.c ${RENDERER_DIR}/renderer/renderer_frame.c \
${RENDERER_DIR}/renderer/renderer_commands.c ${RENDERER_DIR}/renderer/renderer_pipelines.c"
check_body() {
	local body f
	body=""
	for f in $RENDERER_FILES; do
		body=$(awk -v re="$1" '$0 ~ re {on=1} on {print FNR": "$0} on && /^}\r?$/ {exit}' "$f")
		if [ -n "$body" ]; then
			break
		fi
	done
	if [ -z "$body" ]; then
		echo "function matching '$1' not found" >&2
		fail=1
		return
	fi
	local hits
	hits=$(printf '%s\n' "$body" | grep -vE '^[0-9]+: [[:space:]]*(//|/\*|\*)' | grep -E "${ALLOC_RE}" || true)
	if [ -n "$hits" ]; then
		fail=1
		printf '%s\n' "$hits" | sed "s|^|renderer:|g"
	fi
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
check_body '^void renderer_unregister_pipeline[(]'
check_body '^void renderer_release_pipeline[(]'
check_body '^void renderer_cmd_bind_vertex_buffers[(]'
check_body '^void renderer_cmd_bind_index_buffer[(]'
check_body '^void renderer_cmd_draw_indexed[(]'
check_body '^void renderer_cmd_upload[(]'
check_body '^void renderer_cmd_upload_finish[(]'
check_body '^AbyssalReturnInfo renderer_upload_begin[(]'
check_body '^AbyssalReturnInfo renderer_upload_submit[(]'
check_body '^void renderer_release_buffer[(]'
check_body '^void[*] renderer_buffer_mapped[(]'
check_body '^AbyssalReturnInfo renderer_pass_begin_targets[(]'
check_body '^int renderer_swapchain_extent[(]'

HOOK_RE='(^|[^A-Za-z0-9_])engine_memory_alloc(_infra)?[[:space:]]*[(]'
check_hook_free() {
	local body hits
	body=$(awk -v re="$2" '$0 ~ re {on=1} on {print FNR": "$0} on && /^}\r?$/ {exit}' "$1")
	if [ -z "$body" ]; then
		echo "$1: function matching '$2' not found" >&2
		fail=1
		return
	fi
	hits=$(printf '%s\n' "$body" | grep -vE '^[0-9]+: [[:space:]]*(//|/\*|\*)' | grep -E "${HOOK_RE}" || true)
	if [ -n "$hits" ]; then
		fail=1
		printf '%s\n' "$hits" | sed "s|^|$1:|"
	fi
}
FRAME_C="${ENGINE_DIR}/src/core/frame/engine_frame.c"
CONTROL_C="${ENGINE_DIR}/src/core/engine_memory_control.c"
for fn in engine_frame_begin engine_frame_acquire engine_frame_pass_begin engine_frame_pass_end engine_frame_end; do
	check_hook_free "$FRAME_C" "^abyssal_engine_status ${fn}[(]"
done
check_hook_free "$CONTROL_C" '^void engine_memory_report_overruns[(]'
check_hook_free "$CONTROL_C" '^void engine_memory_fill_stats[(]'
check_hook_free "$CONTROL_C" '^void engine_memory_fill_failure[(]'
check_hook_free "${ENGINE_DIR}/src/memory/allocator.c" '^int engine_memory_account_infra[(]'
check_hook_free "${ENGINE_DIR}/src/memory/allocator.c" '^void engine_memory_unaccount_infra[(]'
check_hook_free "${ENGINE_DIR}/src/rendering/vulkan/renderer/renderer_swapchain.c" '^static void accountSwapchainImages[(]'

TEXTURES_C="${ENGINE_DIR}/src/core/engine_textures.c"
TRANSIENT_C="${ENGINE_DIR}/src/core/engine_transient.c"
ENCODER_C="${ENGINE_DIR}/src/rendering/cmd/command_encoder.c"
check_hook_free "$TEXTURES_C" '^void engine_textures_record_uploads[(]'
check_hook_free "$TRANSIENT_C" '^void engine_transient_frame_begin[(]'
check_hook_free "$TRANSIENT_C" '^void engine_transient_frame_stats[(]'
check_hook_free "$ENCODER_C" '^void command_encoder_bind_binding_set[(]'
check_hook_free "$ENCODER_C" '^void command_encoder_transient_alloc[(]'
check_hook_free "${ENGINE_DIR}/src/rendering/vulkan/vulkan_binding.c" '^void renderer_cmd_bind_binding_set[(]'
check_hook_free "${ENGINE_DIR}/src/rendering/vulkan/vulkan_texture.c" '^void renderer_cmd_texture_upload[(]'
check_hook_free "${ENGINE_DIR}/src/rendering/vulkan/vulkan_texture.c" '^void renderer_cmd_texture_initialize[(]'

RENDERING_C="${ENGINE_DIR}/src/rendering/vulkan/vulkan_rendering.c"
check_hook_free "$RENDERING_C" '^AbyssalReturnCode vulkan_rendering_begin[(]'
check_hook_free "$RENDERING_C" '^void vulkan_rendering_end[(]'
check_hook_free "$RENDERING_C" '^void vulkan_rendering_forget_view[(]'
check_hook_free "${ENGINE_DIR}/src/rendering/vulkan/renderer/renderer_frame.c" '^AbyssalReturnInfo renderer_pass_begin_targets[(]'
check_hook_free "$ENCODER_C" '^void command_encoder_bind_pipeline[(]'
check_hook_free "$TEXTURES_C" '^void engine_textures_follow_swapchain[(]'

ASSETS_C="${ENGINE_DIR}/src/core/engine_assets.c"
for fn in engine_assets_texture engine_assets_mesh engine_assets_audio engine_assets_bytes; do
	check_hook_free "$ASSETS_C" "^abyssal_engine_status ${fn}[(]"
done
check_hook_free "$ASSETS_C" '^static int referenced[(]'
check_hook_free "$ASSETS_C" '^static abyssal_engine_status typed_payload[(]'
check_hook_free "$ASSETS_C" '^void engine_assets_stats[(]'
check_hook_free "$ASSETS_C" '^int engine_assets_own_texture[(]'
check_hook_free "$ASSETS_C" '^int engine_assets_own_buffer[(]'

RING_WHITELIST="core/engine_transient.c:create_buffer"
ring_callers=$(cd "${ENGINE_DIR}/src" && awk -v file="core/engine_transient.c" -v re="$HOOK_RE" '
	/^[A-Za-z_].*[A-Za-z0-9_][[:space:]]*[(]/ && !/;[[:space:]]*\r?$/ {
		name = $0; sub(/[[:space:]]*[(].*/, "", name); sub(/.*[^A-Za-z0-9_]/, "", name); fname = name
	}
	/^[[:space:]]+[^[:space:]]/ && !/^[[:space:]]*(\/\/|\/\*|\*)/ && $0 ~ re { print file ":" fname }
' core/engine_transient.c | sort -u)
while read -r caller; do
	[ -n "$caller" ] || continue
	if ! printf '%s\n' "$RING_WHITELIST" | grep -qxF "$caller"; then
		echo "host allocation in transient ring outside growth: $caller"
		fail=1
	fi
done <<EOF
$ring_callers
EOF

PASS_CACHE_WHITELIST="rendering/vulkan/vulkan_rendering.c:grow"
pass_callers=$(cd "${ENGINE_DIR}/src" && awk -v file="rendering/vulkan/vulkan_rendering.c" -v re="$HOOK_RE" '
	/^[A-Za-z_].*[A-Za-z0-9_][[:space:]]*[(]/ && !/;[[:space:]]*\r?$/ {
		name = $0; sub(/[[:space:]]*[(].*/, "", name); sub(/.*[^A-Za-z0-9_]/, "", name); fname = name
	}
	/^[[:space:]]+[^[:space:]]/ && !/^[[:space:]]*(\/\/|\/\*|\*)/ && $0 ~ re { print file ":" fname }
' rendering/vulkan/vulkan_rendering.c | sort -u)
if [ -z "$pass_callers" ]; then
	echo "pass cache: no host allocation found in vulkan_rendering.c (rule 6 out of date)"
	fail=1
fi
while read -r caller; do
	[ -n "$caller" ] || continue
	if ! printf '%s\n' "$PASS_CACHE_WHITELIST" | grep -qxF "$caller"; then
		echo "host allocation in pass cache outside grow: $caller"
		fail=1
	fi
done <<EOF
$pass_callers
EOF

FORCED_WHITELIST="memory/allocator.c:engine_memory_alloc_infra
memory/allocator.c:engine_memory_account_infra
core/engine_core.c:engine_core_create
rendering/vulkan/renderer/renderer_swapchain.c:accountSwapchainImages"
FORCED_RE='(^|[^A-Za-z0-9_])(engine_memory_alloc_infra|engine_memory_account_infra|memory_reserve_forced)[[:space:]]*[(]'
callers=$(cd "${ENGINE_DIR}/src" && find . -name '*.c' | sed 's|^\./||' | sort | while read -r f; do
	awk -v file="$f" -v re="$FORCED_RE" '
		/^[A-Za-z_].*[A-Za-z0-9_][[:space:]]*[(]/ && !/;[[:space:]]*\r?$/ {
			name = $0; sub(/[[:space:]]*[(].*/, "", name); sub(/.*[^A-Za-z0-9_]/, "", name); fname = name
		}
		/^[[:space:]]+[^[:space:]]/ && !/^[[:space:]]*(\/\/|\/\*|\*)/ && $0 ~ re { print file ":" fname }
	' "$f"
done | sort -u)
while read -r caller; do
	[ -n "$caller" ] || continue
	if ! printf '%s\n' "$FORCED_WHITELIST" | grep -qxF "$caller"; then
		echo "forced memory call outside infrastructure: $caller"
		fail=1
	fi
done <<EOF
$callers
EOF

# 7. Hardened Rule 7: Audio render side (src/audio/*.c and helpers)
# No allocator hook, no lock, no system call (clock_gettime, read, mmap, write, time, IO, sleep, etc.), no stdio/logs.
# Catches split-line calls and all helper functions. Narrow vendor exclusions applied.
for f in "${ENGINE_DIR}/src/audio/"*.c; do
	[ -f "$f" ] || continue
	case "$f" in */miniaudio.h|*/device/*) continue ;; esac
	violations=$(awk '
		BEGIN { code = "" }
		/^[[:space:]]*\/\/.*/ { next }
		/\/\*/ { in_comment = 1; next }
		/\*\// { in_comment = 0; next }
		in_comment { next }
		{
			sub(/\/\/.*/, "", $0)
			code = code " " $0
		}
		END {
			re = "(engine_memory_[a-z_]+|pthread_[a-z_]+|mtx_[a-z_]+|cnd_[a-z_]+|thrd_[a-z_]+|EnterCriticalSection|LeaveCriticalSection|AcquireSRWLock[A-Za-z]*|WaitFor[A-Za-z]*|Sleep|nanosleep|usleep|sleep|clock_gettime|gettimeofday|time|read|write|pread|pwrite|mmap|munmap|open|close|socket|accept|printf|fprintf|puts|engine_log|engine_fail)[[:space:]]*\\("
			while (match(code, re)) {
				print substr(code, RSTART, RLENGTH)
				code = substr(code, RSTART + RLENGTH)
			}
		}
	' "$f" || true)

	if [ -n "$violations" ]; then
		echo "${f}: audio render side rule 7 violation(s) found:"
		printf '%s\n' "$violations" | sed 's/^/  /'
		fail=1
	fi
done

audio_callers=$(cd "${ENGINE_DIR}/src" && awk -v file="core/engine_audio.c" -v re="$HOOK_RE" '
	/^[A-Za-z_].*[A-Za-z0-9_][[:space:]]*[(]/ && !/;[[:space:]]*\r?$/ {
		name = $0; sub(/[[:space:]]*[(].*/, "", name); sub(/.*[^A-Za-z0-9_]/, "", name); fname = name
	}
	/^[[:space:]]+[^[:space:]]/ && !/^[[:space:]]*(\/\/|\/\*|\*)/ && $0 ~ re { print file ":" fname }
' core/engine_audio.c | sort -u)
if [ "core/engine_audio.c:engine_audio_open" != "$audio_callers" ]; then
	echo "audio owner side: host allocation outside engine_audio_open: $(printf '%s\n' "$audio_callers" | tr '\n' ' ')"
	fail=1
fi
echo "  audio: render side hook / lock / syscall free, owner allocation callers: $audio_callers"

# Negative-control self-test for Rule 7
neg_test_file="${ENGINE_DIR}/src/audio/audio_negative_test.c"
cat << 'EOF' > "$neg_test_file"
void bad_audio_helper(void) {
    nanosleep
    (
        0
    );
}
EOF

neg_violations=$(awk '
	BEGIN { code = "" }
	{
		sub(/\/\/.*/, "", $0)
		code = code " " $0
	}
	END {
		re = "(engine_memory_[a-z_]+|pthread_[a-z_]+|mtx_[a-z_]+|cnd_[a-z_]+|thrd_[a-z_]+|EnterCriticalSection|LeaveCriticalSection|AcquireSRWLock[A-Za-z]*|WaitFor[A-Za-z]*|Sleep|nanosleep|usleep|sleep|clock_gettime|gettimeofday|time|read|write|pread|pwrite|mmap|munmap|open|close|socket|accept|printf|fprintf|puts|engine_log|engine_fail)[[:space:]]*\\("
		while (match(code, re)) {
			print substr(code, RSTART, RLENGTH)
			code = substr(code, RSTART + RLENGTH)
		}
	}
' "$neg_test_file" || true)

rm -f "$neg_test_file"

if [ -n "$neg_violations" ]; then
	echo "  Rule 7 negative-control self-test PASSED (successfully caught injected violation: $neg_violations)"
else
	echo "  Rule 7 negative-control self-test FAILED (did not catch injected violation)"
	fail=1
fi

if [ "$fail" -ne 0 ]; then
	echo "Frame-path allocation check: FAILED"
	exit 1
fi
echo "Frame-path allocation check: OK"
