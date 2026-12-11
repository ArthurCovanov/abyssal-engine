# API publique — `src/api/platform_glfw.h`

L'en-tête est installé sous `<prefix>/include/abyssal_platform_glfw/platform_glfw.h`. Toutes les fonctions vivent sur le thread qui a appelé `init` (thread engine).

## Gestion du cycle de vie de la plateforme

| Fonction | Rôle |
|----------|------|
| `abyssal_platform_glfw_config_init()` | Remplit les défauts (`title = "Abyssal"`, `fullscreen = 1`, `width/height = 1280x720`, `resizable = 0`, `event_capacity = 1024`) |
| `abyssal_platform_glfw_init()` | `glfwInit`, fenêtre, callbacks ; met en file `SURFACE_CREATED`. Une seule allocation. Erreurs possibles : `NULL_POINTER_EXCEPTION`, `WINDOW_LAYER_EXCEPTION`, `MEMORY_ALLOCATION_EXCEPTION` |
| `abyssal_platform_glfw_shutdown()` | `glfwDestroyWindow` + `glfwTerminate` + free. Appeler **après** `abyssal_engine_destroy`. NULL = no-op |

## Host (pont vers le moteur)

| Fonction | Rôle |
|----------|------|
| `abyssal_platform_glfw_fill_host()` | Remplit `abyssal_engine_host` : `vk_instance_extensions` (via `glfwGetRequiredInstanceExtensions`), `vk_create_surface` (wrapper `glfwCreateWindowSurface`), `thread_id`, `present`/`log` = NULL |

## Événements et horaire

| Fonction | Rôle |
|----------|------|
| `abyssal_platform_glfw_poll_events()` | `glfwPollEvents` + gamepads ; draine jusqu'à `capacity` événements dans le ring. Fermeture → `ABYSSAL_EV_QUIT` ; resize → `SURFACE_RESIZED` (0x0 si iconifié). Pas d'allocation |
| `abyssal_platform_glfw_push_event()` | Enfile un événement comme s'il venait de la fenêtre (hooks debug/test). 0 = enfilé, -1 = ring plein (perdu) |
| `abyssal_platform_glfw_now_ns()` | Monotonic ns (`glfwGetTimerValue` / `glfwGetTimerFrequency`). Valide après `init` |
| `abyssal_platform_glfw_get_drawable_size()` | Taille du framebuffer en pixels (`glfwGetFramebufferSize`) |

## Fichiers et shaders (le moteur ne fait pas d'E/S fichier)

| Fonction / type | Rôle |
|-----------------|------|
| `abyssal_platform_glfw_read_file()` | Lit un fichier entier dans un buffer malloc (aligné `uint32_t`, utilisable tel quel pour du SPIR-V). Libérer avec `free_file()` |
| `abyssal_platform_glfw_free_file()` | Libère un buffer retourné par `read_file()` |
| `abyssal_platform_glfw_shader_file` | Un fichier SPIR-V compilé : `stage`, `path`, `entry_point` |
| `abyssal_platform_glfw_load_shaders()` | Lit `count` fichiers SPIR-V en descriptions moteur. **Tout ou rien** : en cas d'erreur, les buffers déjà lus sont libérés et `shaders[]` est mis à zéro. Les chaînes `entry_point` ne sont **pas** copiées (doivent survivre à l'appel create) |
| `abyssal_platform_glfw_free_shaders()` | Libère les buffers code et met à zéro `shaders[0..count-1]` |

## Boucle principale (possédée par la plateforme)

| Type / fonction | Rôle |
|-----------------|------|
| `abyssal_platform_glfw_run_options` | `max_frames`, `surface_cycle` (debug), `resize_test` (debug), `print_summary` |
| `abyssal_platform_glfw_run_summary` | `frames`, `rendered`, `surface_frames`, `steps`, `steps_dropped`, `events`, `events_dropped`, `elapsed_ns`, `normal_frame_ns`, `skipped`, `pipeline_failures`, `status`, `quit_requested` |
| `abyssal_platform_glfw_run()` | `poll_events` → `abyssal_engine_frame(now_ns)` jusqu'à quit / `max_frames` / erreur. Retourne `summary->status`. S'arrête sur la première frame dont le statut n'est pas `RETURN_SUCCESS` |

## Contrat PC (INI / CLI / `--list-gpus`)

| Fonction | Rôle |
|----------|------|
| `abyssal_platform_glfw_load_settings()` | `defaults < config file (NULL = "etc/config.ini") < argv`. `--help` / `--list-gpus` et option inconnue refusés (`INVALID_PARAMETER_EXCEPTION`). Chaînes malloc : libérer avec `free_settings()` |
| `abyssal_platform_glfw_free_settings()` | Libère les réglages |
| `abyssal_platform_glfw_print_gpus()` | Sortie `--list-gpus` (`<index>\t<vendor>\t<device>\t<name>`), basée sur `abyssal_engine_list_gpus`. Retour 0 / 1 (code de sortie processus) |

## Mode engine-driven (tout `bin/main.exe`)

| Fonction | Rôle |
|----------|------|
| `abyssal_platform_glfw_run_app()` | Comportement entier de l'exécutable : CLI, `--help`, `--list-gpus`, `chdir <game>/`, réglages, fenêtre, moteur avec `config.app = app` (`app.init` crée les pipelines dans `abyssal_engine_create`), `abyssal_platform_glfw_run`, `abyssal_engine_destroy`, teardown. Codes 0 / 1 / 2. Options plateforme : `--max-frames N`, `--windowed`, `--resizable`, `--surface-cycle N`, `--resize-test`, `--stats` |
| `abyssal_platform_glfw_app_desc` | `{ title }` ; NULL = `"Abyssal Engine"` |

## Basculement plein écran / fenêtré à l'exécution (mission-0016)

| Fonction | Rôle |
|----------|------|
| `abyssal_platform_glfw_request_fullscreen_toggle()` | Demande un basculement plein écran ↔ fenêtré, appliqué au prochain `abyssal_platform_glfw_poll_events()` valide (hors callbacks GLFW et hors frames moteur). Les requêtes coalescent et attendent si la fenêtre est iconifiée ou sans le focus. La fenêtre et la surface Vulkan sont conservées ; le dernier rectangle fenêtré est restauré, sinon la dimension configurée centrée sur la zone de travail du moniteur. Les changements de framebuffer utilisent `SURFACE_RESIZED`. Ajouté par mission-0016 (commit `77c4c6d`). |

La touche F4 elle-même n'est **pas** câblée dans la plateforme : l'application hôte (`apps/01_Abysm_Labyrinth_of_Despair`) la mappe et en consomme la pression avant le routage menu/écran. Aucune liaison F4 préexistante n'a été trouvée dans aucun des deux dépôts ni dans le menu dev ou le launcher.

## Remarques

- `abyssal_platform_glfw_run()` : un pipeline dont la construction différée échoue n'est **pas** une panne de frame (`RETURN_SUCCESS`), compté dans `pipeline_failures` avec une ligne d'avertissement sur `stderr`.
- L'application voit `GRAPHICS_PIPELINE_UNBUILT_EXCEPTION` si elle continue de lier ce pipeline, ce qui arrête alors la boucle.

## Source

- `src/api/platform_glfw.h` (signatures + documentation en tête de fichier — référence)
- `docs/engine-contract.md` §4 (CLI), §5 (`--list-gpus`)
