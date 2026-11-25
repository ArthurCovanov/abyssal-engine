#!/usr/bin/env bash
set -u

# PC smoke / validation runner for the GLFW demo (bin/main.exe)
# Wired as: make smoke (platform/glfw/Makefile) and opt-in ctest (ABYSSAL_PLATFORM_GLFW_SMOKE)

DEMO_EXE="${1:-bin/main.exe}"
SMOKE_LOG_DIR="${SMOKE_LOG_DIR:-tst/out/smoke}"
DEMO_DIR="$(cd "$(dirname "$0")/.." && pwd)"  # platform/glfw directory
case "$DEMO_EXE" in
    /*|[A-Za-z]:*) DEMO_PATH="$DEMO_EXE" ;;
    *) DEMO_PATH="${DEMO_DIR}/${DEMO_EXE}" ;;
esac

# Ensure log directory exists
mkdir -p "$SMOKE_LOG_DIR"

# Helper: run demo with timeout and capture output
# Sets: actual_exit
run_demo() {
    local options="$1"
    local timeout_s="$2"
    local logfile="$3"

    timeout "$timeout_s" "$DEMO_PATH" $options > "$logfile" 2>&1
    actual_exit=$?
}

# Helper: get value from Run summary line by pattern
# Args: $1 = log file, $2 = grep pattern
get_summary_value() {
    local pattern="$2"
    local summary_line
    summary_line=$(grep "Run summary:" "$1" 2>/dev/null || true)
    if [ -z "$summary_line" ]; then
        echo ""
    else
        echo "$summary_line" | grep -oP "$pattern" 2>/dev/null || echo ""
    fi
}

# --- Scenario S1: --windowed --max-frames 120 --stats ---
# Expected: exit 0, rendered>0, status=0
run_s1() {
    local logfile="${SMOKE_LOG_DIR}/S1.log"
    local timeout_s=120

    run_demo "--windowed --max-frames 120 --stats" "$timeout_s" "$logfile"

    # Exit code must be 0
    if [ "$actual_exit" -ne 0 ]; then
        echo "S1: FAIL (exit code $actual_exit, expected 0)"
        return 1
    fi

    local summary_line
    summary_line=$(grep "Run summary:" "$logfile" 2>/dev/null || true)
    if [ -z "$summary_line" ]; then
        echo "S1: FAIL (no Run summary line)"
        return 1
    fi

    local rendered status
    rendered=$(echo "$summary_line" | grep -oP 'rendered=\K[0-9]+' 2>/dev/null || echo "0")
    status=$(echo "$summary_line" | grep -oP 'status=\K[0-9]+' 2>/dev/null || echo "-1")

    if [ "$rendered" -le 0 ] || [ "$status" -ne 0 ]; then
        echo "S1: FAIL (rendered=$rendered, status=$status)"
        return 1
    fi

    echo "S1: PASS (rendered=$rendered, status=$status)"
    return 0
}

# --- Scenario S2: --windowed --resize-test --max-frames 200 --stats ---
# Expected: exit 0, status=0, surface_frames>=4
# Note: may fail on current branch (stub); script reports honestly
run_s2() {
    local logfile="${SMOKE_LOG_DIR}/S2.log"
    local timeout_s=300

    run_demo "--windowed --resize-test --max-frames 200 --stats" "$timeout_s" "$logfile"

    # Exit code must be 0
    if [ "$actual_exit" -ne 0 ]; then
        echo "S2: FAIL (exit code $actual_exit, expected 0)"
        return 1
    fi

    local summary_line
    summary_line=$(grep "Run summary:" "$logfile" 2>/dev/null || true)
    if [ -z "$summary_line" ]; then
        echo "S2: FAIL (no Run summary line)"
        return 1
    fi

    local status surface_frames
    status=$(echo "$summary_line" | grep -oP 'status=\K[0-9]+' 2>/dev/null || echo "-1")
    surface_frames=$(echo "$summary_line" | grep -oP 'surface_frames=\K[0-9]+' 2>/dev/null || echo "0")

    if [ "$status" -ne 0 ]; then
        echo "S2: FAIL (status=$status, expected 0)"
        return 1
    fi

    if [ "$surface_frames" -lt 4 ]; then
        echo "S2: FAIL (surface_frames=$surface_frames, expected >=4)"
        return 1
    fi

    echo "S2: PASS (status=$status, surface_frames=$surface_frames)"
    return 0
}

# --- Scenario S3: --windowed --surface-cycle 30 --max-frames 200 --stats ---
# Expected: exit 0, status=0, surface_frames>=6, rendered>0
run_s3() {
    local logfile="${SMOKE_LOG_DIR}/S3.log"
    local timeout_s=300

    run_demo "--windowed --surface-cycle 30 --max-frames 200 --stats" "$timeout_s" "$logfile"

    # Exit code must be 0
    if [ "$actual_exit" -ne 0 ]; then
        echo "S3: FAIL (exit code $actual_exit, expected 0)"
        return 1
    fi

    local summary_line
    summary_line=$(grep "Run summary:" "$logfile" 2>/dev/null || true)
    if [ -z "$summary_line" ]; then
        echo "S3: FAIL (no Run summary line)"
        return 1
    fi

    local status surface_frames rendered
    status=$(echo "$summary_line" | grep -oP 'status=\K[0-9]+' 2>/dev/null || echo "-1")
    surface_frames=$(echo "$summary_line" | grep -oP 'surface_frames=\K[0-9]+' 2>/dev/null || echo "0")
    rendered=$(echo "$summary_line" | grep -oP 'rendered=\K[0-9]+' 2>/dev/null || echo "0")

    if [ "$status" -ne 0 ]; then
        echo "S3: FAIL (status=$status, expected 0)"
        return 1
    fi

    if [ "$surface_frames" -lt 6 ]; then
        echo "S3: FAIL (surface_frames=$surface_frames, expected >=6)"
        return 1
    fi

    if [ "$rendered" -le 0 ]; then
        echo "S3: FAIL (rendered=$rendered, expected >0)"
        return 1
    fi

    echo "S3: PASS (status=$status, surface_frames=$surface_frames, rendered=$rendered)"
    return 0
}

# --- Scenario S4: --debug --windowed --surface-cycle 30 --resize-test --max-frames 200 --stats ---
# Expected: exit 0 and NO validation error line (VUID- / Validation Error / ERROR from debug callback)
# If Khronos validation layer not installed -> SKIP, not PASS
run_s4() {
    local logfile="${SMOKE_LOG_DIR}/S4.log"
    local timeout_s=300

    run_demo "--debug --windowed --surface-cycle 30 --resize-test --max-frames 200 --stats" "$timeout_s" "$logfile"

    # Exit code must be 0
    if [ "$actual_exit" -ne 0 ]; then
        echo "S4: FAIL (exit code $actual_exit, expected 0)"
        return 1
    fi

    # Check for validation error markers in the full log
    local has_validation_error=0
    local has_missing_layer_msg=0

    if grep -qi "VUID-" "$logfile" 2>/dev/null; then
        has_validation_error=1
    fi
    if grep -qi "Validation Error" "$logfile" 2>/dev/null; then
        has_validation_error=1
    fi
    if grep -qi "^ERROR:" "$logfile" 2>/dev/null; then
        has_validation_error=1
    fi

    # Check if Khronos validation layer is not installed
    if grep -qi "VK_LAYER_KHRONOS_validation is not installed" "$logfile" 2>/dev/null; then
        has_missing_layer_msg=1
    fi

    if [ "$has_missing_layer_msg" -eq 1 ]; then
        # Validation layer not installed -> SKIP
        echo "S4: SKIP (VK_LAYER_KHRONOS_validation not installed)"
        return 0
    fi

    if [ "$has_validation_error" -eq 1 ]; then
        echo "S4: FAIL (validation errors found in log)"
        return 1
    fi

    echo "S4: PASS (no validation errors found)"
    return 0
}

# --- Scenario S5: --list-gpus ---
# Expected: exit 0 and every line matches ^[0-9]+\t[0-9a-f]{4}\t[0-9a-f]{4}\t.+$
run_s5() {
    local logfile="${SMOKE_LOG_DIR}/S5.log"
    local timeout_s=120

    run_demo "--list-gpus" "$timeout_s" "$logfile"

    # Exit code must be 0
    if [ "$actual_exit" -ne 0 ]; then
        echo "S5: FAIL (exit code $actual_exit, expected 0)"
        return 1
    fi

    # Check that GPU lines match the expected pattern
    local gpu_count=0
    local fail_count=0

    while IFS= read -r line; do
        # Skip empty lines and known non-GPU prefixes
        [ -z "$line" ] && continue
        case "$line" in
            "Using GPU"*) continue ;;
            "Warning"*) continue ;;
            "EXEC PATH"*) continue ;;
            "Current directory"*) continue ;;
            "Initialize"*) continue ;;
            "Run summary"*) continue ;;
            "Clean"*) continue ;;
            "glfw-window"*) continue ;;
        esac

        gpu_count=$((gpu_count + 1))
        if ! echo "$line" | grep -qP '^[0-9]+\t[0-9a-f]{4}\t[0-9a-f]{4}\t.+$'; then
            fail_count=$((fail_count + 1))
        fi
    done < "$logfile"

    if [ "$gpu_count" -eq 0 ]; then
        echo "S5: FAIL (no GPU lines found in log)"
        return 1
    fi

    if [ "$fail_count" -gt 0 ]; then
        echo "S5: FAIL ($fail_count of $gpu_count GPU lines don't match pattern)"
        return 1
    fi

    echo "S5: PASS ($gpu_count GPU lines matching pattern)"
    return 0
}

# --- Scenario S6: --help ---
# Expected: exit 0
run_s6() {
    local logfile="${SMOKE_LOG_DIR}/S6.log"
    local timeout_s=120

    run_demo "--help" "$timeout_s" "$logfile"

    # Exit code must be 0
    if [ "$actual_exit" -ne 0 ]; then
        echo "S6: FAIL (exit code $actual_exit, expected 0)"
        return 1
    fi

    echo "S6: PASS (exit code 0)"
    return 0
}

# --- Scenario S7: --bogus ---
# Expected: exit 2 (usage error)
run_s7() {
    local logfile="${SMOKE_LOG_DIR}/S7.log"
    local timeout_s=120

    run_demo "--bogus" "$timeout_s" "$logfile"

    # Exit code must be 2 (usage error)
    if [ "$actual_exit" -ne 2 ]; then
        echo "S7: FAIL (exit code $actual_exit, expected 2)"
        return 1
    fi

    echo "S7: PASS (exit code 2)"
    return 0
}

# --- Run all scenarios ---
failed=0

run_s1 || failed=1
run_s2 || failed=1
run_s3 || failed=1
run_s4 || failed=1
run_s5 || failed=1
run_s6 || failed=1
run_s7 || failed=1

# Summary
echo ""
echo "Smoke test summary:"
if [ "$failed" -gt 0 ]; then
    echo "at least one scenario FAILED"
    exit 1
else
    echo "All scenarios passed (or were skipped as expected)"
    exit 0
fi