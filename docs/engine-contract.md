# Abyssal Engine - external contract

This document is the single schema shared by the engine (PC demo
`platform/glfw/bin/main.exe` via `abyssal_platform_glfw_main`, or any game
linking `libabyssal_engine`) and any external tool that drives it (the
standalone launcher, scripts, CI). The shared surface is the file, the command
line and the `--list-gpus` output described here. A tool that follows this
document can start, configure and query the engine. The optional library form
(section 8) adds a C frame API but does not change this contract.

> **Français (résumé)** : contrat entre le moteur et les outils externes
> (lanceur) : INI, ligne de commande, `--list-gpus`, priorité
> *défauts < fichier < CLI*. La démo PC est `abyssal_platform_glfw_main`. En
> bibliothèque (section 8) : API frame (`query_memory` / `create` / `frame` /
> `destroy`), API version 4 (shaders fournis par l'app sous forme de
> descriptions génériques : étage, SPIR-V, point d'entrée).

## 1. Runtime layout

```
<game>/
    launcher.exe            optional, standalone launcher (separate project)
    bin/main.exe            PC demo or game executable (+ its DLLs)
    etc/config.ini          engine configuration (this contract)
    etc/launcher.ini        optional, launcher-only settings (not read by the engine)
    res/...                 game resources (shaders, audio, ...); launcher
                            resources live under res/launcher/
    res/shaders/*.spv       app-owned compiled SPIR-V (generated at build time)
```

With `bin/main.exe` (and `abyssal_platform_glfw_main()`), at start-up the PC
runtime changes its working directory to the parent of the directory holding
the executable (`<game>/`). Every relative resource path is resolved from there.

When the engine is used as a library, the host chooses the working directory
and loads the application's SPIR-V into `abyssal_engine_config.shaders` (see
section 8). The engine does **not** ship game resources and does **no file IO**:
it installs headers and libraries only (no `share/abyssal_engine` data tree).
The platform demo owns its own GLSL under `platform/glfw/demo/shaders/` and
compiles them to `platform/glfw/res/shaders/*.spv`. Separate game apps keep
tracked GLSL under `src/shaders/` and generate `res/shaders/*.spv` the same way.

## 2. Precedence

```
built-in defaults  <  config file  <  command-line arguments
```

* A missing config file is **not** an error: a warning is printed on stderr and
  the built-in defaults are used.
* Unknown sections and unknown keys in the config file are **ignored** (tolerant
  parsing). Tools rewriting the file must preserve them.
* A malformed line is reported on stderr; the remaining lines are still applied.
* The engine never writes the config file.

## 3. Config file (`etc/config.ini`)

INI syntax (inih): `[section]`, `key=value`, `;` or `#` comments.

| Section      | Key                              | Type / format                    | Default | Meaning |
|--------------|----------------------------------|----------------------------------|---------|---------|
| `[app]`      | `version`                        | string                           | `""`    | Display version (read only for tools). |
| `[app]`      | `debug`                          | `0` / `1`                        | `0`     | Debug mode. |
| `[graphics]` | `gpu_id`                         | `VVVV:DDDD` (hex vendorID:deviceID) | unset | Preferred GPU identity. |
| `[graphics]` | `gpu_instance`                   | integer >= 0                     | `0`     | 0-based rank among the devices that share the same `gpu_id`. |
| `[graphics]` | `gpu`                            | string (device name)             | `""`    | Human readable name. Used for selection only when `gpu_id` is absent (first device with that exact name). |
| `[graphics]` | `gpu_calculation`                | `0` / `1`                        | `0`     | Prefer GPU compute. |

`VVVV` and `DDDD` are the `vendorID` / `deviceID` of `VkPhysicalDeviceProperties`,
written as hexadecimal (case-insensitive on input, 4 lower-case digits on output
of `--list-gpus`; values above `0xFFFF` are written with as many digits as needed).

An invalid `gpu_id` value is reported on stderr and ignored.

The engine has no language concept: a `[locales]` section (`lang`, `langs`)
belongs to the launcher and the game, which read it themselves (the launcher
through its own INI reader). The engine ignores it like any unknown section.
Likewise the engine has no launcher concern: legacy `[fonts]` keys
(`launcher_font_path`, `launcher_font`, `launcher_main_window_font_path`,
`launcher_main_window_font`) are not parsed and are ignored; launcher fonts come
from the launcher theme (`<theme_dir>/fonts/`, see `abyssal_launcher_api.h`).

