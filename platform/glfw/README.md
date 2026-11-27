# platform/glfw — PC runtime

PC host for `libabyssal_engine`: GLFW window, Vulkan WSI surface bridge, input,
monotonic clock, INI/CLI (`docs/engine-contract.md`), run loop, and file/shader
loading helpers. The engine library itself does no file IO and has no GLFW
dependency.

## Build

```
./build_win.sh                 # lib + demo shaders + bin/main.exe
./build_win.sh unit_tests
make smoke                     # needs display + GPU; after demo build
```

## SPIR-V (demo)

The **demo** owns GLSL under `demo/shaders/`. Build compiles them to
`res/shaders/*.spv` with **glslangValidator** (`GLSLANG ?= glslangValidator` in
the Makefile; CMake `find_program(ABYSSAL_GLSLANG glslangValidator)`).

Generated `.spv` are gitignored (`platform/glfw/res/shaders/`) and **must not**
be committed. Canonical policy, missing-tool behaviour, and Android `glslc`
notes: [docs/CONVENTIONS.md §6](../../docs/CONVENTIONS.md#6-spir-v-build-policy-canonical).

At run time `abyssal_platform_glfw_load_shaders(files, count, shaders)` reads each
`abyssal_platform_glfw_shader_file` (stage, `.spv` path, entry point) into one
`abyssal_engine_shader_desc`; the array goes to the graphics pipeline description
(engine API v8: `abyssal_engine_config.graphics_pipeline.shaders` / `shader_count`), and
create copies descriptions, words and entry points into the engine block (free with
`abyssal_platform_glfw_free_shaders(shaders, count)`). The rest of the pipeline is plain
data in the same description: the caller fills `abyssal_engine_config.graphics_pipeline`
(or `abyssal_platform_glfw_app.pipeline` for `abyssal_platform_glfw_main`, whose
`shaders` / `shader_count` stay zero: the runtime fills them from the shader files), and
create copies it. The demo declares one VERTEX push constant range of 8 bytes (`angle`,
`aspect` of `triangle.vert`) and no descriptor set in `layout`; it leaves `vertex_input`
zero (no vertex input: `triangle.vert` uses `gl_VertexIndex`), `state` zero (default
states: triangle list, fill, back-face culling, front face clockwise, no depth test, no
blending, 1 sample) and `attachments` zero (one swapchain colour attachment).
`abyssal_platform_glfw_main` creates no run-time pipeline (no hook before the draw API);
hosts using `abyssal_platform_glfw_run` themselves can call
`abyssal_engine_create_graphics_pipeline`.

## Public API

`src/api/platform_glfw.h` (installed as
`abyssal_platform_glfw/platform_glfw.h`). Architecture:
[docs/architecture.md](../../docs/architecture.md). Coding rules:
[docs/CONVENTIONS.md §7](../../docs/CONVENTIONS.md#7-coding-rules).
