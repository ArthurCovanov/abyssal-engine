# Graphe de dépendances — engine

Le graphe de dépendances internes de `engine/` est produit par `graphify` (code du projet uniquement, bibliothèques externes exclues) et se trouve sous `engine/graphify-out/`.

| Fichier | Contenu |
|---|---|
| `engine/graphify-out/graph.json` | graphe brut (nodes + edges) |
| `engine/graphify-out/graph.html` | visualisation interactive |
| `engine/graphify-out/GRAPH_REPORT.md` | rapport d'audit du graphe |

## Résumé du dernier graphe connu

- 4364 nodes · 15316 edges · 166 communautés (généré le 2026-12-04, commit `b27e4916`, branche `agent/documentalist/mission-0011-refresh` ; committé sur `main` à `fb7428b`)
- 75% EXTRACTED · 25% INFERRED · 0% AMBIGUOUS · INFERRED: 3857 edges (avg confidence 0.85)
- Coût : 0 input · 0 output (code C + docs Markdown)
- Quelques fichiers non représentés : `Makefile`, `config.ini`, `gedited.conf`, `launch.bat` (pas d'extracteur) et 2 fichiers audio/vidéo non transcrits en mode headless. Répertoires de build exclus (`bin/`, `bld/`, `obj/`, `lib/`).
- Précision fraîcheur : le graphe porte le commit `b27e4916` ; HEAD est `77c4c6d`. Aucun source `.c`/`.h` de `engine/` n'a changé entre les deux (`bece4d8` ne retouche que des commentaires doxygen et l'exclusion SDK Steam Audio ; `77c4c6d` ne touche que `platform/glfw`), donc le graphe moteur reste exact pour le code moteur courant. Le graphe de `platform/glfw` a été régénéré le 2026-12-11 depuis le commit `77c4c6d` (681 nœuds · 1 551 arêtes · 59 communautés) — voir le vault `platform/glfw/.obsidian/` (`000 Index.md`, `090-F4-plein-ecran.md`).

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

- `engine/graphify-out/GRAPH_REPORT.md` (rapport du graphe généré le 2026-12-04, commit `b27e4916` ; le graphe est à jour pour le code courant `77c4c6d`, aucun source moteur changé entre-temps). Voir aussi `engine/graph.md` pour les règles de dépendance.)

## Mission 0011 — qualité audio, spatial LOW, Steam Audio optionnel (X6/X8)

Ajouts de Mission 0011 (commits `852452b`→`b27e491`, branche `main`) :
- **API qualité (stage 0)** : `engine/src/api/engine/audio.h` (qualité, presets `OFF/LOW/MEDIUM/HIGH/ULTRA` en `static const`, `get_quality`, `set_settings` avec matrice de validation, `get_capabilities`), `engine/src/audio/audio_quality.*` ; raisons `SPATIAL_CONTEXT_BUSY` / `LIBRARY_MISSING` ; `ABYSSAL_AUDIO_REASON_SPATIAL_INIT_FAILED`. v16 conservé, aucun type `ma_*`/`IPL*` dans les en-têtes publics.
- **Spatial LOW (stage 1)** : `engine/src/audio/audio_spatial.*`, `audio_spatial_render.*` (listener/pose, atténuation par distance, pose → pan Q16, `play_spatial`-class). Règle 7 étendue au rendu spatial avec contrôle négatif commis. Voix non spatialisées bit-exactes (061/062 inchangées).
- **Steam Audio optionnel (stage 2)** : `engine/src/audio/steam/` (`audio_steam.c`, `audio_steam_alloc.c`, `audio_steam_none.c`) chargé à l'exécution (opt-in) ; pont d'allocateur overflow X6 (arène AUDIO réservée sur le thread propriétaire) ; comptage des débordements X8 ; crochet binaural HRTF. Pas de fichiers SDK vendus sans avis de licence.
- **Tests** : 067-071, `engine/tst/check_frame_alloc.sh`, `check_gate_rules.sh`, `gate_rules.sh`, `run_gate.sh`, `engine/tst/probes/`.
- **Docs** : `docs/engine-contract.md` 8.23, `docs/CONVENTIONS.md` (exceptions X6/X8 acceptées, X7 retiré), `docs/audit-globals-and-jumps.md`.
- **Règles de gate** : SDK absent → 071 sauté (skip autorisé uniquement sans répertoire de bibliothèque Steam Audio configuré) ; configuré + sauté = échec dur. Environnement dépouillé refusé (sortie 2, sauf arguments `NAME=VALUE`).
- **Points ouverts** : échantillonnage des débordements hors du thread propriétaire avant le stade 4 ; réflexions non sondées ; pas de TSan sur cet hôte ; chemin binaural float non bit-exact d'un CPU à l'autre.