## 4. Command line

```
main.exe [options]
```

Value options accept both `--opt=value` and `--opt value`.

| Option                     | Effect |
|----------------------------|--------|
| `--config <path>`          | Config file to read. Default: `etc/config.ini` relative to `<game>/`. A **relative** `<path>` is resolved against the working directory of the caller (the directory the engine was started from), before the runtime changes directory. Tools should pass an absolute path. |
| `--gpu-id=VVVV:DDDD`       | Overrides `[graphics] gpu_id`. |
| `--gpu-instance=N`         | Overrides `[graphics] gpu_instance`. |
| `--gpu=<name>`             | Overrides `[graphics] gpu`. |
| `--gpu-calculation=0\|1`   | Overrides `[graphics] gpu_calculation`. |
| `--debug[=0\|1]`           | Overrides `[app] debug` (`--debug` alone means `1`). |
| `--list-gpus`              | Print the GPU list (section 5) and exit. No window is opened. |
| `--help`                   | Print usage on stdout and exit 0. |

GPU options given on the command line replace the GPU selection of the config
file as a whole: `--gpu-id` discards the file's `gpu_id`; `--gpu` (without
`--gpu-id`) discards the file's `gpu_id` too, so the name is used.
`--gpu-instance` only replaces the instance.

Exit codes: `0` success, `1` runtime failure (e.g. Vulkan unavailable for
`--list-gpus`, missing shader file for the PC main, or Vulkan/window
initialisation failure when running the demo: a message is printed on stderr),
`2` command-line error (unknown option, missing or invalid value; a message and
the usage are printed on stderr).

> **Change**: `bin/main.exe` used to return `0` after printing an initialisation
> error; it now returns `1`.

### PC runtime options (not part of the engine contract)

These flags are parsed by `abyssal_platform_glfw_main` / the platform layer only.
They never reach the engine library and are not required of other hosts
(Android, headless tools, in-process games).

| Option                | Effect |
|-----------------------|--------|
| `--max-frames N`      | Stop after N frames (`0` = until quit). |
| `--windowed`          | Open a window instead of fullscreen. |
| `--resizable`         | Resizable window (implies `--windowed`). |
| `--surface-cycle N`   | Debug: destroy/recreate the surface every N frames. |
| `--resize-test`       | Debug: scripted resize/iconify (implies windowed + resizable). |
| `--stats`             | Print a run summary line on stdout at exit. |

## 5. `--list-gpus` output

The engine creates a plain `VkInstance` (no surface extension), enumerates the
physical devices, destroys the instance and exits with code `0`. On the PC demo
this is driven by `abyssal_platform_glfw_print_gpus` (which calls
`abyssal_engine_list_gpus`).

stdout contains **only** one line per device, in Vulkan enumeration order,
fields separated by a single TAB (`\t`), lines terminated by `\n`:

```
<index>\t<vendorID>\t<deviceID>\t<name>
```

* `<index>`: 0-based enumeration index (decimal).
* `<vendorID>`, `<deviceID>`: lower-case hexadecimal, at least 4 digits, no `0x`.
* `<name>`: `VkPhysicalDeviceProperties::deviceName` (UTF-8, may contain spaces,
  never a TAB or a newline).

Example:

```
0	8086	9a49	Intel(R) Iris(R) Xe Graphics
1	10de	25a2	NVIDIA GeForce RTX 3050 Laptop GPU
```

Every diagnostic goes to stderr. If no device is found, stdout is empty and the
exit code is `0`. If Vulkan cannot be initialised, the exit code is `1`.

The **instance** of a device (to write in `gpu_instance`) is its 0-based rank
among the listed devices that have the same `vendorID:deviceID`, in list order.

## 6. GPU selection

At device selection the engine:

1. if a `gpu_id` is set: picks the `gpu_instance`-th device (0-based) whose
   `vendorID:deviceID` matches;
2. otherwise, if `gpu` is a non-empty name: picks the first device with that
   exact name;
3. if nothing was requested, or the requested device is not found or not
   suitable (missing queue families, swapchain support...): prints a warning on
   stderr (only when something was requested) and falls back to the first
   suitable device.

It then prints exactly one line on stdout:

```
Using GPU: <name> (<vendorID>:<deviceID> instance <N>)
```

