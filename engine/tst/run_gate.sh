#!/usr/bin/env bash
# run_gate.sh - Quality Gate of the abyssal-engine repository (docs/CONVENTIONS.md section 5).
#
# Usage: engine/tst/run_gate.sh [NAME=VALUE...]   (from anywhere; also `make -C engine gate`)
#        NAME=VALUE arguments set GATE_* / ABYSSAL_* / VK_* / VULKAN_* / MSYS2_ROOT exactly like exported
#        variables (e.g. `run_gate.sh GATE_UBSAN=1 GATE_HARDENING=1`); arguments survive every process hop.
#
# Lanes, run in this order, stopping at the first failure:
#   cmake-debug    CMake Debug   -DABYSSAL_WERROR=ON, full build + ctest
#   cmake-release  CMake Release -DABYSSAL_WERROR=ON (-O3 -DNDEBUG), full build + ctest
#   make-debug     engine Makefile MODE=debug   WERROR=1: clean, lib, unit_tests
#   make-release   engine Makefile MODE=release WERROR=1: clean, lib, unit_tests
#   checks         tst/check_glfw_free.sh + tst/check_frame_alloc.sh
#   ubsan          (GATE_UBSAN=1) CMake Debug -DABYSSAL_SANITIZE=ubsan (trap mode) + ctest
#   cmake-hardening, make-hardening   (GATE_HARDENING=1) CMake Release -DABYSSAL_SANITIZE=hardening + ctest,
#                  Makefile MODE=release SANITIZE=hardening WERROR=1 lib + unit_tests
#                  (_FORTIFY_SOURCE=2, -fstack-protector-strong, -fcf-protection)
#   launcher       (GATE_LAUNCHER=1) launcher Makefile clean, build, `check` (test_unit with the stub engine);
#                  GATE_LAUNCHER=1 also builds and tests the launcher in the CMake lanes
#                  (-DABYSSAL_BUILD_LAUNCHER=ON, OFF otherwise: the engine gate does not need gtk4)
# Build lanes assert 0 compiler warnings ("warning:" in build logs) and report test skips and
# validation-layer messages ("validation layer:", the engine debug callback). CMake lanes match each
# complete message (summary + detail lines, VUID pinned) against the negative-control allow-list
# (tst/gate_validation_scan.awk); Makefile lanes run engine tests only and fail on any message.
# A summary table with counts and durations is printed at the end, PASS or FAIL.
#
# Environment:
#   GATE_LANES="a b ..."  lanes to run (default: all above, ubsan only with GATE_UBSAN=1)
#   GATE_UBSAN=1          add the UBSan trap lane
#   GATE_HARDENING=1      add the two hardening lanes
#   GATE_LAUNCHER=1       add the launcher lane and build/test the launcher in the CMake lanes
#   GATE_REQUIRE_GPU=1    require a working Vulkan validation layer and device; fail on test skips
#                         except the allowed ones below
#   ABYSSAL_STEAM_AUDIO_LIBRARY_DIR=<dir>   Steam Audio SDK library directory (phonon.dll / libphonon.so)
#                         for test 071 (CMake lanes only; the Makefile lanes do not build 071). Optional.
#
# Allowed skips (never counted as unexpected, even with GATE_REQUIRE_GPU=1), rules in tst/gate_rules.sh,
# self-tested by tst/check_gate_rules.sh in the checks lane:
#   - platform-only: the Win32-only Vulkan fault test (059) on non-Windows hosts;
#   - optional SDK: test 071 (abyssal_engine_steam_audio_tests) skipped (77) because the Steam Audio library
#     is absent AND no library directory was configured (ABYSSAL_STEAM_AUDIO_LIBRARY_DIR neither exported nor
#     in the CMake cache). The summary then says that the Steam Audio SDK lane was SKIPPED (SDK absent):
#     the real-SDK cases did not run. With a configured directory 071 is required: a skip, a missing
#     library or a failure is a gate failure.
#   GATE_KEEP_BUILD=1     reuse the CMake build trees instead of starting from scratch
#   GATE_JOBS=N           parallel jobs (default: nproc)
#   GATE_OUT=<dir>        build trees + logs (default <repo>/build-gate, gitignored by build-*/)
#   GATE_MSYSTEM=UCRT64   MSYS2 environment selected on Windows (default UCRT64)
#   MSYS2_ROOT            MSYS2 directory, when it cannot be derived (see engine/bld/msys2_env.sh)
#   VK_ADD_LAYER_PATH     validation layer dir; on MSYS2 defaults to $MSYSTEM_PREFIX/bin when the
#                         layer manifest is there
#
# Windows: outside a genuine MSYS2 UCRT64 shell (Git Bash included) the script re-executes itself in the
# MSYS2 login bash (root derived, never a literal: engine/bld/msys2_env.sh), forwarding GATE_* / ABYSSAL_* /
# VK_* / VULKAN_* / MSYS2_ROOT. Linux: plain make, native tools.
# Stripped environment: started directly by an MSYS2 program from Git Bash (e.g. /usr/bin of MSYS2 first in
# PATH, `<msys2>/usr/bin/bash.exe run_gate.sh`), the gate receives none of the caller's exports (two msys
# runtimes); it would silently run the 5 default lanes. It detects that hop (no COMSPEC / USERPROFILE) and
# refuses to run (exit 2) unless the settings are given as NAME=VALUE arguments. The summary prints the
# settings the gate actually received.

