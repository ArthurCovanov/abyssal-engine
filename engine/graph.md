# Graphe des dépendances internes — `engine/`

Ce document présente les dépendances entre les modules **de ce dossier uniquement** (code sur lequel on travaille).
Les bibliothèques externes (Vulkan, Catch2, …) n'y sont pas graphées : elles constituent la limite d'interface
du backend Vulkan (`rendering/vulkan/`) et des tests.

## Règle de dépendance

`engine/` n'inclut ni ne lie GLFW ni l'NDK (garanti par le test `check_glfw_free` sur la bibliothèque statique).
`platform/*` dépend de `engine`, jamais l'inverse.

## Modules et dépendances

| Répertoire | Fichiers principaux | Dépendances internes | Dépendances externes |
|---|---|---|---|
| `src/api/` | `engine.h` (umbrella, 112 lignes) + `api/engine/*.h` (16 en-têtes de domaine) | `core/`, `core/exceptions/*_exceptions.h`, `core/return_codes.h` | none (contrat public installé) |
| `src/core/` | `engine_core.{h,c}`, `timing.{h,c}`, `return_codes.{h,c}` | `events/`, `memory/`, `rendering/`, `core/frame/` | libc (allocateur par défaut) |
| `src/core/exceptions/` | `*_exceptions.h` | none | none |
| `src/core/frame/` | `engine_frame.{h,c}` | `core/`, `events/`, `rendering/` | none |
| `src/events/` | `event_queue.{h,c}` | `core/` | none |
| `src/memory/` | `allocator.{h,c}`, `memory_accounting.{h,c}`, `arena.{h,c}` | none | libc (allocateur par défaut) |
| `src/resources/core/` | `resource_pool.{h,c}` | none | none |
|| `src/rendering/` | `renderer.h`, `description/`, `pipeline/`, `cmd/command_encoder.c`, `vulkan/vulkan_renderer.c` | `core/`, `resources/core/` | Vulkan (backend uniquement) |
|| `src/audio/` | `audio_mixer.{h,c}` | Rendu du mixeur logiciel : `abyssal_engine_audio_render`, boîtes aux lettres sans verrou par slot, mix entier (gains Q16, positions 32.32, interpolation linéaire, saturation int16) | `src/api/engine/` (`audio.h`), `src/core/` (`engine_audio`, côté propriétaire) | libc |
|| `src/audio/device/` | `audio_device.{h,c}`, `vendor/miniaudio.h` (vendu) | Adaptateur miniaudio derrière le seam privé du périphérique engine-owned (ouverture, négociation de format, drain, suspension) ; compilé dans les trois build (engine CMake, Makefile, Android CMake) | `src/api/engine/` (`audio.h`), `src/core/` (`engine_audio`) | **miniaudio vendu, exclu du graphe** (`engine/.graphifyignore`) |
| `rendering/vulkan/` | `vulkan_renderer.c` (état + cycle de vie) + `renderer/` (`renderer_instance.c`, `renderer_device.c`, `renderer_swapchain.c`, `renderer_frame.c`, `renderer_pipelines.c`, `renderer_commands.c`, `renderer_internal.h`) | `rendering/description/`, `rendering/pipeline/` | Vulkan, loader |

Le graphe visuel produit par `graphify` se trouve sous `graphify-out/graph.html` (voir `graphify-out/GRAPH_REPORT.md`).

**Graphe actuel** : 4364 nœuds · 15316 arêtes · 166 communautés (généré le 2026-12-04 depuis le commit `b27e491`, branche `agent/documentalist/mission-0011-refresh`). Construit avec `graphify update` (incrémental) ; répertoires de build et bibliothèques externes (Vulkan, Catch2, …) exclus ; `audio/device/vendor/` (miniaudio vendu) exclu du graphe. Rafraîchir avec `graphify update .` après des changements de code.

## Mission 0011 — qualité audio, spatial LOW, Steam Audio optionnel (X6/X8)

Ajouts de Mission 0011 (commits `852452b`→`b27e491`, branche `main`) :
- **API qualité (stage 0)** : `engine/src/api/engine/audio.h` (qualité, presets `OFF/LOW/MEDIUM/HIGH/ULTRA` en `static const`, `get_quality`, `set_settings` avec matrice de validation, `get_capabilities`), `engine/src/audio/audio_quality.*` ; raisons `SPATIAL_CONTEXT_BUSY` / `LIBRARY_MISSING` ; `ABYSSAL_AUDIO_REASON_SPATIAL_INIT_FAILED`. v16 conservé, aucun type `ma_*`/`IPL*` dans les en-têtes publics.
- **Spatial LOW (stage 1)** : `engine/src/audio/audio_spatial.*`, `audio_spatial_render.*` (listener/pose, atténuation par distance, pose → pan Q16, `play_spatial`-class). Règle 7 étendue au rendu spatial avec contrôle négatif commis. Voix non spatialisées bit-exactes (061/062 inchangées).
- **Steam Audio optionnel (stage 2)** : `engine/src/audio/steam/` (`audio_steam.c`, `audio_steam_alloc.c`, `audio_steam_none.c`) chargé à l'exécution (opt-in) ; pont d'allocateur overflow X6 (arène AUDIO réservée sur le thread propriétaire) ; comptage des débordements X8 ; crochet binaural HRTF. Pas de fichiers SDK vendus sans avis de licence.
- **Tests** : 067-071, `engine/tst/check_frame_alloc.sh`, `check_gate_rules.sh`, `gate_rules.sh`, `run_gate.sh`, `engine/tst/probes/`.
- **Docs** : `docs/engine-contract.md` 8.23, `docs/CONVENTIONS.md` (exceptions X6/X8 acceptées, X7 retiré), `docs/audit-globals-and-jumps.md`.
- **Règles de gate** : SDK absent → 071 sauté (skip autorisé uniquement sans répertoire de bibliothèque Steam Audio configuré) ; configuré + sauté = échec dur. Environnement dépouillé refusé (sortie 2, sauf arguments `NAME=VALUE`).
- **Points ouverts** : échantillonnage des débordements hors du thread propriétaire avant le stade 4 ; réflexions non sondées ; pas de TSan sur cet hôte ; chemin binaural float non bit-exact d'un CPU à l'autre.
