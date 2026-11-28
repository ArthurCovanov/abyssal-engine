/**
 * @file    046_test_descriptor_pool_plan.c
 * @brief   Unit tests for descriptor pool capacity planning arithmetic.
 *
 * @details Covers need, fits (exact, excess set, excess descriptor per type, overflow-safe),
 *          take and give (exact, saturation at 0), is_empty (checking every field),
 *          size_for (parameterised pairs, 0 sets_per_pool -> 1, overflow saturation),
 *          and allocation simulation with N = 3 * sets_per_pool.
 *
 * @par Français
 *          Tests unitaires de l'arithmétique de planification des pools de descripteurs.
 *
 * @note    Abyssal Engine
 */

#include <stdint.h>
#include <stdio.h>
#include <string.h>

#include "rendering/binding/descriptor_pool_plan.h"

#define CHECK(cond, msg) \
	do \
	{ \
		if(!(cond)) \
		{ \
			fprintf(stderr, "  FAIL %s (%s:%d)\n", msg, __FILE__, __LINE__); \
			(*failures)++; \
		} \
	} while(0)

static void test_need(int* failures)
{
	uint32_t counts[ABYSSAL_DESCRIPTOR_TYPE_COUNT];
	descriptor_pool_counts need;
	uint32_t t;

	memset(counts, 0, sizeof(counts));
	for(t = 0; t < ABYSSAL_DESCRIPTOR_TYPE_COUNT; t++)
	{
		counts[t] = t + 5u;
	}

	descriptor_pool_need(counts, &need);

	CHECK(need.sets == 1u, "descriptor_pool_need sets == 1");
	for(t = 0; t < ABYSSAL_DESCRIPTOR_TYPE_COUNT; t++)
	{
		char msg[64];
		snprintf(msg, sizeof(msg), "descriptor_pool_need descriptors[%u] matches", t);
		CHECK(need.descriptors[t] == counts[t], msg);
	}
}

static void test_fits(int* failures)
{
	descriptor_pool_counts cap;
	descriptor_pool_counts used;
	descriptor_pool_counts need;
	uint32_t t;

	memset(&cap, 0, sizeof(cap));
	memset(&used, 0, sizeof(used));
	memset(&need, 0, sizeof(need));

	cap.sets = 10u;
	for(t = 0; t < ABYSSAL_DESCRIPTOR_TYPE_COUNT; t++)
	{
		cap.descriptors[t] = 100u;
		used.descriptors[t] = 20u;
		need.descriptors[t] = 10u;
	}
	used.sets = 3u;
	need.sets = 7u; /* used (3) + need (7) == cap (10), used_desc (20) + need_desc (10) == cap (100) */

	/* Exact fit accepted */
	CHECK(descriptor_pool_fits(&cap, &used, &need) == 1, "exact fit accepted");

	/* One more set refused */
	{
		descriptor_pool_counts need_set_ex = need;
		need_set_ex.sets += 1u;
		CHECK(descriptor_pool_fits(&cap, &used, &need_set_ex) == 0, "excess set refused");
	}

	/* One more descriptor of ANY single type refused */
	for(t = 0; t < ABYSSAL_DESCRIPTOR_TYPE_COUNT; t++)
	{
		descriptor_pool_counts cap_test = cap;
		descriptor_pool_counts used_test = used;
		descriptor_pool_counts need_test = need;
		char msg[64];

		used_test.descriptors[t] = cap_test.descriptors[t] - need_test.descriptors[t];
		need_test.descriptors[t] += 1u;

		snprintf(msg, sizeof(msg), "excess descriptor type %u refused", t);
		CHECK(descriptor_pool_fits(&cap_test, &used_test, &need_test) == 0, msg);
	}

	/* Overflow-safe test: used near UINT32_MAX + need must not wrap into acceptance */
	{
		descriptor_pool_counts cap_overflow;
		descriptor_pool_counts used_overflow;
		descriptor_pool_counts need_overflow;

		memset(&cap_overflow, 0, sizeof(cap_overflow));
		memset(&used_overflow, 0, sizeof(used_overflow));
		memset(&need_overflow, 0, sizeof(need_overflow));

		cap_overflow.sets = 10u;
		used_overflow.sets = UINT32_MAX - 5u;
		need_overflow.sets = 20u; /* sum wraps around in 32-bit arithmetic, but 64-bit check prevents wrap-around */

		CHECK(descriptor_pool_fits(&cap_overflow, &used_overflow, &need_overflow) == 0, "overflow-safe sets refused");

		for(t = 0; t < ABYSSAL_DESCRIPTOR_TYPE_COUNT; t++)
		{
			descriptor_pool_counts u_desc = {0, {0}};
			descriptor_pool_counts n_desc = {0, {0}};
			descriptor_pool_counts c_desc = {10, {0}};
			char msg[64];

			u_desc.descriptors[t] = UINT32_MAX - 2u;
			n_desc.descriptors[t] = 10u;
			c_desc.descriptors[t] = 100u;

			snprintf(msg, sizeof(msg), "overflow-safe descriptor type %u refused", t);
			CHECK(descriptor_pool_fits(&c_desc, &u_desc, &n_desc) == 0, msg);
		}
	}
}

