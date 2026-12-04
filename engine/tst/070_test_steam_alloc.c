/**
 * @file    070_test_steam_alloc.c
 * @brief   Steam Audio allocator bridge (Mission 0011 stage 2, X6 / X8), without
 *          the SDK: allocator table and self-tests, threaded overlap with
 *          canaries, admission gate and drain / retire with parked readers,
 *          epoch-tagged peak reset, child-process fatal paths.
 *
 * @details This translation unit #includes audio/steam/audio_steam_alloc.c
 *          (like 066 with audio_device.c) so the compile-time seams reach the
 *          static code: STEAM_ALLOC_TEST_PAUSE parks one charge between its add
 *          and its peak update; STEAM_ALLOC_TEST_MUTANT (set by the build, one
 *          executable per mutant) breaks one property on purpose. A mutant
 *          build runs only the check named by EXPECT_FAIL and passes only if
 *          that check FAILS (committed negative controls: the oracle is shown
 *          to detect the defect, not merely a nonzero exit).
 *          Process-wide test state (wrap interposers, the pause seam) is the
 *          wrap-malloc test exception X3 of docs/audit-globals-and-jumps.md.
 *          Not a race-detector run (TSan is unavailable on this host).
 *
 * @par Français
 *          Pont d'allocation Steam Audio sans SDK : table d'allocations,
 *          chevauchement multi-thread, porte et drainage, pic par époque,
 *          chemins fatals en processus enfant, mutants de contrôle.
 *
 * @note    Abyssal Engine
 */

#include <pthread.h>
#include <stdatomic.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <fcntl.h>
#if defined(_WIN32)
#include <io.h>
#include <process.h>
#else
#include <signal.h>
#include <sys/wait.h>
#include <unistd.h>
#endif

/* ------------------------------------------------------------------ */
/* Seams (X3 test exception)                                            */
/* ------------------------------------------------------------------ */

typedef struct test_seams
{
	atomic_int malloc_fail;          /* 1: the next wrapped malloc returns NULL */
	atomic_ulong system_mallocs;     /* wrapped malloc calls */
	atomic_ulong system_frees;       /* wrapped free calls */
	atomic_int pause_armed;          /* 1: the next charge parks in STEAM_ALLOC_TEST_PAUSE */
	pthread_barrier_t* pause_parked; /* both sides meet here when the charge is parked */
	pthread_barrier_t* pause_resume; /* and here to resume it */
} test_seams;

static test_seams g_seams;

static void test_pause(void)
{
	int armed = 1;
	if(!atomic_compare_exchange_strong(&g_seams.pause_armed, &armed, 0))
		return;
	pthread_barrier_wait(g_seams.pause_parked);
	pthread_barrier_wait(g_seams.pause_resume);
}

#define STEAM_ALLOC_TEST_PAUSE() test_pause()
#include "audio/steam/audio_steam_alloc.c"

void* __real_malloc(size_t size);
void __real_free(void* ptr);
void* __wrap_malloc(size_t size);
void __wrap_free(void* ptr);
void* __wrap_malloc(size_t size)
{
	atomic_fetch_add(&g_seams.system_mallocs, 1ul);
	if(atomic_exchange(&g_seams.malloc_fail, 0))
		return NULL;
	return __real_malloc(size);
}
void __wrap_free(void* ptr)
{
	if(NULL != ptr)
		atomic_fetch_add(&g_seams.system_frees, 1ul);
	__real_free(ptr);
}

#ifndef EXPECT_FAIL
#define EXPECT_FAIL ""
#endif

#ifndef EXPECT_MSG
#define EXPECT_MSG ""
#endif

/* A mutant build counts only the failures of its intended assertion (EXPECT_MSG substring). */
#define CHECK(cond, msg) do { if(!(cond)) { fprintf(stderr, "  FAIL [%s] %s (%s:%d)\n", check_id, msg, __FILE__, __LINE__); \
	if(0 == STEAM_ALLOC_TEST_MUTANT || NULL != strstr(msg, EXPECT_MSG)) (*failures)++; } } while(0)

