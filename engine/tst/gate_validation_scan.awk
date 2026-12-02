# gate_validation_scan.awk - Vulkan validation-layer message scanner of the Quality Gate
# (engine/tst/run_gate.sh, CMake lanes; self-test: engine/tst/check_validation_filter.sh).
#
# Usage: awk -v windows=0|1 -v win32_skip='<skip line>' -f gate_validation_scan.awk \
#            <ctest -V log> [<test capture log>...]
# Output (stdout): "<unexpected> <all> <platform_skips>"; the first unexpected messages go to stderr.
#
# Message model. The engine debug callback (libs/vulkan_utils) prints "validation layer: <msg>" and the
# layer message itself spans several lines: a summary line, then detail lines ("Hint: ...", the
# "The Vulkan spec states: ... (...#VUID-...)" citation, object lists, synchronization details). A message
# is therefore the "validation layer:" line plus every following line up to the next message or the next
# engine/test output line ("engine log N:", "Initialize ...", "Clean ...", "Using GPU ...").
#
# - Test captures ([<build>/]platform/glfw/*.log, the GPU tests' own stdout): the COMPLETE message is
#   matched. A message is expected only when (1) the capture belongs to a negative-control test,
#   (2) its summary is allow-listed for that test, (3) every detail line is an allowed detail and
#   (4) the set of VUIDs cited in the message is exactly the VUID pinned for that summary (no VUID at
#   all for synchronization hazards). Same summary + other VUID = unexpected.
# - CTest output (first file): tests only echo the summary line, so an excerpt is accepted on its
#   summary alone, and only when the capture of the same negative control was scanned too (the full
#   message is then checked there). Otherwise the excerpt counts as unexpected.
# Handles (0x...) are normalized to HANDLE before matching.

BEGIN {
	capture["030_test_gpu_pipelines_negative.log"] = "pipeline"
	capture["040_test_gpu_lifecycle_negative.log"] = "lifecycle"
	capture["041_test_gpu_buffers_negative.log"] = "buffer"
	capture["050_test_gpu_textures_negative.log"] = "texture"
	capture["052_test_gpu_passes_negative.log"] = "pass"
	capture["055_test_gpu_assets_negative.log"] = "asset"
	capture["056_test_gpu_sync_negative.log"] = "sync"
}

# VUID pinned for an allow-listed summary of a negative-control test: "VUID-..." or "NONE" (message
# without VUID); "" = summary not expected for this test.
function pinned(test, s) {
	if (test == "pipeline") {
		if (s ~ /^vkCreateGraphicsPipelines\(\): pCreateInfos\[0\]\.pStages\[0\] shader \[VK_SHADER_STAGE_VERTEX_BIT\] is using push constants, but no VkPushConstantRange was found in VkPipelineLayout HANDLE\.$/)
			return "VUID-VkGraphicsPipelineCreateInfo-layout-07987"
		if (s ~ /^vkCmdDraw\(\): shader \[VK_SHADER_STAGE_VERTEX_BIT\] uses push-constant statically but vkCmdPushConstants was not called yet for VkPipelineLayout HANDLE bound by vkCmdBindPipeline\.$/)
			return "VUID-vkCmdDraw-None-08601"
	}
	if (test == "sync" && s ~ /^vkCmdDraw\(\): READ_AFTER_WRITE hazard detected\. Shader stage VK_SHADER_STAGE_VERTEX_BIT reads VkBuffer HANDLE, which was previously written by vkCmdFillBuffer\.$/)
		return "NONE"
	if (test == "lifecycle") {
		if (s ~ /^vkCmdEndRenderPass\(\): was called in VkCommandBuffer HANDLE which is now in an invalid state \(instead of recording state\) because the following objects bound to the command buffer were invalidated:$/)
			return "VUID-vkCmdEndRenderPass-commandBuffer-recording"
		if (s ~ /^vkEndCommandBuffer\(\): was called in VkCommandBuffer HANDLE which is now in an invalid state \(instead of recording state\) because the following objects bound to the command buffer were invalidated:$/)
			return "VUID-vkEndCommandBuffer-commandBuffer-00059"
		if (s ~ /^vkDestroyPipeline\(\): can\047t be called on VkPipeline HANDLE that is currently in use by VkCommandBuffer HANDLE$/)
			return "VUID-vkDestroyPipeline-pipeline-00765"
	}
	if ((test == "texture" || test == "pass" || test == "asset") &&
	    s ~ /^vkDestroyImageView\(\): can\047t be called on VkImageView HANDLE that is currently in use by VkDescriptorSet HANDLE which is in use by VkCommandBuffer HANDLE$/)
		return "VUID-vkDestroyImageView-imageView-01026"
	if ((test == "texture" || test == "pass" || test == "asset") &&
	    s ~ /^vkDestroyImage\(\): can\047t be called on VkImage HANDLE that is currently in use by VkCommandBuffer HANDLE$/)
		return "VUID-vkDestroyImage-image-01000"
	if ((test == "buffer" || test == "asset") &&
	    s ~ /^vkDestroyBuffer\(\): can\047t be called on VkBuffer HANDLE that is currently in use by VkCommandBuffer HANDLE$/)
		return "VUID-vkDestroyBuffer-buffer-00922"
	if (test == "pass" && s ~ /^vkDestroyFramebuffer\(\): can\047t be called on VkFramebuffer HANDLE that is currently in use by VkCommandBuffer HANDLE$/)
		return "VUID-vkDestroyFramebuffer-framebuffer-00892"
	return ""
}

