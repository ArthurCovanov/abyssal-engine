# Notes — `engine/`

*Consolidé depuis les notes qui se trouvaient dans l'ancien dossier `.obsidian/` de ce composant (déplacées à la racine du coffre Obsidian). Les liens internes entre les notes sœurs ont été convertis en références de section car elles partagent désormais un seul fichier.*


---
## README

# Vault Obsidian — `abyssal-engine/engine`

Bienvenue dans le vault Obsidian de **libabyssal_engine**, la bibliothèque moteur passive du projet Abyssal.

## À propos de ce dossier

`abyssal-engine/engine` contient le **cœur du moteur de jeu** écrit en C (Vulkan). C'est une bibliothèque passive : elle ne possède aucune fenêtre, aucune boucle principale, aucun thread, aucune horloge et ne fait aucun accès fichier. Un hôte (plateforme PC `platform/glfw` ou Android) l'appelle frame par frame.

## Notes du vault

- « README du dossier » (voir la section de cette note consolidée) — index de ce vault et contenu du dossier `engine/`
- « Fonctionnement » (voir la section de cette note consolidée) — comment le moteur tourne réellement (frame, timing, rendu, mémoire)
- « Architecture » (voir la section de cette note consolidée) — couches, frontière hôte/moteur, responsabilités des modules
- « IDEA » (voir la section de cette note consolidée) — intention et principes de conception du moteur

## Liens vers le workspace

- [Workspace principal (vault racine)](../../../../../../../../../../../msys64/home/112165/workspace/AbyssalEngine/notes/README.md)
- [Documentation technique du moteur](../docs/architecture.md)
- [Contrat externe (INI / CLI)](../../../../../../../../../../../msys64/home/112165/workspace/AbyssalEngine/abyssal-engine/docs/engine-contract.md)

## Graph de dépendances internes

Voir le dossier `graphify-out/` à côté de ce vault : il contient le résultat du `/graphify` scoped sur `engine/` uniquement (code du projet, bibliothèques externes exclues).


---
## Architecture

# Architecture — `abyssal-engine/engine`

```text
APP (jeu / démo)
  possède les shaders SPIR-V + décrit le pipeline graphique
        |
PLATFORM platform/glfw (ou Android)
  fenêtre, surface Vulkan, boucle, horloge, INI/CLI, lecture fichiers/shaders
  remplit abyssal_engine_host
        | abyssal_engine_frame(now_ns, events[], n)
ENGINE engine/ (libabyssal_engine)
  pas de GLFW, pas de NDK, pas d'horloge, pas de file IO
  simulation à pas fixe + rendu Vulkan à partir des descriptions applicatives
        | appels host (vk_create_surface, present, log)
Vulkan (instance, device, surface, swapchain, pipeline)
```

## Frontière hôte → moteur

Le hôte remplit `abyssal_engine_host` une fois (`abyssal_platform_glfw_fill_host`) ; le moteur le copie à `abyssal_engine_create` :
- `user` : passé à chaque callback
- `present` : NULL pour Vulkan (le moteur présente dans la frame)
- `log` : NULL = stdout/stderr
- `vk_create_surface` : appelé sur chaque `SURFACE_CREATED` (NULL partout = headless)

Il n'y a pas de `host.read_file` : le moteur ne fait aucun file IO.

## Responsabilités par module

| Répertoire | Fichiers principaux | Responsabilité |
|---|---|---|
| `src/api/` | `engine.{h,c}` | Contrat public installé |
| `src/core/` | `engine_core.{h,c}`, `timing.{h,c}`, `return_codes.{h,c}`, `*_exceptions.h` | État central, frame, statut, exceptions |
| `src/events/` | `event_queue.{h,c}` | File pending d'entrées |
| `src/simulation/` | `sim_state.{h,c}`, `render_extract.{h,c}` | SimState, pas de simulation, extrait de rendu |
| `src/memory/` | `allocator.{h,c}`, `memory_accounting.{h,c}`, `arena.{h,c}` | Allocation, comptage, arène |
| `src/resources/core/` | `resource_pool.{h,c}` | Pool de slots à ids 64 bits |
| `src/rendering/` | `renderer.h`, `description/`, `pipeline/`, `gpu/`, `vulkan/` | Backend, validation, pipelines, sélection GPU |

## Règle de dépendance

`engine/` n'inclut ni ne lie GLFW ni l'NDK (garanti par le test `check_glfw_free`). `platform/*` dépend de `engine`, jamais l'inverse.


---
## Fonctionnement

# Fonctionnement — `abyssal-engine/engine`

Ce document décrit le **fonctionnement réel** de `libabyssal_engine` tel qu'implémenté dans ce dossier (phase B, API v9).

## Principe