/* ------------------------------------------------------------------ */
/* Fixture: an arena in test memory (stands for the engine AUDIO block) */
/* ------------------------------------------------------------------ */

typedef struct fixture
{
	unsigned char* raw;
	steam_arena* arena;
} fixture;

/** Arena of usable bytes; skew > 0 shifts the block so base is NOT 4096-aligned. */
static void fixture_open(fixture* f, size_t usable, size_t skew)
{
	const size_t size = steam_alloc_block_size(usable);
	f->raw = (unsigned char*)__real_malloc(size + 8192u + skew);
	uintptr_t p = ((uintptr_t)f->raw + 4095u) & ~(uintptr_t)4095u;
	p += skew; // skew is a multiple of STEAM_ALLOC_BLOCK_ALIGNMENT
	if(STEAM_CLAIM_OK != steam_alloc_claim())
	{
		fprintf(stderr, "fixture: slot busy\n");
		exit(2);
	}
	f->arena = steam_alloc_init((void*)p, size);
	steam_alloc_publish(f->arena);
}

static void fixture_close(fixture* f)
{
	(void)steam_alloc_drain(f->arena, 0u);
	steam_alloc_retire(f->arena);
	__real_free(f->raw);
	memset(f, 0, sizeof(*f));
}

static int in_arena(const steam_arena* a, const void* p)
{
	return (uintptr_t)p >= (uintptr_t)a->base && (uintptr_t)p - (uintptr_t)a->base < a->usable;
}

static uint64_t spill_current(const steam_arena* a)
{
	steam_spill_sample s;
	steam_alloc_sample(a, &s);
	return s.current;
}

/* ------------------------------------------------------------------ */
/* Single-thread checks                                                */
/* ------------------------------------------------------------------ */

static void check_zero_size(int* failures)
{
	const char* check_id = "zero";
	fixture f;
	fixture_open(&f, 4096u, 0u);
	unsigned char* a = steam_alloc_allocate(0u, 64u);
	unsigned char* b = steam_alloc_allocate(0u, 64u);
	CHECK(NULL != a && NULL != b && a != b, "simultaneous zero-size requests get distinct pointers (arena)");
	CHECK(0u == ((uintptr_t)a % 64u) && 0u == ((uintptr_t)b % 64u), "zero-size pointers aligned");
	*a = 0xA1u;
	*b = 0xB2u;
	CHECK(0xA1u == *a && 0xB2u == *b, "zero-size pointers writable without aliasing");
	steam_alloc_free(a);
	steam_alloc_free(b);
	// spill path: exhaust the arena first
	void* big = steam_alloc_allocate(f.arena->usable - atomic_load(&f.arena->cursor), 1u);
	CHECK(in_arena(f.arena, big), "exact-fit request served by the arena");
	unsigned char* c = steam_alloc_allocate(0u, 16u);
	unsigned char* d = steam_alloc_allocate(0u, 16u);
	CHECK(!in_arena(f.arena, c) && !in_arena(f.arena, d) && c != d, "zero-size spills distinct");
	*c = 1u;
	*d = 2u;
	CHECK(1u == *c && 2u == *d, "zero-size spills writable");
	steam_alloc_free(c);
	steam_alloc_free(d);
	steam_alloc_free(big);
	CHECK(0u == spill_current(f.arena), "zero-size spills uncharged");
	fixture_close(&f);
}

