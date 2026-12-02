#!/bin/bash
# check_helper_copy.sh - the launcher keeps a verbatim copy of engine/bld/msys2_env.sh (it is an
# independent repository and must build alone). This check fails when the two copies drift apart.
#
# Usage: check_helper_copy.sh [launcher_dir]
#   launcher_dir defaults to $ABYSSAL_LAUNCHER_DIR, then <engine repo>/launcher (the usual nested checkout).
# Exit: 0 identical (line endings ignored), 1 different, 0 with a SKIP line when no launcher checkout exists.
engine_dir="$(cd "$(dirname "$0")/.." && pwd)"
launcher_dir="${1:-${ABYSSAL_LAUNCHER_DIR:-$engine_dir/../launcher}}"
canonical="$engine_dir/bld/msys2_env.sh"
copy="$launcher_dir/bld/msys2_env.sh"

if [ ! -f "$copy" ]; then
	echo "check_helper_copy: SKIP no launcher checkout at $launcher_dir (set ABYSSAL_LAUNCHER_DIR)"
	exit 0
fi
if diff -u <(tr -d '\r' <"$canonical") <(tr -d '\r' <"$copy") >/dev/null; then
	echo "check_helper_copy: OK launcher/bld/msys2_env.sh is identical to engine/bld/msys2_env.sh"
	exit 0
fi
echo "check_helper_copy: FAIL $copy differs from $canonical (copy the canonical engine file):" >&2
diff -u <(tr -d '\r' <"$canonical") <(tr -d '\r' <"$copy") | head -n 40 >&2
exit 1
