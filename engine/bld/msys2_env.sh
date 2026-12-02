# msys2_env.sh - enter a genuine MSYS2 environment on Windows (sourced, never executed).
# Canonical copy: abyssal-engine engine/bld/msys2_env.sh (launcher/bld/msys2_env.sh is a verbatim copy:
# the launcher is an independent repository). Sourced by engine/build_win.sh, engine/tst/run_gate.sh,
# platform/glfw/build_win.sh and launcher/build_win.sh.
#
# Usage, at the top of a bash script:   . "<dir>/msys2_env.sh" && msys2_enter "$0" "$@" || exit 2
#
# - Linux / macOS / anything that is not MSYS, MinGW or Cygwin: returns 0, nothing changed.
# - Windows, inside a genuine MSYS2 $ABYSSAL_MSYSTEM shell (default UCRT64): puts $MSYSTEM_PREFIX/bin
#   first in PATH and returns 0.
#   Genuine = MSYSTEM matches, MSYSTEM_PREFIX is set, /usr/bin/pacman exists (Git for Windows ships a
#   bash and a cygpath but no pacman and no UCRT64 toolchain: in its shell `command -v cygpath` succeeds
#   and the build silently misses the MSYS2 /usr/local headers such as vulkan_utils.h), and gcc and
#   pkg-config resolve from $MSYSTEM_PREFIX/bin.
# - Windows, any other shell (Git Bash, MSYS, MINGW64, cmd-launched bash...): re-executes the calling
#   script with its original arguments through <msys2 root>/usr/bin/bash.exe -lc, MSYSTEM set, cwd kept,
#   GATE_* / ABYSSAL_* / VK_* / VULKAN_* / MSYS2_ROOT variables forwarded (the only ones that cross over).
#   The MSYS2 root is never a literal path; first match wins:
#     1. env MSYS2_ROOT (native or POSIX path of the directory holding usr/bin/pacman.exe)
#     1b. the shell's own root when it is MSYS2 in another environment (MSYS, MINGW64, CLANG64...)
#     2. the parent chain of `command -v pacman / gcc`, then of `where.exe pacman.exe gcc.exe bash.exe`
#     3. the parent chain of the calling script and of the current directory (sources under <msys2>/home)
#   No root found: a clear message (open the MSYS2 UCRT64 shell or set MSYS2_ROOT) and return 1.

ABYSSAL_MSYSTEM="${ABYSSAL_MSYSTEM:-UCRT64}"

msys2__is_root() { [ -n "$1" ] && [ -x "$1/usr/bin/pacman.exe" ] && [ -x "$1/usr/bin/bash.exe" ]; }

msys2__posix() {  # native or POSIX path -> POSIX path of the current shell
	if command -v cygpath >/dev/null 2>&1; then cygpath -u "$1" 2>/dev/null || printf '%s\n' "$1"
	else printf '%s\n' "$1"; fi
}

msys2__walk_up() {  # print the first MSYS2 root in the parent chain of $1
	local d
	d=$(msys2__posix "$1")
	while [ -n "$d" ] && [ "$d" != "/" ] && [ "$d" != "." ]; do
		if msys2__is_root "$d"; then printf '%s\n' "$d"; return 0; fi
		d=$(dirname "$d")
	done
	return 1
}

msys2__find_root() {  # script
	local c
	if [ -n "${MSYS2_ROOT:-}" ]; then
		c=$(msys2__posix "$MSYS2_ROOT")
		if msys2__is_root "$c"; then printf '%s\n' "$c"; return 0; fi
		echo "msys2_env: MSYS2_ROOT=$MSYS2_ROOT is not an MSYS2 root (no usr/bin/pacman.exe + usr/bin/bash.exe)" >&2
		return 1
	fi
	# Already in MSYS2, wrong environment (MSYS, MINGW64...): its own root
	if [ -x /usr/bin/pacman.exe ] && command -v cygpath >/dev/null 2>&1; then
		c=$(cygpath -m /); printf '%s\n' "${c%/}"; return 0
	fi
	for c in "$(command -v pacman 2>/dev/null)" "$(command -v gcc 2>/dev/null)"; do
		[ -n "$c" ] && msys2__walk_up "$c" && return 0
	done
	if command -v where.exe >/dev/null 2>&1; then
		while IFS= read -r c; do
			c=${c%$'\r'}
			[ -n "$c" ] && msys2__walk_up "$c" && return 0
		done < <(where.exe pacman.exe gcc.exe bash.exe 2>/dev/null)
	fi
	msys2__walk_up "$(cd "$(dirname "$1")" 2>/dev/null && pwd)" && return 0
	msys2__walk_up "$PWD" && return 0
	return 1
}