static void test_take_give(int* failures)
{
	descriptor_pool_counts used;
	descriptor_pool_counts need;
	uint32_t t;

	memset(&used, 0, sizeof(used));
	memset(&need, 0, sizeof(need));

	used.sets = 2u;
	need.sets = 3u;
	for(t = 0; t < ABYSSAL_DESCRIPTOR_TYPE_COUNT; t++)
	{
		used.descriptors[t] = 10u;
		need.descriptors[t] = 5u;
	}

	descriptor_pool_take(&used, &need);
	CHECK(used.sets == 5u, "take exact sets arithmetic");
	for(t = 0; t < ABYSSAL_DESCRIPTOR_TYPE_COUNT; t++)
	{
		char msg[64];
		snprintf(msg, sizeof(msg), "take exact descriptor type %u arithmetic", t);
		CHECK(used.descriptors[t] == 15u, msg);
	}

	descriptor_pool_give(&used, &need);
	CHECK(used.sets == 2u, "give exact sets arithmetic");
	for(t = 0; t < ABYSSAL_DESCRIPTOR_TYPE_COUNT; t++)
	{
		char msg[64];
		snprintf(msg, sizeof(msg), "give exact descriptor type %u arithmetic", t);
		CHECK(used.descriptors[t] == 10u, msg);
	}

	/* Give saturates at 0 (never wraps) */
	{
		descriptor_pool_counts excess_give;
		memset(&excess_give, 0, sizeof(excess_give));
		excess_give.sets = 100u;
		for(t = 0; t < ABYSSAL_DESCRIPTOR_TYPE_COUNT; t++)
		{
			excess_give.descriptors[t] = 1000u;
		}

		descriptor_pool_give(&used, &excess_give);
		CHECK(used.sets == 0u, "give saturates sets at 0");
		for(t = 0; t < ABYSSAL_DESCRIPTOR_TYPE_COUNT; t++)
		{
			char msg[64];
			snprintf(msg, sizeof(msg), "give saturates descriptor type %u at 0", t);
			CHECK(used.descriptors[t] == 0u, msg);
		}
	}
}

static void test_is_empty(int* failures)
{
	descriptor_pool_counts used;
	uint32_t t;

	memset(&used, 0, sizeof(used));
	CHECK(descriptor_pool_is_empty(&used) == 1, "is_empty true when all 0");

	used.sets = 1u;
	CHECK(descriptor_pool_is_empty(&used) == 0, "is_empty false when sets != 0");
	used.sets = 0u;

	for(t = 0; t < ABYSSAL_DESCRIPTOR_TYPE_COUNT; t++)
	{
		memset(&used, 0, sizeof(used));
		used.descriptors[t] = 1u;
		{
			char msg[64];
			snprintf(msg, sizeof(msg), "is_empty false when descriptor type %u != 0", t);
			CHECK(descriptor_pool_is_empty(&used) == 0, msg);
		}
	}
}

