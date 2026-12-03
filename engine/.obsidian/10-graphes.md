# Graphe de dépendances — engine

Le graphe de dépendances internes de `engine/` est produit par `graphify` (code du projet uniquement, bibliothèques externes exclues) et se trouve sous `engine/graphify-out/`.

| Fichier | Contenu |
|---|---|
| `engine/graphify-out/graph.json` | graphe brut (nodes + edges) |
| `engine/graphify-out/graph.html` | visualisation interactive |
| `engine/graphify-out/GRAPH_REPORT.md` | rapport d'audit du graphe |

## Résumé du dernier graphe connu

- 2574 nodes · 7174 edges · 102 communautés (régénéré le 2026-12-03, commit `4e798fe` = HEAD de la branche `agent/documentalist/audio-doc-0009`)
- 74% EXTRACTED · 26% INFERRED · 0% AMBIGUOUS · INFERRED: 3193 edges (avg confidence 0.85)
- Coût : 0 input · 0 output (extraction structurelle uniquement, code C)
- Quelques fichiers non représentés : `Makefile`, `config.ini`, `gedited.conf`, `launch.bat` (pas d'extracteur) et 2 fichiers audio/vidéo non transcrits en mode headless. Répertoires de build exclus (`bin/`, `bld/`, `obj/`, `lib/`).

## Communautés majeures (navigation)

- Engine core & memory tests
- API & determinism tests
- Graphics pipeline & command tests
- Resource & file system tests
- Renderer & swapchain
- GPU memory allocation
- Buffer & memory accounting
- Shader descriptions
- Vulkan device & sync objects

## Comment utiliser le graphe pour l'impact analysis

1. Ouvrir `engine/graphify-out/graph.html` pour une vue visuelle.
2. Utiliser `graphify explain "<nœud>"` pour connaître les voisins d'un symbole.
3. Utiliser `graphify path "<A>" "<B>"` pour le plus court chemin entre deux symboles.
4. Utiliser `graphify query "<question>"` pour une exploration en BFS/DFS.

> **Attention** : le graphe peut être incomplet (certains fichiers n'ont pas d'extracteur supporté). Toujours confirmer contre le code source quand les enjeux le justifient.

## Liens

- [[01-architecture]] — couches et frontières
- `engine/graphify-out/GRAPH_REPORT.md` (rapport complet)
- `graphify --help` (CLI)

- `engine/graphify-out/GRAPH_REPORT.md` (régénéré le 2026-12-03 avec `graphify update`, commit `4e798fe` = HEAD courant sur `agent/documentalist/audio-doc-0009` ; le graphe est à jour. Voir aussi `engine/graph.md` pour les règles de dépendance.)