set -u

# ---------------------------------------------------------------- settings and environment checks
. "$(dirname "$0")/gate_rules.sh" || exit 2
gate_apply_args "$@" || exit 2
case "$(uname -s 2>/dev/null)" in
	MINGW*|MSYS*|CYGWIN*)
		if [ "$#" -eq 0 ] && gate_env_stripped; then
			echo "run_gate: REFUSED - stripped environment (no COMSPEC / USERPROFILE): this process was started by an" >&2
			echo "  MSYS2 program from Git Bash (two msys runtimes), so every GATE_* / ABYSSAL_* export was lost and" >&2
			echo "  the gate would run its default lanes only. Run it with the Git Bash itself (\"\$BASH\" run_gate.sh:" >&2
			echo "  it re-executes in MSYS2 and forwards GATE_* / ABYSSAL_*), from an MSYS2 UCRT64 shell opened from" >&2
			echo "  Windows, or pass the settings as arguments: run_gate.sh GATE_UBSAN=1 GATE_HARDENING=1 ..." >&2
			exit 2
		fi ;;
esac

# ---------------------------------------------------------------- MSYS2 environment self-selection
# Windows: continue only in a genuine MSYS2 UCRT64 shell, else re-exec there or stop (bld/msys2_env.sh).
# Linux: nothing changes.
ABYSSAL_MSYSTEM="${GATE_MSYSTEM:-UCRT64}"
. "$(dirname "$0")/../bld/msys2_env.sh" && msys2_enter "$0" "$@" || exit 2
case "$(uname -s 2>/dev/null)" in
	MINGW*|MSYS*|CYGWIN*) gate_windows=1 ;;
	*) gate_windows=0 ;;
esac

# ---------------------------------------------------------------- paths (all derived)
ENGINE_DIR="$(cd "$(dirname "$0")/.." && pwd)"
ROOT="$(cd "$ENGINE_DIR/.." && pwd)"
OUT="${GATE_OUT:-$ROOT/build-gate}"
mkdir -p "$OUT/logs" || exit 2
OUT="$(cd "$OUT" && pwd)"  # absolute: the lanes cd into the module directories
LOGS="$OUT/logs"
JOBS="${GATE_JOBS:-$(nproc 2>/dev/null || echo 4)}"

native_path() { if command -v cygpath >/dev/null 2>&1; then cygpath -m "$1"; else printf '%s\n' "$1"; fi; }

if [ "$gate_windows" = 1 ]; then
	# Native tools (gcc, cmake, ninja) need a native temp dir
	gate_tmp="$(native_path /tmp)"
	export TMPDIR="$gate_tmp" TMP="$gate_tmp" TEMP="$gate_tmp"
	MAKE_CMD=(./build_win.sh)
	LAUNCHER_MAKE=(./build_win.sh)
	if [ -z "${VK_ADD_LAYER_PATH:-}" ] && [ -f "${MSYSTEM_PREFIX}/bin/VkLayer_khronos_validation.json" ]; then
		export VK_ADD_LAYER_PATH="$(cygpath -w "${MSYSTEM_PREFIX}/bin")"
	fi
