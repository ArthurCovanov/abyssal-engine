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

## Sources d'autorité

Toute affirmation dans ce vault repose sur l'inspection du code source de `platform/glfw/`. Quand le code et une note existante divergent, la note est considérée comme à vérifier et non comme une vérité établie.

- Référence : `src/api/platform_glfw.h` (API publique)
- Build : `Makefile`, `CMakeLists.txt`, `build_win.sh`
- Contrat externe : `docs/engine-contract.md` (à la racine du projet)
- Dépendances internes : `graph.md` (à la racine de `platform/glfw/`)
- Graphe structurel : `graphify-out/graph.html` (regénéré avec `graphify update .`)

> **Vérifié** : le graphe `graphify-out/` (537 nœuds · 1 316 arêtes · 17 communautés) a été généré le 2026-12-04 depuis le commit `27991610` (branche `agent/documentalist/audio-0010`). Il est à jour (HEAD `fb7428b` ; seul `platform/glfw/graph.md` a bougé depuis).

## Pour les agents

Avant de toucher au code de cette plateforme, consultez `010 Architecture.md` et `020 Modules.md` pour situer le module concerné, puis `030 Public-API.md` pour les signatures exactes. Ne supposez jamais qu'une fonctionnalité non visible dans le code est déjà implémentée.
