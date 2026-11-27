# Notes — `launcher/`

*Consolidé depuis les notes qui se trouvaient dans l'ancien dossier `.obsidian/` de ce composant (déplacées à la racine du coffre Obsidian). Les liens internes entre les notes sœurs ont été convertis en références de section car elles partagent désormais un seul fichier.*


---
## README

# Vault Obsidian — `abyssal-engine/launcher`

Bienvenue dans le vault Obsidian de **libabyssal_launcher**, le lanceur GTK4 du projet Abyssal.

## À propos de ce dossier

`abyssal-engine/launcher` contient le **lanceur de jeu** : une fenêtre GTK4 (Play / Options / About / Quit) exposée comme une bibliothèque (`libabyssal_launcher`) qu'une application appelle de façon modale depuis son `main`.

Le lanceur **ne démarre jamais le moteur** lui-même : il affiche l'UI, valide la configuration, et rend la main avec un résultat (Play / Quit / Erreur). C'est le jeu qui charge ensuite `libabyssal_engine` avec le fichier `etc/config.ini` écrit par le lanceur.

C'est un **dépôt git séparé** (son propre `.git`), listé dans le `.gitignore` du workspace.

## Notes du vault

- « README du dossier » (voir la section de cette note consolidée) — index de ce vault et contenu du dossier `launcher/`
- « Fonctionnement » (voir la section de cette note consolidée) — comment le lanceur tourne (boucle UI, langue, thèmes, config)
- « Architecture » (voir la section de cette note consolidée) — modules, fenêtres GTK, frontières
- « IDEA » (voir la section de cette note consolidée) — intention et principes de conception

## Liens vers le workspace

- [Workspace principal (vault racine)](../../../../../../../../../../../msys64/home/112165/workspace/AbyssalEngine/notes/README.md)
- [Contrat externe (INI / CLI)](../../../../../../../../../../../msys64/home/112165/workspace/AbyssalEngine/abyssal-engine/docs/engine-contract.md)
- [API publique](../launcher/src/api/launcher_api.h)

## Graph de dépendances internes

