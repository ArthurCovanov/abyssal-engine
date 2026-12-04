# 11 — Mission 0010 : périphérique audio engine-owned (miniaudio remplace OpenAL)

## Objectif

Mission 0010 (audio device layer) : l'engine possède désormais la bibliothèque de périphérique audio (miniaudio 0.11.26) derrière un seam privé, remplaçant le backend OpenAL de `platform/glfw` et le shim `android_audio.c` de `platform/android`. L'hôte garde la main : il ouvre, suspend, reprend et ferme l'audio ; fenêtre, horloge et file IO restent host-owned. Pas d'intégration Steam Audio (spike Part B uniquement, rien de commis), pas d'API de qualité (Part C = spec écrite seulement, pas de code).

## Décisions (contrat et implémentation intégrée sur `main`)

- miniaudio 0.11.26 vendue en un seul fichier sous `engine/src/audio/device/vendor/` (`miniaudio.h`, `miniaudio_system.h`, `LICENSE` ; MIT-0 / Unlicense, notice conservée), compilée avec `MA_NO_DECODING`, `MA_NO_ENCODING`, `MA_NO_ENGINE`, `MA_NO_NODE_GRAPH`, `MA_NO_RESOURCE_MANAGER`, `MA_NO_GENERATION`, seuls backends WASAPI/PulseAudio/ALSA/AAudio/OpenSL ES + null. Vendue **exclue du graphe et du Doxygen** (`engine/.graphifyignore`, `EXCLUDE_PATTERNS = */audio/device/vendor/*` dans le Doxyfile engine).
- Seam privé : `audio_device_open / start / stop_and_drain / close` ; négociation de format sans démarrer les callbacks ; mixeur créé au taux réel avant `start` ; `stop_and_drain` garantit qu'aucun callback n'est en cours ni n'en commencera avant toute libération. Aucun type `ma_*` dans les en-têtes publics.
- API additive v16 (`engine/src/api/engine/audio.h`) : `abyssal_engine_audio_open_device()`, `abyssal_engine_audio_device_suspend()`, `abyssal_engine_audio_device_resume()`, `abyssal_engine_audio_get_device_info()` (taille figée 308 octets, `engine_abi.h`) : backend, taux réel, `has_device`, `name[256]`, `driver[32]`, événements collants `events`, `backend_mask`. Backends `MANUAL` (0, v16 inchangé), `SYSTEM` (1), `NULL` (2, tests). Pas de bascule implicite ; échec `SYSTEM` ⇒ `AUDIO_INIT_EXCEPTION`, l'hôte choisit.
- `platform/glfw` : `src/runtime/audio_session.c` remplace `glfw_audio.{c,h}` ; lien OpenAL retiré (CMake, Makefile, pkg-config), fichier et tests supprimés, `--no-audio` conservé (files/tampons/sous-runs à zéro pour compatibilité).
- `platform/android` : miniaudio (AAudio, sinon OpenSL ES) remplace `android_audio.c` dans le CMake Android (source-only, sans NDK) ; test sur appareil `tst/030_test_android_audio_device.c` vérifié sur téléphone via `adb`.
- Comportement silencieux unique : l'engine ne synthétise jamais le temps ; les hôtes silencieux font avancer les voix de exactement N frames via `render` dans un buffer défaussé.
- Quarantine (arrêt non confirmé de `ma_device_stop`, ex. AAudio `DISCONNECTED`) : vérification bornée (2 périodes + 10 ms, ≤ 10 essais), sinon périphérique conservé (compte AUDIO), `DEVICE_LOST` collant, `suspend`/`close`/`destroy` rapportent `AUDIO_PLAYING_EXCEPTION`, le mixeur est libéré derrière la porte (test 066).

## Branches et commits

- Travail documentaire sur la branche `agent/documentalist/audio-0010` (worktree `.worktrees/doc-0010` de chaque dépôt ; les checkouts principaux n'ont pas été changés, rien n'est poussé).
- Code intégré par `claude` sur `main` : `abyssal-engine` @ `2799161` (code jusqu'à `52e87dd`) ; `platform/android` @ `0b814cc`.
- Les commits de ce rafraîchissement documentaire sont en attente d'intégration sur `main` par `claude`.

## Fichiers touchés (ce rafraîchissement)

Graphes (regénérés incrémentallement, `graphify update <scope>`, sans LLM) :
- `abyssal-engine/engine/graphify-out/` : 3 908 nodes · 13 715 edges · 128 communautés, commit `2799161`
- `abyssal-engine/platform/glfw/graphify-out/` : 537 nodes · 1 316 edges · 17 communautés, commit `2799161`
- `abyssal-engine/platform/android/graphify-out/` : 158 nodes · 292 edges · 17 communautés, commit `0b814cc`

Autres :
- `engine/.graphifyignore` (nouveau : exclut `audio/device/vendor/` du graphe)
- `engine/docs/doxygen/Doxyfile` (`EXCLUDE_PATTERNS` : `*/audio/device/vendor/*`)
- `notes/engine.md`, `notes/platform.md` (OpenAL ⇒ miniaudio engine-owned)
- `platform/glfw/graph.md`, `platform/glfw/.obsidian/000 Index.md` (freshness, `audio_session.c`, OpenAL retiré)
- `engine/graph.md`, `engine/.obsidian/10-graphes.md` (freshness + ligne `audio/device/`)
- `platform/android/graph.md`, `platform/android/notes/12-graph.md` (freshness, `android_audio.c` ⇒ audio engine)
- `platform/android/notes/platform-android.md`, `platform/android/notes/01-architecture.md` (OpenAL ⇒ miniaudio, test on-device)
- `.obsidian/index.md` (tableau des tailles de graphe + freshness, racine du workspace)

## Limites / non couvert par ce rafraîchissement

- **Doxygen non disponible dans cet environnement** (MSYS2 UCRT64 sans paquet `doxygen`/`dot`) : HTML non régénéré, compteurs d'avertissements non rafraîchis. Baseline engine : 43 avertissements (état de mission 0010 sur `main`, gate enregistré dans `0010-audio-device-layer.state.md`). Aucun nouvel avertissement n'est attendu de l'API nouvelle (contrat §8.22 : état inchangé vs `main`). Avant-counts glfw/android non enregistrés dans le dépôt ; logs doxygen datés du 2026-12-03 existants dans le home de l'utilisateur mais non liés à un commit (non vérifiés contre l'arbre courant).
- Android : pas d'APK/GameActivity, `android_bridge.c` non câblé, reroute/hot-plug (casque/Bluetooth), fallback OpenSL ES, x86_64 non vérifiés.
- Linux : `-lpthread -ldl -lm` pour miniaudio non encore ajoutés aux `.pc`/CMake (build Linux non vérifié).
- Perte de périphérique : sondage consultatif seulement (`get_device_info`), pas d'événement hôte thread-safe.
- Graphe racine (`.`) non régénéré : aucune dépendance inter-projets modifiée (règle AGENTS.md 3.1).

## Sources

- `missions/0010-audio-device-layer.md` et `missions/0010-audio-device-layer.state.md`
- `docs/engine-contract.md` §8.21 et §8.22
- `graphify-out/GRAPH_REPORT.md` de chaque portée (freshness = commit de génération)

## Liens

- `[[10-graphes]]` — graphe engine
- `platform/glfw/graph.md` — graphe platform/glfw
- `platform/android/graph.md` — graphe platform/android
- `docs/engine-contract.md` §8.22 — périphérique engine-owned
- `missions/0010-audio-device-layer.state.md` — compte-rendu d'implémentation (gate, déviations, démo, Android)
