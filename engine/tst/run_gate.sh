#!/usr/bin/env bash
# run_gate.sh - Quality Gate of the abyssal-engine repository (docs/CONVENTIONS.md section 5).
#
# Usage: engine/tst/run_gate.sh            (from anywhere; also `make -C engine gate`)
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
# Every lane asserts 0 compiler warnings ("warning:" in its build logs) and reports skipped tests and
# validation-layer messages ("validation layer:", the engine debug callback). A summary table with
# counts and durations is printed at the end, PASS or FAIL.
#
# Environment:
#   GATE_LANES="a b ..."  lanes to run (default: all above, ubsan only with GATE_UBSAN=1)
#   GATE_UBSAN=1          add the UBSan trap lane
#   GATE_HARDENING=1      add the two hardening lanes
#   GATE_REQUIRE_GPU=1    FAIL when a test was skipped (no Vulkan device / layer) or the layer is missing
#   GATE_KEEP_BUILD=1     reuse the CMake build trees instead of starting from scratch
#   GATE_JOBS=N           parallel jobs (default: nproc)
#   GATE_OUT=<dir>        build trees + logs (default <repo>/build-gate, gitignored by build-*/)
#   GATE_MSYSTEM=UCRT64   MSYS2 environment selected on Windows (default UCRT64)
#   MSYS2_ROOT            MSYS2 directory, when it cannot be derived (see engine/bld/msys2_env.sh)
#   VK_ADD_LAYER_PATH     validation layer dir; on MSYS2 defaults to $MSYSTEM_PREFIX/bin when the
#                         layer manifest is there
#
# Windows: outside a genuine MSYS2 UCRT64 shell (Git Bash included) the script re-executes itself in the
# MSYS2 login bash (root derived, never a literal: engine/bld/msys2_env.sh). Linux: plain make, native tools.

set -u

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
	if [ -z "${VK_ADD_LAYER_PATH:-}" ] && [ -f "${MSYSTEM_PREFIX}/bin/VkLayer_khronos_validation.json" ]; then
		export VK_ADD_LAYER_PATH="$(cygpath -w "${MSYSTEM_PREFIX}/bin")"
	fi
else
	MAKE_CMD=(make)
fi
if command -v ninja >/dev/null 2>&1; then CMAKE_GEN=(-G Ninja); else CMAKE_GEN=(); fi

# ---------------------------------------------------------------- lane bookkeeping
LANES="${GATE_LANES:-cmake-debug cmake-release make-debug make-release checks}"
if [ -z "${GATE_LANES:-}" ]; then
	[ "${GATE_UBSAN:-0}" = 1 ] && LANES="$LANES ubsan"
	[ "${GATE_HARDENING:-0}" = 1 ] && LANES="$LANES cmake-hardening make-hardening"
fi

SUMMARY=()
gate_status=PASS
fail_reason=""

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
	echo "logs     : $LOGS"
	local line
	for line in "${SUMMARY[@]}"; do echo "  $line"; done
	if [ "$gate_status" = PASS ]; then
		echo "GATE: PASS (${#SUMMARY[@]} lanes: $LANES)"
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

