# Fonctionnement — machine à états de la frame

## Principe

L'engine est une **bibliothèque passive** : pas de fenêtre, pas de boucle principale, pas de thread, pas d'horloge, pas de file IO. Un hôte l'appelle une fois par frame avec un temps monotone `now_ns` et un lot d'événements normalisés (`abyssal_engine_event`, 32 octets, horodatés).

L'application possède le code de ses shaders (SPIR-V compilé à l'avance) et décrit le pipeline graphique ; l'engine construit et possède les objets Vulkan à partir de ces descriptions.

Deux modes, une seule implémentation :
1. **Application-conduite (la base)** : l'hôte appelle les primitives `frame_begin` → pas fixes → `frame_acquire` → passes → `frame_end`.
2. **Engine-conduite** : `abyssal_engine_frame(now_ns, events[], n)` écrit avec les primitives publiques seules et invoque les callbacks de `config.app` (`init`, `update` par pas, `render`, `shutdown`).

## Machine à états

```
IDLE → frame_begin → UPDATING → frame_acquire → ACQUIRED → (pass_begin → RECORDING → pass_end)* → frame_end → IDLE
```

Un appel hors séquence est refusé avec `ENGINE_STATE_EXCEPTION` et sans effet. `frame_end` doit être appelé après tout `frame_begin` réussi, rendu ou non.

## Déroulement d'une frame

| Étape | Transition | Détail |
|---|---|---|
| `frame_begin(now_ns, events, n, info)` | IDLE → UPDATING | Traite les événements (surface créée/redimensionnée/détruite, QUIT, entrées), calcule le timing (steps, alpha) |
| `frame_acquire(&frame, &skip)` | UPDATING → ACQUIRED | Acquiert l'image du swapchain ; headless/minimisé/pas de surface → skip |
| `pass_begin(frame, desc, &cmd)` | ACQUIRED → RECORDING | Ouvre une passe (cible = swapchain ou render target) |
| `cmd_*` (bind, push, viewport, scissor, draw, …) | RECORDING | Encodateur : validation O(1) puis traduction immédiate via `renderer_cmd_*` |
| `pass_end(cmd)` | RECORDING → ACQUIRED | Ferme la passe, retourne la première erreur de la passe |
| `frame_end(stats)` | tout état ouvert → IDLE | Ferme l'état ouvert, submit, présent, remplit les stats |

**Zéro allocation sur le chemin nominal de la frame.** Les allocations n'ont lieu que sur les chemins création / destruction / événement de surface / recréation de swapchain.

## Vulkan 1.1 plancher

- L'instance demande `apiVersion = min(version du loader, 1.1)`.
- Un loader sous 1.1 échoue avec `GRAPHICS_VULKAN_VERSION_EXCEPTION` avant toute instance.
- Un device dont la version effective `min(instance, device)` est sous 1.1 n'est jamais sélectionné.

## Headless

Un hôte sans `vk_create_surface` est headless : `SURFACE_CREATED` est rejeté avec `INVALID_PARAMETER_EXCEPTION`, `present` est NULL, aucune fonction Vulkan n'est appelée (même pas à la destruction), les frames ne font que faire avancer le pas fixe (`rendered = 0`).

## Liens

- [[01-architecture]] — couches et frontières
- [[03-contrat-thread]] — contrat de thread
- `docs/architecture.md` §3 — frame walkthrough détaillé (exemple numérique 60 Hz / 144 Hz)
- `docs/engine-contract.md` §8.12 — contrat de l'API frame

> **Source** : `docs/architecture.md` (§3), `docs/engine-contract.md` (§8.12). Vérifié contre les sources.
