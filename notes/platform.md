# Notes — `platform/`

*Consolidé depuis les notes qui se trouvaient dans l'ancien dossier `.obsidian/` de ce composant (déplacées à la racine du coffre Obsidian). Les liens internes entre les notes sœurs ont été convertis en références de section car elles partagent désormais un seul fichier.*


---
## README

# Vault Obsidian — `abyssal-engine/platform`

Bienvenue dans le vault Obsidian de **abyssal-engine/platform**, les runtimes plateformes du projet Abyssal.

## À propos de ce dossier

`abyssal-engine/platform` contient les **runtimes spécifiques à chaque architecture** qui permettent de lancer le moteur (`libabyssal_engine`) sur telle ou telle plateforme.

Le moteur lui-même est passif : aucune fenêtre, aucune boucle, aucune horloge, aucun accès fichier. Chaque runtime sous `platform/` fournit ce dont le moteur a besoin pour s'exécuter sur une architecture donnée :
- **`platform/glfw/`** : runtime PC (GLFW + Vulkan + surface WSI + boucle d'événements + INI/CLI)
- **`platform/android/`** : runtime Android (NDK + GameActivity + surface Vulkan + assets)

Chaque runtime est le **pont hôte** (`abyssal_engine_host`) entre l'OS et le moteur : il remplit les callbacks `vk_create_surface`, `present`, `log`, fournit le temps monotone et charge les shaders SPIR-V (le moteur ne fait aucun file IO).

## Notes du vault

- « README du dossier » (voir la section de cette note consolidée) — index de ce vault et contenu du dossier `platform/`
- « Fonctionnement » (voir la section de cette note consolidée) — comment chaque runtime lance le moteur sur son architecture
- « Architecture » (voir la section de cette note consolidée) — séparation PC / Android, frontière hôte/moteur
- « IDEA » (voir la section de cette note consolidée) — intention des runtimes plateformes

## Liens vers le workspace

- [Workspace principal (vault racine)](../../notes/README.md)
- [Moteur](../engine/README.md)
- [Contrat externe (INI / CLI)](../docs/engine-contract.md)

## Graph de dépendances internes

Voir le dossier `graphify-out/` à côté : `/graphify` scoped sur `platform/` uniquement (GLFW, Vulkan, NDK non graphés, ce sont des limites d'interface).


---
## Architecture

# Architecture — `abyssal-engine/platform`

```text
                    ┌─────────────────────────┐
                    │   APP (jeu / démo)      │
                    │  possède shaders +      │
                    │  décrit pipeline graph. │
                    └──────────┬──────────────┘
                               │ utilise
          ┌────────────────────▼────────────────────┐
          │         platform/  (runtimes)           │
          │                                           │
          │  ┌──────────────────┐  ┌────────────┐   │
          │  │ platform/glfw/   │  │ platform/  │   │
          │  │ runtime PC       │  │ android/   │   │
          │  │ (GLFW + Vulkan)  │  │ (NDK + GA) │   │
          │  └────────┬─────────┘  └────────────┘   │
          └───────────┴─────────────────────────────┘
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

## Séparation PC / Android

- **`platform/glfw/`** : bibliothèque `libabyssal_platform_glfw`. Inclut `engine.h`, utilise GLFW pour la fenêtre et Vulkan pour la surface. Fournit `abyssal_platform_glfw_main` (point d'entrée complet du `bin/main.exe` PC) et les helpers de lecture de fichiers/shaders.
- **`platform/android/`** : dépôt git séparé (Gradle + NDK). Kotlin `GameActivity` très mince qui ne fait que charger `libabyssal_android.so` ; tout le runtime (boucle, surface, entrées, assets SPIR-V) est en C. Les sources du moteur sont compilées sans modification par le CMake Android (sauf `core/threads_manager.c` et `resources/` hors du frame path v0) ; `audio/` est désormais compilé dans la bibliothèque Android (adaptateur miniaudio, périphérique engine-owned) mais n'est pas appelé par `abyssal_engine_frame` tant que l'hôte n'ouvre pas le périphérique.

## Règle de dépendance

Chaque runtime dépend de `engine/` (`libabyssal_engine`), jamais l'inverse. `engine/` n'inclut ni GLFW ni l'NDK (garanti par le test `check_glfw_free` sur le moteur).

Limites externes (non graphées) : GLFW, Vulkan, NDK. OpenAL n'est plus utilisé par aucun runtime depuis Mission 0010 : l'appareil audio est possédé par l'engine (miniaudio), voir `docs/engine-contract.md` §8.22.


---
## Fonctionnement

# Fonctionnement — `abyssal-engine/platform`

Ce document décrit comment les runtimes sous `platform/` lancent le moteur sur chaque architecture.

## Rôle d'un runtime platform

Le moteur (`libabyssal_engine`) est **passif** : il n'ouvre pas de fenêtre, ne possède pas de boucle principale, ne lit aucune horloge et ne fait aucun file IO. Un runtime `platform/` est le **pont hôte** qui fournit tout cela :

1. **Fenêtre et surface** : crée la fenêtre native, crée la `VkSurfaceKHR` via le callback `vk_create_surface` de `abyssal_engine_host`.
2. **Boucle d'événements** : récupère les événements du système (clavier, souris, gamepad, resize, quit) et les traduit en `abyssal_engine_event` normalisés.
3. **Horloge monotone** : fournit `now_ns` à chaque frame.
4. **Configuration** : lit le `config.ini` et la ligne de commande (défauts < INI < CLI, voir `docs/engine-contract.md`).
5. **Chargement des shaders** : lit les fichiers `.spv` SPIR-V et les passe au moteur via `abyssal_engine_shader_desc` (le moteur en garde des copies).
6. **Boucle frame** : appelle `abyssal_engine_frame(now_ns, events[], n)` une fois par frame affichée.

## Runtimes disponibles

| Sous-dossier | Architecture | Technologie | Statut |
|---|---|---|---|
| `platform/glfw/` | PC (Windows/MSYS2 UCRT64) | GLFW + Vulkan + C | Actif, démonstration triangle |
| `platform/android/` | Android | NDK + GameActivity + Vulkan | Dépôt séparé (Gradle) |

Le runtime PC (`platform/glfw`) est celui documenté dans ce workspace. Android est un dépôt git séparé (son propre `.git`), non inclus ici.

## Frontière hôte → moteur (`abyssal_engine_host`)

Chaque runtime remplit une structure `abyssal_engine_host` une fois au démarrage :
- `user` : pointeur utilisateur passé à chaque callback
- `present` : appelé après le rendu d'une frame (NULL pour Vulkan : le moteur présente déjà)
- `log` : sink de diagnostics (NULL = stdout/stderr)
- `vk_instance_extensions` + `vk_create_surface` : pont WSI (surface Vulkan de la fenêtre native)

Le moteur copie cette structure à `abyssal_engine_create` et n'appelle que ces callbacks, toujours depuis le même thread.

## Flux de démarrage typique (PC, `abyssal_platform_glfw_main`)

1. Parsing CLI (`--help`, `--list-gpus`, `--gpu-id`, `--windowed`, …)
2. `chdir` à la racine du jeu (parent de `bin/`)
3. `abyssal_platform_glfw_load_settings()` : défauts < `etc/config.ini` < CLI
4. Chargement des shaders SPIR-V (`abyssal_platform_glfw_load_shaders`)
5. `abyssal_platform_glfw_init()` : fenêtre GLFW, mise en file de `SURFACE_CREATED`
6. `abyssal_platform_glfw_fill_host()` : pont WSI
7. `abyssal_engine_create()` : état central du moteur
8. `abyssal_platform_glfw_run()` : boucle `poll_events` → `abyssal_engine_frame`
9. `abyssal_engine_destroy()` (fenêtre encore ouverte)
10. `abyssal_platform_glfw_shutdown()`


---
## IDEA

# IDEA — `abyssal-engine/platform`

Intention des runtimes platform : fournir, pour chaque architecture cible, le **pont hôte minimal** qui permet au moteur passif (`libabyssal_engine`) de s'exécuter, sans que le moteur ne connaisse l'OS sous-jacent.

## Principes

- Le moteur ne possède **aucune dépendance plateforme** (pas de fenêtre, d'horloge, de file IO, de thread).
- Chaque runtime `platform/` est le seul endroit qui touche aux API système (GLFW, Vulkan WSI, NDK, …).
- Le moteur est appelé **frame par frame** par le runtime via `abyssal_engine_frame`.
- Le runtime remplit `abyssal_engine_host` (callbacks surface, présent, log) et passe le temps monotone + les événements normalisés.
- Évolution progressive : chaque runtime préserve un moteur fonctionnel ; aucune fonctionnalité plateforme n'est ajoutée prématurément dans le moteur.

## Statut

- PC (`platform/glfw`) : actif, démonstration triangle Vulkan.
- Android (`platform/android`) : dépôt séparé, NDK + GameActivity, en cours.

