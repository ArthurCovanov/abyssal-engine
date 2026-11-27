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
> bibliothèque (section 8) : API frame (`create` / `frame` / `destroy`), API
> version 9 (allocateur hôte au lieu du bloc mémoire, pipelines alloués à la
> demande avec poignées 64 bits, Vulkan 1.1 minimum).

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
and loads the application's SPIR-V into the shader descriptions of a graphics
pipeline description (`abyssal_engine_config.graphics_pipeline.shaders`, see section 8). The engine does **not** ship game resources and does **no file IO**:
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
loop, no clock, **no file IO**. The host supplies settings, a **graphics pipeline
description** (§8.9: shader descriptions = stage + SPIR-V + entry point, the
**pipeline layout** of those shaders = push constant ranges + descriptor set layouts,
their **vertex input** = vertex buffer bindings + vertex attributes, the **pipeline
states** = topology, rasterization, depth test, blending, multisampling, and the
colour **attachments**), memory and one `abyssal_engine_frame` call per displayed
frame; it may create more pipelines at run time.

**API version:** `ABYSSAL_ENGINE_API_VERSION` is **9**. History: 3 removed
`resources_dir` / `host.read_file` and added app-supplied SPIR-V (engine owns the
pipeline); 4 replaced the fixed `abyssal_engine_shaders { vertex, fragment }`
struct by an array of generic `abyssal_engine_shader_desc`; 5 added
`abyssal_engine_config.pipeline_layout` (the layout is no longer fixed by the engine);
6 added `abyssal_engine_config.vertex_input` (the app describes its own vertex layout);
7 added `abyssal_engine_config.pipeline_state` (topology, rasterization, depth, blending,
multisampling are no longer fixed by the engine); 8 grouped the v4-v7 fields
(`shaders`, `shader_count`, `pipeline_layout`, `vertex_input`, `pipeline_state`) into
`abyssal_engine_config.graphics_pipeline` (`abyssal_engine_graphics_pipeline_desc`, with
colour attachments) and added `max_graphics_pipelines`, `graphics_pipeline_bytes` and
the pipeline create/destroy API (§8.9); 9 replaced the host memory block by a host
allocator (`abyssal_engine_config.allocator`; `abyssal_engine_query_memory`,
`abyssal_engine_memory` and the `memory` argument of create removed), allocates run-time
pipelines on demand (`max_graphics_pipelines`, `graphics_pipeline_bytes`,
`abyssal_engine_graphics_pipeline_size` and the count limits removed), widened pipeline
handles to 64 bits and made Vulkan 1.1 the minimum (`GRAPHICS_VULKAN_VERSION_EXCEPTION`, §8.10).
`abyssal_engine_config.api_version` must match (checked first by create).

### 8.1 Config and host fields (API v9)

`abyssal_engine_config` (after `abyssal_engine_config_init`):

| Field | Role |
|---|---|
| `api_version` | Must be `ABYSSAL_ENGINE_API_VERSION` (9). |
| `settings` | Resolved INI/CLI settings (`abyssal_engine_settings`). |
| `graphics_pipeline` | `abyssal_engine_graphics_pipeline_desc` (§8.9), the pipeline the engine draws: `shaders`, `shader_count` (array of `abyssal_engine_shader_desc { abyssal_engine_shader_stage stage; const uint32_t* code; size_t size_bytes; const char* entry_point; }`, 0 = no shaders, headless only), `layout` (§8.6; zero = empty), `vertex_input` (§8.7; zero = none, `gl_VertexIndex`), `state` (§8.8; zero = default states), `attachments` (§8.9; zero = one swapchain colour attachment). |
| `allocator` | Host allocator `{ user, allocate(user, size, alignment), release(user, pointer, size, alignment) }` (§8.11); all zero = engine default (C library, aligned). |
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

Validation of `graphics_pipeline.shaders` at `abyssal_engine_create` (before anything
is allocated), and of the shaders of every pipeline given to `abyssal_engine_create_graphics_pipeline`
(where `shader_count == 0` is always refused):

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
entry point strings into the engine central state (one allocation from the host
allocator, sized for them); every pointer of the copy points into it. The host may free all
its buffers immediately after create (`abyssal_platform_glfw_free_shaders` on PC,
`android_assets_free_shaders` on Android).

