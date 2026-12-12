# 01 — Architecture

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
          │  │  loop, lifecycle)│  │  colle mince)│   │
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

## Règle de dépendance

Le runtime Android dépend de `engine/` (`libabyssal_engine`), jamais l'inverse. `engine/` n'inclut ni GLFW ni l'NDK.

Limites externes (non graphées) : NDK, Vulkan, GameActivity.

## Ce qui est exclu du moteur (v0)

Les sources du moteur sont compilées **sans modification** par le CMake Android dans la cible statique `abyssal_engine_android`, à l'exception de :

- `audio/` (adaptateur miniaudio de l'engine, périphérique engine-owned) — compilé dans la bibliothèque, pas de thread audio moteur côté runtime ; pas encore appelé par `android_bridge.c`
- `core/threads_manager.c` — pas de thread moteur
- `resources/` — pas de resource manager sur le frame path v0

Ces modules sont compilés dans la bibliothèque mais **non appelés par `abyssal_engine_frame`**.

## Frontière hôte → moteur (`abyssal_engine_host`)

Le runtime remplit `abyssal_engine_host` une fois :

- `vk_instance_extensions` = `{VK_KHR_surface, VK_KHR_android_surface}`
- `vk_create_surface` = `vkCreateAndroidSurfaceKHR` sur l'`ANativeWindow` courant
- `present` = NULL (le moteur présente dans la frame)
- `log` → logcat

Le moteur copie cette structure à `abyssal_engine_create` et n'appelle que ces callbacks, toujours depuis le thread `android_main`.

## Principe (IDEA)

Permettre au moteur passif (`libabyssal_engine`) de s'exécuter sur Android avec un **pont hôte minimal**, sans que le moteur ne connaisse l'Android NDK ou le système d'exploitation.

- Le moteur ne possède **aucune dépendance Android** (pas de fenêtre, d'horloge, de file IO, de thread).
- Le runtime Android est le **seul endroit** qui touche aux API NDK (ANativeWindow, ALooper, AAssetManager, Vulkan surface Android).
- Le moteur est appelé **frame par frame** via `abyssal_engine_frame` depuis le thread `android_main`.
- Le runtime remplit `abyssal_engine_host` (callbacks surface, présent, log) et passe le temps monotone + les événements normalisés.
- Le Kotlin est une **colle mince** : seule responsabilité est de charger la bibliothèque native. Pas de rendu, pas de JNI.
- Pas d'EGL : Vulkan uniquement, présentation avec `vkQueuePresentKHR` dans le moteur.