# Abyssal Engine - external contract

This document is the single schema shared by the engine (PC demo
`platform/glfw/bin/main.exe` via `abyssal_platform_glfw_run_app`, or any game
linking `libabyssal_engine`) and any external tool that drives it (the
standalone launcher, scripts, CI). The shared surface is the file, the command
line and the `--list-gpus` output described here. A tool that follows this
document can start, configure and query the engine. The optional library form
(section 8) adds a C frame API but does not change this contract.

> **Français (résumé)** : contrat entre le moteur et les outils externes
> (lanceur) : INI, ligne de commande, `--list-gpus`, priorité
> *défauts < fichier < CLI*. La démo PC est `abyssal_platform_glfw_run_app`. En
> bibliothèque (section 8) : API version 15, moteur sans jeu (pas de simulation
> ni de dessin intégré) ; primitives de frame (`frame_begin` / `frame_acquire` /
> passes / `frame_end`), encodeur de commandes, mode piloté par l'engine
> (`abyssal_engine_frame` + callbacks `config.app`) construit sur les mêmes
> primitives (§8.12).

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

With `bin/main.exe` (and `abyssal_platform_glfw_run_app()`), at start-up the PC
runtime changes its working directory to the parent of the directory holding
the executable (`<game>/`). Every relative resource path is resolved from there.

When the engine is used as a library, the host chooses the working directory
and the application loads its SPIR-V into the shader descriptions of the graphics
pipelines it creates (`abyssal_engine_create_graphics_pipeline`, see section 8). The engine does **not** ship game resources and does **no file IO**:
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
| `[app]`      | `debug`                          | `0` / `1` / `2`                  | `0`     | Debug mode. `2` (`ABYSSAL_ENGINE_DEBUG_SYNC`) adds the validation layer's synchronization validation and its shader-access heuristic. Vertex data read through an index buffer is not checked by the layer. |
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

These flags are parsed by `abyssal_platform_glfw_run_app` / the platform layer only.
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
relying only on `bin/main.exe`. The library is **passive**: no window, no OS
loop, no clock, **no file IO**, **no simulation and no built-in drawing** (API v10).
The host supplies settings, events and the time; the application creates its
**graphics pipelines** (§8.9: shader descriptions = stage + SPIR-V + entry point,
**pipeline layout** = push constant ranges + descriptor set layouts, **vertex
input**, **pipeline states**, colour **attachments**) with
`abyssal_engine_create_graphics_pipeline`, runs its own simulation on the engine's
fixed-timestep scheduler and records its draw commands in passes (§8.12).

**API version:** `ABYSSAL_ENGINE_API_VERSION` is **16**. History: 3 removed
`resources_dir` / `host.read_file` and added app-supplied SPIR-V (engine owns the
pipeline); 4 replaced the fixed `abyssal_engine_shaders { vertex, fragment }`
struct by an array of generic `abyssal_engine_shader_desc`; 5 added
`abyssal_engine_config.pipeline_layout`; 6 added `abyssal_engine_config.vertex_input`;
7 added `abyssal_engine_config.pipeline_state`; 8 grouped the v4-v7 fields into
`abyssal_engine_config.graphics_pipeline` (the pipeline the engine drew) and added the
pipeline create/destroy API (§8.9); 9 replaced the host memory block by a host
allocator (`abyssal_engine_config.allocator`), allocates pipelines on demand, widened
pipeline handles to 64 bits and made Vulkan 1.1 the minimum (§8.10); **10** (DESIGN-0003
step S2) made the engine a library without game: frame primitives, command encoder,
engine-driven callbacks built on the same primitives (§8.12); **removed**
`config.graphics_pipeline`, `abyssal_engine_render`, the render extracts
(`abyssal_engine_render_extract`, `abyssal_engine_render_extract_size`),
`abyssal_engine_state_hash`, the engine's own push constants (angle/aspect in [0, 8))
and its built-in 3-vertex draw; the former demo simulation is application code (apps,
demos) and a test fixture (`engine/tst/fixture/test_simulation.c`); **11** (S4, §8.14) added the buffers (create, destroy, update,
status), vertex and index bindings, indexed and instanced draws, and the engine GPU memory allocator;
**12** (S5, §8.15) added the memory policy (`config.memory`: FREE or CONTROLLED budgets per category and in
total), the memory statistics, the budget setters, the last-failure detail, the reclaimers and
`frame_stats.over_budget_mask`; **13** (S6, §8.16) added textures, samplers, binding sets (set
layout cache, extensible descriptor pools), the transient uniform ring, `cmd_bind_binding_set`
with dynamic offsets, `cmd_transient_alloc` / `cmd_transient_uniform` and the UNIFORM / STORAGE
buffer usages; **14** (S7, §8.17) added render targets (colour and depth textures written by a pass
and sampled by a later one), application passes with their targets, and the render target
size modes; **15** (S8, §8.18) added the asset layer (`config.assets`, load / retain / release by
path, typed accessors, a cache with budget-aware eviction, the raw texture and mesh file formats) and the status
ASSET_UNSUPPORTED_EXCEPTION; **16** (Mission 0007, §8.19) added `abyssal_engine_get_device_lost` and the accounting
anomaly counters of `abyssal_engine_memory_stats`, and (Mission 0008, §8.20) the size negotiation of every
caller-owned struct the engine fills. v11 to v15 were additive (v10 sources compiled unchanged with v11, ..., v14 with
v15). v16 is NOT: the nine getters of §8.20 take the caller's `sizeof` of their output struct, so v15 sources add
that argument, and an object file compiled against an earlier header no longer links (the `_v16` link names).
Appending a field at the end of a public struct is no longer considered safe by itself: a caller struct is only
protected by the size it passes (§8.20).
`abyssal_engine_config.api_version` must match (checked first by create).

> **Français** : depuis l'API v10 le moteur est une bibliothèque sans jeu : pas de
> simulation ni de dessin intégré. L'application crée ses pipelines, fait avancer sa
> simulation sur l'ordonnanceur à pas fixe du moteur et enregistre ses commandes de
> dessin dans des passes, soit en pilotant elle-même la frame (primitives), soit en
> donnant ses callbacks au moteur (`config.app`), les deux modes partageant la même
> implémentation (§8.12).

### 8.1 Config and host fields (API v12)

`abyssal_engine_config` (after `abyssal_engine_config_init`):

| Field | Role |
|---|---|
| `api_version` | Must be `ABYSSAL_ENGINE_API_VERSION` (16). |
| `settings` | Resolved INI/CLI settings (`abyssal_engine_settings`). |
| `app` | `const abyssal_engine_app*` (§8.12): application callbacks for the engine-driven mode (`init` inside create, `update` per fixed step, `render` per rendered frame, `shutdown` inside destroy), copied by value; NULL = application-driven mode only. |
| `allocator` | Host allocator `{ user, allocate(user, size, alignment), release(user, pointer, size, alignment) }` (§8.11); all zero = engine default (C library, aligned). |
| `memory` | `abyssal_engine_memory_config` (§8.15): policy FREE (default) or CONTROLLED, budget per category, total budget; all zero = FREE without ceiling (API v12). |
| `sim_step_ns` | Fixed timestep of the scheduler; 0 = 16 666 667 (60 Hz). |
| `max_steps_per_frame` | Catch-up clamp; 0 = 5. |
| `max_pending_events` | Input queue capacity; 0 = 256. |
| `transient_ring_bytes` | Anneau uniforme transitoire, octets initiaux par segment (§8.16) ; `0` = défaut du moteur (1 MiB, valeur de départ tunable), arrondi à 256 ; au-dessus de 2^31 octets, `create` renvoie `INVALID_PARAMETER_EXCEPTION`. |
| `transient_ring_max_bytes` | Plafond de croissance par segment (§8.16), arrondi à 256 ; `0` = 2^31 octets (le plus grand, les décalages dynamiques sont sur 32 bits) ; une taille initiale au-dessus du plafond est clampée ; les budgets limitent aussi la croissance ; au-dessus de 2^31 octets, `create` renvoie `INVALID_PARAMETER_EXCEPTION`. |
| `transient_growth` | `ABYSSAL_TRANSIENT_GROWTH_AUTO` (défaut) ou `ABYSSAL_TRANSIENT_GROWTH_NONE` (§8.16) ; toute autre valeur : `create` renvoie `INVALID_PARAMETER_EXCEPTION`. |
| `assets` | `abyssal_engine_asset_config` (§8.18): host file source (`read` / `release`) and cache limit; all zero = no asset layer (API v15). |

`resources_dir` is **removed** (API v2 field), `graphics_pipeline` is **removed**
(API v10): pipelines are created with `abyssal_engine_create_graphics_pipeline`.

`abyssal_engine_host` callbacks: `user`, `present`, `log`, `vk_instance_extensions` /
`vk_instance_extension_count`, `vk_create_surface`, `thread_id` (API v10, optional:
identifier of the calling thread, checked only with `settings.debug`, §8.12). There is
**no** `read_file` (removed in API v3). File loading lives in the platform
(`abyssal_platform_glfw_read_file` / `load_shaders`) or, on Android, in the
Android platform via `AAssetManager` → the same descriptions.

### 8.2 Shader descriptions

Stages (`abyssal_engine_shader_stage`): `ABYSSAL_SHADER_STAGE_VERTEX`, `_FRAGMENT`,
`_COMPUTE`, `_GEOMETRY`, `_TESSELLATION_CONTROL`, `_TESSELLATION_EVALUATION`
(`ABYSSAL_SHADER_STAGE_COUNT` = 6). All are declared; only VERTEX and FRAGMENT
are supported today.

Validation of the shaders of every pipeline given to
`abyssal_engine_create_graphics_pipeline` (before anything is allocated):

* `shader_count == 0`, `shaders == NULL` with `shader_count > 0`, or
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

On success the engine **copies** the description, the SPIR-V words and the entry
point strings (one allocation of the exact size, §8.9). The host may free all its
buffers right after the call (`abyssal_platform_glfw_free_shaders` on PC,
`android_assets_free_shaders` on Android).

`GRAPHICS_SHADER_EXCEPTION` (API v3) is the last row of `ENGINE_EXCEPTIONS`
(`core/exceptions/engine_exceptions.h`). `GRAPHICS_SHADER_STAGE_UNSUPPORTED_EXCEPTION` (API v4)
the pipeline layout codes (API v5), the vertex input codes (API v6), the pipeline state codes (API v7) and the pipeline codes
(API v8: `GRAPHICS_PIPELINE_ATTACHMENT_EXCEPTION`, `_CAPACITY_EXCEPTION`, `_HANDLE_EXCEPTION`) are in `GRAPHICS_DESCRIPTION_EXCEPTIONS`
(`core/exceptions/graphics_description_exceptions.h`), aggregated after
`RESOURCES_EXCEPTIONS`; the frame codes of API v10 are in `FRAME_EXCEPTIONS`
(`core/exceptions/frame_exceptions.h`), aggregated **last** (§8.12). (The first API v4 build appended the stage code to
`ENGINE_EXCEPTIONS`, which shifted every `RESOURCE_*` code by one; API v5 restores
their API v3 values.)

### 8.3 Graphics pipeline interface contract

The engine draws **nothing by itself** (API v10): the application binds its
pipelines and records its draws (§8.12). The canonical text is the "INTERFACE
CONTRACT of the graphics pipeline" comment in `engine/src/api/engine.h`. Summary:

* entry points: those given in the shader descriptions;
* pipeline layout: the one the app describes (§8.6); push constant **values** come
  from the application (`abyssal_engine_cmd_push_constants`): the engine pushes
  nothing;
* vertex input: the one the app describes (§8.7). Since API v11 (S4) its vertex
  buffers are bound with `abyssal_engine_cmd_bind_vertex_buffers` (and an index buffer
  with `abyssal_engine_cmd_bind_index_buffer`); a draw that reads an unbound binding or
  past a buffer end is refused (`GRAPHICS_VERTEX_BINDING_EXCEPTION`, §8.14). A pipeline
  without attribute still draws from `gl_VertexIndex` with no buffer;
* no descriptor set is allocated or bound (only their layouts exist): shaders must
  not statically use a descriptor binding yet (S6);
* one colour attachment (location 0) in the swapchain format, cleared with the
  colour of the pass, no depth/stencil attachment, 1 sample;
* topology, rasterization, depth test, blending, multisampling: the states the app
  describes (§8.8; all zero = triangle list, fill, cull back, front face
  **clockwise**, no depth test, no blending, 1 sample);
* dynamic viewport and scissor: set to the whole image by
  `abyssal_engine_pass_begin`, changed with `abyssal_engine_cmd_set_viewport` /
  `_set_scissor`.

### 8.4 Typical PC sequence

Engine-driven executable (the usual case, `platform/glfw/demo/main.c`):

```c
triangle_scene scene; abyssal_engine_app app; abyssal_platform_glfw_app_desc desc = { "My game" };
triangle_scene_app(&scene, "res/shaders/triangle.vert.spv", "res/shaders/base.frag.spv", 0, &app);
return abyssal_platform_glfw_run_app(argc, argv, &desc, &app);
```

`abyssal_platform_glfw_run_app` does: CLI (`--help`, `--list-gpus`, contract options,
platform options), chdir `<game>/`, settings (defaults < INI < CLI), window,
`abyssal_engine_create` with `config.app = app` (**app->init** runs inside create:
it reads its SPIR-V with `abyssal_platform_glfw_load_shaders` and calls
`abyssal_engine_create_graphics_pipeline`), `abyssal_platform_glfw_run` (poll events →
`abyssal_engine_frame(now_ns)`: events, `app->update` per fixed step, acquire,
`app->render` when the frame is not skipped, submit + present), then
`abyssal_engine_destroy` (**app->shutdown**) and the window teardown. Exit codes
0 / 1 / 2.

Lower level, the same mode by hand (apps 00/01, which show a launcher first):
`abyssal_platform_glfw_load_settings` → `abyssal_engine_config_init` +
`config.app = &app` → `abyssal_platform_glfw_init` → `abyssal_platform_glfw_fill_host`
→ `abyssal_engine_create` → `abyssal_platform_glfw_run` → `abyssal_engine_destroy`
(while the native window still exists) → `abyssal_platform_glfw_shutdown`.

Application-driven host: the same, but instead of `abyssal_platform_glfw_run` it calls
`abyssal_platform_glfw_poll_events` and the frame primitives itself (§8.12).

**Run loop stop rule** (`abyssal_platform_glfw_run`): the loop stops on the first frame
whose **status** is not `RETURN_SUCCESS` (surface, device, submit / present, an
application command error, a misuse). Skipped frames (no surface, minimized, swapchain
recreated) and a **deferred pipeline build failure** (reported once in
`stats.pipeline_failure` with a frame status `RETURN_SUCCESS`, §8.12) do not stop it:
the latter prints one warning and is counted in `summary.pipeline_failures`.

GPU enumeration without a window: `abyssal_engine_list_gpus` (engine) or
`abyssal_platform_glfw_print_gpus` (PC `--list-gpus` formatting, section 5).

* A game may link `libabyssal_engine` and `libabyssal_launcher` **in one
  process**: the launcher UI runs first, then the engine runs in the same process.
* Status vocabulary is `AbyssalReturnCode` / `abyssal_engine_status`
  (`RETURN_SUCCESS` and the X-macro tables). Process exit codes 0/1/2 remain an
  app / `abyssal_platform_glfw_run_app` concern.
* Config keys (section 3) and engine-facing command-line options (section 4) are
  unchanged; PC-only flags are listed under "PC runtime options".

### 8.5 Graphics API: intermediate state (Mission 0003, phases 1-5)

> **History (API v5-v9).** Sections 8.5 to 8.11 were written for the phases before
> API v10 and are kept as the reference of the description rules. Where they mention
> `config.graphics_pipeline` ("the pipeline the engine draws"), the engine push of
> angle/aspect or `abyssal_platform_glfw_main`, read §8.12: since API v10 every pipeline
> is created with `abyssal_engine_create_graphics_pipeline` and drawn by the application.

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

`attachments` is the render-pass compatibility information. Text of API v8: the swapchain
image was the only render target, so the only format was `ABYSSAL_COLOR_FORMAT_SWAPCHAIN`
(= whatever surface format the engine picked, 0) and at most
`ABYSSAL_ENGINE_MAX_COLOR_ATTACHMENTS` (1) colour attachment; no depth/stencil
attachment, 1 sample. (API v14: see 8.17. Render target textures, a depth attachment and up
to 8 colour attachments are now accepted; `ABYSSAL_COLOR_FORMAT_SWAPCHAIN` is an alias of
`ABYSSAL_FORMAT_SWAPCHAIN`.) Rules (→ `GRAPHICS_PIPELINE_ATTACHMENT_EXCEPTION`):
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

