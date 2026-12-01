# S4 — Allocateur GPU, buffers STATIC/DYNAMIC, staging, liaisons vertex/index

## Allocateur GPU

Chaque `VkDeviceMemory` vient de cet allocateur (`rendering/gpu_memory/gpu_alloc.c`, pur C, inspiré des principes de VMA sans son code). Choix du type mémoire par intention (GPU_ONLY, UPLOAD, DYNAMIC) à partir des propriétés de heap/type. Les types dont les drapeaux sortent de `DEVICE_LOCAL | HOST_VISIBLE | HOST_COHERENT | HOST_CACHED` ne sont jamais utilisés.

Un pool par (mémoire, catégorie GPU|STAGING, LINÉAIRE|OPTIMAL). Pas de taille de bloc fixe : chaque nouveau bloc est dimensionné depuis le heap et la requête (cible 256 MiB sur les heaps ≥ 1 GiB, heap/8 en dessous ; premier bloc cible/8, puis doublement jusqu'à la cible ; borné par `maxMemoryAllocationSize` et le heap). Un refus du driver retentera à la moitié de la taille jusqu'à la requête, puis une allocation dédiée.

Meilleur choix parmi les plages libres, aligné, scindé en au plus deux noeuds ; la libération fusionne avec les voisines libres en O(1) et **n'alloue jamais**. Allocations dédiées quand le driver l'exige/préfère ou si la requête ≥ cible / `gpu_dedicated_threshold_div`, sauf si le compte d'allocations vivantes dépasse `gpu_alloc_count_soft_percent` de `maxMemoryAllocationCount`. Atteindre la limite échoue proprement (`GPU_OUT_OF_MEMORY_EXCEPTION`).

L'allocateur garde le côté **physique** (engagé, utilisé, pics, blocs, dédiés, par heap, nombre de `VkDeviceMemory` vivants) ; le côté **logique** (ce que S5 comptera) est `memory_accounting` (GPU = somme des tailles driver des buffers vivants, STAGING = buffers de staging vivants). Les deux ne sont jamais mélangés.

## Buffers

L'application crée des buffers (sommets, indices) décrits sans type Vulkan via `abyssal_engine_create_buffer` en IDLE ou dans la phase de mise à jour d'une frame (pas après l'acquisition : `ENGINE_STATE_EXCEPTION`).

- **STATIC** : mémoire device-local, remplie par des copies de staging. Sur un GPU intégré (mémoire device-local visible de l'hôte) les données initiales sont écrites directement, les mises à jour ultérieures passent par le staging.
- **DYNAMIC** : mémoire visible de l'hôte cohérente, `RENDERER_FRAMES_IN_FLIGHT` (2) copies dans un seul `VkBuffer`, la liaison sélectionne la copie du slot de frame courant. Une écriture va uniquement dans la copie courante ; au `frame_begin` suivant, après l'attente de la clôture, les plages écrites sont recopiées dans la copie du nouveau slot.
- **Staging** : mémoire visible de l'hôte cohérente, catégorie STAGING, retirée par serial après sa copie.

Les buffers créés avant l'existence du device sont conservés comme copie CPU (`PENDING_DEVICE`, catégorie HOST) ; si la création GPU échoue, le buffer est **FAILED**.

## Liaisons et dessins indexés

`cmd_bind_vertex_buffers` / `cmd_bind_index_buffer` / `cmd_draw_indexed` avec validation des plages et des usages. Chaque liaison du pipeline lié lue par un attribut doit être liée (`GRAPHICS_VERTEX_BINDING_EXCEPTION`).

## Nouveaux statuts

`GPU_OUT_OF_MEMORY_EXCEPTION`, `GRAPHICS_BUFFER_EXCEPTION`, `GRAPHICS_BUFFER_UNREADY_EXCEPTION`, `GRAPHICS_VERTEX_BINDING_EXCEPTION`.

## État stable

Après la montée en chauffe, les frames avec mises à jour DYNAMIC, liaisons et dessins indexés ne font aucune allocation hôte ni aucun `vkAllocateMemory`.

## Liens

- [[01-architecture]] — couches et frontières
- `docs/architecture.md` §5 — mémoire (allocateur GPU, buffers)
- `docs/engine-contract.md` §8.14 — buffers et allocateur GPU
- `engine/src/rendering/gpu_memory/gpu_alloc.{h,c}`
- `engine/src/rendering/buffer/buffer_store.{h,c}`
- `engine/src/core/engine_buffers.{h,c}`

> **Source** : `docs/architecture.md` (§5), `docs/engine-contract.md` (§8.14). Vérifié contre les sources.
