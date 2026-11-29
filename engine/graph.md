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
| `src/api/` | `engine.{h,c}` | `core/`, `core/exceptions/*_exceptions.h`, `core/return_codes.h` | none (contrat public installé) |
| `src/core/` | `engine_core.{h,c}`, `timing.{h,c}`, `return_codes.{h,c}` | `events/`, `memory/`, `rendering/`, `core/frame/` | libc (allocateur par défaut) |
| `src/core/exceptions/` | `*_exceptions.h` | none | none |
| `src/core/frame/` | `engine_frame.{h,c}` | `core/`, `events/`, `rendering/` | none |
| `src/events/` | `event_queue.{h,c}` | `core/` | none |
| `src/memory/` | `allocator.{h,c}`, `memory_accounting.{h,c}`, `arena.{h,c}` | none | libc (allocateur par défaut) |
| `src/resources/core/` | `resource_pool.{h,c}` | none | none |
| `src/rendering/` | `renderer.h`, `description/`, `pipeline/`, `cmd/command_encoder.c`, `vulkan/vulkan_renderer.c` | `core/`, `resources/core/` | Vulkan (backend uniquement) |
| `rendering/vulkan/` | `vulkan_renderer.c`, `vulkan_*.c` | `rendering/description/`, `rendering/pipeline/` | Vulkan, loader |

Le graphe visuel produit par `graphify` se trouve sous `graphify-out/graph.html` (voir `graphify-out/GRAPH_REPORT.md`).