Voir le dossier `graphify-out/` à côté : `/graphify` scoped sur `launcher/` uniquement (GTK4/GLib/gettext non graphés, ce sont des limites d'interface).


---
## Architecture

# Architecture — `abyssal-engine/launcher`

```text
API publique (launcher_api.h)
        |
ui/app (GtkApplication + boucle UI)
        |-- ui/main_window  (Play / Options / Quit)
        |-- ui/configuration_window  (Options : GPU, langue, debug)
        |-- ui/about_window  (À propos)
        |-- ui/center_window  (centrage)
core/launcher_state  (session : langue, GPU, debug)
core/gpu_list  (liste GPU)
core/paths  (résolution chemins)
core/theme  (CSS, polices, images)
core/ini_file  (lecture/écriture config.ini)
core/engine_spawn  (lancement jeu, réservé v0)
resources/  (templates .ui, default.css, gresource.xml)

Limites externes (non graphées) : GTK4, GLib, gettext.
Frontière avec le moteur : fichier etc/config.ini + ligne de commande
(docs/engine-contract.md), pas de lien de bibliothèque.
```

## Frontière avec le moteur

Le launcher et le moteur **ne se connaissent pas directement**. Le contrat entre eux est le fichier `etc/config.ini` et les options de ligne de commande définies dans `docs/engine-contract.md`.

Le launcher ne possède pas de `engine.h`, ne lie pas `libabyssal_engine`, et ne spawn jamais un processus moteur.


---
## Fonctionnement

# Fonctionnement — `abyssal-engine/launcher`

Ce document décrit le **fonctionnement réel** de `libabyssal_launcher` tel qu'implémenté dans ce dossier.

## Principe

Le lanceur est une **bibliothèque GTK4 modale** appelée depuis le `main` du jeu. Il affiche une fenêtre principale (Play / Options / Quit), gère le changement de langue en redémarrant l'UI en interne, et rend la main quand toutes les fenêtres sont fermées.

Il **ne lance jamais le moteur** : sur Play, le résultat est `ABYSSAL_LAUNCHER_PLAY` et le jeu charge `libabyssal_engine` avec le `config_path_out` écrit par le lanceur.

## Flux d'exécution (`abyssal_launcher_run`)

1. Initialisation des options (`abyssal_launcher_options_init`) puis réglage des champs utiles (`base_dir`, `config_path`, `gpus`, `theme_dir`, `title`, `auto_play_ms`, etc.).
2. Enregistrement de la GResource embarquée (UI templates + CSS par défaut) si absente du registre GLib.
3. Chargement du fichier `config.ini` (fichier manquant = pas d'erreur, défauts utilisés).
4. Affichage de la fenêtre principale de façon modale.
5. Boucle de redémarrage UI : si l'utilisateur change la langue dans Options, l'UI se rouvre dans la nouvelle langue.
6. Retour quand toutes les fenêtres sont fermées : `PLAY`, `QUIT` ou `ERROR`.

## Effets de bord persistants

- Variables d'environnement `LANG` / `LANGUAGE` définies selon la langue choisie.
- Domaine gettext `abyssal_launcher` lié.
- `setlocale(LC_ALL)` et le domaine gettext par défaut sont **restaurés** au retour.
- Le fichier `config.ini` est réécrit (les sections `[graphics]`, `[locales]`, `[app] debug` sont mises à jour ; les autres clés/sections/commentaires sont conservés).

## Thème et locales

- `theme_dir` : répertoire contenant `css/`, `fonts/`, `images/`. Les CSS sont chargés par ordre alphabétique avec priorité `APPLICATION + 1`. Les polices sont enregistrées pour le processus (Windows `AddFontResourceExW`, Linux fontconfig).
- `locales_dir` : répertoire contenant `<ll>/LC_MESSAGES/abyssal_launcher.mo`. Défaut = `<base_dir>/res/launcher/locales`.

## Dépendances

Le launcher **ne dépend pas du moteur** (`engine.h` non inclus, `libabyssal_engine` non liée). Les deux communiquent uniquement via `etc/config.ini` et la ligne de commande (`docs/engine-contract.md`).

Limites externes (non graphées) : GTK4, GLib, gettext.

## Modules (`src/`)

| Répertoire | Rôle |
|---|---|
| `api/launcher_api.{h,c}` | Contrat public (`abyssal_launcher_run`, options, version) |
| `core/launcher_state.{h,c}` | État de session (langue, GPU, debug, fenêtre) |
| `core/gpu_list.{h,c}` | Liste des GPU pour la fenêtre Options |
| `core/paths.{h,c}` | Résolution des chemins (`base_dir`, `res/launcher`, `etc/`) |
| `core/theme.{h,c}` | Thème (CSS, polices, images) |
| `core/ini_file.{h,c}` | Lecture/écriture du `config.ini` |
| `core/engine_spawn.{h,c}` | Lancement du jeu (réservé, hors portée v0) |
| `ui/app.{h,c}` | `GtkApplication`, boucle de redémarrage UI |
| `ui/main_window.{h,c}` | Fenêtre principale (Play/Options/Quit) |
| `ui/configuration_window.{h,c}` | Options (GPU, langue, debug) |
| `ui/about_window.{h,c}` | Fenêtre À propos |
| `ui/center_window.{h,c}` | Centrage de fenêtre |
| `resources/` | Templates `.ui`, `default.css`, `launcher.gresource.xml` |


---
## IDEA

# IDEA — `abyssal-engine/launcher`

Intention du lanceur : une **bibliothèque GTK4 séparée** du moteur, appelée de façon modale depuis le `main` du jeu, qui ne parle au moteur que par un contrat externe simple (fichier INI + ligne de commande).

## Principes

- Le lanceur **ne démarre jamais le moteur** : il rend la main avec un résultat et un fichier de configuration.
- Une application peut utiliser le lanceur, ou non (`--no-launcher`).
- Skin applicatif via `theme_dir` ; sans thème, CSS plain intégré.
- Changement de langue géré en interne par redémarrage de l'UI.
- Effets de bord maîtrisés : locale C et domaine gettext restaurés au retour.

## Statut

Dépôt git séparé. Première version fonctionnelle (Play / Options / About / Quit, thèmes, locales, GResource embarquée).