# Detail line allowed after an allow-listed summary (handles already normalized)
function detail_ok(test, d) {
	if (d ~ /^Hint: / || d ~ /^The Vulkan spec states: /) return 1
	if (test == "lifecycle" && d ~ /^- Vk[A-Za-z]+ HANDLE was destroyed$/) return 1
	if (test == "sync")
		return d ~ /^The buffer is referenced by descriptor binding [0-9]+ \(VK_DESCRIPTOR_TYPE_[A-Z_]+\) from descriptor set [0-9]+ \(VkDescriptorSet HANDLE\), VkPipeline HANDLE\.$/ ||
		       d ~ /^No sufficient synchronization is present to ensure that a read \(VK_ACCESS_2_UNIFORM_READ_BIT\) at VK_PIPELINE_STAGE_2_VERTEX_SHADER_BIT does not conflict with a prior write \(VK_ACCESS_2_TRANSFER_WRITE_BIT\) at VK_PIPELINE_STAGE_2_CLEAR_BIT\.$/
	return 0
}

# Space-separated sorted list of the distinct VUIDs cited in a message, "NONE" when there is none
function vuids(m,   rest, id, seen, list, n, i, j, t) {
	n = 0
	rest = m
	while (match(rest, /VUID-[A-Za-z0-9_-]+/)) {
		id = substr(rest, RSTART, RLENGTH)
		rest = substr(rest, RSTART + RLENGTH)
		if (!(id in seen)) { seen[id] = 1; list[++n] = id }
	}
	if (n == 0) return "NONE"
	for (i = 2; i <= n; i++)  # insertion sort, n is tiny
		for (j = i; j > 1 && list[j - 1] > list[j]; j--) { t = list[j]; list[j] = list[j - 1]; list[j - 1] = t }
	t = list[1]
	for (i = 2; i <= n; i++) t = t " " list[i]
	return t
}

# Is the pending message (msg_n lines in msg[], from msg_file, test label msg_label) expected?
function expected(   i, want, d, all) {
	if (msg_label == "") return 0
	want = pinned(msg_label, msg[1])
	if (want == "") return 0
	if (msg_excerpt) {
		excerpt_labels[msg_label] = 1
		return 1
	}
	all = msg[1]
	for (i = 2; i <= msg_n; i++) {
		if (!detail_ok(msg_label, msg[i])) return 0
		all = all "\n" msg[i]
	}
	return vuids(all) == want
}

function flush(   i) {
	if (msg_n == 0) return
	total++
	if (!expected()) {
		if (++unexpected <= 10) {
			printf "%s:%d: validation layer: %s\n", msg_file, msg_fnr, msg[1] > "/dev/stderr"
			for (i = 2; i <= msg_n && i <= 6; i++) printf "    %s\n", msg[i] > "/dev/stderr"
		}
	}
	msg_n = 0
}

{ sub(/\r$/, "") }

FNR == 1 { flush() }

# ---- CTest output: test names, negative-control labels, platform-only skip
FILENAME == ARGV[1] && /^[[:space:]]*Start [0-9]+: / {
	id = $2; sub(/:$/, "", id)
	name[id] = $3
	label = $3
	if (sub(/^abyssal_platform_glfw_gpu_/, "", label) && sub(/_negative_control$/, "", label))
		control[id] = label
}
FILENAME == ARGV[1] && windows == 0 {
	if (match($0, /^[0-9]+: +/)) {
		id = $1; sub(/:$/, "", id)
		if (name[id] == "abyssal_engine_vulkan_faults_tests" && substr($0, RLENGTH + 1) == win32_skip)
			win32_skip_id = id
	}
	if (win32_skip_id != "" && $2 == "Test" && $3 == "#" win32_skip_id ":" && /\*\*\*Skipped/)
		platform_skips = 1
}

# ---- message start
/validation layer:/ {
	flush()
	m = $0
	msg_file = FILENAME; msg_fnr = FNR
	msg_label = ""; msg_excerpt = 0
	if (FILENAME == ARGV[1]) {
		msg_excerpt = 1
		if ($1 ~ /^[0-9]+:$/) { id = $1; sub(/:$/, "", id); msg_label = control[id] }
	} else if (FILENAME ~ /(^|\/)platform\/glfw\/[^/]+$/) {
		file = FILENAME; sub(/^.*\//, "", file)
		msg_label = capture[file]
		if (msg_label != "") captured_labels[msg_label] = 1
	}
	if (!sub(/^([0-9]+:)?[[:space:]]*validation layer: /, "", m)) m = $0  # marker inside another line
	gsub(/0x[0-9a-fA-F]+/, "HANDLE", m)
	sub(/[[:space:]]+$/, "", m)
	msg_n = 1; msg[1] = m
	if (msg_excerpt) flush()  # CTest shows the summary line only
	next
}

# ---- continuation lines of a capture message
msg_n > 0 {
	if (/^(engine log [0-9]+: |Initialize |Clean |Using GPU)/) { flush(); next }
	d = $0
	gsub(/0x[0-9a-fA-F]+/, "HANDLE", d)
	sub(/[[:space:]]+$/, "", d)
	msg[++msg_n] = d
}

END {
	flush()
	# An excerpt accepted on its summary is only trusted when the full capture was checked too
	for (l in excerpt_labels)
		if (!(l in captured_labels)) {
			unexpected++
			printf "no fresh capture of the %s negative control: its validation messages cannot be checked in full\n", l > "/dev/stderr"
		}
	print unexpected + 0, total + 0, platform_skips + 0
}
