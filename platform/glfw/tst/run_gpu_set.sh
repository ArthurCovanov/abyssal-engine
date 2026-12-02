#!/usr/bin/env bash
# run_gpu_set.sh: runs the platform GPU test set on a chosen GPU and prints a table.
#
# Usage (from platform/glfw, after './build_win.sh gpu_tests' built the exes):
#   bash tst/run_gpu_set.sh <label> [VVVV:DDDD]
#
#   <label>    name of the run; logs go to tst/out/gpuset_<label>/
#   VVVV:DDDD  optional PCI vendor:device id in hex (e.g. 8086:7d67 Intel,
#              10de:2db8 NVIDIA). It is exported as ABYSSAL_TEST_GPU_ID and
#              written to ./abyssal_test_gpu.txt (some launchers drop env vars);
#              that file is removed on exit. Without it, ./abyssal_test_gpu.txt
#              is made absent and the tests pick their default GPU.
#
# The script does NOT build. Each run has a 300 s timeout and writes
# <exe>_<mode>.log (--log), <exe>_<mode>.out (stdout), <exe>_<mode>.err (stderr).
# RESULT: rc 0 PASS, 77 SKIP, 124 TIMEOUT, other FAIL.
# Negative controls: VALMSG > 0 is expected there; the test decides PASS.
# Exit 1 if any FAIL or TIMEOUT, else 0.

set -u

# The exes load the MSYS2 UCRT64 DLLs (e.g. libvorbisfile-3.dll) from PATH, as build_win.sh sets it:
# engine/bld/msys2_env.sh puts $MSYSTEM_PREFIX/bin first, or re-executes this script in MSYS2 UCRT64
# from Git Bash (cwd and ABYSSAL_* kept). Linux: unchanged.
. "$(dirname "$0")/../../../engine/bld/msys2_env.sh" && msys2_enter "$0" "$@" || exit 2

TDIR=bin
TIMEOUT_S=300
SEL_FILE=abyssal_test_gpu.txt

if [ $# -lt 1 ] || [ $# -gt 2 ] || [ -z "$1" ]; then
	echo "usage: bash tst/run_gpu_set.sh <label> [VVVV:DDDD]" >&2
	exit 2
fi
LABEL=$1
GPU_ID=${2:-}
case "$LABEL" in
	*/*|*\\*|.*) echo "run_gpu_set.sh: invalid label '$LABEL'" >&2; exit 2 ;;
esac
if [ -n "$GPU_ID" ]; then
	case "$GPU_ID" in
		[0-9a-fA-F][0-9a-fA-F][0-9a-fA-F][0-9a-fA-F]:[0-9a-fA-F][0-9a-fA-F][0-9a-fA-F][0-9a-fA-F]) ;;
		*) echo "run_gpu_set.sh: GPU id must be VVVV:DDDD (hex), got '$GPU_ID'" >&2; exit 2 ;;
	esac
	export ABYSSAL_TEST_GPU_ID=$GPU_ID
	printf '%s\n' "$GPU_ID" > "$SEL_FILE"
	trap 'rm -f "$SEL_FILE"' EXIT
else
	rm -f "$SEL_FILE"
fi

OUT=tst/out/gpuset_$LABEL
mkdir -p "$OUT"

# Expected vendor word for the device check, from the vendor id.
vendor_word=
case "${GPU_ID%%:*}" in
	10de) vendor_word=NVIDIA ;;
	8086) vendor_word=Intel ;;
esac

N_PASS=0
N_FAIL=0
N_SKIP=0

# run_one <exe> <mode> [options...]
run_one() {
	local exe=$1 mode=$2
	shift 2
	local base log out err start end rc result device valmsg
	base=$(basename "$exe" .exe)
	log="$OUT/${base}_${mode}.log"
	out="$OUT/${base}_${mode}.out"
	err="$OUT/${base}_${mode}.err"

	if [ ! -f "$exe" ]; then
		rc=127
		printf 'missing executable: %s\n' "$exe" > "$err"
		: > "$out"
		end=0
		start=0
	else
		start=$(date +%s)
		timeout "$TIMEOUT_S" "$exe" "$@" --log "$log" > "$out" 2> "$err"
		rc=$?
		end=$(date +%s)
	fi
	case "$rc" in
		0) result=PASS; N_PASS=$((N_PASS + 1)) ;;
		77) result=SKIP; N_SKIP=$((N_SKIP + 1)) ;;
		124) result=TIMEOUT; N_FAIL=$((N_FAIL + 1)) ;;
		*) result=FAIL; N_FAIL=$((N_FAIL + 1)) ;;
	esac

	device=$(grep -m1 "Using GPU:" "$log" 2> /dev/null | tr -d '\r' | sed 's/^.*Using GPU: *//')
	[ -n "$device" ] || device="?"
	valmsg=$(grep -c "validation layer:" "$log" 2> /dev/null)
	[ -n "$valmsg" ] || valmsg=0

	printf '%-28s %-9s %-7s %4s %8s %7s %s\n' "$base" "$mode" "$result" "$rc" \
		"$((end - start))" "$valmsg" "$device"
	if [ -n "$vendor_word" ] && ! printf '%s' "$device" | grep -qi -- "$vendor_word"; then
		echo "WARNING: device mismatch $base $mode: $device"
	fi
}

TABLE_HEAD=$(printf '%-28s %-9s %-7s %4s %8s %7s %s' TEST MODE RESULT RC SECONDS VALMSG DEVICE)

echo "gpuset $LABEL: GPU id '${GPU_ID:-default}', logs in $OUT"
echo "$TABLE_HEAD"

# Test set, same modes as the gpu_tests recipe in bld/Makefile_tests.
run_one "$TDIR/030_test_gpu_pipelines.exe" normal
run_one "$TDIR/030_test_gpu_pipelines.exe" negative --negative-control
run_one "$TDIR/040_test_gpu_lifecycle.exe" normal
run_one "$TDIR/040_test_gpu_lifecycle.exe" negative --negative-control
run_one "$TDIR/041_test_gpu_buffers.exe" normal
run_one "$TDIR/041_test_gpu_buffers.exe" negative --negative-control
run_one "$TDIR/042_test_gpu_memory_budget.exe" normal
run_one "$TDIR/050_test_gpu_textures.exe" normal
run_one "$TDIR/050_test_gpu_textures.exe" negative --negative-control
run_one "$TDIR/052_test_gpu_passes.exe" normal
run_one "$TDIR/052_test_gpu_passes.exe" negative --negative-control
run_one "$TDIR/055_test_gpu_assets.exe" normal
run_one "$TDIR/055_test_gpu_assets.exe" negative --negative-control
run_one "$TDIR/056_test_gpu_sync.exe" normal
run_one "$TDIR/056_test_gpu_sync.exe" negative --negative-control
run_one "$TDIR/056_test_gpu_sync.exe" nosync --negative-control --no-sync

# Optional test 058 (normal mode only), wherever it was built.
for exe in "$TDIR"/*058*.exe "$TDIR"/tst/*058*.exe; do
	[ -f "$exe" ] || continue
	run_one "$exe" normal
done

echo "gpuset $LABEL: $N_PASS passed, $N_FAIL failed, $N_SKIP skipped"
[ "$N_FAIL" -eq 0 ]
