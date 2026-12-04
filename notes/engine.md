# Notes — `engine/`

*Consolidé depuis les notes qui se trouvaient dans l'ancien dossier `.obsidian/` de ce composant (déplacées à la racine du coffre Obsidian). Les liens internes entre les notes sœurs ont été convertis en références de section car elles partagent désormais un seul fichier.*

---

## README

# Vault Obsidian — `abyssal-engine/engine`

Bienvenue dans le vault Obsidian de **libabyssal_engine**, la bibliothèque moteur passive du projet Abyssal (**API v16**, `ABYSSAL_ENGINE_API_VERSION == 16`, définie dans `engine/src/api/engine/core.h`).

`abyssal-engine/engine` contient le **cœur du moteur de jeu** écrit en C (Vulkan). C'est une bibliothèque **passive** : elle ne possède aucune fenêtre, aucune boucle principale, aucun thread, aucune horloge et ne fait aucun accès fichier. Un hôte (plateforme PC `platform/glfw` ou Android) l'appelle une fois par frame avec un temps monotone et un lot d'événements normalisés.

Le moteur ne simule plus et ne dessine plus par lui-même (depuis l'API v10) : l'application possède sa simulation, ses shaders SPIR-V et décrit ses pipelines graphiques ; le moteur construit et possède les objets Vulkan (pipelines, buffers, mémoire GPU, textures, sampler, binding sets) à partir de ces descriptions. Deux modes d'exécution partagent une seule implémentation : l'**application conduite** (primitives de frame) et l'**engine conduite** (`abyssal_engine_frame` avec les callbacks `config.app`).

Les étapes S1 à S8 de Mission-0003 sont intégrées (API v9 → v15) : allocateur hôte + comptabilité, pool de handles 64 bits + magasin de pipelines, Vulkan 1.1, primitives de frame + encodeur de commandes, deux modes, numéros de série GPU + file de retrait, allocateur GPU propre + buffers STATIC/DYNAMIC + staging, budgets et refus (S5), textures, sampler, binding sets et anneau uniforme transitoire (S6), cibles de rendu et passes applicatives (S7), couche assets (S8).

## Notes du vault

- « README du dossier » (voir la section de cette note consolidée) — index de ce vault et contenu du dossier `engine/`
- « Architecture » (voir la section de cette note consolidée) — couches, frontière hôte/moteur, responsabilités des modules
- « Fonctionnement » (voir la section de cette note consolidée) — comment le moteur tourne réellement (frame, primitives, encodeur de commandes, mémoire, allocateur GPU, buffers, textures, assets, budgets)
- « Statut » (voir la section de cette note consolidée) — API v15, S1-S8, limites ouvertes
- « Points d'entrée host » — `abyssal_platform_glfw_run_app` (PC) et le symbole `abyssal_android_app` (Android)
- « Contrat de thread » — le thread engine, vérification en mode debug
- « Règle de langage » — engine en C, tests Catch2 et test 032, applications en C++ pour les nouveaux travaux
- « IDEA » (voir la section de cette note consolidée) — intention et principes de conception du moteur

## Liens vers le workspace

- [Workspace principal (vault racine)](../../notes/README.md)
- [Documentation technique du moteur](../docs/architecture.md)
- [Contrat externe (INI / CLI / bibliothèque)](../docs/engine-contract.md)
- [Contrat API publique (engine.h, API v16)](../engine/src/api/engine.h)
- [Règles de codage et conventions](../docs/CONVENTIONS.md)

## Graph de dépendances internes

Voir le dossier `graphify-out/` à côté de ce vault : il contient le résultat du `/graphify` scoped sur `engine/` uniquement (code du projet, bibliothèques externes exclues). Le fichier [engine/graph.md](../engine/graph.md) présente les dépendances entre les modules de ce dossier (Vulkan non graphé : limite d'interface du backend).

---

## Architecture

# Architecture — `abyssal-engine/engine`

```text
APP (jeu / démo)
  possède les shaders SPIR-V + décrit le pipeline graphique
  (simulation, appels de dessin, push constants)
        |
PLATFORM platform/glfw (ou Android)
  fenêtre, surface Vulkan, boucle, horloge, INI/CLI, lecture fichiers/shaders
  remplit abyssal_engine_host
        | abyssal_engine_frame(now_ns, events[], n)
        | (une call par frame affichée)   ou   primitives de frame
ENGINE engine/ (libabyssal_engine)
  pas de GLFW, pas de NDK, pas d'horloge, pas de file IO
  pas de simulation, pas de dessin intégré (API v10+)
  allocateur hôte + comptabilité, magasin de pipelines, allocateur GPU,
  buffers, textures, sampler, binding sets, anneau transitoire,
  encodeur de commandes, file de retrait, couche assets
        | appels host (vk_create_surface, present, log, thread_id)
Vulkan (instance, device, surface, swapchain, pipeline, mémoire)
```

### Qui possède quoi

| Layer | Possède |
|---|---|
| **App** (jeu / démo) | Shader **code** (GLSL suivi, compilé en SPIR-V à la build), sa simulation, ses appels de dessin, ses push constants, le choix de ses pipelines. |
| **Platform** (`platform/glfw`, `platform/android`) | Fenêtre, surface Vulkan (`vk_create_surface`), boucle d'événements, horloge monotone, INI + CLI (`docs/engine-contract.md`), helpers de lecture de fichiers/shaders. Pas de gameplay, pas de construction de pipeline. |
| **Engine** (`engine/`) | L'ordonnanceur à pas fixe, le cycle de vie de la surface et la présentation (`vkQueuePresentKHR` dans la frame), les pipelines graphiques construits à partir des descriptions de l'app, le magasin de pipelines, l'allocateur GPU + les buffers + le staging, les textures, le sampler, les binding sets, l'anneau uniforme transitoire, l'encodeur de commandes, la file de retrait, la couche assets. **L'engine ne simule plus et ne dessine plus par lui-même.** Pas de file IO, pas de compilateur GLSL, pas d'accès direct à l'OS. |

La plateforme remplit `abyssal_engine_host` une fois (`abyssal_platform_glfw_fill_host` côté PC ; `android_main` côté Android) ; l'engine le copie à `abyssal_engine_create` et n'appelle que ces callbacks, toujours depuis le même thread (voir « Contrat de thread »).

Il n'y a pas de `host.read_file` : l'engine ne fait aucun file IO. L'hôte charge le SPIR-V (PC : `abyssal_platform_glfw_load_shaders` ; Android : `AAssetManager`) et passe une `abyssal_engine_shader_desc` par module dans la description donnée à `abyssal_engine_create_graphics_pipeline` ; l'engine **copie** toute la description (mots SPIR-V et points d'entrée inclus), donc l'hôte peut libérer ses buffers dès le retour de l'appel.

Règle de dépendance : `engine/` n'inclut ni ne lie GLFW ni l'NDK (garanti par le test `check_glfw_free`). `platform/*` dépend de `engine`, jamais l'inverse.

### Responsabilités par module (API v16, S1–S8 + Mission 0007)

| Répertoire | Fichiers principaux | Responsabilité |
|---|---|---|
| `src/api/` | `engine.{h,c}` | Contrat public installé (le seul en-tête engine). Vérifications d'arguments, de thread et d'état, puis délégation. `abyssal_engine_frame_extent` y est déclaré. |
| `src/core/` | `engine_core.{h,c}`, `timing.{h,c}`, `return_codes.{h,c}`, `*_exceptions.h`, `engine_buffers.{h,c}` (S4), `engine_memory_control.{h,c}` (S5) | État central, carrage de l'allocation unique, frame, statut, exceptions, buffers via le cycle de vie central (S4), politique mémoire, budgets et refus (S5). |
| `src/core/frame/` | `engine_frame.{h,c}`, `frame_serial.{h,c}` (S3) | Machine à états de la frame (v10 primitives), numéros de série GPU (S3), file de retrait et retrait par serial. |
| `src/events/` | `event_queue.{h,c}` | File pending d'entrées (capacité fixe). |
| `src/memory/` | `allocator.{h,c}`, `memory_accounting.{h,c}`, `arena.{h,c}` | Point d'unique allocation de l'hôte, comptage par catégorie (HOST, GPU, STAGING, AUDIO), arène linéaire qui carve l'état central. |
| `src/core/engine_assets.{h,c}` (S8) | `engine_assets.{h,c}`, `resources/registry/asset_registry.{h,c}`, `resources/assets/asset_formats.{h,c}`, `resources/assets/asset_codecs.{h,c}` | Couche assets (S8) : chargement par path (TEXTURE, MESH, SHADER, AUDIO, DATA), formats ATEX / AMSH, références, cache borné par `cache_max_bytes`, éviction, ownership des textures/buffers d'un asset. |
| `src/resources/core/` | `resource_pool.{h,c}`, `retire_queue.{h,c}` (S3) | Pool de slots à ids 64 bits (pipelines et buffers) ; file de retrait différée (S3). |
| `src/rendering/` | `renderer.h`, `description/{shader_description,pipeline_layout_description,vertex_input_description,pipeline_state_description,graphics_pipeline_description,pass_description}.{h,c}`, `pipeline/pipeline_store.{h,c}` (S2), `cmd/command_encoder.{h,c}` (S2), `buffer/buffer_store.{h,c}` (S4), `gpu_memory/gpu_alloc.{h,c}` (S4) | Frontière renderer interne, validations pures des descriptions, magasin de pipelines, encodeur de commandes, table de buffers, allocateur GPU propre. `pass_description` = cibles de rendu et passes applicatives (S7). |
| `rendering/binding/` | `set_layout_cache`, `binding_set_store`, `descriptor_pool_plan`, `transient_ring` (S6) | Binding sets (cache de layouts de jeu, pools de descripteurs extensibles) et anneau uniforme transitoire (un segment par frame en vol). |
| `rendering/texture/` | `texture_store.{h,c}`, `sampler_store.{h,c}` (S6) | Textures et sampler en run-time. |
| `rendering/vulkan/` | `vulkan_renderer.c`, `vulkan_gpu_memory.{h,c}`, `vulkan_buffer.{h,c}`, `vulkan_rendering.{h,c}`, `vulkan_*.c` | Seul backend Vulkan : instance, device, surface, swapchain, rendu, backend de l'allocateur GPU, `VkBuffer` par type de buffer, cache de render passes / framebuffers (S7). |
| hors frame path | `audio/`, `core/threads_manager.{h,c}`, `resources/` | Compilés dans la bibliothèque, non appelés par `abyssal_engine_frame` (v0). |

---

## Fonctionnement

# Fonctionnement — `abyssal-engine/engine`

Ce document décrit le **fonctionnement réel** de `libabyssal_engine` tel qu'implémenté dans ce dossier (API v15, S1–S8 de Mission-0003 intégrés).

### Principe

L'engine est une **bibliothèque passive** : pas de fenêtre, pas de boucle principale, pas de thread, pas d'horloge, pas de file IO. Un hôte l'appelle une fois par frame avec un temps monotone `now_ns` et un lot d'événements normalisés (`abyssal_engine_event`, 32 octets, horodatés).

L'application possède le code de ses shaders (SPIR-V compilé à l'avance) et décrit le pipeline graphique ; l'engine construit et possède les objets Vulkan à partir de ces descriptions. L'application conduit la frame de deux façons, **une seule implémentation** :

1. **Application conduite (la base)** : l'hôte appelle les primitives de frame lui-même — `frame_begin` → ses pas fixes → `frame_acquire` → passes (`pass_begin`, `cmd_*`, `pass_end`) → `frame_end` (toujours appelé).
2. **Engine conduite** : la boucle de la plateforme appelle `abyssal_engine_frame(now_ns, events[], n)` une fois par frame affichée ; celui-ci est écrit avec les primitives publiques seules et invoque les callbacks de `config.app` (`init`, `update` par pas, `render` par frame rendue, `shutdown`). Les deux modes donnent les mêmes commandes backend et les mêmes statistiques.

### Une frame

Machine à états : `IDLE → frame_begin → UPDATING → frame_acquire → ACQUIRED → (pass_begin → RECORDING → pass_end)* → frame_end → IDLE`. Un appel hors séquence est refusé avec `ENGINE_STATE_EXCEPTION` et sans effet ; `frame_end` doit être appelé après **tout** `frame_begin` réussi, rendu ou non.

```text
frame_begin(now_ns, events, n, info)        IDLE -> UPDATING
  1. engine_process_events, dans l'ordre :
       SURFACE_CREATED(w,h)    taille stockée ; surface_changed ; headless -> refus (INVALID_PARAMETER)
                              renderer_init si besoin ; renderer_create_resources (surface, DEVICE,
                              render pass/pipeline depuis le SPIR-V de l'app, SWAPCHAIN)
       SURFACE_RESIZED(w,h)    taille stockée ; surface_changed ; renderer_resize
       SURFACE_DESTROYED       surface_changed ; renderer_destroy_resources
       QUIT                    quit_requested = 1 (collant)
       clavier/souris/gamepad  file pending des entrées (pleine -> events_dropped)
     Les premières erreurs sont enregistrées et retournées par frame_end.
  2. engine_update_timing(now_ns) -> info.steps (0..max_steps_per_frame), first_step_index,
     step_ns, alpha ([0, 1)), inputs du premier pas.
[application : info.steps pas fixes]  (engine conduit : app->update par pas)
frame_acquire(&frame, &skip)            UPDATING -> ACQUIRED
  headless -> SKIP_HEADLESS ; pas de swapchain -> SKIP_NO_SURFACE ; 0x0 -> SKIP_MINIMIZED ;
  renderer_frame_acquire : OUT_OF_DATE -> swapchain recréée, SKIP_SWAPCHAIN_RECREATED ;
  erreur -> SKIP_ERROR ; sinon RENDERED (image acquise, tampon de commandes du slot commencé)
[RENDERED seulement : passes]  (engine conduit : app->render(frame, alpha))
  pass_begin(frame, desc, &cmd)   renderer_pass_begin (couleur claire ; viewport + scissor = cible)
  cmd_bind_pipeline / cmd_push_constants / cmd_set_viewport / cmd_set_scissor /
  cmd_draw / cmd_bind_vertex_buffers / cmd_bind_index_buffer / cmd_draw_indexed
                                  command_encoder : vérifications O(1), traduction immédiate via
                                  renderer_cmd_* ; première erreur gardée, commandes suivantes ignorées
  pass_end(cmd)                   renderer_pass_end ; retourne la première erreur de la passe
frame_end(stats)                    tout état ouvert -> IDLE
  passe ouverte fermée (mauvais usage signalé) ; acquis sans passe -> passe claire par défaut ;
  renderer_frame_end : fin du tampon, submit (numéro du slot enregistré), vkQueuePresentKHR ;
  SUBOPTIMAL / OUT_OF_DATE après present -> swapchain reconstruite (surface_changed = 1) ;
  host.present(user) si rendu et défini ; échec de build différé de pipeline signalé une fois
  (stats.pipeline_failure, failed_pipeline) ; stats remplies (skip_reason, passes, commandes,
  command_error, steps, ...) ; retourne la première erreur de la frame
```

**Zéro allocation sur le chemin nominal de la frame.** Les allocations n'ont lieu que sur les chemins création / destruction / événement de surface / recréation de swapchain.

### Contrat graphique (API v11)

Plus de `config.graphics_pipeline`, plus de `abyssal_engine_render`, plus de `abyssal_engine_state_hash` ni d'extraits de rendu (retirés en API v10) : l'engine ne pousse aucune constante et ne dessine rien par lui-même. Chaque pipeline que l'application dessine est un pipeline créé à la demande avec `abyssal_engine_create_graphics_pipeline` et vivant dans le **magasin de pipelines** (`rendering/pipeline/pipeline_store.c`, S2) : un slot de pool + une copie exacte de sa description, alloués à la demande via l'allocateur hôte. Le handle est un entier 64 bits (génération sur les 32 bits hauts, jamais 0, donc l'id 0 n'est jamais valide ; un slot dont la génération atteindrait sa borne est retiré, jamais réutilisé).

Une description de pipeline regroupe (API v4 à v8) : `shaders`/`shader_count` (VERTEX + FRAGMENT requis ; les autres stades déclarés mais refusés, `GRAPHICS_SHADER_STAGE_UNSUPPORTED_EXCEPTION`), `layout` (ranges de push constants + layouts de jeux de descripteurs), `vertex_input` (liaisons et attributs ; tout zéro = aucun, `gl_VertexIndex` uniquement), `state` (états fixes, tout zéro = défauts API v6) et `attachments` (une seule attache couleur swapchain). La validation suit l'ordre documenté (shaders → layout → vertex input → attachements → états) ; l'engine valide et **copie** la description (tableaux, mots SPIR-V, chaînes inclus) dans une allocation de taille exacte, puis construit les objets Vulkan (layout, modules, pipeline) dès que le device et le render pass existent, sinon au prochain swapchain. Un build différé qui échoue ne touche ni la surface, ni le swapchain, ni les autres pipelines : il est rapporté une fois dans `stats.pipeline_failure` / `failed_pipeline` (et `last_error`), jamais comme erreur de frame ; le pipeline reste non construit (`GRAPHICS_PIPELINE_UNBUILT_EXCEPTION` à la liaison) jusqu'à ce que l'app le détruise.

Vulkan **1.1** est le plancher (S1/S2, §8.10 de `docs/engine-contract.md`) : l'instance demande `apiVersion = min(version du loader, 1.1)` ; un loader sous 1.1 échoue avec `GRAPHICS_VULKAN_VERSION_EXCEPTION` avant toute instance ; un device dont la version effective `min(instance, device)` est sous 1.1 n'est jamais sélectionné. Android déclare le même minimum dans son manifeste.

### S1 — Allocateur hôte + comptabilité

Chaque octet hôte que l'engine possède passe par `config.allocator` (copié à la création) : l'état central (**une seule allocation** par `abyssal_engine_create` : structure engine, état renderer, file d'entrées, chaînes de config, copies de descriptions, en-têtes de pools), les blocs de pools et chaque copie de description.

- `allocate` et `release` tous deux NULL (défaut `abyssal_engine_config_init`) = allocateur par défaut de l'engine (bibliothèque C, aligné sur `_Alignof(max_align_t)`, 16 sur cette build) ; un seul des deux défini -> `INVALID_PARAMETER_EXCEPTION`.
- `allocate(user, size, alignment)` renvoie `size` octets alignés sur `alignment` (puissance de deux), ou NULL : l'appel de l'engine échoue alors avec `MEMORY_ALLOCATION_EXCEPTION` et ne garde rien.
- `release(user, pointer, size, alignment)` reçoit la taille et l'alignement donnés à `allocate` (pas d'en-tête par allocation nécessaire) ; jamais appelé avec NULL.
- Appelé uniquement depuis les fonctions de l'engine, sur le thread engine, sur les chemins création / destruction : **jamais** sur le chemin nominal de la frame. Toute allocation est libérée quand `abyssal_engine_destroy` retourne (l'état central en dernier).

La comptabilité compte les octets par catégorie (**HOST, GPU, STAGING, AUDIO** : courant, pic, échecs) dans `memory/memory_accounting.{h,c}` ; la politique est **FREE** par défaut (toute requête acceptée, pas de budget) ou **CONTROLLED** (S5) avec plafonds par catégorie et total.

### S2 — Pool de handles + magasin de pipelines, Vulkan 1.1, primitives de frame, encodeur de commandes, deux modes

- **Handles 64 bits** : index de slot (32 bits bas) + génération (32 bits hauts, depuis 1) ; les ids 0, détruits ou inconnus sont refusés (`RESOURCE_INVALID_HANDLE_EXCEPTION` / `GRAPHICS_PIPELINE_HANDLE_EXCEPTION`). La génération qui déborde retire le slot (jamais réutilisé). Pas de limite de count autre que la mémoire.
- **Magasin de pipelines** (`pipeline_store`) : chaque pipeline créé par l'app occupe un slot du pool (croît par blocs via l'allocateur hôte, jamais déplacé) + sa copie exacte ; les handles restent valides quand le device ou le format du swapchain change (rebuild depuis la copie).
- **Encodeur de commandes** (`rendering/cmd/command_encoder.c`) : pas de liste de commandes. Chaque commande `cmd_*` est vérifiée en O(1) contre le pipeline lié (handle valide, construit, ranges de push constants, viewport, scissor, plages de dessin) et traduite immédiatement via `renderer_cmd_*` (pas d'allocation). La **première** commande invalide d'une passe est conservée avec son index (`stats.command_error`, `stats.command_error_index`) ; les commandes suivantes de cette passe n'ont aucun effet, `pass_end` et `frame_end` la retournent, la frame est néanmoins soumise et présentée. Règles : pipeline lié (sinon `GRAPHICS_PIPELINE_HANDLE_EXCEPTION`, ou `GRAPHICS_PIPELINE_UNBUILT_EXCEPTION` si le build a échoué) ; push constants : offset et taille multiples de 4, dans les 128 octets, le masque de stade nomme exactement les stades des ranges couvrant ces octets ; viewport fini, taille positive ; scissor offsets ≥ 0 sans débordement ; liaisons vertex/index et plages de dessin comme en S4 (`GRAPHICS_VERTEX_BINDING_EXCEPTION` depuis l'API v11) ; toute autre violation → `GRAPHICS_COMMAND_EXCEPTION`. Les descriptions de passe (cibles + opérations de load / store) sont documentées en §8.17 de `docs/engine-contract.md` (API v14) : NULL = image du swapchain effacée en noir opaque, jusqu'à `ABYSSAL_ENGINE_MAX_COLOR_ATTACHMENTS` (8) cibles couleur plus une cible profondeur optionnelle, load `CLEAR` / `KEEP` / `DONT_CARE`, store `KEEP` / `DONT_CARE` ; toute cible invalide → `GRAPHICS_PASS_EXCEPTION`. Voir aussi `abyssal_engine_frame_extent` pour la taille de l'image acquise.