else
	MAKE_CMD=(make)
	LAUNCHER_MAKE=(make)
fi
if command -v ninja >/dev/null 2>&1; then CMAKE_GEN=(-G Ninja); else CMAKE_GEN=(); fi

# ---------------------------------------------------------------- lane bookkeeping
LANES="${GATE_LANES:-cmake-debug cmake-release make-debug make-release checks}"
if [ -z "${GATE_LANES:-}" ]; then
	[ "${GATE_UBSAN:-0}" = 1 ] && LANES="$LANES ubsan"
	[ "${GATE_HARDENING:-0}" = 1 ] && LANES="$LANES cmake-hardening make-hardening"
fi
# The launcher (nested GTK4 repository) is built by the CMake lanes and gets its own lane only with
# GATE_LAUNCHER=1: without it the engine gate does not depend on gtk4.
CMAKE_LAUNCHER=OFF
if [ "${GATE_LAUNCHER:-0}" = 1 ]; then
	CMAKE_LAUNCHER=ON
	[ -n "${GATE_LANES:-}" ] || LANES="$LANES launcher"
fi

SUMMARY=()
gate_status=PASS
fail_reason=""
STEAM_RAN=()      # CMake lanes where test 071 ran with the Steam Audio library
STEAM_ABSENT=()   # CMake lanes where 071 was skipped because the SDK is absent (allowed, see the header)

lane_result() {  # lane status seconds details...
	local lane=$1 status=$2 secs=$3; shift 3
	SUMMARY+=("$(printf '%-16s %-5s %5ss  %s' "$lane" "$status" "$secs" "$*")")
}

print_summary() {
	echo
	echo "================================================================ Quality Gate summary"
	echo "repo     : $ROOT ($(git -C "$ROOT" rev-parse --short HEAD 2>/dev/null || echo '?') $(git -C "$ROOT" rev-parse --abbrev-ref HEAD 2>/dev/null))"
	echo "env      : $(uname -s) MSYSTEM=${MSYSTEM:-n/a} gcc $(gcc -dumpfullversion 2>/dev/null || echo '?')"
	echo "layer    : VK_ADD_LAYER_PATH=${VK_ADD_LAYER_PATH:-<unset>}  GATE_REQUIRE_GPU=${GATE_REQUIRE_GPU:-0}"
	echo "settings : $(compgen -e | grep -E '^GATE_' | sort | while read -r v; do printf '%s=%s ' "$v" "${!v}"; done)"
	echo "logs     : $LOGS"
	local steam_note=""
	if [ "${#STEAM_ABSENT[@]}" -gt 0 ]; then
		steam_note="Steam Audio SDK lane (071) SKIPPED - SDK absent (ABYSSAL_STEAM_AUDIO_LIBRARY_DIR not configured), allowed; the real-SDK cases did NOT run"
		echo "sdk      : $steam_note (lanes: ${STEAM_ABSENT[*]})"
	elif [ "${#STEAM_RAN[@]}" -gt 0 ]; then
		echo "sdk      : Steam Audio SDK lane (071) ran with the library in ${#STEAM_RAN[@]} CMake lanes (ABYSSAL_STEAM_AUDIO_LIBRARY_DIR=${ABYSSAL_STEAM_AUDIO_LIBRARY_DIR:-<cache>})"
	fi
	local line
	for line in "${SUMMARY[@]}"; do echo "  $line"; done
	if [ "$gate_status" = PASS ]; then
		echo "GATE: PASS (${#SUMMARY[@]} lanes: $LANES)${steam_note:+ - $steam_note}"
	else
		echo "GATE: FAIL - $fail_reason"
	fi
}

fail() {  # lane secs reason
	lane_result "$1" FAIL "$2" "$3"
	gate_status=FAIL
	fail_reason="$1: $3"
	print_summary
	exit 1
}

count() { grep -cE "$1" "${@:2}" 2>/dev/null | awk -F: '{ s += $NF } END { print s + 0 }'; }

# Show the first offending lines of a log on failure
show() { echo "---- $1 (last lines)"; tail -n "${2:-30}" "$1"; echo "----"; }

