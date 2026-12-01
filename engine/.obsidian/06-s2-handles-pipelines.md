# S2 — Handles 64 bits, magasin de pipelines, Vulkan 1.1, primitives de frame

## Handles 64 bits

Index de slot (32 bits bas) + génération (32 bits hauts, depuis 1). Les ids 0, détruits ou inconnus sont refusés (`RESOURCE_INVALID_HANDLE_EXCEPTION` / `GRAPHICS_PIPELINE_HANDLE_EXCEPTION`). La génération qui déborde retire le slot (jamais réutilisé). Pas de limite de count autre que la mémoire.

## Magasin de pipelines

Chaque pipeline créé par l'app occupe un slot du pool (croît par blocs via l'allocateur hôte, jamais déplacé) + sa copie exacte ; les handles restent valides quand le device ou le format du swapchain change (rebuild depuis la copie).

## Vulkan 1.1 plancher

L'instance demande `apiVersion = min(version du loader, 1.1)` ; un loader sous 1.1 échoue avec `GRAPHICS_VULKAN_VERSION_EXCEPTION` avant toute instance ; un device dont la version effective `min(instance, device)` est sous 1.1 n'est jamais sélectionné.

## Primitives de frame

- `frame_begin` → pas fixes → `frame_acquire` → passes (`pass_begin`, `cmd_*`, `pass_end`) → `frame_end`.
- L'encodeur de commandes (`rendering/cmd/command_encoder.c`) : pas de liste de commandes. Chaque commande `cmd_*` est vérifiée en O(1) contre le pipeline lié et traduite immédiatement via `renderer_cmd_*`. La première commande invalide d'une passe est conservée avec son index.

## Deux modes

1. **Application-conduite** : l'hôte appelle les primitives lui-même.
2. **Engine-conduite** : `abyssal_engine_frame` invoque les callbacks de `config.app`.

Les deux modes donnent les mêmes commandes backend et les mêmes statistiques.

## Liens

- [[01-architecture]] — couches et frontières
- [[02-fonctionnement-frame]] — machine à états de la frame
- `docs/architecture.md` §5 — mémoire (magasin de pipelines)
- `docs/engine-contract.md` §8.9 — pipeline description et create/destroy API
- `engine/src/rendering/pipeline/pipeline_store.{h,c}`

> **Source** : `docs/architecture.md` (§5), `docs/engine-contract.md` (§8.9). Vérifié contre les sources.