with the same hexadecimal formatting as `--list-gpus`.

## 7. What a launcher does

1. Run `<game>/bin/main.exe --list-gpus`, parse the lines.
2. Show the devices; when a name appears several times, display it as
   `NAME (1)`, `NAME (2)`... (display only).
3. Save the user choice in `etc/config.ini`: `gpu_id`, `gpu_instance`, and `gpu`
   (the plain name, without display suffix), keeping every other key, section
   and comment intact.
4. Start the engine with `--config <absolute path of config.ini>`, working
   directory `<game>/`. This flow is unchanged: a standalone `launcher.exe`
   still runs `bin/main.exe` as a separate process.

## 8. Library mode (frame API)

Games and hosts link `libabyssal_engine` (`<abyssal_engine/engine.h>`) instead of
relying only on `bin/main.exe`. The library is **passive**: no window, no main
loop, no clock, **no file IO**. The host supplies settings, **shader
descriptions** (stage + SPIR-V + entry point), the **pipeline layout** of those
shaders (push constant ranges + descriptor set layouts), their **vertex input**
(vertex buffer bindings + vertex attributes), memory and one
`abyssal_engine_frame` call per displayed frame.

**API version:** `ABYSSAL_ENGINE_API_VERSION` is **6**. History: 3 removed
`resources_dir` / `host.read_file` and added app-supplied SPIR-V (engine owns the
pipeline); 4 replaced the fixed `abyssal_engine_shaders { vertex, fragment }`
struct by an array of generic `abyssal_engine_shader_desc`; 5 added
`abyssal_engine_config.pipeline_layout` (the layout is no longer fixed by the engine);
6 added `abyssal_engine_config.vertex_input` (the app describes its own vertex layout).
`abyssal_engine_config.api_version` must match (checked first by create).

### 8.1 Config and host fields (API v6)

`abyssal_engine_config` (after `abyssal_engine_config_init`):

| Field | Role |
|---|---|
| `api_version` | Must be `ABYSSAL_ENGINE_API_VERSION` (6). |
| `settings` | Resolved INI/CLI settings (`abyssal_engine_settings`). |
| `shaders`, `shader_count` | Array of `abyssal_engine_shader_desc { abyssal_engine_shader_stage stage; const uint32_t* code; size_t size_bytes; const char* entry_point; }` and its length (0 = no shaders, headless only). |
| `pipeline_layout` | `abyssal_engine_pipeline_layout_desc { push_constant_ranges, push_constant_range_count, set_layouts, set_layout_count }` (§8.6); all zero = empty layout. |
| `vertex_input` | `abyssal_engine_vertex_input_desc { bindings, binding_count, attributes, attribute_count }` (§8.7); all zero = no vertex input (`gl_VertexIndex`). |
| `sim_step_ns` | Fixed timestep; 0 = 16 666 667 (60 Hz). |
| `max_steps_per_frame` | Catch-up clamp; 0 = 5. |
| `max_pending_events` | Input queue capacity; 0 = 256. |

`resources_dir` is **removed** (API v2 field). Paths to `.spv` files are a host /
platform concern, not an engine config field.

`abyssal_engine_host` callbacks: `user`, `present`, `log`, `vk_instance_extensions` /
`vk_instance_extension_count`, `vk_create_surface`. There is **no** `read_file`
(removed in API v3). File loading lives in the platform
(`abyssal_platform_glfw_read_file` / `load_shaders`) or, on Android, in the
Android platform via `AAssetManager` → the same descriptions.

### 8.2 Shader descriptions at create

Stages (`abyssal_engine_shader_stage`): `ABYSSAL_SHADER_STAGE_VERTEX`, `_FRAGMENT`,
`_COMPUTE`, `_GEOMETRY`, `_TESSELLATION_CONTROL`, `_TESSELLATION_EVALUATION`
(`ABYSSAL_SHADER_STAGE_COUNT` = 6). All are declared; only VERTEX and FRAGMENT
are supported today.

Validation at `abyssal_engine_create` (and reflected in `query_memory` size = 0
when invalid, except the headless-only rule which needs the host):

* `shader_count == 0` = no shaders, allowed **only** for a headless host
  (`vk_create_surface == NULL`), else `GRAPHICS_SHADER_EXCEPTION`;
