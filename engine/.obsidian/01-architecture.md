# Architecture — libabyssal_engine

## Vue d'ensemble (couches)

```
APP (jeu / démo)
  possède les shaders SPIR-V, sa simulation, décrit son pipeline graphique
        |
PLATFORM (platform/glfw ou platform/android)
  fenêtre, surface Vulkan, boucle, horloge, INI/CLI, lecture fichiers/shaders
  remplit abyssal_engine_host
        | abyssal_engine_frame(now_ns, events[], n)
ENGINE (engine/ / libabyssal_engine)
  pas de GLFW, pas de NDK, pas d'horloge, pas de file IO
  pas de simulation, pas de dessin intégré (depuis API v10)
  allocateur hôte, magasin de pipelines, allocateur GPU, buffers,
  encodeur de commandes, file de retrait
        | appels host (vk_create_surface, present, log, thread_id)
Vulkan (instance, device, surface, swapchain, pipeline, mémoire)
```

## Qui possède quoi (API v11)

| Layer | Possède | Ne possède pas |
|---|---|---|
| **App** | Code shader (SPIR-V), simulation, appels de dessin, push constants, choix des pipelines | Fenêtre, surface, objets Vulkan, construction de pipeline |
| **Platform** | Fenêtre, surface Vulkan, boucle d'événements, horloge, INI + CLI, chargement fichiers/shaders | Gameplay, construction de pipeline, simulation |
| **Engine** | Ordonnanceur pas fixe, cycle de vie surface + présentation, pipelines graphiques, magasin de pipelines, allocateur GPU + buffers + staging, encodeur de commandes, file de retrait | Simulation, dessin intégré, file IO, compilateur GLSL, accès OS direct |
| **Vulkan** | Instance, device, surface, swapchain, pipeline, mémoire | Anything above the engine boundary |

La plateforme remplit `abyssal_engine_host` une fois (`abyssal_platform_glfw_fill_host` côté PC ; `android_main` côté Android). L'engine le copie à `abyssal_engine_create` et n'appelle que ces callbacks, toujours depuis le même **thread engine**.

Il n'y a pas de `host.read_file` : l'engine ne fait aucun file IO. L'hôte charge le SPIR-V et passe une `abyssal_engine_shader_desc` par module. L'engine **copie** toute la description, donc l'hôte peut libérer ses buffers dès le retour de l'appel.

## Responsabilités par sous-répertoire

| Répertoire | Fichiers principaux | Responsabilité |
|---|---|---|
| `src/api/` | `engine.{h,c}` | Contrat public installé (le seul en-tête engine). Vérifications d'arguments, de thread et d'état, puis délégation. |
| `src/core/` | `engine_core.{h,c}`, `timing.{h,c}`, `return_codes.{h,c}`, `*_exceptions.h`, `engine_buffers.{h,c}` | État central, allocation unique, frame, statut, exceptions, buffers (cycle de vie central, S4). |
| `src/core/frame/` | `engine_frame.{h,c}`, `frame_serial.{h,c}` | Machine à états de la frame, numéros de série GPU (S3). |
| `src/events/` | `event_queue.{h,c}` | File pending d'entrées (capacité fixe). |
| `src/memory/` | `allocator.{h,c}`, `memory_accounting.{h,c}`, `arena.{h,c}` | Point d'unique allocation de l'hôte, comptage par catégorie (HOST/GPU/STAGING/AUDIO), arène linéaire. |
| `src/resources/core/` | `resource_pool.{h,c}`, `retire_queue.{h,c}` | Pool de slots à ids 64 bits ; file de retrait différée (S3). |
| `src/rendering/` | `renderer.h`, `description/`, `pipeline/pipeline_store.{h,c}` (S2), `cmd/command_encoder.{h,c}` (S2), `buffer/buffer_store.{h,c}` (S4), `gpu_memory/gpu_alloc.{h,c}` (S4) | Frontière renderer, validations pures, magasin de pipelines, encodeur de commandes, table de buffers, allocateur GPU propre. |
| \`rendering/vulkan/\` | \`vulkan_renderer.c\` (état + points d'entrée cycle de vie) + \`renderer/\` (\`renderer_instance.c\`, \`renderer_device.c\`, \`renderer_swapchain.c\`, \`renderer_frame.c\`, \`renderer_pipelines.c\`, \`renderer_commands.c\`, \`renderer_internal.h\`) | Seul backend Vulkan : instance, device, surface, swapchain, rendu, allocateur GPU, \`VkBuffer\` par type. |
| hors frame path | `audio/`, `core/threads_manager.{h,c}`, `resources/` | Compilés dans la bibliothèque, non appelés par `abyssal_engine_frame` (v0). |

## Dépendances interdites / garanties

- `engine/` n'inclut ni ne lie GLFW ni l'NDK (enforced par `tst/check_glfw_free.sh`).
- `platform/*` dépend de `engine`, jamais l'inverse.

## Étapes de conception intégrées (S1–S8, API v15)

- **S1** : Allocateur hôte + comptage par catégorie (HOST/GPU/STAGING/AUDIO), politique FREE.
- **S2** : Pool de handles 64 bits + magasin de pipelines ; Vulkan 1.1 plancher ; primitives de frame + encodeur de commandes ; deux modes (application-conduite / engine-conduite).
- **S3** : Numéros de série GPU + slots de frame (2 en vol) + file de retrait intrusive (`retire_per_frame`) + attentes device résiduelles uniquement.
- **S4** : Allocateur GPU propre (pools de blocs, meilleur choix, dédiées) + buffers STATIC/DYNAMIC + staging + liaisons vertex/index et dessins indexés.

Les étapes **S5** (contrôle mémoire, budgets et refus), **S6** (textures, sampleurs, jeux de descripteurs, anneau transitoire), **S7** (cibles de rendu et passes d'application) et **S8** (couche assets) sont désormais intégrées (API v12 à v15).

## Liens

- [[02-fonctionnement-frame]] — machine à états de la frame
- [[03-contrat-thread]] — contrat de thread
- [[04-regles-langage]] — règles de codage
- [[05-s1-allocateur-host]] … [[08-s4-allocateur-gpu-buffers]] — étapes S1–S4
- [[09-points-entree-host]] — points d'entrée host
- [[10-graphes]] — graphe graphify engine
- `docs/architecture.md` — architecture complète vérifiée contre les sources
- `engine/src/api/engine.h` — en-tête public (API v15)

> **Source** : `docs/architecture.md` (§1, §2), `README.md`, `engine/src/api/engine.h`. Vérifié contre les sources.
