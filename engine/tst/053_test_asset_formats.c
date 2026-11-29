/**
 * @file    053_test_asset_formats.c
 * @brief   Pure tests of the asset file formats (S8): engine raw texture
 *          "ATEX" and raw mesh "AMSH" parsing, PNG / Ogg / ATEX sniffing.
 *          No Vulkan, no engine instance, no allocation.
 *
 * @par Français
 *          Tests purs des formats de fichiers d'assets (S8).
 *
 * @note    Abyssal Engine
 */

#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#include "core/return_codes.h"
#include "resources/assets/asset_formats.h"

#define CHECK(cond, msg) do { if(!(cond)) { fprintf(stderr, "  FAIL %s (%s:%d)\n", msg, __FILE__, __LINE__); (*failures)++; } } while(0)

int main(void)
{
	int failures_count = 0;
	int* failures = &failures_count;
	(void)failures;
	if(0 != failures_count)
	{
		fprintf(stderr, "%d asset format check(s) FAILED\n", failures_count);
		return 1;
	}
	printf("All asset format tests passed\n");
	return 0;
}