# ---------------------------------------------------------------- Vulkan checks
win32_skip='SKIP: the Vulkan fault test needs a Win32 surface (Windows only)'

gpu_preflight() {
	local probe="$OUT/vulkan-probe" flags
	local -a vulkan_flags
	[ "$gate_windows" = 0 ] || probe+=.exe
	flags=$(pkg-config --cflags --libs vulkan) || return 1
	read -r -a vulkan_flags <<< "$flags"
	# Use the same loader and environment as the tests, not a manifest-path guess.
	gcc -x c - -x none "${vulkan_flags[@]}" -o "$(native_path "$probe")" <<'EOF' || return 1
#include <stdio.h>
#include <vulkan/vulkan.h>

int main(void)
{
	const char *layer = "VK_LAYER_KHRONOS_validation";
	const VkInstanceCreateInfo info = {
		.sType = VK_STRUCTURE_TYPE_INSTANCE_CREATE_INFO,
		.enabledLayerCount = 1,
		.ppEnabledLayerNames = &layer
	};
	VkInstance instance;
	VkResult result = vkCreateInstance(&info, NULL, &instance);
	if (result != VK_SUCCESS) {
		fprintf(stderr, "vkCreateInstance with %s failed (VkResult %d)\n", layer, (int)result);
		return 1;
	}
	uint32_t count = 0;
	result = vkEnumeratePhysicalDevices(instance, &count, NULL);
	vkDestroyInstance(instance, NULL);
	if (result != VK_SUCCESS || count == 0) {
		fprintf(stderr, "no Vulkan physical device (VkResult %d, count %u)\n", (int)result, (unsigned)count);
		return 1;
	}
	printf("Vulkan validation layer loaded; physical devices: %u\n", (unsigned)count);
	return 0;
}
EOF
	"$probe"
}

# Scan CTest output (first file) and the tests' own fresh captures for validation-layer messages, not
# CTest's LastTest.log (a copy). Full multi-line messages are matched against the allow-list of the
# negative-control tests, VUIDs pinned: see tst/gate_validation_scan.awk (self-test:
# tst/check_validation_filter.sh, run by the checks lane).
cmake_log_counts() {
	LC_ALL=C awk -v windows="$gate_windows" -v win32_skip="$win32_skip" -f "$ENGINE_DIR/tst/gate_validation_scan.awk" "$@"
}

