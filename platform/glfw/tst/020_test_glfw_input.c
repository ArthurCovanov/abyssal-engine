/**
 * @file    020_test_glfw_input.c
 * @brief   Unit tests of platform/glfw input: event ring, GLFW -> HID keys, mods.
 *
 * @details No window and no glfwInit: only the pure functions of glfw_input.c
 *          are exercised. abyssal_platform_glfw_now_ns is stubbed because
 *          this test links only glfw_input.c.
 *
 * @par Français
 *          Tests unitaires de l'entrée GLFW : anneau d'événements, table
 *          touche GLFW -> usage HID, modificateurs. Sans fenêtre ni
 *          glfwInit ; l'horloge est simulée.
 *
 * @note    Abyssal Engine
 */

#include <stdint.h>
#include <stdio.h>
#include <string.h>

#include "input/glfw_input.h"

/* Every function using CHECK has an `int* failures` parameter (counter owned by main). */
#define CHECK(cond, msg) do { if(!(cond)) { fprintf(stderr, "  FAIL %s (%s:%d)\n", msg, __FILE__, __LINE__); (*failures)++; } } while(0)

/* Stub: glfw_input.c timestamps events through this symbol (no GLFW timer here). */
uint64_t abyssal_platform_glfw_now_ns(void)
{
	return 0;
}

static abyssal_engine_event make_event(uint32_t tag)
{
	abyssal_engine_event ev;
	memset(&ev, 0, sizeof(ev));
	ev.type = ABYSSAL_EV_KEY_DOWN;
	ev.data.key.key = tag;
	return ev;
}

static void test_ring_order(int* failures)
{
	abyssal_engine_event storage[4];
	abyssal_engine_event out[8];
	glfw_event_ring ring;
	uint32_t n;

	glfw_event_ring_init(&ring, storage, 4);
	CHECK(4 == ring.capacity && 0 == ring.count && 0 == ring.head && 0 == ring.dropped, "ring init");

	{
		abyssal_engine_event a = make_event(1), b = make_event(2), c = make_event(3);
		CHECK(0 == glfw_event_ring_push(&ring, &a), "push 1 ok");
		CHECK(0 == glfw_event_ring_push(&ring, &b), "push 2 ok");
		CHECK(0 == glfw_event_ring_push(&ring, &c), "push 3 ok");
	}
	CHECK(3 == ring.count, "count after 3 pushes");

	n = glfw_event_ring_drain(&ring, out, 8);
	CHECK(3 == n, "drain returns 3");
	CHECK(1 == out[0].data.key.key && 2 == out[1].data.key.key && 3 == out[2].data.key.key, "drain FIFO order");
	CHECK(0 == ring.count, "empty after full drain");
	CHECK(0 == glfw_event_ring_drain(&ring, out, 8), "drain empty ring returns 0");
	printf("  ok ring push/drain order\n");
}

static void test_ring_overflow(int* failures)
{
	abyssal_engine_event storage[4];
	abyssal_engine_event out[4];
	glfw_event_ring ring;
	uint32_t i;

	glfw_event_ring_init(&ring, storage, 4);
	for (i = 1; i <= 4; i++)
	{
		abyssal_engine_event ev = make_event(i);
		CHECK(0 == glfw_event_ring_push(&ring, &ev), "push within capacity");
	}
	{
		abyssal_engine_event ev = make_event(5);
		CHECK(-1 == glfw_event_ring_push(&ring, &ev), "5th push refused");
	}
	CHECK(1 == ring.dropped, "dropped == 1 after overflow");
	CHECK(4 == ring.count, "full ring keeps its 4 oldest");

	CHECK(4 == glfw_event_ring_drain(&ring, out, 4), "drain full ring");
	CHECK(1 == out[0].data.key.key && 4 == out[3].data.key.key, "overflow dropped the newest (5)");
	printf("  ok ring overflow\n");
}

