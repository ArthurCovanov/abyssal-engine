# Vulkan frame-path error policy (Mission 0005)

Status: implemented on `agent/dev-leader-opus/debt-cleanup-1`, tested by `engine/tst/059_test_vulkan_faults.c`
on a real device with the Khronos validation layer (0 validation messages).
Code: `engine/src/rendering/vulkan/renderer/renderer_frame.c` (policy), `renderer_device.c`
(`vkr_waitDeviceIdle`), `renderer_commands.c` (uploads, test hooks), tunables in `core/engine_tuning.{h,c}`.

## Problem (before)

After a successful `vkAcquireNextImageKHR`, a command-buffer begin/end failure or a `vkQueueSubmit` failure
destroyed and recreated the acquire semaphore (it still held the pending signal of the acquire: invalid,
VUID-vkDestroySemaphore-semaphore-05149) and returned without presenting the image or invalidating the
swapchain: the image stayed acquired forever. Every fence wait and the acquire used `UINT64_MAX`
(possible hang), `vkGetFenceStatus` results other than `VK_NOT_READY` were taken as "signalled"
(DEVICE_LOST counted as completion) and the device-idle helper marked every submit complete without
checking `vkDeviceWaitIdle`.

## Options considered

| Option for an acquired image that cannot be submitted | Verdict |
|---|---|
| A. Destroy/recreate the acquire semaphore, return (old code) | Rejected: invalid usage, image leaked, possible hang. |
| B. Empty submit that waits the acquire semaphore and signals the present semaphore, then **present** | Rejected: the image may never have been written (first use: `UNDEFINED` layout, present requires `PRESENT_SRC_KHR` -> needs a command buffer, which is what failed), and it would show a stale/undefined frame (claude's rule (b): never present a fake frame). |
| C. Pre-recorded per-image "transition only" command buffer + present | Rejected: extra per-swapchain objects for a rare path, still presents a non-frame. |
| **D. Empty submit that only WAITS the acquire semaphore (no command, no signal, no fence) + swapchain recreation** | **Chosen.** Consumes the semaphore signal correctly, presents nothing, and the acquired never-presented image is released when the old swapchain is retired (`oldSwapchain` then destroyed: valid in Vulkan 1.1 without `VK_EXT_swapchain_maintenance1`, the image had no pending use). Costs one device-idle wait, only on the error path. |

Advisor review (consulted, Vulkan): confirmed that destroying the pending semaphore is invalid, that
destroying a swapchain with an acquired, unused image is valid, that a failed `vkQueueSubmit` leaves its
semaphores untouched, that `VK_TIMEOUT` from acquire signals nothing, and recommended finite timeouts, a
sticky lost state, checking `vkDeviceWaitIdle`, and treating only `VK_SUCCESS` as fence completion. The
advisor suggested option B; we chose D because B needs a layout transition the failed command buffer
cannot provide and would present a non-frame.

## Decision (claude's starting position, as amended; review cycle 1 rules marked R1)

a. The engine never aborts the process.
b. Nothing fake is presented: a failed frame is skipped (option D).
c. An image that is acquired, or may still be acquired, and will not be presented is always released, in
   bounded steps: (1) record/submit failures: an empty batch waits the acquire semaphore and signals a
   dedicated release fence; if that submit fails, LOST. (2) **R1** bounded device idle (rule h). Not
   confirmed within `frame_wait_timeout_ns`: **LOST**, and nothing still in flight is submitted or destroyed.
   (3) on the idle device the swapchain is rebuilt; the old swapchain is destroyed with the image.
d. The frame call returns an explicit status: `GRAPHICS_RENDER_EXCEPTION` for a skipped frame (logged on
   stderr; the engine records it through `engine_fail` like every frame error), `GRAPHICS_DEVICE_LOST_EXCEPTION`
   once LOST, `GRAPHICS_SURFACE_EXCEPTION` on surface loss, the swapchain step status when a recreation fails.
e. `OUT_OF_DATE` / `SUBOPTIMAL`: swapchain recreated after a bounded idle. `SURFACE_LOST`: surface-level
   resources dropped after a bounded idle (**R1**: not confirmed -> LOST, nothing destroyed); the host
   recreates the surface with `SURFACE_CREATED`. `DEVICE_LOST` anywhere (acquire, submit, present, fence
   wait/status, device wait) or `renderer_lost_failures` consecutive frame failures (tuning, default **3**;
   record, submit, present errors, slot/image fence timeouts and failed swapchain recreations count; a
   successful present resets the count) -> **sticky LOST**: every later `renderer_frame_wait` /
   `renderer_frame_acquire` / upload / resize returns `GRAPHICS_DEVICE_LOST_EXCEPTION` at once, no Vulkan wait.
   The host decides (destroy the engine and create a new one, or exit).
f. Bounded waits: slot and image fence waits and every device idle use `frame_wait_timeout_ns` (default 2 s),
   the acquire uses `acquire_timeout_ns` (default 2 s). Fence timeout: frame skipped, counted. Acquire
   `VK_TIMEOUT` / `VK_NOT_READY`: frame skipped, not a frame failure (an occluded window is not a GPU
   failure), but **R1** `renderer_lost_acquire_timeouts` in a row (tuning, default **15**, 30 s) make the
   renderer LOST: never a permanent silent skip loop. A slot whose fence was not confirmed is never
   recorded (`slotReady`): acquire skips, uploads wait.
g. Completion only advances on `VK_SUCCESS`: `vkr_waitDeviceIdle` counts the idle wait (engine retirement)
   and completes the submit serials only on success; fence polls take only `VK_SUCCESS` as signalled.
h. **R1 No unbounded wait after a timeout.** `vkr_waitDeviceIdle` is the only device wait of the backend
   and is bounded: `vkWaitForFences` on every slot fence (frame and upload submits) and on the release fence
   when pending, within `frame_wait_timeout_ns`; a timeout means a hung GPU: LOST, return at once. Only after
   every submit is confirmed finished does it call `vkDeviceWaitIdle` (result checked), which then only
   drains presentation requests. Every frame-path caller checks its result; a LOST renderer never waits.
i. **R1 Swapchain recreation.** Precondition: device idle confirmed. The new handle goes to a local and is
   stored only on full success; a failed `vkCreateSwapchainKHR` output is never used. A create call retires
   the old swapchain even when it fails, so the old swapchain is destroyed right after any create attempt
   (never reused as `oldSwapchain`); if the image enumeration fails the new swapchain is destroyed too. If
   the surface query fails before any create, the old swapchain stays valid and owned and the caller
   destroys it on the idle device. A failed frame-path recreation leaves no swapchain; the next acquire
   retries it, each failure counted (LOST on the 3rd).
j. **R1 Present errors.** `OUT_OF_DATE`, `SUBOPTIMAL` and `SURFACE_LOST` requests are still queued (their
   semaphore wait executes). Any other error except `DEVICE_LOST` (e.g. `OUT_OF_HOST_MEMORY`) may be returned
   before the request is queued: the image may still be acquired and its render-finished semaphore still
   signalled. Bounded idle, then the swapchain and all its per-image semaphores are rebuilt (image released,
   no binary semaphore is ever signalled twice); not confirmed: LOST. The frame bookkeeping of the successful
   submit (slot advance, image serial) is completed before the present, whatever it returns.
k. **R1 Test hooks.** The fault injector (`renderer_test_inject_fault`) and the fault checks exist only in
   `ABYSSAL_TEST_HOOKS` builds: the test 059 links the four renderer sources rebuilt with that definition
   before `libabyssal_engine.a`; production objects have no injector symbol and the check folds to 0.

## Advisor review of R1 (Vulkan, nemotron-3-ultra)

Confirmed: retirement of `oldSwapchain` on a failed create and its handling (i); the empty batch as the way
to consume the acquire semaphore and the destruction of a swapchain holding an acquired, unpresented image
on an idle device (c); destroying a signalled binary semaphore with no pending queue operation after the
idle (j); bookkeeping before present (j); acquire handling (f). Raised, accepted as **residual risks**:
- `vkDeviceWaitIdle` after the fence confirmation is still unbounded for the presentation engine itself (a
  compositor/driver stall). Vulkan 1.1 core offers no bounded wait for presentation; the bounded option is
  `VK_EXT_swapchain_maintenance1` present fences (follow-up, optional extension).
- Shutdown of a renderer LOST by a timeout (GPU really hung): the bounded idle times out again and the
  objects are destroyed anyway (invalid usage, but no hang). The spec-clean alternative is to leak the device
  and instance and let the process exit (follow-up: needs a host-memory-only teardown path).

## Host-visible impact

No public API change, no new status, `ABYSSAL_ENGINE_API_VERSION` unchanged (15): existing statuses
are reused with the meaning above, documented in `docs/engine-contract.md` (§ "Frame-path error policy").
The four knobs live in the internal `engine_tuning` (not in `abyssal_engine_config`); exposing them, or a
`abyssal_engine_is_lost` query, would be an API v16 change (follow-up, see the mission state file).

## Tests

`engine/tst/059_test_vulkan_faults.c` (Windows, real GPU through a bare Win32 surface, skipped with 77
elsewhere), fault points injected by the test-only `renderer_test_inject_fault` (several can be armed
together; each one skips the real Vulkan call): begin, end, submit failures and a not-queued present (image
released, swapchain recreated, next frames clean), image-fence timeout after acquire (released within the
bound), swapchain create / image enumeration failure during a release (no swapchain, the next acquire
recreates it), the same failing on every retry (LOST on the 3rd frame), a hung GPU (idle timeout) on the
image-fence, record and present paths (LOST at once, < 0.5 s, idle count unchanged, later frames return at
once), slot fence timeout, 5 acquire timeouts (not LOST), acquire-timeout limit (3 then an image: reset; 4 in a
row with limit 4: LOST), 3 consecutive submit failures (LOST, 20 later frames in < 0.5 s), submit DEVICE_LOST,
device-wait DEVICE_LOST. The same test sweeps every host allocation of `renderer_init` +
`renderer_create_resources`. Validation layer: 0 messages over the whole run (the pre-R1 present handling
produced 5 messages in the same run: in-use framebuffer, semaphore and swapchain destruction).
