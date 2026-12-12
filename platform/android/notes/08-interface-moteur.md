# 08 — Frontière hôte → moteur

## `abyssal_engine_host`

Rempli une fois par le runtime Android (`android_bridge.c`, `bridge_create_engine`) :

| Champ | Valeur sur Android |
|-------|--------------------|
| `host.user` | `&bridge->surface` (l'`android_surface`, fenêtre courante) |
| `host.present` | `NULL` (le moteur présente avec `vkQueuePresentKHR`) |
| `host.log` | `bridge_engine_log` → logcat (tag `AbyssalEngine`) |
| `host.vk_instance_extensions` | `{ VK_KHR_surface, VK_KHR_android_surface }` |
| `host.vk_create_surface` | `android_surface_create` (`vkCreateAndroidSurfaceKHR` sur l'`ANativeWindow`) |
| `host.thread_id` | `gettid()` |

Le moteur copie la structure à `abyssal_engine_create` et n'appelle que ces callbacks, toujours depuis le thread `android_main`.

## `abyssal_android_app` (contrat app ↔ bridge)

Défini dans `src/android_app.h`. Fournis par l'**application**, appelé une fois par le bridge avant `abyssal_engine_create`, sur le thread moteur. Remplit les callbacks `abyssal_engine_app` (init / update / render / shutdown) passés comme `config.app`.

```c
abyssal_engine_status abyssal_android_app(const abyssal_android_context* context, abyssal_engine_app* app);
```

`abyssal_android_context` donne à l'app l'`AAssetManager` des assets de l'APK (pour les shaders). Aucun état global d'un côté ni de l'autre.

## `android_surface`

`android_surface.h` implémente la partie Vulkan de `abyssal_engine_host` pour Android (pas d'EGL : le backend moteur est Vulkan et se présente lui-même avec `vkQueuePresentKHR`, donc `host.present` reste NULL) :
- extensions d'instance `VK_KHR_surface` + `VK_KHR_android_surface`
- `vk_create_surface` = `vkCreateAndroidSurfaceKHR` sur l'`ANativeWindow` courant (le moteur détruit le `VkSurfaceKHR` quand il traite `ABYSSAL_EV_SURFACE_DESTROYED`)
- `android_surface_size` : taille drawable en pixels