static void test_ring_wraparound(int* failures)
{
	abyssal_engine_event storage[4];
	abyssal_engine_event out[4];
	glfw_event_ring ring;
	uint32_t n, i;

	glfw_event_ring_init(&ring, storage, 4);
	for (i = 1; i <= 3; i++)
	{
		abyssal_engine_event ev = make_event(i);
		glfw_event_ring_push(&ring, &ev);
	}
	n = glfw_event_ring_drain(&ring, out, 2);
	CHECK(2 == n && 1 == out[0].data.key.key && 2 == out[1].data.key.key, "drain 2 of 3");
	CHECK(1 == ring.count && 2 == ring.head, "head advanced by 2");

	for (i = 4; i <= 6; i++)
	{
		abyssal_engine_event ev = make_event(i);
		CHECK(0 == glfw_event_ring_push(&ring, &ev), "push across the wrap");
	}
	CHECK(4 == ring.count && 0 == ring.dropped, "ring full after wrap, nothing dropped");

	n = glfw_event_ring_drain(&ring, out, 4);
	CHECK(4 == n, "drain all after wrap");
	CHECK(3 == out[0].data.key.key && 4 == out[1].data.key.key && 5 == out[2].data.key.key && 6 == out[3].data.key.key,
	      "FIFO order across wraparound");
	printf("  ok ring wraparound\n");
}

static void test_ring_partial_drain(int* failures)
{
	abyssal_engine_event storage[4];
	abyssal_engine_event out[4];
	glfw_event_ring ring;
	uint32_t i;

	glfw_event_ring_init(&ring, storage, 4);
	for (i = 1; i <= 4; i++)
	{
		abyssal_engine_event ev = make_event(i);
		glfw_event_ring_push(&ring, &ev);
	}
	CHECK(0 == glfw_event_ring_drain(&ring, out, 0), "drain with capacity 0 moves nothing");
	CHECK(4 == ring.count, "drain with capacity 0 keeps events");

	CHECK(2 == glfw_event_ring_drain(&ring, out, 2), "drain 2 of 4");
	CHECK(1 == out[0].data.key.key && 2 == out[1].data.key.key, "first two in order");
	CHECK(2 == ring.count, "two leftovers stay queued");

	CHECK(2 == glfw_event_ring_drain(&ring, out, 4), "drain leftovers");
	CHECK(3 == out[0].data.key.key && 4 == out[1].data.key.key, "leftovers in order");
	printf("  ok ring partial drain\n");
}

static void expect_hid(int glfw_key, uint32_t expected, const char* name, int* failures)
{
	if (glfw_input_key_to_hid(glfw_key) != expected)
	{
		fprintf(stderr, "  FAIL key %s: got 0x%02X expected 0x%02X (%s:%d)\n", name,
		        glfw_input_key_to_hid(glfw_key), expected, __FILE__, __LINE__);
		(*failures)++;
	}
}

