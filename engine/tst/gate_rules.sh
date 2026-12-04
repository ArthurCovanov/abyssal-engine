# gate_rules.sh - decision rules of the Quality Gate (engine/tst/run_gate.sh), sourced, never executed.
# Self-test: engine/tst/check_gate_rules.sh (run by the gate's checks lane). Plain bash; sourcing it has no
# side effect.
#
# 1. Settings as arguments: run_gate.sh accepts NAME=VALUE arguments for GATE_*, ABYSSAL_*, VK_*, VULKAN_*
#    and MSYS2_ROOT (gate_apply_args). Arguments always survive a process hop; the environment may not.
# 2. Stripped environment (gate_env_stripped): Git for Windows and MSYS2 ship two different msys-2.0.dll
#    runtimes. A program of one started from the other receives only PATH, HOME, MSYSTEM, TERM, SYSTEMDRIVE,
#    SYSTEMROOT and WINDIR: every GATE_* / ABYSSAL_* export is lost, and a gate started that way would run
#    its 5 default lanes and print PASS although GATE_UBSAN/HARDENING/LAUNCHER/REQUIRE_GPU were requested.
#    Windows always defines COMSPEC and USERPROFILE, so their absence (outside the gate's own re-execution,
#    which forwards the settings as arguments) identifies that hop: the gate refuses to run unless the
#    settings are given as arguments.
# 3. Optional Steam Audio SDK lane (gate_steam_audio_status): test 071 (abyssal_engine_steam_audio_tests)
#    exits 77 when the Steam Audio library is absent. That skip is allowed, like the Win32-only platform
#    skip, ONLY when no library directory was configured (CMake cache / ABYSSAL_STEAM_AUDIO_LIBRARY_DIR
#    exported) and the test printed its "library absent" line. A skip with a configured directory is a hard
#    failure; any other skip of 071 is an unexpected skip.

# NAME=VALUE arguments of run_gate.sh -> exported. Anything else: message, return 1.
gate_apply_args() {
	local arg name
	for arg in "$@"; do
		name=${arg%%=*}
		case "$arg" in
			GATE_*=*|ABYSSAL_*=*|VK_*=*|VULKAN_*=*|MSYS2_ROOT=*)
				if [[ "$name" =~ ^[A-Za-z_][A-Za-z0-9_]*$ ]]; then
					export "$arg"
					continue
				fi ;;
		esac
		echo "run_gate: unknown argument '$arg' (only NAME=VALUE for GATE_*, ABYSSAL_*, VK_*, VULKAN_*, MSYS2_ROOT)" >&2
		return 1
	done
	return 0
}

# 0 when this Windows process received the stripped environment of a Git Bash <-> MSYS2 runtime hop.
# Call it on Windows only (MINGW*/MSYS*/CYGWIN*), before msys2_enter.
gate_env_stripped() {
	[ -z "${ABYSSAL_MSYS2_REEXEC:-}" ] && [ -z "${COMSPEC:-}" ] && [ -z "${USERPROFILE:-}" ]
}

# Steam Audio SDK lane of one CMake lane: gate_steam_audio_status <ctest -V log> <cmake build dir>
# Prints one word:
#   none         071 is not part of this build
#   ran          071 ran (passed or failed: the ctest result decides)
#   absent       071 skipped, library absent and no library directory configured: allowed skip
#   required     071 skipped although a library directory was configured or exported: hard failure
#   unexplained  071 skipped without its "library absent" line: unexpected skip
gate_steam_audio_status() {
	local log=$1 dir=$2 line id
	line=$(grep -E 'Test +#[0-9]+: abyssal_engine_steam_audio_tests ' "$log" 2>/dev/null | tail -n 1)
	if [ -z "$line" ]; then echo none; return 0; fi
	case "$line" in
		*'***Skipped'*) ;;
		*) echo ran; return 0 ;;
	esac
	if [ -n "${ABYSSAL_STEAM_AUDIO_LIBRARY_DIR:-}" ] \
		|| grep -qs 'ABYSSAL_TEST_STEAM_AUDIO_REQUIRED=1' "$dir/engine/CTestTestfile.cmake" \
		|| grep -qsE '^ABYSSAL_STEAM_AUDIO_LIBRARY_DIR:[A-Z]+=.' "$dir/CMakeCache.txt"; then
		echo required; return 0
	fi
	id=$(sed -nE 's/.*Test +#([0-9]+): abyssal_engine_steam_audio_tests .*/\1/p' <<<"$line")
	if grep -qE "^$id: SKIPPED \(library absent: real-SDK cases skipped\)" "$log"; then
		echo absent
	else
		echo unexplained
	fi
}
