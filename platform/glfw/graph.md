# Graphe des dépendances internes — `platform/glfw`

Ce document présente les dépendances entre les modules **de ce dossier uniquement**. Les bibliothèques externes
(GLFW, Vulkan) n'y sont pas graphées : elles constituent la limite d'interface du runtime PC.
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
||| `src/runtime/audio_session.c` | `abyssal_platform_glfw_audio_start/stop` + `abyssal_platform_glfw_audio_config` | Session audio sur le périphérique engine-owned (miniaudio) : `audio_start()` ouvre `SYSTEM` (WASAPI sur ce PC) ; échec ou `--no-audio`/silent → mixeur manuel (v16) pompé par un worker d'horloge dans un buffer défaussé ; `audio_stop()` draine les callbacks ou rejoint le worker ; le mixeur reste ouvert jusqu'à `destroy` ; `--stats` rapporte le nom de l'endpoint, le taux client et les frames du mixeur. Les files/tampons et sous-runs de l'ancienne session OpenAL sont conservés à zéro pour la compatibilité | `engine/` (`abyssal_engine_audio_open_device`, `_device_suspend`, `_device_resume`, `get_device_info`, `audio_render`) | none |
|| `demo/` | `main.c`, `shaders/*` | Démonstration triangle | `src/api/` | shaders compilés (`.spv`, générés) |

Le graphe visuel produit par `graphify` se trouve sous `graphify-out/graph.html` (voir `graphify-out/GRAPH_REPORT.md`).

**Graphe actuel** : 537 nœuds · 1316 arêtes · 17 communautés (généré le 2026-12-04 depuis le commit `2799161`, branche `agent/documentalist/audio-0010`). Construit avec `graphify update` (incrémental) ; répertoires de build (`bin/`, `bld/`, `obj/`, `demo/shaders/`, `res/shaders/`) et bibliothèques externes (GLFW, Vulkan, inih) exclus. Rafraîchir avec `graphify update .` après des changements de code.