The GPU pipeline (`VkShaderModule`, layout, render pass, pipeline) is built from
those copies at the first `ABYSSAL_EV_SURFACE_CREATED` (run-time pipelines: §8.9). A module the driver
rejects fails that frame with `GRAPHICS_SHADER_EXCEPTION` (engine stays usable;
a later surface create can retry).

`GRAPHICS_SHADER_EXCEPTION` (API v3) is the last row of `ENGINE_EXCEPTIONS`
(`core/engine_exceptions.h`). `GRAPHICS_SHADER_STAGE_UNSUPPORTED_EXCEPTION` (API v4)
the pipeline layout codes (API v5), the vertex input codes (API v6), the pipeline state codes (API v7) and the pipeline codes
(API v8: `GRAPHICS_PIPELINE_ATTACHMENT_EXCEPTION`, `_CAPACITY_EXCEPTION`, `_HANDLE_EXCEPTION`) are in `GRAPHICS_DESCRIPTION_EXCEPTIONS`
(`core/graphics_description_exceptions.h`), aggregated **last**, after
`RESOURCES_EXCEPTIONS`. (The first API v4 build appended the stage code to
`ENGINE_EXCEPTIONS`, which shifted every `RESOURCE_*` code by one; API v5 restores
their API v3 values.)

### 8.3 Graphics pipeline interface contract

The engine draws **one** pipeline, `config.graphics_pipeline` (not a material system;
run-time pipelines of §8.9 are built but not drawn yet). Its shaders must match this contract; the canonical text is the "INTERFACE CONTRACT of
the graphics pipeline" comment in `engine/src/api/engine.h`. Summary:

* entry points: those given in the shader descriptions;
* pipeline layout: the one the app describes (§8.6);
* vertex input: the one the app describes (§8.7). The engine binds no vertex
  buffer yet: with **no attribute** (empty vertex input, the default) the vertex
  shader uses `gl_VertexIndex` and the engine draws 3 vertices, 1 instance,
  once per rendered frame (one triangle with the default topology); with at least one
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
* one colour attachment (location 0) in the swapchain format, cleared with the
  simulation clear colour, no depth/stencil attachment, 1 sample;
* topology, rasterization, depth test, blending, multisampling: the states the app
  describes (§8.8; all zero = triangle list, fill, cull back, front face
  **clockwise**, no depth test, no blending, 1 sample);
* dynamic viewport and scissor = whole swapchain extent.

### 8.4 Typical PC sequence

Typical PC sequence with `libabyssal_platform_glfw`:

1. **Settings**: `abyssal_platform_glfw_load_settings` (defaults < INI < CLI) fills
   `abyssal_engine_settings`; then `abyssal_engine_config_init` and copy settings
   into `abyssal_engine_config` (timestep knobs, ...).
2. **Shaders**: `abyssal_platform_glfw_load_shaders(files, count, shaders)` reads one
   `abyssal_platform_glfw_shader_file { stage, path, entry_point }` per SPIR-V file
   into `abyssal_engine_shader_desc shaders[count]` (paths relative to `<game>/`,
   e.g. `res/shaders/triangle.vert.spv`); then `config.graphics_pipeline.shaders = shaders`,
   `.shader_count = count`, `.layout` = the layout of those shaders (plain data, e.g.
   one `{ABYSSAL_SHADER_STAGE_BIT(ABYSSAL_SHADER_STAGE_VERTEX), 0, 8}` range),
   `.vertex_input` (plain data; zero = none), `.state` (zero = defaults) and
   `.attachments` (zero = one swapchain colour attachment).
3. **Memory**: nothing to do with the default allocator (`config.allocator` zero);
   a host that owns its memory sets `config.allocator` (§8.11).
4. **Create**: `abyssal_engine_create(host, config, &engine)` — CPU state
   only; no Vulkan call, no file IO; ONE allocation (the central state) holding the
   copies of the settings strings and of the graphics pipeline description. Host callbacks (`present`, `log`, `vk_create_surface`,
   instance extensions) are copied by value. Then
   `abyssal_platform_glfw_free_shaders(shaders, count)`.
