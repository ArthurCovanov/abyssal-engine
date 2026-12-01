# Conventions — `platform/glfw`

## Langue et style des sources

- Code en C / C++ (demo liée en C++ via `LINKER_LANGUAGE CXX`).
- Commentaires bilingues : anglais (détaillé, `@brief`, `@details`, `@note`) + `@par Français` (résumé en français).
- Préfixe `abyssal_` pour tous les symboles publics ; `glfw_` pour les helpers privés de la plateforme.
- Guards d'en-tête : `_INC_ABYSSAL_PLATFORM_GLFW_H_` style.

## Règles de codage (référence externe)

Les règles de codage du projet sont centralisées dans `docs/CONVENTIONS.md` §7 (à la racine du projet). Ce vault ne les duplique pas ; il pointe vers la source. Notamment :
- politique de build SPIR-V canonique (§6) ;
- pas de commit des `.spv` générés ;
- outil manquant `glslangValidator` → build réussit, `bin/main` en erreur 1.

## Nomenclature des fichiers

- Sources : `snake_case.c` / `.h`, groupés par domaine sous `src/<domaine>/`.
- Tests : `tst/NNN_test_<sujet>.c` (NNN = numéro à 3 chiffres, croissant par étape S1…S7).
- Shaders démo : `demo/shaders/<nom>.vert` / `.frag` → `res/shaders/<nom>.spv`.
- Config par défaut : `etc/config.ini` (copie de `engine/etc/config.ini` si absente, pas d'écriture par le moteur).

## Priorité des réglages

`built-in defaults < config file (etc/config.ini) < command-line arguments`. Fichier manquant ≠ erreur (warning + defaults). Sections/clés inconnues ignorées (parsing tolérant). Le moteur n'écrit jamais le fichier de config.

## Sorties GPU (`--list-gpus`)

Une ligne par périphérique, champs séparés par une tabulation : `<index>\t<vendorID>\t<deviceID>\t<name>`. IDs en hexadécimal minuscule (au moins 4 chiffres).

## Exit codes du processus

- `0` : succès
- `1` : échec runtime (Vulkan indisponible pour `--list-gpus`, shader manquant, échec d'init fenêtre/Vulkan)
- `2` : erreur de ligne de commande (option inconnue, valeur manquante/invalide)

## Thread

Toutes les fonctions plateforme s'exécutent sur le thread ayant appelé `init` (thread engine). `host.thread_id` est renseigné par `fill_host`.

## Source

- `src/api/platform_glfw.h`, `src/config/config.c`, `src/config/cli.c`
- `Makefile`, `CMakeLists.txt`
- `docs/CONVENTIONS.md`, `docs/engine-contract.md` (racine du projet)
