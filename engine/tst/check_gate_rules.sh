#!/bin/bash
# check_gate_rules.sh - self-test of the Quality Gate decision rules (engine/tst/gate_rules.sh, used by
# engine/tst/run_gate.sh). Run by the gate's checks lane; plain bash + coreutils + grep/sed.
#
# Verdicts checked (fabricated CTest -V logs and build dirs in the real format):
#   steam 1. 071 skipped, "library absent" line, nothing configured         -> absent (allowed skip)
#   steam 2. same skip, CTestTestfile requires the library                  -> required (hard failure)
#   steam 3. same skip, CMake cache holds a library directory               -> required
#   steam 4. same skip, ABYSSAL_STEAM_AUDIO_LIBRARY_DIR exported            -> required
#   steam 5. 071 skipped without its "library absent" line                  -> unexplained (unexpected skip)
#   steam 6. 071 passed / 7. 071 failed / 8. 071 not in the build           -> ran / ran / none
#   args  1. NAME=VALUE for GATE_* / ABYSSAL_* exported; 2. other arguments refused
#   env   1. stripped environment detected; 2. COMSPEC or USERPROFILE present, or 3. the gate's own
#            re-execution: not stripped
#   gate  (Windows only, end to end) run_gate.sh started with a stripped environment and no argument
#            refuses with exit 2 before any lane; with a NAME=VALUE argument it gets past the check (stops
#            on the deliberately unknown lane, exit 2 with that message).
# Usage: check_gate_rules.sh       Exit: 0 all verdicts as expected, 1 otherwise.
here="$(cd "$(dirname "$0")" && pwd)"
. "$here/gate_rules.sh" || exit 1
tmp="$(mktemp -d)" || exit 1
trap 'rm -rf "$tmp"' EXIT
status=0

verdict() {  # name expected got
	if [ "$2" = "$3" ]; then
		echo "check_gate_rules: OK   $1 ($3)"
	else
		echo "check_gate_rules: FAIL $1 (got '$3', expected '$2')"
		status=1
	fi
}

ctest_071() {  # dir result_line_suffix [skip_line]: CTest -V excerpt with test 071 as #39
	mkdir -p "$1/engine"
	{
		printf '%s\n' '      Start 39: abyssal_engine_steam_audio_tests' \
			'39: Test command: abyssal_engine_steam_audio_tests.exe' \
			'39: 071 Steam Audio backend (run-time library)'
		[ -z "${3:-}" ] || printf '%s\r\n' "$3"
		printf '%s\n' "39/81 Test #39: abyssal_engine_steam_audio_tests .......................$2"
	} >"$1/ctest.log"
}
absent_line='39: SKIPPED (library absent: real-SDK cases skipped)'
skipped='***Skipped   0.05 sec'

steam() {  # dir -> status, ABYSSAL_STEAM_AUDIO_LIBRARY_DIR unset unless the caller sets it
	gate_steam_audio_status "$1/ctest.log" "$1"
}

unset ABYSSAL_STEAM_AUDIO_LIBRARY_DIR
d="$tmp/s1"; ctest_071 "$d" "$skipped" "$absent_line"
verdict "steam 1: skipped, SDK absent, not configured" absent "$(steam "$d")"

d="$tmp/s2"; ctest_071 "$d" "$skipped" "$absent_line"
printf '%s\n' 'set_tests_properties([=[abyssal_engine_steam_audio_tests]=] PROPERTIES ENVIRONMENT "ABYSSAL_TEST_STEAM_AUDIO_REQUIRED=1")' \
	>"$d/engine/CTestTestfile.cmake"
verdict "steam 2: skipped, CTest requires the library" required "$(steam "$d")"

d="$tmp/s3"; ctest_071 "$d" "$skipped" "$absent_line"
printf '%s\n' 'ABYSSAL_STEAM_AUDIO_LIBRARY_DIR:PATH=C:/sdk/lib/windows-x64' >"$d/CMakeCache.txt"
verdict "steam 3: skipped, library dir in the CMake cache" required "$(steam "$d")"