static void check_alignment(int* failures)
{
	const char* check_id = "align";
	fixture f;
	void* ptr[32];
	size_t len[32];
	uint32_t n = 0;
	fixture_open(&f, 64u * 1024u, 64u); // misaligned backing: base is 64-aligned, not 128..4096-aligned
	for(size_t align = 1u; align <= 4096u; align <<= 1)
	{
		for(int rep = 0; rep < 2; rep++)
		{
			const size_t size = 3u + (size_t)rep * 5u;
			unsigned char* p = steam_alloc_allocate(size, align);
			CHECK(NULL != p, "allocation");
			CHECK(0u == (uintptr_t)p % align, "alignment honoured from the actual address");
			CHECK(in_arena(f.arena, p), "power-of-two alignment <= 4096 served by the arena");
			memset(p, (int)n, size);
			ptr[n] = p;
			len[n] = size;
			n++;
		}
	}
	unsigned char* z = steam_alloc_allocate(5u, 0u);
	CHECK(0u == (uintptr_t)z % alignof(max_align_t), "alignment 0 means max_align_t");
	for(uint32_t i = 0; i < n; i++)
		for(uint32_t j = i + 1u; j < n; j++)
		{
			const uintptr_t a0 = (uintptr_t)ptr[i], a1 = a0 + len[i], b0 = (uintptr_t)ptr[j], b1 = b0 + len[j];
			CHECK(a1 <= b0 || b1 <= a0, "live ranges disjoint");
		}
	for(uint32_t i = 0; i < n; i++)
	{
		const unsigned char* p = ptr[i];
		for(size_t k = 0; k < len[i]; k++)
			CHECK(p[k] == (unsigned char)i, "payload intact");
		steam_alloc_free(ptr[i]);
	}
	steam_alloc_free(z);
	// larger representable alignment spills (never truncated to 4096)
	unsigned char* huge = steam_alloc_allocate(10u, 8192u);
	CHECK(!in_arena(f.arena, huge) && 0u == (uintptr_t)huge % 8192u, "8192 alignment spilled and honoured");
	steam_alloc_free(huge);
	fixture_close(&f);
}

static void check_fit_and_reuse(int* failures)
{
	const char* check_id = "fit";
	fixture f;
	fixture_open(&f, 1024u, 0u);
	void* exact = steam_alloc_allocate(1024u, 64u);
	CHECK(in_arena(f.arena, exact), "exact fit in the arena");
	void* past = steam_alloc_allocate(1u, 1u);
	CHECK(!in_arena(f.arena, past), "one past the arena spills");
	steam_spill_sample s;
	steam_alloc_sample(f.arena, &s);
	CHECK(1u == s.overflow && 1u == s.allocations && s.current > 1u, "spill charged and sticky");
	steam_alloc_free(past);
	steam_alloc_free(exact);
	void* again = steam_alloc_allocate(1u, 1u);
	CHECK(again != exact && !in_arena(f.arena, again), "arena free never rewinds (no reuse)");
	steam_alloc_free(again);
	steam_alloc_sample(f.arena, &s);
	CHECK(0u == s.current && 2u == s.frees && 1u == s.overflow, "uncharged, sticky kept");
	CHECK(1u == (uint32_t)atomic_load(&f.arena->arena_frees), "arena free counted");
	fixture_close(&f);

	fixture_open(&f, 1024u, 0u);
	void* one_past = steam_alloc_allocate(1025u, 1u);
	CHECK(!in_arena(f.arena, one_past), "request one byte larger than the arena spills");
	steam_alloc_free(one_past);
	fixture_close(&f);
}

static void check_unusual_alignment(int* failures)
{
	const char* check_id = "unusual";
	fixture f;
	fixture_open(&f, 4096u, 0u);
	const unsigned long frees_before = atomic_load(&g_seams.system_frees);
	unsigned char* p = steam_alloc_allocate(100u, 24u);
	CHECK(!in_arena(f.arena, p), "non-power-of-two alignment routed to spill");
	CHECK(0u == (uintptr_t)p % 24u && 0u == (uintptr_t)p % alignof(steam_spill_header), "common multiple alignment");
	const steam_spill_header* h = (const steam_spill_header*)(const void*)p - 1;
	CHECK(h->charged == sizeof(steam_spill_header) + (24u - 1u) + 100u, "exact charge (header, padding, payload)");
	CHECK(spill_current(f.arena) == h->charged, "ledger current = charge");
	steam_alloc_free(p);
	CHECK(0u == spill_current(f.arena), "uncharged once");
	CHECK(atomic_load(&g_seams.system_frees) == frees_before + 1u, "spill free calls free on the original base once");
	fixture_close(&f);
}