static void test_key_table(int* failures)
{
	expect_hid(GLFW_KEY_A, ABYSSAL_KEY_A, "A", failures);
	expect_hid(GLFW_KEY_Z, 0x1Du, "Z", failures);
	expect_hid(GLFW_KEY_1, ABYSSAL_KEY_1, "1", failures);
	expect_hid(GLFW_KEY_9, 0x26u, "9", failures);
	expect_hid(GLFW_KEY_0, ABYSSAL_KEY_0, "0", failures);
	expect_hid(GLFW_KEY_ESCAPE, ABYSSAL_KEY_ESCAPE, "ESCAPE", failures);
	expect_hid(GLFW_KEY_ENTER, ABYSSAL_KEY_ENTER, "ENTER", failures);
	expect_hid(GLFW_KEY_SPACE, ABYSSAL_KEY_SPACE, "SPACE", failures);
	expect_hid(GLFW_KEY_F1, ABYSSAL_KEY_F1, "F1", failures);
	expect_hid(GLFW_KEY_F12, ABYSSAL_KEY_F1 + 11u, "F12", failures);
	expect_hid(GLFW_KEY_F13, 0x68u, "F13", failures);
	expect_hid(GLFW_KEY_F24, 0x73u, "F24", failures);
	expect_hid(GLFW_KEY_RIGHT, ABYSSAL_KEY_RIGHT, "RIGHT", failures);
	expect_hid(GLFW_KEY_LEFT, ABYSSAL_KEY_LEFT, "LEFT", failures);
	expect_hid(GLFW_KEY_DOWN, ABYSSAL_KEY_DOWN, "DOWN", failures);
	expect_hid(GLFW_KEY_UP, ABYSSAL_KEY_UP, "UP", failures);
	expect_hid(GLFW_KEY_LEFT_CONTROL, ABYSSAL_KEY_LEFT_CTRL, "LEFT_CONTROL", failures);
	expect_hid(GLFW_KEY_LEFT_SHIFT, ABYSSAL_KEY_LEFT_SHIFT, "LEFT_SHIFT", failures);
	expect_hid(GLFW_KEY_LEFT_ALT, ABYSSAL_KEY_LEFT_ALT, "LEFT_ALT", failures);
	expect_hid(GLFW_KEY_RIGHT_SUPER, 0xE7u, "RIGHT_SUPER", failures);
	expect_hid(GLFW_KEY_KP_0, 0x62u, "KP_0", failures);
	expect_hid(GLFW_KEY_KP_1, 0x59u, "KP_1", failures);
	expect_hid(GLFW_KEY_KP_ENTER, 0x58u, "KP_ENTER", failures);
	expect_hid(GLFW_KEY_UNKNOWN, 0, "UNKNOWN", failures);
	expect_hid(9999, 0, "9999", failures);
	expect_hid(0, 0, "0 (not a GLFW key)", failures);
	printf("  ok key table samples\n");
}

static void test_key_codes_distinct(int* failures)
{
	/* Sweep past GLFW_KEY_LAST: unknown values must map to 0. */
	uint32_t code[512];
	int k, j, mapped = 0;

	for (k = 0; k < 512; k++)
	{
		code[k] = glfw_input_key_to_hid(k);
		if (0 == code[k])
		{
			continue;
		}
		mapped++;
		CHECK(code[k] < ABYSSAL_KEY_COUNT, "HID code below ABYSSAL_KEY_COUNT");
		for (j = 0; j < k; j++)
		{
			if (code[j] == code[k])
			{
				fprintf(stderr, "  FAIL GLFW keys %d and %d share HID 0x%02X\n", j, k, code[k]);
				(*failures)++;
			}
		}
	}
	CHECK(118 == mapped, "118 GLFW keys mapped");
	printf("  ok %d GLFW keys mapped to distinct HID codes\n", mapped);
}

static void test_mods(int* failures)
{
	CHECK(0 == glfw_input_mods(0), "no mods");
	CHECK(ABYSSAL_MOD_SHIFT == glfw_input_mods(GLFW_MOD_SHIFT), "shift");
	CHECK(ABYSSAL_MOD_CTRL == glfw_input_mods(GLFW_MOD_CONTROL), "control");
	CHECK(ABYSSAL_MOD_ALT == glfw_input_mods(GLFW_MOD_ALT), "alt");
	CHECK(ABYSSAL_MOD_SUPER == glfw_input_mods(GLFW_MOD_SUPER), "super");
	CHECK(0x0Fu == glfw_input_mods(GLFW_MOD_SHIFT | GLFW_MOD_CONTROL | GLFW_MOD_ALT | GLFW_MOD_SUPER), "all four");
	CHECK(0 == glfw_input_mods(GLFW_MOD_CAPS_LOCK | GLFW_MOD_NUM_LOCK), "lock bits not mapped");
	CHECK(ABYSSAL_MOD_CTRL == glfw_input_mods(GLFW_MOD_CONTROL | GLFW_MOD_CAPS_LOCK), "lock bit ignored next to ctrl");
	printf("  ok mods\n");
}

