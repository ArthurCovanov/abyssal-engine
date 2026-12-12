# Notes — `platform-android`

*Consolidé depuis les anciennes notes du coffre (désormais sous `notes/`).*


---
## README

# Vault Obsidian — `abyssal-engine/platform/android`

Bienvenue dans le vault Obsidian de **platform/android**, le runtime Android du projet Abyssal.

## À propos de ce dossier

`abyssal-engine/platform/android` contient le **runtime Android** du moteur Abyssal. C'est un **dépôt git séparé** (Gradle + NDK) qui permet de faire tourner `libabyssal_engine` sur Android.

Le moteur est **passif** : aucune fenêtre, aucune boucle, aucune horloge, aucun accès fichier. Ce runtime est le **pont hôte** (`abyssal_engine_host`) entre Android et le moteur :
- Boucle d'événements via `ALooper_pollOnce` (thread `android_main`)
- Surface Vulkan via `vkCreateAndroidSurfaceKHR` (pas d'EGL)
- Chargement des shaders SPIR-V depuis les assets APK (`AAssetManager`)
- Mapping des entrées Android vers `abyssal_engine_event`

Le code Kotlin est une **mince classe `GameActivity`** qui ne fait que charger `libabyssal_android.so` : pas de JNI, pas de rendu en Kotlin.

## Notes du vault

- « README du dossier » (voir la section de cette note consolidée) — index de ce vault et contenu du dossier `platform/android/`
- « Fonctionnement » (voir la section de cette note consolidée) — comment le runtime Android lance le moteur (boucle, surface, entrées, assets)
- « Architecture » (voir la section de cette note consolidée) — séparation C / Kotlin, frontière hôte/moteur, ce qui est exclu du moteur (audio, threads, ressources)
- « IDEA » (voir la section de cette note consolidée) — intention du runtime Android

## Liens vers le workspace

- [Workspace principal (vault racine)](../../../../index.md)
- [Moteur](../engine/README.md]
- [Contrat externe (INI / CLI)](../docs/engine-contract.md)
- [Mission 0010 — compte-rendu documentaire (vault engine)](../../engine/.obsidian/11-mission-0010.md)

## Graph de dépendances internes

Voir le dossier `graphify-out/` à côté : `/graphify` scoped sur `platform/android/` uniquement (Vulkan, NDK non graphés, ce sont des limites d'interface). Le moteur (`engine/`) est une dépendance externe (limite d'interface).


---
## Architecture

# Architecture — `abyssal-engine/platform/android`

```text
                    ┌─────────────────────────┐
                    │   APP (jeu Android)     │
                    │  possède shaders +      │
                    │  décrit pipeline graph. │
                    └──────────┬──────────────┘
                               │ utilise
          ┌────────────────────▼────────────────────┐
          │         platform/android/               │
          │                                           │
          │  ┌──────────────────┐  ┌────────────┐   │
          │  │ android_bridge.c │  │ GameActivity│   │
          │  │ (android_main,   │  │ (Kotlin,    │   │
          │  │  loop, lifecycle)│  │  glue mince)│   │
          │  └────────┬─────────┘  └──────┬─────┘   │
          │  ┌────────▼─────────┐         │         │
          │  │ android_surface.c │         │         │
          │  │ (Vulkan surface)  │         │         │
          │  └────────┬─────────┘         │         │
          │  ┌────────▼─────────┐         │         │
          │  │ android_input.c  │         │         │
          │  │ (input mapping)  │         │         │
          │  └────────┬─────────┘         │         │
          │  ┌────────▼─────────┐         │         │
          │  │ android_assets.c │         │         │
          │  │ (SPIR-V assets)  │         │         │
          │  └────────┬─────────┘         │         │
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

## Dépôt séparé

`platform/android/` est un **dépôt git indépendant** (son propre `.git`, Gradle + NDK), listé dans le `.gitignore` du workspace. Il n'est pas inclus dans le graphe scoped du workspace principal.

## Règle de dépendance

Le runtime Android dépend de `engine/` (`libabyssal_engine`), jamais l'inverse. `engine/` n'inclut ni GLFW ni l'NDK.

Limites externes (non graphées) : NDK, Vulkan, GameActivity.


---
## Fonctionnement

# Fonctionnement — `abyssal-engine/platform/android`

Ce document décrit le **fonctionnement réel** du runtime Android tel qu'implémenté dans ce dépôt séparé.

## Rôle du runtime Android

Le moteur (`libabyssal_engine`) ne fait aucun appel système directement. Le runtime Android fournit tout ce dont le moteur a besoin :

1. **Boucle principale** : `android_main` (thread dédié) avec `ALooper_pollOnce`, une `abyssal_engine_frame` par itération, et `clock_gettime(CLOCK_MONOTONIC)` pour le temps monotone.
2. **Fenêtre et surface Vulkan** : `android_surface.c` crée la `VkSurfaceKHR` avec `vkCreateAndroidSurfaceKHR` sur l'`ANativeWindow` courant. Pas d'EGL — le renderer présente avec `vkQueuePresentKHR` dans `abyssal_engine_frame`.
3. **Événements d'entrée** : `android_input.c` mappe les entrées Android (touche, tactile, gamepad) vers les `abyssal_engine_event` normalisés.
4. **Shaders** : `android_assets.c` lit les fichiers `.spv` depuis les assets de l'APK (`AAssetManager`) et les passe au moteur via `abyssal_engine_shader_desc`.
5. **Cycle de vie** : `APP_CMD_INIT_WINDOW` → `SURFACE_CREATED`, `APP_CMD_TERM_WINDOW` → `SURFACE_DESTROYED` (délivré immédiatement, avant que la fenêtre ne disparaisse), `APP_CMD_PAUSE/RESUME` → arrêt/reprise des frames.

## Kotlin (colle mince)

Une sous-classe `GameActivity` qui **charge seulement `libabyssal_android.so`** :
- Aucune méthode JNI
- Aucun rendu en Kotlin
- Le moteur est appelé uniquement depuis le thread C (`android_main`)

## Ce qui est exclu du moteur (v0)

Les sources du moteur sont compilées **sans modification** par le CMake Android, à l'exception de :
- `audio/` (adaptateur miniaudio de l'engine, périphérique engine-owned) — compilé dans la bibliothèque Android, pas de thread audio moteur côté runtime ; pas encore appelé par `android_bridge.c`
- `core/threads_manager.c` — pas de thread moteur
- `resources/` — pas de resource manager sur le frame path v0

Ces modules sont compilés dans la bibliothèque mais **non appelés par `abyssal_engine_frame`**.

## Frontière hôte → moteur (`abyssal_engine_host`)

Le runtime remplit `abyssal_engine_host` une fois :
- `vk_instance_extensions` = `{VK_KHR_surface, VK_KHR_android_surface}`
- `vk_create_surface` = `vkCreateAndroidSurfaceKHR` sur l'ANativeWindow courant
- `present` = NULL (le moteur présente dans la frame)
- `log` → logcat

Le moteur copie cette structure à `abyssal_engine_create` et n'appelle que ces callbacks, toujours depuis le thread `android_main`.


---
## IDEA

# IDEA — `abyssal-engine/platform/android`

Intention du runtime Android : permettre au moteur passif (`libabyssal_engine`) de s'exécuter sur Android avec un **pont hôte minimal**, sans que le moteur ne connaisse l'Android NDK ou le système d'exploitation.

## Principes

- Le moteur ne possède **aucune dépendance Android** (pas de fenêtre, d'horloge, de file IO, de thread).
- Le runtime Android est le **seul endroit** qui touche aux API NDK (ANativeWindow, ALooper, AAssetManager, Vulkan surface Android).
- Le moteur est appelé **frame par frame** via `abyssal_engine_frame` depuis le thread `android_main`.
- Le runtime remplit `abyssal_engine_host` (callbacks surface, présent, log) et passe le temps monotone + les événements normalisés.
- Le Kotlin est une **colle mince** : seule responsabilité est de charger la bibliothèque native. Pas de rendu, pas de JNI.
- Pas d'EGL : Vulkan uniquement, présentation avec `vkQueuePresentKHR` dans le moteur.

## Statut

Dépôt séparé (Gradle + NDK). Runtime Android en cours ; le moteur est compilé sans modification (`threads_manager`, `resources` hors du frame path v0) ; `audio/` est désormais compilé dans la bibliothèque (adaptateur miniaudio, périphérique engine-owned) mais hors du chemin de frame tant que l'hôte n'ouvre pas le périphérique.
Test on-device : `tst/030_test_android_audio_device.c` (cross-compilation NDK, arm64-v8a, API 33) exécuté sur téléphone via `adb` (pas d'APK) : backends NULL et SYSTEM (AAudio) OK, comptabilité AUDIO à 0 à la destruction. APK/GameActivity et câblage `android_bridge.c` non couverts par Mission 0010.