msys2__genuine() {  # 0 when this shell is a usable MSYS2 $ABYSSAL_MSYSTEM shell; reason on stdout otherwise
	[ "${MSYSTEM:-}" = "$ABYSSAL_MSYSTEM" ] || { echo "MSYSTEM=${MSYSTEM:-unset}, not $ABYSSAL_MSYSTEM"; return 1; }
	[ -n "${MSYSTEM_PREFIX:-}" ] || { echo "MSYSTEM_PREFIX unset (not a login shell?)"; return 1; }
	[ -x /usr/bin/pacman ] || [ -x /usr/bin/pacman.exe ] \
		|| { echo "no /usr/bin/pacman: $(cygpath -w / 2>/dev/null) is not an MSYS2 root (Git for Windows bash?)"; return 1; }
	return 0
}

msys2_enter() {  # "$0" "$@" of the calling script
	local script=$1; shift
	case "$(uname -s 2>/dev/null)" in
		MINGW*|MSYS*|CYGWIN*) ;;
		*) return 0 ;;  # Linux and others: native tools, nothing to do
	esac
	local reason tool where root
	if reason=$(msys2__genuine); then
		export PATH="$MSYSTEM_PREFIX/bin:/usr/bin:$PATH"
		for tool in gcc pkg-config; do
			where=$(command -v "$tool" 2>/dev/null)
			if [ "$where" != "$MSYSTEM_PREFIX/bin/$tool" ]; then
				local pfx=${MINGW_PACKAGE_PREFIX:-mingw-w64-ucrt-x86_64}
				echo "msys2_env: $tool resolves to '${where:-nothing}', not $MSYSTEM_PREFIX/bin/$tool." >&2
				echo "  Install the toolchain: pacman -S --needed ${pfx}-toolchain ${pfx}-pkgconf ${pfx}-cmake ${pfx}-ninja make" >&2
				return 1
			fi
		done
		return 0
	fi
	if [ -n "${ABYSSAL_MSYS2_REEXEC:-}" ]; then
		echo "msys2_env: re-executed but still not in MSYS2 $ABYSSAL_MSYSTEM ($reason)" >&2
		return 1
	fi
	if ! root=$(msys2__find_root "$script"); then
		echo "msys2_env: not an MSYS2 $ABYSSAL_MSYSTEM shell ($reason) and no MSYS2 installation found." >&2
		echo "  Open the 'MSYS2 UCRT64' shell (Start menu, or <msys2 root>/ucrt64.exe) and rerun, or set" >&2
		echo "  MSYS2_ROOT to the MSYS2 directory (the one holding usr/bin/pacman.exe) to re-execute automatically." >&2
		return 1
	fi
	# Git for Windows and MSYS2 use two different msys-2.0.dll runtimes: a process of one started from
	# the other receives almost no environment (only PATH, HOME, MSYSTEM, TERM and the Windows system
	# variables) and not CHERE_INVOKING. So the working directory and the build/gate variables travel as
	# arguments: GATE_*, ABYSSAL_*, VK_*, VULKAN_*, MSYS2_ROOT. Not MSYS2_ARG_CONV_EXCL / MSYS_NO_PATHCONV:
	# a caller that disables its own path conversion must not disable it in the MSYS2 build.
	local native_script native_cwd name
	local -a vars=()
	native_script=$(cd "$(dirname "$script")" && pwd)/$(basename "$script")
	native_cwd=$PWD
	if command -v cygpath >/dev/null 2>&1; then
		native_script=$(cygpath -m "$native_script")
		native_cwd=$(cygpath -m "$native_cwd")
	fi
	while IFS= read -r name; do
		case "$name" in
			GATE_*|ABYSSAL_*|VK_*|VULKAN_*|MSYS2_ROOT) vars+=("$name=${!name}") ;;
		esac
	done < <(compgen -e)
	echo "msys2_env: $reason -> re-executing in MSYS2 $ABYSSAL_MSYSTEM ($root)" >&2
	exec env MSYSTEM="$ABYSSAL_MSYSTEM" CHERE_INVOKING=1 \
		"$root/usr/bin/bash.exe" -lc '
			n=$1; shift
			while [ "$n" -gt 0 ]; do export "$1"; shift; n=$((n - 1)); done
			export ABYSSAL_MSYS2_REEXEC=1
			cd "$(cygpath -u "$1")" || exit 2; shift
			s=$(cygpath -u "$1"); shift
			exec bash "$s" "$@"' \
		msys2_env "${#vars[@]}" "${vars[@]}" "$native_cwd" "$native_script" "$@"
}
