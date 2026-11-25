/**
 * @file    012_test_gpu_selection.c
 * @brief   Unit tests of the GPU identity parsing and device selection.
 *
 * @details Plain C assert-based tests (no GPU, no window, no Vulkan) for
 *          rendering/gpu/gpu_selection.c: "VVVV:DDDD" parsing, instance rank
 *          and requested device lookup (id + instance first, then exact
 *          name). Links only gpu_selection.c.
 *
 * @par Français
 *          Tests unitaires en C pur (assert, sans GPU, fenêtre ni Vulkan) pour
 *          rendering/gpu/gpu_selection.c : analyse "VVVV:DDDD", rang d'instance
 *          et recherche du périphérique demandé (id + instance d'abord, puis
 *          nom exact). Ne lie que gpu_selection.c.
 *
 * @note    Abyssal Engine
 */

#undef NDEBUG
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>

#include "rendering/gpu/gpu_selection.h"

/**
 * @brief   GPU identity parsing, instance rank and requested device lookup.
 *
 * @par Français
 *          Analyse d'identité GPU, rang d'instance et recherche du
 *          périphérique demandé.
 */
static void test_gpu_selection(void)
{
	uint32_t vendor = 0, device = 0;
	assert(1 == gpuSelectionParseId("10de:2DB8", &vendor, &device) && 0x10de == vendor && 0x2db8 == device);
	assert(0 == gpuSelectionParseId("10de", &vendor, &device));
	assert(0 == gpuSelectionParseId(":1", &vendor, &device));
	assert(0 == gpuSelectionParseId("1:", &vendor, &device));
	assert(0 == gpuSelectionParseId("123456789:1", &vendor, &device));
	assert(0 == gpuSelectionParseId("10de:2db8 ", &vendor, &device));

	GpuDescription devices[] = {
		{ 0x8086, 0x7d67, "Intel" },
		{ 0x10de, 0x2db8, "NVIDIA" },
		{ 0x10de, 0x2db8, "NVIDIA" },
	};
	assert(0 == gpuSelectionInstanceOf(devices, 3, 0));
	assert(0 == gpuSelectionInstanceOf(devices, 3, 1));
	assert(1 == gpuSelectionInstanceOf(devices, 3, 2));

	GpuSelection none = { 0, 0, 0, 0, NULL };
	GpuSelection emptyName = { 0, 0, 0, 0, "" };
	GpuSelection second = { 1, 0x10de, 0x2db8, 1, "ignored" };
	GpuSelection missingInstance = { 1, 0x10de, 0x2db8, 2, NULL };
	GpuSelection unknownId = { 1, 0x1234, 0xabcd, 0, "Intel" };
	GpuSelection byName = { 0, 0, 0, 0, "NVIDIA" };
	GpuSelection unknownName = { 0, 0, 0, 0, "AMD" };
	assert(!gpuSelectionIsRequested(&none) && -1 == gpuSelectionFind(devices, 3, &none));
	assert(!gpuSelectionIsRequested(&emptyName) && -1 == gpuSelectionFind(devices, 3, &emptyName));
	assert(2 == gpuSelectionFind(devices, 3, &second));
	assert(-1 == gpuSelectionFind(devices, 3, &missingInstance));
	assert(-1 == gpuSelectionFind(devices, 3, &unknownId));  /* id given: the name is not a fallback */
	assert(1 == gpuSelectionFind(devices, 3, &byName));
	assert(-1 == gpuSelectionFind(devices, 3, &unknownName));
	printf("  ok GPU id parsing, instance rank, requested device lookup\n");
}

/**
 * @brief   Run every test (abort on the first failing assert).
 *
 * @par Français
 *          Lance tous les tests (abandon au premier assert en échec).
 *
 * @return  EXIT_SUCCESS when every test passes.
 */
int main(void)
{
	printf("Abyssal Engine unit tests (gpu selection)\n");
	test_gpu_selection();
	printf("All gpu selection tests passed\n");
	return EXIT_SUCCESS;
}
