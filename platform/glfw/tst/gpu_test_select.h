/**
 * @file    gpu_test_select.h
 * @brief   TEST ONLY: GPU chosen by the platform GPU tests (machines with
 *          several Vulkan devices, e.g. integrated Intel + discrete NVIDIA).
 *
 * @details The selection `VVVV:DDDD[/N]` (hex vendorID:deviceID, optional
 *          gpu_instance N) is read from the environment variable
 *          ABYSSAL_TEST_GPU_ID, else from the first line of the file
 *          `abyssal_test_gpu.txt` in the working directory (some launchers
 *          do not forward the environment). Nothing set: the engine default
 *          (first suitable device). The engine prints `Using GPU: ...` on
 *          stdout (the test log): check there which device really ran, the
 *          engine falls back to the first suitable device when the
 *          requested one is absent.
 *
 * @par Français
 *          Choix du GPU des tests GPU : variable ABYSSAL_TEST_GPU_ID ou
 *          fichier abyssal_test_gpu.txt (VVVV:DDDD[/N]).
 *
 * @note    Abyssal Engine
 */

#ifndef _INC_GPU_TEST_SELECT_H_
#define _INC_GPU_TEST_SELECT_H_

#include <stdio.h>
#include <stdlib.h>

#include "engine.h"

/** Parse `VVVV:DDDD[/N]` into the settings. @return 1 when applied. */
static int gpu_test_select_parse(const char* text, abyssal_engine_settings* settings)
{
	unsigned int vendor = 0, device = 0, instance = 0;
	const int fields = sscanf(text, "%x:%x/%u", &vendor, &device, &instance);
	if(fields < 2)
		return 0;
	settings->has_gpu_id = 1;
	settings->gpu_vendor_id = (uint32_t)vendor;
	settings->gpu_device_id = (uint32_t)device;
	settings->gpu_instance = (fields >= 3) ? (int)instance : 0;
	return 1;
}

/** Apply the test GPU selection to settings (after they were zeroed). @return 1 when a selection was applied. */
static int gpu_test_select(abyssal_engine_settings* settings)
{
	char line[64];
	const char* env = getenv("ABYSSAL_TEST_GPU_ID");
	int applied = 0;
	if(NULL != env && '\0' != env[0])
		applied = gpu_test_select_parse(env, settings);
	else
	{
		FILE* file = fopen("abyssal_test_gpu.txt", "r");
		if(NULL != file)
		{
			if(NULL != fgets(line, sizeof(line), file))
				applied = gpu_test_select_parse(line, settings);
			fclose(file);
		}
	}
	if(applied)
		fprintf(stderr, "  test GPU selection: %04x:%04x instance %d\n", settings->gpu_vendor_id, settings->gpu_device_id,
		        settings->gpu_instance);
	return applied;
}

#endif /* _INC_GPU_TEST_SELECT_H_ */
