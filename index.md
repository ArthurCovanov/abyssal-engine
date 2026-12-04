# Index du coffre Obsidian — `abyssal-engine`

Ce coffre rassemble la documentation du dépôt `abyssal-engine/` (moteur `engine/`, runtime PC `platform/glfw/`, lanceur `launcher/`). `platform/android/` est un dépôt git séparé avec son propre coffre.

Les documents techniques vivent sous `docs/` (ils sont déjà à la racine du dépôt, donc exposés par ce coffre) ; les notes issues des anciens dossiers `.obsidian/` ont été déplacées sous `notes/`.

## Notes (anciennement dans `.obsidian/`)

- [notes/engine.md](notes/engine.md) — moteur `libabyssal_engine` (README, Architecture, Fonctionnement, Points d'entrée host, Contrat de thread, Règle de langage, IDEA)
- [notes/launcher.md](notes/launcher.md) — lanceur GTK4 `libabyssal_launcher`
- [notes/platform-glfw.md](notes/platform-glfw.md) — runtime PC `platform/glfw`
- [notes/platform.md](notes/platform.md) — runtimes `platform/` (PC / Android)

## Documentation technique

- [docs/architecture.md](docs/architecture.md) — architecture du moteur tel qu'implémenté (couches, frontière hôte/moteur, frame walkthrough, modèle mémoire) ; le numéro d'API est dans [engine.h](engine/src/api/engine.h) : **v16** (`ABYSSAL_ENGINE_API_VERSION == 16`, voir [engine-contract.md §8.19](docs/engine-contract.md) pour l'API v16 de Mission 0007)
- [docs/engine-contract.md](docs/engine-contract.md) — contrat externe (INI / CLI / bibliothèque) et API frame (§8.12), avec les contrats S1–S4 (§8.10 Vulkan 1.1, §8.11 allocateur hôte, §8.12 frame API, §8.13 cycle de vie et retrait différé, §8.14 buffers et allocateur GPU)
- [docs/CONVENTIONS.md](docs/CONVENTIONS.md) — règles de codage et conventions
- [docs/design/resource-manager.md](docs/design/resource-manager.md) — notes de conception (phase B, resource manager)

## Références de conception (Mission-0003)

Documents à la racine du workspace `AbyssalEngine/` (liens relatifs depuis ce coffre) :

- [../missions/0003-evolution-progressive-architecture-graphique.md](../missions/0003-evolution-progressive-architecture-graphique.md) — mission texte (étapes S1–S8, décisions A.1–A.6)
- [../docs/design/DESIGN-0003-phases6-8.md](../docs/design/DESIGN-0003-phases6-8.md) — phases 6 à 8 de la conception (S5–S7 à venir, S8 fait)
- [../docs/reviews/REVIEW-0003-phases3-5-doc.md](../docs/reviews/REVIEW-0003-phases3-5-doc.md) — revue documentaire des phases 3 à 5
- [../docs/reviews/REVIEW-0003-phases3-5-devl.md](../docs/reviews/REVIEW-0003-phases3-5-devl.md) — revue de développement des phases 3 à 5
- [../docs/audits/AUDIT-0003-phase0.md](../docs/audits/AUDIT-0003-phase0.md) — audit phase 0

## S-steps (résumé)

| Étape | Contenu | Statut |
|---|---|---|
| S1 | Allocateur hôte (`config.allocator`) + comptage par catégorie (HOST / GPU / STAGING / AUDIO), politique FREE | fait |
| S2 | Pool de handles 64 bits + magasin de pipelines ; Vulkan 1.1 plancher ; primitives de frame + encodeur de commandes ; deux modes (application conduite / engine conduite) | fait |
| S3 | Numéros de série GPU + slots de frame (2 en vol) + file de retrait intrusive (`retire_per_frame`) + attentes device résiduelles uniquement | fait |
| S4 | Allocateur GPU propre (pools de blocs, meilleur choix, dédiées) + buffers STATIC/DYNAMIC + staging + liaisons vertex/index et dessins indexés | fait |
| S5 | Budgets et refus sur la comptabilité | fait |
| S6 | Textures, sampleurs, tampons uniformes / de stockage, jeux de descripteurs | fait |
| S7 | Cibles de rendu | fait |
| S8 | Assets | fait |

## État d'avancement Mission-0003

| Étape | Intitulé court | État |
|---|---|---|
| S1 | Allocateur hôte + comptabilité | terminé |
| S2 | Handles, magasin de pipelines, Vulkan 1.1, primitives de frame, encodeur, deux modes | terminé |
| S3 | Serials GPU, file de retrait, slots de frame, attentes device | terminé |
| S4 | Allocateur GPU, buffers, staging, vertex/index | terminé |
| S5 | Budgets et refus | terminé |
| S6 | Textures, sampleurs, UBO/SSBO, descripteurs | terminé |
| S7 | Cibles de rendu | terminé |
| S8 | Assets | terminé |

> **API v16** : étapes S1 à S8 de Mission-0003 (API v15) terminées, plus Mission 0007 (`abyssal_engine_get_device_lost` + quatre compteurs d'anomalie, additifs) et Mission 0008 (négociation de taille des neuf getters : argument `uint32_t` taille, symboles liés `_v16`, **non additive**) ; `ABYSSAL_ENGINE_API_VERSION == 16` (`engine/src/api/engine/core.h`).

## Graphe de dépendances internes

Le graphe est produit par `graphify` (code du projet uniquement, bibliothèques externes exclues) et se trouve sous `graphify-out/` :

- [graphify-out/GRAPH_REPORT.md](../graphify-out/GRAPH_REPORT.md) — rapport du graphe
- [graphify-out/graph.html](../graphify-out/graph.html) — visualisation du graphe

`graphify-out/`, `.obsidian/` et le cache sont des artefacts locaux générés par l'interface / l'outil : ils ne sont pas committés (voir `.git/info/exclude`).