* `shaders == NULL` with `shader_count > 0`, or
  `shader_count > ABYSSAL_ENGINE_MAX_SHADERS` (6) → `GRAPHICS_SHADER_EXCEPTION`;
* each description: `stage < ABYSSAL_SHADER_STAGE_COUNT`; `code != NULL`,
  `size_bytes >= 20`, `size_bytes % 4 == 0`, first word == SPIR-V magic
  `0x07230203` (`ABYSSAL_SPIRV_MAGIC`, host byte order); `entry_point` not NULL,
  not empty, shorter than `ABYSSAL_SHADER_ENTRY_POINT_MAX` (64 bytes with the NUL;
  there is **no** default entry point) and declared by an `OpEntryPoint` of the
  module for the execution model of the stage (the engine walks the instruction
  stream once; a malformed stream counts as "not declared") → otherwise
  `GRAPHICS_SHADER_EXCEPTION`;
* a declared stage the engine cannot build yet (COMPUTE, GEOMETRY,
  TESSELLATION_*) → `GRAPHICS_SHADER_STAGE_UNSUPPORTED_EXCEPTION`;
* each stage at most once, and both VERTEX and FRAGMENT present (graphics
  pipeline) → otherwise `GRAPHICS_SHADER_EXCEPTION`. Array order is free.

On success, create **copies** the description array, the SPIR-V words and the
entry point strings into the engine memory block (`query_memory` accounts for
them); every pointer of the copy points into the block. The host may free all
its buffers immediately after create (`abyssal_platform_glfw_free_shaders` on PC,
`android_assets_free_shaders` on Android).

The GPU pipeline (`VkShaderModule`, layout, render pass, pipeline) is built from
those copies at the first `ABYSSAL_EV_SURFACE_CREATED`. A module the driver
rejects fails that frame with `GRAPHICS_SHADER_EXCEPTION` (engine stays usable;
a later surface create can retry).

`GRAPHICS_SHADER_EXCEPTION` (API v3) is the last row of `ENGINE_EXCEPTIONS`
(`core/engine_exceptions.h`). `GRAPHICS_SHADER_STAGE_UNSUPPORTED_EXCEPTION` (API v4)
the pipeline layout codes (API v5) and the vertex input codes (API v6) are in `GRAPHICS_DESCRIPTION_EXCEPTIONS`
(`core/graphics_description_exceptions.h`), aggregated **last**, after
`RESOURCES_EXCEPTIONS`. (The first API v4 build appended the stage code to
`ENGINE_EXCEPTIONS`, which shifted every `RESOURCE_*` code by one; API v5 restores
their API v3 values.)

### 8.3 Graphics pipeline interface contract

The engine still builds **one** fixed pipeline shape (not a material system).
Apps must match this contract; the canonical text is the "INTERFACE CONTRACT of
the graphics pipeline" comment in `engine/src/api/engine.h`. Summary:

* entry points: those given in the shader descriptions;
* pipeline layout: the one the app describes (§8.6);
* vertex input: the one the app describes (§8.7). The engine binds no vertex
  buffer yet: with **no attribute** (empty vertex input, the default) the vertex
  shader uses `gl_VertexIndex` and the engine draws 3 vertices, 1 instance,
  `TRIANGLE_LIST`, once per rendered frame (one triangle); with at least one
  attribute the pipeline is built with that vertex input but **no draw** is
  recorded (the render pass only clears), since reading unbound vertex buffers is
  undefined;
* push constant **values**: when the layout has a range with the VERTEX stage
  covering bytes [0, 8), the engine pushes
  `layout(push_constant) uniform Push { float angle; float aspect; };`
  (`angle` = interpolated sim angle in radians, `aspect` = swapchain width/height)
  before the draw; nothing is pushed otherwise;
* no descriptor set is allocated or bound (only their layouts exist): shaders must
  not statically use a descriptor binding yet;
* one colour attachment (location 0), no depth/stencil, no blending, 1 sample;
* rasterizer: fill, cull back, front face **clockwise**;
* dynamic viewport and scissor = whole swapchain extent.

### 8.4 Typical PC sequence

Typical PC sequence with `libabyssal_platform_glfw`:

1. **Settings**: `abyssal_platform_glfw_load_settings` (defaults < INI < CLI) fills
   `abyssal_engine_settings`; then `abyssal_engine_config_init` and copy settings
   into `abyssal_engine_config` (timestep knobs, ...).
