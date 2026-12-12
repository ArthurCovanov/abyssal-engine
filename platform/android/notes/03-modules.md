# 03 — Modules et fichiers

## `src/` — runtime C (en-têtes à côté de leurs sources)

| Fichier | Rôle |
|---------|------|
| `android_bridge.c` | `android_main`, cycle de vie → événements moteur, boucle de frames, création/destruction du moteur |
| `android_app.h` | Contrat : `abyssal_android_app` (le symbole que l'application fournit, callbacks moteur) |
| `android_surface.c` / `.h` | `VK_KHR_surface` + `VK_KHR_android_surface`, `vkCreateAndroidSurfaceKHR`, taille drawable |
| `android_input.c` / `.h` | Mappage pur touche/pointeur → événement moteur (aucun appel NDK, testé sur PC) |
| `android_assets.c` / `.h` | Lecture des descriptions SPIR-V shader depuis les assets APK via `AAssetManager` |
| `android_stdio.c` / `.h` | Builds Debug : stdout/stderr → logcat (tag `AbyssalStdout`) |

## `demo/android_demo_app.c`

Application de démo : implémente `abyssal_android_app` (scène triangle rotatif, pipeline, appels de dessin).

## `java/abyssal/graphics/mobile/vulkan_engine/MainActivity.kt`

Hôte Kotlin mince : sous-classe `GameActivity` qui charge uniquement `libabyssal_android.so`.

## `tst/010_test_android_input.c`

Test unitaire hôte du mappage `android_input.c`.

## `tst/run_host_tests.sh`

Construit et lance les tests sur l'hôte avec MSYS2 UCRT64 gcc.

## `CMakeLists.txt`

Construit `libabyssal_android.so` = cœur moteur (sources non modifiées) + couche plateforme. Piloté par Gradle (`app/build.gradle.kts`, `externalNativeBuild`).

## `app/build.gradle.kts`

Module application Android (`externalNativeBuild` → `../CMakeLists.txt`, sources Kotlin/Java depuis `../java`, tâche de compilation shaders).

## `app/src/main/AndroidManifest.xml`

`MainActivity`, `lib_name = abyssal_android`, `configChanges`.

## `buildSrc/`

Tâche `CompileAbyssalShadersTask` (glslc → assets générés).