**destroy_graphics_pipeline** (since S3, §8.13): the handle is invalid at once; the
`VkPipeline`, then its pipeline layout and set layouts, the copy and the slot are
released by the **retire queue** once the GPU finished every frame that may use them.
No device wait, no allocation, allowed in every frame state (even inside a pass).
Pipelines still alive at `abyssal_engine_destroy` are destroyed after the final device
wait and reported as leaks (one `ABYSSAL_LOG_WARNING` line per handle).

**Lifetimes and rebuilds** (evaluated for Phase 5, see `rendering/renderer.h`):

* the render pass depends only on the swapchain format; every pipeline is compatible
  with it (`ABYSSAL_COLOR_FORMAT_SWAPCHAIN`). (API v14: see 8.17. Application passes use
  their own render passes, cached by the backend, and pipelines are matched to a pass by
  signature.) A swapchain rebuilt with the **same**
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
the block. The render-target description arrived with S7 (§8.17): the attachment formats are no
longer limited to `SWAPCHAIN`, and the per-pipeline attachment description carries the
compatibility information.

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
manifest (`android.hardware.vulkan.version` `0x00401000`). Verified again in Mission 0005
(`renderer_instance.c` `vkr_negotiateInstanceVersion`, `renderer_device.c` `isDeviceSuitable` /
`pickPhysicalDevice`): no 1.2/1.3 entry point or structure is used; the earlier "1.3 hard-coded" report
was wrong.

**Frame-path error policy (Mission 0005, no API change).** Decision note:
`docs/design/frame-error-policy.md`. Every Vulkan wait of the frame path is bounded (engine tuning:
fence waits and device idles 2 s, acquire 2 s); a device idle that is not reached within the bound (hung
GPU) makes the renderer LOST without any further wait. A frame that cannot be recorded or submitted after its image was
acquired is skipped: the image is released (empty batch consuming the acquire semaphore + swapchain
recreation), nothing is presented, the frame returns `GRAPHICS_RENDER_EXCEPTION`. An acquire or slot
fence timeout skips the frame with `GRAPHICS_RENDER_EXCEPTION` (acquire timeouts never count as GPU
failures). `VK_ERROR_DEVICE_LOST` from any call, or 3 consecutive frame failures (record, submit,
present, fence timeout), make the renderer **LOST**: from then on every frame returns
`GRAPHICS_DEVICE_LOST_EXCEPTION` at once, without waiting (so does `renderer_resize`). 15 consecutive
acquires without an image also make it LOST, and a swapchain recreation that fails is retried at the next
frame and counted as a frame failure; the host destroys the engine (safe) and
creates a new one, or exits. Completion (deferred destructions, submit serials) only advances on a
`VK_SUCCESS` wait. Since API v16 the host can query the state with `abyssal_engine_get_device_lost` (§8.19).

**Teardown of a LOST renderer (Mission 0007).** `abyssal_engine_destroy` of a LOST engine makes one bounded
device idle (2 s). Idle: normal teardown. Timeout or `VK_ERROR_DEVICE_LOST`: the device is **abandoned**: no
Vulkan destroy, free or wait call is made any more (every Vulkan object, the device, the surface and the instance
are intentionally left to the driver: the process exit or a device reset reclaims them); every host allocation
is still released through `config.allocator`. A LOST engine refuses a new surface (`SURFACE_CREATED` returns
`GRAPHICS_DEVICE_LOST_EXCEPTION`). Host rule: destroy the engine, destroy the native window (an abandoned swapchain
keeps it in use), then exit or create a new engine on a new window. Observed on Windows/Intel: a process ending
with an abandoned device and swapchain may stall in its termination, and destroying the window does not remove
that risk (the leaked handles are not returned to the host); see `docs/design/frame-error-policy.md`.
The graphics pipelines are built with one in-memory `VkPipelineCache` per device (no persistence; a creation
failure degrades to no cache, never to a pipeline failure).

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
  failures); since API v12 budgets exist (CONTROLLED policy, §8.15: a request over a
  budget is refused). At destroy every category must hold only the central state (teardown balance per category,
  §8.15); each category out of balance is reported with an `ABYSSAL_LOG_WARNING` line.

Public API and build/install instructions: see the
[README](../README.md#library-libabyssal_engine).

### 8.12 Frame API (API v10)

> **Français** : deux modes de frame, une seule implémentation. Le mode piloté par
> l'application est la base (`frame_begin` → pas fixes → `frame_acquire` → passes →
> `frame_end`, toujours appelé) ; `abyssal_engine_frame` + `config.app` est une fine
> couche écrite uniquement avec ces primitives. Les frames ignorées sont signalées
> explicitement, la première erreur de commande d'une passe est gardée et renvoyée,
> le contrat de thread est vérifié en mode debug.

**Application-driven mode (the base).** One frame:

```c
abyssal_engine_frame_info info;
abyssal_engine_acquired_frame* frame = NULL;
abyssal_engine_frame_skip skip;
abyssal_engine_frame_begin(engine, now_ns, events, n, &info, sizeof info); /* events, scheduler */
for(uint32_t s = 0; s < info.steps; s++)                         /* the app's fixed steps */
    my_update(info.first_step_index + s, info.step_ns, 0 == s ? info.inputs : NULL, 0 == s ? info.input_count : 0);
abyssal_engine_frame_acquire(engine, &frame, &skip);
if(ABYSSAL_FRAME_RENDERED == skip)
{
    abyssal_engine_cmd* cmd = NULL;
    abyssal_engine_pass_begin(frame, &pass /* or NULL: clear to opaque black */, &cmd);
    abyssal_engine_cmd_bind_pipeline(cmd, pipeline);
    abyssal_engine_cmd_push_constants(cmd, stages, 0, sizeof push, &push);
    abyssal_engine_cmd_draw(cmd, 3, 1, 0, 0);
    abyssal_engine_pass_end(cmd);                                /* first command error of the pass */
}
abyssal_engine_frame_end(engine, &stats, sizeof stats);          /* ALWAYS: submit + present */
```

**Engine-driven mode.** `config.app` = `abyssal_engine_app { user, init, update, render,
shutdown }`; `abyssal_engine_frame(engine, now_ns, events, n, &stats, sizeof stats)` is written in
`api/engine.c` with the public primitives above only (begin; `update` per step with the
inputs on the first step; acquire; `render(user, engine, frame, alpha)` when not skipped;
end), so both modes give the same backend commands and statistics (test 034).
`init` runs inside `abyssal_engine_create` once the engine is usable (create fails if it
fails, `shutdown` is then not called); `shutdown` runs inside `abyssal_engine_destroy`
before the GPU teardown. `abyssal_engine_step(engine, events, n)` runs one fixed step
(`update`) outside a frame (replay, tests). `abyssal_engine_request_quit(engine)` is sticky
and reported in `info.quit_requested` / `stats.quit_requested`.
`abyssal_engine_handle_events(engine, events, n)` processes surface and input events
outside a frame (no step, no rendering): Android uses it for `APP_CMD_TERM_WINDOW`.

**State machine.** IDLE → `frame_begin` → UPDATING → `frame_acquire` → ACQUIRED →
(`pass_begin` → RECORDING → `pass_end`)* → `frame_end` → IDLE.

| Call | IDLE | UPDATING | ACQUIRED | RECORDING |
|---|---|---|---|---|
| `frame_begin`, `frame`, `step`, `handle_events` | ok | refused | refused | refused |
| `frame_acquire` | refused | ok | refused | refused |
| `pass_begin` | refused | refused | ok (rendered frame) | refused (no nesting) |
| `cmd_*`, `pass_end` | no effect / refused | idem | idem | ok |
| `frame_end` | refused | ok (`SKIP_NOT_ACQUIRED`) | ok (default pass if none) | ok (closes the pass, reports the misuse) |
| `create_graphics_pipeline` | ok | ok | refused | refused |
| `destroy_graphics_pipeline` (deferred, §8.13) | ok | ok | ok | ok |

**Étendue de l'image.** `abyssal_engine_frame_extent(frame, &width_px, &height_px)` renvoie la
taille en pixels de l'image acquise (la cible de la passe par défaut), utile pour un ratio
d'aspect ; `0x0` pour `frame` NULL ou pour une frame terminée (engine.h,
`abyssal_engine_frame_extent`).

A refused call returns `ENGINE_STATE_EXCEPTION`, has no effect, and the first refusal of
the frame is returned again by `frame_end`.

**Skipped frames** (`abyssal_engine_frame_skip`, `stats.skip_reason`):
`ABYSSAL_FRAME_RENDERED`, `_SKIP_NO_SURFACE`, `_SKIP_MINIMIZED`,
`_SKIP_SWAPCHAIN_RECREATED`, `_SKIP_HEADLESS`, `_SKIP_ERROR` (acquire failed: its status
is returned by `frame_acquire` and `frame_end`), `_SKIP_NOT_ACQUIRED` (`frame_end` without
`frame_acquire`). Skipped frames other than `_SKIP_ERROR` return `RETURN_SUCCESS`; `render`
is not called.

**Command encoder.** No command list: each command is checked in O(1) against the bound
pipeline and translated at once (no allocation). The **first** invalid command of a pass
is kept (`stats.command_error`, `stats.command_error_index`), the following commands of
that pass have no effect, `pass_end` and `frame_end` return it; the frame is still
submitted and presented. Rules: a pipeline must be bound (handle valid:
`GRAPHICS_PIPELINE_HANDLE_EXCEPTION`; built: `GRAPHICS_PIPELINE_UNBUILT_EXCEPTION`); push
constants: offset and size multiples of 4, inside 128 bytes, the stage mask names exactly
the stages of the layout ranges covering those bytes; viewport finite with a positive size;
scissor offsets ≥ 0 without overflow; vertex / index bindings and draw ranges as in
§8.14 (`GRAPHICS_VERTEX_BINDING_EXCEPTION`, API v11; before it `cmd_draw` was refused on a
pipeline with vertex attributes); any other violation →
`GRAPHICS_COMMAND_EXCEPTION`. Pass descriptions (cibles + opérations de load / store) sont
documentées en §8.17 (API v14) : description NULL = image du swapchain effacée en noir opaque,
jusqu'à `ABYSSAL_ENGINE_MAX_COLOR_ATTACHMENTS` (8) cibles couleur plus une cible profondeur
optionnelle, opérations de load `CLEAR` / `KEEP` / `DONT_CARE` et de store `KEEP` /
`DONT_CARE` ; toute cible invalide → `GRAPHICS_PASS_EXCEPTION`.

**Pipelines and deferred builds.** A pipeline created before the first surface is built
with the swapchain. If that **deferred** build fails, the frame reports it **once** in
`stats.pipeline_failure` + `stats.failed_pipeline` with a frame status `RETURN_SUCCESS`
(and `abyssal_engine_last_error`); `abyssal_engine_graphics_pipeline_status` keeps the
status, binding it gives `GRAPHICS_PIPELINE_UNBUILT_EXCEPTION`. A build made at create
time with a live swapchain that fails makes the create fail (nothing kept).

**Thread contract (Q12).** Every engine function is called from one thread, the engine
thread (the thread that called create). With `settings.debug` and `host.thread_id` set,
the engine checks it at every entry point; a call from another thread returns
`ENGINE_THREAD_EXCEPTION` with no effect. GLFW fills `thread_id` with
`GetCurrentThreadId` / `pthread_self`, Android with `gettid`.

**New status codes** (appended **last**, in `FRAME_EXCEPTIONS`, existing values
unchanged): `ENGINE_THREAD_EXCEPTION`, `GRAPHICS_COMMAND_EXCEPTION`,
`GRAPHICS_PIPELINE_UNBUILT_EXCEPTION`, `GRAPHICS_PASS_EXCEPTION`.

**Hosts.** PC: `abyssal_platform_glfw_run_app` (§8.4). Android: the bridge owns the loop
(`android_main`); the application provides
`abyssal_engine_status abyssal_android_app(const abyssal_android_context* context /* APK assets */, abyssal_engine_app* app)`
(`platform/android/src/android_app.h`, demo: `platform/android/demo/android_demo_app.c`).

**Zero allocation on the frame path.** Static gate `engine/tst/check_frame_alloc.sh`
(directories `api core core/frame events memory resources/core rendering/description
rendering/pipeline rendering/cmd rendering/buffer rendering/gpu_memory`, the Vulkan buffer and
GPU memory backend files, and the bodies of the per-frame backend functions of
`vulkan_renderer.c` and `renderer/renderer_{frame,commands,pipelines}.c` (split in Mission 0005),
buffer commands / uploads / buffer release included since S4; swapchain
recreation is the documented exception; member calls such as `backend.free(...)` are hooks,
not the C library); runtime gates: test 016 (headless, both modes), test 033 (rendered frames
with passes on a fake renderer, both modes) and test 038 (DYNAMIC updates, binds and indexed
draws, both modes, + flat GPU allocation counter).

### 8.13 Frame lifecycle and deferred destruction (S3, API v10)

> **Français** : chaque frame reçoit un numéro de série GPU ; un objet détruit est
> mis dans une file de retrait (maillon intrusif, aucune allocation) et libéré quand
> le GPU a terminé ce numéro, au plus `retire_per_frame` par frame, le reste plus tard.
> `vkDeviceWaitIdle` ne sert plus qu'à la recréation de swapchain, à la perte de
> surface et à la destruction de l'engine.

No public type or function changed (API stays **v10**, no new status): the behaviour of
`abyssal_engine_destroy_graphics_pipeline` is relaxed (deferred, allowed in a pass) and
`abyssal_engine_destroy` honours the debug thread check.

**Frame serials** (`core/frame/frame_serial.c`, DESIGN-0003 A.4). One graphics queue,
`RENDERER_FRAMES_IN_FLIGHT` (2) frame slots, each with its own command buffer,
image-available semaphore and fence (allocated once with the device; render-finished
semaphores stay per swapchain image). Every `frame_begin` opens serial `recording + 1`,
rendered or not. `submitted` = serial of the last successful `vkQueueSubmit`,
`slot_serial[slot]` = serial its fence will signal, `completed` = highest serial known
finished (monotonic). At `frame_begin` the engine waits for the fence of its slot and
reads the **other** slots without blocking (`vkGetFenceStatus`), so retirement also
progresses during a run of skipped frames. A frame without a submit (skipped, failed
recording or submit) has no GPU work: it is complete as soon as every submit before it
is, so no entry stays blocked behind it.

**Retire queue** (`resources/core/retire_queue.c`). `destroy_*` invalidates the handle
(generation + 1) and pushes the resource with `serial = recording` (≥ every submit that
may have seen it, so "used by the frame being recorded" is covered without per-command
tracking). The link is **intrusive**: it lives in the resource's own slot record,
allocated with the resource, so a destroy never allocates and never fails for lack of
memory. Entries stay in FIFO = serial order; each kind has a release handler (only
`RETIRE_KIND_GRAPHICS_PIPELINE` today). Retirement points:

* `frame_begin`, after the fence wait: entries with `serial <= completed`, oldest first,
  at most `retire_per_frame` (internal tunable `engine_tuning`, start value 64, to be
  measured); the rest stays queued for the next frames, never dropped, never an error;
* after any full device wait (see below): `completed = submitted`, every ready entry
  is released at once without bound;
* `abyssal_engine_destroy`: device wait, then the whole queue, then the leak report.

**Destroy during recording.** Allowed. If the destroyed pipeline is the one bound in the
open pass, it is unbound: the following `cmd_push_constants` / `cmd_draw` of that pass
fail with `GRAPHICS_PIPELINE_HANDLE_EXCEPTION` (first command error, as for any stale
handle); commands already recorded stay valid until the retirement.

**What remains of `vkDeviceWaitIdle`** (all counted by `renderer_idle_count`; tests 036
and 040 assert that a destroy adds none):

* swapchain recreation: resize event, `OUT_OF_DATE` at acquire, `OUT_OF_DATE` /
  `SUBOPTIMAL` at present (fences do not cover the presentation engine's use of images
  and semaphores; `VK_EXT_swapchain_maintenance1` is not assumed);
* surface loss: `SURFACE_DESTROYED`, Android `TERM_WINDOW` (`handle_events`) and
  `VK_ERROR_SURFACE_LOST_KHR` at acquire or present (swapchain and surface are destroyed
  before returning, the device and the application resources survive; following frames
  skip with `ABYSSAL_FRAME_SKIP_NO_SURFACE`, the acquire that hit the loss reports
  `GRAPHICS_SURFACE_EXCEPTION` with `_SKIP_ERROR`);