2. **Shaders**: `abyssal_platform_glfw_load_shaders(files, count, shaders)` reads one
   `abyssal_platform_glfw_shader_file { stage, path, entry_point }` per SPIR-V file
   into `abyssal_engine_shader_desc shaders[count]` (paths relative to `<game>/`,
   e.g. `res/shaders/triangle.vert.spv`); then `config.shaders = shaders`,
   `config.shader_count = count`, and `config.pipeline_layout` = the layout of
   those shaders (plain data, e.g. one `{ABYSSAL_SHADER_STAGE_BIT(ABYSSAL_SHADER_STAGE_VERTEX), 0, 8}` range),
   and `config.vertex_input` = their vertex input (plain data; zero = none).
3. **Memory**: `abyssal_engine_query_memory(&config)` (pure: no OS/Vulkan call) →
   host allocates one block → `abyssal_engine_memory { base, size }`.
4. **Create**: `abyssal_engine_create(host, config, memory, &engine)` — CPU state
   only; no Vulkan call, no allocation, no file IO; copies settings strings,
   shader descriptions, pipeline layout and vertex input. Host callbacks (`present`, `log`, `vk_create_surface`,
   instance extensions) are copied by value. Then
   `abyssal_platform_glfw_free_shaders(shaders, count)`.
5. **Loop**: platform `poll_events` → build `abyssal_engine_event[]` →
   `abyssal_engine_frame(engine, now_ns, events, count, &stats)`. The engine
   processes surface lifecycle (`ABYSSAL_EV_SURFACE_*`), quit, input; advances
   the fixed timestep; builds the pipeline on first `SURFACE_CREATED`; renders
   and presents inside the call (Vulkan hosts leave `host.present` NULL).
6. **Teardown**: `abyssal_engine_destroy(engine)` while the native window still
   exists, then `abyssal_platform_glfw_shutdown`, then free the host memory block.

Or, for a self-contained executable: pass
`abyssal_platform_glfw_app { title, shaders, shader_count, pipeline_layout, vertex_input }` (array of
`abyssal_platform_glfw_shader_file` + layout and vertex input descriptions) to `abyssal_platform_glfw_main(argc, argv, &app)`.

GPU enumeration without a window: `abyssal_engine_list_gpus` (engine) or
`abyssal_platform_glfw_print_gpus` (PC `--list-gpus` formatting, section 5).

* A game may link `libabyssal_engine` and `libabyssal_launcher` **in one
  process**: the launcher UI runs first, then the engine runs in the same process.
* Status vocabulary is `AbyssalReturnCode` / `abyssal_engine_status`
  (`RETURN_SUCCESS` and the X-macro tables). Process exit codes 0/1/2 remain an
  app / `abyssal_platform_glfw_main` concern.
* Config keys (section 3) and engine-facing command-line options (section 4) are
  unchanged; PC-only flags are listed under "PC runtime options".

### 8.5 Graphics API: intermediate state (Mission 0003, phases 1-3)

Phase 1 made the shader **description** generic, phase 2 the **pipeline layout**,
phase 3 the **vertex input**; the rest of the pipeline is still fixed by the engine. Remaining limitations, to be
lifted by later phases:

* one graphics pipeline per engine, built at the first surface and rebuilt from
  the copied descriptions when the swapchain format changes;
* push-constant **values** (simulation angle, aspect) and the draw call
  (3 vertices, 1 instance) are produced by the engine, not the app: the only bytes
  ever pushed are the engine's 8 bytes, at offset 0, when a VERTEX range covers
  them; other declared ranges are never filled, so shaders must not statically use
  them yet;
* descriptor set **layouts** exist, but no descriptor pool, no set allocation /
  update and no binding command: shaders must not statically use a binding yet;
* layout limits fixed by the engine: 6 push constant ranges, 128 push bytes,
  4 sets, binding numbers 0..15 (no binding flags, no immutable samplers, no
  dynamic buffers, no combined image sampler, no texel buffer / input attachment);