5. **Loop**: platform `poll_events` → build `abyssal_engine_event[]` →
   `abyssal_engine_frame(engine, now_ns, events, count, &stats)`. The engine
   processes surface lifecycle (`ABYSSAL_EV_SURFACE_*`), quit, input; advances
   the fixed timestep; builds the pipeline on first `SURFACE_CREATED`; renders
   and presents inside the call (Vulkan hosts leave `host.present` NULL).
6. **Teardown**: `abyssal_engine_destroy(engine)` while the native window still
   exists (it releases every engine allocation), then `abyssal_platform_glfw_shutdown`.

Or, for a self-contained executable: pass
`abyssal_platform_glfw_app { title, shaders, shader_count, pipeline }` (array of
`abyssal_platform_glfw_shader_file` + the pipeline description, whose `shaders` /
`shader_count` stay zero: the platform fills them from the files) to
`abyssal_platform_glfw_main(argc, argv, &app)`.

GPU enumeration without a window: `abyssal_engine_list_gpus` (engine) or
`abyssal_platform_glfw_print_gpus` (PC `--list-gpus` formatting, section 5).

* A game may link `libabyssal_engine` and `libabyssal_launcher` **in one
  process**: the launcher UI runs first, then the engine runs in the same process.
* Status vocabulary is `AbyssalReturnCode` / `abyssal_engine_status`
  (`RETURN_SUCCESS` and the X-macro tables). Process exit codes 0/1/2 remain an
  app / `abyssal_platform_glfw_main` concern.
* Config keys (section 3) and engine-facing command-line options (section 4) are
  unchanged; PC-only flags are listed under "PC runtime options".

### 8.5 Graphics API: intermediate state (Mission 0003, phases 1-5)

Phase 1 made the shader **description** generic, phase 2 the **pipeline layout**,
phase 3 the **vertex input**, phase 4 the **pipeline states**, phase 5 grouped them in
one **graphics pipeline description** with a create/destroy API; the draw and the
attachments are still fixed by the engine. Remaining limitations, to be lifted by
later phases:

* the engine draws one pipeline, `config.graphics_pipeline`; pipelines created with
  `abyssal_engine_create_graphics_pipeline` are built (and rebuilt) but never bound
  or drawn: no draw-command API and no per-frame app callback (phase 6);
  `abyssal_platform_glfw_main` cannot create them;
* run-time pipeline capacity and per-pipeline bytes are fixed at create (no growth);
  a run-time pipeline whose later build fails (next swapchain, rebuild) is reported
  once by `abyssal_engine_frame` and stays unbuilt until destroyed; the status does
  not name the handle (the log line does) and there is no per-pipeline status query
  (§8.9);
* a slot whose handle generation is exhausted (65 535 destroys) is retired: the
  capacity shrinks by one rather than letting a stale handle become valid (§8.9);
* the only colour format is the swapchain format, one colour attachment, no
  render-target description (phase 8);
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
* one colour attachment (the swapchain image), no depth/stencil attachment, 1 sample:
  polygon modes LINE/POINT, depth test and sample counts above 1 are declared but
  rejected (`GRAPHICS_PIPELINE_STATE_UNSUPPORTED_EXCEPTION`, §8.8); no stencil state,
  depth bias, blend constants, logic operation or wide lines;
* COMPUTE, GEOMETRY and TESSELLATION stages are declared but rejected
  (`GRAPHICS_SHADER_STAGE_UNSUPPORTED_EXCEPTION`): no compute pipeline, and the
  geometry/tessellation device features are not enabled;
* SPIR-V checks stop at the header and the `OpEntryPoint` declarations: the
  interface (push constants, descriptor bindings, vertex inputs, outputs) is not
  checked against the described layout and vertex input; a mismatch (e.g. a shader push constant block with no
  matching range: `VUID-VkGraphicsPipelineCreateInfo-layout-07987`) shows up only at
  pipeline creation or as validation-layer errors.

### 8.6 Pipeline layout at create (API v5)

