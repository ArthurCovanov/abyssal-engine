# 12 — Graphe de dépendances internes

Ce document présente les dépendances entre les modules **de ce runtime uniquement**. Le moteur (`engine/`) ainsi que le NDK, Vulkan et GameActivity sont des limites d'interface (non graphées).

## Modules

| Répertoire | Fichiers principaux | Rôle | Dépendances internes | Dépendances externes |
|------------|---------------------|------|----------------------|----------------------|
| `src/` | `android_bridge.c`, `android_surface.c`, `android_input.c`, `android_assets.c` | Pont hôte Android (boucle, surface, entrées, assets) | `engine/` (libabyssal_engine) | NDK, Vulkan |
| `java/` / Kotlin | `GameActivity` (`MainActivity.kt`) | Colle mince : charge `libabyssal_android.so` | aucune | GameActivity (sans JNI) |

Le graphe visuel produit par `graphify` se trouve sous `graphify-out/graph.html` (voir `graphify-out/GRAPH_REPORT.md`).

**Graphe actuel** : 158 nœuds · 292 arêtes · 17 communautés (généré le 2026-12-04 depuis le commit `0b814cc`, branche `agent/documentalist/audio-0010`). Construit avec `graphify extract --code-only` ; répertoires de build (`.gradle/`, `build/`, `app/build/`, `buildSrc/`) et code externe (NDK, Vulkan, GameActivity) exclus. Rafraîchir avec `graphify update .` après des changements de code.

## Nœuds centraux (God Nodes)

1. `android_input_map_key()` — 13 arêtes
2. `bridge_run()` — 12 arêtes
3. `android_main()` — 12 arêtes
4. `main()` — 12 arêtes
5. `CompileAbyssalShadersTask` — 11 arêtes

## Lacunes de connaissance

- 11 nœuds isolés (≤1 connexion) : bords manquants possibles ou composants non documentés.
- 10 communautés minces (<3 nœuds) omises du rapport.
