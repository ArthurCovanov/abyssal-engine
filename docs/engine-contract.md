# Abyssal Engine - external contract

This document is the single schema shared by the engine (`bin/main.exe`, or any
game linking `libabyssal_engine`) and any external tool that drives it (the
standalone launcher, scripts, CI). The shared surface is the file, the command
line and the `--list-gpus` output described here. A tool that follows this
document can start, configure and query the engine. The optional library form
(section 8) adds a C API but does not change this contract.

> **Français (résumé)** : ce document est le contrat entre le moteur et les
> outils externes (lanceur). Il décrit le fichier de configuration INI, les
> arguments de ligne de commande, la sortie de `--list-gpus` et l'ordre de
> priorité *valeurs par défaut < fichier < ligne de commande*. Le moteur peut
> aussi être utilisé comme bibliothèque `libabyssal_engine` (section 8), avec
> les mêmes fichiers et réglages.

## 1. Runtime layout

```
<game>/
    launcher.exe            optional, standalone launcher (separate project)
    bin/main.exe            engine demo or game executable (+ its DLLs)
    etc/config.ini          engine configuration (this contract)
    etc/launcher.ini        optional, launcher-only settings (not read by the engine)
    res/...                 game resources (shaders, audio, ...); launcher
                            resources live under res/launcher/
```

With `bin/main.exe` (and `abyssal_engine_main()`), at start-up the engine changes
its working directory to the parent of the directory holding the executable
(`<game>/`). Every relative resource path is resolved from there.

When the engine is used as a library, the game chooses its root (`base_dir`) and
its resources directory (`resources_dir`, default `res` under `base_dir`); see
section 8. The engine does not ship game resources: the shaders it needs are
provided by the caller (the generic default set is installed under
`<prefix>/share/abyssal_engine/res/shaders` for tools and demos).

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
| `[fonts]`    | `launcher_font_path`             | path                             | `""`    | Kept for the launcher; not used by the engine. |
| `[fonts]`    | `launcher_font`                  | string                           | `""`    | idem |
| `[fonts]`    | `launcher_main_window_font_path` | path                             | `""`    | idem |
| `[fonts]`    | `launcher_main_window_font`      | string                           | `""`    | idem |
| `[graphics]` | `gpu_id`                         | `VVVV:DDDD` (hex vendorID:deviceID) | unset | Preferred GPU identity. |
| `[graphics]` | `gpu_instance`                   | integer >= 0                     | `0`     | 0-based rank among the devices that share the same `gpu_id`. |
| `[graphics]` | `gpu`                            | string (device name)             | `""`    | Human readable name. Used for selection only when `gpu_id` is absent (first device with that exact name). |
| `[graphics]` | `gpu_calculation`                | `0` / `1`                        | `0`     | Prefer GPU compute. |
| `[locales]`  | `lang`                           | locale code, e.g. `en_US`        | `en_US` | Active language. |
| `[locales]`  | `langs`                          | comma separated codes            | `en_US` | Available languages. |

`VVVV` and `DDDD` are the `vendorID` / `deviceID` of `VkPhysicalDeviceProperties`,
written as hexadecimal (case-insensitive on input, 4 lower-case digits on output
of `--list-gpus`; values above `0xFFFF` are written with as many digits as needed).

An invalid `gpu_id` value is reported on stderr and ignored.

## 4. Command line

```
main.exe [options]
```

Value options accept both `--opt=value` and `--opt value`.

| Option                     | Effect |
|----------------------------|--------|
| `--config <path>`          | Config file to read. Default: `etc/config.ini` relative to `<game>/`. A **relative** `<path>` is resolved against the working directory of the caller (the directory the engine was started from), before the engine changes directory. Tools should pass an absolute path. |
| `--gpu-id=VVVV:DDDD`       | Overrides `[graphics] gpu_id`. |
| `--gpu-instance=N`         | Overrides `[graphics] gpu_instance`. |
| `--gpu=<name>`             | Overrides `[graphics] gpu`. |
| `--gpu-calculation=0\|1`   | Overrides `[graphics] gpu_calculation`. |
| `--lang=<code>`            | Overrides `[locales] lang`. |
| `--debug[=0\|1]`           | Overrides `[app] debug` (`--debug` alone means `1`). |
| `--list-gpus`              | Print the GPU list (section 5) and exit. No window is opened. |
| `--help`                   | Print usage on stdout and exit 0. |

GPU options given on the command line replace the GPU selection of the config
file as a whole: `--gpu-id` discards the file's `gpu_id`; `--gpu` (without
`--gpu-id`) discards the file's `gpu_id` too, so the name is used.
`--gpu-instance` only replaces the instance.

Exit codes: `0` success, `1` runtime failure (e.g. Vulkan unavailable for
`--list-gpus`, or Vulkan/window initialisation failure when running the engine:
a message is printed on stderr), `2` command-line error (unknown option, missing
or invalid value; a message and the usage are printed on stderr). These values
are the `ABYSSAL_ENGINE_OK` / `ABYSSAL_ENGINE_FAILURE` / `ABYSSAL_ENGINE_USAGE`
return codes of the library (section 8).

> **Change**: `bin/main.exe` used to return `0` after printing an initialisation
> error; it now returns `1`.

## 5. `--list-gpus` output

The engine creates a plain `VkInstance` (no surface extension), enumerates the
physical devices, destroys the instance and exits with code `0`.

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

## 8. Library mode

Games may link the engine as a library, `libabyssal_engine`
(`abyssal_engine_api.h`), instead of running `bin/main.exe`. The library
implements the same behaviour: the same config file, the same command line
(section 4), the same GPU selection (section 6), the same `--list-gpus` output
(section 5).

* A game may link `libabyssal_engine` and `libabyssal_launcher` **in one
  process**: the launcher UI runs first, then the engine runs in the same process.
  No separate engine process is started in that case.
* `abyssal_engine_main(argc, argv)` is the whole behaviour of `bin/main.exe`.
  `abyssal_engine_create()` / `abyssal_engine_run()` / `abyssal_engine_destroy()`
  split it into steps; `options.base_dir`, `options.config_path`,
  `options.resources_dir` and `options.argc/argv` replace the executable-relative
  defaults of section 1.
* **Resources directory**: the shaders (`shaders/triangle.vert.spv`,
  `shaders/base.frag.spv`) are provided by the caller, in `resources_dir`
  (default `res` under `base_dir`). The engine no longer assumes a fixed `res/`
  location next to the executable. Game assets always belong to the game.
* Return codes: `ABYSSAL_ENGINE_OK` (0), `ABYSSAL_ENGINE_FAILURE` (1),
  `ABYSSAL_ENGINE_USAGE` (2), the same values as the exit codes of section 4.
* Config keys (section 3) and command-line options (section 4) are unchanged.

Public API and build/install instructions: see the
[README](../README.md#library-libabyssal_engine).
