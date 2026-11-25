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
> `destroy`), API version 3 (shaders fournis par l'app).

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
loop, no clock, **no file IO**. The host supplies settings, **SPIR-V blobs**,
memory and one `abyssal_engine_frame` call per displayed frame.

**API version:** `ABYSSAL_ENGINE_API_VERSION` is **3**. Bumped from 2 when
`resources_dir` and `host.read_file` were removed and `config.shaders` was added
(app supplies SPIR-V; engine owns the pipeline). `abyssal_engine_config.api_version`
must match.

### 8.1 Config and host fields (API v3)

`abyssal_engine_config` (after `abyssal_engine_config_init`):

| Field | Role |
|---|---|
| `api_version` | Must be `ABYSSAL_ENGINE_API_VERSION` (3). |
| `settings` | Resolved INI/CLI settings (`abyssal_engine_settings`). |
| `shaders` | `abyssal_engine_shaders { vertex, fragment }` of `abyssal_engine_shader_blob { const uint32_t* code; size_t size_bytes; }`. |
| `sim_step_ns` | Fixed timestep; 0 = 16 666 667 (60 Hz). |
| `max_steps_per_frame` | Catch-up clamp; 0 = 5. |
| `max_pending_events` | Input queue capacity; 0 = 256. |

`resources_dir` is **removed** (API v2 field). Paths to `.spv` files are a host /
platform concern, not an engine config field.

`abyssal_engine_host` callbacks: `user`, `present`, `log`, `vk_instance_extensions` /
`vk_instance_extension_count`, `vk_create_surface`. There is **no** `read_file`
(removed in API v3). File loading lives in the platform
(`abyssal_platform_glfw_read_file` / `load_shaders`) or, on Android, in the
Android platform via `AAssetManager` → the same blobs.

### 8.2 Shader blobs at create

Validation at `abyssal_engine_create` (and reflected in `query_memory` size = 0
when invalid):

* each blob: `code != NULL`, `size_bytes >= 20`, `size_bytes % 4 == 0`,
  first word == SPIR-V magic `0x07230203` (`ABYSSAL_SPIRV_MAGIC`);
* both stages valid, or both empty; empty allowed **only** for a headless host
  (`vk_create_surface == NULL`);
* only one stage, or empty shaders with a surface host →
  `GRAPHICS_SHADER_EXCEPTION`.

On success, create **copies** the SPIR-V words into the engine memory block
(`query_memory` accounts for them). The host may free its buffers immediately
after create (`abyssal_platform_glfw_free_shaders` on PC).

The GPU pipeline (`VkShaderModule`, layout, render pass, pipeline) is built from
those copies at the first `ABYSSAL_EV_SURFACE_CREATED`. A module the driver
rejects fails that frame with `GRAPHICS_SHADER_EXCEPTION` (engine stays usable;
a later surface create can retry).

`GRAPHICS_SHADER_EXCEPTION` is a new status code appended at the end of
`ENGINE_EXCEPTIONS` in `core/engine_exceptions.h` ("Shader code missing or not
valid SPIR-V"). Existing numeric codes are unchanged.

### 8.3 v0 shader interface contract

The engine builds **one** fixed pipeline shape (not a material system). Apps must
match this contract; the canonical text is the `v0 SHADER INTERFACE CONTRACT`
comment in `engine/src/api/engine.h`. Summary:

* entry point `"main"` in both stages;
* no vertex buffer / attributes: vertex shader uses `gl_VertexIndex`; engine
  draws 3 vertices, 1 instance, `TRIANGLE_LIST`, once per rendered frame
  (one triangle);
* push constants, vertex stage only, offset 0, 8 bytes:
  `layout(push_constant) uniform Push { float angle; float aspect; };`
  (`angle` = interpolated sim angle in radians, `aspect` = swapchain width/height);
* no descriptor set, texture, or UBO;
* one colour attachment (location 0), no depth/stencil, no blending, 1 sample;
* rasterizer: fill, cull back, front face **clockwise**;
* dynamic viewport and scissor = whole swapchain extent.

### 8.4 Typical PC sequence

Typical PC sequence with `libabyssal_platform_glfw`:

1. **Settings**: `abyssal_platform_glfw_load_settings` (defaults < INI < CLI) fills
   `abyssal_engine_settings`; then `abyssal_engine_config_init` and copy settings
   into `abyssal_engine_config` (timestep knobs, ...).
2. **Shaders**: `abyssal_platform_glfw_load_shaders(vert_path, frag_path, &config.shaders)`
   (paths relative to `<game>/`, e.g. `res/shaders/triangle.vert.spv`).
3. **Memory**: `abyssal_engine_query_memory(&config)` (pure: no OS/Vulkan call) →
   host allocates one block → `abyssal_engine_memory { base, size }`.
4. **Create**: `abyssal_engine_create(host, config, memory, &engine)` — CPU state
   only; no Vulkan call, no allocation, no file IO; copies settings strings and
   shader words. Host callbacks (`present`, `log`, `vk_create_surface`, instance
   extensions) are copied by value. Then `abyssal_platform_glfw_free_shaders`.
5. **Loop**: platform `poll_events` → build `abyssal_engine_event[]` →
   `abyssal_engine_frame(engine, now_ns, events, count, &stats)`. The engine
   processes surface lifecycle (`ABYSSAL_EV_SURFACE_*`), quit, input; advances
   the fixed timestep; builds the pipeline on first `SURFACE_CREATED`; renders
   and presents inside the call (Vulkan hosts leave `host.present` NULL).
6. **Teardown**: `abyssal_engine_destroy(engine)` while the native window still
   exists, then `abyssal_platform_glfw_shutdown`, then free the host memory block.

Or, for a self-contained executable: pass
`abyssal_platform_glfw_app { title, vertex_shader_path, fragment_shader_path }`
to `abyssal_platform_glfw_main(argc, argv, &app)`.

GPU enumeration without a window: `abyssal_engine_list_gpus` (engine) or
`abyssal_platform_glfw_print_gpus` (PC `--list-gpus` formatting, section 5).

* A game may link `libabyssal_engine` and `libabyssal_launcher` **in one
  process**: the launcher UI runs first, then the engine runs in the same process.
* Status vocabulary is `AbyssalReturnCode` / `abyssal_engine_status`
  (`RETURN_SUCCESS` and the X-macro tables). Process exit codes 0/1/2 remain an
  app / `abyssal_platform_glfw_main` concern.
* Config keys (section 3) and engine-facing command-line options (section 4) are
  unchanged; PC-only flags are listed under "PC runtime options".

Public API and build/install instructions: see the
[README](../README.md#library-libabyssal_engine).
