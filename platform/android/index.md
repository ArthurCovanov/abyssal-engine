# Index du coffre Obsidian — `platform/android`

Runtime Android du moteur Abyssal (NDK + GameActivity, dépôt Gradle séparé).

## Notes

| Note | Contenu |
|------|---------|
| [00-projet.md](notes/00-projet.md) | Présentation du runtime Android, ce qu'il est et ce qu'il n'est pas |
| [01-architecture.md](notes/01-architecture.md) | Architecture : couches, qui possède quoi, Vulkan vs EGL, boucle de frames |
| [02-build.md](notes/02-build.md) | Build : Gradle, CMake/NDK, shaders, contournement MSYS2, propriétés |
| [03-modules.md](notes/03-modules.md) | Modules et fichiers : `src/`, `java/`, `demo/`, `tst/`, `app/` |
| [04-cycle-de-vie.md](notes/04-cycle-de-vie.md) | Mappage cycle de vie Android → événements moteur |
| [05-boucle-de-frames.md](notes/05-boucle-de-frames.md) | Boucle de frames détenue par la plateforme (`android_main`) |
| [06-entrees.md](notes/06-entrees.md) | Mappage des entrées Android → `abyssal_engine_event` (v0) |
| [07-shaders.md](notes/07-shaders.md) | Pipeline shaders : GLSL → SPIR-V → assets APK → pipeline moteur |
| [08-interface-moteur.md](notes/08-interface-moteur.md) | Frontière hôte → moteur (`abyssal_engine_host`, `abyssal_android_app`) |
| [09-kotlin-mainactivity.md](notes/09-kotlin-mainactivity.md) | Kotlin / `MainActivity` : colle mince, charge `libabyssal_android.so` |
| [10-limites.md](notes/10-limites.md) | Limites connues (v0) |
| [11-verification.md](notes/11-verification.md) | Statut de vérification (émulateur API 36, 2026-11-25) |
| [12-graph.md](notes/12-graph.md) | Graphe de dépendances internes (runtime uniquement) |
| [13-liens.md](notes/13-liens.md) | Liens vers le workspace et la documentation externe |

Note de synthèse : [notes/platform-android.md](notes/platform-android.md) — runtime `platform/android` (README, Architecture, Fonctionnement, IDEA), consolidée depuis les anciennes notes.

## Documentation technique

- [README.md](README.md) — présentation et build Android

## Graphe de dépendances internes

- [graph.md](graph.md) — modules de ce runtime uniquement (NDK, Vulkan, GameActivity exclus : limites d'interface)
- [graphify-out/GRAPH_REPORT.md](graphify-out/GRAPH_REPORT.md) — rapport du graphe `graphify`

`.obsidian/`, `.gradle/`, `build/`, `buildSrc/`, `.worktrees/`, `.idea/`, `graphify-out/` et le cache sont des artefacts locaux, non committés (`.git/info/exclude`).
