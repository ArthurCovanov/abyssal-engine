# Notes — `platform-glfw/`

*Consolidé depuis les notes qui se trouvaient dans l'ancien dossier `.obsidian/` de ce composant (déplacées à la racine du coffre Obsidian). Les liens internes entre les notes sœurs ont été convertis en références de section car elles partagent désormais un seul fichier.*


---
## README

# Vault Obsidian — `abyssal-engine/platform/glfw`

Bienvenue dans le vault Obsidian de **platform/glfw**, le runtime PC du projet Abyssal.

## À propos de ce dossier

`abyssal-engine/platform/glfw` contient le **runtime PC** (Windows, MSYS2 UCRT64) qui permet de lancer le moteur Abyssal sur ordinateur de bureau.

C'est le **pont hôte** (`abyssal_engine_host`) entre Windows/GLFW/Vulkan et le moteur :
- Fenêtre GLFW, surface Vulkan WSI (`glfwCreateWindowSurface`)
- Boucle d'événements (`glfwPollEvents` + gamepads) vers `abyssal_engine_event`
- Horloge monotone (glfw timer)
- Lecture des fichiers et des shaders SPIR-V (le moteur ne fait aucun file IO)
- INI + ligne de commande (`docs/engine-contract.md`)
- Boucle `poll_events` → `abyssal_engine_frame`

Le runtime expose aussi `abyssal_platform_glfw_main`, le point d'entrée complet du `bin/main.exe` (démo triangle).

## Notes du vault

- « README du dossier » (voir la section de cette note consolidée) — index de ce vault et contenu du dossier `platform/glfw/`
- « Fonctionnement » (voir la section de cette note consolidée) — comment le runtime PC lance le moteur (fenêtre, boucle, shaders, config)
- « Architecture » (voir la section de cette note consolidée) — modules, fenêtres GLFW, frontière hôte/moteur, dépendance vers engine
- « IDEA » (voir la section de cette note consolidée) — intention du runtime PC

## Liens vers le workspace

- [Workspace principal (vault racine)](../../notes/README.md)
- [Moteur](../engine/README.md)
- [Contrat externe (INI / CLI)](../docs/engine-contract.md)

## Graph de dépendances internes

Voir le dossier `graphify-out/` à côté : `/graphify` scoped sur `platform/glfw/` uniquement (GLFW, Vulkan non graphés, ce sont des limites d'interface). Le moteur (`engine/`) est une dépendance externe (limite d'interface).


---
## Architecture

# Architecture — `abyssal-engine/platform/glfw`

```text
                    ┌─────────────────────────┐
                    │   APP (jeu / démo)      │
                    │  possède shaders +      │
                    │  décrit pipeline graph. │
                    └──────────┬──────────────┘
                               │ utilise
          ┌────────────────────▼────────────────────┐
          │         platform/glfw/                  │
          │                                           │
          │  ┌──────────────────┐  ┌────────────┐   │
          │  │ runtime/glfw_main│  │ api/        │   │
          │  │ (point d'entrée  │  │ platform_glfw│   │
          │  │  complet main)   │  │ (API public) │   │
          │  └────────┬─────────┘  └──────┬─────┘   │
          │  ┌────────▼─────────┐         │         │
          │  │ config/          │         │         │
          │  │ (INI + CLI)      │         │         │
          │  └────────┬─────────┘         │         │
          │  ┌────────▼─────────┐         │         │
          │  │ window/          │         │         │
          │  │ (GLFW + surface) │         │         │
          │  └────────┬─────────┘         │         │
          │  ┌────────▼─────────┐         │         │
          │  │ input/           │         │         │
          │  │ (callbacks →     │         │         │
          │  │  événements)     │         │         │
          │  └────────┬─────────┘         │         │
          │  ┌────────▼─────────┐         │         │
          │  │ resources/       │         │         │
          │  │ (file_loader)    │         │         │
          │  └────────┬─────────┘         │         │
          │  ┌────────▼─────────┐         │         │
          │  │ demo/main.c      │         │         │
          │  │ (démo triangle)  │         │         │
          │  └──────────────────┘         │         │
          └───────────┴───────────────────┴─────────┘
                              │ remplit abyssal_engine_host
                              │ (pont hôte vers le moteur)
                    ┌─────────▼─────────┐
                    │  engine/          │
                    │  libabyssal_engine│
                    │  (passif, frame   │
                    │   par frame)      │
                    └─────────┬─────────┘
                              │ appels Vulkan
                    ┌─────────▼─────────┐
                    │  Vulkan (device,  │
                    │  surface,         │
                    │  swapchain, …)    │
                    └───────────────────┘
```

## Règle de dépendance

`platform/glfw` dépend de `engine/` (`libabyssal_engine`), jamais l'inverse. `engine/` n'inclut ni GLFW ni Vulkan (garanti par le test `check_glfw_free`).

Limites externes (non graphées) : GLFW, Vulkan.


---
## Fonctionnement

# Fonctionnement — `abyssal-engine/platform/glfw`

Ce document décrit le **fonctionnement réel** du runtime PC (`platform/glfw`) tel qu'implémenté dans ce dossier.

## Rôle du runtime PC

Le moteur (`libabyssal_engine`) est **passif** : il n'ouvre pas de fenêtre, ne possède pas de boucle principale, ne lit aucune horloge et ne fait aucun file IO. Le runtime `platform/glfw` fournit tout cela :