Le moteur est une **bibliothèque passive** : pas de fenêtre, pas de boucle principale, pas de thread, pas d'horloge, pas de file IO. Un hôte l'appelle une fois par frame avec un temps monotone et un lot d'événements normalisés (`abyssal_engine_frame(now_ns, events[], n)`). Le moteur fait la simulation à pas fixe, le rendu Vulkan et présente l'image.

L'application possède le code de ses shaders (SPIR-V compilé à l'avance) et décrit le pipeline graphique ; le moteur construit et possède les objets Vulkan à partir de ces descriptions.

## Une frame

`abyssal_engine_frame` exécute, dans l'ordre :
1. **Événements** : surface créée/redimensionnée/détruite, quit, entrées (clavier, souris, gamepad) mises en file pending.
2. **Timing** : accumulateur à pas fixe (entier nanoseconde), 0 à `max_steps_per_frame` pas.
3. **Simulation** : `sim_step` applique les événements pending, avance l'angle, incrémente le tick.
4. **Rendu** : clear, viewport/scissor dynamiques, push constants `{angle, aspect}`, draw triangle (`gl_VertexIndex` sans attribut vertex), `vkQueuePresentKHR`, puis `host.present` si non NULL.
5. **Stats** : `frame_index`, `steps`, `alpha`, `events_dropped`, `rendered`, `has_surface`, `quit_requested`.

**Zéro allocation sur le chemin nominal de la frame.**

## Contrat graphique (API v8 / v9)

L'application remplit `abyssal_engine_config.graphics_pipeline` :
- `shaders[]` : stage + SPIR-V + entry point (VERTEX + FRAGMENT requis, sauf headless)
- `layout` : push constant ranges + descriptor set layouts
- `vertex_input` : vertex buffer bindings + attributs (zéro = `gl_VertexIndex`)
- `state` : topology, rasterization, depth test, blending, multisampling
- `attachments` : une attache couleur swapchain

Le moteur copie la description dans son état central, donc l'hôte peut libérer ses buffers immédiatement après `abyssal_engine_create`. Les pipelines à la demande utilisent `abyssal_engine_create_graphics_pipeline` / `abyssal_engine_destroy_graphics_pipeline` (handles 64 bits, API v9).

## Mémoire

Une seule allocation de l'allocateur hôte (`config.allocator`, défaut = libc alignée) pour l'état central, découpé par une arène. Pas d'allocation par frame.

## Déterminisme

`sim_step` dépend uniquement de `(état, événements du pas, step_ns)`. `abyssal_engine_step` permet le replay. `abyssal_engine_state_hash` = FNV-1a 64 bits de l'état.

## Headless

Un hôte sans pont Vulkan (`vk_create_surface` NULL) est en mode headless : pas d'appel Vulkan, frames simulent seulement (`rendered = 0`).

## Modules du dossier (`src/`)

| Module | Rôle |
|---|---|
| `api/engine.{h,c}` | Contrat public, vérifications, délégation |
| `core/engine_core.{h,c}` | État central, orchestration de la frame |
| `core/timing.{h,c}` | Accumulateur à pas fixe |
| `events/event_queue.{h,c}` | File d'entrée pending |
| `simulation/sim_state.{h,c}` | SimState POD + `sim_step` |
| `simulation/render_extract.{h,c}` | SimState → RenderExtract |
| `memory/allocator.{h,c}` | Allocateur hôte unique |
| `memory/arena.{h,c}` | Arène linéaire |
| `rendering/description/*` | Validation pure des descriptions applicatives |
| `rendering/vulkan/*` | Seul backend Vulkan (instance, device, surface, swapchain, pipeline) |
| `audio/`, `core/threads_manager.{h,c}`, `resources/` | Compilés, non appelés par la frame (v0) |


---
## IDEA

# IDEA — `abyssal-engine/engine`

Intention du moteur : une bibliothèque **passive** en C (Vulkan) qu'un hôte pilote frame par frame, plutôt qu'un framework possédant la boucle principale.

## Principes

- L'**application décide de ses shaders** ; le moteur n'en impose aucun.
- Le moteur expose des **abstractions graphiques réutilisables** (pipeline, layout, vertex input, états) et les traduit vers Vulkan.
- **Vulkan reste le backend actuel** ; les abstractions doivent rester génériques.
- **Évolution progressive** : chaque étape préserve un moteur fonctionnel, pas de réécriture globale.
- Une **API C claire, cohérente et explicite**.
- **Pas d'allocation sur le chemin nominal de la frame** ; la mémoire est fournie par l'hôte.

## Statut

Phase B (API v9) : descriptions de pipeline fournies par l'application, allocateur hôte, pipelines créés à la demande (handles 64 bits), Vulkan 1.1 minimum.