### S3 — Numéros de série GPU, file de retrait, slots de frame, attentes device résiduelles

**Numéros de série** (`core/frame/frame_serial.c`) : une file graphique, `RENDERER_FRAMES_IN_FLIGHT` (2) slots de frame, chacun avec son tampon de commandes, son sémaphore d'acquisition d'image et sa clôture (alloués une fois avec le device ; les sémaphores de fin de rendu restent par image du swapchain). Chaque `frame_begin` ouvre le serial `recording + 1`, rendu ou non. `submitted` = serial du dernier `vkQueueSubmit` réussi ; `slot_serial[slot]` = serial que clôturera la clôture du slot ; `completed` = plus haut serial connu terminé (monoton). À `frame_begin`, l'engine attend la clôture de son slot et lit les **autres** slots sans bloquer (`vkGetFenceStatus`) : la retirada progresse même pendant une série de frames ignorées. Une frame sans submit (ignorée, enregistrement/échec de submit) n'a aucun travail GPU : elle est terminée dès que tous les submits avant le sont.

**File de retrait** (`resources/core/retire_queue.c`) : `destroy_*` invalide le handle (génération + 1) et pousse la ressource avec `serial = recording` (≥ tout submit qui a pu la voir, donc « utilisée par la frame en cours d'enregistrement » est couvert sans suivi par commande). Le maillon est **intrusif** : il vit dans l'enregistrement de slot de la ressource, alloué avec la ressource, donc une destruction n'alloue jamais et n'échoue jamais par manque de mémoire. Les entrées restent en FIFO = ordre des serials ; un gestionnaire de libération par sorte de ressource (pipelines graphiques, buffers, envois) ; libération :
- à `frame_begin`, après l'attente de la clôture : les entrées dont le serial ≤ `completed`, les plus anciennes d'abord, au plus `retire_per_frame` (64 au démarrage, à mesurer) ; le reste reste en file pour les frames suivantes, jamais abandonné, jamais d'erreur ;
- après toute attente device pleine : `completed = submitted`, toutes les entrées prêtes libérées d'un coup, sans borne ;
- à `abyssal_engine_destroy` : attente device, puis toute la file, puis le rapport de fuites.

Destruction pendant un enregistrement : autorisée. Si le pipeline détruit est celui lié dans la passe ouverte, il est délié ; les `cmd_push_constants` / `cmd_draw` suivants de la passe échouent avec `GRAPHICS_PIPELINE_HANDLE_EXCEPTION` ; les commandes déjà enregistrées restent valides jusqu'à la retirada.

**Attentes device restantes** (toutes comptées par `renderer_idle_count`) : `vkDeviceWaitIdle` ne sert plus qu'à (i) la recréation de swapchain (événement de redimensionnement, `OUT_OF_DATE` à l'acquisition, `OUT_OF_DATE` / `SUBOPTIMAL` au présent — les clôtures ne couvrent pas l'usage du moteur de présentation et des sémaphores, `VK_EXT_swapchain_maintenance1` n'est pas supposé), (ii) la perte de surface (`SURFACE_DESTROYED`, `APP_CMD_TERM_WINDOW` d'Android via `handle_events`, `VK_ERROR_SURFACE_LOST_KHR` à l'acquisition ou au présent — le swapchain et la surface sont détruits avant le retour, le device et les ressources de l'app survivent ; les frames suivantes ignorent avec `ABYSSAL_FRAME_SKIP_NO_SURFACE`), (iii) la destruction de l'engine (et la recréation du device). Détruire un pipeline n'attend plus jamais le GPU : il passe par la file de retrait.

### S4 — Allocateur GPU propre + buffers + staging + liaisons vertex / index

**Allocateur GPU** (`rendering/gpu_memory/gpu_alloc.c`, pur C, inspiré des principes de VMA sans son code, derrière la jointure `gpu_memory_backend` ; backend Vulkan `rendering/vulkan/vulkan_gpu_memory.c`) : chaque `VkDeviceMemory` vient de cet allocateur. Choix du type mémoire par intention (GPU_ONLY, UPLOAD, DYNAMIC) à partir des propriétés de heap/type ; les types dont les drapeaux sortent de `DEVICE_LOCAL | HOST_VISIBLE | HOST_COHERENT | HOST_CACHED` ne sont jamais utilisés. Un pool par (mémoire, catégorie GPU|STAGING, LINÉAIRE|OPTIMAL). Pas de taille de bloc fixe : chaque nouveau bloc est dimensionné depuis le heap et la requête (cible 256 MiB sur les heaps ≥ 1 GiB, heap/8 en dessous ; premier bloc cible/8, puis doublement jusqu'à la cible ; borné par `maxMemoryAllocationSize` et le heap) ; un refus du driver retentera à la moitié de la taille jusqu'à la requête, puis une allocation dédiée. Meilleur choix parmi les plages libres, aligné, scindé en au plus deux noeuds ; la libération fusionne avec les voisines libres en O(1) et **n'alloue jamais** ; au plus `gpu_empty_blocks_kept` blocs vides par pool sont conservés (hysterèse), les autres retournent au driver. Allocations dédiées (`VkMemoryDedicatedAllocateInfo`, Vulkan 1.1 core) quand le driver l'exige/préfère ou si la requête ≥ cible / `gpu_dedicated_threshold_div`, sauf si le compte d'allocations vivantes dépasse `gpu_alloc_count_soft_percent` de `maxMemoryAllocationCount` ; atteindre la limite échoue proprement (`GPU_OUT_OF_MEMORY_EXCEPTION`). L'allocateur garde le côté **physique** (engagé, utilisé, pics, blocs, dédiés, par heap, nombre de `VkDeviceMemory` vivants) ; le côté **logique** (ce que S5 comptera) est `memory_accounting` (GPU = somme des tailles driver des buffers vivants, STAGING = buffers de staging vivants). Les deux ne sont jamais mélangés. Absents délibérément : défragmentation, `VK_EXT_memory_budget`, buddy/TLSF, aliasing, mémoire non cohérente ou allouée paresseusement, protégée, sparse, threads, `VK_KHR_buffer_device_address`. Pas de VMA, pas de nouvelle dépendance.

**Buffers** (`core/engine_buffers.{h,c}`, `rendering/buffer/buffer_store.{h,c}`, S4) : l'application crée des buffers (sommets, indices) décrits sans type Vulkan via `abyssal_engine_create_buffer(engine, &desc, &buffer)` en IDLE ou dans la phase de mise à jour d'une frame (pas après l'acquisition : `ENGINE_STATE_EXCEPTION`). `desc` : `size` (> 0, ≤ 2^56), `usage` (`ABYSSAL_BUFFER_USAGE_VERTEX` et/ou `_INDEX`, rien d'autre), `update_rate` (`ABYSSAL_UPDATE_STATIC` ou `_DYNAMIC`), `initial_data` optionnel (copié), `debug_name` optionnel (copié, nommé dans le rapport de fuites). Cycle de vie central : valider → slot de pool (bloc croît à la demande) → partie GPU : taille du driver requise (`vkGetBufferMemoryRequirements2`, Vulkan 1.1 core) → **réserver** cette taille logique en catégorie GPU (STAGING pour les buffers de staging) → allouer + lier → **valider**. Toute erreur défait chaque étape précédente dans l'ordre inverse (réservation annulée, échec compté dans sa catégorie, `last_error` défini) et ne retourne aucun handle ; seule la capacité de pool acquise par la tentative est conservée pour la réutilisation. Les handles sont 64 bits (génération hauts, slot bas) ; le maillon de retrait vit dans l'enregistrement de slot.

- **STATIC** : mémoire device-local, remplie par des copies de staging ; sur un GPU intégré (mémoire device-local visible de l'hôte) les données initiales sont écrites directement, les mises à jour ultérieures passent par le staging. Une mise à jour STATIC est une opération du chemin de création (alloue une plage de staging + un enregistrement d'envoi) et est copiée dans le buffer à la tête de la prochaine frame enregistrée : chaque dessin enregistré après l'appel les voit, les dessins des frames déjà soumises non. Sûr tant que des frames antérieures lisent encore le buffer.
- **DYNAMIC** : mémoire visible de l'hôte cohérente, `RENDERER_FRAMES_IN_FLIGHT` (2) copies dans un seul `VkBuffer`, la liaison sélectionne la copie du slot de frame courant. Une écriture va uniquement dans la copie courante ; au `frame_begin` suivant, après l'attente de la clôture, les plages écrites sont recopiées dans la copie du nouveau slot (liste des plages sales, pas d'allocation). La mémoire device-local + visible de l'hôte (ReBAR) est privilégiée quand le heap est UMA ou un BAR d'au moins `gpu_bar_min_heap_bytes` dans `gpu_bar_max_usage_percent`.
- **Staging** : mémoire visible de l'hôte cohérente, catégorie STAGING, retirée par serial après sa copie.
- Les buffers créés avant l'existence du device (init de l'application, Android avant `INIT_WINDOW`) sont conservés comme copie CPU (`PENDING_DEVICE`, catégorie HOST) ; les mises à jour vont sur cette copie ; la partie GPU est créée avec la première surface. Si cette création échoue, le buffer est **FAILED** : `buffer_status` retourne le statut de création (ex. `GPU_OUT_OF_MEMORY_EXCEPTION`), lier est l'erreur de commande `GRAPHICS_BUFFER_UNREADY_EXCEPTION`, une erreur est loguée, la destruction est la seule opération possible.

**Envois (uploads)** : enregistrés juste après l'acquisition, avant toute passe (barrière vertex-input/transfert → transfert avant la première copie, transfert → transfert entre copies, transfert → vertex-input après la dernière), dans l'ordre FIFO (les mises à jour qui se chevauchent gardent leur ordre). Une frame sans image (minimisée, pas de surface) soumet les envois pendants seuls sur son slot : cela **compte comme un submit** pour les serials, donc les plages de staging retirent normalement ; si le tampon de commandes ne peut commencer, `frame_end` rapporte l'erreur et les envois restent pendants.

**Liaisons et dessins indexés** : `cmd_bind_vertex_buffers(cmd, premier, count, buffers, offsets)` — `count ≥ 1`, `premier + count ≤ ABYSSAL_ENGINE_MAX_VERTEX_BINDINGS`, chaque buffer PRÊT avec l'usage VERTEX, `offset < taille`. `cmd_bind_index_buffer(cmd, buffer, offset, type)` — `type` UINT16/UINT32, usage INDEX, `offset` multiple de la taille d'index et `< taille`. `cmd_draw_indexed(cmd, index_count, instance_count, first_index, vertex_offset, first_instance)` — un pipeline lié, un buffer d'index lié, `(first_index + index_count) × taille_d'index ≤ taille − offset` ; les liaisons vertex comme ci-dessous.

Validation des dessins (`cmd_draw` et `cmd_draw_indexed`, remplace la règle S2 « un pipeline avec attributs est refusé ») : chaque liaison du pipeline lié lue par un attribut doit être liée (`GRAPHICS_VERTEX_BINDING_EXCEPTION`, ou `RESOURCE_INVALID_HANDLE_EXCEPTION` si son buffer a été détruit dans la passe). Plage : le dernier élément lu doit finir dans le buffer — liaisons par vertex : `first_vertex + vertex_count` éléments pour `cmd_draw`, un élément pour `cmd_draw_indexed` (le CPU ne lit pas les valeurs d'index) ; liaisons par instance : `first_instance + instance_count` éléments. Un count de 0 est un no-op valide. Une liaison que aucun attribut ne lit peut rester non liée. Les liaisons ne survivent pas à la passe. La sémantique de la première erreur de §S2 est inchangée.

Nouveaux statuts (propre table X-macro `core/gpu_resource_exceptions.h`, agrégée après `FRAME_EXCEPTIONS`, valeurs existantes inchangées ; partagée avec Android via `abyssal_engine_status_string`) : `GPU_OUT_OF_MEMORY_EXCEPTION`, `GRAPHICS_BUFFER_EXCEPTION`, `GRAPHICS_BUFFER_UNREADY_EXCEPTION`, `GRAPHICS_VERTEX_BINDING_EXCEPTION`.

**État stable** : après la montée en chauffe, les frames avec mises à jour DYNAMIC, liaisons et dessins indexés ne font aucune allocation hôte ni aucun `vkAllocateMemory` (tests 038 les deux modes, 041 sur un GPU : le compteur d'allocation du driver reste plat, les ré-envois STATIC sous-allouent depuis le bloc de staging conservé).

### S5 — Budgets et refus sur la comptabilité (API v12)

La politique mémoire passe de FREE à **CONTROLLED** via `config.memory` (`abyssal_engine_memory_config` : policy FREE ou CONTROLLED, budget par catégorie, budget total ; tout zéro = FREE sans plafond).

- `abyssal_engine_set_memory_budget(engine, category, bytes)` : tout état. Ne libère jamais (décision 3). Catégorie hors plage : `INVALID_PARAMETER_EXCEPTION`.
- `abyssal_engine_set_memory_total_budget(engine, bytes)` : tout état. Idem pour `total_budget`.
- `abyssal_engine_last_memory_failure(engine, &failure)` : tout état. Détail de la dernière requête refusée ou échouée ; `sequence` change à chaque nouvelle ; `reason` NONE quand il n'y en a pas.
- `abyssal_engine_add_memory_reclaimer(engine, reclaimer, user)` : hors d'une passe. La même paire deux fois : `INVALID_PARAMETER_EXCEPTION`. Son enregistrement est en mémoire HOST et peut être refusé (pas de passe de reclaim pour lui).
- `abyssal_engine_remove_memory_reclaimer(engine, reclaimer, user)` : tout état, une réclamante incluse (la supprimée n'est plus appelée). N'alloue jamais. Paire non enregistrée : `INVALID_PARAMETER_EXCEPTION`.
- `frame_stats.over_budget_mask` : CONTROLLED, fixé à `frame_end` : bit k = catégorie k au-dessus de son budget, `ABYSSAL_MEMORY_TOTAL_BIT` = le total. Mis sur chaque frame tant que le dépassement dure ; 0 en FREE.

**Règle de refus** (CONTROLLED seulement). Une requête de `r` octets logiques dans la catégorie `c` est refusée quand `held[c] + r > budget[c]` (une catégorie avec un plafond), vérifié **d'abord**, ou `sum over c of held[c] + r > total_budget` (un total avec un plafond), vérifié **ensuite**, où `held` = courant + en attente (réservé, pas encore engagé). La frontière est exacte : une requête qui atteint exactement le budget est acceptée, un octet de plus est refusé. Le refus ne change rien d'autre que le détail de l'échec (`reason` BUDGET ou TOTAL_BUDGET, catégorie, demandé, utilisé, budget, `infra_over_budget`, `sequence`). Tailles logiques : HOST = la taille demandée à l'allocateur ; GPU et STAGING = la taille requise par le driver (remplissage inclus), connue avant l'allocation ; un buffer en attente du device réserve `size × copies` (DYNAMIC 2, STATIC 1) en GPU. La mémoire physique du device n'est jamais comparée avec un budget.

**Séquence de refus** (`create_graphics_pipeline`, `create_buffer`, `update_buffer` d'un buffer STATIC ; `add_memory_reclaimer` s'arrête à l'étape 1) :
1. la requête est refusée avant toute allocation ; l'appel annule ce qu'il avait fait (rien gardé) ;
2. les réclamantes s'exécutent une fois chacune, dans l'ordre d'enregistrement, avec le détail de l'échec (une réclamante ajoutée durant cette passe est appelée dedans ; une retirée est sautée) ;
3. les ressources détruites encore en attente du GPU sont libérées : quand une est en file, l'engine attend le device, puis les libère (chemin de création seulement, jamais à l'intérieur d'une frame acquise) ;
4. l'appel est retenté une fois. Un second refus est définitif : `MEMORY_BUDGET_EXCEEDED_EXCEPTION`, `refusals + 1` (la catégorie, et `total_refusals` pour le total), le détail conservé pour `abyssal_engine_last_memory_failure`, une ligne de log WARNING.

Pas de récursion : une création faite par une réclamante n'est jamais secourue par les réclamantes. FREE ne refuse jamais et n'appelle jamais les réclamantes.

### S6 — Textures, sampler, binding sets et anneau uniforme transitoire (API v13)

**Textures** (`core/engine_textures.{h,c}`, `rendering/texture/texture_store.{h,c}`) : 2D, formats couleur échantillonnables, données initiales optionnelles, chaîne de mips optionnelle générée par le GPU, usage `SAMPLED` ou `RENDER_TARGET`, un niveau de mip, pas de données initiales pour les cibles de rendu, pas de `update_texture` sur celles-ci. Cycle de vie central : valider → slot + copie du nom (HOST) → partie device → commit ; toute échec défait les étapes précédentes. Image créée sans mémoire (taille du driver), cette taille **réservée en GPU avant que la mémoire existe**, mémoire de l'allocateur GPU (type OPTIMAL), une vue par niveau, puis les données initiales dans un buffer de staging (STAGING) ou une initialisation de layout en file d'attente. Avant l'existence du device, une texture garde sa copie CPU et réserve la taille non compressée de chaque niveau en GPU (refusable) ; à la première surface, l'image est créée, l'estimate est remplacé par la taille du driver et les copies sont mises en file. Une création refusée ou échouée laisse l'objet FAILED : `texture_status` retourne le statut de création, lier est l'erreur de commande `GRAPHICS_TEXTURE_UNSUPPORTED_EXCEPTION` ou le statut cible, une erreur est loguée, la destruction est la seule opération.

**Sampler** (`core/engine_textures.{h,c}`, `rendering/texture/sampler_store.{h,c}`) : filtres, mode de mipmap, modes d'adressage, `max_anisotropy` (0/1 = désactivé, clampé à la limite du device, refusé quand le device n'en a pas), range et biais LOD dans [-2, 2]. Pas de mémoire GPU (slot HOST seulement).

**Binding sets** (`core/engine_bindings.{h,c}`, `rendering/binding/{set_layout_cache,binding_set_store,descriptor_pool_plan}.{h,c}`) : un layout par entrée, explicite via `desc.layout`, ou `layout NULL` + (`pipeline`, `set_index`) = celui d'un pipeline vivant. Une entrée par descripteur du layout ; chacune nomme une ressource du bon type et usage (UNIFORM_BUFFER / UNIFORM_BUFFER_DYNAMIC : `ABYSSAL_BUFFER_USAGE_UNIFORM`, STORAGE_BUFFER : `_STORAGE`, texture : `ABYSSAL_TEXTURE_USAGE_SAMPLED`) ; offsets alignés sur le minimum du device et plages dans les limites du device (les minimums garantis de Vulkan avant l'existence du device). Un buffer DYNAMIC ne peut suivre qu'un descripteur `_DYNAMIC`. `buffer {0}` + UNIFORM_BUFFER_DYNAMIC = **l'anneau transitoire**. Layouts de jeu partagés par contenu (cache), référence-comptés, créés à la demande sur le device, détruits avec leur dernière référence. Pools de descripteurs : liste extensible, un set est alloué depuis le premier pool avec de la place, sinon un nouveau pool est créé (chemin de création). Les sets libérés retournent à leur pool (`FREE_DESCRIPTOR_SET`) ; les pools vidés au-delà de `descriptor_pools_empty_kept` sont détruits.

**Anneau uniforme transitoire** (`core/engine_transient.c`, DESIGN-0003 A.3) : un buffer de `RENDERER_FRAMES_IN_FLIGHT` segments (renderer kind TRANSIENT : usage uniforme seulement, visible de l'hôte, persistantement mappé, une copie, catégorie STAGING). Taille initiale du segment `config.transient_ring_bytes` (`0` = tunable `transient_ring_segment_bytes`, 1 MiB), réservée à la création (refusable : `MEMORY_BUDGET_EXCEEDED_EXCEPTION`, sans exemption) et remplacée par la taille du driver quand le device existe. `frame_begin` réinitialise le segment du slot dont la clôture a été attendue. Une demande qui ne tient pas est refusée en entier (jamais tronquée) : `*data` NULL, erreur de commande `TRANSIENT_RING_EXHAUSTED_EXCEPTION`. Une demande refusée marque une croissance : au `frame_begin` suivant (étape 6) le segment devient `max(2 × segment, plus petite puissance de 2 ≥ ce que la frame a demandé)`, plafonné à `config.transient_ring_max_bytes` (≤ 2 GiB). La croissance crée un nouveau buffer, réécrit les descriptor sets de tous les binding sets nommant l'anneau et retire l'ancien buffer et les anciens sets par serial de frame (sans attente). C'est la **seule allocation du chemin de frame** (whitelistée par `tst/check_frame_alloc.sh`). Une croissance refusée (budget, driver, plafond) garde l'ancien anneau, est rapportée dans `frame_info.transient_status` et un WARNING, et est retentée après `transient_growth_retry_frames` frames (60) ou immédiatement après un changement de budget ; `config.transient_growth = ABYSSAL_TRANSIENT_GROWTH_NONE` la désactive. `frame_stats.transient_used / transient_refused / transient_grew` et `memory_stats.transient_segment_bytes / transient_segments / transient_grow_count` la rapportent. `memory_stats.transient_high_water` est le plus grand nombre d'octets d'anneau utilisé par une frame depuis la création (alignement inclus, la frame en cours compte) : une application qui ne doit jamais croître pendant le jeu taille `config.transient_ring_bytes` (ou appelle `abyssal_engine_reserve_transient` au chargement) avec cette valeur.

`cmd_transient_alloc(cmd, size, &data, &offset)` / `cmd_transient_uniform(cmd, size, data, &offset)` : `size` octets du segment courant de l'anneau, alignés ; `data` valide jusqu'à `frame_end` ; `offset` = le décalage dynamique pour une entrée de l'anneau. **Aucune allocation, aucune attente.** `data` et `dynamic_offset` non NULL, `size > 0` (GRAPHICS_COMMAND_EXCEPTION) ; pas d'anneau (pas de device, création de l'anneau refusée) : `TRANSIENT_RING_EXHAUSTED_EXCEPTION`.

**Dessin** ajoute : chaque set du layout du pipeline lié doit être lié avec un set compatible avant `cmd_draw` / `cmd_draw_indexed` (`GRAPHICS_BINDING_SET_INCOMPATIBLE_EXCEPTION`), et les ressources d'un set lié doivent encore être vivantes (`RESOURCE_INVALID_HANDLE_EXCEPTION`, vérifié via `engine->destroy_epoch` : la destruction d'une texture, d'un sampler ou d'un buffer déplace l'époque, un set est revérifié une fois par époque). Les liaisons des sets ne survivent pas à la passe ; la règle de la première erreur de §S2 est inchangée.

Nouveaux statuts (à la fin de `core/exceptions/gpu_resource_exceptions.h`, valeurs antérieures inchangées) : `GRAPHICS_TEXTURE_EXCEPTION`, `GRAPHICS_TEXTURE_UNSUPPORTED_EXCEPTION`, `GRAPHICS_SAMPLER_EXCEPTION`, `GRAPHICS_BINDING_SET_EXCEPTION`, `GRAPHICS_BINDING_SET_INCOMPATIBLE_EXCEPTION`, `GRAPHICS_RESOURCE_UNREADY_EXCEPTION`, `TRANSIENT_RING_EXHAUSTED_EXCEPTION`. Suivi de revue (toujours API v15) : `GRAPHICS_SAMPLER_UNSUPPORTED_EXCEPTION` (= 59, anisotropie > 1 sans `samplerAnisotropy`), `settings.debug = 2` (`ABYSSAL_ENGINE_DEBUG_SYNC`, validation de synchronisation). Barrières d'upload STATIC corrigées (aléa réel sur les buffers uniform/storage, trouvé par le test 056) ; aucun aléa inter-frames sur les images d'application. Limite connue (performance) : l'attente `imagesInFlight` fait attendre le frame N-1 (à corriger par des numéros de série par image).

### S7 — Cibles de rendu et passes applicatives (API v14)

**Passes et cibles** (`abyssal_engine_pass_desc { colors, color_count, depth }`, `rendering/description/pass_description.{h,c}`, `rendering/vulkan/vulkan_rendering.{h,c}`) :
- Description NULL = l'image du swapchain effacée en noir opaque (comme avant).
- Une cible couleur `{ 0 }` est l'image du swapchain de la frame (au plus une, stockée avec STORE_KEEP) ; toute autre cible couleur est une texture RENDER_TARGET d'un format couleur. La cible de profondeur est une texture RENDER_TARGET d'un format de profondeur.
- Load CLEAR / KEEP / DONT_CARE ; store KEEP / DONT_CARE. Toutes les cibles d'une passe ont la même taille.
- Au plus `ABYSSAL_ENGINE_MAX_COLOR_ATTACHMENTS` (8, structurel) cibles couleur. Le GPU `maxColorAttachments` est vérifié à `pass_begin` (`GRAPHICS_PASS_EXCEPTION`) et à la construction du pipeline (`GRAPHICS_PIPELINE_ATTACHMENT_EXCEPTION`).
- `frame_end` ajoute la passe noire par défaut quand aucune passe de la frame n'a écrit l'image du swapchain.

**Textures de cible de rendu** (`abyssal_engine_create_texture`) :
- Usage `ABYSSAL_TEXTURE_USAGE_RENDER_TARGET`, plus `SAMPLED` pour les cibles couleur. Un niveau de mip, pas de données initiales, `abyssal_engine_update_texture` refusé (`GRAPHICS_TEXTURE_UNSUPPORTED_EXCEPTION`).
- Formats de profondeur `D32_FLOAT`, `D24_UNORM_S8_UINT`, `D16_UNORM` : cible de rendu seulement, ils ne peuvent pas être échantillonnés en v14. Le stencil est effacé avec la profondeur ; pas d'état de stencil.
- Le format est vérifié sur le device (fonctionnalité d'attache couleur ou profondeur).

**Modes de taille** : `ABYSSAL_TEXTURE_SIZE_SWAPCHAIN` (width = height = 0) suit l'étendue du swapchain : quand le swapchain est recréé avec une autre étendue, le moteur le reconstruit (device à l'arrêt, ancienne image libérée d'un coup, les binding sets le nommant sont réécrits en place). Taille fixe : l'application détruit et recrée. La mémoire d'une cible de la taille du swapchain est une réservation NORMAL (budgétée, jamais forcée). Si elle est refusée ou échoue, la cible reste sans image (état FAILED avec le statut, un WARNING) ; le moteur réessaie au prochain changement d'étendue.

**Synchronisation** (pas de graphe de rendu) : le backend suit le layout courant de chaque image de cible au moment de l'enregistrement. `pass_begin` déplace chaque cible vers son layout d'attache avec une barrière depuis sa dernière utilisation (lecture shader ou écriture d'attache). `pass_end` déplace chaque cible couleur SAMPLED vers SHADER_READ_ONLY_OPTIMAL pour les passes suivantes. Un binding set nommant une cible de la passe ouverte ne peut pas être lié dans cette passe (`GRAPHICS_PASS_TARGET_SAMPLED_EXCEPTION`).

**Compatibilité pipeline / passe** : une signature 64 bits est calculée depuis les attachements du pipeline à la création et depuis les cibles de la passe à `pass_begin` (`rendering/description/pass_description.c`, pure). `cmd_bind_pipeline` compare les deux entiers et refuse une incohérence avec `GRAPHICS_PASS_INCOMPATIBLE_EXCEPTION`.

**Backend** (`rendering/vulkan/vulkan_rendering.c`) : le seul fichier qui connaît le `VkRenderPass` classique (DESIGN-0003 3.7). Il possède le passe swapchain (infrastructure `SWAPCHAIN_PASS`), un cache de render passes, un cache de framebuffers, les passes compatibles utilisées par les pipelines, et les barrières. La création au premier usage d'une combinaison de cibles alloue en HOST (refusable comme toute création ; échec = `GRAPHICS_RENDER_EXCEPTION`) ; les frames suivantes les réutilisent sans allocation.

**Destruction** : `abyssal_engine_destroy_texture` passe par la file de retrait S3 comme toute texture (§8.13) : le handle est obsolète tout de suite, l'image et les framebuffers en cache sont libérés quand le serial est terminé, sans attente du device. Tout est détruit avec le device.

Nouveaux statuts (à la fin de `core/exceptions/gpu_resource_exceptions.h`) : `GRAPHICS_PASS_INCOMPATIBLE_EXCEPTION`, `GRAPHICS_PASS_TARGET_SAMPLED_EXCEPTION`.

**Formats et alias (source compatible)** : `abyssal_engine_format` type les formats de texture et d'attachement de pipeline (`depth_format` ajouté à la description des attachements). `abyssal_engine_color_format` et `ABYSSAL_COLOR_FORMAT_SWAPCHAIN` restent comme alias dépréciés de `abyssal_engine_format` et `ABYSSAL_FORMAT_SWAPCHAIN`.

### S8 — Couche assets : fichiers, références et cache (API v15)

La couche assets transforme les fichiers de la source de fichiers de l'hôte en ressources du moteur. Elle se situe au-dessus du cycle de vie des ressources : un chargement lit le fichier, le décode sur le CPU et crée ses ressources avec les mêmes appels internes que l'API publique (`create_texture` avec données initiales, `create_buffer`), donc validation, budgets, refus, destruction différée et statistiques s'appliquent inchangés.

- Source : `config.assets.source` avec `read` et `release` définis ensemble (sinon `INVALID_PARAMETER_EXCEPTION`). La couche assets est créée par `abyssal_engine_create` seulement quand `read` est défini. Sans source, `abyssal_engine_load_asset` retourne `ENGINE_STATE_EXCEPTION` et les statistiques sont toutes nulles.
- Types (`abyssal_engine_asset_type`) : TEXTURE (le fichier brut ATEX dans n'importe quel format couleur échantillonnable, ou PNG sur le build PC, qui donne RGBA8_SRGB avec une chaîne de mips complète), MESH (le fichier brut AMSH : buffer de sommets et buffer d'index optionnel), SHADER (SPIR-V vérifié par le chargeur existant, gardé en mémoire hôte, aligné sur 4 octets), AUDIO (Ogg décodé en PCM 16 bits, build PC seulement), DATA (les octets bruts). PNG et Ogg sont `ASSET_UNSUPPORTED_EXCEPTION` sur les builds sans leur codec, et tout contenu non reconnu pour son type l'est aussi.
- Formats bruts : `abyssal_engine_texture_file_header` (magie "ATEX") et `abyssal_engine_mesh_file_header` (magie "AMSH"), 32 octets, little-endian, version 1. Ils sont parsés octet par octet, avec des vérifications exactes de taille et de plage d'index, sur chaque plateforme.
- Clé et références : la clé est le chemin (non vide, au plus 255 octets, pas de "..", relatif à la racine de la source). `load_asset` et `retain_asset` ajoutent une référence, `release_asset` en retire une. Le même chemin retourne le même asset sans une seconde lecture. Après sa dernière libération l'asset est mis en cache : ses ressources restent vivantes et un chargement ultérieur de ce chemin les réutilise.
- Cache : `config.assets.cache_max_bytes` (défaut 64 MiB ; `ABYSSAL_MEMORY_UNLIMITED` = pas de limite ; `0` = éviction immédiate) borne les octets CPU et GPU des assets mis en cache ensemble ; les assets les plus anciens libérés sont évictés en premier. `abyssal_engine_set_asset_cache_limit` change la limite à l'exécution, `abyssal_engine_unload_unused_assets` évicte tous les assets mis en cache.
- Budgets : sous la politique CONTROLLED, l'étape 1 de la séquence de refus évicte les assets mis en cache (les plus anciens d'abord) jusqu'à ce que la catégorie refusée ou le total ait les octets manquants, puis les réclamantes de l'application s'exécutent ; la même éviction a lieu quand `abyssal_engine_set_memory_budget` abaisse un budget en dessous de son utilisation. Les assets référencés et les ressources de l'application (cibles de rendu incluses) ne sont jamais évictés. La politique FREE n'évicte jamais pour les budgets.
- Ownership : les textures et buffers d'un asset lui appartiennent ; `abyssal_engine_destroy_texture` / `_destroy_buffer` sur elles est `ENGINE_STATE_EXCEPTION`.
- Mémoire : la comptabilité et les payloads CPU passent par l'allocateur hôte (en-tête 16 octets : taille, catégorie, magie "ABLK"), dans la catégorie HOST, et AUDIO pour le PCM. Rien n'est préalloué : la table de slots du resource manager croît par blocs de 32 slots et le registre des assets croît à la demande.
- Chemin de frame : les accesseurs et `get_asset_stats` n'allouent rien. `load_asset` est refusé à l'intérieur d'une frame acquise (`ENGINE_STATE_EXCEPTION`) : charger entre les frames ou avant la première. Avant l'existence du device, les textures et les buffers gardent leur copie CPU jusqu'à la première surface, comme pour `create_*`.
- Thread : le thread engine seulement, comme tout appel `abyssal_engine_*`. Les callbacks de la source de fichiers s'exécutent sur ce thread, de façon synchrone, à l'intérieur de `load_asset`.
- Fuites : les assets encore référencés à `abyssal_engine_destroy` sont listés, un WARNING chacun ("asset layer: resource '<path>' still referenced at shutdown (<n> reference(s))"), puis détruits avec les assets mis en cache.
- Plateformes : PC `abyssal_platform_glfw_file_source` (chemins relatifs au répertoire courant, le répertoire du jeu sous `run_app` ; voir `platform/glfw/README.md`). Android `android_assets_file_source` (assets de l'APK, installés par le pont Android ; l'hôte Android est un dépôt séparé).
- Limites connues (S8) : les chargements sont synchrones (pas de chargement asynchrone ou streamé, pas de hot reload) ; aucun format de mesh à part le brut AMSH (pas de glTF / OBJ) ; PNG et Ogg seulement sur le build PC ; les assets audio sont décodés mais rien ne les joue (pas de backend audio dans l'API de frame encore) ; pas de hot reload ; la limite du cache compte les octets CPU et GPU ensemble.

### Déterminisme

`abyssal_engine_step(engine, events, n)` exécute un pas fixe (même `engine_process_events` qu'une frame, puis `app->update`, sans l'horloge ni le rendu) : même binaire, même machine et même journal d'événements donnent le même état. Le hash d'état de l'API v9 (`abyssal_engine_state_hash`) n'existe plus ; la déterminisme repose maintenant sur le pas fixe et l'interpolation `alpha` (`[0, 1)`) dont le render dispose pour interpoler `précédent → courant`. Pas de spiral de rattrapage : le temps abandonné par le clamp de rattrapage est perdu.

### Headless

Un hôte sans pont Vulkan (`vk_create_surface` NULL) est headless : `SURFACE_CREATED` est rejeté avec `INVALID_PARAMETER_EXCEPTION` (l'engine reste utilisable), `present` est NULL, aucune fonction Vulkan n'est appelée (même pas à la destruction), les frames ne font que faire avancer le pas fixe (`rendered = 0`). Aucun shader (`shader_count == 0`) n'est autorisé qu'en mode headless ; un hôte fenêtré doit fournir une description VERTEX et une FRAGMENT ou la création échoue avec `GRAPHICS_SHADER_EXCEPTION`.

---

## Points d'entrée host

### PC — `abyssal_platform_glfw_run_app` (mode engine conduit)

Le runtime PC expose `abyssal_platform_glfw_run_app(argc, argv, &desc, &app)` : l'exécutable complet de `bin/main.exe` — parsing CLI (`--help`, `--list-gpus`, `--gpu-id`, `--windowed`, `--max-frames`, …), `chdir` à la racine du jeu (parent de `bin/`), `load_settings` (défauts < INI < CLI), chargement des shaders SPIR-V, fenêtre GLFW, mise en file de `SURFACE_CREATED`, `fill_host` (pont WSI, dont `host.thread_id`), `abyssal_engine_create` avec `config.app` (l'init de l'app charge ses shaders et crée ses pipelines), boucle `poll_events` → `abyssal_engine_frame`, teardown (`abyssal_engine_destroy` puis `shutdown`). Codes de sortie 0 / 1 / 2. `abyssal_platform_glfw_run` s'arrête au premier statut de frame différent de `RETURN_SUCCESS` ; les frames ignorées et un échec de build différé de pipeline (rapporté une fois dans les statistiques) ne l'arrêtent pas. Un hôte conduit par l'application appelle lui-même `poll_events` et les primitives de frame.

### Android — `abyssal_android_app`

Le runtime Android (dépôt séparé `platform/android`) possède la boucle (`android_main`, un `abyssal_engine_frame` par itération, `clock_gettime(CLOCK_MONOTONIC)`) et le cycle de vie des surfaces (`APP_CMD_INIT_WINDOW` → `SURFACE_CREATED`, `APP_CMD_TERM_WINDOW` → `SURFACE_DESTROYED` délivré immédiatement, `APP_CMD_PAUSE/RESUME` → arrêt/reprise des frames, touche Retour → `QUIT`). L'application fournit ses callbacks via le symbole `abyssal_android_app(const abyssal_android_context* /* assets APK */, abyssal_engine_app* app)` (`platform/android/src/android_app.h`) ; le démo est `platform/android/demo/android_demo_app.c`. L'init de l'app lit les shaders SPIR-V depuis les assets (`AAssetManager`) en une `abyssal_engine_shader_desc` par module et crée le pipeline de l'app avec `abyssal_engine_create_graphics_pipeline`. Le thread `android_main` est le seul à appeler l'engine (`host.thread_id` = `gettid()` pour la vérification de thread en mode debug).

---

## Contrat de thread

Le **thread engine** est le thread qui appelle `abyssal_engine_create`. Toute fonction d'une instance s'exécute sur ce thread, les callbacks de l'app inclus (ils sont appelés de l'intérieur de l'appel qui les déclenche). Aucune fonction ne verrouille. Chaque point d'entrée est tagué par son état autorisé ; avec `settings.debug` et `host.thread_id` définis, chaque point d'entrée compare le thread appelant au thread engine et refuse un appel d'un autre thread avec `ENGINE_THREAD_EXCEPTION` (sinon pas de vérification : coût zéro). Depuis S3, `abyssal_engine_destroy` est vérifié aussi : appelé d'un autre thread avec la vérification active, il ne libère rien (une fuite est plus sûre qu'une destruction sous le thread engine), définit `last_error` à `ENGINE_THREAD_EXCEPTION` et logue une erreur. Les callbacks GLFW tournent dans `glfwPollEvents`, sur le même thread. L'hôte Android remplit `thread_id` avec `gettid`, le PC avec `GetCurrentThreadId` / `pthread_self`.

---

## Règle de langage (décision utilisateur, 2026-11-27, DESIGN-0003 A.6)

1. Tout ce qui est dans ce repository est **C** : engine, backend, allocateur, code plateforme (GLFW, Android), outils internes. L'engine est un engine en C. **Exception :** les tests Catch2 restent en C++ (`.cpp`, `engine/tst/000–006`). Une exception documentée de plus : `engine/tst/032_test_cxx_headers.cpp` est du C++ mais n'est **pas** Catch2 ; il existe seulement pour prouver qu'un consommateur C++ compile et lie contre les en-têtes publics.
2. Les bibliothèques personnelles `libs/c_utils` et `libs/vulkan_utils` sont en C aussi.
3. Les applications, outils de développement et tout ce qui est proche de la couche application s'écrivent en **C++** désormais. Les applications existantes 00/01 restent telles quelles (pas de réécriture ni migration) : la règle régit les travaux neufs.
4. Les en-têtes publics de l'engine (`engine.h`, `core/return_codes.h`, `core/*_exceptions.h`) restent valides en C utilisables depuis C++ : déclarations dans des gardes `#ifdef __cplusplus extern "C" { ... }` (vérifié par le test 032).

Le C++ existant dans la build (`LANGUAGES C CXX`, édition de liens en C++) est laissé en l'état. Le `launcher/` est en C (décision utilisateur, 2026-11-27).

---

## IDEA

# IDEA — `abyssal-engine/engine`

Intention du moteur : une bibliothèque **passive** en C (Vulkan) qu'un hôte pilote frame par frame, plutôt qu'un framework possédant la boucle principale.

## Principes

- L'**application décide de ses shaders** ; l'engine n'en impose aucun.
- L'engine expose des **abstractions graphiques réutilisables** (pipeline, layout, vertex input, états, buffers) et les traduit vers Vulkan.
- **Vulkan reste le backend actuel** (1.1 minimum) ; les abstractions doivent rester génériques.
- **Évolution progressive** : chaque étape préserve un moteur fonctionnel, pas de réécriture globale.
- Une **API C claire, cohérente et explicite**.
- **Pas d'allocation sur le chemin nominal de la frame** ; la mémoire est fournie par l'hôte via `config.allocator` et comptée par catégorie (politique FREE en attendant les budgets S5).
- **Un seul thread engine**, vérifié en mode debug ; destruction différée des ressources (file de retrait, serials GPU) ; `vkDeviceWaitIdle` réservé aux chemins rares (recréation de swapchain, perte de surface, destruction de l'engine).

## Statut

API **v16** (étapes S1 à S8 de Mission-0003 = API v15, plus Mission 0007 — `abyssal_engine_get_device_lost` et les quatre compteurs d'anomalie, additifs — et Mission 0008 — négociation de taille des neuf getters, **non additive**) :

- **S1** (API v9) : allocateur hôte + comptabilité par catégorie (HOST, GPU, STAGING, AUDIO), politique FREE.
- **S2** (API v10) : pool de handles 64 bits + magasin de pipelines ; Vulkan 1.1 plancher ; primitives de frame + encodeur de commandes ; deux modes (application conduite / engine conduite).
- **S3** (API v10) : numéros de série GPU + slots de frame (2 en vol) + file de retrait intrusive (`retire_per_frame`) + attentes device résiduelles uniquement.
- **S4** (API v11) : allocateur GPU propre + buffers STATIC/DYNAMIC + staging + liaisons vertex/index et dessins indexés.
- **S5** (API v12) : politique CONTROLLED, budgets par catégorie et total, refus explicites avec détail, réclamantes de l'application, statistiques publiques.
- **S6** (API v13) : textures, sampler, binding sets (cache de layouts de jeu, pools de descripteurs extensibles), anneau uniforme transitoire (un segment par frame en vol, croissance à la demande, plafond 2 GiB).
- **S7** (API v14) : cibles de rendu et passes applicatives (couleur, profondeur, jusqu'à 8 cibles couleur), cache de render passes / framebuffers, barrières, signature de compatibilité pipeline / passe.
- **S8** (API v15) : couche assets (chargement par path, formats ATEX / AMSH, références, cache borné, éviction, ownership des textures/buffers d'un asset).
- **Mission 0007** (API v16, additive) : `abyssal_engine_get_device_lost` (état LOST collant du renderer) et les quatre compteurs d'anomalie de comptabilité de `abyssal_engine_memory_stats` (`over_release_count` / `_bytes`, `retire_underflow_count` / `_bytes`).
- **Mission 0008** (API v16, **non additive**) : `abyssal_engine_get_memory_stats`, `abyssal_engine_last_memory_failure`, `abyssal_engine_frame_begin/_end/_frame`, `abyssal_engine_get_asset_stats`, `abyssal_engine_asset_mesh`, `abyssal_engine_asset_audio` et `abyssal_engine_list_gpus` prennent un argument `uint32_t` taille (le `sizeof` du struct de l'appelant) ; refus `INVALID_PARAMETER_EXCEPTION` et rien n'écrit sinon. Exportés sous `_v16` par macros dans `core.h` : le suffixe `_v16` est le mécanisme de compatibilité (décision D1), pas un renommage en v17.

Versions d'API atteintes : 9 (S1), 10 (S2, conservé par S3), 11 (S4), 12 (S5), 13 (S6), 14 (S7), 15 (S8), 16 (Mission 0007). La version finale de l'API engine est `ABYSSAL_ENGINE_API_VERSION == 16` (`engine/src/api/engine/core.h`, incluse par `engine.h`).
- **Mission 0009 (audio)** : mixeur logiciel propriétaire + API publique `audio.h` (additive, v16), rendu `abyssal_engine_audio_render` lock-free appelé depuis le thread audio de l'hôte ; l'engine ne lie plus OpenAL (inchangé par Mission 0010).
- **Mission 0010 (audio device layer)** : l'engine possède maintenant la bibliothèque de périphérique audio (miniaudio 0.11.26, vendue en un seul fichier sous `engine/src/audio/device/vendor/`, MIT-0/Unlicense, notice conservée, compilée avec les seuls `MA_NO_*` nécessaires) derrière un seam privé : aucun type/macro/symbole `ma_*` n'est visible hors de `audio/device/audio_device.c` (une seule unité de compilation). API additive v16 : `abyssal_engine_audio_open_device()` (négocie le périphérique sans démarrer les callbacks, ouvre le mixeur au taux réel, démarre), `abyssal_engine_audio_device_suspend()` / `abyssal_engine_audio_device_resume()`, `abyssal_engine_audio_get_device_info()` (taille figée 308 octets, `engine_abi.h`) : backend, taux réel, `has_device`, `name[256]`, `driver[32]`, événements collants `events`, `backend_mask`. Backends : `MANUAL` (0, chemin v16 inchangé, l'hôte tire avec `render`), `SYSTEM` (1, miniaudio WASAPI/PulseAudio/ALSA/AAudio/OpenSL ES, jamais le null backend, pas de bascule implicite), `NULL` (2, null horlogé miniaudio, tests uniquement). `stop_and_drain` garantit qu'aucun callback n'est en cours ni n'en commencera avant toute libération ; un arrêt non confirmé met le périphérique en quarantaine (compte AUDIO conservé, jamais libéré sous un callback, test 066). `platform/glfw` passe sur l'appareil engine-owned (`src/runtime/audio_session.c`) : lien OpenAL retiré (CMake, Makefile, pkg-config), `glfw_audio.{c,h}` et ses tests supprimés, `--no-audio` conservé. `platform/android` : miniaudio (AAudio, sinon OpenSL ES) remplace `android_audio.c` dans le CMake Android (source-only, sans NDK) ; test sur appareil `tst/030_test_android_audio_device.c` vérifié sur téléphone via `adb` (pas d'APK, `android_bridge.c` non câblé). Comportement silencieux unique : l'engine ne synthétise jamais le temps (l'hôte silencieux fait avancer les voix de exactement N frames via `render` dans un buffer défaussé, test 065). Voir `docs/engine-contract.md` §8.21-8.22 et `missions/0010-audio-device-layer.state.md`.

## Mission 0007 — Solid base (API v16)

Clôturée 2026-12-02 (dev leader : dev-leader-opus). Gate final 9/9 lanes : cmake debug/release 62/62, make debug/release, checks, ubsan, hardening x2, launcher ; 0 avertissement ; 0 message de validation inattendu. Intégrée sur `main`, rien n'est poussé.

### Arrêt d'un renderer LOST sans `vkDestroy*`
Quand le renderer passe à l'état `LOST` (timeout d'attente GPU, `VK_ERROR_DEVICE_LOST`, 3 échecs de frame consécutifs ou 15 acquisitions sans image), le premier arrêt (`vkr_settleLostDevice` appelé par `renderer_wait_idle` / `renderer_destroy_resources` / `renderer_shutdown`) fait une attente device bornée (2 s) et décide une fois :
- attente réussie : arrêt normal, tous les objets Vulkan détruits ;
- timeout ou `VK_ERROR_DEVICE_LOST` : le device est **abandonné** — aucun appel `vkDestroy*` / `vkFreeMemory` / `vkWaitFor*` n'est fait sur lui (swapchain, images, pipelines, pipeline cache, tampons, sémaphores, clôtures, device, surface, instance laissés au driver). Toute la mémoire hôte est néanmoins libérée (comptabilité moteur à zéro). L'état LOST est collant jusqu'à `abyssal_engine_destroy`. La fuite des objets Vulkan est intentionnelle : sur un GPU vraiment bloqué, détruire ces objets peut bloquer dans le driver ; ils sont récupérés à la sortie du processus (ou par le driver après un reset de device).

### API v16 (additive pour la partie Mission 0007 : `abyssal_engine_get_device_lost` + quatre compteurs ; **non additive depuis Mission 0008** : les neuf getters prennent un argument `uint32_t` taille, symboles liés `_v16`) :
- `abyssal_engine_get_device_lost(engine, &lost)` : `*lost` = 1 une fois le renderer LOST, 0 sinon. Thread engine, n'alloue jamais (autorisé sur le chemin de frame). Erreurs : `NULL_POINTER_EXCEPTION`, `ENGINE_STATE_EXCEPTION`, `ENGINE_THREAD_EXCEPTION`.
- `abyssal_engine_memory_stats` gagne, à sa fin, quatre compteurs d'anomalie de comptabilité : `over_release_count` / `over_release_bytes` et `retire_underflow_count` / `retire_underflow_bytes`. Toujours 0 dans un moteur correct ; toute autre valeur est un bug de comptabilité à signaler. Jamais remis à zéro par `abyssal_engine_reset_memory_peaks`.

### Faiblesse ABI connue — corrigée à la Mission 0008
`abyssal_engine_memory_stats` n'a **pas** de champ `struct_size` : un binaire compilé contre l'API v15 qui appelle `abyssal_engine_get_memory_stats` écrirait 32 octets au-delà de son objet. C'est **pourquoi** la Mission 0008 a ajouté la négociation de taille : chaque getter prend maintenant un `uint32_t` taille (`sizeof` du struct de l'appelant) et est exporté sous `_v16` ; un objet compilé contre l'ancien en-tête ne lie plus (`undefined reference`), au lieu d'écraser la mémoire du client. Les instantanés publiés (table par type passée à `ENGINE_ABI_OUT_SIZE`) restent à ajouter à la prochaine extension d'un de ces structs ; le suffixe `_v16` est conservé : c'est lui le mécanisme de compatibilité, pas un renommage en v17.

### `VkPipelineCache` (Mission 0007)
Un `VkPipelineCache` par device, transmis à chaque `vkCreateGraphicsPipelines`, détruit à l'arrêt (sauf quand le device est abandonné, cf. ci-dessus). Une échec de création dégrade vers "pas de cache" (`VK_NULL_HANDLE`, une ligne sur `stderr`, compteur `pipelineCacheFailures` incrémenté), jamais vers un échec de création de pipeline. La persistance sur disque (get/set du blob) reste un suivi additif (le moteur ne fait pas d'IO fichier).

### Porte du gate (`engine/tst/run_gate.sh`)
- Lanes : `cmake-debug`, `cmake-release`, `make-debug`, `make-release`, `checks`, `ubsan`, `cmake-hardening`, `make-hardening` et, avec `GATE_LAUNCHER=1` (activé ici), `launcher`.
- `gate_validation_scan.awk` : le filtre de validation consomme maintenant le **message complet** (ligne + lignes de continuation jusqu'au message suivant) et le compare à la liste d'attente autorisée (et/ou épingle le VUID) : un message dont la première ligne correspond à une entrée autorisée mais dont le VUID diffère est désormais détecté (lane en échec). Démontré sur la capture 030.
- `check_helper_copy.sh` : comparaison octet par octet (`od`, pas de `diff`/`cmp`, pas de substitution de commande) pour détecter une différence de fin de ligne ou de fin de fichier manquante (CRLF / LF). Couvre les trois copies de `msys2_env.sh` (lanceur, apps/00, apps/01).

### `msys2_env.sh` et `build_win.sh`
- `apps/00` et `apps/01` n'ont plus de chemin en dur `C:/msys64` dans leurs fichiers de build suivis : leur `build_win.sh` passe par une copie de `engine/bld/msys2_env.sh` (comme le lanceur), exactement comme `launcher`.
- Le gate couvre ces trois copies (`check_helper_copy` : lanceur OK, apps/00 OK, apps/01 OK).
- Allocations du chemin de frame : le chemin nominal n'alloue rien (tests 016 et 033). Les allocations qui restent sont la première utilisation d'une combinaison de cibles dans `pass_begin` (render pass et framebuffer cache, S7), la croissance de l'anneau uniforme transitoire après une demande refusée à `frame_begin` (S6), et les chemins de recréation de swapchain (§5). La création de render pass et framebuffer au premier usage n'est donc pas la seule allocation du chemin de frame.
- Assets (S8) : chargements synchrones seulement (pas de streaming, pas de chargeur asynchrone, pas de hot reload) ; aucun format de mesh au-delà du brut AMSH (pas de glTF / OBJ) ; PNG et Ogg seulement sur le build PC ; les assets audio sont décodés mais pas joués (pas de backend audio dans l'API de frame) ; les textures PNG sont toujours RGBA8_SRGB avec une chaîne de mips complète ; la limite du cache compte les octets CPU et GPU ensemble.
- Passes et cibles (S7) : pas de graphe de rendu (l'application ordonne les passes) ; un seul échantillon (pas de MSAA) ; les cibles de profondeur ne peuvent pas être échantillonnées ; pas d'état de stencil ; pas de `abyssal_engine_resize_texture` (les cibles de taille fixe sont recréées par l'application).
- Engine et platform (§10) : pas de pré-rotation de swapchain ; `audio_engine` et `threads_manager` ne sont pas branchés sur le chemin de frame ; des attentes device restent sur les chemins rares listés dans §10 ; seuls les événements d'entrée atteignent les pas fixes ; l'engine n'installe aucune donnée ; le launcher et Android sont des dépôts séparés.
