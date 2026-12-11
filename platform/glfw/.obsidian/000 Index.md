# Index — vault `platform/glfw/.obsidian`

Ce vault est le mémoire documentaire de la plateforme PC **`platform/glfw`** uniquement.

## Portée (à lire en premier)

Ce vault ne couvre que le dossier `platform/glfw/` (runtime PC : fenêtre GLFW, surface Vulkan WSI, boucle, INI/CLI, lecture de fichiers/SPIR-V, démo et tests).

Il ne couvre **pas** :
- le moteur `engine/` (`libabyssal_engine`) — documenté ailleurs (root `docs/`, `engine/`) ;
- la plateforme Android `platform/android/` (son propre `.obsidian`) ;
- le `launcher/` séparé.

Règle de dépendance : **`platform/glfw` dépend de `engine/`, jamais l'inverse.** Le moteur n'a ni GLFW ni Vulkan.

## Carte du vault

| Note | Contenu |
|------|---------|
| `010 Architecture.md` | Vue d'architecture, contrat thread, règle de dépendance |
| `020 Modules.md` | Organisation par répertoire (api, runtime, window, input, config, resources, demo, tst) |
| `030 Public-API.md` | API publique de `src/api/platform_glfw.h` par catégorie |
| `040 Build.md` | Procédures de build (Makefile, CMake, `build_win.sh`), shaders SPIR-V |
| `050 Tests.md` | Inventaire des tests `tst/`, règle de skip (code 77), smoke |
| `060 Conventions.md` | Règles de codage, layout de fichiers, nomenclature |
| `070 Runtime-layout.md` | Disposition runtime (`<game>/`, `etc/config.ini`, `res/shaders/`), priorité défauts < INI < CLI |
| `080 Inter-project.md` | Liens vers `engine/`, `android/`, `launcher/`, docs racine |
| `090-F4-plein-ecran.md` | Basculement plein écran / fenêtré à l'exécution sur F4 (mission-0016, item B-engine) |

## Sources d'autorité

Toute affirmation dans ce vault repose sur l'inspection du code source de `platform/glfw/`. Quand le code et une note existante divergent, la note est considérée comme à vérifier et non comme une vérité établie.

- Référence : `src/api/platform_glfw.h` (API publique)
- Build : `Makefile`, `CMakeLists.txt`, `build_win.sh`
- Contrat externe : `docs/engine-contract.md` (à la racine du projet)
- Dépendances internes : `graph.md` (à la racine de `platform/glfw/`)
- Graphe structurel : `graphify-out/graph.html` (regénéré avec `graphify update .`)

> **Vérifié** : le graphe `graphify-out/` (681 nœuds · 1 551 arêtes · 59 communautés) a été régénéré le 2026-12-11 depuis le commit `77c4c6d` (HEAD courant, mission-0016 F4) via `graphify update .` (incrémental : 57 fichiers ré-extraits sur 86 scannés ; `GRAPH_REPORT.md` porte `Built from commit: 77c4c6df`). Le graphe moteur (`engine/graphify-out/`, commit `b27e4916`) est inchangé : aucun source `.c`/`.h` de `engine/` n'a changé depuis sa génération (`bece4d8` ne retouche que des commentaires doxygen et l'exclusion SDK Steam Audio ; `77c4c6d` ne touche que `platform/glfw`), il reste exact pour le code moteur courant.

## Pour les agents

Avant de toucher au code de cette plateforme, consultez `010 Architecture.md` et `020 Modules.md` pour situer le module concerné, puis `030 Public-API.md` pour les signatures exactes. Ne supposez jamais qu'une fonctionnalité non visible dans le code est déjà implémentée.