* engine destruction (and device recreation).

**Thread contract.** As in §8.12; since S3 `abyssal_engine_destroy` is checked too: called
from another thread with the debug check on, it releases nothing (a leak is safer than a
teardown under the engine thread), sets `abyssal_engine_last_error` to
`ENGINE_THREAD_EXCEPTION` and logs an error.

**Tests.** 035 (pure: serial ordering, per-frame bound with overflow kept, frames
without submit, flush at teardown, push never allocates, mutation-checked); 036 (engine
on the fake renderer: destroy in flight / in a pass / while minimized / between frames,
per-frame bound, device waits release at once, failed submit consumes its serial,
teardown order, thread check, allocator counters unchanged by destroy); 040 (GLFW, real
GPU, hidden window, exit 77 without a Vulkan GPU; the negative control also skips
without the validation layer: destroy in flight and in a
pass without device wait, 100+ minimized frames with a destroy until the queue drains (fences read, no wait), surface cycle, swapchain
format change, teardown with a queued pipeline and live ones, every engine allocation
released, `--debug` with 0 validation messages, plus a negative control that releases
in flight through a test-only switch and must produce validation messages).

### 8.14 Buffers and the engine GPU memory allocator (S4, API v11)

> **Français** : l'application crée des buffers (sommets, indices) décrits sans type
> Vulkan ; leur mémoire vient de l'allocateur GPU du moteur (écrit en C, inspiré des
> principes de VMA sans son code) : blocs de tailles variables, best-fit avec fusion,
> allocations dédiées, limite du nombre d'allocations. STATIC = mémoire GPU remplie par
> copies enregistrées en tête de frame ; DYNAMIC = mémoire visible du CPU, une copie par
> frame en vol. Nouvelles commandes : liaison de vertex/index buffers, draw indexé et
> instancié. Comptabilité GPU/STAGING en mode libre (les budgets arrivent en S5).

API **v11**, additive (v10 sources compile unchanged).

**Public surface** (`engine.h`, no Vulkan type):

| Function | Rule |
|---|---|
| `abyssal_engine_create_buffer(engine, desc, &buffer)` | IDLE or update phase (not once acquired): `ENGINE_STATE_EXCEPTION`. `desc`: `size` (> 0, ≤ 2^56), `usage` (`ABYSSAL_BUFFER_USAGE_VERTEX` and/or `_INDEX`, nothing else), `update_rate` (`ABYSSAL_UPDATE_STATIC` / `_DYNAMIC`), optional `initial_data` (copied), optional `debug_name` (copied, named in the leak report). Invalid → `GRAPHICS_BUFFER_EXCEPTION`; out `{0}` on any failure. |
| `abyssal_engine_destroy_buffer(engine, buffer)` | Any frame state, never allocates; handle stale at once, GPU part retired by serial (§8.13). Destroyed inside a pass: a later draw that reads it fails with `RESOURCE_INVALID_HANDLE_EXCEPTION`. |
| `abyssal_engine_update_buffer(engine, buffer, offset, data, size)` | `data` NULL → `NULL_POINTER_EXCEPTION`; size 0 or outside the buffer → `GRAPHICS_BUFFER_EXCEPTION`. STATIC: IDLE or update phase, staged and copied at the head of the next recorded frame (allocates a staging range: creation path). DYNAMIC: update phase or acquired frame outside a pass (`ENGINE_STATE_EXCEPTION` otherwise), written directly into the copy of the current frame slot, **no allocation**. |
| `abyssal_engine_buffer_status(engine, buffer)` | `RETURN_SUCCESS`, `RESOURCE_INVALID_HANDLE_EXCEPTION`, or the creation status of a buffer whose GPU part failed (FAILED, see below). |
| `cmd_bind_vertex_buffers(cmd, first, count, buffers, offsets)` | `count` ≥ 1, `first + count ≤ ABYSSAL_ENGINE_MAX_VERTEX_BINDINGS`, each buffer READY with VERTEX usage, `offset < size`. All or nothing. |
| `cmd_bind_index_buffer(cmd, buffer, offset, type)` | `type` UINT16/UINT32, INDEX usage, `offset` multiple of the index size and `< size`. |
| `cmd_draw_indexed(cmd, index_count, instance_count, first_index, vertex_offset, first_instance)` | A pipeline bound, an index buffer bound, `(first_index + index_count) × index size ≤ size − offset`; the vertex bindings as below. |

