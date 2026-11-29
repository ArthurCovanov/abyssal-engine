/**
 * @file    057_test_submit_serials.c
 * @brief   Unit tests of the submit serials (rendering/sync/submit_serials.h):
 *          per-image swapchain wait decision from the submit serials.
 *
 * @details Pure (no Vulkan, no device), simulated submits and fences. Covers:
 *          init state; submit numbering per slot and out-of-range slot
 *          ignored; the 3-image / 2-slot wrap-around (an image is never waited
 *          for a later frame, two frames in flight); the wait slot returned for
 *          an image whose submit is still pending; a superseded serial needs
 *          no wait; device idle completes everything; completed monotonic and
 *          ignores out-of-range slots; a new swapchain (zeroed per-image
 *          table) never waits.
 *
 * @par Français
 *          Tests purs des numéros de série des soumissions et de l'attente
 *          nécessaire avant de réutiliser une image de swapchain : seulement
 *          la soumission qui l'a utilisée en dernier, jamais une frame plus
 *          récente. Aucun Vulkan, aucun GPU.
 *
 * @note    Abyssal Engine
 */

#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#include "rendering/sync/submit_serials.h"

#define CHECK(cond, msg) do { if(!(cond)) { fprintf(stderr, "  FAIL %s (%s:%d)\n", msg, __FILE__, __LINE__); (*failures)++; } } while(0)

#define WRAP_FRAMES 12u
#define WRAP_IMAGES 3u

static void test_init(int* failures)
{
	submit_serials serials;
	submit_serials_init(&serials);
	CHECK(0u == serials.submitted, "init: submitted 0");
	CHECK(0u == serials.completed, "init: completed 0");
	CHECK(0u == serials.slot[0] && 0u == serials.slot[1], "init: every slot 0");
	CHECK(0u == submit_serials_pending(&serials), "init: nothing pending");
	CHECK(SUBMIT_SERIALS_NO_WAIT == submit_serials_image_wait(&serials, 0), "init: never-used image (serial 0) needs no wait");
	CHECK(1 == submit_serials_is_complete(&serials, 0), "init: serial 0 complete");
}

static void test_submit_numbering(int* failures)
{
	submit_serials serials;
	submit_serials before;
	submit_serials_init(&serials);
	CHECK(1u == submit_serials_submit(&serials, 0), "submit on slot 0 returns 1");
	CHECK(2u == submit_serials_submit(&serials, 1), "submit on slot 1 returns 2");
	CHECK(3u == submit_serials_submit(&serials, 0), "submit on slot 0 again returns 3");
	CHECK(3u == serials.slot[0], "slot 0 holds its last serial (3)");
	CHECK(2u == serials.slot[1], "slot 1 holds its last serial (2)");
	CHECK(3u == serials.submitted, "submitted == 3");

	before = serials;
	CHECK(0u == submit_serials_submit(&serials, 2), "submit on out-of-range slot 2 returns 0");
	CHECK(0 == memcmp(&before, &serials, sizeof(serials)), "out-of-range submit changes nothing");
}

static void test_wrap_around_no_wait(int* failures)
{
	submit_serials serials;
	uint64_t image_serial[WRAP_IMAGES];
	uint32_t frame = 0;
	submit_serials_init(&serials);
	memset(image_serial, 0, sizeof(image_serial));
	for(frame = 0; frame < WRAP_FRAMES; frame++)
	{
		const uint32_t slot = frame % 2u;
		const uint32_t image = frame % WRAP_IMAGES;
		uint32_t wait = 0;
		// (a) the slot fence was waited before the slot is reused
		submit_serials_slot_signalled(&serials, slot);
		// (b) the acquired image was last used 3 frames ago: its submit is complete
		wait = submit_serials_image_wait(&serials, image_serial[image]);
		// (c) no wait (the classic per-image fence table would wait for the previous frame here)
		CHECK(SUBMIT_SERIALS_NO_WAIT == wait, "wrap-around: acquired image needs no wait");
		// (d) record the submit of this frame on its image
		image_serial[image] = submit_serials_submit(&serials, slot);
		CHECK(frame + 1u == image_serial[image], "wrap-around: frame serial is frame + 1");
		if(frame >= 1u)
			CHECK(2u == submit_serials_pending(&serials), "wrap-around: two frames in flight");
	}
	CHECK(WRAP_FRAMES == serials.submitted, "wrap-around: 12 submits");
}

static void test_image_wait_needed(int* failures)
{
	submit_serials serials;
	submit_serials_init(&serials);
	CHECK(1u == submit_serials_submit(&serials, 0), "submit slot 0 -> 1");
	CHECK(2u == submit_serials_submit(&serials, 1), "submit slot 1 -> 2");

	submit_serials_slot_signalled(&serials, 0);
	CHECK(1u == submit_serials_image_wait(&serials, 2), "image of serial 2 waits for slot 1 (the fence not yet signalled)");
	CHECK(SUBMIT_SERIALS_NO_WAIT == submit_serials_image_wait(&serials, 1), "image of serial 1 complete: no wait");

	submit_serials_slot_signalled(&serials, 1);
	CHECK(SUBMIT_SERIALS_NO_WAIT == submit_serials_image_wait(&serials, 2), "after slot 1 signalled: no wait");
}

