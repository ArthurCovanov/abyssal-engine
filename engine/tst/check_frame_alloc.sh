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
#  8. Mission 0011 (Steam Audio, audit rows X6 / X8): src/audio/steam/*.c may call the C library allocator
#     only in audio_steam_alloc.c:spill_system_alloc (malloc) and :spill_system_free (free), with a committed
#     negative control; the host hook only in audio_steam.c:audio_steam_open / retire (see section 8 below).
#  7. Missions 0009/0010 (audio): src/audio/*.c, src/audio/device/*.c and core/engine_audio.c are in the
#     rule 1 scan (no C library allocator). The render side runs on the device thread (real-time callback):
#     - audio/audio_mixer.c is compiled alone (-O0 -fno-builtin) and its undefined symbols must be exactly
#       {memset} (tst/check_audio_render.sh): every helper, inline or split-line, and every syscall/lock/hook
#       shows up as an undefined symbol; a committed negative control (injected split-line nanosleep) must fail;
#     - the device data callback (audio/device/audio_device.c device_data) and the engine trampoline
#       (core/engine_audio.c device_pull) are body-checked (joined lines) against hooks, locks, sleeps, syscalls,
#       stdio, logs and ma_* calls, with their own negative control;
#     - the only host allocation of core/engine_audio.c is engine_audio_open's block, on the creation path.
#     miniaudio's internals (its device thread, WASAPI/AAudio waits, reroute) are a documented exception
#     (src/audio/device/README.md), outside OUR render function.
# The runtime counterparts are tst/016_test_frame_alloc.c (--wrap=malloc,
# headless, both frame modes), tst/033_test_frame_state_machine.c (rendered
# frames with passes and commands on the fake renderer, both modes) and
# tst/039_test_memory_budget.c (controlled mode, steady state).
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

for dir in api audio audio/device core core/frame events memory resources/core rendering/description rendering/pipeline rendering/cmd \
           rendering/buffer rendering/gpu_memory rendering/texture rendering/binding; do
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

# S4 / S6: the Vulkan resource backends never call the C library allocator
for f in "${ENGINE_DIR}/src/rendering/vulkan/vulkan_buffer.c" "${ENGINE_DIR}/src/rendering/vulkan/vulkan_gpu_memory.c" \
         "${ENGINE_DIR}/src/rendering/vulkan/vulkan_texture.c" "${ENGINE_DIR}/src/rendering/vulkan/vulkan_binding.c" \
         "${ENGINE_DIR}/src/rendering/vulkan/vulkan_rendering.c"; do
	[ -f "$f" ] || { echo "$f: missing" >&2; fail=1; continue; }
	hits=$(code_lines "$f" | grep -E "${ALLOC_RE}" || true)
	if [ -n "$hits" ]; then
		fail=1
		printf '%s
' "$hits" | sed "s|^|${f}:|"
	fi
done

