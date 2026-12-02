#!/bin/bash
# check_validation_filter.sh - self-test of the gate's validation-message scanner
# (engine/tst/gate_validation_scan.awk, used by the CMake lanes of engine/tst/run_gate.sh).
#
# Builds small CTest/capture logs in a temporary directory, in the real layout and format of the GPU
# negative-control tests, and checks the scanner verdicts:
#   1. allow-listed messages with their pinned VUID and allowed details      -> 0 unexpected
#   2. same summary line as an allow-listed message but another VUID         -> 1 unexpected
#   3. same summary + pinned VUID but an unknown extra detail line           -> 1 unexpected
#   4. allow-listed summary in a capture that is not a negative control      -> 1 unexpected
#   5. CTest excerpt whose negative-control capture was not scanned          -> 1 unexpected
# Usage: check_validation_filter.sh       Exit: 0 all verdicts as expected, 1 otherwise.
# Plain bash + coreutils + awk.
here="$(cd "$(dirname "$0")" && pwd)"
scan="$here/gate_validation_scan.awk"
tmp="$(mktemp -d)" || exit 1
trap 'rm -rf "$tmp"' EXIT
status=0

pipe_summary='vkCreateGraphicsPipelines(): pCreateInfos[0].pStages[0] shader [VK_SHADER_STAGE_VERTEX_BIT] is using push constants, but no VkPushConstantRange was found in VkPipelineLayout 0x110000000011.'
pipe_spec='The Vulkan spec states: If a push constant block is declared in a shader and layout is not VK_NULL_HANDLE, a push constant range in layout must match the shader stage (https://docs.vulkan.org/spec/latest/chapters/pipelines.html#VUID-VkGraphicsPipelineCreateInfo-layout-07987)'
other_spec='The Vulkan spec states: pCreateInfos must be a valid pointer (https://docs.vulkan.org/spec/latest/chapters/pipelines.html#VUID-vkCreateGraphicsPipelines-pCreateInfos-parameter)'

ctest_log() {  # dir: CTest -V excerpt of the pipeline negative control (test id 46)
	printf '%s\n' \
		'46: Test command: abyssal_platform_glfw_gpu_pipeline_tests.exe --negative' \
		'    Start 46: abyssal_platform_glfw_gpu_pipeline_negative_control' \
		"46:     validation layer: $pipe_summary" \
		'46:   ok   negative control: the validation layer reports the missing push-constant range' \
		'46/61 Test #46: abyssal_platform_glfw_gpu_pipeline_negative_control ....   Passed    0.54 sec' >"$1/ctest.log"
}

capture() {  # dir file lines...: capture log under <dir>/platform/glfw/
	local dir=$1 file=$2; shift 2
	mkdir -p "$dir/platform/glfw"
	{ printf 'Initialize AbyssalGraphicEngine\r\n'; printf '%s\r\n' "$@"; printf 'Clean AbyssalGraphicEngine\r\n'; } \
		>"$dir/platform/glfw/$file"
}

verdict() {  # name expected_unexpected dir files...
	local name=$1 want=$2 dir=$3 out got; shift 3
	out=$(cd "$dir" && LC_ALL=C awk -v windows=1 -v win32_skip=x -f "$scan" "$@" 2>"$dir/stderr.txt") || {
		echo "check_validation_filter: FAIL $name: scanner error"; status=1; return; }
	got=${out%% *}
	if [ "$got" = "$want" ]; then
		echo "check_validation_filter: OK   $name (unexpected=$got, expected $want)"
	else
		echo "check_validation_filter: FAIL $name (unexpected=$got, expected $want)"; sed 's/^/    /' "$dir/stderr.txt"
		status=1
	fi
}

d="$tmp/1"; mkdir -p "$d"; ctest_log "$d"
capture "$d" 030_test_gpu_pipelines_negative.log "validation layer: $pipe_summary" "$pipe_spec"
verdict "allow-listed message, pinned VUID" 0 "$d" ctest.log platform/glfw/030_test_gpu_pipelines_negative.log

d="$tmp/2"; mkdir -p "$d"; ctest_log "$d"
capture "$d" 030_test_gpu_pipelines_negative.log "validation layer: $pipe_summary" "$other_spec"
verdict "same summary, different VUID" 1 "$d" ctest.log platform/glfw/030_test_gpu_pipelines_negative.log

d="$tmp/3"; mkdir -p "$d"; ctest_log "$d"
capture "$d" 030_test_gpu_pipelines_negative.log "validation layer: $pipe_summary" "Objects: 1" "$pipe_spec"
verdict "same summary and VUID, unknown detail line" 1 "$d" ctest.log platform/glfw/030_test_gpu_pipelines_negative.log

d="$tmp/4"; mkdir -p "$d"; : >"$d/ctest.log"
capture "$d" 030_test_gpu_pipelines_normal.log "validation layer: $pipe_summary" "$pipe_spec"
verdict "allow-listed message outside a negative control" 1 "$d" ctest.log platform/glfw/030_test_gpu_pipelines_normal.log

d="$tmp/5"; mkdir -p "$d"; ctest_log "$d"
verdict "CTest excerpt without its capture" 1 "$d" ctest.log

exit $status