static void check_ownership(int* failures)
{
	const char* check_id = "ownership";
	fixture f1;
	fixture_open(&f1, 64u, 0u);
	unsigned char* old = steam_alloc_allocate(256u, 16u); // spills in generation 1
	const steam_spill_header* h = (const steam_spill_header*)(const void*)old - 1;
	void* raw = h->raw;
	const uint32_t g1 = f1.arena->generation;
	fixture_close(&f1);
	fixture f2;
	fixture_open(&f2, 64u, 0u);
	CHECK(f2.arena->generation != g1, "new generation");
	const unsigned long frees_before = atomic_load(&g_seams.system_frees);
	steam_alloc_free(old); // foreign generation: a fault, never a guessed free
	CHECK(1u == (uint32_t)atomic_load(&f2.arena->faults), "foreign-generation free counted as a fault");
	CHECK(atomic_load(&g_seams.system_frees) == frees_before, "foreign-generation block not freed");
	CHECK(0u == spill_current(f2.arena) && 0u == (uint64_t)atomic_load(&f2.arena->spill.frees), "new ledger untouched");
	fixture_close(&f2);
	if(atomic_load(&g_seams.system_frees) == frees_before)
		__real_free(raw); // the test owns that block now (a defective free already released it)
	// unpublished descriptor
	const uint64_t faults = steam_alloc_unpublished_faults();
	unsigned char stack_byte = 0;
	steam_alloc_free(&stack_byte);
	CHECK(steam_alloc_unpublished_faults() == faults + 1u, "free with no published descriptor is a lifetime fault");
}

typedef struct pause_job
{
	void* result;
	size_t size;
} pause_job;

static void* pause_main(void* user)
{
	pause_job* job = (pause_job*)user;
	job->result = steam_alloc_allocate(job->size, 16u); // spills; parks between add and peak update
	return NULL;
}

static void check_peak_epoch(int* failures)
{
	const char* check_id = "peak";
	fixture f;
	pthread_barrier_t parked, resume;
	pthread_t thread;
	pause_job job = { NULL, 2000u };
	fixture_open(&f, 64u, 0u);
	void* b1 = steam_alloc_allocate(5000u, 16u); // c1
	steam_alloc_reset_peak(f.arena);
	pthread_barrier_init(&parked, NULL, 2u);
	pthread_barrier_init(&resume, NULL, 2u);
	g_seams.pause_parked = &parked;
	g_seams.pause_resume = &resume;
	atomic_store(&g_seams.pause_armed, 1);
	pthread_create(&thread, NULL, pause_main, &job);
	pthread_barrier_wait(&parked);   // c2 added (post = c1 + c2, old epoch), peak update pending
	steam_alloc_free(b1);            // live = c2
	steam_alloc_reset_peak(f.arena); // cut: seed = c2
	pthread_barrier_wait(&resume);   // the delayed old-epoch update runs now
	pthread_join(thread, NULL);
	steam_spill_sample s;
	steam_alloc_sample(f.arena, &s);
	const uint64_t c2 = s.current;
	CHECK(s.peak == c2, "delayed old-epoch update does not resurrect the retired peak");
	void* b3 = steam_alloc_allocate(700u, 16u); // post-cut high
	steam_alloc_sample(f.arena, &s);
	CHECK(s.peak == s.current && s.peak > c2, "post-cut high retained");
	steam_alloc_free(b3);
	steam_alloc_free(job.result);
	steam_alloc_sample(f.arena, &s);
	CHECK(0u == s.current && s.peak > c2, "peak kept after frees, current back to 0");
	pthread_barrier_destroy(&parked);
	pthread_barrier_destroy(&resume);
	fixture_close(&f);
}

static void check_gate(int* failures)
{
	const char* check_id = "gate";
	fixture f;
	fixture_open(&f, 64u, 0u);
	CHECK(1 == steam_alloc_admit(f.arena), "admitted while open");
	CHECK(1u == steam_alloc_in_flight(f.arena), "one in flight");
	steam_alloc_close_admission(f.arena);
	CHECK(0 == steam_alloc_admit(f.arena), "closed admission refuses entry");
	CHECK(1u == steam_alloc_in_flight(f.arena), "refused entry leaves the count unchanged");
	CHECK(0 == steam_alloc_drain(f.arena, 100u), "drain fails while a call is in flight");
	steam_alloc_leave(f.arena);
	CHECK(1 == steam_alloc_drain(f.arena, 100u), "drain succeeds at zero");
	fixture_close(&f);
}