`abyssal_engine_graphics_pipeline_desc.layout` (`config.graphics_pipeline.layout` for
the drawn pipeline) describes what the shaders read outside their vertex input. Types (all in `engine.h`, no Vulkan type):

* `abyssal_engine_push_constant_range { stage_flags, offset, size }`;
* `abyssal_engine_descriptor_binding { binding, type, count, stage_flags }`, `type`
  in `ABYSSAL_DESCRIPTOR_UNIFORM_BUFFER`, `_STORAGE_BUFFER`, `_SAMPLED_IMAGE`,
  `_SAMPLER`, `_STORAGE_IMAGE`;
* `abyssal_engine_descriptor_set_layout_desc { bindings, binding_count }` (set n of
  the shaders = `set_layouts[n]`; an empty set is allowed);
* stage masks are built with `ABYSSAL_SHADER_STAGE_BIT(ABYSSAL_SHADER_STAGE_*)`.

Validation (`abyssal_engine_create` and
`abyssal_engine_create_graphics_pipeline`), after the shader set rules, first broken
rule reported:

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

On success the engine **copies** the ranges, the set layouts and their bindings into
the engine block with the pipeline description (§8.9); the host may free its arrays
right after the call. When the pipeline is built (first `ABYSSAL_EV_SURFACE_CREATED`
for the drawn pipeline) the engine checks the
descriptor counts against the picked GPU (per stage and type, resources per stage
with the colour attachment counted for the fragment stage, per layout and type:
`maxPerStageDescriptor*`, `maxPerStageResources`, `maxDescriptorSet*`), then creates
one `VkDescriptorSetLayout` per set and the `VkPipelineLayout` of that pipeline
(destroyed after its pipeline, rebuilt with it). Over a limit → the build fails with
`GRAPHICS_PIPELINE_LAYOUT_LIMIT_EXCEPTION` (that frame, or the
`create_graphics_pipeline` call; engine stays usable).

Push at record time: the engine's 8 bytes (`angle`, `aspect`), at offset 0, with the
stage flags = union of the stage masks of the ranges overlapping [0, 8) (exactly what
`vkCmdPushConstants` requires), only when a VERTEX range covers [0, 8).

Typical app layout (apps 00/01, the platform demo, the Android bridge):
`{ ABYSSAL_SHADER_STAGE_BIT(ABYSSAL_SHADER_STAGE_VERTEX), 0, 8 }`, no set. An empty
layout is valid, but then the engine pushes nothing and a shader that reads push
constants is invalid Vulkan usage (validation layer error, not detected by the
engine).

### 8.7 Vertex input at create (API v6)

`abyssal_engine_graphics_pipeline_desc.vertex_input` describes how the vertex shader inputs are read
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

Validation (create and `create_graphics_pipeline`), after the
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

On success the engine **copies** the bindings and the attributes with the pipeline
description; the host may free its arrays right after the call. When the pipeline is
built (before its layout) the engine checks strides against `maxVertexInputBindingStride`, offsets
against `maxVertexInputAttributeOffset`, binding numbers / locations against
`maxVertexInputBindings` / `maxVertexInputAttributes` (only a non-conformant driver
can fail these two). Over a limit → the build fails with
`GRAPHICS_VERTEX_INPUT_LIMIT_EXCEPTION` (step code 25; engine stays usable).
The pipeline (built and rebuilt from the copy) gets the translated
`VkPipelineVertexInputStateCreateInfo` (`rendering/vulkan/vulkan_vertex_input.c`,
pure translation into fixed arrays, tested without GPU by test 024).

Matching the vertex shader inputs (locations, GLSL types) is the app's
responsibility: the engine does not read the SPIR-V interface. With `--debug` the
validation layer reports a shader input with no attribute
(`VUID-VkGraphicsPipelineCreateInfo-Input-07904`) or a type mismatch; an attribute
the shader does not consume is valid Vulkan.

Apps 00/01, the platform demo and the Android bridge leave `graphics_pipeline.vertex_input` zero:
their vertex shader uses `gl_VertexIndex`.

### 8.8 Pipeline states at create (API v7)

