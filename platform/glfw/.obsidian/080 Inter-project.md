# Liens inter-projets

Ce vault ne couvre que `platform/glfw`. Voici comment il s'insère dans le projet Abyssal Engine.

## `engine/` — `libabyssal_engine`

Dépendance externe de `platform/glfw` (limite d'interface). Le moteur :
- ne fait **aucune** E/S fichier, n'a **ni fenêtre, ni horloge, ni boucle OS** ;
- n'inclut **ni GLFW ni Vulkan** (garanti par `check_glfw_free`) ;
- est une bibliothèque **sans jeu** (API v15) : pas de simulation, pas de dessin intégré ; l'app crée ses pipelines et pilote la frame.

`platform/glfw` lie `abyssal_engine` en `PUBLIC` (CMake) et utilise ses types (`engine.h`), ses codes de retour et son allocateur hôte par défaut.

Documentation associée (racine du projet) : `docs/architecture.md`, `docs/engine-contract.md`, `docs/CONVENTIONS.md`, `README.md`.

## `platform/android/` — runtime Android

Plateforme sœur, avec son propre `.obsidian` à `platform/android/.obsidian`. Même contrat engine (API v15), boucle propre (`android_main`), lecture des assets via `AAssetManager` au lieu de `fopen`.

## `launcher/` — lanceur autonome (projet séparé)

Lit `--list-gpus`, affiche les périphériques, enregistre le choix dans `etc/config.ini` (`gpu_id`, `gpu_instance`, `gpu`), puis démarre le moteur avec `--config <chemin absolu>` depuis `<game>/`.

## `docs/` — contract externe (racine du projet)

`docs/engine-contract.md` est le schéma unique partagé entre le moteur et tout outil externe (lanceur, scripts, CI) : fichier de config, ligne de commande, sortie `--list-gpus`.

## Règle d'orientation pour les agents

- Vous touchez le code de `platform/glfw` → ce vault (`010…080`) + `graph.md` + `graphify-out/`.
- Vous touchez le moteur `engine/` → documentation de `engine/` et `docs/` à la racine (ce vault n'est pas concerné).
- Vous touchez Android `platform/android/` → son propre `.obsidian`.

## Source

- `README.md` de `platform/glfw`
- `graph.md` de `platform/glfw`
- `docs/engine-contract.md` (racine du projet)
- `platform/android/.obsidian` (convention de vault sœur)