/* ------------------------------------------------------------------ */
/* Threaded checks                                                     */
/* ------------------------------------------------------------------ */

#define MT_THREADS 4u
#define MT_ROUNDS 4000u
#define MT_WINDOW 24u

typedef struct mt_shared
{
	pthread_barrier_t start;
	atomic_uint inside;      /* workers inside their loop now */
	atomic_uint max_inside;  /* highest overlap observed */
	atomic_uint corrupt;     /* canary mismatches */
	atomic_uint done;
} mt_shared;

typedef struct mt_worker
{
	mt_shared* shared;
	uint32_t id;
} mt_worker;

static void fill(unsigned char* p, size_t n, uint32_t tag)
{
	for(size_t i = 0; i < n; i++)
		p[i] = (unsigned char)(tag + (uint32_t)i * 31u);
}

static int intact(const unsigned char* p, size_t n, uint32_t tag)
{
	for(size_t i = 0; i < n; i++)
		if(p[i] != (unsigned char)(tag + (uint32_t)i * 31u))
			return 0;
	return 1;
}

static void* mt_main(void* user)
{
	mt_worker* w = (mt_worker*)user;
	mt_shared* s = w->shared;
	unsigned char* live[MT_WINDOW] = { 0 };
	size_t size[MT_WINDOW] = { 0 };
	uint32_t tag[MT_WINDOW] = { 0 };
	uint32_t rng = 0x9E3779B9u * (w->id + 1u);
	pthread_barrier_wait(&s->start);
	const unsigned now = atomic_fetch_add(&s->inside, 1u) + 1u;
	unsigned seen = atomic_load(&s->max_inside);
	while(now > seen && !atomic_compare_exchange_weak(&s->max_inside, &seen, now))
	{
	}
	for(uint32_t r = 0; r < MT_ROUNDS; r++)
	{
		const uint32_t k = r % MT_WINDOW;
		if(NULL != live[k])
		{
			if(!intact(live[k], size[k], tag[k]))
				atomic_fetch_add(&s->corrupt, 1u);
			steam_alloc_free(live[k]);
		}
		rng = rng * 1664525u + 1013904223u;
		size[k] = (rng >> 8) % 300u; // 0 included
		const size_t align = (size_t)1u << ((rng >> 20) % 8u);
		live[k] = steam_alloc_allocate(size[k], align);
		tag[k] = w->id * 1000003u + r;
		if(0u != (uintptr_t)live[k] % align)
			atomic_fetch_add(&s->corrupt, 1u);
		fill(live[k], size[k] ? size[k] : 1u, tag[k]);
		size[k] = size[k] ? size[k] : 1u;
	}
	for(uint32_t k = 0; k < MT_WINDOW; k++)
		if(NULL != live[k])
		{
			if(!intact(live[k], size[k], tag[k]))
				atomic_fetch_add(&s->corrupt, 1u);
			steam_alloc_free(live[k]);
		}
	atomic_fetch_sub(&s->inside, 1u);
	atomic_fetch_add(&s->done, 1u);
	return NULL;
}