1. **Fenêtre et surface** : `glfw_window.c` crée la fenêtre GLFW, `glfw_surface.c` crée la `VkSurfaceKHR` via `glfwCreateWindowSurface`.
2. **Boucle d'événements** : `glfw_input.c` reçoit les callbacks GLFW (clavier, souris, gamepad) et les traduit en `abyssal_engine_event` placés dans un anneau d'événements fixe.
3. **Horloge monotone** : `glfwGetTimerValue / glfwGetTimerFrequency` pour `now_ns`.
4. **Configuration** : `config/{config,cli}.{h,c}` lit `etc/config.ini` et la ligne de commande (défauts < INI < CLI, voir `docs/engine-contract.md`).
5. **Chargement des shaders** : `resources/file_loader.c` lit les fichiers `.spv` SPIR-V et les passe au moteur.
6. **Boucle frame** : `runtime/glfw_main.c` boucle `poll_events` → `abyssal_engine_frame(now_ns)` jusqu'à quit.

## Point d'entrée (`abyssal_platform_glfw_main`)

`runtime/glfw_main.c` implémente le comportement complet de `bin/main.exe` :
1. Parsing CLI (`--help`, `--list-gpus`, `--gpu-id`, `--windowed`, `--max-frames`, …)
2. `chdir` à la racine du jeu (parent de `bin/`)
3. `abyssal_platform_glfw_load_settings()` (défauts < INI < CLI)
4. Chargement des shaders SPIR-V (`abyssal_platform_glfw_load_shaders`)
5. `abyssal_platform_glfw_init()` : fenêtre GLFW, mise en file de `SURFACE_CREATED`
6. `abyssal_platform_glfw_fill_host()` : pont WSI
7. `abyssal_engine_create()` : état central du moteur
8. `abyssal_platform_glfw_run()` : boucle `poll_events` → `abyssal_engine_frame`
9. `abyssal_engine_destroy()` (fenêtre encore ouverte)
10. `abyssal_platform_glfw_shutdown()`

## Frontière hôte → moteur (`abyssal_engine_host`)

Le runtime remplit `abyssal_engine_host` une fois :
- `vk_instance_extensions` = `glfwGetRequiredInstanceExtensions`
- `vk_create_surface` = `glfwCreateWindowSurface` wrapper
- `present` = NULL (le moteur présente dans la frame)
- `log` = NULL (stdout/stderr)

Le moteur copie cette structure à `abyssal_engine_create` et n'appelle que ces callbacks, toujours depuis le même thread.

## Dépendance vers le moteur

`platform/glfw` dépend de `engine/` (`libabyssal_engine`), jamais l'inverse. `engine/` n'inclut ni GLFW ni Vulkan (garanti par le test `check_glfw_free`).

Limites externes (non graphées) : GLFW, Vulkan.


---
## IDEA

# IDEA — `abyssal-engine/platform/glfw`

Intention du runtime PC : fournir le **pont hôte minimal** pour Windows (GLFW + Vulkan) qui permet au moteur passif (`libabyssal_engine`) de s'exécuter sur ordinateur de bureau, sans que le moteur ne connaisse l'OS sous-jacent.

## Principes

- Le moteur ne possède **aucune dépendance PC** (pas de fenêtre, d'horloge, de file IO, de thread).
- `platform/glfw` est le **seul endroit** qui touche à GLFW et Vulkan WSI.
- Le moteur est appelé **frame par frame** via `abyssal_engine_frame` depuis le thread de l'application.
- Le runtime remplit `abyssal_engine_host` (callbacks surface, présent, log) et passe le temps monotone + les événements normalisés.
- `abyssal_platform_glfw_main` offre un point d'entrée complet pour le `bin/main.exe` PC (démo triangle).
- Pas d'allocation sur le chemin nominal de la frame ; les allocations n'ont lieu que sur les chemins création / destruction / événement de surface.

## Statut

Actif : démonstration triangle Vulkan sur Windows (MSYS2 UCRT64).

## Tests GPU sur plusieurs GPU

- Les tests GPU de la plateforme (030, 040, 041, 042, 050, 052, 055, 056, 058) choisissent le GPU via `platform/glfw/tst/gpu_test_select.h` : variable d'environnement `ABYSSAL_TEST_GPU_ID=VVVV:DDDD` (ou `VVVV:DDDD/N`, vendorID:deviceID en hexadécimal, instance gpu_instance N facultative), sinon la première ligne du fichier `abyssal_test_gpu.txt` du répertoire de travail, sinon le défaut du moteur (premier périphérique adapté).
- Le moteur affiche sur stdout `Using GPU: <nom> (<vendor>:<device> instance <N>)`, que les tests écrivent dans leur fichier `--log` : cette ligne indique le GPU réellement utilisé, car le moteur retombe sur le premier périphérique adapté si celui demandé est absent.
- `platform/glfw/tst/run_gpu_set.sh <label> [VVVV:DDDD]`, lancé depuis `platform/glfw` après `./build_win.sh gpu_tests`, exécute chaque test GPU dans ses modes (normal, `--negative-control` ; 056 aussi `--negative-control --no-sync` ; 058 normal), écrit les logs dans `tst/out/gpuset_<label>/`, affiche un tableau `TEST | MODE | RESULT | RC | SECONDS | VALMSG | DEVICE`, sort avec le code 1 en cas d'échec et avertit si le GPU utilisé ne correspond pas à celui demandé.
- Le test 058 calibre une charge limitée par le GPU (quads instanciés pleine fenêtre, doublés jusqu'à ce qu'une frame dépasse 25 ms) et vérifie qu'au moins la moitié des soumissions sont émises pendant que la frame précédente tourne encore sur le GPU, qu'aucune attente sur une image de swapchain ne bloque, et 0 message de validation (validation de synchronisation si disponible).
- Sur ce PC : Intel(R) Graphics (`8086:7d67`, intégré) et NVIDIA RTX PRO 1000 Blackwell Generation Laptop GPU (`10de:2db8`, dédié) passent chacun l'ensemble, 17 sur 17.

