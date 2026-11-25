#!/usr/bin/env bash
# check_frame_alloc.sh — static grep gate for "zero allocation in the frame path" rule.
# Usage: check_frame_alloc.sh <engine_dir>
# Exit 1 and print offenders on failure; print "Frame-path allocation check: OK" and exit 0 on success.
set -euo pipefail

if [ "${1:-}" = "" ]; then
    echo "usage: $0 <engine_dir>" >&2
    exit 2
fi

ENGINE_DIR=$1
FAIL=0
OFFENDERS=""

note_fail() {
    FAIL=1
    OFFENDERS="${OFFENDERS}$1"$'\n'
}

# Strip comment lines from grep output.
# Reads lines from stdin, skips lines whose first non-blank char is //, *, or /*.
strip_comments() {
    awk '
    {
        s = $0
        gsub(/^[[:space:]]*/, "", s)
        if (s == "") next
        # Skip lines starting with // (after leading whitespace)
        if (substr(s,1,2) == "//") next
        # Skip lines starting with * (after leading whitespace) — covers /* and * comments
        if (substr(s,1,1) == "*") next
        print
    }'
}

# Resolve the src base directory: if ENGINE_DIR ends with /src, use it directly,
# otherwise assume src/ is under ENGINE_DIR.
SRC_BASE="${ENGINE_DIR}/src"
if [ ! -d "$SRC_BASE" ]; then
    # Try without leading ./ or /
    SRC_BASE="$(cd "${ENGINE_DIR}" 2>/dev/null && pwd)/src"
fi

# ── 1) Check core/events/simulation/memory/api for allocation calls ────────
for DIR in "core" "events" "simulation" "memory" "api"; do
    DIR_PATH="${SRC_BASE}/${DIR}"
    echo "DEBUG: checking dir $DIR_PATH" >&2
    if [ -d "$DIR_PATH" ]; then
        echo "DEBUG: dir $DIR_PATH exists" >&2
        for F in "${DIR_PATH}"/*.c; do
            echo "DEBUG: checking file $F" >&2
            [ -f "$F" ] || { echo "DEBUG: not a file, skip" >&2; continue; }
            # Get lines with allocation calls, then strip comment-only lines
            HITS=$(grep -nE '\b(malloc|calloc|realloc|strdup|strndup|free)[[:space:]]*\(' "$F" 2>/dev/null | strip_comments || true)
            echo "DEBUG: hits=|$HITS|" >&2
            if [ -n "$HITS" ]; then
                while IFS= read -r LINE; do
                    NOTE_FAIL="${F}:${LINE}"
                    OFFENDERS="${OFFENDERS}${NOTE_FAIL}"$'\n'
                    FAIL=1
                done <<< "$HITS"
            else
                echo "DEBUG: no hits in $F" >&2
            fi
        done
    else
        echo "DEBUG: dir $DIR_PATH does not exist" >&2
    fi
done

# ── 2) Check renderer_render in vulkan_renderer.c ─────────────────────────
RENDERER="${ENGINE_DIR}/src/rendering/vulkan/vulkan_renderer.c"

if [ -f "$RENDERER" ]; then
    echo "DEBUG: renderer file exists" >&2
    # Find the line number of renderer_render start
    RENDER_START=$(grep -n 'AbyssalReturnInfo renderer_render(' "$RENDERER" | head -1 | cut -d: -f1)
    echo "DEBUG: render start=$RENDER_START" >&2
    if [ -n "$RENDER_START" ]; then
        # Extract function body: from RENDER_START to the first line that is exactly "}"
        FUNCTION_BODY=$(awk "NR>=${RENDER_START}" "$RENDERER" | \
            awk 'BEGIN{found=0} /^[[:space:]]*}$/{found=1; exit} {print}' || true)

        echo "DEBUG: func_body lines=$(echo "$FUNCTION_BODY" | wc -l)" >&2

        # Now check FUNCTION_BODY for direct malloc/calloc/realloc/strdup/strndup/free calls
        # But allow createSwapchainLevelObjects

        # Get all allocation calls in the function body
        ALLOC_HITS=$(echo "$FUNCTION_BODY" | grep -nE '\b(malloc|calloc|realloc|strdup|strndup|free)['"'"'(' || true)
        echo "DEBUG: alloc_hits=|$ALLOC_HITS|" >&2

        if [ -n "$ALLOC_HITS" ]; then
            # Filter out createSwapchainLevelObjects (allowed - swapchain recreation path)
            FILTERED=$(echo "$ALLOC_HITS" | grep -v 'createSwapchainLevelObjects' || true)
            echo "DEBUG: filtered=|$FILTERED|" >&2
            if [ -n "$FILTERED" ]; then
                while IFS= read -r LINE; do
                    NOTE_FAIL="${RENDERER}:${LINE}"
                    OFFENDERS="${OFFENDERS}${NOTE_FAIL}"$'\n'
                    FAIL=1
                done <<< "$FILTERED"
            fi
        fi

        # List functions called by renderer_render that are defined in the same file
        # Extract function names called (function_name() pattern) from the function body
        CALLED_FUNCS=$(echo "$FUNCTION_BODY" | grep -oE '\b[a-zA-Z_][a-zA-Z0-9_]*\(' | sort -u || true)

        echo "Functions called by renderer_render (informational):"
        if [ -n "$CALLED_FUNCS" ]; then
            echo "$CALLED_FUNCS" | while IFS= read -r FUNC; do
                # Remove trailing paren
                FUNC_NAME="${FUNC%?}"
                # Check if defined in this file
                DEF_COUNT=$(grep -c "^[^:]*[a-zA-Z_][a-zA-Z0-9_]*(${FUNC_NAME}" "$RENDERER" 2>/dev/null || echo 0)
                if [ "$DEF_COUNT" -gt 0 ]; then
                    echo "  - ${FUNC_NAME}"
                fi
            done
        else
            echo "  (none detected)"
        fi

        # Specifically check recordCommandBuffer's body the same way (should find issues)
        RECORD_START=$(grep -n 'static int recordCommandBuffer' "$RENDERER" | head -1 | cut -d: -f1)
        if [ -n "$RECORD_START" ]; then
            # Extract recordCommandBuffer body similarly
            REC_BODY=$(awk "NR>=${RECORD_START}" "$RENDERER" | \
                awk 'BEGIN{found=0} /^[[:space:]]*}$/{found=1; exit} {print}' || true)

            # Check recordCommandBuffer for allocation calls
            REC_ALLOC=$(echo "$REC_BODY" | grep -nE '\b(malloc|calloc|realloc|strdup|strndup|free)['"'"'(' || true)
            if [ -n "$REC_ALLOC" ]; then
                NOTE_FAIL="${RENDERER}:recordCommandBuffer body contains allocation calls (failing as expected)"
                OFFENDERS="${OFFENDERS}${NOTE_FAIL}"$'\n'
                FAIL=1
            fi
        fi

        # Check for createSwapchainLevelObjects and print as allowed
        if echo "$FUNCTION_BODY" | grep -q 'createSwapchainLevelObjects'; then
            echo "allowed (swapchain reproduction)"
        fi
    fi
fi

# ── Report results ─────────────────────────────────────────────────────────
if [ "$FAIL" -ne 0 ]; then
    printf '%s' "$OFFENDERS" >&2
    echo "Frame-path allocation check: FAIL" >&2
    exit 1
fi

echo "Frame-path allocation check: OK"
exit 0