d="$tmp/s4"; ctest_071 "$d" "$skipped" "$absent_line"
printf '%s\n' 'ABYSSAL_STEAM_AUDIO_LIBRARY_DIR:PATH=' >"$d/CMakeCache.txt"
verdict "steam 4: skipped, library dir exported" required "$(ABYSSAL_STEAM_AUDIO_LIBRARY_DIR=/sdk steam "$d")"

d="$tmp/s5"; ctest_071 "$d" "$skipped"
verdict "steam 5: skipped without the library-absent line" unexplained "$(steam "$d")"

d="$tmp/s6"; ctest_071 "$d" '   Passed    0.06 sec'
verdict "steam 6: 071 passed" ran "$(steam "$d")"

d="$tmp/s7"; ctest_071 "$d" '***Failed    0.06 sec'
verdict "steam 7: 071 failed (ctest decides)" ran "$(steam "$d")"

d="$tmp/s8"; mkdir -p "$d"; printf '%s\n' '1/1 Test #1: abyssal_engine_api_tests .....   Passed    0.01 sec' >"$d/ctest.log"
verdict "steam 8: 071 not in the build" none "$(steam "$d")"

# ---- NAME=VALUE arguments
got=$(unset GATE_UBSAN ABYSSAL_X; gate_apply_args GATE_UBSAN=1 'ABYSSAL_X=a b' && printf '%s|%s' "$GATE_UBSAN" "$ABYSSAL_X")
verdict "args 1: GATE_* / ABYSSAL_* exported" '1|a b' "$got"
got=ok
for bad in --ubsan GATE_UBSAN FOO=1 'GATE_A-B=1' 'PATH=/x'; do
	(gate_apply_args "$bad") 2>/dev/null && got="accepted $bad"
done
verdict "args 2: other arguments refused" ok "$got"

# ---- stripped environment
stripped() { (eval "$1"; gate_env_stripped) && echo stripped || echo full; }
verdict "env 1: no COMSPEC / USERPROFILE" stripped "$(stripped 'unset COMSPEC USERPROFILE ABYSSAL_MSYS2_REEXEC')"
verdict "env 2a: COMSPEC present" full "$(stripped 'unset USERPROFILE ABYSSAL_MSYS2_REEXEC; COMSPEC=cmd.exe')"
verdict "env 2b: USERPROFILE present" full "$(stripped 'unset COMSPEC ABYSSAL_MSYS2_REEXEC; USERPROFILE=C:/u')"
verdict "env 3: the gate's own re-execution" full "$(stripped 'unset COMSPEC USERPROFILE; ABYSSAL_MSYS2_REEXEC=1')"

# ---- end to end on Windows: the real hop strips the environment like env -i does here
case "$(uname -s 2>/dev/null)" in
	MINGW*|MSYS*|CYGWIN*)
		bash_exe=$(command -v bash)
		out=$(env -i PATH="$PATH" HOME="${HOME:-/}" SYSTEMROOT="${SYSTEMROOT:-}" "$bash_exe" "$here/run_gate.sh" 2>&1)
		rc=$?
		got="rc=$rc"; grep -q 'REFUSED - stripped environment' <<<"$out" && got="$got refused"
		verdict "gate 1: stripped environment, no argument" "rc=2 refused" "$got"
		out=$(env -i PATH="$PATH" HOME="${HOME:-/}" SYSTEMROOT="${SYSTEMROOT:-}" MSYSTEM="${MSYSTEM:-}" \
			"$bash_exe" "$here/run_gate.sh" GATE_OUT="$(cygpath -m "$tmp/gate-out" 2>/dev/null || echo "$tmp/gate-out")" \
			GATE_LANES=no-such-lane 2>&1)
		rc=$?
		got="rc=$rc"
		grep -q 'REFUSED' <<<"$out" && got="$got refused"
		grep -q "unknown lane 'no-such-lane'" <<<"$out" && got="$got settings-received"
		verdict "gate 2: stripped environment, settings as arguments" "rc=2 settings-received" "$got"
		;;
	*) echo "check_gate_rules: SKIP gate 1-2 (Windows-only hop)" ;;
esac

exit $status