* vertex input **described** but no vertex buffer (GPU memory, upload) and no
  `vkCmdBindVertexBuffers`: a pipeline with attributes is built but not drawn;
  only the empty vertex input draws (the engine's 3-vertex `gl_VertexIndex` draw);
* vertex input limits fixed by the engine: 16 bindings, 16 locations, 13 formats
  (32-bit float / uint / sint x1-4, 8-bit unorm x4); no 64-bit, 16-bit, packed or
  normalized-signed formats, no attribute divisor (instance rate steps by 1);
* fixed topology / rasterizer / blend / multisample state, one colour attachment
  (the swapchain image);
* COMPUTE, GEOMETRY and TESSELLATION stages are declared but rejected
  (`GRAPHICS_SHADER_STAGE_UNSUPPORTED_EXCEPTION`): no compute pipeline, and the
  geometry/tessellation device features are not enabled;
* SPIR-V checks stop at the header and the `OpEntryPoint` declarations: the
  interface (push constants, descriptor bindings, vertex inputs, outputs) is not
  checked against the described layout and vertex input; a mismatch (e.g. a shader push constant block with no
  matching range: `VUID-VkGraphicsPipelineCreateInfo-layout-07987`) shows up only at
  pipeline creation or as validation-layer errors.

### 8.6 Pipeline layout at create (API v5)

`abyssal_engine_config.pipeline_layout` describes what the shaders read outside
their vertex input. Types (all in `engine.h`, no Vulkan type):

* `abyssal_engine_push_constant_range { stage_flags, offset, size }`;
* `abyssal_engine_descriptor_binding { binding, type, count, stage_flags }`, `type`
  in `ABYSSAL_DESCRIPTOR_UNIFORM_BUFFER`, `_STORAGE_BUFFER`, `_SAMPLED_IMAGE`,
  `_SAMPLER`, `_STORAGE_IMAGE`;
* `abyssal_engine_descriptor_set_layout_desc { bindings, binding_count }` (set n of
  the shaders = `set_layouts[n]`; an empty set is allowed);
* stage masks are built with `ABYSSAL_SHADER_STAGE_BIT(ABYSSAL_SHADER_STAGE_*)`.

Validation at `abyssal_engine_create` (and `query_memory` size = 0), after the shader
set rules, first broken rule reported:

* `push_constant_ranges` / `set_layouts` / `bindings` NULL with a count > 0;
  `push_constant_range_count > ABYSSAL_ENGINE_MAX_PUSH_CONSTANT_RANGES` (6);
  `set_layout_count > ABYSSAL_ENGINE_MAX_DESCRIPTOR_SETS` (4, Vulkan guaranteed
  minimum); `binding_count > ABYSSAL_ENGINE_MAX_SET_BINDINGS` (16)
  → `GRAPHICS_PIPELINE_LAYOUT_EXCEPTION`;
* stage mask 0 or with an undeclared stage bit → `GRAPHICS_PIPELINE_LAYOUT_EXCEPTION`;
  a declared but unsupported stage bit (COMPUTE, GEOMETRY, TESSELLATION_*)
  → `GRAPHICS_SHADER_STAGE_UNSUPPORTED_EXCEPTION`;
* range: offset and size multiples of 4, size > 0, offset + size <=
  `ABYSSAL_ENGINE_MAX_PUSH_CONSTANT_BYTES` (128, Vulkan guaranteed minimum); a stage
  in at most one range (byte ranges of different stages may overlap)
  → `GRAPHICS_PIPELINE_LAYOUT_EXCEPTION`;
* while the engine pushes (a VERTEX range covers [0, 8)), every range overlapping
  [0, 8) must cover it entirely, so that one push naming the stages of those
  ranges is valid → `GRAPHICS_PIPELINE_LAYOUT_EXCEPTION` otherwise;
* binding: number < 16 and unique in its set, known type, count >= 1
  → `GRAPHICS_PIPELINE_LAYOUT_EXCEPTION`.

On success create **copies** the ranges, the set layouts and their bindings into the
engine block (`query_memory` accounts for them); the host may free its arrays right
after create. At the first `ABYSSAL_EV_SURFACE_CREATED` the engine checks the
descriptor counts against the picked GPU (per stage and type, resources per stage
with the colour attachment counted for the fragment stage, per layout and type:
`maxPerStageDescriptor*`, `maxPerStageResources`, `maxDescriptorSet*`), then creates
one `VkDescriptorSetLayout` per set and the `VkPipelineLayout` (device level, kept
until destroy; destroyed after the pipeline). Over a limit → that frame fails with
`GRAPHICS_PIPELINE_LAYOUT_LIMIT_EXCEPTION` (engine stays usable).

Push at record time: the engine's 8 bytes (`angle`, `aspect`), at offset 0, with the
stage flags = union of the stage masks of the ranges overlapping [0, 8) (exactly what
`vkCmdPushConstants` requires), only when a VERTEX range covers [0, 8).

Typical app layout (apps 00/01, the platform demo, the Android bridge):
`{ ABYSSAL_SHADER_STAGE_BIT(ABYSSAL_SHADER_STAGE_VERTEX), 0, 8 }`, no set. An empty
layout is valid, but then the engine pushes nothing and a shader that reads push
constants is invalid Vulkan usage (validation layer error, not detected by the
engine).

### 8.7 Vertex input at create (API v6)

`abyssal_engine_config.vertex_input` describes how the vertex shader inputs are read
from vertex buffers; the app defines its own vertex structure (positions, normals,
UVs, colours, per-instance data...), the engine knows none. Types (all in
`engine.h`, no Vulkan type):

* `abyssal_engine_vertex_binding_desc { binding, stride, input_rate }`, `input_rate`
  in `ABYSSAL_VERTEX_INPUT_RATE_VERTEX`, `_INSTANCE`;
* `abyssal_engine_vertex_attribute_desc { location, binding, format, offset }`
  (GLSL `layout(location = l) in ...`);
* `abyssal_engine_vertex_format`: `ABYSSAL_VERTEX_FORMAT_FLOAT32`, `_FLOAT32X2`,
  `_FLOAT32X3`, `_FLOAT32X4` (float / vec2-4), `_UINT32` .. `_UINT32X4` (uint /
  uvec2-4), `_SINT32` .. `_SINT32X4` (int / ivec2-4), `_UNORM8X4` (vec4 in [0, 1],
  e.g. an RGBA colour). Sizes 4, 8, 12, 16 bytes (`_UNORM8X4`: 4). Vulkan requires
  vertex buffer support of all of them on every device (`VK_FORMAT_R32*_SFLOAT /
  _UINT / _SINT`, `VK_FORMAT_R8G8B8A8_UNORM`), so no device format query is needed.

Validation at `abyssal_engine_create` (and `query_memory` size = 0), after the
pipeline layout rules, first broken rule reported, all
→ `GRAPHICS_VERTEX_INPUT_EXCEPTION`:

* `bindings` / `attributes` NULL with a count > 0;
* `binding_count > ABYSSAL_ENGINE_MAX_VERTEX_BINDINGS` (16); binding number >= 16;
  binding number twice; unknown input rate;
* `attribute_count > ABYSSAL_ENGINE_MAX_VERTEX_ATTRIBUTES` (16); location >= 16;
  location twice; unknown format; `binding` not one of the declared bindings
  (attributes without bindings are rejected); `offset` + format size > `stride` of
  its binding (computed without overflow).

A binding no attribute reads is accepted. Bindings are checked before attributes.
16 is the `maxVertexInputBindings` / `maxVertexInputAttributes` every Vulkan device
supports.

On success create **copies** the bindings and the attributes into the engine block
(`query_memory` accounts for them); the host may free its arrays right after create.
At the first `ABYSSAL_EV_SURFACE_CREATED` (device creation, right after the pipeline
layout) the engine checks strides against `maxVertexInputBindingStride`, offsets
against `maxVertexInputAttributeOffset`, binding numbers / locations against
`maxVertexInputBindings` / `maxVertexInputAttributes` (only a non-conformant driver
can fail these two). Over a limit → that frame fails with
`GRAPHICS_VERTEX_INPUT_LIMIT_EXCEPTION` (device step code 25; engine stays usable).
The pipeline (built and rebuilt from the copy) gets the translated
`VkPipelineVertexInputStateCreateInfo` (`rendering/vulkan/vulkan_vertex_input.c`,
pure translation into fixed arrays, tested without GPU by test 024).

Matching the vertex shader inputs (locations, GLSL types) is the app's
responsibility: the engine does not read the SPIR-V interface. With `--debug` the
validation layer reports a shader input with no attribute
(`VUID-VkGraphicsPipelineCreateInfo-Input-07904`) or a type mismatch; an attribute
the shader does not consume is valid Vulkan.

Apps 00/01, the platform demo and the Android bridge leave `vertex_input` zero:
their vertex shader uses `gl_VertexIndex`.

Public API and build/install instructions: see the
[README](../README.md#library-libabyssal_engine).