# The Vulkan backend is split by concern (Mission 0005): the per-frame functions live in these files
RENDERER_DIR="${ENGINE_DIR}/src/rendering/vulkan"
RENDERER_FILES="${RENDERER_DIR}/vulkan_renderer.c ${RENDERER_DIR}/renderer/renderer_frame.c
${RENDERER_DIR}/renderer/renderer_commands.c ${RENDERER_DIR}/renderer/renderer_pipelines.c"
check_body() {
	# $1 = regex of the definition line; body = up to the first line that is exactly "}"
	local body f
	body=""
	RENDERER="${RENDERER_DIR}/{vulkan_renderer.c,renderer/renderer_*.c}"
	for f in $RENDERER_FILES; do
		body=$(awk -v re="$1" '$0 ~ re {on=1} on {print FNR": "$0} on && /^}\r?$/ {exit}' "$f")
		if [ -n "$body" ]; then
			RENDERER="$f"
			break
		fi
	done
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
# S7: application passes (the cache growth of a new combination is in vulkan_rendering.c, rule 6)
check_body '^AbyssalReturnInfo renderer_pass_begin_targets[(]'
check_body '^int renderer_swapchain_extent[(]'

# 3. No host allocator hook in the frame primitives and the memory checks they run
HOOK_RE='(^|[^A-Za-z0-9_])engine_memory_alloc(_infra)?[[:space:]]*[(]'
check_hook_free() {
	# $1 = file, $2 = regex of the definition line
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
# S6: frame-head texture uploads, ring frame steps, encoder commands of binding sets and the ring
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
# S7: pass recording and end, cache invalidation, encoder pipeline check, swapchain-sized targets follow-up
RENDERING_C="${ENGINE_DIR}/src/rendering/vulkan/vulkan_rendering.c"
check_hook_free "$RENDERING_C" '^AbyssalReturnCode vulkan_rendering_begin[(]'
check_hook_free "$RENDERING_C" '^void vulkan_rendering_end[(]'
check_hook_free "$RENDERING_C" '^void vulkan_rendering_forget_view[(]'
check_hook_free "${ENGINE_DIR}/src/rendering/vulkan/renderer/renderer_frame.c" '^AbyssalReturnInfo renderer_pass_begin_targets[(]'
check_hook_free "$ENCODER_C" '^void command_encoder_bind_pipeline[(]'
check_hook_free "$TEXTURES_C" '^void engine_textures_follow_swapchain[(]'
# S8: asset accessors and statistics (callable inside a frame)
ASSETS_C="${ENGINE_DIR}/src/core/engine_assets.c"
for fn in engine_assets_texture engine_assets_mesh engine_assets_audio engine_assets_bytes; do
	check_hook_free "$ASSETS_C" "^abyssal_engine_status ${fn}[(]"
done
check_hook_free "$ASSETS_C" '^static int referenced[(]'
check_hook_free "$ASSETS_C" '^static abyssal_engine_status typed_payload[(]'
check_hook_free "$ASSETS_C" '^void engine_assets_stats[(]'
check_hook_free "$ASSETS_C" '^int engine_assets_own_texture[(]'
check_hook_free "$ASSETS_C" '^int engine_assets_own_buffer[(]'
echo "  checked the hook-free bodies (frame primitives, memory reports and statistics, swapchain estimate, S6 frame steps, S7 passes, S8 asset accessors)"

# 5. The ring growth is the only documented allocation of the frame path: whitelisted hook callers of engine_transient.c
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
		echo "host allocation in the transient ring outside the documented growth: $caller"
		fail=1
	fi
done <<EOF
$ring_callers
EOF
echo "  transient ring allocation callers: $(printf '%s\n' "$ring_callers" | tr '\n' ' ')"

# 6. The pass cache growth (first use of a combination of targets) is the only hook caller of vulkan_rendering.c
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
		echo "host allocation in the pass cache outside its documented growth: $caller"
		fail=1
	fi
done <<EOF
$pass_callers
EOF
echo "  pass cache allocation callers: $(printf '%s\n' "$pass_callers" | tr '\n' ' ')"

# 4. Closed list of forced (infrastructure) allocations: whitelisted callers only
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
		echo "forced memory call outside the closed infrastructure list: $caller"
		fail=1
	fi
done <<EOF
$callers
EOF
echo "  forced memory callers: $(printf '%s\n' "$callers" | tr '\n' ' ')"

# 7. Audio render side: no hook, no lock, no system call; the mixer's only hook caller is engine_audio_open
# Inspect the compiled closure (including inline/multiline helpers). Fail CLOSED on a
# new external callee: review and include its translation unit before allowing it.
# Only memset is needed by the integer mixer. Never whitelist an opaque helper.
if ! bash "${ENGINE_DIR}/tst/check_audio_render.sh" "${ENGINE_DIR}"; then fail=1; fi
# The engine-owned device path in front of the mixer (Mission 0010): the adapter's data callback
# (audio/device/audio_device.c, inside the miniaudio translation unit, so not nm-checkable) and the
# engine trampoline (core/engine_audio.c). Their bodies are joined (split-line calls caught) and may
# only use C11 atomics and call the pull / abyssal_engine_audio_render.
AUDIO_CALLBACK_RE='(^|[^A-Za-z0-9_])(engine_memory_[a-z_]+|engine_log|engine_fail|ma_[a-z_]+|pthread_[a-z_]+|mtx_[a-z_]+|cnd_[a-z_]+|thrd_[a-z_]+|EnterCriticalSection|LeaveCriticalSection|AcquireSRWLock[A-Za-z]*|WaitFor[A-Za-z]*|Sleep|nanosleep|usleep|sleep|clock_gettime|gettimeofday|time|read|write|mmap|munmap|open|close|malloc|calloc|realloc|free|printf|fprintf|puts)[[:space:]]*[(]'
check_audio_callback() {
	# $1 = file, $2 = regex of the definition line
	local body hits
	body=$(awk -v re="$2" '$0 ~ re {on=1} on {print} on && /^}\r?$/ {exit}' "$1" | grep -vE '^[[:space:]]*(//|/\*|\*)' | tr '\n' ' ')
	if [ -z "$body" ]; then
		echo "$1: audio callback matching '$2' not found"
		fail=1
		return
	fi
	hits=$(printf '%s\n' "$body" | grep -oE "${AUDIO_CALLBACK_RE}" || true)
	if [ -n "$hits" ]; then
		echo "$1: audio callback '$2' calls: $hits"
		fail=1
	fi
}
check_audio_callback "${ENGINE_DIR}/src/audio/device/audio_device.c" '^static void device_data[(]'
check_audio_callback "${ENGINE_DIR}/src/core/engine_audio.c" '^static void device_pull[(]'
# Negative control (committed self-test): a split-line nanosleep in a callback body must be caught
neg_dir=$(mktemp -d)
printf '%s\n' 'static void device_data(void* d)' '{' '	nanosleep' '	(0, 0);' '}' > "${neg_dir}/control.c"
neg_fail=$fail
fail=0
check_audio_callback "${neg_dir}/control.c" '^static void device_data[(]' >/dev/null
neg_caught=$fail
fail=$neg_fail
rm -f "${neg_dir}/control.c"; rmdir "${neg_dir}"
if [ "$neg_caught" -ne 1 ]; then
	echo "audio callback negative control: injected split-line nanosleep NOT caught"
	fail=1
fi
echo "  audio: device data callback and engine trampoline free of hook / lock / syscall / library calls (negative control caught)"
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

# 8. Mission 0011 (Steam Audio, audit rows X6 / X8): src/audio/steam/*.c are scanned too. The only C library
#    allocator calls allowed are the X8 spill pair of the SDK allocator bridge, each primitive in exactly one
#    file:function (narrow exception to rule 1: the SDK callbacks have no user pointer and the owner hook cannot be
#    called on SDK threads); the host hook is called only by the spatial open / retire of the generation (owner
#    thread, creation / close path). A committed negative control moves the malloc into another helper: it must fail.
# Prints "file:function:primitive" for every C library allocator call of the given files (relative to $2).
alloc_pairs() {
	(cd "$2" && ALLOC_PAIRS_RE="${ALLOC_RE}" awk '
		BEGIN { re = ENVIRON["ALLOC_PAIRS_RE"] }
		/^[A-Za-z_].*[A-Za-z0-9_][[:space:]]*[(]/ && !/;[[:space:]]*\r?$/ {
			name = $0; sub(/[[:space:]]*[(].*/, "", name); sub(/.*[^A-Za-z0-9_]/, "", name); fname = name
		}
		/^[[:space:]]+[^[:space:]]/ && !/^[[:space:]]*(\/\/|\/\*|\*)/ {
			line = $0
			gsub(/\/\*.*\*\//, "", line); sub(/\/\/.*/, "", line) # trailing comments are not calls
			while (match(line, re)) {
				call = substr(line, RSTART, RLENGTH); sub(/^[^A-Za-z]*/, "", call); sub(/[[:space:]]*[(]$/, "", call)
				print FILENAME ":" fname ":" call
				line = substr(line, RSTART + RLENGTH)
			}
		}' $1 | sort -u)
}
STEAM_ALLOC_ALLOWED='audio/steam/audio_steam_alloc.c:spill_system_alloc:malloc
audio/steam/audio_steam_alloc.c:spill_system_free:free'
steam_files=$(cd "${ENGINE_DIR}/src" && ls audio/steam/*.c 2>/dev/null | tr '\n' ' ')
steam_pairs=$(alloc_pairs "$steam_files" "${ENGINE_DIR}/src")
if [ "$STEAM_ALLOC_ALLOWED" != "$steam_pairs" ]; then
	echo "steam audio: C library allocator calls outside the X8 allow-list: $(printf '%s\n' "$steam_pairs" | tr '\n' ' ')"
	fail=1
fi
neg_dir=$(mktemp -d)
mkdir -p "${neg_dir}/audio/steam"
sed 's/^\treturn malloc(bytes);$/\treturn rogue_spill(bytes);/' "${ENGINE_DIR}/src/audio/steam/audio_steam_alloc.c" \
	> "${neg_dir}/audio/steam/audio_steam_alloc.c"
printf '%s\n' 'static void* rogue_spill(size_t bytes)' '{' '	return malloc(bytes);' '}' >> "${neg_dir}/audio/steam/audio_steam_alloc.c"
neg_pairs=$(alloc_pairs "audio/steam/audio_steam_alloc.c" "${neg_dir}")
rm -f "${neg_dir}/audio/steam/audio_steam_alloc.c"; rmdir "${neg_dir}/audio/steam" "${neg_dir}/audio" "${neg_dir}"
if [ "$STEAM_ALLOC_ALLOWED" = "$neg_pairs" ]; then
	echo "steam audio negative control: malloc moved to another helper NOT caught"
	fail=1
fi
steam_hooks=$(cd "${ENGINE_DIR}/src" && for f in audio/steam/*.c; do awk -v file="$f" -v re="$HOOK_RE" '
	/^[A-Za-z_].*[A-Za-z0-9_][[:space:]]*[(]/ && !/;[[:space:]]*\r?$/ {
		name = $0; sub(/[[:space:]]*[(].*/, "", name); sub(/.*[^A-Za-z0-9_]/, "", name); fname = name
	}
	/^[[:space:]]+[^[:space:]]/ && !/^[[:space:]]*(\/\/|\/\*|\*)/ && $0 ~ re { print file ":" fname }
' "$f"; done | sort -u | tr '\n' ' ')
case "$steam_hooks" in
	"audio/steam/audio_steam.c:audio_steam_open ") ;;
	*) echo "steam audio: host allocation outside the spatial open / retire: $steam_hooks"; fail=1 ;;
esac
echo "  steam audio: X8 spill pair only ($(printf '%s\n' "$steam_pairs" | tr '\n' ' ')), negative control caught; host hook callers: ${steam_hooks:-none}"

if [ "$fail" -ne 0 ]; then
	echo "Frame-path allocation check: FAILED (allocation calls listed above)"
	exit 1
fi
echo "Frame-path allocation check: OK"