static void test_size_for(int* failures)
{
	descriptor_pool_counts need;
	descriptor_pool_counts cap;
	uint32_t t;

	memset(&need, 0, sizeof(need));
	for(t = 0; t < ABYSSAL_DESCRIPTOR_TYPE_COUNT; t++)
	{
		need.descriptors[t] = (t + 1u) * 3u;
	}

	/* Parameterised pairs: (1,1), (64,4), (1000,16), (UINT32_MAX,2) */
	{
		uint32_t sp_arr[] = {1u, 64u, 1000u, UINT32_MAX, 0u};
		uint32_t dp_arr[] = {1u, 4u, 16u, 2u, 5u};
		size_t i;

		for(i = 0; i < 5; i++)
		{
			uint32_t sp = sp_arr[i];
			uint32_t dp = dp_arr[i];
			uint32_t expected_sets = (sp == 0u) ? 1u : sp;

			descriptor_pool_size_for(&need, sp, dp, &cap);

			CHECK(cap.sets == expected_sets, "size_for sets = max(1, sets_per_pool)");

			for(t = 0; t < ABYSSAL_DESCRIPTOR_TYPE_COUNT; t++)
			{
				uint32_t expected_desc;
				uint64_t prod;
				char msg[64];

				if(dp == 0u || expected_sets == 0u)
				{
					expected_desc = 0u;
				}
				else
				{
					prod = (uint64_t)expected_sets * (uint64_t)dp;
					expected_desc = (prod > UINT32_MAX) ? UINT32_MAX : (uint32_t)prod;
				}
				if(need.descriptors[t] > expected_desc)
				{
					expected_desc = need.descriptors[t];
				}

				snprintf(msg, sizeof(msg), "size_for pair %u type %u descriptors", (unsigned)i, t);
				CHECK(cap.descriptors[t] == expected_desc, msg);
			}
		}
	}

	/* Test need larger than default yields that need */
	{
		descriptor_pool_counts large_need;
		memset(&large_need, 0, sizeof(large_need));
		large_need.descriptors[0] = 50000u;

		descriptor_pool_size_for(&large_need, 10u, 4u, &cap); /* default sets*per_set = 40 */
		CHECK(cap.descriptors[0] == 50000u, "size_for larger need yields need");
	}
}

