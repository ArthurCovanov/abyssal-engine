# 07 — Shaders

## Pipeline de build

1. L'application possède le code source GLSL (`apps/00_Abyssal_Engine_Demo/src/shaders/triangle.vert`, `base.frag`).
2. La tâche Gradle `compileAbyssalShaders` (`buildSrc/`) lance le NDK `glslc --target-env=vulkan1.0` et produit `assets/shaders/triangle.vert.spv` et `assets/shaders/base.frag.spv`.
3. Rien de généré n'est commité.

## Chargement à l'exécution

L'`init` de l'application démo (`demo/android_demo_app.c`, exécuté dans `abyssal_engine_create`) liste les shaders dans une table `android_shader_asset` (stage, chemin asset, point d'entrée `main`). `android_assets_load_shaders` lit chacun avec `AAssetManager` dans un `abyssal_engine_shader_desc`, et l'app crée son pipeline avec `abyssal_engine_create_graphics_pipeline` (API moteur v10 : pas de `config.graphics_pipeline`).

## Description du pipeline de démo

- Une plage de push constant, stage VERTEX, offset 0, 8 octets (`angle`, `aspect` de `triangle.vert`, poussé par le `render` de l'app)
- Aucun jeu de descripteurs
- Aucune entrée de vertex (`gl_VertexIndex` uniquement)
- États par défaut : triangle list, fill, culling face arrière, horaire, pas de test de profondeur, pas de blend, 1 échantillon
- Une attache couleur swapchain

Le moteur copie toute la description, SPIR-V et points d'entrée inclus (les tampons sont libérés juste après) ; `config.allocator` reste à zéro (allocateur hôte par défaut du moteur).