# ---------------------------------------------------------------- lanes
lane_cmake() {  # lane build_type extra_cmake_args...
	local lane=$1 type=$2; shift 2
	local dir="$OUT/$lane" t0=$SECONDS
	local log_cfg="$LOGS/$lane.configure.log" log_bld="$LOGS/$lane.build.log" log_tst="$LOGS/$lane.ctest.log"
	echo "== $lane: CMake $type $* (build dir $dir)"
	[ "${GATE_KEEP_BUILD:-0}" = 1 ] || rm -rf "$dir"
	# Native paths for the native cmake: never rely on the MSYS argument conversion (it may be disabled)
	if ! cmake -S "$(native_path "$ROOT")" -B "$(native_path "$dir")" "${CMAKE_GEN[@]}" -DCMAKE_BUILD_TYPE="$type" -DABYSSAL_WERROR=ON "$@" >"$log_cfg" 2>&1; then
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
	local total passed failed skipped vmsg vmsg_all extra_logs
	# "100% tests passed out of N" or "NN% tests passed, F tests failed out of N"
	total=$(sed -nE 's/.*tests passed.* out of ([0-9]+).*/\1/p' "$log_tst" | tail -1)
	failed=$(sed -nE 's/.* ([0-9]+) tests? failed out of.*/\1/p' "$log_tst" | tail -1)
	failed=${failed:-0}
	passed=$(count 'Test +#[0-9]+: .* +Passed' "$log_tst")
	skipped=$(count 'Test +#[0-9]+: .*(\*\*\*Skipped|Not Run)' "$log_tst")
	extra_logs=$(find "$dir" -name '*.log' -path '*engine*' -newer "$log_bld" 2>/dev/null)
	# Validation messages: those printed by a negative-control test (a test that provokes them on purpose
	# and checks the layer reports them: "negative control" in its output) are expected, any other fails.
	vmsg_all=$(count 'validation layer:' "$log_tst" $extra_logs)
	vmsg=$(awk '
		match($0, /^[0-9]+: /) { id = substr($0, 1, RLENGTH) }
		/negative control/ { neg[id] = 1 }
		/validation layer:/ { n[id]++ }
		END { for(i in n) if(!(i in neg)) s += n[i]; print s + 0 }' "$log_tst")
	vmsg=$((vmsg + $(count 'validation layer:' $extra_logs)))
	local details="build ok, warnings=$warnings; ctest total=${total:-?} passed=$passed failed=$failed skipped=$skipped; validation msgs unexpected=$vmsg (all=$vmsg_all, rest from negative controls)"
	if [ "$skipped" -gt 0 ]; then
		echo "   skipped tests:"; grep -E 'Test +#[0-9]+: .*(\*\*\*Skipped|Not Run)' "$log_tst" | sed 's/^/     /'
	fi
	if [ "$rc" -ne 0 ] || [ -z "$total" ]; then
		grep -E 'Test +#[0-9]+: .*(Failed|Timeout|Exception|\*\*\*)' "$log_tst" | grep -v Skipped | head -20
		fail "$lane" $((SECONDS - t0)) "ctest rc=$rc - $details"
	fi
	[ "$warnings" -eq 0 ] || fail "$lane" $((SECONDS - t0)) "$warnings compiler warnings (expected 0) - $details"
	[ "$vmsg" -eq 0 ] || fail "$lane" $((SECONDS - t0)) "$vmsg validation-layer messages - $details"
	if [ "${GATE_REQUIRE_GPU:-0}" = 1 ] && [ "$skipped" -gt 0 ]; then
		fail "$lane" $((SECONDS - t0)) "GATE_REQUIRE_GPU=1 but $skipped tests skipped - $details"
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
	local warnings skipped vmsg suites
	warnings=$(count 'warning:' "$log_bld" "$log_tst")
	skipped=$(count '(^|[^A-Za-z_])SKIP(:|PED| )' "$log_tst")
	vmsg=$(count 'validation layer:' "$log_tst" "$ENGINE_DIR"/bin/tst/*.log)
	suites=$(count '(passed|PASSED|: OK$| OK$|All tests passed)' "$log_tst")
	local details="build ok, warnings=$warnings; unit_tests rc=$rc, pass lines=$suites, skipped=$skipped; validation msgs=$vmsg"
	if [ "$skipped" -gt 0 ]; then
		echo "   skip lines:"; grep -E '(^|[^A-Za-z_])SKIP(:|PED| )' "$log_tst" | sed 's/^/     /'
	fi
	if [ "$rc" -ne 0 ]; then
		grep -iE "fail|error" "$log_tst" | head -30
		show "$log_tst"; fail "$lane" $((SECONDS - t0)) "unit_tests failed - $details"
	fi
	[ "$warnings" -eq 0 ] || fail "$lane" $((SECONDS - t0)) "$warnings compiler warnings (expected 0) - $details"
	[ "$vmsg" -eq 0 ] || fail "$lane" $((SECONDS - t0)) "$vmsg validation-layer messages - $details"
	if [ "${GATE_REQUIRE_GPU:-0}" = 1 ] && [ "$skipped" -gt 0 ]; then
		fail "$lane" $((SECONDS - t0)) "GATE_REQUIRE_GPU=1 but $skipped skip lines - $details"
	fi
	lane_result "$lane" PASS $((SECONDS - t0)) "$details"
}

lane_checks() {
	local lane=checks t0=$SECONDS log="$LOGS/checks.log" lib=""
	echo "== checks: check_glfw_free.sh + check_frame_alloc.sh"
	[ -f "$ENGINE_DIR/lib/libabyssal_engine.a" ] && lib=lib/libabyssal_engine.a
	: >"$log"
	(cd "$ENGINE_DIR" && bash ./tst/check_glfw_free.sh . $lib) >>"$log" 2>&1 \
		|| { show "$log"; fail "$lane" $((SECONDS - t0)) "check_glfw_free failed"; }
	(cd "$ENGINE_DIR" && bash ./tst/check_frame_alloc.sh .) >>"$log" 2>&1 \
		|| { show "$log"; fail "$lane" $((SECONDS - t0)) "check_frame_alloc failed"; }
	lane_result "$lane" PASS $((SECONDS - t0)) "check_glfw_free OK (archive ${lib:-not built, sources only}), check_frame_alloc OK"
}

# ---------------------------------------------------------------- preflight
echo "run_gate: repo $ROOT, out $OUT, jobs $JOBS, lanes: $LANES"
for tool in cmake gcc make; do
	command -v "$tool" >/dev/null 2>&1 || { echo "run_gate: '$tool' not found" >&2; exit 2; }
done
if [ -z "${VK_ADD_LAYER_PATH:-}" ] && [ "$gate_windows" = 1 ]; then
	echo "run_gate: WARNING validation layer manifest not found under ${MSYSTEM_PREFIX}/bin: GPU negative controls will skip"
	if [ "${GATE_REQUIRE_GPU:-0}" = 1 ]; then
		gate_status=FAIL; fail_reason="GATE_REQUIRE_GPU=1 but no validation layer"; print_summary; exit 1
	fi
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
		*) echo "run_gate: unknown lane '$lane'" >&2; exit 2 ;;
	esac
done

print_summary
exit 0