`abyssal_engine_graphics_pipeline_desc.state` (`abyssal_engine_pipeline_state_desc`) describes
the fixed-function states of a graphics pipeline. Types (all in `engine.h`, no Vulkan
type); every enum has its **default as value 0**, so an all-zero description
(`config_init`) reproduces the API v6 pipeline exactly:

| Member | Values (default first) | Vulkan |
|---|---|---|
| `topology` | `ABYSSAL_PRIMITIVE_TOPOLOGY_TRIANGLE_LIST`, `_TRIANGLE_STRIP`, `_LINE_LIST`, `_LINE_STRIP`, `_POINT_LIST` | `VkPrimitiveTopology`, no primitive restart |
| `rasterization.polygon_mode` | `ABYSSAL_POLYGON_MODE_FILL`, `_LINE`, `_POINT` | `VkPolygonMode` |
| `rasterization.cull_mode` | `ABYSSAL_CULL_MODE_BACK`, `_NONE`, `_FRONT`, `_FRONT_AND_BACK` | `VkCullModeFlags` |
| `rasterization.front_face` | `ABYSSAL_FRONT_FACE_CLOCKWISE`, `_COUNTER_CLOCKWISE` (framebuffer space, Y down) | `VkFrontFace` |
| `rasterization.rasterizer_discard` | 0 = rasterize, 1 = discard before rasterization (rejected, see below) | `rasterizerDiscardEnable` |
| `depth.test_enable`, `depth.write_enable` | 0, 1 | `depthTestEnable`, `depthWriteEnable` |
| `depth.compare_op` | `ABYSSAL_COMPARE_OP_LESS`, `_LESS_OR_EQUAL`, `_EQUAL`, `_GREATER`, `_GREATER_OR_EQUAL`, `_NOT_EQUAL`, `_ALWAYS`, `_NEVER` | `VkCompareOp` |
| `color_blend_attachments`, `color_blend_attachment_count` | 0 = default state for every colour attachment (no blending, RGBA written); else one `abyssal_engine_color_blend_attachment_state` per colour attachment | `VkPipelineColorBlendAttachmentState[]` |
| `multisample.sample_count` | 0 or 1 = one sample | `rasterizationSamples` |

`abyssal_engine_color_blend_attachment_state { blend_enable, src_color_factor,
dst_color_factor, color_op, src_alpha_factor, dst_alpha_factor, alpha_op,
color_write_mask }`: factors `ABYSSAL_BLEND_FACTOR_ZERO`, `_ONE`, `_SRC_COLOR`,
`_ONE_MINUS_SRC_COLOR`, `_DST_COLOR`, `_ONE_MINUS_DST_COLOR`, `_SRC_ALPHA`,
`_ONE_MINUS_SRC_ALPHA`, `_DST_ALPHA`, `_ONE_MINUS_DST_ALPHA`, `_SRC_ALPHA_SATURATE`;
operations `ABYSSAL_BLEND_OP_ADD`, `_SUBTRACT`, `_REVERSE_SUBTRACT`, `_MIN`, `_MAX`;
mask bits `ABYSSAL_COLOR_WRITE_R/G/B/A` (`_ALL` = 0xF, equal to the Vulkan component
bits). An **explicit** state counts as given: `color_write_mask` 0 writes nothing (the
"all channels" default only applies to an empty array).

Fixed by the engine (not described): line width 1, no depth clamp, no depth bias, no
primitive restart, no sample shading / alpha-to-coverage, no logic operation, blend
constants 0, no stencil test, one dynamic viewport and one dynamic scissor covering the
swapchain extent.

Validation (create and `create_graphics_pipeline`), after the vertex
input and attachment rules, first broken rule reported, in this order: topology; polygon mode, cull
mode, front face, `rasterizer_discard` (0 or 1); depth flags (0 or 1), write without
test, compare op; blend array (NULL with a count, count neither 0 nor the number of
colour attachments of the pipeline, today 1), each state (`blend_enable` 0 or 1, factors, operations, mask
bits above `ABYSSAL_COLOR_WRITE_ALL`); sample count (0, 1, 2, 4, 8, 16, 32 or 64).
Invalid → `GRAPHICS_PIPELINE_STATE_EXCEPTION`.

