# Basculement plein écran / fenêtré à l'exécution (F4) — mission-0016, item B-engine

Plateforme `platform/glfw` du moteur Abyssal (PC, GLFW + surface Vulkan WSI). Voir le contrat de mission `missions/mission-0016.md` (item B) et l'état de mission `missions/mission-0016.state.md` (dossiers utilisateur, non suivis, non committés ; l'état moteur est consigné dans le dépôt du jeu sous `missions/mission-0016.engine.state.md`).

## Objectif

Ajouter un interrupteur runtime plein écran ↔ fenêtre sur la touche F4 dans l'application hôte, implémenté dans la couche plateforme GLFW : bascule à la demande, même fenêtre et même surface Vulkan, restauration de la dernière taille/position fenêtrée, pas de crash sur bascules répétées, depuis le plein écran par défaut comme depuis `--windowed`.

## Décisions (confirmées — état de mission et code sur `main` à `77c4c6d`)

1. **La capacité est dans la plateforme, pas la touche :** `abyssal_platform_glfw_request_fullscreen_toggle()` (nouvelle fonction publique, `src/api/platform_glfw.h`) demande le basculement ; il est appliqué au prochain `abyssal_platform_glfw_poll_events()` valide, hors des callbacks GLFW et hors des frames moteur. L'application hôte mappe la touche F4 et consomme sa pression avant tout routage d'entrée (écran titre, partie, couloir, bataille). Vérifié : aucune liaison F4 préexistante dans aucun des deux dépôts, ni dans le menu dev ni le launcher.
2. **Application sûre :** bascule hors des callbacks et des frames ; requêtes coalescées ; attente si iconifié ou sans le focus (la requête est différée jusqu'au retour du focus) ; même fenêtre (pas de recréation) et même surface Vulkan ; restauration du dernier rectangle fenêtré, ou dimension configurée centrée sur la zone de travail du moniteur au premier passage en fenêtre ; les changements de framebuffer empruntent le chemin de redimensionnement existant (`SURFACE_RESIZED`) ; pas de crash sur bascules répétées.
3. **Configuration liée :** le jeu force `resizable = 1` à chaque lancement (`src/main.c`, commit `9a03a60`) pour que GLFW conserve `WS_THICKFRAME | WS_MAXIMIZEBOX` après sortie de plein écran par F4.

## Fichiers (mission, sur `main`)

- `platform/glfw/src/api/platform_glfw.h` (+`abyssal_platform_glfw_request_fullscreen_toggle`, commentaires `config.width/height`, `poll_events`)
- `platform/glfw/src/api/platform_glfw.c` — application du basculement au poll
- `platform/glfw/src/window/glfw_window.c`, `platform/glfw/src/window/glfw_window.h` — état de mode fenêtre et requête
- `platform/glfw/CMakeLists.txt`, `platform/glfw/bld/Makefile_tests`
- `platform/glfw/tst/021_test_window_mode.c`, `platform/glfw/tst/022_test_gpu_window_mode.c` (nouveaux)
- `platform/glfw/README.md` — documentation de l'option F4

## Preuves et porte (état de mission)

- Moteur : 5/5 PASS sur les 5 voies ; cmake debug/release 81 passés + 1 saut autorisé (Steam Audio absent) ; make debug/release 53 lignes de tests passés chacune ; 0 avertissements compilateur ; 0 événement de validation inattendu.
- Tests `021` et `022` ajoutés ; GPU smoke avec `VK_LAYER_KHRONOS_validation` : 0 erreurs VUID/validation, `pipeline_failures=0`, F4 aller-retour OK sur bataille plein écran / fenêtre, couloir, `main.exe` (sortie 0).
- Pas de contrôle visuel humain ; pas de test clavier matériel.

## Limites / risques résiduels (non modifiés, rapportés)

- Une pression matérielle de F4 sans relâchement ni changement de focus est vue comme une répétition ; la pression suivante après un relâchement fonctionne (risque documenté dans l'état de mission, non corrigé).
- Aucune installation par défaut modifiée (`LAUNCHER_PREFIX=/usr/local` inchangé ; préfixe local privé pour les builds de la mission).

## Liens

- `030 Public-API.md` (nouvelle fonction)
- `000 Index.md` (fraîcheur du graphe)
- `graphify-out/GRAPH_REPORT.md` (`Built from commit: 77c4c6df`)
- `../../engine/.obsidian/10-graphes.md` (vault moteur : graphe `engine/` inchangé, commit `b27e4916`, exact pour le code courant `77c4c6d`)
- `missions/mission-0016.md` · `missions/mission-0016.state.md`
- Vault jeu : `../../../apps/01_Abysm_Labyrinth_of_Despair/.obsidian/0016-battle-arena-party-left.md`
