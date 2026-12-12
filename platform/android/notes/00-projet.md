# 00 — Présentation du projet (`platform/android`)

## What it is

Le runtime Android de l'Abyssal Engine : un runtime C (NDK) qui fait tourner **le même moteur via la même API publique** (`abyssal-engine/engine/src/api/engine.h`) que le runtime PC (`platform/glfw`).

Il possède la fenêtre, le cycle de vie de la surface, l'entrée, le temps et la boucle de frames. Le moteur reste **passif** (état CPU à la création, travail GPU uniquement entre les événements de surface, un `abyssal_engine_frame` par frame affichée).

Depuis l'API moteur v10, le moteur n'a pas de simulation et ne dessine rien par lui-même : l'**application** fournit ses callbacks via le symbole `abyssal_android_app` (`src/android_app.h`, Q11 de DESIGN-0003). L'application de démo est `demo/android_demo_app.c` (triangle rotatif, son propre pipeline et ses push constants).

Kotlin est de la colle seulement : `MainActivity` est une sous-classe vide de `GameActivity` qui charge `libabyssal_android.so`. Aucune méthode JNI, aucun rendu, aucun appel moteur en Kotlin.

Ce répertoire est un **dépôt git indépendant** niché dans `abyssal-engine/platform/android`.

## Qui possède quoi

| Couche | Possède |
|--------|---------|
| Kotlin `MainActivity` (`java/`) | Rien que l'activité : étend `com.google.androidgamesdk.GameActivity`, charge le `.so` |
| Colle native GameActivity | Pont Java ↔ natif, fait tourner `android_main` sur son propre thread, bufferise l'entrée |
| Runtime Android (`src/`) | `android_main`, cycle de vie fenêtre/surface, mappage entrée, horloge monotone, boucle de frames, chargement shaders |
| Moteur (`abyssal-engine/engine`) | Simulation (pas fixe), extraction de rendu, Vulkan device/swapchain/pipeline, présentation |
| Application (`demo/`) | Code source des shaders (GLSL) ; compilé en SPIR-V au moment du build |

Le thread `android_main` est le seul thread qui appelle le moteur (création, chaque frame, destruction). En build Debug, `android_stdio.c` ajoute un thread plateforme qui recopie stdout/stderr vers logcat ; il n'appelle jamais le moteur.

## Pourquoi Vulkan et pas EGL

Le texte de mission mentionne "GameActivity and EGL". Le backend du moteur est **Vulkan** (conservé pour v0) et il se présente avec `vkQueuePresentKHR` à l'intérieur de `abyssal_engine_frame`, donc un contexte EGL ne serait connecté à rien. L'hôte passe donc :

- `vk_instance_extensions = { VK_KHR_surface, VK_KHR_android_surface }`
- `vk_create_surface` = `vkCreateAndroidSurfaceKHR` sur l'`ANativeWindow` courant (le moteur détruit le `VkSurfaceKHR` quand il traite `ABYSSAL_EV_SURFACE_DESTROYED`)
- `present = NULL` (un present non-NULL serait un deuxième échange)
- `log` → `__android_log_write` (tag `AbyssalEngine`)

## Vulkan

Vulkan 1.1 est le minimum : le manifeste déclare `android.hardware.vulkan.version` `0x00401000` (requis, donc les stores filtrent les appareils plus anciens) et le moteur refuse un chargeur ou un GPU sous 1.1 à la première surface (`GRAPHICS_VULKAN_VERSION_EXCEPTION`).

Les en-têtes Vulkan viennent du sysroot NDK ; le chargeur système `libvulkan.so` est lié. Le `.so` a besoin seulement de `libandroid`, `liblog`, `libvulkan`, `libm`, `libdl`, `libc`. Aucun GLFW. La colle GameActivity vient du module préfabriqué `game-activity_static` (C++, d'où `ANDROID_STL=c++_static`), lié avec `-Wl,-u,GameActivity_onCreate` pour que le symbole recherché par le Java soit conservé.