static void check_threaded_overlap(int* failures)
{
	const char* check_id = "overlap";
	fixture f;
	mt_shared shared;
	mt_worker workers[MT_THREADS];
	pthread_t threads[MT_THREADS];
	memset(&shared, 0, sizeof(shared));
	fixture_open(&f, 256u * 1024u, 64u); // about half of the traffic spills
	pthread_barrier_init(&shared.start, NULL, MT_THREADS + 1u);
	for(uint32_t i = 0; i < MT_THREADS; i++)
	{
		workers[i].shared = &shared;
		workers[i].id = i;
		pthread_create(&threads[i], NULL, mt_main, &workers[i]);
	}
	pthread_barrier_wait(&shared.start);
	uint32_t polls = 0;
	uint32_t sticky_seen = 0;
	while(atomic_load(&shared.done) < MT_THREADS) // owner polls while the workers run
	{
		steam_spill_sample s;
		steam_alloc_sample(f.arena, &s);
		if(s.overflow)
			sticky_seen = 1u;
		if(s.peak < s.current)
			atomic_fetch_add(&shared.corrupt, 1u);
		polls++;
	}
	for(uint32_t i = 0; i < MT_THREADS; i++)
		pthread_join(threads[i], NULL);
	steam_spill_sample s;
	steam_alloc_sample(f.arena, &s);
	CHECK(atomic_load(&shared.max_inside) >= 2u, "workers really overlapped");
	CHECK(0u == atomic_load(&shared.corrupt), "canaries intact, alignment kept, peak >= current");
	CHECK(s.allocations > 0u && s.allocations == s.frees, "spill alloc/free balanced");
	CHECK(0u == s.current && s.peak > 0u && s.total > 0u, "live 0 at quiescence, peak and total kept");
	CHECK(1u == s.overflow && 1u == (sticky_seen | s.overflow), "sticky overflow observed");
	CHECK(0u == (uint64_t)atomic_load(&f.arena->faults), "no ownership fault");
	CHECK(atomic_load(&f.arena->arena_allocations) == atomic_load(&f.arena->arena_frees), "arena alloc/free balanced");
	printf("  overlap: %u workers max %u, spills %llu, arena %llu, owner polls %u\n", MT_THREADS,
	       atomic_load(&shared.max_inside), (unsigned long long)s.allocations,
	       (unsigned long long)atomic_load(&f.arena->arena_allocations), polls);
	pthread_barrier_destroy(&shared.start);
	fixture_close(&f);

	// between-tick spill / free: the owner samples only afterwards and still sees the event
	fixture_open(&f, 16u, 0u);
	void* p = steam_alloc_allocate(4000u, 16u);
	steam_alloc_free(p);
	steam_alloc_sample(f.arena, &s);
	CHECK(1u == s.overflow && 0u == s.current && s.peak > 0u, "between-tick spill latched without a live charge");
	fixture_close(&f);
}

typedef struct claim_race
{
	pthread_barrier_t* start;
	steam_claim_result result;
} claim_race;

static void* claim_main(void* user)
{
	claim_race* c = (claim_race*)user;
	pthread_barrier_wait(c->start);
	c->result = steam_alloc_claim();
	return NULL;
}

static void check_open_vs_open(int* failures)
{
	const char* check_id = "open";
	pthread_barrier_t start;
	claim_race race[2];
	pthread_t threads[2];
	for(int round = 0; round < 200; round++)
	{
		pthread_barrier_init(&start, NULL, 2u);
		for(int i = 0; i < 2; i++)
		{
			race[i].start = &start;
			pthread_create(&threads[i], NULL, claim_main, &race[i]);
		}
		for(int i = 0; i < 2; i++)
			pthread_join(threads[i], NULL);
		pthread_barrier_destroy(&start);
		const int ok = (STEAM_CLAIM_OK == race[0].result) + (STEAM_CLAIM_OK == race[1].result);
		CHECK(1 == ok, "exactly one concurrent open claims the slot");
		steam_alloc_release_claim();
	}
	// successive generations
	fixture f;
	fixture_open(&f, 64u, 0u);
	const uint32_t g1 = f.arena->generation;
	fixture_close(&f);
	fixture_open(&f, 64u, 0u);
	CHECK(f.arena->generation != g1 && 0u != f.arena->generation, "close / reopen: a fresh generation");
	fixture_close(&f);
}

/* Parked render reader + admitted SDK callback across a drain attempt */
typedef struct parked
{
	steam_arena* arena;
	const unsigned char* data;   /* retained storage the reader uses (inside the arena) */
	size_t bytes;
	void* spill_block;           /* freed by the "callback" through the descriptor before leaving */
	pthread_barrier_t* admitted;
	pthread_barrier_t* release;
	int admitted_ok;
	int saw_poison;
} parked;

