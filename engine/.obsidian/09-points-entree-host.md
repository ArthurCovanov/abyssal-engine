# Points d'entrée host — PC et Android

## PC — `abyssal_platform_glfw_run_app(argc, argv, &desc, &app)`

Le runtime PC expose ce point d'entrée : parsing CLI, `chdir` à la racine du jeu (parent de `bin/`), `load_settings` (défauts < INI < CLI), chargement des shaders SPIR-V, fenêtre GLFW, mise en file de `SURFACE_CREATED`, `fill_host` (pont WSI, dont `host.thread_id`), `abyssal_engine_create` avec `config.app` (l'init de l'app charge ses shaders et crée ses pipelines), boucle `poll_events` → `abyssal_engine_frame`, teardown (`abyssal_engine_destroy` puis `shutdown`).

Codes de sortie : 0 / 1 / 2.

### Options CLI du démon (`bin/main.exe`)

`--config <path>`, `--gpu-id=VVVV:DDDD`, `--gpu-instance=N`, `--gpu=<name>`, `--gpu-calculation=0|1`, `--debug[=0|1]`, `--list-gpus`, `--help`, `--max-frames N`, `--windowed`, `--resizable`, `--surface-cycle N`, `--resize-test`, `--stats`

- `--list-gpus` : affiche `<index>\t<vendor>\t<device>\t<name>` et quitte (code 0).
- Missing shader files → exit code 1.
- `--bogus` → exit code 2 (`CLI_EXIT_USAGE`).

## Android — `abyssal_android_app`

Le runtime Android possède la boucle (`android_main`, un `abyssal_engine_frame` par itération, `clock_gettime(CLOCK_MONOTONIC)`) et le cycle de vie des surfaces (`APP_CMD_INIT_WINDOW` → `SURFACE_CREATED`, `APP_CMD_TERM_WINDOW` → `SURFACE_DESTROYED` délivré immédiatement, `APP_CMD_PAUSE/RESUME` → arrêt/reprise des frames, touche Retour → `QUIT`).

L'application fournit ses callbacks via le symbole `abyssal_android_app(const abyssal_android_context* assets, abyssal_engine_app* app)` (`platform/android/src/android_app.h`). Le thread `android_main` est le seul à appeler l'engine (`host.thread_id` = `gettid()` pour la vérification de thread en mode debug).

## Liens

- [[01-architecture]] — couches et frontières
- `docs/architecture.md` §4 — surface lifecycle, Android host (§4.1)
- `docs/engine-contract.md` — contrat externe (INI / CLI)
- `platform/glfw/src/runtime/glfw_main.c` (PC)
- `platform/android/src/android_bridge.c` (Android, dépôt séparé)

> **Source** : `docs/architecture.md` (§4, §4.1), `README.md`. `platform/android/` est un dépôt git séparé.