# ---------------------------------------------------------------- lanes
lane_cmake() {  # lane build_type extra_cmake_args...
	local lane=$1 type=$2; shift 2
	local dir="$OUT/$lane" t0=$SECONDS
	local log_cfg="$LOGS/$lane.configure.log" log_bld="$LOGS/$lane.build.log" log_tst="$LOGS/$lane.ctest.log"
	echo "== $lane: CMake $type $* (build dir $dir)"
	[ "${GATE_KEEP_BUILD:-0}" = 1 ] || rm -rf "$dir"
	# Native paths for the native cmake: never rely on the MSYS argument conversion (it may be disabled)
	if ! cmake -S "$(native_path "$ROOT")" -B "$(native_path "$dir")" "${CMAKE_GEN[@]}" -DCMAKE_BUILD_TYPE="$type" -DABYSSAL_WERROR=ON \
		-DABYSSAL_BUILD_LAUNCHER="$CMAKE_LAUNCHER" "$@" >"$log_cfg" 2>&1; then
		show "$log_cfg"; fail "$lane" $((SECONDS - t0)) "cmake configure failed"
	fi
	if ! cmake --build "$(native_path "$dir")" -j "$JOBS" >"$log_bld" 2>&1; then
		grep -E "error|warning:" "$log_bld" | head -40
		show "$log_bld"; fail "$lane" $((SECONDS - t0)) "cmake build failed"
	fi
	local warnings; warnings=$(count 'warning:' "$log_cfg" "$log_bld")
	# -V: the output of passing tests too (validation messages, SKIP reasons)
	(cd "$dir" && ctest -V --timeout 900) >"$log_tst" 2>&1
	local rc=$?
	local total passed failed skipped vmsg vmsg_all platform_skips validation_counts log steam allowed_skips
	local -a extra_logs=()
	# "100% tests passed out of N" or "NN% tests passed, F tests failed out of N"
	total=$(sed -nE 's/.*tests passed.* out of ([0-9]+).*/\1/p' "$log_tst" | tail -1)
	failed=$(sed -nE 's/.* ([0-9]+) tests? failed out of.*/\1/p' "$log_tst" | tail -1)
	failed=${failed:-0}
	passed=$(count 'Test +#[0-9]+: .* +Passed' "$log_tst")
	skipped=$(count 'Test +#[0-9]+: .*(\*\*\*Skipped|Not Run)' "$log_tst")
	for log in "$dir"/engine/*.log "$dir"/platform/glfw/*.log; do
		[ -f "$log" ] && [ "$log" -nt "$log_bld" ] && extra_logs+=("$log")
	done
	validation_counts=$(cmake_log_counts "$log_tst" "${extra_logs[@]}") \
		|| fail "$lane" $((SECONDS - t0)) "cannot scan Vulkan logs"
	read -r vmsg vmsg_all platform_skips <<< "$validation_counts"
	# Optional Steam Audio SDK lane (071): allowed skip only when the SDK is absent and not configured
	steam=$(gate_steam_audio_status "$log_tst" "$dir")
	allowed_skips=$platform_skips
	case "$steam" in
		absent) allowed_skips=$((allowed_skips + 1)); STEAM_ABSENT+=("$lane") ;;
		ran) STEAM_RAN+=("$lane") ;;
	esac
	local details="build ok, warnings=$warnings; ctest total=${total:-?} passed=$passed failed=$failed skipped=$skipped (platform-only=$platform_skips, steam-audio 071: $steam); validation lines unexpected=$vmsg (all=$vmsg_all)"
	if [ "$skipped" -gt 0 ]; then
		echo "   skipped tests:"; grep -E 'Test +#[0-9]+: .*(\*\*\*Skipped|Not Run)' "$log_tst" | sed 's/^/     /'
	fi
	if [ "$rc" -ne 0 ] || [ -z "$total" ]; then
		grep -E 'Test +#[0-9]+: .*(Failed|Timeout|Exception|\*\*\*)' "$log_tst" | grep -v Skipped | head -20
		fail "$lane" $((SECONDS - t0)) "ctest rc=$rc - $details"
	fi
	[ "$warnings" -eq 0 ] || fail "$lane" $((SECONDS - t0)) "$warnings compiler warnings (expected 0) - $details"
	[ "$vmsg" -eq 0 ] || fail "$lane" $((SECONDS - t0)) "$vmsg validation-layer messages - $details"
	if [ "$steam" = required ]; then
		fail "$lane" $((SECONDS - t0)) "Steam Audio library directory configured but test 071 was skipped - $details"
	fi
	if [ "${GATE_REQUIRE_GPU:-0}" = 1 ] && [ "$skipped" -gt "$allowed_skips" ]; then
		fail "$lane" $((SECONDS - t0)) "GATE_REQUIRE_GPU=1 but $((skipped - allowed_skips)) unexpected test skips - $details"
	fi
	lane_result "$lane" PASS $((SECONDS - t0)) "$details"
}

lane_make() {  # lane mode [extra make variables...]
	local lane=$1 mode=$2 t0=$SECONDS; shift 2
	local log_cln="$LOGS/$lane.clean.log" log_bld="$LOGS/$lane.build.log" log_tst="$LOGS/$lane.unit_tests.log"
	echo "== $lane: engine Makefile MODE=$mode WERROR=1 $* (clean first: obj/ is shared between modes)"
	# clean + clean_all_tests: objects, test objects and binaries of the previous mode
	(cd "$ENGINE_DIR" && "${MAKE_CMD[@]}" clean clean_all_tests && rm -rf obj bin) >"$log_cln" 2>&1 \
		|| { show "$log_cln"; fail "$lane" $((SECONDS - t0)) "make clean failed"; }
	if ! (cd "$ENGINE_DIR" && "${MAKE_CMD[@]}" -j"$JOBS" MODE="$mode" WERROR=1 "$@") >"$log_bld" 2>&1; then
		grep -E "error|warning:" "$log_bld" | head -40
		show "$log_bld"; fail "$lane" $((SECONDS - t0)) "make build failed"
	fi
	# unit_tests runs the suites in sequence: -j only for the compilation phase
	(cd "$ENGINE_DIR" && "${MAKE_CMD[@]}" -j"$JOBS" -O MODE="$mode" WERROR=1 "$@" unit_tests) >"$log_tst" 2>&1
	local rc=$?
	# Probe the objects just built by unit_tests, before the next lane cleans them.
	if [ "$rc" -eq 0 ]; then
		(cd "$ENGINE_DIR" && bash tst/check_layout_dependencies.sh) >>"$log_tst" 2>&1 || {
			show "$log_tst"; fail "$lane" $((SECONDS - t0)) "incremental header dependency check failed";
		}
	fi
	local warnings skipped platform_skips=0 vmsg suites
	warnings=$(count 'warning:' "$log_bld" "$log_tst")
	skipped=$(count '(^|[^A-Za-z_])SKIP(:|PED| )' "$log_tst")
	if [ "$gate_windows" = 0 ] && grep -Fxq "$win32_skip" "$log_tst"; then platform_skips=1; fi
	vmsg=$(count 'validation layer:' "$log_tst" "$ENGINE_DIR"/bin/tst/*.log)
	suites=$(count '(passed|PASSED|: OK$| OK$|All tests passed)' "$log_tst")
	local details="build ok, warnings=$warnings; unit_tests rc=$rc, pass lines=$suites, skipped=$skipped (platform-only=$platform_skips); validation lines=$vmsg"
	if [ "$skipped" -gt 0 ]; then
		echo "   skip lines:"; grep -E '(^|[^A-Za-z_])SKIP(:|PED| )' "$log_tst" | sed 's/^/     /'
	fi
	if [ "$rc" -ne 0 ]; then
		grep -iE "fail|error" "$log_tst" | head -30
		show "$log_tst"; fail "$lane" $((SECONDS - t0)) "unit_tests failed - $details"
	fi
	[ "$warnings" -eq 0 ] || fail "$lane" $((SECONDS - t0)) "$warnings compiler warnings (expected 0) - $details"
	[ "$vmsg" -eq 0 ] || fail "$lane" $((SECONDS - t0)) "$vmsg validation-layer messages - $details"
	if [ "${GATE_REQUIRE_GPU:-0}" = 1 ] && [ "$skipped" -gt "$platform_skips" ]; then
		fail "$lane" $((SECONDS - t0)) "GATE_REQUIRE_GPU=1 but $((skipped - platform_skips)) unexpected skip lines - $details"
	fi
	lane_result "$lane" PASS $((SECONDS - t0)) "$details"
}

lane_checks() {
	local lane=checks t0=$SECONDS log="$LOGS/checks.log" lib=""
	echo "== checks: check_glfw_free.sh + check_frame_alloc.sh + check_validation_filter.sh + check_gate_rules.sh + check_helper_copy.sh"
	[ -f "$ENGINE_DIR/lib/libabyssal_engine.a" ] && lib=lib/libabyssal_engine.a
	: >"$log"
	(cd "$ENGINE_DIR" && bash ./tst/check_glfw_free.sh . $lib) >>"$log" 2>&1 \
		|| { show "$log"; fail "$lane" $((SECONDS - t0)) "check_glfw_free failed"; }
	(cd "$ENGINE_DIR" && bash ./tst/check_frame_alloc.sh .) >>"$log" 2>&1 \
		|| { show "$log"; fail "$lane" $((SECONDS - t0)) "check_frame_alloc failed"; }
	bash "$ENGINE_DIR/tst/check_validation_filter.sh" >>"$log" 2>&1 \
		|| { show "$log"; fail "$lane" $((SECONDS - t0)) "validation-message filter self-test failed"; }
	bash "$ENGINE_DIR/tst/check_gate_rules.sh" >>"$log" 2>&1 \
		|| { show "$log"; fail "$lane" $((SECONDS - t0)) "gate rules self-test failed"; }
	local helper copies
	helper=$(bash "$ENGINE_DIR/tst/check_helper_copy.sh" 2>>"$log") \
		|| { echo "$helper" >>"$log"; show "$log"; fail "$lane" $((SECONDS - t0)) "msys2_env.sh copy drifted: $(grep -o 'FAIL [^ ]*' <<<"$helper" | tr '\n' ' ')"; }
	echo "$helper" >>"$log"
	# "launcher OK, apps/00_... SKIP, ..." from the "check_helper_copy: <STATUS> <copy>..." lines
	copies=$(awk '{ c = $3; sub(/\/bld\/msys2_env\.sh$/, "", c); printf "%s%s %s", (NR > 1 ? ", " : ""), c, $2 }' <<<"$helper")
	lane_result "$lane" PASS $((SECONDS - t0)) "check_glfw_free OK (archive ${lib:-not built, sources only}), check_frame_alloc OK, validation filter self-test OK, gate rules self-test OK, msys2_env.sh copies: $copies"
}

lane_launcher() {  # GATE_LAUNCHER=1: launcher Makefile (MODE=debug) build + `check` (test_unit against the stub engine)
	local lane=launcher t0=$SECONDS dir="$ROOT/launcher"
	local log_cln="$LOGS/$lane.clean.log" log_bld="$LOGS/$lane.build.log" log_tst="$LOGS/$lane.check.log"
	echo "== $lane: launcher Makefile clean, build, check ($dir)"
	[ -f "$dir/Makefile" ] || fail "$lane" 0 "GATE_LAUNCHER=1 but no launcher checkout at $dir"
	(cd "$dir" && "${LAUNCHER_MAKE[@]}" clean) >"$log_cln" 2>&1 \
		|| { show "$log_cln"; fail "$lane" $((SECONDS - t0)) "launcher make clean failed"; }
	if ! (cd "$dir" && "${LAUNCHER_MAKE[@]}" -j"$JOBS" build) >"$log_bld" 2>&1; then
		grep -E "error|warning:" "$log_bld" | head -40
		show "$log_bld"; fail "$lane" $((SECONDS - t0)) "launcher build failed"
	fi
	(cd "$dir" && "${LAUNCHER_MAKE[@]}" check) >"$log_tst" 2>&1
	local rc=$? warnings
	warnings=$(count 'warning:' "$log_bld" "$log_tst")
	local details="build ok, warnings=$warnings; check rc=$rc: $(grep -E '[0-9]+ (tests?|checks?)|passed|failed' "$log_tst" | tail -1)"
	if [ "$rc" -ne 0 ]; then
		show "$log_tst"; fail "$lane" $((SECONDS - t0)) "launcher check failed - $details"
	fi
	[ "$warnings" -eq 0 ] || fail "$lane" $((SECONDS - t0)) "$warnings compiler warnings (expected 0) - $details"
	lane_result "$lane" PASS $((SECONDS - t0)) "$details"
}

# ---------------------------------------------------------------- preflight
echo "run_gate: repo $ROOT, out $OUT, jobs $JOBS, lanes: $LANES"
for tool in cmake gcc make pkg-config; do
	command -v "$tool" >/dev/null 2>&1 || { echo "run_gate: '$tool' not found" >&2; exit 2; }
done
if [ "${GATE_REQUIRE_GPU:-0}" = 1 ]; then
	preflight_log="$LOGS/vulkan-preflight.log"
	t0=$SECONDS
	if ! gpu_preflight >"$preflight_log" 2>&1; then
		show "$preflight_log"
		fail vulkan-preflight $((SECONDS - t0)) "GATE_REQUIRE_GPU=1 but the Vulkan layer/device probe failed"
	fi
	printf 'run_gate: %s\n' "$(<"$preflight_log")"
fi

for lane in $LANES; do
	case "$lane" in
		cmake-debug)   lane_cmake cmake-debug Debug ;;
		cmake-release) lane_cmake cmake-release Release ;;
		make-debug)    lane_make make-debug debug ;;
		make-release)  lane_make make-release release ;;
		checks)        lane_checks ;;
		ubsan)         lane_cmake ubsan Debug -DABYSSAL_SANITIZE=ubsan ;;
		cmake-hardening) lane_cmake cmake-hardening Release -DABYSSAL_SANITIZE=hardening ;;
		make-hardening)  lane_make make-hardening release SANITIZE=hardening ;;
		launcher)      lane_launcher ;;
		*) echo "run_gate: unknown lane '$lane'" >&2; exit 2 ;;
	esac
done

print_summary
exit 0