**Draw validation** (`cmd_draw` and `cmd_draw_indexed`, replaces the S2 rule "a pipeline
with attributes is refused"): every binding of the bound pipeline that an attribute
reads must be bound (`GRAPHICS_VERTEX_BINDING_EXCEPTION`, or `RESOURCE_INVALID_HANDLE_EXCEPTION`
when its buffer was destroyed in the pass). Range: the last element read must end
inside the buffer — per-vertex bindings: `first_vertex + vertex_count` elements for
`cmd_draw`, one element for `cmd_draw_indexed` (index values are not read by the CPU);
per-instance bindings: `first_instance + instance_count` elements. Count 0 is a valid
no-op. A binding no attribute reads may stay unbound. Bindings do not survive the pass.
The first-error semantic of §8.12 (Q8) is unchanged: first error kept with its index,
the rest of the pass recorded nothing.

**New statuses** (own X-macro table `core/exceptions/gpu_resource_exceptions.h`, aggregated **last**
after `FRAME_EXCEPTIONS`, existing values unchanged; shared with Android through
`abyssal_engine_status_string`): `GPU_OUT_OF_MEMORY_EXCEPTION`, `GRAPHICS_BUFFER_EXCEPTION`,
`GRAPHICS_BUFFER_UNREADY_EXCEPTION`, `GRAPHICS_VERTEX_BINDING_EXCEPTION`.

**Central resource lifecycle** (`core/engine_buffers.c`, DESIGN-0003 A.3): validate (no
allocation) → slot (pool block grown on demand, debug name copied) → GPU part: driver
size queried (`vkGetBufferMemoryRequirements2`, Vulkan 1.1 core) → **reserve** that
logical size in category GPU (STAGING for staging buffers) → allocate + bind → **commit**.
Every failure undoes every earlier step in reverse order (reservation cancelled, failure
counted in its category, `last_error` set) and returns no handle; only pool capacity
grown by the attempt is kept for reuse (as for pipelines), released at destroy. Handles
are 64-bit (generation high, slot low). The retire link lives in the slot record.

**Buffers created before the device** (application init, Android before `INIT_WINDOW`):
kept as a CPU copy (`PENDING_DEVICE`, STAGING category: `buffer_store_alloc_shadow` uses `MEMORY_CATEGORY_STAGING`),
updates go to that copy; since API v12 the GPU size x copies is reserved in GPU at creation (§8.15). The GPU
part is created when the first surface brings the device. If that fails the buffer is
**FAILED**: `buffer_status` returns the creation status (e.g. `GPU_OUT_OF_MEMORY_EXCEPTION`),
binding it is the command error `GRAPHICS_BUFFER_UNREADY_EXCEPTION`, an ERROR is logged,
destroying it is the only operation.

**Memory placement.**
* STATIC: device-local memory, filled by staging copies; on an integrated GPU (host-visible
  device-local memory) the initial data is written directly, later updates still stage.
* DYNAMIC: host-visible coherent memory, `RENDERER_FRAMES_IN_FLIGHT` (2) copies in one
  `VkBuffer`, the bind selects the copy of the current frame slot. A write goes to the
  current copy only (the other may be in flight); at the next `frame_begin`, after the
  fence wait, the written ranges are copied to the copy of the new slot (dirty list, no
  allocation). Device-local + host-visible (ReBAR) memory is preferred when the heap is
  UMA or a BAR of at least `gpu_bar_min_heap_bytes` within `gpu_bar_max_usage_percent`.
* Staging: host-visible coherent, category STAGING, released by serial after its copy.

**Uploads** are recorded right after the acquire, before any pass (barrier
vertex-input/transfer → transfer before the first copy, transfer → transfer between
copies, transfer → vertex input after the last), in FIFO order (overlapping updates keep
their order). A frame without an image (minimized, no surface) submits the pending uploads
alone on its slot: it **counts as a submit** for the serials, so the staging ranges retire
normally; if that command buffer cannot begin, `frame_end` reports the error and the uploads
stay pending.

**GPU memory allocator** (`rendering/gpu_memory/gpu_alloc.c`, pure, behind the
`gpu_memory_backend` seam; Vulkan backend `rendering/vulkan/vulkan_gpu_memory.c`):
* memory type chosen from the heap/type properties per intent (GPU_ONLY, UPLOAD, DYNAMIC);
  types with flags outside DEVICE_LOCAL | HOST_VISIBLE | HOST_COHERENT | HOST_CACHED are
  never used; a heap that refuses is excluded and the next type tried;
* one pool per (memory type, category GPU|STAGING, LINEAR|OPTIMAL): exact per-category
  physical metrics, `bufferImageGranularity` moot;
* **no fixed block size**: each new block is sized from the heap and the request
  (`engine_tuning`: target 256 MiB on heaps ≥ 1 GiB, heap/8 below; first block target/8,
  then doubling up to the target; bounded by `maxMemoryAllocationSize` and the heap);
  a pool holds blocks of different sizes; a driver refusal retries half the size down to
  the request, then an exact dedicated allocation;
* best fit over the free ranges, aligned, split in at most two nodes; free merges with free
  neighbours in O(1) and **never allocates**; at most `gpu_empty_blocks_kept` empty blocks
  per pool are kept (hysteresis), the others go back to the driver;
* dedicated allocations (Vulkan 1.1 core `VkMemoryDedicatedAllocateInfo`) when the driver
  requires/prefers it or the request is ≥ target / `gpu_dedicated_threshold_div`, unless
  the live count is above `gpu_alloc_count_soft_percent` of `maxMemoryAllocationCount`;
  reaching the limit fails cleanly (`GPU_OUT_OF_MEMORY_EXCEPTION`);
* metrics: the allocator keeps the **physical** side (committed, used, peaks, blocks,
  dedicated, per heap, live `VkDeviceMemory` count); the **logical** side (what the S5 budgets
  count) is `memory_accounting` (GPU = sum of the driver sizes of live buffers,
  STAGING = live staging buffers). The two are never mixed (Q9).
* Deliberately absent: defragmentation, `VK_EXT_memory_budget` (hook returns "unknown"),
  buddy/TLSF, aliasing, non-coherent, lazily allocated or protected memory, sparse,
  threads, `VK_KHR_buffer_device_address`. No VMA, no new dependency.

**Steady state.** After warm-up, frames with DYNAMIC updates, binds and indexed draws make
no host allocation and no `vkAllocateMemory` (tests 038 both modes, 041 on a GPU: the driver
allocation counter stays flat, STATIC re-uploads sub-allocate from the kept staging block).

**Decisions taken in S4** (points DESIGN-0003 left open):
* a READY buffer destroyed is always retired by serial, even if no frame used it (no
  per-command usage tracking, as for pipelines); a buffer without GPU part (pending device,
  FAILED) and its staged-but-unrecorded uploads are released at once;
* a STATIC update is a creation-path operation (staging range + upload record); only
  DYNAMIC updates are on the zero-allocation frame path; DYNAMIC writes are refused inside
  a pass (the phase rule stays simple; the memory would still be safe until the submit);
* `cmd_draw_indexed` checks one element per per-vertex binding (the CPU never reads index
  values, the GPU robustness of out-of-range indices is the application's responsibility,
  `--debug` reports it); per-instance bindings are checked fully;
* only VERTEX / INDEX usages in v11: uniform / storage usages come with their descriptors
  (S6); `size` is limited to 2^56 so offsets and frame copies never overflow;
* DYNAMIC frame copies are aligned on max(minUniformBufferOffsetAlignment,
  minStorageBufferOffsetAlignment, 4) so S6 can bind them as uniform / storage ranges;
* buffers created before the device keep a CPU copy instead of failing (DESIGN-0003 A.3
  "created without device" case), the GPU part is created with the first surface.

**Not in S4** (later steps): budgets: S5, §8.15; textures,
samplers, uniform/storage buffers and descriptor sets (S6), render targets (S7), assets (S8),
device-lost recovery.

**Tests.** 037 (allocator on a simulated backend: discrete / UMA / ReBAR type choice, best
fit, coalescing, alignment padding reuse, varying block sizes, growth/trim hysteresis,
dedicated, count limit, halving on refusal, failure injected at every backend call and
every host allocation with unchanged state, balance 0); 038 (fake renderer: lifecycle and
rollback under every injected host and GPU failure, upload order and contents, DYNAMIC
copies, update rules, pending-device and FAILED buffers, destroy in flight / in a pass,
uploads submitted alone, 41 encoder cases with first-error semantic, zero allocation both
modes, leak report; mutation-checked); 041 (GLFW, real GPU, exit 77 without one): indexed
instanced quad with vertex attributes, buffers created before the device, DYNAMIC per frame,
flat driver allocation counter, `VK_ERROR_OUT_OF_DEVICE_MEMORY` injected through the seam
(clean status, nothing kept), destroy in flight without device wait, leak listed, `--debug`
0 validation messages, negative control (buffer released in flight must be reported).

### 8.15 Memory policy, budgets and refusals (S5, API v12)

> **Français** : la politique mémoire est choisie à la création (`config.memory`) :
> FREE (défaut : tout est compté, rien n'est refusé par le moteur) ou CONTROLLED
> (budgets par catégorie et budget total : une demande qui dépasserait un budget est
> refusée avant toute allocation, après passage des reclaimers). Les allocations
> d'infrastructure de la liste fermée (état central, chaîne de présentation) ne sont
> jamais refusées, leur dépassement est signalé. Les octets logiques (budgétés) et la
> mémoire physique du GPU (diagnostic) sont présentés séparément.

API **v12**, additive (v11 sources compile unchanged).

**Public surface** (`engine.h`, no Vulkan type):

| Item | Rule |
|---|---|
| `config.memory` | `abyssal_engine_memory_config { policy, budget[HOST, GPU, STAGING, AUDIO], total_budget }`, all zero = FREE without ceiling. A policy other than FREE / CONTROLLED: `INVALID_PARAMETER_EXCEPTION` at create. 0 or `ABYSSAL_MEMORY_UNLIMITED` = no ceiling. In FREE the budgets are stored and reported, never enforced. |
| `abyssal_engine_get_memory_stats(engine, &stats, sizeof stats)` | Any state, never allocates (size negotiated, §8.20). Logical bytes per category, totals, over-budget state, physical device memory apart (§ Statistics). |
| `abyssal_engine_reset_memory_peaks(engine)` | Any state. Every logical peak (category, infrastructure, total) back to its current value. |
| `abyssal_engine_set_memory_budget(engine, category, bytes)` | Any state. Never frees (see decision 3). Category out of range: `INVALID_PARAMETER_EXCEPTION`. |
| `abyssal_engine_set_memory_total_budget(engine, bytes)` | Any state. Same as the budget of a category, for `total_budget`. |
| `abyssal_engine_last_memory_failure(engine, &failure, sizeof failure)` | Any state (size negotiated, §8.20). Detail of the last refused or failed request; `sequence` changes on every new one; `reason` NONE when there was none. |
| `abyssal_engine_add_memory_reclaimer(engine, reclaimer, user)` | Outside a pass. The same pair twice: `INVALID_PARAMETER_EXCEPTION`. Its record is HOST memory and can be refused (no reclaim pass for it). |
| `abyssal_engine_remove_memory_reclaimer(engine, reclaimer, user)` | Any state, a reclaimer included (the removed one is never called again). Never allocates. Pair not registered: `INVALID_PARAMETER_EXCEPTION`. |
| `frame_stats.over_budget_mask` | CONTROLLED, set at `frame_end`: bit k = category k above its budget, `ABYSSAL_MEMORY_TOTAL_BIT` = the total. Set on every frame while the overrun lasts; 0 in FREE. |

Every error of the functions above (NULL pointer, `ENGINE_STATE_EXCEPTION`,
`ENGINE_THREAD_EXCEPTION`, `MEMORY_BUDGET_EXCEEDED_EXCEPTION`, `MEMORY_ALLOCATION_EXCEPTION`)
is listed in `engine.h` next to its declaration.

**Refusal rule** (CONTROLLED only). A request of `r` logical bytes in category `c` is refused when

* `held[c] + r > budget[c]` (a category with a ceiling), checked **first**, or
* `sum over c of held[c] + r > total_budget` (a total with a ceiling), checked second,

where `held` = current + pending (reserved, not yet committed). The boundary is exact: a
request that reaches the budget exactly is accepted, one byte more is refused. Refusal
changes nothing but the failure detail (`reason` BUDGET or TOTAL_BUDGET, category,
requested, used, budget, `infra_over_budget`, sequence). Logical sizes: HOST = the size asked
to the allocator; GPU and STAGING = the size the driver requires (padding included), known
before the allocation; a buffer waiting for the device reserves size x copies (DYNAMIC 2,
STATIC 1) in GPU. Physical device memory is never compared with a budget.

**Refusal sequence** (`create_graphics_pipeline`, `create_buffer`, `update_buffer` of a STATIC
buffer; `add_memory_reclaimer` stops at step 1):

1. the request is refused before anything is allocated; the call rolls back what it had done
   (nothing kept);
2. the reclaimers run once each, in registration order, with the failure detail (a reclaimer
   added during this pass is called in it; a removed one is skipped);
3. destroyed resources still waiting for the GPU are released: when any is queued the engine
   waits for the device, then releases them (creation path only, never inside an acquired
   frame);
4. the call is retried once. A second refusal is final: `MEMORY_BUDGET_EXCEEDED_EXCEPTION`,
   `refusals` + 1 (the category, and `total_refusals` for the total), the detail kept for
   `abyssal_engine_last_memory_failure`, one WARNING log line.

No recursion: a creation made by a reclaimer is never rescued by the reclaimers. FREE never
refuses and never calls the reclaimers.

**Forced infrastructure** (closed list, `memory/memory_infra.h`, DESIGN-0003 A.1). These
allocations are never refused; they are always counted (`infra_current`, `infra_peak`).

| Entry | What it counts today |
|---|---|
| `CORE_STATE` | HOST: the central state of `abyssal_engine_create` (`state_size`), in `engine_core_create`. |
| `FRAME_CONTEXT` | Nothing (0 bytes): command pools, command buffers, fences and semaphores are Vulkan objects. No caller. |
| `SWAPCHAIN` | GPU, ESTIMATED: width x height x texel size x images, at swapchain creation (`accountSwapchainImages` in `rendering/vulkan/renderer/renderer_swapchain.c`). |
| `SWAPCHAIN_PASS` | Nothing (0 bytes): render pass and framebuffers. No caller. |

**Overrun reporting.** When a forced allocation (or a lowered budget) makes a category or the
total exceed its budget, the episode is reported: `over_budget_mask` of the frame stats and of
the statistics on every frame while it lasts; `overrun_episodes` per category and
`total_overrun_episodes`, counted once per episode, not per frame; `last_overrun_infra` names
the infrastructure allocation that started the episode (NONE: a lowered budget); one WARNING
log line when the episode starts (it names the cause: CORE_STATE, SWAPCHAIN, or "none (budget
lowered)"), one INFO line when it ends, never one per frame. A refused request whose ceiling is
exceeded by infrastructure alone has `infra_over_budget` = 1: nothing of that category (or of
the total) can be created until the budget is raised.

The forced functions are `engine_memory_alloc_infra` and `engine_memory_account_infra`
(`memory/allocator.h`). Their callers are whitelisted by `engine/tst/check_frame_alloc.sh`,
rule 4: a new caller fails the gate.

Deviation from the A.1 table, recorded: the per-image arrays of the Vulkan renderer (image
views, framebuffers, semaphores, fences) and the setup lists (extension / layer names, queue
create infos, enumerations) stay C library allocations (`malloc` / `calloc` in
`rendering/vulkan/renderer/*.c`) and are not counted. Since Mission 0005 every one of them is
checked: a failure returns `GRAPHICS_INIT_EXCEPTION` (or the step's status) with a full rollback,
proven by the allocation sweep of `engine/tst/059_test_vulkan_faults.c`. Application resources get no exemption: a buffer as
large as a render target is refusable.

**Statistics.** Per category: `current` (including `pending_release` and `infra_current`),
`peak`, `budget`, `pending_release` (destroyed resources waiting for the GPU), `infra_current`,
`infra_peak`, `allocations`, `refusals`, `failures` (host allocator or driver), `overrun_episodes`.
Totals: `total_current`, `total_peak`, `total_budget`, `total_refusals`,
`total_overrun_episodes`, `over_budget_mask`, `last_overrun_infra`. Physical device memory, in
`physical[GPU]` and `physical[STAGING]` only: `committed`, `committed_peak`, `used`, `used_peak`,
`block_count`, `dedicated_count`; with `device_memory_allocations`,
`device_memory_allocation_limit` and `unified_memory`. `live[kind]` counts the live buffers and
pipelines (diagnostics, never a quota). AUDIO counts the decoded PCM of audio assets (since S8, §8.18).

**New status** (`core/exceptions/gpu_resource_exceptions.h`, appended **last** after
`GRAPHICS_VERTEX_BINDING_EXCEPTION`, existing values unchanged): `MEMORY_BUDGET_EXCEEDED_EXCEPTION`.

**Decisions taken in S5**:
1. A refusal compares logical bytes before any allocation; exactly at the budget is accepted,
   one byte more is refused; the category is checked before the total; a refusal changes nothing
   but the detail; the `refusals` counters move only when the refusal is final (returned to the
   application).
2. The refusal sequence of `create_graphics_pipeline`, `create_buffer` and `update_buffer`
   (STATIC) is the one above: rollback, reclaimers once each, device wait and release of the
   deferred destructions, one retry, final refusal. No recursion; FREE never refuses.
3. `set_memory_budget` and `set_memory_total_budget` never free anything. Below the current use
   (CONTROLLED) the episode is reported and the reclaimers are called once with `requested` 0,
   without device wait. Allowed in any state.
4. Forced allocations are the closed list only, never refused, always counted; an overrun is one
   episode, reported as above. `FRAME_CONTEXT` and `SWAPCHAIN_PASS` hold 0 engine bytes today
   (the Vulkan objects are not counted). The per-image swapchain arrays are not counted
   (deviation from A.1, recorded above).
5. A STATIC `update_buffer` over budget returns `MEMORY_BUDGET_EXCEEDED_EXCEPTION`, queues
   nothing, and the buffer keeps its previous contents (closes the S4 open question).
6. A buffer created before the device reserves size x copies in GPU at creation (refusable), its
   CPU copy is counted in STAGING. When the device appears the driver size replaces the estimate;
   if that larger size is refused the buffer is FAILED: `buffer_status` returns
   `MEMORY_BUDGET_EXCEEDED_EXCEPTION`, the refusal is counted, and no reclaimer runs there (closes
   the S4 open question).
7. Physical device memory is reported apart (`stats.physical`) and never budgeted (Q9). The
   per-heap statistics of A.2 (`heap[]`) are not exposed yet.
8. `VK_EXT_memory_budget` is not used (the design says "not used for now"): the
   `gpu_alloc_heap_budget` hook returns 0, meaning unknown.
9. At S5 the only tunable was `engine_tuning.reclaimers_initial` (4, first capacity of the reclaimer
   array, grown by doubling). No other number was structural. Later steps added starting values in
   `engine_tuning` (S6: `transient_ring_segment_bytes`; S8: `asset_cache_max_bytes`).
10. Teardown balance (A.4 steps 6-7): after the resources and the renderer, every category must
    hold only the central state (HOST = `state_size`, counted as infrastructure), with nothing
    pending and no pending release; otherwise one WARNING "out of balance at destroy" line per
    category.
11. The frame path never allocates for the policy: budget checks, overrun reports and statistics
    are numbers compared and copied (gate rule 3; test 039: 1000 frames over budget, 0 libc and 0
    hook allocations).
12. A reclaimer may destroy resources in the update phase of a frame too: creations are refused
    once a frame is acquired, so no command of the current frame is recorded yet and the device
    wait of step 3 makes every queued destruction safe to release (039 rescues a creation in the
    update phase).
13. **Over-release saturation (Mission-0005 item 6).** `memory_release` / `memory_release_forced`
    (and the same pattern on `memory_cancel` / commit pending, and retire-queue `pending_bytes`)
    must not unsigned-underflow: subtracting more than held would wrap to a huge "in use" value
    and break budgets/stats. Chosen policy: **saturate the counter at 0**, increment internal
    anomaly counters `memory_accounting.over_release_count` (events) and `over_release_bytes`
    (sum of excess), and in **DEBUG** builds print **one stderr line** per event. **Never abort**
    the process from the engine. Options considered: (a) saturate + anomaly + DEBUG log
    [chosen: keeps counters well-defined, observable, no host API break, no process death];
    (b) return a status to callers [rejected: every release path is currently `void`, would force
    API churn through allocator/buffers/textures/swapchain]; (c) hard assert in debug [rejected:
    engine must not abort the process]. Root-cause class at the pure layer is indistinguishable
    **caller accounting error** (double free, wrong category, or size mismatch); callers of
    `engine_memory_free` / `engine_memory_unaccount_infra` are covered by the accounting guard.
    The anomaly pair is public since API v16 (`abyssal_engine_memory_stats.over_release_count` /
    `over_release_bytes`, §8.19; 028 tests the saturation directly). The retire queue
    `pending_bytes` follow the same rule with their own counters
    (`pending_underflow_count` / `pending_underflow_bytes`, public as `retire_underflow_count` /
    `retire_underflow_bytes`; 035 tests them directly).

**Not in S5** (later steps or out of scope): per-heap statistics (A.2 `heap[]`),
`VK_EXT_memory_budget`, textures, samplers and binding sets (S6), render targets (S7), assets
(S8), device-lost recovery.

**Tests.**
* 039 (`engine/tst/039_test_memory_budget.c`, no GPU, fake renderer). Pure policy: exact
  boundaries for every category and the total, pending bytes counted, 0 and UNLIMITED, FREE never
  refuses, forced reservations of the closed list only, overrun episodes and their transitions,
  budgets lowered and raised, peaks, counters. Engine: GPU / STAGING / HOST / total boundaries
  through `create_buffer`, `update_buffer` (STATIC) and `create_graphics_pipeline` with complete
  rollback and the detail; a render-target-sized request gets no exemption; the central state and
  the swapchain are forced, counted and reported once per episode; reclaimers (rescue, nothing
  freed, removal, nested creation, lowered budget); host allocator and GPU failure injection in
  CONTROLLED with balance 0, the same scenario in FREE; statistics (logical versus physical,
  `pending_release` back to 0, live counts); buffers created before the device; teardown balance;
  zero allocation over budget in steady state. The ended-mask check was added by the S5 mutation
  work (commit b20df8c).
* 042 (`platform/glfw/tst/042_test_gpu_memory_budget.c`, real GPU, exit 77 without one). Engine A
  (no ceiling): the swapchain and the central state are counted as infrastructure; a GPU budget
  equal to the current use refuses a 64 KiB buffer with the detail (BUDGET, GPU, requested, used,
  budget; driver allocation count and committed memory unchanged), 60 more frames still render, and a raised budget accepts the same
  creation. Engine B (`config.memory.budget[GPU]` = 1 byte): the engine presents its frames, the GPU
  bit of `over_budget_mask` is set on every frame, one overrun episode is counted, and an
  application buffer is refused with `infra_over_budget` = 1. Every run: `pending_release` drained,
  0 validation message, no out-of-balance WARNING at destroy.
* 032 (`engine/tst/032_test_cxx_headers.cpp`): C++ consumer of the v12 API (`config.memory`,
  the address of every memory function, a lambda reclaimer, the statistics, the NULL checks).
* `engine/tst/check_frame_alloc.sh`: rule 3 (the hook-free bodies of the frame primitives, the
  memory reports and statistics, the swapchain estimate) and rule 4 (whitelist of the forced
  callers).

### 8.16 Textures, samplers, binding sets and the transient uniform ring (S6, API v13)

> **Français** : l'application crée des textures 2D (données initiales, mips générés par le
> GPU), des samplers et des binding sets (descripteurs liés à un layout de set) sans type
> Vulkan. Les layouts de sets sont partagés par contenu (cache), les descriptor sets viennent
> d'une liste extensible de pools. Les uniformes par draw passent par un anneau transitoire
> (un segment par frame en vol, offset dynamique) : une requête trop grosse est refusée en
> entier, l'anneau grandit au `frame_begin` suivant (seule allocation documentée du chemin de
> frame). Même cycle de vie central, même destruction différée et mêmes budgets que les
> buffers.

API **v13**, additive (v12 sources compile unchanged; buffer usage bit `0x4` is now
`ABYSSAL_BUFFER_USAGE_UNIFORM`, `0x8` `ABYSSAL_BUFFER_USAGE_STORAGE`).

**Public surface** (`engine.h`, no Vulkan type; every error listed next to its declaration):

| Function | Rule |
|---|---|
| `abyssal_engine_create_texture(engine, desc, &texture)` | Any state but an acquired frame (`ENGINE_STATE_EXCEPTION`). 2D, `format` (colour formats; SWAPCHAIN and depth formats refused), `width`/`height` ≥ 1, `mip_levels` (`ABYSSAL_TEXTURE_MIP_FULL_CHAIN` = all), `usage` = `ABYSSAL_TEXTURE_USAGE_SAMPLED`, `generate_mips` (levels 1.. blitted from level 0 after every upload of level 0), optional `initial_data` (level 0, rows tightly packed, copied), optional `debug_name`. Invalid → `GRAPHICS_TEXTURE_EXCEPTION`; format / size / blit not supported by the device → `GRAPHICS_TEXTURE_UNSUPPORTED_EXCEPTION`. |
| `abyssal_engine_update_texture(engine, texture, region, data)` | Region of one level (`NULL` = all of level 0) inside the level; staged and copied at the head of the next recorded frame (creation path). An upload of level 0 of a `generate_mips` texture regenerates the chain. |
| `abyssal_engine_create_sampler(engine, desc, &sampler)` | Filters, mipmap mode, address modes, `max_anisotropy` (0/1 = off; above 1 it is clamped to the device limit, and refused with `GRAPHICS_SAMPLER_UNSUPPORTED_EXCEPTION` when the device lacks `samplerAnisotropy`: checked at create when the device exists, else at device creation and then reported by `abyssal_engine_sampler_status`), LOD range and bias in [-2, 2]. Invalid → `GRAPHICS_SAMPLER_EXCEPTION`. No GPU memory (HOST slot only). |
| `abyssal_engine_create_binding_set(engine, desc, &set)` | Layout: explicit `desc.layout`, or `layout NULL` + (`pipeline`, `set_index`) = that set of a live pipeline. One entry per descriptor of the layout; each names a resource of the right type and usage (UNIFORM_BUFFER / UNIFORM_BUFFER_DYNAMIC: `ABYSSAL_BUFFER_USAGE_UNIFORM`, STORAGE_BUFFER: `_STORAGE`, texture: `ABYSSAL_TEXTURE_USAGE_SAMPLED`); offsets aligned on the device minimum and ranges within the device limits (the guaranteed Vulkan minimums before the device exists). A DYNAMIC buffer can only follow a `_DYNAMIC` descriptor. `buffer {0}` + UNIFORM_BUFFER_DYNAMIC = **the transient ring**. Invalid → `GRAPHICS_BINDING_SET_EXCEPTION`. `updatable` 1 allows `abyssal_engine_update_binding_set`. |
| `abyssal_engine_update_binding_set(engine, set, entries, count)` | Same checks; a READY set gets a new descriptor set, the old one is retired by serial (frames in flight keep reading it). |
| `abyssal_engine_reserve_transient(engine, bytes_per_segment)` | IDLE only (`ENGINE_STATE_EXCEPTION`). Grows the ring now (refusable like a creation). |
| `destroy_texture / destroy_sampler / destroy_binding_set` | Any frame state, never allocate; handle stale at once, GPU part retired by serial (§8.13). |
| `texture_status / sampler_status / binding_set_status` | `RETURN_SUCCESS`, `RESOURCE_INVALID_HANDLE_EXCEPTION` (for a binding set: also when a resource it names was destroyed), or the creation status of an object whose GPU part failed (FAILED). |
| `cmd_bind_binding_set(cmd, set_index, set, dynamic_offset_count, offsets)` | A pipeline bound; `set_index` inside its layout and the set's layout equal to the pipeline's set layout (same cache entry), one dynamic offset per dynamic descriptor (binding order), each aligned on `minUniformBufferOffsetAlignment` with `offset + range` inside the bound buffer (ring: the whole ring buffer; DYNAMIC buffer: one copy, the engine adds the copy of the current frame slot). Else `GRAPHICS_BINDING_SET_INCOMPATIBLE_EXCEPTION`; a set naming a destroyed resource → `RESOURCE_INVALID_HANDLE_EXCEPTION`; a set without GPU part → `GRAPHICS_RESOURCE_UNREADY_EXCEPTION`. |
| `cmd_transient_alloc(cmd, size, &data, &offset)` / `cmd_transient_uniform(cmd, size, data, &offset)` | `size` bytes of the current ring segment, aligned; `data` valid until `frame_end`; `offset` = the dynamic offset for a ring entry. **No allocation, no wait.** A request that does not fit is refused whole: `*data` NULL, command error `TRANSIENT_RING_EXHAUSTED_EXCEPTION`. |

**Draw validation** adds: every set of the bound pipeline layout must be bound with a
compatible set before `cmd_draw` / `cmd_draw_indexed` (`GRAPHICS_BINDING_SET_INCOMPATIBLE_EXCEPTION`),
and the resources of a bound set must still be alive (`RESOURCE_INVALID_HANDLE_EXCEPTION`,
checked through `engine->destroy_epoch`: a destroy of a texture, sampler or buffer moves the
epoch, a set is re-checked once per epoch). Bindings of sets do not survive the pass; the
first-error rule of §8.12 is unchanged.

**New statuses** (appended at the end of `core/exceptions/gpu_resource_exceptions.h`, earlier values
unchanged): `GRAPHICS_TEXTURE_EXCEPTION`, `GRAPHICS_TEXTURE_UNSUPPORTED_EXCEPTION`,
`GRAPHICS_SAMPLER_EXCEPTION`, `GRAPHICS_BINDING_SET_EXCEPTION`,
`GRAPHICS_BINDING_SET_INCOMPATIBLE_EXCEPTION`, `GRAPHICS_RESOURCE_UNREADY_EXCEPTION`,
`TRANSIENT_RING_EXHAUSTED_EXCEPTION`. Review follow-up (still API v15, additive):
`GRAPHICS_SAMPLER_UNSUPPORTED_EXCEPTION` (= 59, anisotropy above 1 on a device without
`samplerAnisotropy`; no longer reported as `GRAPHICS_SAMPLER_EXCEPTION`).

**Central lifecycle** (`core/engine_textures.c`, `core/engine_bindings.c`, same steps as §8.14):
validate (nothing allocated) → slot + name copy (HOST) → device part → commit; every failure
undoes the earlier steps and returns no handle (`*_rollback`: the slot generation is not
spent). Textures: image created without memory (driver size), that size **reserved in GPU
before the memory exists**, memory from the engine GPU allocator (OPTIMAL kind), one view of
every level, then the initial data in a staging buffer (STAGING) or a layout initialization
queued. Binding sets: a reference on the cached set layout, the entries copied (HOST), a
descriptor set from the pools, descriptors written. The retire link lives in the slot record.

**Before the device**: a texture keeps its data in a CPU copy (STAGING) and reserves the
uncompressed size of every level in GPU (refusable); when the first surface brings the device
the image is created (`engine_textures_materialize_pending`), the estimate is replaced by the
driver size and the copies are staged. Samplers and binding sets get their Vulkan objects at
the same point (binding sets last, they name the others and the ring). A failure there leaves
the object FAILED (status returned, ERROR logged, destroy is the only operation; a FAILED
binding set may also be updated, which retries).

**Uploads** are recorded at the head of the next frame after the buffer uploads (or in an
upload-only submit): whole-image barrier to TRANSFER_DST after earlier shader reads, buffer→image
copy, optional blit chain (each level from the previous one, linear), every level to
SHADER_READ_ONLY_OPTIMAL. The staging buffers retire with the frame serial.

**Set layout cache** (`rendering/binding/set_layout_cache.c`): one `VkDescriptorSetLayout` per
distinct content (bindings sorted, types, counts, stages), reference-counted by pipelines (one
per set) and binding sets; created on demand on the device, destroyed with its last reference.
Pipeline layouts **borrow** these layouts (`owns_set_layouts = 0`): a binding set is
compatible with any pipeline whose set has the same content.

**Descriptor pools**: an extensible list. A set is allocated from the first pool with room
(`descriptor_pool_fits`), else a new pool sized for `descriptor_pool_sets` sets of
`descriptor_pool_descriptors_per_set` descriptors per type (or for this set when larger) is
created (creation path). Freed sets go back to their pool (`FREE_DESCRIPTOR_SET`); emptied
pools beyond `descriptor_pools_empty_kept` are destroyed.

**Transient uniform ring** (`core/engine_transient.c`, DESIGN-0003 A.3): one buffer of
`RENDERER_FRAMES_IN_FLIGHT` segments (renderer kind TRANSIENT: uniform usage only, host
visible, persistently mapped, one copy, category STAGING). Initial segment size
`config.transient_ring_bytes` (0 = tunable `transient_ring_segment_bytes`, 1 MiB), reserved at
create (refusable: `MEMORY_BUDGET_EXCEEDED_EXCEPTION`, no exemption) and replaced by the driver
size when the device exists. `frame_begin` resets the segment of the slot whose fence was
waited. A refused request marks a growth: at the next `frame_begin` (step 6) the segment
becomes `max(2 × segment, smallest power of two ≥ what the frame asked)`, capped at
`config.transient_ring_max_bytes` (≤ 2 GiB). The growth creates a new buffer, rewrites the
descriptor sets of every binding set naming the ring and retires the old buffer and sets by
frame serial (no wait). **It is the only allocation of the frame path** (whitelisted by
`tst/check_frame_alloc.sh`). A refused growth (budget, driver, ceiling) keeps the old ring,
is reported in `frame_info.transient_status` and a WARNING, and is retried after
`transient_growth_retry_frames` frames (60) or at once after a budget change;
`config.transient_growth = ABYSSAL_TRANSIENT_GROWTH_NONE` disables it.
`frame_stats.transient_used / transient_refused / transient_grew` and
`memory_stats.transient_segment_bytes / transient_segments / transient_grow_count` report it.
`memory_stats.transient_high_water` is the highest number of ring bytes one frame used since
create (alignment included, the frame in progress counts): an application that must never grow
during play sizes `config.transient_ring_bytes` (or calls `abyssal_engine_reserve_transient` at
load time) with it.

**Accounting**: GPU = images; STAGING = upload buffers, CPU copies of textures created
without the device, the ring; HOST = slots, names, entries of binding sets, descriptor pool
records. `memory_stats.live[TEXTURE / SAMPLER / BINDING_SET]`, `set_layouts`,
`descriptor_pools`, `descriptor_sets`.

**Measurement** (S6, DESIGN-0003 A.5; Intel integrated GPU, unified memory, test 050 steady
state: a textured quad drawn twice per frame with a 32-byte uniform block each): ring high water
96 bytes per frame (`minUniformBufferOffsetAlignment` 64), no growth; GPU images and buffers use
32 896 bytes of 2 committed 32 MiB blocks, STAGING 2 048 bytes of one 32 MiB block, 3 live driver
allocations. The default segment (1 MiB) is far above what such frames need: kept as the
starting value (no change of `engine_tuning`); a discrete GPU and Android are still to measure.

**Decisions** (S6):
1. Pipeline layouts borrow the cached set layouts and never destroy them; a pipeline holds one
   cache reference per set (released after its retirement).
2. The ring is a dedicated renderer buffer kind (TRANSIENT) rather than a DYNAMIC buffer: one
   copy only, segments handled by the engine.
3. A ring growth rewrites every binding set naming the ring: their descriptor sets are swapped,
   the old ones retire with the old buffer.
4. `renderer_test_read_texture` (read-back of a level) is TEST ONLY: it waits for the device.
5. The fake renderer generates mips with nearest 2× sampling (the Vulkan backend blits with a
   linear filter): tests compare contents of level 0 exactly, deeper levels only on the fake.

**Tests**: engine 043 (texture / sampler descriptions), 044 (binding set rules), 045 (ring
arithmetic), 046 (descriptor pool plan), 047 (CPU stores, set layout cache), 038/039
(rebaselined on the ring), 048 (lifecycle on the fake renderer with failure injection: device
arrival, uploads and mips, failure and host-allocation sweeps, budgets, set layout cache, pool
growth, encoder bind refusals, updatable sets, ring growth / refusal / ceiling / reserve, destroy
in flight, leak report), 033 (zero allocation of the S6 frame path in both frame modes; the ring
growth as the only frame-path allocation, inside `frame_begin` of the frame after the overflow);
platform 050 (GPU: textured quad with read-back, region update, ring overflow and growth,
budget refusals, misaligned offset, destroy in flight, updatable set rewritten and
`reserve_transient` with frames in flight, leak report, measurement, validation negative
control). The engine tests are mutation-checked (S6 core files: `engine_textures.c`,
`engine_bindings.c`, `engine_transient.c`).

### 8.17 Render targets and application passes (S7, API v14)

> **Français** : une passe est une liste de cibles (couleur, profondeur) suivie de ses
> commandes. Une cible peut être la swapchain ou une texture render target, écrite puis
> échantillonnée par une passe suivante, sans graphe de rendu. Les cibles dont la taille suit
> la fenêtre sont recréées par le moteur ; les autres sont détruites et recréées par
> l'application. La compatibilité pipeline / passe est comparée par une signature entière.

API **v14**, additive (v13 sources compile unchanged). Descriptions and rules are in `engine.h`
(`abyssal_engine_pass_desc`, `abyssal_engine_color_target`, `abyssal_engine_depth_target`,
`abyssal_engine_format`); the pass lifecycle is §8.12.

**Passes and targets** (`abyssal_engine_pass_desc { colors, color_count, depth }`):

* NULL description = the swapchain image cleared to opaque black (as before).
* A colour target `{ 0 }` is the swapchain image (at most one, stored with STORE_KEEP); any
  other colour target is a RENDER_TARGET texture of a colour format. The depth target is a
  RENDER_TARGET texture of a depth format.
* Load CLEAR / KEEP / DONT_CARE; store KEEP / DONT_CARE. All targets have the same size.
* At most `ABYSSAL_ENGINE_MAX_COLOR_ATTACHMENTS` (8, structural) colour targets. The GPU
  `maxColorAttachments` is checked at `pass_begin` (`GRAPHICS_PASS_EXCEPTION`) and when a
  pipeline is built (`GRAPHICS_PIPELINE_ATTACHMENT_EXCEPTION`).
* `frame_end` adds the black default pass when no pass of the frame wrote the swapchain image.

**Render target textures** (`abyssal_engine_create_texture`):

* Usage `ABYSSAL_TEXTURE_USAGE_RENDER_TARGET`, plus `SAMPLED` for colour targets. One mip
  level, no initial data, `abyssal_engine_update_texture` refused
  (`GRAPHICS_TEXTURE_UNSUPPORTED_EXCEPTION`).
* Depth formats `D32_FLOAT`, `D24_UNORM_S8_UINT`, `D16_UNORM` are render-target only: they
  cannot be sampled in v14. The stencil is cleared with the depth; there is no stencil state.
* The format is checked on the device (colour or depth attachment feature).

**Size modes:**

| Size | Rule |
|---|---|
| `ABYSSAL_TEXTURE_SIZE_SWAPCHAIN` (width = height = 0) | Built when a swapchain exists. When the swapchain is recreated with another extent, the engine rebuilds it (`engine_textures_follow_swapchain`, `core/engine_textures.c`): the device is idle, the old image is released at once, and binding sets naming the target are rewritten in place. Steady-state cost: two comparisons. |
| Fixed size | Not followed: the application destroys and recreates it. |

* Memory of a swapchain-sized target is a NORMAL reservation (budgeted, never forced; DESIGN-0003
  A.1, no exemption for application targets).
* If it is refused or fails, the target is left without image: state FAILED with the status,
  one WARNING. `abyssal_engine_texture_status` returns the status; a pass naming it is refused
  with that status; a binding set naming it cannot be bound (`GRAPHICS_RESOURCE_UNREADY_EXCEPTION`).
  The engine retries at the next extent change.
* There is no `abyssal_engine_resize_texture`: swapchain-sized targets follow the swapchain
  automatically, fixed targets are recreated by the application.

**Synchronisation** (no render graph):

* The backend tracks the current layout of each target image at record time.
* `pass_begin` moves each render target to its attachment layout with one
  `vkCmdPipelineBarrier` from its last use (shader read or attachment write). The contents are
  discarded unless the load op is LOAD_KEEP.
* `pass_end` moves every SAMPLED colour target to SHADER_READ_ONLY_OPTIMAL for the later passes.
  Unsampled targets stay in their attachment layout.
* A binding set naming a target of the open pass cannot be bound in that pass
  (`GRAPHICS_PASS_TARGET_SAMPLED_EXCEPTION`).
* Swapchain target with LOAD_KEEP: the content is kept only when an earlier pass of the same
  frame wrote it; otherwise it is undefined.

**Pipeline / pass compatibility:**

* A 64-bit signature is computed from the pipeline attachments at creation and from the pass
  targets at `pass_begin` (`rendering/description/pass_description.c`, pure). It packs the colour
  count (4 bits), the depth format (5 bits), the sample count (7 bits) and 5 bits per colour
  format.
* `cmd_bind_pipeline` compares the two integers and refuses a mismatch with
  `GRAPHICS_PASS_INCOMPATIBLE_EXCEPTION`. That error is the first error of the pass (rule of
  §8.12): `pass_end` and `frame_end` return it.
* `ABYSSAL_FORMAT_SWAPCHAIN` in a pipeline matches only the swapchain image, never a render
  target of the same Vulkan format.

**Backend** (`rendering/vulkan/vulkan_rendering.{h,c}`): the only file that knows the classic
`VkRenderPass` (DESIGN-0003 3.7). It owns:

* the swapchain pass (infrastructure `SWAPCHAIN_PASS`);
* a cache of render passes, keyed by formats, load / store ops and initial / final layouts;
* a cache of framebuffers, keyed by render pass, views and extent;
* the compatible render passes used by pipelines (formats only: Vulkan compatibility ignores
  load / store ops and layouts);
* the barriers.

The cache storage comes from the engine host allocator (HOST category, normal refusable
reservation). A pass whose allocation is refused returns `MEMORY_BUDGET_EXCEEDED_EXCEPTION` or
`MEMORY_ALLOCATION_EXCEPTION` from `pass_begin`, and nothing is recorded. The render pass and
framebuffer of a combination of targets are created on its FIRST use (documented creation-path
exception of `pass_begin`, like a swapchain recreation) and reused afterwards without
allocation. A framebuffer is destroyed with the views it uses (texture release through the
retire queue, or swapchain teardown). Everything is destroyed with the device. A switch to
dynamic rendering would replace this file only.

**Destruction:** `abyssal_engine_destroy_texture` goes through the S3 retire queue like every
texture (§8.13): the handle is stale at once, the image and the cached framebuffers are released
when the serial completes, with no device wait.

**Statuses** (appended at the end of `core/exceptions/gpu_resource_exceptions.h`):
`GRAPHICS_PASS_INCOMPATIBLE_EXCEPTION`, `GRAPHICS_PASS_TARGET_SAMPLED_EXCEPTION`.

**Formats and aliases (source compatible):** `abyssal_engine_format` types the texture and
pipeline attachment formats (`depth_format` added to the attachments description).
`abyssal_engine_color_format` and `ABYSSAL_COLOR_FORMAT_SWAPCHAIN` remain as deprecated aliases
of `abyssal_engine_format` and `ABYSSAL_FORMAT_SWAPCHAIN`.

**Tests:** engine 049 (pure pass descriptions, target rules, signatures), 051 (S7 on the fake
renderer), 033 (zero-allocation gate, both modes), 016 (frames with render targets alive),
`tst/check_frame_alloc.sh` rule 6; platform GPU test 052 (`platform` GPU suite).

### 8.18 Assets: files, references and cache (S8, API v15)

> **Français** : la couche assets charge des fichiers par chemin et crée les ressources
> correspondantes : textures (PNG, ou brut ATEX), maillages (brut AMSH), shaders SPIR-V,
> audio Ogg décodé en PCM 16 bits, données brutes. Le moteur ne fait aucune E/S : la lecture
> vient de la source fournie par l'hôte. Un chargement est synchrone et partagé par chemin ;
> les références comptent. Après la dernière libération l'asset reste en cache, borné en
> octets ; quand une création est refusée par les budgets (politique CONTROLLED), le cache
> est évincé en premier, avant les reclaimers de l'application. Les ressources d'un asset ne
> se détruisent pas à la main.

API **v15**, additive (v14 sources compile unchanged). Declarations and rules: `engine.h`,
section "Assets (API v15)" and `abyssal_engine_asset_config` in `abyssal_engine_config`. The
layer is `core/engine_assets.{h,c}`; the file formats are `resources/assets/asset_formats.{h,c}`;
the decoders are `resources/assets/asset_codecs.c` (PC) and `asset_codecs_none.c` (other builds).

**Configuration** (`abyssal_engine_config.assets`, copied at create):

| Field | Rule |
|---|---|
| `source.read` | `(void* user, const char* path, void** data, size_t* size)`: the whole file at `path` (the path given to load_asset). A missing file returns FILE_NOT_FOUND_EXCEPTION; any other error is passed to the caller of load_asset. NULL = no source: no asset layer. |
| `source.release` | `(void* user, void* data, size_t size)`: frees the buffer returned by read. Required with read; read without release → INVALID_PARAMETER_EXCEPTION at create. |
| `source.user` | Passed back to both callbacks. |
| `cache_max_bytes` | Limit of the cache in bytes. 0 = the engine default (64 MiB, `engine_tuning` `asset_cache_max_bytes`); ABYSSAL_MEMORY_UNLIMITED = no limit. Note: at run time, `set_asset_cache_limit(0)` keeps no unreferenced asset. |

The asset layer exists only when `source.read` is set; one per engine instance, no globals. The
callbacks must stay valid until `abyssal_engine_destroy` returns. Without a source, load_asset
returns ENGINE_STATE_EXCEPTION, unload_unused_assets and set_asset_cache_limit return
ENGINE_STATE_EXCEPTION, and get_asset_stats returns zeros.

**Public surface** (`engine.h`; every error next to its declaration):

| Function | Rule |
|---|---|
| `abyssal_engine_load_asset(engine, type, path, &asset)` | Engine thread, IDLE or the update phase of a frame; **refused inside an acquired frame** (`ENGINE_STATE_EXCEPTION`), like every creation. Path already loaded or cached: same handle, one more reference, no read (`reuses`). Otherwise read, decode and create (synchronous). Invalid type, empty or longer than `ABYSSAL_ASSET_PATH_MAX` (255 bytes) → INVALID_PARAMETER_EXCEPTION; path loaded with another type → RESOURCE_TYPE_EXCEPTION; FILE_NOT_FOUND_EXCEPTION or the error of read; RESOURCE_DECODE_EXCEPTION (corrupt, truncated or invalid content); ASSET_UNSUPPORTED_EXCEPTION (no codec for that content in this build, or content not usable as that type); the errors of create_texture / create_buffer; MEMORY_BUDGET_EXCEEDED_EXCEPTION (after the cache eviction and the reclaimers); MEMORY_ALLOCATION_EXCEPTION; GPU_OUT_OF_MEMORY_EXCEPTION. On error `*asset` is `{ 0 }` and nothing is kept: a failed load is not cached, the next load reads the file again. |
| `abyssal_engine_retain_asset(engine, asset)` | Any state, even inside a pass. One more reference; never allocates. RESOURCE_INVALID_HANDLE_EXCEPTION (invalid handle, or every reference already released), RESOURCE_REFCOUNT_EXCEPTION (count overflow). |
| `abyssal_engine_release_asset(engine, asset)` | Any state, even inside a pass. One reference less. At 0 the asset enters the cache and the cache is trimmed to its limit. Never waits, never allocates. Errors as retain. |
| `abyssal_engine_asset_texture / _asset_mesh / _asset_audio / _asset_bytes (engine, asset, out)` | Any state; `asset_mesh` / `asset_audio` take `sizeof *out` after `out` (§8.20). The data is valid while a reference is held. **Never allocate** (usable on the frame path). RESOURCE_INVALID_HANDLE_EXCEPTION, RESOURCE_TYPE_EXCEPTION (another type); `*out` zeroed on error. `asset_bytes` gives the SPIR-V words of a SHADER (4-byte aligned, size a multiple of 4) or the file of a DATA asset. |
| `abyssal_engine_get_asset_stats(engine, &stats, sizeof stats)` | Any state (size negotiated, §8.20). Counters, all zero without a layer. Never allocates. |
| `abyssal_engine_unload_unused_assets(engine, count)` | Any state. Evicts every cached asset now (deferred destruction). `count` (may be NULL) receives the number. ENGINE_STATE_EXCEPTION without a layer. |
| `abyssal_engine_set_asset_cache_limit(engine, bytes)` | Any state. New limit (0 = keep no unreferenced asset; ABYSSAL_MEMORY_UNLIMITED = none); evicts what is over it now. |

**Statistics** (`abyssal_engine_asset_stats`): `referenced`, `cached`, `cached_bytes` (every
category), `cache_max_bytes`, `loads` (files read and turned into an asset), `reuses`,
`failures`, `evictions` (cache limit, budget eviction, unload), `budget_evictions` (the part of
`evictions` made for a refused creation).

**Statuses** (appended last in `core/exceptions/gpu_resource_exceptions.h`, earlier values
unchanged): `ASSET_UNSUPPORTED_EXCEPTION`, returned when the content needs a codec this build
does not have (PNG and Ogg Vorbis outside the PC build) or cannot be used as the requested type.

**Paths and keys:** the path is the key. It is relative to the root of the file source (the
game directory with the glfw platform). `..` segments are refused by the asset registry before
any read. The first load declares the path with its type in the registry; the registry grows on
demand.

**References and cache:**

* load_asset and retain_asset add one reference; release_asset removes one. After the last
  release the handle is invalid for the caller (RESOURCE_INVALID_HANDLE_EXCEPTION) and the asset
  is **cached**: its resources stay alive, and a later load of the same path reuses them without
  reading the file.
* The cache keeps at most `cache_max_bytes`, counting the CPU and GPU bytes of the cached assets
  together. Beyond the limit the oldest released assets are evicted first.
* Eviction destroys the resources of the asset like destroy_* does: the handle is retired and
  the GPU part is released when the frames that used it complete (§8.13). It never waits and
  never allocates.
* Assets with at least one reference are **never evicted**.

**Budget-aware eviction (CONTROLLED policy only).** When a creation is refused (step 1 of the
refusal sequence of §8.15), the engine first evicts cached assets, oldest first, until the
refused category (or the total) has the missing bytes back or the cache is empty. Only then it
calls the application's reclaimers. The same happens when `abyssal_engine_set_memory_budget` lowers a budget
below the current use. The refusal sequence of load_asset runs once around the whole load: a
refused first attempt triggers the reclaim, then the load is retried once. Under the FREE
policy the cache is never evicted for a budget.

* **Evicted:** cached assets only (the oldest first).
* **Never evicted:** referenced assets, and the resources the application created itself
  (render targets included): the asset layer does not touch them.

**Ownership:** the textures and buffers of an asset belong to the asset layer. destroy_texture
and destroy_buffer on them return ENGINE_STATE_EXCEPTION. They stay valid while the caller holds
a reference; their release is the release of the asset.

**Formats** (multi-byte values little-endian; the content is recognised by its signature: PNG
8-byte signature, "OggS", the ATEX magic):

| Type | File | Result |
|---|---|---|
| TEXTURE | PNG (8 or 16 bits, every colour type). PC build only (libpng). | `ABYSSAL_FORMAT_RGBA8_SRGB`, created as a sampled texture with its initial data; the full mip chain is generated by the GPU. |
| TEXTURE | Engine raw texture "ATEX" (below) | The texel format of the header (a sampled colour format), mip levels as the header says. |
| MESH | Engine raw mesh "AMSH" (below) | One STATIC vertex buffer (`ABYSSAL_BUFFER_USAGE_VERTEX`) and, when indexed, one STATIC index buffer (`_INDEX`). The app describes the vertex layout in its pipeline. |
| SHADER | SPIR-V module | Validated by the existing shader loader; kept in HOST memory, 4-byte aligned. Read with asset_bytes and given to a shader description. |
| AUDIO | Ogg Vorbis, 1 or 2 channels. PC build only (vorbisfile). | Interleaved signed 16-bit PCM in host memory (`abyssal_engine_asset_audio`), counted in the AUDIO category. Nothing plays it yet (no audio backend in the frame API). |
| DATA | any | The bytes of the file as they are, HOST. |

**Raw texture file (ATEX):** a 32-byte header, then the texels of level 0 (rows tightly packed,
top row first) and nothing after. All fields are uint32, little-endian.

| Offset | Field | Meaning |
|---|---|---|
| 0 | magic | `ABYSSAL_ASSET_TEXTURE_MAGIC`: "ATEX" (0x58455441). |
| 4 | version | 1 (`ABYSSAL_ASSET_FILE_VERSION`). |
| 8 | format | `abyssal_engine_format` of the texels: a colour format that can be sampled; not SWAPCHAIN, not a depth format. |
| 12 | width | Texels of level 0, 1 to 16384. |
| 16 | height | Texels of level 0, 1 to 16384. |
| 20 | mip_levels | 1 = level 0 only; 0 = full chain (generated by the GPU); n > 1 = n levels generated from level 0, at most the full chain. |
| 24 | reserved[0] | Must be 0. |
| 28 | reserved[1] | Must be 0. |

Validation at load (failure: RESOURCE_DECODE_EXCEPTION, nothing kept): size at least 32 bytes;
magic; version; both reserved words 0; format valid and sampled; width and height in range;
mip_levels rule; file size exactly 32 + width x height x texel size. The description rules of
create_texture then apply.

**Raw mesh file (AMSH):** a 32-byte header, then vertex_count x vertex_stride bytes of vertices,
then index_count indices of index_type, and nothing after. All fields are uint32, little-endian.

| Offset | Field | Meaning |
|---|---|---|
| 0 | magic | `ABYSSAL_ASSET_MESH_MAGIC`: "AMSH" (0x48534D41). |
| 4 | version | 1. |
| 8 | vertex_stride | Bytes per vertex; must be greater than 0. |
| 12 | vertex_count | Vertices; must be greater than 0. |
| 16 | index_count | Indices; 0 = not indexed (no index buffer). |
| 20 | index_type | `abyssal_engine_index_type`: 0 = UINT16, 1 = UINT32. Must be 0 when index_count is 0. |
| 24 | reserved[0] | Must be 0. |
| 28 | reserved[1] | Must be 0. |

Validation at load (failure: RESOURCE_DECODE_EXCEPTION, nothing kept): size at least 32 bytes;
magic; version; reserved words 0; vertex_stride and vertex_count > 0; index_type valid (and 0
when not indexed); file size exactly 32 + vertex_count x vertex_stride + index_count x index
size (computed without overflow); every index < vertex_count.

**Codecs per build** (chosen by the build: the file compiled in, no #ifdef, no new dependency):

| Content | PC build (`asset_codecs.c`: libpng, vorbisfile, through the built-in loaders) | Builds without those libraries (`asset_codecs_none.c`, e.g. Android, fake-renderer tests) |
|---|---|---|
| PNG | Decoded | ASSET_UNSUPPORTED_EXCEPTION |
| Ogg Vorbis | Decoded | ASSET_UNSUPPORTED_EXCEPTION |
| ATEX, AMSH, SPIR-V, DATA | Parsed by `asset_formats.c` on every platform | same |

**Memory:** the bookkeeping of the layer and every CPU payload come from the engine host
allocator through a 16-byte bridge header (size, category, magic "ABLK"). Categories: HOST, and
AUDIO for the decoded PCM. They are counted and refusable like any creation. The GPU part of a
texture or a buffer follows the rules of §8.14 and §8.16. Nothing is preallocated: the resource
manager's slot table grows on demand by chunks (slots never move), its path index starts at 64
and doubles, and the asset registry grows by chunks. `max_resources` and `max_assets` are
maximums (0 = the hard maximum).

**Frame path:**

* load_asset is refused inside an acquired frame (`ENGINE_STATE_EXCEPTION`). Load between
  frames or in the update phase; before the first frame is fine. Before the device exists, the
  textures and buffers keep their CPU copy until the first surface, as create_* does.
* retain_asset, release_asset: allowed in any state, including inside a pass.
* The accessors and get_asset_stats allocate nothing. `tst/check_frame_alloc.sh` scans them.
* A release that trims the cache only queues the destruction (no device wait).

**Thread contract:** the engine thread only, like every abyssal_engine_* call (§8.12). The
file source callbacks are called on that thread, synchronously, inside load_asset.

**Synchronous loads (design Q10):** no background loader thread and no asynchronous or
streamed loading in S8. A load returns once its resources exist; their GPU upload is recorded at
the head of the next frame, as for create_texture.

**Leaks:** assets still referenced at `abyssal_engine_destroy` are listed, one WARNING each
(resource path and reference count), then destroyed with the cached ones.

**Platforms:** the glfw platform provides `abyssal_platform_glfw_file_source`
(`platform_glfw.h`): paths relative to the current directory, which is the game directory under
run_app; run_app installs it in the engine configuration.

**Decisions** (S8):

1. The asset layer is a client of the existing resource manager and registry: one resource
   manager per engine, created at create only when `source.read` is set.
2. The path is the key (dedup); the declaration is made on first use.
3. Resources are created through the same internal calls as the public API (create_texture with
   initial data, create_buffer STATIC), so validation, budgets, refusals, deferred destruction and
   statistics are unchanged.
4. Asset-owned textures and buffers carry an ownership flag: public destroy is refused.
5. The cache is bounded in bytes, oldest released evicted first; eviction is budget-aware in
   CONTROLLED, before the application reclaimers.
6. Codecs are chosen by the build; the raw formats are parsed the same way on every platform.

**Known limits (S8):**

* Synchronous loads only: no asynchronous or streamed loading.
* Mesh: only the raw AMSH format. No glTF or OBJ (that needs a parser, not added).
* PNG and Ogg decoding only in the PC build.
* Audio assets are decoded, but nothing plays them.
* No hot reload.
* PNG textures are always RGBA8_SRGB with a full mip chain.
* The cache limit counts CPU and GPU bytes together.

**Tests:** engine 053 (`asset_formats` pure parsers), 054 (assets on the fake renderer, with the
real PNG and Ogg codecs: textures raw and PNG, dedup, ownership, contract errors, meshes,
shader / data / audio, references and cache, budget eviction before the reclaimers, failure
injection sweeps with rollback); 017, 018 and 019 updated for on-demand growth; 016 and 033
zero-allocation gates cover the accessors; platform GPU test 055 (shaders, mesh and textures
loaded by path, drawn, read back, budget eviction on the device, destroy in flight, leak listing,
validation negative control).

### Review follow-up (API v15)

- **Buffer updates.** The barriers around a STATIC buffer update (and its staged initial data) now cover every stage through which draws use a buffer: vertex input, and vertex and fragment shader reads of uniform and storage buffers. Before this fix, updating a STATIC uniform or storage buffer that earlier frames were still reading was a real write-after-read hazard (found by test 056).
- **Texture updates.** The source scope of the upload barrier is derived from the texture's current layout.
- **Cross-frame synchronisation of application images.** Checked with test 056 (353 frames, 2 frames in flight, synchronization validation on): no hazard for render targets, ping-pong targets, resize or texture uploads. On one queue, a pipeline barrier's first scope includes earlier submissions.
- **Frames in flight (fixed after v15, no API change).** Before reusing an acquired swapchain image the renderer waits only for the submit that rendered to that image last, identified by its submit serial (`rendering/sync/submit_serials.h`, same rules as the S3 frame serials), and only while that serial is not complete. It used to wait on the fence HANDLE stored per image (`imagesInFlight`): with 3 images and 2 frame slots that fence had been re-submitted meanwhile by the previous frame, so frame N+1 waited for frame N and frames did not overlap (measured with a GPU-bound load, test 058: Intel 0 of 40 submits overlapped and 40 blocking image waits before the fix, 40 of 40 and 0 after; NVIDIA with MAILBOX, images out of order: 26 to 37 of 40 and 3 to 14 blocking waits before (two runs), 40 of 40 and 0 after). A new swapchain starts with every image "never used"; every device wait completes every serial. Test 056 no longer needs a test hook to make frames overlap: with a GPU-bound swapchain load, at least half of its submits run while the previous frame is still on the GPU, under the synchronization validation, with 0 hazards.
- **Discrete GPU validation (NVIDIA RTX PRO 1000 Blackwell Laptop, `10de:2db8`).** The whole platform GPU set (030, 040, 041, 042, 050, 052, 055, 056, 058 with their negative controls) passes on it as on the Intel integrated GPU; the tests choose the device with `ABYSSAL_TEST_GPU_ID` (`platform/glfw/tst/gpu_test_select.h`). Memory types chosen there (test 041 prints and checks them): STATIC in DEVICE_LOCAL only (heap 0, VRAM), so initial data and updates go through staging; DYNAMIC and the transient ring in DEVICE_LOCAL | HOST_VISIBLE | HOST_COHERENT (resizable BAR covering the whole VRAM heap); STAGING in HOST_VISIBLE | HOST_COHERENT system memory (heap 1). Swapchain: 3 images, MAILBOX (Intel: 3 images, IMMEDIATE).
- **Unified memory statistic.** `memory_stats.unified_memory` is 1 when the GPU memory is the system RAM: an integrated GPU, or a device whose every memory heap is device-local. A discrete GPU keeps its own VRAM heap and a system heap next to it, so it reports 0, even when a resizable BAR makes all of its VRAM host visible (DESIGN-0003 A.2 originally said "every device-local heap has a host-visible type", which reported 1 on such GPUs; changed after the NVIDIA validation). The STATIC buffer rule uses the device type, not this statistic.

### 8.19 Device lost state and accounting anomalies (API v16)

API **v16** (this part additive; v16 as a whole is not since Mission 0008, §8.20). Declarations: `engine.h` (`api/engine/lifecycle.h`,
`api/engine/memory_types.h`).

- `abyssal_engine_status abyssal_engine_get_device_lost(const abyssal_engine* engine, uint8_t* lost)`
  `[engine thread, any state]`, never allocates (frame path allowed). `*lost` = 1 once the renderer is LOST
  (sticky until `abyssal_engine_destroy`: `VK_ERROR_DEVICE_LOST`, a GPU wait not finished within its bound,
  3 consecutive frame failures, 15 consecutive acquires without an image), 0 otherwise (no device yet,
  headless host, healthy renderer). Errors: `NULL_POINTER_EXCEPTION` (engine or `lost`; `*lost` untouched),
  `ENGINE_STATE_EXCEPTION` (destroyed instance), `ENGINE_THREAD_EXCEPTION`. While LOST every frame call returns
  `GRAPHICS_DEVICE_LOST_EXCEPTION` at once; the recovery is destroy + create (§8.10, teardown of a LOST renderer).
- `abyssal_engine_memory_stats` gains, at its end: `over_release_count` / `over_release_bytes` (logical releases
  that subtracted more than their category held; the counter saturates at 0) and `retire_underflow_count` /
  `retire_underflow_bytes` (releases of destroyed resources above the pending bytes). Always 0 in a correct
  engine: any other value is an engine accounting bug to report. Never reset (`reset_memory_peaks` keeps them).
- Not exposed (user decision): the LOST thresholds and wait bounds stay internal defaults (2 s, 3 failures, 15
  acquire timeouts). The deprecated v13 aliases (`abyssal_engine_color_format`, `ABYSSAL_COLOR_FORMAT_SWAPCHAIN`) are unchanged.
- **ABI / struct size:** the weakness described here before Mission 0008 (a v15 caller of
  `abyssal_engine_get_memory_stats` overwritten by 32 bytes) is fixed by the size negotiation of §8.20, which also covers
  every other engine-filled caller-owned struct.

### 8.20 Size negotiation of the caller-owned output structs (API v16, Mission 0008)

Every public function that fills a struct owned by the caller takes the caller's `sizeof` of that struct, as a
`uint32_t` placed right after the pointer. Declarations: `engine.h` (`memory.h`, `frame_commands.h`, `frame_loop.h`,
`assets.h`, `utilities.h`); rule and frozen layouts: `engine/src/core/engine_abi.h`.

| Function | Size argument |
|---|---|
| `abyssal_engine_get_memory_stats(engine, stats, stats_size)` | `sizeof *stats` |
| `abyssal_engine_last_memory_failure(engine, failure, failure_size)` | `sizeof *failure` |
| `abyssal_engine_frame_begin(engine, now_ns, events, n, info, info_size)` | `sizeof *info`, ignored when `info` is NULL |
| `abyssal_engine_frame_end(engine, stats, stats_size)` | `sizeof *stats`, ignored when `stats` is NULL |
| `abyssal_engine_frame(engine, now_ns, events, n, stats, stats_size)` | `sizeof *stats`, ignored when `stats` is NULL |
| `abyssal_engine_get_asset_stats(engine, stats, stats_size)` | `sizeof *stats` |
| `abyssal_engine_asset_mesh(engine, asset, out, out_size)` / `abyssal_engine_asset_audio(...)` | `sizeof *out` |
| `abyssal_engine_list_gpus(gpus, gpu_size, capacity, count)` | `sizeof gpus[0]`: element `i` is at `(char*)gpus + i * gpu_size`; ignored when `capacity` is 0 |

Rules:

1. **Accepted sizes.** A size `>= sizeof(the engine's struct)` receives the engine's struct and the bytes after it stay
   untouched (a newer, bigger caller struct keeps its tail). A **published snapshot** size receives exactly that prefix
   of the current layout. Anything else returns `INVALID_PARAMETER_EXCEPTION` and writes **nothing**: 0, 1..3, a size
   inside a field or between two fields, or a layout older than v16. `0` never means "legacy": no clamping, never a
   partial field.
2. **Snapshots start at v16** (the version that introduced the argument). In v16 every negotiated struct has a single
   accepted layout (its v16 size, or bigger). A later version that appends fields adds the previous size (the offset of
   its first new field) to the snapshot list of that struct and keeps serving it. Pre-v16 layouts (v15
   `memory_stats`, v12 `frame_info`, ...) are refused on purpose: no pre-v16 caller passes a size, so accepting them
   could only produce a wrong "legacy" fill (test 060 proves the refusal from a separate translation unit with
   hand-copied v15 / v12 structs).
3. **Order of the checks**, all before any write and before any state change: the engine (`NULL_POINTER_EXCEPTION`,
   `ENGINE_STATE_EXCEPTION` for a destroyed instance, `ENGINE_THREAD_EXCEPTION`), the NULL checks of the call, then the
   size. A NULL output where it is legal (`frame_begin` info, `frame_end` / `frame` stats) means "no output", its size
   is not read. `frame_begin`: a refused info size opens no frame. `frame_end`: a refused stats size leaves the frame
   OPEN (call `frame_end` again with a valid size). `frame`: the stats size is checked before the frame is opened.
   `asset_mesh` / `asset_audio`: a refused call writes nothing (they used to zero `*out` before checking the engine);
   a handle or type error still zeroes the accepted prefix. `list_gpus`: the element size is checked before Vulkan is
   touched.
4. **Link names.** The nine functions are exported as `<name>_v16` (object-like macros in `core.h`); sources, function
   pointers and C++ use the documented names. An object file compiled against an earlier header (two-argument
   `get_memory_stats`, ...) fails to link instead of passing a leftover register as the size.
5. **Frozen layouts** (`_Static_assert` in `core/engine_abi.h`): the nested `abyssal_engine_memory_category_stats` /
   `abyssal_engine_memory_physical_stats` and the counts of their arrays (`ABYSSAL_MEMORY_CATEGORY_COUNT` 4,
   `ABYSSAL_RESOURCE_KIND_COUNT` 5): a top-level size cannot re-layout the middle of `memory_stats`;
   `ABYSSAL_ENGINE_GPU_NAME_SIZE` 256; every handle (one `uint64_t`); `AbyssalReturnInfo`, returned **by value** by
   `abyssal_engine_last_error` (written by the callee into caller storage: 4 pointers on every ABI); and on 64-bit
   targets (all shipped ABIs) the v16 size of each negotiated struct. These asserts document the frozen layouts — they
   are 64-bit only and the build does **not** gate on a snapshot entry: `ENGINE_ABI_OUT_SIZE` passes `NULL, 0`, so the
   getters never consult the published-snapshot list and a missing snapshot entry never fails the build. Changing a
   layout fails the build via these asserts (64-bit targets only). When a struct is appended to, the next append must
   pass a per-type snapshot table into `ENGINE_ABI_OUT_SIZE` and add the previous size (offset of its first new field)
   to that type's list; the `_v16` link suffix stays — compatibility is kept by the `_v16` suffix, not by a v17 rename
   (decision D1, Mission 0008).
6. **Not negotiated, documented:** `abyssal_engine_config_init` (void) writes `sizeof(abyssal_engine_config)` and
   `abyssal_engine_create` reads the config only after the `api_version` check; `abyssal_engine_host` has no size of
   its own. Both sizes are frozen (208 / 56 bytes on 64-bit): growing either requires a negotiation first. Input
   descriptions (`*_desc`, events) are read with the layout of the host-wide `api_version` only.

**Points to watch.**
- Input descriptions (`*_desc`, `pass_desc`, events) are inputs, not negotiated outputs: they are read with only
  `config.api_version` gating (checked first by `create`). The engine reads the caller's fields within its own layout
  for that api_version, so a caller-owned input struct grown beyond the engine's layout is read only up to the
  engine's layout — no overflow today, but an over-read risk. Before any caller-owned input struct grows, give it
  the same size-argument treatment or freeze it with a `_Static_assert` (as `config` 208 and `host` 56 bytes on
  64-bit are frozen).
- Test 060 (`tst/060_test_abi_sizes.c`): its success path only checks that the struct prefix is *not* intact
  (that something was written). A one-byte write would pass; it does not compare the written bytes against the
  expected content. Strengthen it before relying on it for a shipped layout.

Migration: pass `sizeof` of the object you hand over (`&stats` -> `sizeof stats`, a pointer `p` -> `sizeof *p`, an array
element -> `sizeof gpus[0]`, a NULL output -> 0). No other behaviour change.

### 8.21 Audio: engine mixer, host device (API v16 additive, Mission 0009)

The engine owns a **software mixer**. With `abyssal_engine_audio_open` (the manual path, still first-class) the
**host owns the audio device** and the engine opens no device, creates no thread and reads no clock. Since
Mission 0010 the host may instead ask the engine to open its own device (§8.22). Declarations: `engine/src/api/engine/audio.h` (included by `engine.h`);
owner side `core/engine_audio.c`, render side `audio/audio_mixer.c`.

**Roles and threads.**

| Function | Who | Thread |
|---|---|---|
| `abyssal_engine_audio_open(engine, desc, &stream)` | host, after `create` | engine thread, outside an acquired frame |
| `abyssal_engine_audio_render(stream, out, frames)` | host audio thread (device callback / stream thread) | **one host thread at a time**, between open and close |
| `abyssal_engine_audio_close(engine)` (also done by `abyssal_engine_destroy`) | host, after its audio thread stopped | engine thread |
| `play`, `stop`, `stop_all`, `pause`, `resume`, `set_volume`, `set_pan`, `set_pitch`, `set_master_volume`, `voice_state`, `get_stats` | application | engine thread |

`render` is the only engine function called off the engine thread: it receives the opaque stream (never the
engine), touches no engine state, never allocates, never locks, never waits and makes no system call
(`check_frame_alloc.sh` rule 7). Option (b), the host pumping `render` from the engine thread into its own
queue, uses the same function and stays valid. The precondition of `close` / `destroy` (no `render` in flight,
none after) is given by the host's thread join / stream close.

**Output and parameters.** Interleaved stereo signed 16-bit, left first, at `desc.sample_rate` (0 = 48000,
[8000, 192000]); `desc.max_voices` voices live at once (0 = 32, at most 256); `desc.reserved` 0. Defaults live in
`engine_tuning` (`audio_sample_rate`, `audio_max_voices`). `abyssal_engine_play_desc`: volume [0, 4], pan [-1, 1],
pitch [1/8, 8], loop, start paused, priority (0-255); `abyssal_engine_play_desc_init` = volume 1, pan 0, pitch 1;
NULL desc = those defaults. Master volume [0, 4] (1 at open). NaN and out-of-range values are
`INVALID_PARAMETER_EXCEPTION`.

**Mix (deterministic, integer).** Step = asset rate / output rate x pitch, 32.32 fixed point, **linear
interpolation** (16-bit fraction) between frame k and k+1; the frame after the last is frame 0 for a loop and the
last frame itself otherwise; a step of exactly 1 reproduces the input bit-exactly. Gains are Q16 computed on the
engine thread: mono assets use the **constant-power** law `left = sqrt((1 - pan) / 2)`, `right = sqrt((1 + pan) / 2)`
(0.7071 each at the centre, integer square root: same bits everywhere), stereo assets the **balance** law (the far
channel is scaled by `1 - |pan|`, the near one stays at unity), then x volume. The render path is integer only
(int32 accumulator per chunk of 256 frames on the stack, int64 products, x master), **saturated** to
[-32768, 32767] (`clipped_samples`). The output is identical in every build (the gate lanes and Clang give the
same golden hash, test 061).

**Voices and stealing.** A one-shot voice ends by itself after its last frame; a loop plays until stopped.
When `max_voices` voices are live (playing or paused), `play` stops the live voice of the **lowest priority not
above its own**, the **oldest started** among equals (`voices_stolen`), and takes its place. When every live voice
has a higher priority, or when every slot still waits for the render side's acknowledgement (render stalled), the
play is refused with `AUDIO_PLAYING_EXCEPTION` (existing status, "Failed to play an audio"), `plays_refused` + 1,
nothing changed. Handles: slot (low 32 bits) + generation (high 32, never 0). `stop` on a voice that already
ended is `RETURN_SUCCESS`; `pause` / `resume` / `set_*` on it are `RESOURCE_INVALID_HANDLE_EXCEPTION`;
`voice_state` reports `ABYSSAL_VOICE_STOPPED`. Id 0, generation 0 or a slot out of range is
`RESOURCE_INVALID_HANDLE_EXCEPTION` everywhere.

**Memory ordering (lock-free mailboxes).** The mixer has `2 x max_voices` slots: `max_voices` may be live, the
other half absorbs voices stopped or stolen whose acknowledgement is pending, so stealing never waits for the
renderer. Per slot:

| Field | Writer -> reader | Ordering |
|---|---|---|
| plain fields (PCM pointer, frames, channels, loop) | engine thread, only while the slot is FREE | published by `play_gen` |
| `play_gen` | engine thread -> renderer | store **release** / load **acquire**: the renderer adopts the voice when it moved |
| `stop_gen` | engine thread -> renderer | release / acquire |
| `done_gen` | renderer -> engine thread | store **release after the last read of that voice's PCM** / load **acquire** before the asset reference is released |
| `gains` (left Q16 | right Q16 << 32, one 64-bit atomic), `step`, `paused`, master | engine thread -> renderer | relaxed, read once per render call; the last value wins |
| render counters | renderer -> engine thread (stats) | relaxed, single writer |

A slot goes back to FREE (asset reference released, plain fields writable) only when `done_gen` equals its
generation; the renderer reads the plain fields only between its acquire of `play_gen` and its release of
`done_gen`. All atomics are lock-free 32 / 64-bit (`_Static_assert`). Acknowledged slots are reclaimed by every
audio call and by `frame_begin` (no allocation).

**Asset lifetime.** Each voice holds **one asset reference** from `play` until the render side acknowledged its
end (natural end, stop, steal, close). `release_asset` by the application does not stop a sound;
`unload_unused_assets`, the cache limit and the budget eviction never free PCM a voice may still read; the PCM is
freed only after `done_gen` (test 062 with an allocator that poisons every released block). `close` and
`destroy` (which closes the mixer before the asset layer) release every voice reference.

**Memory.** `open` makes **one** allocation in `ABYSSAL_MEMORY_AUDIO` (owner slots + stream, 64-byte aligned,
about 10.7 KiB for 32 voices), refusable by the CONTROLLED budget with the refusal sequence and the reclaimers
(`MEMORY_BUDGET_EXCEEDED_EXCEPTION` / `MEMORY_ALLOCATION_EXCEPTION`, nothing kept); `close` frees it. `play`, the
setters, `stop`, the reclaim and `render` allocate nothing (tests 062 `--wrap` and counting allocator, 016 frame
path). The voice table is fixed at open: the real-time render path cannot follow a table that grows (CONVENTIONS
7.8 exception, max_voices is a CPU bound of the audio thread).

**Statistics.** `abyssal_engine_audio_get_stats(engine, stats, stats_size)` is size-negotiated (§8.20; v16 layout 80
bytes, frozen in `engine_abi.h`; plain link name: a new function has no stale object). All zero when the mixer is
not open. `audio_desc` and `play_desc` are inputs frozen at 16 bytes (`_Static_assert`) with reserved fields.

**API version.** Still **16**: new functions and types only, no existing signature, struct or enum value changed,
no field added to `abyssal_engine_config` (frozen, no size argument: the host passes the audio parameters to
`audio_open`). Consequence: `app.init` runs inside `create`, before the host can open the mixer: start sounds from
`update` (`play` before open is `ENGINE_STATE_EXCEPTION`).

**Hosts.** Since Mission 0010 both platforms use the engine-owned device (§8.22). PC:
`abyssal_platform_glfw_audio_start(engine, config, &audio)` calls `abyssal_engine_audio_open_device(SYSTEM)`; when no
device opens (`AUDIO_INIT_EXCEPTION`) or with `--no-audio` / `config.silent` it logs
`Audio: no output device (<reason>): running silent`, opens the **manual** stream and a host thread pumps `render`
in real time into a discarded buffer (voices progress and end as with a device). `abyssal_platform_glfw_audio_stop`
(before `destroy`) suspends (drains) the owned device or joins the pump thread; the mixer stays open until `destroy`.
The OpenAL backend of `platform/glfw` and `platform/android/src/android_audio.c` are removed. Android: the engine's
miniaudio adapter selects AAudio (else OpenSL ES); `android_bridge.c` does not open audio yet.

**Out of scope, follow-ups.** Streaming of long music: today the whole file is decoded (a 3-minute stereo track at
48 kHz is about 33 MiB of AUDIO). Proposed shape: an asset type `ABYSSAL_ASSET_AUDIO_STREAM` decoded by the engine
thread into a ring of fixed blocks (e.g. 4 x 16384 frames, AUDIO), refilled at `frame_begin` (never by the render
thread), the voice reading the ring with the same mailbox protocol plus a `filled_frames` counter (release /
acquire), and an underrun counter in `audio_stats`. Spatial 3D audio, effects, buses, hot reload: out of scope.

### 8.22 Audio: engine-owned device (API v16 additive, Mission 0010)

The engine can own the audio **device library** (miniaudio 0.11.26, vendored, MIT-0 / Unlicense) behind a private
seam, so the library can be replaced by changing one folder (`engine/src/audio/device/`). The **host still decides**:
it opens, suspends, resumes and closes audio; window, clock and file IO stay host-owned. No miniaudio type, macro or
symbol is visible outside `audio/device/audio_device.c` (`MA_API static`, one translation unit).

**API (additive, v16).** Declared in `engine/src/api/engine/audio.h`:

| Function | Thread | Effect |
|---|---|---|
| `abyssal_engine_audio_open_device(engine, desc, backend)` | engine thread, outside an acquired frame | negotiate the device (stereo S16, `desc.sample_rate` requested, 0 = device default) WITHOUT callbacks, open the mixer at the **actual** rate, start the device |
| `abyssal_engine_audio_device_suspend(engine)` / `_resume` | engine thread | stop and drain / restart the callbacks; voices keep their positions; idempotent |
| `abyssal_engine_audio_get_device_info(engine, info, size)` | engine thread, any state | backend, actual rate, `has_device`, sticky `events`, compiled `backend_mask`, device `name[256]`, OS `driver[32]`; size-negotiated (§8.20; v16 layout 308 bytes, frozen in `engine_abi.h`) |
| `abyssal_engine_audio_close(engine)` / `abyssal_engine_destroy` | engine thread | stop and drain the device, close it, then free the mixer |

Backends: `ABYSSAL_AUDIO_BACKEND_MANUAL` (0, only through `abyssal_engine_audio_open`: the host pulls with
`render`), `SYSTEM` (1, physical output: miniaudio tries WASAPI / PulseAudio / ALSA / AAudio / OpenSL ES in its priority
order, **never** the null backend), `NULL` (2, miniaudio's clocked null device: tests and headless runs). There is no
implicit fallback: a failed `SYSTEM` open returns `AUDIO_INIT_EXCEPTION` and the host chooses (the GLFW host falls back to
the manual stream and its own clock). The selection never changes while open. No stream is returned for an owned
device: the host never calls `render` on it (`open` / `open_device` while audio is open is `ENGINE_STATE_EXCEPTION`).
Errors: `INVALID_PARAMETER_EXCEPTION` (backend, `desc`), `ENGINE_STATE_EXCEPTION`, `MEMORY_BUDGET_EXCEEDED_EXCEPTION` /
`MEMORY_ALLOCATION_EXCEPTION`, `AUDIO_INIT_EXCEPTION`; every failure rolls back in reverse order (nothing left open,
AUDIO accounting unchanged, test 065).

**Threads and shutdown.** miniaudio owns the device thread. Its data callback (`device_data`) does exactly one thing:
admit one pull with a single lock-free compare-and-swap on `pull_gate` (ARMED -> ARMED | IN_FLIGHT, acquire), call
the engine trampoline (`device_pull` -> `abyssal_engine_audio_render`), clear IN_FLIGHT (release). `stop_and_drain`
clears ARMED (acq_rel: no future pull is admitted), stops the backend, then waits until IN_FLIGHT is clear: after it
returns no pull is running and none will start, so the owner frees the mixer and slots with no host precondition
(the use-after-free host rule of §8.21 does not exist on this path). Refused callbacks output silence (miniaudio
pre-silences). Tests: 063 (a pull parked in flight blocks the drain), 065 (destroy with a running device), the
Android on-device test.

**Quarantine (unconfirmed stop).** The gate protects the MIXER whatever the backend does, but the device block
(gate, `ma_device`) must outlive every callback. A stop is *confirmed* when `ma_device_stop` succeeds and the
backend really stopped; it is *unconfirmed* when `ma_device_stop` fails, or on AAudio when the stream is already
`DISCONNECTED` (miniaudio then returns success without stopping or waiting). After an unconfirmed stop the engine
runs a bounded settle check: the device counts as drained only when no callback is running and none entered during
a whole window of 2 device periods + 10 ms, tried at most 10 times (about 0.3 s at 10 ms periods). Otherwise the
device is **quarantined**: `ABYSSAL_AUDIO_DEVICE_LOST` is set, `device_resume` is refused, `device_suspend` /
`audio_close` / `destroy` return or log `AUDIO_PLAYING_EXCEPTION`, and the device block is **kept** (never
uninitialised nor freed, still counted in AUDIO, reported as live memory at destroy) instead of being freed under
a callback. Audio itself is closed (mixer freed: safe behind the closed gate); the host may open audio again (a
new device). This trades a bounded leak for the absence of a use-after-free; it relies on the backend eventually
stopping its thread (or the process exiting). Test 066 injects both cases through a compile-time seam replaced
only in its own translation unit (`AUDIO_DEVICE_BACKEND_STOP`, no symbol in the library).

**Memory.** `open_device` makes one more AUDIO allocation: the adapter plus a bounded arena (16 KiB null, 256 KiB
system) that serves **every** miniaudio allocation through `ma_allocation_callbacks`; the arena is mutex-protected
because miniaudio may allocate or free on its own threads (bootstrap, reroute), which must never reach the
owner-only engine accounting. Exhaustion fails the open cleanly; nothing spills to libc. OS audio services allocate
outside these hooks (not accounted).

**Real-time boundary (gate rule 7).** The rule covers OUR render path: the mixer (compiled alone, only `memset`
imported), the data callback and the trampoline (body checks, negative controls committed in
`tst/check_audio_render.sh` and `tst/check_frame_alloc.sh`). miniaudio's internals are a documented exception
(`audio/device/README.md`): WASAPI waits on events, the null backend uses timers, AAudio reopens a stream on reroute
(may allocate from the arena), the arena takes a mutex on miniaudio's threads. On UCRT64 no allocation callback was
observed in 200 ms of steady null and WASAPI playback; that is an observation, not a guarantee.

**Device events.** `events` is sticky and advisory: `ABYSSAL_AUDIO_DEVICE_LOST` (stopped or interrupted while
armed), `ABYSSAL_AUDIO_DEVICE_REROUTED` (the backend moved the stream, e.g. default device change). They are polled
with `get_device_info` (no new status, no event-queue entry: the device thread may not touch the engine queue). A
host that sees LOST closes and reopens.

**Silent behaviour (one rule for every host).** The engine never synthesises time. On the manual path the host
advances voices by exactly the frames it passes to `render` (silent hosts pump `render` into a discard buffer at
their own clock, as the GLFW host does); test 065 checks N frames rendered = N frames advanced with no voice.

**Build.** `audio/device/audio_device.c` is in `engine/CMakeLists.txt`, `engine/bld/Makefile_engine` and
`platform/android/CMakeLists.txt`; miniaudio is compiled with `MA_NO_DECODING`, `MA_NO_ENCODING`, `MA_NO_ENGINE`,
`MA_NO_NODE_GRAPH`, `MA_NO_RESOURCE_MANAGER`, `MA_NO_GENERATION` and only the WASAPI, PulseAudio, ALSA, AAudio,
OpenSL ES and null backends. Version, upstream hashes and the local patches of the vendored header are listed in
`audio/device/README.md`; `vendor/LICENSE` is the unmodified upstream notice.

### 8.23 Audio quality, LOW spatial and the optional Steam Audio backend (API v16 additive, Mission 0011)

**Settings.** `abyssal_engine_audio_settings` (48 bytes, `size` first, size-negotiated input: a size inside a field,
or a non-zero unknown tail, is `INVALID_PARAMETER_EXCEPTION`; missing tail fields keep the current request) carries
`features` (SPATIAL, HRTF, OCCLUSION, AIR_ABSORPTION, TRANSMISSION, REVERB, PATHING), `max_simulated_sources`,
`simulation_rate_hz`, `reflection_mode`, `reverb_mode`, `reflection_rays`, `reflection_bounces`, `reserved[4]` (0).
Levels: OFF 0 (default at create), LOW 1 (SPATIAL), MEDIUM 2 (+ HRTF, direct simulation), HIGH 3, ULTRA 4, CUSTOM 255
(derived only). 0 budget fields resolve to `engine_tuning` (16 sources, 20 Hz, 4096 rays, 2 bounces).

| Function | Thread | Effect |
|---|---|---|
| `abyssal_engine_audio_get_preset(engine, level, out)` | engine thread, any state | the resolved bundle of a level (CUSTOM refused); output size negotiated |
| `abyssal_engine_audio_set_settings(engine, s)` / `_set_quality(engine, level)` | engine thread | validate (dependency matrix; nothing changes on refusal), record the request, recompute the effective settings; a request needing a larger spatial context than the open one is `ENGINE_STATE_EXCEPTION` (open-time capacity) |
| `abyssal_engine_audio_get_settings(engine, requested, effective)` | any | both sizes checked before any write; NULL pair refused |
| `abyssal_engine_audio_get_quality(engine, &level)` | any | level DERIVED from the effective settings (CUSTOM when they match no preset) |
| `abyssal_engine_audio_get_capabilities(engine, caps, size)` | any | features an all-features request would get now, `steam_audio_version` (0 when not loaded), reasons |

**Effective = requested AND available**, recomputed at `frame_begin`, by the setters, at audio open / close and when
the overflow latches; a change republishes every live voice (adopted at the next render, relaxed mailboxes). Reasons:
NOT_COMPILED, LIBRARY_MISSING, SPATIAL_CONTEXT_BUSY (one spatial context per process), BUDGET,
SPATIAL_MEMORY_OVERFLOW (owner engine only) and SPATIAL_INIT_FAILED (library loaded, an SDK create failed at open). Features of later stages (occlusion, reflections, reverb, pathing) are
NOT_COMPILED in 0011: unprobed Steam Audio paths are never created.

**OFF / LOW.** OFF ignores poses: `abyssal_engine_play_spatial` renders exactly like `abyssal_engine_audio_play` with the
same desc (goldens 061/062 unchanged). LOW (owner thread, no Steam Audio): inverse-distance attenuation clamped to
`audio_spatial_min_distance` / `_max_distance` (1 m / 50 m) and a constant-power pan from the listener's right axis,
both folded into the voice's Q16 gains (integer render path).

**HRTF (optional backend).** `audio/steam/audio_steam.c` is built with CMake `ABYSSAL_AUDIO_STEAM=ON` / Makefile
`AUDIO_STEAM=1` (default `audio_steam_none.c`). It **loads** `phonon.dll` / `libphonon.so` at run time (never linked; the
application ships the library next to it); only the Apache-2.0 headers 4.8.1 are vendored (`src/audio/steam/vendor`).
At audio open with HRTF requested: one budget-admitted AUDIO arena (`engine_tuning.audio_steam_arena_bytes_{16,32,64}`,
18 / 20 / 24 MiB: rounded-up ceilings of the measured 48 kHz / 512-frame peaks, `engine/tst/probes/steam_audio_sdk.md`),
then context, default HRTF and min(sources, voices) bilinear binaural effects. A failed SDK create (library loaded)
gives SPATIAL_INIT_FAILED, never LIBRARY_MISSING: drained, the partial generation is released and retired; if a
callback is still inside the allocator gate it is pinned instead (reported as SPATIAL_CONTEXT_BUSY) and released by
`abyssal_engine_audio_close` once it drains. **A close that cannot drain** (an admitted call never left within
`engine_tuning.audio_steam_drain_polls`) returns `AUDIO_PLAYING_EXCEPTION`: the mixer is closed, but the generation
(slot, descriptor, arena, SDK objects) and the mixer block it reads stay pinned and counted in AUDIO; every later
`abyssal_engine_audio_close` (audio closed or reopened) retries the drain and, once it drains, releases all of it
and frees the slot (an open meanwhile gets SPATIAL_CONTEXT_BUSY). `abyssal_engine_destroy` makes the same retry;
if it still cannot drain, the generation is **abandoned** like a quarantined device: one WARNING, arena, mixer
block and library kept (reported as live AUDIO memory at destroy, never freed under an admitted call), and the
process slot stays busy, so any later spatial open in this process gets SPATIAL_CONTEXT_BUSY. Render: a binaural voice is resampled to mono float per 512-frame block, rendered by
`iplBinauralEffectApply`, converted back to the int32 accumulator (one block of latency; float on this path: not
bit-exact across CPUs). Rule 7: `tst/check_audio_render.sh` allows `{memset} U {ipl*Apply}` only.

**Arena overflow (audit rows X6, X8).** The SDK allocator callbacks never return NULL (NULL is process-fatal: Windows
`0xE06D7363`, Android SIGABRT). A full arena spills to `malloc` with a header (the only C-library allocator calls of
`src/audio/steam`, `tst/check_frame_alloc.sh` section 8); a failing spill `malloc` writes `Steam Audio spill allocation
failed.` and aborts. Spill bytes are charged to AUDIO by SAMPLING (frame_begin, frame_end, memory statistics, peaks
reset, open / close): never vetoed, never a second charge; an overrun they start has the cause `spill` and
`last_overrun_infra` stays NONE. The first sampled spill latches, for the rest of that spatial generation, the
field-identical LOW (SPATIAL requested) or OFF bundle with SPATIAL_MEMORY_OVERFLOW and one WARNING line; both setters
stay degraded until the audio is closed.

**OPEN POINT (spill sampling vs. CONTROLLED admission).** `engine_audio_sample_spill` runs at the sampling points
above, not on ordinary allocations: a spill made on another thread between two samples is not yet in AUDIO / total
when `memory_reserve` admits a CONTROLLED allocation, so that admission can succeed against a stale AUDIO / total.
Latent for the probed HRTF path (every create, hence every spill, runs on the owner thread inside audio open, which
samples right after). It must be solved (e.g. sample the ledger inside `memory_reserve` for AUDIO and total) before
any SDK path that allocates off the owner thread is enabled (reflections / simulation, stage 4). `abyssal_engine_memory_stats` gains, at its end, `spatial_overflow_current_bytes`,
`_peak_bytes`, `_total_bytes`, `_allocations`, `_frees` (688 bytes; the first v16 layout, 648 bytes, stays an accepted
published snapshot, §8.20).

**Tests.** 067 (pure model), 068 / 069 (LOW, quality API, OFF bit-identity), 070 (allocator bridge, SDK-free, with
committed mutants as negative controls), 071 (real library, skipped with 77 when absent; required when
`ABYSSAL_STEAM_AUDIO_LIBRARY_DIR` is given to CMake or the environment), Android `run_device_tests.sh` (030, 031, 070,
071 with `libphonon.so` pushed when `ABYSSAL_STEAM_AUDIO_LIBRARY_DIR` is set), and the SDK probe
`tst/probes/run_steam_audio_sdk.py` (sizes, alignments 16..4096, size 0, NULL / malloc-failure child processes).
Quality Gate (`engine/tst/run_gate.sh`, `docs/CONVENTIONS.md` section 5): the 071 skip is an allowed optional-SDK skip,
even with `GATE_REQUIRE_GPU=1`, only when no library directory is configured; the summary then states that the Steam
Audio SDK lane was SKIPPED (SDK absent). With `ABYSSAL_STEAM_AUDIO_LIBRARY_DIR` configured, a skip or failure of 071
fails the gate.