**Declared but rejected** → `GRAPHICS_PIPELINE_STATE_UNSUPPORTED_EXCEPTION` (reported at
its place in the order above):

* `ABYSSAL_POLYGON_MODE_LINE` / `_POINT`: need the `fillModeNonSolid` device feature,
  which the engine does not enable;
* `rasterization.rasterizer_discard = 1`: a pipeline that discards its primitives has
  no fragment shader state, so its stages must not contain a FRAGMENT shader
  (`VUID-VkGraphicsPipelineCreateInfo-pStages-06894`, seen with `--debug`), while the
  shader set rule requires one. Lifting it needs a fragment-less pipeline (and a use
  for one: vertex-stage side effects need descriptors, phase 7);
* `depth.test_enable = 1` (hence any depth write): a depth test needs a **depth
  attachment**, and the render pass has none until attachments are described
  (Mission 0003 phase 8). The depth state is still translated and passed to Vulkan
  (`pDepthStencilState`), which ignores it without a depth attachment;
* `multisample.sample_count` 2..64: the only colour attachment is the 1-sample
  swapchain image (multisampled attachments + resolve: phase 8).

No GPU limit is involved (every accepted state is core Vulkan without device feature).
On success the engine **copies** the blend array with the pipeline description; the translation into `VkPipeline*StateCreateInfo`
(`rendering/vulkan/vulkan_pipeline_state.c`, pure, tested without GPU by test 026)
happens each time the pipeline is (re)built.

Shader-side responsibilities (not checked by the engine): with
`ABYSSAL_PRIMITIVE_TOPOLOGY_POINT_LIST` the vertex shader must write `gl_PointSize`
(the validation layer reports it with `--debug`); with the engine's 3-vertex draw a
line list draws one line, a line strip two, a triangle strip one triangle.

Apps 00/01, the platform demo and the Android bridge leave `graphics_pipeline.state` zero.

### 8.9 Graphics pipelines (API v8)

API v8 groups everything a graphics pipeline is built from in **one** description,
`abyssal_engine_graphics_pipeline_desc`:

| Member | Type | All zero |
|---|---|---|
| `shaders`, `shader_count` | shader descriptions (§8.2) | no shaders (headless config only) |
| `layout` | `abyssal_engine_pipeline_layout_desc` (§8.6) | empty layout |
| `vertex_input` | `abyssal_engine_vertex_input_desc` (§8.7) | no vertex input (`gl_VertexIndex`) |
| `state` | `abyssal_engine_pipeline_state_desc` (§8.8) | default states |
| `attachments` | `abyssal_engine_pipeline_attachments_desc { color_formats, color_attachment_count }` | one `ABYSSAL_COLOR_FORMAT_SWAPCHAIN` colour attachment |

`attachments` is the render-pass compatibility information. Today the swapchain image
is the only render target, so the only format is `ABYSSAL_COLOR_FORMAT_SWAPCHAIN`
(= whatever surface format the engine picked, 0) and at most
`ABYSSAL_ENGINE_MAX_COLOR_ATTACHMENTS` (1) colour attachment; no depth/stencil
attachment, 1 sample. Rules (→ `GRAPHICS_PIPELINE_ATTACHMENT_EXCEPTION`):
`color_formats` not NULL when the count is > 0, count <= 1, known format.

**One validation order for every pipeline** (`rendering/description/graphics_pipeline_description.c`),
first broken rule reported: shader set (§8.2) → layout (§8.6) → vertex input (§8.7) →
attachments → states (§8.8; an explicit blend array has one state per colour
attachment of the pipeline). GPU limits (§8.6, §8.7) are checked when the pipeline is
built.

**Two ways to get a pipeline, one build path.**

* `abyssal_engine_config.graphics_pipeline` is the pipeline the engine **draws** each
  frame (the interface contract of §8.3 applies to it). It is copied at create at its
  exact size and is "a pipeline created from a description" like the others: same
  validation, same copy, same Vulkan build code
  (`rendering/vulkan/vulkan_graphics_pipeline.c`).
