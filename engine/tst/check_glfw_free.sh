#!/usr/bin/env bash
# check_glfw_free.sh — assert libabyssal_engine has no GLFW dependency.
# Usage: check_glfw_free.sh <engine_dir> [lib.a]
# Exit 1 and print offenders on failure; print "GLFW-free check: OK" and exit 0 on success.
set -euo pipefail

if [ "${1:-}" = "" ]; then
	echo "usage: $0 <engine_dir> [lib.a]" >&2
	exit 2
fi

ENGINE_DIR=$1
LIB_A=${2:-}

fail=0
offenders=

note_fail() {
	fail=1
	offenders="${offenders}$1
"
}

# 1) No "glfw" anywhere under engine/src (comments included).
if [ -d "${ENGINE_DIR}/src" ]; then
	src_hits=$(grep -rniE 'glfw' "${ENGINE_DIR}/src" 2>/dev/null || true)
	if [ -n "${src_hits}" ]; then
		note_fail "engine/src contains 'glfw':
${src_hits}"
	fi
fi

# 2) Build files must not pull GLFW (path mentions of platform/glfw in comments are OK).
#    Forbidden tokens: glfw3, GLFW_, -lglfw, ABYSSAL_GLFW
build_files=
for f in \
	"${ENGINE_DIR}/CMakeLists.txt" \
	"${ENGINE_DIR}/Makefile"
do
	[ -f "$f" ] && build_files="${build_files}${f}
"
done
if [ -d "${ENGINE_DIR}/bld" ]; then
	for f in "${ENGINE_DIR}/bld"/*; do
		[ -f "$f" ] && build_files="${build_files}${f}
"
	done
fi

while IFS= read -r f; do
	[ -z "$f" ] && continue
	hits=$(grep -nE 'glfw3|GLFW_|-lglfw|ABYSSAL_GLFW' "$f" 2>/dev/null || true)
	if [ -n "${hits}" ]; then
		note_fail "${f} contains forbidden GLFW build token:
${hits}"
	fi
done <<EOF
${build_files}
EOF

# 3) Optional: archive must not define or reference glfw symbols.
if [ -n "${LIB_A}" ]; then
	if [ ! -f "${LIB_A}" ]; then
		note_fail "library not found: ${LIB_A}"
	else
		NM_BIN=${NM:-}
		if [ -z "${NM_BIN}" ] && [ -n "${MSYSTEM_PREFIX}" ] && [ -x "${MSYSTEM_PREFIX}/bin/nm" ]; then
			NM_BIN="${MSYSTEM_PREFIX}/bin/nm"
		fi
		if [ -z "${NM_BIN}" ] && command -v nm >/dev/null 2>&1; then
			NM_BIN=$(command -v nm)
		fi
		if [ -z "${NM_BIN}" ] && [ -x /c/msys64/ucrt64/bin/nm ]; then
			NM_BIN=/c/msys64/ucrt64/bin/nm
		elif [ -z "${NM_BIN}" ] && [ -x /ucrt64/bin/nm ]; then
			NM_BIN=/ucrt64/bin/nm
		fi
		NM_BIN=${NM_BIN:-nm}
		lib_path=${LIB_A}
		if command -v cygpath >/dev/null 2>&1; then
			lib_path=$(cygpath -m "${LIB_A}")
		fi
		nm_hits=$("${NM_BIN}" -A "${lib_path}" 2>/dev/null | grep -i glfw || true)
		if [ -n "${nm_hits}" ]; then
			note_fail "nm lists glfw symbol(s) in ${LIB_A}:
${nm_hits}"
		fi
	fi
fi

if [ "${fail}" -ne 0 ]; then
	printf '%s' "${offenders}" >&2
	echo "GLFW-free check: FAIL" >&2
	exit 1
fi

echo "GLFW-free check: OK"
exit 0
