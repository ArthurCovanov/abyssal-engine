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

**Graphe actuel** : 3908 nœuds · 13715 arêtes · 128 communautés (généré le 2026-12-04 depuis le commit `2799161`, branche `agent/documentalist/audio-0010`). Construit avec `graphify update` (incrémental) ; répertoires de build et bibliothèques externes (Vulkan, Catch2, …) exclus ; `audio/device/vendor/` (miniaudio vendu) exclu du graphe. Rafraîchir avec `graphify update .` après des changements de code.
