# Architecture — `platform/glfw`

## Rôle

`platform/glfw` est l'**hôte PC** de `libabyssal_engine`. Il fournit tout ce que le moteur ne fait pas lui-même : fenêtre, surface Vulkan, boucle OS, horloge monotone, fichier INI, ligne de commande, lecture de fichiers (le moteur ne fait **aucune** E/S fichier).

La plateforme ne contient **ni gameplay ni rendu** : l'application possède sa simulation, son code shader, ses pipelines et ses commandes de dessin.

## Deux modes d'utilisation

1. **Mode piloté par l'engine** (l'exécutable habituel `bin/main.exe`) : l'application passe ses callbacks (`abyssal_engine_app`: init / update / render / shutdown) à `abyssal_platform_glfw_run_app()`, qui possède tout le processus : CLI, `--help`, `--list-gpus`, `chdir <game>/`, réglages, fenêtre, moteur avec `config.app`, boucle OS, teardown. Codes de sortie 0 / 1 / 2.
2. **Mode piloté par l'application** (niveau inférieur) : `abyssal_platform_glfw_init()` → `fill_host()` → `abyssal_engine_create()` → `abyssal_platform_glfw_run()` → `abyssal_engine_destroy()` → `shutdown()`. L'hôte peut aussi appeler lui-même `poll_events` et les primitives de frame.

## Règle de dépendance

`platform/glfw` dépend de `engine/` (`libabyssal_engine`), **jamais l'inverse**. Le moteur n'inclut ni GLFW ni Vulkan (garanti par le test `check_glfw_free` dans `engine/`).

Les bibliothèques externes (GLFW, Vulkan, OpenAL, inih, sqlite, c_utils, vulkan_utils) constituent la **limite d'interface** du runtime PC : elles n'apparaissent pas dans `graph.md`.

## Contrat de thread

Toutes les fonctions de la plateforme s'exécutent sur le thread qui a appelé `init` (thread principal GLFW), qui est aussi le thread engine. `fill_host` remplit `host.thread_id` (`GetCurrentThreadId` / `pthread_self`) pour que le moteur vérifie l'affinité de thread en mode debug.

## Présentation du premier poll

Le premier `poll_events` retourne `ABYSSAL_EV_SURFACE_CREATED` (fenêtre créée par `init`). Il n'y a **pas** d'appel `present` après la frame : c'est le moteur qui présente.

## Stop rule de la boucle

`abyssal_platform_glfw_run()` s'arrête à la première frame dont le statut n'est pas `RETURN_SUCCESS`. Les frames ignorées (pas de surface, minimisée, swapchain recréée) retournent `RETURN_SUCCESS` et n'arrêtent pas la boucle. Une échec de construction différée de pipeline est signalé une fois (`stats.pipeline_failures`) avec un statut de frame `RETURN_SUCCESS` ; la boucle continue.

## Diagramme de dépendance interne (textuel)

```
engine/ (libabyssal_engine)  <-  dépendance externe (limite d'interface)
        ^
        |
platform/glfw/
  src/api/platform_glfw.{h,c}     contrat public -> engine.h
  src/runtime/glfw_main.c         run_app, boucle, teardown -> src/*, engine/ + GLFW
  src/window/glfw_window.{h,c}    fenêtre -> src/config/ + GLFW
  src/window/glfw_surface.{h,c}   surface WSI (callback) -> src/config/ + GLFW + Vulkan
  src/input/glfw_input.{h,c}      callbacks GLFW -> anneau d'événements -> src/ + GLFW
  src/config/config.{h,c}         INI + réglages (défauts < INI < CLI) -> inih
  src/config/cli.{h,c}            parsing CLI
  src/resources/file_loader.c     lecture fichiers / SPIR-V -> aucune
  demo/                           démo triangle -> src/api/ + shaders .spv générés
  tst/                            tests -> src/ + engine/
```

Détail par module : voir `020 Modules.md`.

## Source

- `src/api/platform_glfw.h` (commentaire d'en-tête + signatures)
- `graph.md` à la racine de `platform/glfw/`
- `docs/engine-contract.md` §1, §4, §8.12, §8.13 (à la racine du projet)