* `abyssal_engine_create_graphics_pipeline(engine, &desc, &handle)` creates more
  pipelines at run time; `abyssal_engine_destroy_graphics_pipeline(engine, handle)`
  destroys one. They are **built but not drawn**: there is no draw-command API yet
  (Mission 0003 phase 6).

**Memory model (API v9: allocated on demand, never on the frame path).** Run-time
pipelines live in a pool of slots grown by blocks (`pool_chunk_slots` slots per block,
an internal tunable default, 64); blocks never move (no reallocate) and are released at
destroy. Each pipeline also gets ONE allocation of the exact size of its deep copy
(SPIR-V words, entry points and every array), so the host may free its buffers as soon
as `create_graphics_pipeline` returns. There is no count or size limit other than
memory: an allocator failure returns `MEMORY_ALLOCATION_EXCEPTION` and keeps nothing.
The Vulkan objects (`VkPipelineLayout`, set layouts, `VkPipeline`) are driver objects;
`VkShaderModule`s live only during a build. Nothing is allocated on the frame path
(`check_frame_alloc.sh`, test 016).

**Handles.** `abyssal_engine_graphics_pipeline { uint64_t id }`: slot index (low 32
bits) + generation (high 32 bits, starting at 1), id 0 never valid. Destroying a
pipeline bumps the generation of its slot, so a stale handle (destroyed, or slot
reused) is refused with `GRAPHICS_PIPELINE_HANDLE_EXCEPTION`; the drawn pipeline
(`config.graphics_pipeline`) has no handle and cannot be destroyed. Freed slots are
reused first-in first-out (never-used slots of a block come first). A handle value is
never given twice: a slot destroyed at generation 2^32 - 1 is **retired** (never reused)
instead of wrapping. A failed create gives no handle and does not spend a generation.

**create_graphics_pipeline**: arguments (`NULL_POINTER_EXCEPTION`, `ENGINE_STATE_EXCEPTION`
for a destroyed state still readable), description rules in the order above
(`shader_count` 0 → `GRAPHICS_SHADER_EXCEPTION`; checked before any allocation),
`MEMORY_ALLOCATION_EXCEPTION` (a block of slots or the copy), then:

* render pass exists (a surface has been created): the pipeline is built **at once**;
  a driver/GPU-limit failure returns `GRAPHICS_SHADER_EXCEPTION` /
  `GRAPHICS_PIPELINE_LAYOUT_LIMIT_EXCEPTION` / `GRAPHICS_VERTEX_INPUT_LIMIT_EXCEPTION` /
  `GRAPHICS_INIT_EXCEPTION` and nothing is kept (slot freed, `*out` = { 0 });
* no device or render pass yet (before the first `SURFACE_CREATED`, headless host): the
  description is registered, `RETURN_SUCCESS` and a handle are returned, and the
  pipeline is built with the next swapchain.

**Later build failure** (the deferred build above, or a rebuild after a format or device
change) of a run-time pipeline: it never takes the surface, the swapchain or the other
pipelines down. The `abyssal_engine_frame` during which the build failed returns its
status **once** (`GRAPHICS_SHADER_EXCEPTION` / `GRAPHICS_PIPELINE_LAYOUT_LIMIT_EXCEPTION` /
`GRAPHICS_VERTEX_INPUT_LIMIT_EXCEPTION` / `GRAPHICS_INIT_EXCEPTION`, also in
`abyssal_engine_last_error`; the error log names the handle); that frame is rendered and
the next frames return `RETURN_SUCCESS`. The pipeline stays unbuilt and is never retried
(a later swapchain or format change skips it) until the app destroys it with its handle,
which needs no surface event. A failure of the **drawn** pipeline (`config.graphics_pipeline`)
is different: no frame can be drawn without it, so the swapchain creation fails (the
first `SURFACE_CREATED` returns the status and drops the surface; a failed rebuild
inside a frame or a resize returns the status and drops the swapchain until the next
non-zero resize or `SURFACE_CREATED`).

**destroy_graphics_pipeline**: waits until the device is idle (in-flight command
buffers), destroys the `VkPipeline`, then its pipeline layout and set layouts, then
releases the copy and frees the slot (never allocates). Not on the frame path.
Pipelines still alive at `abyssal_engine_destroy` are destroyed with the device and
reported as leaks (one `ABYSSAL_LOG_WARNING` line per handle).

