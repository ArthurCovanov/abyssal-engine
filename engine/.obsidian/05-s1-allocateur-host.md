# S1 — Allocateur hôte + comptabilité par catégorie

## Principe

Chaque octet hôte que l'engine possède passe par `config.allocator` (copié à la création) :
- l'état central (**une seule allocation** par `abyssal_engine_create` : structure engine, état renderer, file d'entrées, chaînes de config, copies de descriptions, en-têtes de pools),
- les blocs de pools et chaque copie de description.

## Allocateur

- `allocate` et `release` tous deux NULL (défaut `abyssal_engine_config_init`) = allocateur par défaut de l'engine (bibliothèque C, aligné sur `_Alignof(max_align_t)`, 16 sur cette build). Un seul des deux défini → `INVALID_PARAMETER_EXCEPTION`.
- `allocate(user, size, alignment)` renvoie `size` octets alignés sur `alignment` (puissance de deux), ou NULL : l'appel de l'engine échoue alors avec `MEMORY_ALLOCATION_EXCEPTION` et ne garde rien.
- `release(user, pointer, size, alignment)` reçoit la taille et l'alignement donnés à `allocate` (pas d'en-tête par allocation nécessaire) ; jamais appelé avec NULL.
- Appelé uniquement depuis les fonctions de l'engine, sur le thread engine, sur les chemins création / destruction : **jamais** sur le chemin nominal de la frame. Toute allocation est libérée quand `abyssal_engine_destroy` retourne (l'état central en dernier).

## Comptabilité

Compte les octets par catégorie (**HOST, GPU, STAGING, AUDIO** : courant, pic, échecs) dans `memory/memory_accounting.{h,c}` ; la politique est **FREE** (toute requête acceptée, pas de budget encore : les budgets viennent en S5).

Une catégorie non retournée à 0 à la destruction est signalée par une ligne `ABYSSAL_LOG_WARNING`.

## Liens

- [[01-architecture]] — couches et frontières
- `docs/architecture.md` §5 — mémoire (modèle mémoire, central state layout)
- `docs/engine-contract.md` §8.11 — allocateur hôte
- `engine/src/memory/memory_accounting.{h,c}`

> **Source** : `docs/architecture.md` (§5), `docs/engine-contract.md` (§8.11). Vérifié contre les sources.
