#!/bin/bash
# PC demo lives under platform/glfw (engine no longer builds bin/main).
ROOT="$(cd "$(dirname "$0")" && pwd)"
export PATH="${PATH}:${ROOT}/../platform/glfw/lib/dll:${ROOT}/lib/dll"
exec "${ROOT}/../platform/glfw/bin/main" "$@"
