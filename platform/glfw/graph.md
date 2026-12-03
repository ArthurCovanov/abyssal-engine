# Graphe des dépendances internes — `platform/glfw`

Ce document présente les dépendances entre les modules **de ce dossier uniquement**. Les bibliothèques externes
(GLFW, Vulkan, OpenAL) n'y sont pas graphées : elles constituent la limite d'interface du runtime PC.
Le moteur (`engine/`) est une dépendance externe (limite d'interface).

## Règle de dépendance

`platform/glfw` dépend de `engine/` (`libabyssal_engine`), jamais l'inverse. `engine/` n'inclut ni GLFW ni Vulkan
(garanti par le test `check_glfw_free`).

## Modules et dépendances

| Répertoire | Fichiers principaux | Rôle | Dépendances internes | Dépendances externes |
|---|---|---|---|---|
| `src/api/` | `platform_glfw.{h,c}` | Contrat public du runtime PC | `engine/` (types `engine.h`) | none |
| `src/runtime/` | `glfw_main.c` | `abyssal_platform_glfw_run_app`, boucle, teardown | `src/*`, `engine/` | GLFW |
| `src/window/` | `glfw_window.{h,c}`, `glfw_surface.{h,c}` | Fenêtre, surface WSI | `src/config/` | GLFW, Vulkan |
| `src/input/` | `glfw_input.{h,c}` | Callbacks GLFW → anneau d'événements | `src/` | GLFW |
| `src/config/` | `config.{h,c}`, `cli.{h,c}` | INI + CLI (défauts < INI < CLI) | none | inih |
|| `src/resources/` | `file_loader.c` | Lecture fichiers / SPIR-V | none | none |
|| `src/audio/` | `glfw_audio.{c,h}` | Backend audio OpenAL : ouvre le mixeur engine et le périphérique OpenAL par défaut, un thread stream remplit les tampons OpenAL avec `abyssal_engine_audio_render` ; `--no-audio` / périphérique absent pompe le rendu dans un buffer défaussé | `engine/` (`abyssal_engine_audio_*`) | OpenAL |
|| `demo/` | `main.c`, `shaders/*` | Démonstration triangle | `src/api/` | shaders compilés (`.spv`, générés) |

Le graphe visuel produit par `graphify` se trouve sous `graphify-out/graph.html` (voir `graphify-out/GRAPH_REPORT.md`).

**Graphe actuel** : 522 nœuds · 1307 arêtes · 17 communautés (généré le 2026-12-03 depuis le commit `81e7ac7`, branche `agent/documentalist/doc-mission-0008`). Construit avec `graphify update` (incrémental) ; répertoires de build (`bin/`, `bld/`, `obj/`, `demo/shaders/`, `res/shaders/`) et bibliothèques externes (GLFW, Vulkan, OpenAL, inih) exclus. Rafraîchir avec `graphify update .` après des changements de code.
