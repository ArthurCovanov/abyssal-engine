#!/bin/bash
# check_helper_copy.sh - the launcher and the apps keep a verbatim copy of engine/bld/msys2_env.sh (they are
# independent repositories and must build alone). This check fails when a copy drifts from the canonical file.
#
# Usage: check_helper_copy.sh [launcher_dir]
#   launcher_dir defaults to $ABYSSAL_LAUNCHER_DIR, then <engine repo>/launcher (the usual nested checkout).
#   apps directory: $ABYSSAL_APPS_DIR, then <engine repo>/../apps (workspace layout), holding
#   00_Abyssal_Engine_Demo and 01_Abysm_Labyrinth_of_Despair.
# Output (stdout): one line per copy, "check_helper_copy: OK|SKIP|FAIL <copy> ..."; difference details on stderr.
# Exit: 0 every present copy is byte-identical (a missing checkout is a SKIP), 1 a copy differs.
# Byte-exact: line endings and the final newline count (the repositories store the file with LF).
# Plain bash + coreutils + awk: MSYS2 does not ship diff/cmp by default (diffutils).
engine_dir="$(cd "$(dirname "$0")/.." && pwd)"
launcher_dir="${1:-${ABYSSAL_LAUNCHER_DIR:-$engine_dir/../launcher}}"
apps_dir="${ABYSSAL_APPS_DIR:-$engine_dir/../../apps}"
canonical="$engine_dir/bld/msys2_env.sh"

# One hex byte per line. Compares bytes, not command-substitution strings (they drop trailing newlines).
bytes() { od -An -v -tx1 "$1" | tr -s ' ' '\n' | sed '/^$/d'; }

status=0
canonical_bytes="$(bytes "$canonical")"
check_copy() {  # name dir
	local name=$1 copy="$2/bld/msys2_env.sh"
	if [ ! -f "$copy" ]; then
		echo "check_helper_copy: SKIP $name (no checkout at $2)"
		return
	fi
	if [ "$(bytes "$copy")" = "$canonical_bytes" ]; then
		echo "check_helper_copy: OK $name/bld/msys2_env.sh is byte-identical to engine/bld/msys2_env.sh"
		return
	fi
	status=1
	echo "check_helper_copy: FAIL $name/bld/msys2_env.sh differs from engine/bld/msys2_env.sh"
	{
		echo "  $copy differs from $canonical (copy the canonical engine file):"
		# First differing byte (0-based offset), or the size difference (e.g. a missing final newline)
		bytes "$copy" | awk -v canon="$canonical" '
			BEGIN { while (("od -An -v -tx1 \"" canon "\"" | getline l) > 0) { k = split(l, f, " "); for (i = 1; i <= k; i++) a[++n] = f[i] } }
			{ m = NR; if (!d && (NR > n || a[NR] != $1)) { printf "  first differing byte at offset %d: engine %s, copy %s\n", NR - 1, (NR > n ? "<end>" : "0x" a[NR]), "0x" $1; d = 1 } }
			END { if (!d && n != m) printf "  first differing byte at offset %d: engine 0x%s, copy <end> (copy is %d bytes, engine %d)\n", m, a[m + 1], m, n }'
		# And the text line it belongs to
		awk 'FNR == NR { a[FNR] = $0; n = FNR; next }
			{ m = FNR; if (!(FNR in a) || a[FNR] != $0) { printf "  first differing line %d:\n  engine: %s\n  copy:   %s\n", FNR, a[FNR], $0; d = 1; exit } }
			END { if (!d && n != m) printf "  lengths differ: engine %d lines, copy %d lines\n", n, m }' "$canonical" "$copy"
	} >&2
}

check_copy launcher "$launcher_dir"
check_copy apps/00_Abyssal_Engine_Demo "$apps_dir/00_Abyssal_Engine_Demo"
check_copy apps/01_Abysm_Labyrinth_of_Despair "$apps_dir/01_Abysm_Labyrinth_of_Despair"
exit $status
