# 13 — Liens vers le workspace et docs externes

Ce vault est scoped sur `platform/android/`. Pour le reste du projet, voir :

## Workspace (vault racine)

- [Workspace principal (vault racine)](../../../../index.md)
- [Moteur](../engine/README.md] — à confirmer
- [Contrat externe (INI / CLI)](../docs/engine-contract.md] — à confirmer

> Ces liens sont des placeholders à adapter une fois l'emplacement des vaults des autres plateformes connu. Ils ne doivent pas pointer vers des cibles inexistantes.

## Références dans ce dépôt

- [README.md](../README.md) — présentation et build Android (source de la plupart des notes ci-dessus)
- [index.md](../index.md) — index du coffre (consolidé depuis les anciennes notes)
- [graph.md](../graph.md) — graphe de dépendances internes (runtime uniquement)
- [graphify-out/GRAPH_REPORT.md](../graphify-out/GRAPH_REPORT.md) — rapport du graphe `graphify`
- [CMakeLists.txt](../CMakeLists.txt) — build NDK du runtime Android
- [app/build.gradle.kts](../app/build.gradle.kts) — module application Gradle
- [src/android_bridge.c](../src/android_bridge.c) — `android_main`, cycle de vie, boucle de frames
- [src/android_app.h](../src/android_app.h) — contrat `abyssal_android_app` (app ↔ bridge)
- [demo/android_demo_app.c](../demo/android_demo_app.c) — application de démo (triangle rotatif)

## Artefacts locaux (non committés)

`.obsidian/`, `.gradle/`, `build/`, `buildSrc/`, `.worktrees/`, `.idea/`, `graphify-out/` et le cache sont des artefacts locaux, non committés (`.git/info/exclude`).