static void test_quit_sticky(int* failures)
{
	abyssal_engine_event storage[4];
	abyssal_engine_event out[8];
	glfw_event_ring ring;
	glfw_input_state st;
	uint32_t i, n;

	glfw_event_ring_init(&ring, storage, 4);
	memset(&st, 0, sizeof(st));
	st.ring = &ring;

	/* Ring full, then one more event refused: the close must not depend on space. */
	for (i = 1; i <= 4; i++)
	{
		abyssal_engine_event ev = make_event(i);
		CHECK(0 == glfw_event_ring_push(&ring, &ev), "fill ring to capacity");
	}
	{
		abyssal_engine_event ev = make_event(5);
		CHECK(-1 == glfw_event_ring_push(&ring, &ev), "ring full: extra event refused");
	}
	CHECK(1 == ring.dropped, "dropped == 1 before close");

	glfw_input_request_quit(&st);
	CHECK(1 == st.quit_pending, "close sets sticky quit_pending");
	CHECK(4 == ring.count && 1 == ring.dropped, "close leaves full ring and dropped untouched");

	/* Small batch: 3 ring events + reserved last slot for QUIT. */
	n = glfw_input_drain(&st, out, 4);
	CHECK(4 == n, "drain 4 with pending quit: 3 events + QUIT");
	CHECK(1 == out[0].data.key.key && 2 == out[1].data.key.key && 3 == out[2].data.key.key, "events before QUIT in order");
	CHECK(ABYSSAL_EV_QUIT == out[3].type, "QUIT delivered in the reserved last slot");
	CHECK(0 == st.quit_pending, "quit_pending cleared once delivered");
	CHECK(1 == ring.count && 1 == ring.dropped, "one event left queued, dropped unchanged");

	/* Next drain: leftover event only, QUIT not duplicated. */
	n = glfw_input_drain(&st, out, 4);
	CHECK(1 == n && ABYSSAL_EV_KEY_DOWN == out[0].type && 4 == out[0].data.key.key, "leftover delivered, no duplicate QUIT");
	n = glfw_input_drain(&st, out, 4);
	CHECK(0 == n, "empty drain after quit delivered");
	printf("  ok sticky quit with full ring\n");

	/* Capacity 1 with a pending quit: QUIT alone, ring events kept. */
	{
		abyssal_engine_event ev = make_event(7);
		glfw_event_ring_push(&ring, &ev);
		ev = make_event(8);
		glfw_event_ring_push(&ring, &ev);
	}
	glfw_input_request_quit(&st);
	n = glfw_input_drain(&st, out, 1);
	CHECK(1 == n && ABYSSAL_EV_QUIT == out[0].type, "capacity 1: only QUIT delivered");
	CHECK(2 == ring.count, "capacity 1: ring events kept queued");
	n = glfw_input_drain(&st, out, 8);
	CHECK(2 == n && 7 == out[0].data.key.key && 8 == out[1].data.key.key, "queued events delivered after QUIT");

	/* Quit on an empty ring, then a second close delivers QUIT again exactly once. */
	glfw_input_request_quit(&st);
	n = glfw_input_drain(&st, out, 8);
	CHECK(1 == n && ABYSSAL_EV_QUIT == out[0].type, "quit alone on empty ring");
	n = glfw_input_drain(&st, out, 8);
	CHECK(0 == n, "no QUIT duplicate on the next drain");

	/* Without a request, drain never invents a QUIT. */
	CHECK(0 == glfw_input_drain(&st, out, 0), "drain capacity 0 moves nothing");
	CHECK(0 == glfw_input_drain(NULL, out, 8), "drain NULL state returns 0");
	printf("  ok sticky quit edge cases\n");
}

static void test_layout(int* failures)
{
	CHECK(32 == sizeof(abyssal_engine_event), "abyssal_engine_event is 32 bytes");
}

int main(void)
{
	int failure_count = 0;
	int* failures = &failure_count;

	test_layout(failures);
	test_ring_order(failures);
	test_ring_overflow(failures);
	test_ring_wraparound(failures);
	test_ring_partial_drain(failures);
	test_key_table(failures);
	test_key_codes_distinct(failures);
	test_mods(failures);
	test_quit_sticky(failures);

	if (0 != failure_count)
	{
		fprintf(stderr, "%d glfw_input test failure(s)\n", failure_count);
		return 1;
	}
	printf("All glfw_input tests passed\n");
	return 0;
}
