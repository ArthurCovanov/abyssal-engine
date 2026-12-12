# Graphe des dépendances internes — `platform/android`

Ce document présente les dépendances entre les modules **de ce runtime uniquement**. Le moteur (`engine/`) ainsi que le NDK, Vulkan et GameActivity sont des limites d'interface (non graphées).

## Modules

| Répertoire | Fichiers principaux | Rôle | Dépendances internes | Dépendances externes |
|---|---|---|---|---|
|| `src/` | `android_bridge.c`, `android_surface.c`, `android_input.c`, `android_assets.c` | Pont hôte Android (boucle, surface, entrées, assets) ; l'audio est fourni par l'engine (adaptateur miniaudio compilé dans `libabyssal_engine`, AAudio puis OpenSL ES) ; pas de câblage audio dans `android_bridge.c` pour l'instant | `engine/` (libabyssal_engine) | NDK, Vulkan |
| `java/` / Kotlin | `GameActivity` | Colle mince : charge `libabyssal_android.so` | none | GameActivity (JNI-free) |

Le graphe visuel produit par `graphify` se trouve sous `graphify-out/graph.html` (voir `graphify-out/GRAPH_REPORT.md`).

**Graphe actuel** : 167 nœuds · 308 arêtes · 17 communautés (régénéré le 2026-12-04 depuis le commit `be62644`, branche `agent/documentalist/mission-0011-refresh`). Construit avec `graphify update` (incrémental) ; répertoires de build (`.gradle/`, `build/`, `app/build/`, `buildSrc/`) et code externe (NDK, Vulkan, GameActivity) exclus. Rafraîchir avec `graphify update .` après des changements de code.

## Mission 0011 — audio qualité / Steam Audio sur Android

Ajouts de Mission 0011 (commits `20f1bdd`→`be62644`, branche `main`) :
- Tests 030 et 031 : échecs comptés via un `int*` (pas d'état mutable de portée fichier, CONVENTIONS règle 2).
- `tst/run_device_tests.sh` : exécution sur appareil (NDK arm64, API 33) des tests audio qualité + Steam Audio (070 pont d'allocateur, 071 moteur headless avec `libphonon.so` chargé à l'exécution).
- Aucun changement de structure du graphe au-delà des nœuds/arêtes ci-dessus ; Steam Audio reste une bibliothèque externe optionnelle (feuille/limite d'interface).
