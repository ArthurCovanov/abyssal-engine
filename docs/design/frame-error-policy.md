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

## Decision (claude's starting position, as amended)

a. The engine never aborts the process.
b. Nothing fake is presented: a failed frame is skipped (option D).
c. An acquired image is always released: empty batch waiting the acquire semaphore + swapchain recreation.
   If even that empty submit fails, the renderer is LOST.
d. The frame call returns an explicit status: `GRAPHICS_RENDER_EXCEPTION` for a skipped frame (logged on
   stderr; the engine records it through `engine_fail` like every frame error), `GRAPHICS_DEVICE_LOST_EXCEPTION`
   once LOST, `GRAPHICS_SURFACE_EXCEPTION` on surface loss.
e. `OUT_OF_DATE` / `SUBOPTIMAL`: swapchain recreated (unchanged). `SURFACE_LOST`: surface-level resources
   dropped (unchanged; the host recreates the surface with `SURFACE_CREATED`). `DEVICE_LOST` anywhere
   (acquire, submit, present, fence wait/status, device wait) or `renderer_lost_failures` consecutive frame
   failures (tuning, default **3**; record, submit, present errors and slot/image fence timeouts count; a
   successful present resets the count) -> **sticky LOST**: every later `renderer_frame_wait` /
   `renderer_frame_acquire` / upload returns `GRAPHICS_DEVICE_LOST_EXCEPTION` at once, no Vulkan wait. The
   host decides (destroy the engine and create a new one, or exit); shutdown of a LOST renderer is safe.
f. Bounded waits: slot and image fence waits use `frame_wait_timeout_ns` (default 2 s), the acquire uses
   `acquire_timeout_ns` (default 2 s). Fence timeout: frame skipped, counted. Acquire `VK_TIMEOUT` /
   `VK_NOT_READY`: frame skipped, **not** counted (an occluded window is not a GPU failure).
   A slot whose fence was not confirmed is never recorded (`slotReady`): acquire skips, uploads wait.
g. Completion only advances on `VK_SUCCESS`: `vkr_waitDeviceIdle` counts the idle wait (engine retirement)
   and completes the submit serials only on success; fence polls take only `VK_SUCCESS` as signalled.

## Host-visible impact

No public API change, no new status, `ABYSSAL_ENGINE_API_VERSION` unchanged (15): existing statuses
are reused with the meaning above, documented in `docs/engine-contract.md` (§ "Frame-path error policy").
The three knobs live in the internal `engine_tuning` (not in `abyssal_engine_config`); exposing them, or a
`abyssal_engine_is_lost` query, would be an API v16 change (follow-up, see the mission state file).

## Tests

`engine/tst/059_test_vulkan_faults.c` (Windows, real GPU through a bare Win32 surface, skipped with 77
elsewhere), fault points injected by the test-only `renderer_test_inject_fault` (`vulkan_renderer.h`):
begin, end, submit, present failures (image released, next frames clean), slot fence timeout (frame skipped,
nothing acquired), 5 acquire timeouts (never LOST), 3 consecutive submit failures (LOST, then 20 frames
return DEVICE_LOST in < 0.5 s), submit DEVICE_LOST, device-wait DEVICE_LOST (idle count unchanged). The
same test sweeps every host allocation of `renderer_init` + `renderer_create_resources` (fail the Nth,
full rollback, 0 leaked block). Validation layer: 0 messages over the whole run.
