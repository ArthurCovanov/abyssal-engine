/**
 * @file    frame_test_support.h
 * @brief   TEST FIXTURE: helpers shared by the frame tests linked with the
 *          fake renderer (033, 034): a valid VERTEX + FRAGMENT SPIR-V stub,
 *          pipeline descriptions, an engine on a fake GPU, trace queries.
 *
 * @par Français
 *          Fixture de test : aides communes aux tests de frame (033, 034).
 *
 * @note    Abyssal Engine
 */

#ifndef _INC_FRAME_TEST_SUPPORT_H_
#define _INC_FRAME_TEST_SUPPORT_H_

#include <stdint.h>
#include <stdlib.h>
#include <string.h>

#include "api/engine.h"
#include "fixture/fake_renderer.h"

/* Minimal SPIR-V: header + OpEntryPoint Vertex "main" + OpEntryPoint Fragment
   "main". Accepted by the description validator; the fake renderer never
   compiles it. */
static const uint32_t k_frame_test_spv[15] = {
	0x07230203u, 0x00010000u, 0, 8, 0,
	0x0005000Fu, 0, 1, 0x6e69616du, 0,
	0x0005000Fu, 4, 2, 0x6e69616du, 0
};

#define FT_VERTEX_BIT   ABYSSAL_SHADER_STAGE_BIT(ABYSSAL_SHADER_STAGE_VERTEX)
#define FT_FRAGMENT_BIT ABYSSAL_SHADER_STAGE_BIT(ABYSSAL_SHADER_STAGE_FRAGMENT)

/** Storage of one pipeline description (arrays included). */
typedef struct frame_test_pipeline
{
	abyssal_engine_shader_desc shaders[2];
	abyssal_engine_push_constant_range ranges[2];
	abyssal_engine_vertex_binding_desc binding;
	abyssal_engine_vertex_attribute_desc attribute;
	abyssal_engine_graphics_pipeline_desc desc;
} frame_test_pipeline;

/** Pipeline with range_count push ranges (ranges filled by the caller) and an
 *  optional vertex attribute. */
static inline void frame_test_pipeline_init(frame_test_pipeline* p, uint32_t range_count, int with_attribute)
{
	memset(p, 0, sizeof(*p));
	p->shaders[0].stage = ABYSSAL_SHADER_STAGE_VERTEX;
	p->shaders[0].code = k_frame_test_spv;
	p->shaders[0].size_bytes = sizeof(k_frame_test_spv);
	p->shaders[0].entry_point = "main";
	p->shaders[1] = p->shaders[0];
	p->shaders[1].stage = ABYSSAL_SHADER_STAGE_FRAGMENT;
	p->desc.shaders = p->shaders;
	p->desc.shader_count = 2;
	p->desc.layout.push_constant_ranges = (0u < range_count) ? p->ranges : NULL;
	p->desc.layout.push_constant_range_count = range_count;
	if(with_attribute)
	{
		p->binding.binding = 0;
		p->binding.stride = 8;
		p->attribute.location = 0;
		p->attribute.binding = 0;
		p->attribute.format = ABYSSAL_VERTEX_FORMAT_FLOAT32X2;
		p->desc.vertex_input.bindings = &(p->binding);
		p->desc.vertex_input.binding_count = 1;
		p->desc.vertex_input.attributes = &(p->attribute);
		p->desc.vertex_input.attribute_count = 1;
	}
}

/** Host on the fake GPU (surface host) or headless (gpu NULL). */
static inline void frame_test_host(abyssal_engine_host* host, fake_gpu* gpu)
{
	memset(host, 0, sizeof(*host));
	host->user = gpu;
	if(NULL != gpu)
		host->vk_create_surface = fake_gpu_create_surface;
}

/** Zeroed fake GPU on the heap (64 KiB trace). */
static inline fake_gpu* frame_test_gpu_new(void)
{
	return (fake_gpu*)calloc(1u, sizeof(fake_gpu));
}

/** Event helpers. */
static inline abyssal_engine_event frame_test_event(uint32_t type, uint32_t a, uint32_t b)
{
	abyssal_engine_event ev;
	memset(&ev, 0, sizeof(ev));
	ev.type = type;
	if(ABYSSAL_EV_SURFACE_CREATED == type || ABYSSAL_EV_SURFACE_RESIZED == type)
	{
		ev.data.surface.width_px = a;
		ev.data.surface.height_px = b;
	}
	else if(ABYSSAL_EV_KEY_DOWN == type || ABYSSAL_EV_KEY_UP == type)
	{
		ev.data.key.key = a;
		ev.data.key.repeat = b;
	}
	return ev;
}

/** Number of occurrences of needle in the trace. */
static inline unsigned frame_test_count(const fake_gpu* gpu, const char* needle)
{
	unsigned n = 0;
	const char* p = gpu->trace;
	size_t length = strlen(needle);
	while(NULL != (p = strstr(p, needle)))
	{
		n++;
		p += length;
	}
	return n;
}

#endif /* _INC_FRAME_TEST_SUPPORT_H_ */
