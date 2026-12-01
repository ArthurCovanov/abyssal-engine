# Vault Obsidian — libabyssal_engine

Ce vault est dédié **uniquement** au cœur du moteur : `engine/` (`libabyssal_engine`). Il ne couvre ni `platform/glfw`, ni `launcher`, ni `platform/android`.

## Objet

- Centraliser les notes de conception et d'architecture de `libabyssal_engine`.
- Faire le pont entre le code source (`engine/src/`) et la documentation technique (`abyssal-engine/docs/architecture.md`, `abyssal-engine/docs/CONVENTIONS.md`, `abyssal-engine/docs/engine-contract.md` à la racine du dépôt `abyssal-engine/`).
- Aider les agents à comprendre qui appelle quoi, sans redécouvrir le projet à zéro.

## Ce que ce vault contient et ne contient pas

| Contenu | Où |
|---|---|
| Notes de synthèse et d'architecture engine | ce vault (`engine/.obsidian/`) |
| Documentation technique détaillée | `abyssal-engine/docs/` (à la racine du dépôt `abyssal-engine/`) |
| Notes héritées de l'ancien `.obsidian/` engine | `notes/engine.md` (à la racine du dépôt `abyssal-engine/`) |
| Graphe de dépendances engine | `engine/graphify-out/` |
| Code source engine | `engine/src/` |

> **Règle de fiabilité** : le code source est la référence. Ce vault synthétise et pointe vers les sources ; il ne les duplique pas. En cas de doute, consulter le fichier source cité.

## Arborescence du vault

```
engine/.obsidian/
├── 00-README.md              <- cette page d'accueil
├── 01-architecture.md        <- couches, qui possède quoi, dépendances interdites
├── 02-fonctionnement-frame.md <- machine à états, frame walkthrough, primitives
├── 03-contrat-thread.md      <- thread engine, vérification debug
├── 04-regles-langage.md      <- règle C, conventions de codage, politique SPIR-V
├── 05-s1-allocateur-host.md  <- S1 : allocateur hôte + comptabilité par catégorie
├── 06-s2-handles-pipelines.md <- S2 : handles 64 bits, magasin de pipelines, Vulkan 1.1
├── 07-s3-serials-retire-queue.md <- S3 : serials GPU, file de retrait, slots de frame
├── 08-s4-allocateur-gpu-buffers.md <- S4 : allocateur GPU, buffers STATIC/DYNAMIC, staging
├── 09-points-entree-host.md  <- points d'entrée host PC et Android
├── 10-graphes.md             <- références vers le graphe graphify engine
```

## Pour les agents — par où commencer

1. Lire [[01-architecture]] pour comprendre la séparation hôte / moteur / Vulkan.
2. Lire [[02-fonctionnement-frame]] pour la machine à états de la frame.
3. Lire [[04-regles-langage]] avant toute modification de code dans `engine/src/`.
4. Consulter les notes S1–S4 (05–08) pour les étapes déjà intégrées ; S5–S8 sont résumées ci-dessus (API v15).
5. Utiliser [[10-graphes]] pour l'impact analysis (qui appelle quoi).

## Liens rapides

- [[01-architecture]]
- [[02-fonctionnement-frame]]
- [[04-regles-langage]]
- `abyssal-engine/docs/architecture.md` (architecture complète, vérifiée contre les sources)
- `abyssal-engine/docs/CONVENTIONS.md` (règles de codage)
- `abyssal-engine/docs/engine-contract.md` (contrat externe)
- `engine/src/api/engine.h` (en-tête public, API v15)
- `engine/graphify-out/GRAPH_REPORT.md` (graphe de dépendances)

---

*Vault documentaire. `engine/graphify-out/` est un artefact de build local généré par graphify : ne pas le committer.*
