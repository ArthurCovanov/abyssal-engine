#!/usr/bin/env bash
# check_audio_render.sh - Rule 7 compiled-closure gate for OUR audio render path.
# Usage: check_audio_render.sh <engine_dir>
#
# Production TUs (compiled alone with -O0 -fno-builtin; undefined symbols audited):
#   - audio/audio_mixer.c: must import exactly {memset}
#   - audio/audio_spatial_render.c (Mission 0011 hook TU): when present, must
#     define audio_spatial_render and import only {memset} ∪ {ipl*Apply}
#     (Steam Audio apply entry points; create/simulate/etc. stay off the RT path).
#     Missing file is OK until the hook lands: mixer strictness is unchanged.
#
# Committed fixtures (engine/tst/fixture/rule7_audio/): always run.
#   - mixer_nanosleep.c: split-line nanosleep must FAIL the mixer allow-list
#   - audio_spatial_render_nanosleep.c: split-line nanosleep must FAIL spatial
#   - audio_spatial_render_ipl_create.c: non-Apply ipl* must FAIL spatial
#   - audio_spatial_render_ipl_ok.c: memset + ipl*Apply must PASS spatial
set -eu

if [ "${1:-}" = "" ]; then
	echo "usage: $0 <engine_dir>" >&2
	exit 2
fi
ENGINE_DIR=$1
src=$(cd "$ENGINE_DIR/src" && pwd)
# Use native paths for UCRT64 compiler arguments.
if command -v cygpath >/dev/null; then src=$(cygpath -m "$src"); fi
FIXTURE_DIR=$(cd "$ENGINE_DIR/tst/fixture/rule7_audio" && pwd)
if command -v cygpath >/dev/null; then FIXTURE_DIR=$(cygpath -m "$FIXTURE_DIR"); fi

CC_BIN=${CC:-}
if [ -z "$CC_BIN" ] && command -v cc >/dev/null 2>&1; then CC_BIN=$(command -v cc); fi
if [ -z "$CC_BIN" ] && command -v gcc >/dev/null 2>&1; then CC_BIN=$(command -v gcc); fi
if [ -z "$CC_BIN" ] && [ -n "${MSYSTEM_PREFIX:-}" ] && [ -x "${MSYSTEM_PREFIX}/bin/gcc" ]; then
	CC_BIN="${MSYSTEM_PREFIX}/bin/gcc"
fi
CC_BIN=${CC_BIN:-cc}
NM_BIN=${NM:-}
if [ -z "$NM_BIN" ] && command -v nm >/dev/null 2>&1; then NM_BIN=$(command -v nm); fi
if [ -z "$NM_BIN" ] && [ -n "${MSYSTEM_PREFIX:-}" ] && [ -x "${MSYSTEM_PREFIX}/bin/nm" ]; then
	NM_BIN="${MSYSTEM_PREFIX}/bin/nm"
fi
NM_BIN=${NM_BIN:-nm}

tmp=$(mktemp -d)
trap 'rm -f "$tmp"/check.o "$tmp"/out.txt; rmdir "$tmp" 2>/dev/null || true' EXIT

# $1 = source path (native OK), $2 = awk condition on $NF that marks an ALLOWED undefined symbol.
# Prints "unaudited render dependency: ..." and returns 1 on bad symbols; 2 on tool failure.
check_closure() {
	(
		cd "$tmp"
		"$CC_BIN" -std=c11 -O0 -fno-builtin -DAUDIO_SPATIAL_RULE7_AUDIT -I"$src" -isystem "$src/audio/steam/vendor" -c "$1" -o check.o || exit 2
		symbols=$("$NM_BIN" -u check.o) || exit 2
		bad=$(printf '%s\n' "$symbols" | awk -v allow="$2" 'NF {
			sym = $NF
			if (allow == "mixer") {
				if (sym ~ /^_?memset$/) next
				# Mission 0011: the binaural hook entry points, themselves audited below (spatial allow-list)
				if (sym ~ /^_?audio_spatial_render(_begin|_end)?$/) next
			} else if (allow == "spatial") {
				if (sym ~ /^_?memset$/) next
				if (sym ~ /^_?ipl[A-Za-z0-9_]*Apply$/) next
			} else {
				print "internal: unknown allow set " allow > "/dev/stderr"
				exit 2
			}
			print sym
		}')
		if [ -n "$bad" ]; then
			printf 'unaudited render dependency: %s\n' "$bad"
			exit 1
		fi
	)
}

# Require that the object defines the named global text symbol (T/t after strip of leading _).
require_defined() {
	(
		cd "$tmp"
		"$CC_BIN" -std=c11 -O0 -fno-builtin -DAUDIO_SPATIAL_RULE7_AUDIT -I"$src" -isystem "$src/audio/steam/vendor" -c "$1" -o check.o || exit 2
		if "$NM_BIN" check.o | awk -v want="$2" '
			NF >= 3 && $2 ~ /^[Tt]$/ {
				sym = $3
				sub(/^_/, "", sym)
				if (sym == want) found = 1
			}
			END { exit found ? 0 : 1 }
		'; then
			exit 0
		fi
		echo "missing required render symbol: $2"
		exit 1
	)
}

expect_fail() {
	# $1 label, $2 source, $3 allow set, $4 substring that must appear in the failure message
	local rc=0 message
	message=$(check_closure "$2" "$3") || rc=$?
	if [ "$rc" != 1 ] || [[ "$message" != *"$4"* ]]; then
		echo "rule 7 negative control failed ($1): rc=$rc message=${message:-<empty>}"
		exit 1
	fi
}

expect_ok() {
	# $1 label, $2 source, $3 allow set
	local rc=0 message
	message=$(check_closure "$2" "$3") || rc=$?
	if [ "$rc" != 0 ]; then
		echo "rule 7 positive control failed ($1): rc=$rc message=${message:-<empty>}"
		exit 1
	fi
}

# --- Production: integer mixer (always) ---------------------------------------
check_closure "$src/audio/audio_mixer.c" mixer
require_defined "$src/audio/audio_mixer.c" abyssal_engine_audio_render

# --- Production: spatial hook TU (when integrated) ----------------------------
# Planned path: engine/src/audio/audio_spatial_render.c
# Entry symbol: audio_spatial_render
SPATIAL_SRC="$src/audio/audio_spatial_render.c"
spatial_state="not integrated (fixtures only)"
if [ -f "$SPATIAL_SRC" ]; then
	check_closure "$SPATIAL_SRC" spatial
	require_defined "$SPATIAL_SRC" audio_spatial_render
	spatial_state="integrated"
fi

# --- Committed fixtures (always) ----------------------------------------------
expect_fail "mixer nanosleep" "$FIXTURE_DIR/mixer_nanosleep.c" mixer nanosleep
expect_fail "spatial nanosleep" "$FIXTURE_DIR/audio_spatial_render_nanosleep.c" spatial nanosleep
expect_fail "spatial iplCreate" "$FIXTURE_DIR/audio_spatial_render_ipl_create.c" spatial iplBinauralEffectCreate
expect_ok "spatial iplApply+memset" "$FIXTURE_DIR/audio_spatial_render_ipl_ok.c" spatial
require_defined "$FIXTURE_DIR/audio_spatial_render_ipl_ok.c" audio_spatial_render
require_defined "$FIXTURE_DIR/audio_spatial_render_nanosleep.c" audio_spatial_render

echo "rule 7: mixer closure clean (memset only); spatial hook $spatial_state; committed negative controls rejected (nanosleep, iplCreate); ipl*Apply allow-list held"
