# Index du coffre Obsidian — `abyssal-engine`

Ce coffre rassemble la documentation du dépôt `abyssal-engine/` (moteur `engine/`, runtime PC `platform/glfw/`, lanceur `launcher/`). `platform/android/` est un dépôt git séparé avec son propre coffre.

Les documents techniques vivent sous `docs/` (ils sont déjà à la racine du dépôt, donc exposés par ce coffre) ; les notes issues des anciens dossiers `.obsidian/` ont été déplacées sous `notes/`.

## Notes (anciennement dans `.obsidian/`)

- [notes/engine.md](notes/engine.md) — moteur `libabyssal_engine` (README, Architecture, Fonctionnement, IDEA)
- [notes/launcher.md](notes/launcher.md) — lanceur GTK4 `libabyssal_launcher`
- [notes/platform-glfw.md](notes/platform-glfw.md) — runtime PC `platform/glfw`
- [notes/platform.md](notes/platform.md) — runtimes `platform/` (PC / Android)

## Documentation technique

- [docs/architecture.md](docs/architecture.md) — architecture du moteur (API v10)
- [docs/engine-contract.md](../../../../../../../../../../msys64/home/112165/workspace/AbyssalEngine/abyssal-engine/docs/engine-contract.md) — contrat externe (INI / CLI / bibliothèque) et API frame (§8.12)
- [docs/CONVENTIONS.md](docs/CONVENTIONS.md) — règles de codage et conventions
- [docs/design/](docs/design/) — notes de conception (phase B, resource manager)

## Graphe de dépendances internes

Le graphe est produit par `graphify` (code du projet uniquement, bibliothèques externes exclues) et se trouve sous `graphify-out/` :

- [graphify-out/GRAPH_REPORT.md](graphify-out/GRAPH_REPORT.md) — rapport du graphe
- [graphify-out/graph.html](graphify-out/graph.html) — visualisation du graphe

`graphify-out/`, `.obsidian/` et le cache sont des artefacts locaux générés par l'interface / l'outil : ils ne sont pas committés (voir `.git/info/exclude`).
