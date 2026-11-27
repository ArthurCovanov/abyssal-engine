/**
 * @file    shader_test_module.h
 * @brief   Test helper: build minimal SPIR-V modules (header + OpEntryPoint).
 *
 * @details Enough for the engine shader description checks (magic, size,
 *          OpEntryPoint name per execution model); never given to a driver.
 *          Header-only, no state: shared by tst/011 and tst/021.
 *
 * @par Français
 *          Aide de test : modules SPIR-V minimaux (en-tête + OpEntryPoint),
 *          jamais transmis à un pilote.
 *
 * @note    Abyssal Engine
 */

#ifndef _INC_SHADER_TEST_MODULE_H_
#define _INC_SHADER_TEST_MODULE_H_

#include <stddef.h>
#include <stdint.h>
#include <string.h>

/** SPIR-V ExecutionModel values used by the tests. */
#define SHADER_TEST_MODEL_VERTEX   0u
#define SHADER_TEST_MODEL_GEOMETRY 3u
#define SHADER_TEST_MODEL_FRAGMENT 4u
#define SHADER_TEST_MODEL_COMPUTE  5u

/** One OpEntryPoint of a test module. */
typedef struct shader_test_entry
{
	uint32_t model;     /**< SPIR-V ExecutionModel. */
	const char* name;   /**< Entry point name. */
} shader_test_entry;

/**
 * @brief   Write a 5-word SPIR-V header then one OpEntryPoint per entry into
 *          words (capacity in words).
 * @return  Module size in bytes, 0 when capacity is too small.
 */
static inline size_t shader_test_module(uint32_t* words, size_t capacity, const shader_test_entry* entries, size_t count)
{
	size_t at = 5;
	size_t i = 0;
	if(capacity < at)
		return 0;
	words[0] = 0x07230203u; /* magic */
	words[1] = 0x00010000u; /* version 1.0 */
	words[2] = 0;           /* generator */
	words[3] = 8;           /* bound */
	words[4] = 0;           /* schema */
	for(i = 0; i < count; i++)
	{
		size_t length = strlen(entries[i].name) + 1; /* with NUL */
		size_t name_words = (length + 3) / 4;
		size_t word_count = 3 + name_words;
		size_t k = 0;
		if(capacity < at + word_count)
			return 0;
		words[at] = ((uint32_t)word_count << 16) | 15u; /* OpEntryPoint */
		words[at + 1] = entries[i].model;
		words[at + 2] = (uint32_t)(i + 1);               /* entry <id> */
		for(k = 0; k < name_words; k++)
			words[at + 3 + k] = 0;
		for(k = 0; k < length; k++)
			words[at + 3 + k / 4] |= (uint32_t)(unsigned char)entries[i].name[k] << (8 * (k % 4));
		at += word_count;
	}
	return at * sizeof(uint32_t);
}

#endif /* _INC_SHADER_TEST_MODULE_H_ */
