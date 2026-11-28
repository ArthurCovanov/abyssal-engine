# Notes — `engine/`

*Consolidé depuis les notes qui se trouvaient dans l'ancien dossier `.obsidian/` de ce composant (déplacées à la racine du coffre Obsidian). Les liens internes entre les notes sœurs ont été convertis en références de section car elles partagent désormais un seul fichier.*

---

## README

# Vault Obsidian — `abyssal-engine/engine`

Bienvenue dans le vault Obsidian de **libabyssal_engine**, la bibliothèque moteur passive du projet Abyssal (**API v11**, `ABYSSAL_ENGINE_API_VERSION == 11`, définie dans `engine/src/api/engine.h`).

`abyssal-engine/engine` contient le **cœur du moteur de jeu** écrit en C (Vulkan). C'est une bibliothèque **passive** : elle ne possède aucune fenêtre, aucune boucle principale, aucun thread, aucune horloge et ne fait aucun accès fichier. Un hôte (plateforme PC `platform/glfw` ou Android) l'appelle une fois par frame avec un temps monotone et un lot d'événements normalisés.

Le moteur ne simule plus et ne dessine plus par lui-même (depuis l'API v10) : l'application possède sa simulation, ses shaders SPIR-V et décrit ses pipelines graphiques ; le moteur construit et possède les objets Vulkan (pipelines, buffers, mémoire GPU) à partir de ces descriptions. Deux modes d'exécution partagent une seule implémentation : l'**application conduite** (primitives de frame) et l'**engine conduite** (`abyssal_engine_frame` avec les callbacks `config.app`).

## Notes du vault

- « README du dossier » (voir la section de cette note consolidée) — index de ce vault et contenu du dossier `engine/`
- « Architecture » (voir la section de cette note consolidée) — couches, frontière hôte/moteur, responsabilités des modules
- « Fonctionnement » (voir la section de cette note consolidée) — comment le moteur tourne réellement (frame, primitives, encodeur de commandes, mémoire, allocateur GPU, buffers)
- « Points d'entrée host » — `abyssal_platform_glfw_run_app` (PC) et le symbole `abyssal_android_app` (Android)
- « Contrat de thread » — le thread engine, vérification en mode debug
- « Règle de langage » — engine en C, tests Catch2 et test 032, applications en C++ pour les nouveaux travaux
- « IDEA » (voir la section de cette note consolidée) — intention et principes de conception du moteur

## Liens vers le workspace

- [Workspace principal (vault racine)](../../notes/README.md)
- [Documentation technique du moteur](../docs/architecture.md)
- [Contrat externe (INI / CLI / bibliothèque)](../docs/engine-contract.md)
- [Contrat API publique (engine.h, API v11)](../engine/src/api/engine.h)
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
  buffers, encodeur de commandes, file de retrait
        | appels host (vk_create_surface, present, log, thread_id)
Vulkan (instance, device, surface, swapchain, pipeline, mémoire)
```

### Qui possède quoi

| Layer | Possède |
|---|---|
| **App** (jeu / démo) | Shader **code** (GLSL suivi, compilé en SPIR-V à la build), sa simulation, ses appels de dessin, ses push constants, le choix de ses pipelines. |
| **Platform** (`platform/glfw`, `platform/android`) | Fenêtre, surface Vulkan (`vk_create_surface`), boucle d'événements, horloge monotone, INI + CLI (`docs/engine-contract.md`), helpers de lecture de fichiers/shaders. Pas de gameplay, pas de construction de pipeline. |
| **Engine** (`engine/`) | L'ordonnanceur à pas fixe, le cycle de vie de la surface et la présentation (`vkQueuePresentKHR` dans la frame), les pipelines graphiques construits à partir des descriptions de l'app, le magasin de pipelines, l'allocateur GPU + les buffers + le staging, l'encodeur de commandes. **L'engine ne simule plus et ne dessine plus par lui-même.** Pas de file IO, pas de compilateur GLSL, pas d'accès direct à l'OS. |

La plateforme remplit `abyssal_engine_host` une fois (`abyssal_platform_glfw_fill_host` côté PC ; `android_main` côté Android) ; l'engine le copie à `abyssal_engine_create` et n'appelle que ces callbacks, toujours depuis le même thread (voir « Contrat de thread »).

Il n'y a pas de `host.read_file` : l'engine ne fait aucun file IO. L'hôte charge le SPIR-V (PC : `abyssal_platform_glfw_load_shaders` ; Android : `AAssetManager`) et passe une `abyssal_engine_shader_desc` par module dans la description donnée à `abyssal_engine_create_graphics_pipeline` ; l'engine **copie** toute la description (mots SPIR-V et points d'entrée inclus), donc l'hôte peut libérer ses buffers dès le retour de l'appel.

Règle de dépendance : `engine/` n'inclut ni ne lie GLFW ni l'NDK (garanti par le test `check_glfw_free`). `platform/*` dépend de `engine`, jamais l'inverse.

### Responsabilités par module (API v11)

| Répertoire | Fichiers principaux | Responsabilité |
|---|---|---|
| `src/api/` | `engine.{h,c}` | Contrat public installé (le seul en-tête engine). Vérifications d'arguments, de thread et d'état, puis délégation. |
| `src/core/` | `engine_core.{h,c}`, `timing.{h,c}`, `return_codes.{h,c}`, `*_exceptions.h`, `engine_buffers.{h,c}` (S4) | État central, carrage de l'allocation unique, frame, statut, exceptions, buffers via le cycle de vie central (S4). |
| `src/core/frame/` | `engine_frame.{h,c}`, `frame_serial.{h,c}` (S3) | Machine à états de la frame (v10 primitives), numéros de série GPU (S3). |
| `src/events/` | `event_queue.{h,c}` | File pending d'entrées (capacité fixe). |
| `src/memory/` | `allocator.{h,c}`, `memory_accounting.{h,c}`, `arena.{h,c}` | Point d'unique allocation de l'hôte, comptage par catégorie (HOST, GPU, STAGING, AUDIO), arène linéaire qui carve l'état central. |
| `src/resources/core/` | `resource_pool.{h,c}`, `retire_queue.{h,c}` (S3) | Pool de slots à ids 64 bits (pipelines et buffers) ; file de retrait différée (S3). |
| `src/rendering/` | `renderer.h`, `description/`, `pipeline/pipeline_store.{h,c}` (S2), `cmd/command_encoder.{h,c}` (S2), `buffer/buffer_store.{h,c}` (S4), `gpu_memory/gpu_alloc.{h,c}` (S4) | Frontière renderer interne, validations pures des descriptions, magasin de pipelines, encodeur de commandes, table de buffers, allocateur GPU propre. |
| `rendering/vulkan/` | `vulkan_renderer.c`, `vulkan_gpu_memory.{h,c}`, `vulkan_buffer.{h,c}`, `vulkan_*.c` | Seul backend Vulkan : instance, device, surface, swapchain, rendu, backend de l'allocateur GPU, `VkBuffer` par type de buffer. |
| hors frame path | `audio/`, `core/threads_manager.{h,c}`, `resources/` | Compilés dans la bibliothèque, non appelés par `abyssal_engine_frame` (v0). |

---

## Fonctionnement

# Fonctionnement — `abyssal-engine/engine`

Ce document décrit le **fonctionnement réel** de `libabyssal_engine` tel qu'implémenté dans ce dossier (API v11, S1–S4 de Mission-0003 intégrés).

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

La comptabilité compte les octets par catégorie (**HOST, GPU, STAGING, AUDIO** : courant, pic, échecs) dans `memory/memory_accounting.{h,c}` ; la politique est **FREE** (toute requête acceptée, pas de budget encore : les budgets viennent en S5). Une catégorie non retournée à 0 à la destruction est signalée par une ligne `ABYSSAL_LOG_WARNING`.

### S2 — Pool de handles + magasin de pipelines, Vulkan 1.1, primitives de frame, encodeur de commandes, deux modes

- **Handles 64 bits** : index de slot (32 bits bas) + génération (32 bits hauts, depuis 1) ; les ids 0, détruits ou inconnus sont refusés (`RESOURCE_INVALID_HANDLE_EXCEPTION` / `GRAPHICS_PIPELINE_HANDLE_EXCEPTION`). La génération qui déborde retire le slot (jamais réutilisé). Pas de limite de count autre que la mémoire.
- **Magasin de pipelines** (`pipeline_store`) : chaque pipeline créé par l'app occupe un slot du pool (croît par blocs via l'allocateur hôte, jamais déplacé) + sa copie exacte ; les handles restent valides quand le device ou le format du swapchain change (rebuild depuis la copie).
- **Encodeur de commandes** (`rendering/cmd/command_encoder.c`) : pas de liste de commandes. Chaque commande `cmd_*` est vérifiée en O(1) contre le pipeline lié (handle valide, construit, ranges de push constants, viewport, scissor, plages de dessin) et traduite immédiatement via `renderer_cmd_*` (pas d'allocation). La **première** commande invalide d'une passe est conservée avec son index (`stats.command_error`, `stats.command_error_index`) ; les commandes suivantes de cette passe n'ont aucun effet, `pass_end` et `frame_end` la retournent, la frame est néanmoins soumise et présentée. Règles : pipeline lié (sinon `GRAPHICS_PIPELINE_HANDLE_EXCEPTION`, ou `GRAPHICS_PIPELINE_UNBUILT_EXCEPTION` si le build a échoué) ; push constants : offset et taille multiples de 4, dans les 128 octets, le masque de stade nomme exactement les stades des ranges couvrant ces octets ; viewport fini, taille positive ; scissor offsets ≥ 0 sans débordement ; liaisons vertex/index et plages de dessin comme en S4 (`GRAPHICS_VERTEX_BINDING_EXCEPTION` depuis l'API v11) ; toute autre violation -> `GRAPHICS_COMMAND_EXCEPTION`. Les descriptions de passe (S2) n'acceptent que l'image du swapchain (`texture {0}`), une cible couleur, `ABYSSAL_LOAD_CLEAR` / `ABYSSAL_STORE_KEEP`, pas de profondeur (sinon `GRAPHICS_PASS_EXCEPTION`).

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

API v11 (S1–S4 de Mission-0003 intégrés, v10 compile inchangé) : allocateur hôte + comptabilité par catégorie ; pool de handles 64 bits + magasin de pipelines ; Vulkan 1.1 plancher ; primitives de frame + encodeur de commandes + deux modes (application conduite / engine conduite) ; numéros de série GPU + file de retrait + slots de frame + attentes device résiduelles ; allocateur GPU propre + buffers STATIC/DYNAMIC + staging + liaisons vertex / index et dessins indexés.

Les étapes S5 (budgets et refus), S6 (textures, sampleurs, tampons uniformes / de stockage, jeux de descripteurs), S7 (cibles de rendu) et S8 (assets) ne font pas partie de S4.