**Lifetimes and rebuilds** (evaluated for Phase 5, see `rendering/renderer.h`):

* the render pass depends only on the swapchain format; every pipeline is compatible
  with it (`ABYSSAL_COLOR_FORMAT_SWAPCHAIN`). A swapchain rebuilt with the **same**
  format (resize, surface destroyed/created, `--surface-cycle`) keeps the render pass
  and every pipeline: nothing to rebuild;
* swapchain **format change**: every pipeline (drawn and run-time), then the render
  pass, are destroyed and rebuilt from their copies before the next frame; handles
  stay valid. Pipeline layouts are rebuilt with their pipeline (they do not depend on
  the format, but keeping one build path is simpler and it is not a frame-path cost);
* device recreation (GPU change, device-level failure): same, after the new device;
* destruction order: pipeline before its layout and set layouts, all pipelines before
  the render pass, everything before the device.

Because rebuilds use the engine's copies, the application never has to re-create its
pipelines after a surface or format change; the cost is one deep copy per pipeline in
the block. A future render-target description (Mission 0003 phase 8) will add formats
other than `SWAPCHAIN` and non-swapchain render passes; the per-pipeline attachment
description is where that compatibility information will live.

Apps 00/01, the platform demo and the Android bridge describe their drawn pipeline in
`config.graphics_pipeline` (shaders + one VERTEX push range [0, 8), everything else
zero), create no run-time pipeline and use the default host allocator.
`abyssal_platform_glfw_main` has no hook to create one (no per-frame app callback
before phase 6); hosts that drive the engine themselves can.

### 8.10 Vulkan version (API v9)

Vulkan **1.1** is the minimum (user decision, DESIGN-0003 A.6). At the first
`SURFACE_CREATED` the instance asks for `apiVersion` = min(loader version, 1.1)
(`vkEnumerateInstanceVersion`; a loader without it is 1.0); a loader below 1.1 fails
with `GRAPHICS_VULKAN_VERSION_EXCEPTION` before any instance is created. A GPU whose
effective version min(instance, device `apiVersion`) is below 1.1 is never selected
(a configured one falls back to the default GPU with a warning); when no GPU reaches 1.1,
the frame returns `GRAPHICS_VULKAN_VERSION_EXCEPTION`. Patch numbers never matter. The engine asks for
1.1 even when the loader and the GPU offer more: a higher version is requested only by
the step that adds a code path needing it. Android declares the same minimum in its
manifest (`android.hardware.vulkan.version` `0x00401000`).

### 8.11 Host allocator (API v9)

Every host byte the engine owns goes through `config.allocator` (copied at create):
the central state (ONE allocation by `abyssal_engine_create`: engine struct, renderer
state, simulation, extracts, input queue, settings strings, copy of
`config.graphics_pipeline`), the blocks of the pipeline pool and each pipeline copy.

* `allocate` and `release` both NULL (`abyssal_engine_config_init`) = the engine
  default: C library, aligned (over-aligned requests are served by over-allocation).
  Exactly one of them set → `INVALID_PARAMETER_EXCEPTION`.
* `allocate(user, size, alignment)` returns `size` bytes aligned on `alignment` (a
  power of two, today `_Alignof(max_align_t)`), or NULL: the engine call then fails with
  `MEMORY_ALLOCATION_EXCEPTION` and keeps nothing.
* `release(user, pointer, size, alignment)` receives the size and alignment given to
  `allocate` (an arena or a counter needs no header); never called with NULL.
* Called only from engine functions, on the engine thread, on creation / destruction
  paths: never during a steady-state frame. Every allocation is released when
  `abyssal_engine_destroy` returns (the central state last); the engine pointer is then
  invalid like a freed pointer.
* The engine counts its bytes per category (host, GPU, staging, audio: current, peak,
  failures); in API v9 every request is accepted (no budget yet). A category not back
  to 0 at destroy is reported with a `ABYSSAL_LOG_WARNING` line.

Public API and build/install instructions: see the
[README](../README.md#library-libabyssal_engine).