static void* parked_main(void* user)
{
	parked* p = (parked*)user;
	p->admitted_ok = steam_alloc_admit(p->arena);
	pthread_barrier_wait(p->admitted);
	pthread_barrier_wait(p->release); // parked while the owner cuts admission and tries to drain
	for(size_t i = 0; i < p->bytes; i++)
		if(p->data[i] != (unsigned char)(i * 7u))
			p->saw_poison = 1;
	steam_alloc_free(p->spill_block); // still published: a correct uncharge, not a lifetime fault
	if(p->admitted_ok)
		steam_alloc_leave(p->arena);
	return NULL;
}

static void check_drain_and_retire(int* failures)
{
	const char* check_id = "drain";
	fixture f;
	pthread_barrier_t admitted, release;
	pthread_t thread;
	parked p;
	memset(&p, 0, sizeof(p));
	fixture_open(&f, 4096u, 0u);
	unsigned char* data = steam_alloc_allocate(512u, 64u);
	for(size_t i = 0; i < 512u; i++)
		data[i] = (unsigned char)(i * 7u);
	p.arena = f.arena;
	p.data = data;
	p.bytes = 512u;
	p.spill_block = steam_alloc_allocate(8192u, 16u); // spills
	p.admitted = &admitted;
	p.release = &release;
	pthread_barrier_init(&admitted, NULL, 2u);
	pthread_barrier_init(&release, NULL, 2u);
	pthread_create(&thread, NULL, parked_main, &p);
	pthread_barrier_wait(&admitted);
	const uint64_t faults_before = steam_alloc_unpublished_faults();
	int drained = steam_alloc_drain(f.arena, 10000u);
	CHECK(0 == drained, "drain refuses while a reader is parked (generation pinned)");
	if(drained)
		memset(f.arena->base, 0x5A, f.arena->usable); // what a retire would do to the storage
	CHECK(STEAM_CLAIM_BUSY == steam_alloc_claim(), "a competing open sees the pinned slot busy");
	CHECK(f.arena == steam_alloc_published(), "descriptor still published while pinned");
	pthread_barrier_wait(&release);
	pthread_join(thread, NULL);
	CHECK(1 == p.admitted_ok, "reader was admitted before the cut");
	CHECK(0 == p.saw_poison, "parked reader's storage never poisoned before it left");
	CHECK(steam_alloc_unpublished_faults() == faults_before, "callback freed through the published descriptor");
	CHECK(0u == spill_current(f.arena), "retry balances the ledger");
	drained = steam_alloc_drain(f.arena, 10000u);
	CHECK(1 == drained, "retry drains once the reader left");
	steam_alloc_retire(f.arena);
	memset(f.arena->base, 0x5A, f.arena->usable);
	CHECK(NULL == steam_alloc_published(), "unpublished after retire");
	CHECK(STEAM_CLAIM_OK == steam_alloc_claim(), "slot free after retire");
	steam_alloc_release_claim();
	pthread_barrier_destroy(&admitted);
	pthread_barrier_destroy(&release);
	__real_free(f.raw);
}

/* ------------------------------------------------------------------ */
/* Child-process fatal paths                                            */
/* ------------------------------------------------------------------ */

static int child_case(const char* which, const char* err_path)
{
#if defined(_WIN32)
	_set_abort_behavior(0, _WRITE_ABORT_MSG | _CALL_REPORTFAULT);
	const int fd = _open(err_path, _O_WRONLY | _O_CREAT | _O_TRUNC | _O_BINARY, 0600);
	if(fd < 0 || _dup2(fd, 2) != 0)
		return 90;
#else
	const int fd = open(err_path, O_WRONLY | O_CREAT | O_TRUNC, 0600);
	if(fd < 0 || dup2(fd, 2) < 0)
		return 90;
#endif
	fixture f;
	fixture_open(&f, 64u, 0u);
	void* p = NULL;
	if(0 == strcmp(which, "oom"))
	{
		atomic_store(&g_seams.malloc_fail, 1);
		p = steam_alloc_allocate(4096u, 16u);
	}
	else if(0 == strcmp(which, "size"))
		p = steam_alloc_allocate(SIZE_MAX - 8u, 16u);
	else if(0 == strcmp(which, "align"))
		p = steam_alloc_allocate(16u, SIZE_MAX - 2u);
	printf("RETURNED %p\n", p); // reaching this line is the failure
	fflush(stdout);
	return 0;
}