static void test_superseded_serial(int* failures)
{
	submit_serials serials;
	submit_serials_init(&serials);
	CHECK(1u == submit_serials_submit(&serials, 0), "submit slot 0 -> 1");
	submit_serials_slot_signalled(&serials, 0);
	CHECK(2u == submit_serials_submit(&serials, 0), "submit slot 0 again -> 2");

	CHECK(SUBMIT_SERIALS_NO_WAIT == submit_serials_image_wait(&serials, 1), "serial 1 superseded on its slot: no wait");
	CHECK(0u == submit_serials_image_wait(&serials, 2), "serial 2 is the last of slot 0: wait slot 0");
}

static void test_device_idle(int* failures)
{
	submit_serials serials;
	submit_serials_init(&serials);
	CHECK(1u == submit_serials_submit(&serials, 0), "submit slot 0 -> 1");
	CHECK(2u == submit_serials_submit(&serials, 1), "submit slot 1 -> 2");
	CHECK(3u == submit_serials_submit(&serials, 0), "submit slot 0 -> 3");

	submit_serials_device_idle(&serials);
	CHECK(serials.submitted == serials.completed, "device idle: completed == submitted");
	CHECK(0u == submit_serials_pending(&serials), "device idle: nothing pending");
	CHECK(SUBMIT_SERIALS_NO_WAIT == submit_serials_image_wait(&serials, 1), "device idle: serial 1 no wait");
	CHECK(SUBMIT_SERIALS_NO_WAIT == submit_serials_image_wait(&serials, 2), "device idle: serial 2 no wait");
	CHECK(SUBMIT_SERIALS_NO_WAIT == submit_serials_image_wait(&serials, 3), "device idle: serial 3 no wait");
}

static void test_completed_monotonic(int* failures)
{
	submit_serials serials;
	submit_serials before;
	submit_serials_init(&serials);
	CHECK(1u == submit_serials_submit(&serials, 0), "submit slot 0 -> 1");
	CHECK(2u == submit_serials_submit(&serials, 1), "submit slot 1 -> 2");

	submit_serials_slot_signalled(&serials, 1);
	CHECK(2u == serials.completed, "slot 1 signalled: completed 2 (covers serial 1)");

	submit_serials_slot_signalled(&serials, 0);
	CHECK(2u == serials.completed, "slot 0 signalled afterwards: completed stays 2");

	before = serials;
	submit_serials_slot_signalled(&serials, 5);
	CHECK(0 == memcmp(&before, &serials, sizeof(serials)), "out-of-range slot signalled changes nothing");
}

static void test_new_swapchain(int* failures)
{
	submit_serials serials;
	submit_serials_init(&serials);
	CHECK(1u == submit_serials_submit(&serials, 0), "submit slot 0 -> 1");
	CHECK(2u == submit_serials_submit(&serials, 1), "submit slot 1 -> 2");
	CHECK(2u == submit_serials_pending(&serials), "two pending submits");
	CHECK(SUBMIT_SERIALS_NO_WAIT == submit_serials_image_wait(&serials, 0), "new swapchain: zeroed table never waits");
	CHECK(2u == submit_serials_pending(&serials), "new swapchain: pending unchanged by the query");
}

/* Defensive branch: a serial that is no longer the last of any slot needs no wait even when completed lags
 * (its slot was reused, which only happens after its fence was waited). State built directly. */
static void test_superseded_without_completion(int* failures)
{
	submit_serials serials;
	submit_serials_init(&serials);
	serials.submitted = 4u;
	serials.slot[0] = 3u;
	serials.slot[1] = 4u;
	serials.completed = 0u;
	CHECK(SUBMIT_SERIALS_NO_WAIT == submit_serials_image_wait(&serials, 1u), "superseded serial 1 (completed lagging): no wait");
	CHECK(SUBMIT_SERIALS_NO_WAIT == submit_serials_image_wait(&serials, 2u), "superseded serial 2 (completed lagging): no wait");
	CHECK(0u == submit_serials_image_wait(&serials, 3u), "serial 3, last of slot 0: wait slot 0");
	CHECK(1u == submit_serials_image_wait(&serials, 4u), "serial 4, last of slot 1: wait slot 1");
}

int main(void)
{
	int failures = 0;
	test_init(&failures);
	test_submit_numbering(&failures);
	test_wrap_around_no_wait(&failures);
	test_image_wait_needed(&failures);
	test_superseded_serial(&failures);
	test_device_idle(&failures);
	test_completed_monotonic(&failures);
	test_new_swapchain(&failures);
	test_superseded_without_completion(&failures);
	if(0 != failures)
	{
		fprintf(stderr, "057_test_submit_serials: %d failure(s)\n", failures);
		return 1;
	}
	printf("057_test_submit_serials: OK\n");
	return 0;
}