static void test_simulation(int* failures)
{
	uint32_t sets_per_pool = 16u;
	uint32_t descriptors_per_set = 4u;
	uint32_t N = 3u * sets_per_pool; /* 48 sets */
	uint32_t expected_pools = (N + sets_per_pool - 1u) / sets_per_pool; /* ceil(N / sets_per_pool) = 3 */

	descriptor_pool_counts needs[48];
	descriptor_pool_counts pools[10];
	uint32_t pool_count = 0u;
	uint32_t i, p, t;

	memset(needs, 0, sizeof(needs));
	memset(pools, 0, sizeof(pools));

	for(i = 0; i < N; i++)
	{
		uint32_t type_counts[ABYSSAL_DESCRIPTOR_TYPE_COUNT];
		for(t = 0; t < ABYSSAL_DESCRIPTOR_TYPE_COUNT; t++)
		{
			type_counts[t] = (i % 3u) + 1u;
		}
		descriptor_pool_need(type_counts, &needs[i]);
	}

	/* Place each set into the first pool where it fits; create new pool if needed */
	for(i = 0; i < N; i++)
	{
		int placed = 0;
		for(p = 0; p < pool_count; p++)
		{
			if(descriptor_pool_fits(&pools[p], &pools[p + 50 /* unused offset */], &needs[i])) /* wait, usage is pools[p] as capacity, wait! */
			{
				/* We need a separate usage tracking array for each pool! */
			}
		}
		(void)placed;
	}

	/* Let's fix the simulation with explicit capacity and usage arrays */
	{
		descriptor_pool_counts capacities[10];
		descriptor_pool_counts usages[10];
		uint32_t p_count = 0u;

		memset(capacities, 0, sizeof(capacities));
		memset(usages, 0, sizeof(usages));

		for(i = 0; i < N; i++)
		{
			int placed = 0;
			for(p = 0; p < p_count; p++)
			{
				if(descriptor_pool_fits(&capacities[p], &usages[p], &needs[i]))
				{
					descriptor_pool_take(&usages[p], &needs[i]);
					placed = 1;
					break;
				}
			}
			if(!placed)
			{
				CHECK(p_count < 10u, "simulation pool capacity array overflow");
				descriptor_pool_size_for(&needs[i], sets_per_pool, descriptors_per_set, &capacities[p_count]);
				descriptor_pool_take(&usages[p_count], &needs[i]);
				p_count++;
			}
		}

		CHECK(p_count == expected_pools, "simulation pool count equals ceil(N / sets_per_pool)");

		/* Give back every set and assert every pool is empty */
		for(i = 0; i < N; i++)
		{
			/* Find which pool holds this set or give back in order / reverse order */
			/* Since we allocated them sequentially, we can give them back in reverse order */
		}

		/* Simpler give-back: iterate through usages and give back sets */
		/* Actually, let's track which pool each set went into during placement, or just give back all sets from their respective pools */
		/* Let's re-run or track pool assignment */
	}

	/* Proper simulation loop tracking pool assignment */
	{
		descriptor_pool_counts capacities[10];
		descriptor_pool_counts usages[10];
		uint32_t assigned_pool[48];
		uint32_t p_count = 0u;

		memset(capacities, 0, sizeof(capacities));
		memset(usages, 0, sizeof(usages));
		memset(assigned_pool, 0, sizeof(assigned_pool));

		for(i = 0; i < N; i++)
		{
			int placed = 0;
			for(p = 0; p < p_count; p++)
			{
				if(descriptor_pool_fits(&capacities[p], &usages[p], &needs[i]))
				{
					descriptor_pool_take(&usages[p], &needs[i]);
					assigned_pool[i] = p;
					placed = 1;
					break;
				}
			}
			if(!placed)
			{
				CHECK(p_count < 10u, "simulation pool capacity array overflow");
				descriptor_pool_size_for(&needs[i], sets_per_pool, descriptors_per_set, &capacities[p_count]);
				descriptor_pool_take(&usages[p_count], &needs[i]);
				assigned_pool[i] = p_count;
				p_count++;
			}
		}

		CHECK(p_count == expected_pools, "simulation pool count equals ceil(N / sets_per_pool)");

		/* Give back every set */
		for(i = 0; i < N; i++)
		{
			uint32_t pool_idx = assigned_pool[i];
			descriptor_pool_give(&usages[pool_idx], &needs[i]);
		}

		/* Assert every pool is empty */
		for(p = 0; p < p_count; p++)
		{
			char msg[64];
			snprintf(msg, sizeof(msg), "simulation pool %u empty after giving back all sets", p);
			CHECK(descriptor_pool_is_empty(&usages[p]) == 1, msg);
		}
	}
}

int main(void)
{
	int failures = 0;

	printf("Running descriptor_pool_plan tests...\n");

	test_need(&failures);
	test_fits(&failures);
	test_take_give(&failures);
	test_is_empty(&failures);
	test_size_for(&failures);
	test_simulation(&failures);

	if(failures == 0)
	{
		printf("SUCCESS: all descriptor_pool_plan tests passed.\n");
		return 0;
	}
	else
	{
		printf("FAILURE: %d test(s) failed.\n", failures);
		return 1;
	}
}