static int read_file(const char* path, char* out, size_t cap)
{
	FILE* file = fopen(path, "rb");
	size_t n = 0;
	if(NULL == file)
		return -1;
	n = fread(out, 1u, cap - 1u, file);
	out[n] = '\0';
	fclose(file);
	return (int)n;
}

static void check_child(const char* self, const char* which, int* failures)
{
	const char* check_id = "child";
	char path[512];
	char text[256];
	snprintf(path, sizeof(path), "070_child_%s.err", which);
	remove(path);
	int abnormal = 0;
#if defined(_WIN32)
	const intptr_t code = _spawnl(_P_WAIT, self, self, "--child", which, path, (const char*)NULL);
	abnormal = (3 == code); // abort() of the UCRT
	printf("  child %s: exit code %lld\n", which, (long long)code);
#else
	(void)self; // the forked child runs the case in-process
	const pid_t pid = fork();
	if(0 == pid)
		_exit(child_case(which, path));
	int status = 0;
	waitpid(pid, &status, 0);
	abnormal = WIFSIGNALED(status) && SIGABRT == WTERMSIG(status);
	printf("  child %s: %s %d\n", which, WIFSIGNALED(status) ? "signal" : "exit",
	       WIFSIGNALED(status) ? WTERMSIG(status) : WEXITSTATUS(status));
#endif
	CHECK(abnormal, "child terminated by abort, never returned NULL to the caller");
	const int n = read_file(path, text, sizeof(text));
	CHECK(n == (int)strlen(STEAM_ALLOC_FATAL_LINE) && 0 == strcmp(text, STEAM_ALLOC_FATAL_LINE),
	      "exactly the fixed fatal line on stderr");
	remove(path);
}

/* ------------------------------------------------------------------ */

typedef void (*check_fn)(int* failures);
typedef struct named_check
{
	const char* id;
	check_fn fn;
} named_check;

static const named_check k_checks[] = {
	{ "zero", check_zero_size },          { "align", check_alignment },  { "fit", check_fit_and_reuse },
	{ "unusual", check_unusual_alignment }, { "ownership", check_ownership }, { "peak", check_peak_epoch },
	{ "gate", check_gate },               { "overlap", check_threaded_overlap }, { "open", check_open_vs_open },
	{ "drain", check_drain_and_retire },
};

int main(int argc, char** argv)
{
	int failures = 0;
	if(argc >= 4 && 0 == strcmp(argv[1], "--child"))
		return child_case(argv[2], argv[3]);
	if(0 != STEAM_ALLOC_TEST_MUTANT)
	{
		// Negative control: only the targeted check runs and it must FAIL
		for(size_t i = 0; i < sizeof(k_checks) / sizeof(k_checks[0]); i++)
			if(0 == strcmp(k_checks[i].id, EXPECT_FAIL))
				k_checks[i].fn(&failures);
		if(0 == failures)
		{
			fprintf(stderr, "070 mutant %d: check '%s' did NOT fail its intended assertion '%s'\n", STEAM_ALLOC_TEST_MUTANT,
			        EXPECT_FAIL, EXPECT_MSG);
			return 1;
		}
		printf("070 mutant %d: check '%s' failed its intended assertion '%s' (%d time(s))\n", STEAM_ALLOC_TEST_MUTANT,
		       EXPECT_FAIL, EXPECT_MSG, failures);
		return 0;
	}
	for(size_t i = 0; i < sizeof(k_checks) / sizeof(k_checks[0]); i++)
		k_checks[i].fn(&failures);
	check_child(argv[0], "oom", &failures);
	check_child(argv[0], "size", &failures);
	check_child(argv[0], "align", &failures);
	if(0 != failures)
	{
		fprintf(stderr, "070_test_steam_alloc: %d failure(s)\n", failures);
		return 1;
	}
	printf("070_test_steam_alloc: all checks passed\n");
	return 0;
}
