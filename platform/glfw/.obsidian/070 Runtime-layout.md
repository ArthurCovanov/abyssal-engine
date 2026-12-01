# Disposition runtime — `platform/glfw`

## Arbre attendu à côté de l'exécutable (`<game>/`)

```
<game>/
    bin/main.exe            (+ DLLs)
    etc/config.ini          configuration moteur (lue, jamais écrite)
    res/shaders/*.spv       shaders SPIR-V de l'app (générés à la build, gitignoré)
```

Quand `bin/main.exe` (via `abyssal_platform_glfw_run_app()`) démarre, le runtime PC **change son répertoire de travail vers le parent du répertoire contenant l'exécutable** (`<game>/`). Tous les chemins relatifs des ressources se résolvent depuis là.

## `etc/config.ini` (exemple actuel)

```ini
[app]
version=alpha-0.1
debug=1
[graphics]
gpu=Intel(R) Iris(R) Xe Graphics
gpu_id=
gpu_instance=0
gpu_calculation=0
```

Sections reconnues : `[app]` (`version`, `debug`) et `[graphics]` (`gpu`, `gpu_id`, `gpu_instance`, `gpu_calculation`). Les sections inconnues (ex. `[locales]`, `[fonts]`) sont ignorées par le moteur — elles appartiennent au launcher ou au jeu.

## Priorité de résolution

`built-in defaults < etc/config.ini < arguments de ligne de commande`.

## Shaders

L'app possède son code GLSL sous `demo/shaders/` (ce vault) ou `src/shaders/` (jeu séparé), compilé en `res/shaders/*.spv`. Au runtime, l'app lit chaque `.spv` via `abyssal_platform_glfw_read_file()` / `abyssal_platform_glfw_load_shaders()` et passe les descriptions à `abyssal_engine_create_graphics_pipeline()`, typiquement dans son callback `init` (exécuté à l'intérieur de `abyssal_engine_create`).

## Sélection GPU

1. si `gpu_id` est défini : prend le `gpu_instance`-ième périphérique dont le `vendorID:deviceID` correspond ;
2. sinon si `gpu` est un nom non vide : premier périphérique avec ce nom exact ;
3. sinon (ou si le périphérique demandé est introuvable / non adapté) : warning sur `stderr` et repli sur le premier périphérique adapté.

Une ligne est affichée sur `stdout` : `Using GPU: <name> (<vendorID>:<deviceID> instance <N>)`.

## Source

- `src/runtime/glfw_main.c` (`chdir_to_game_root`)
- `etc/config.ini`
- `docs/engine-contract.md` §1 (layout), §3 (config INI), §4 (CLI), §5 (`--list-gpus`), §6 (sélection GPU)
