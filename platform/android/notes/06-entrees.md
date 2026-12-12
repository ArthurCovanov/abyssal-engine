# 06 — Entrées (v0)

| Android | Événement moteur |
|---------|------------------|
| Touches clavier (lettres, chiffres, Entrée, Échap, Suppr, Tab, Espace, F1-F12, flèches, Ctrl/Shift/Alt) | `ABYSSAL_EV_KEY_DOWN/UP`, usage USB HID, `ABYSSAL_MOD_*`, indicateur de répétition |
| Pad directionnel d'un périphérique non-gamepad | flèches, `DPAD_CENTER` = Entrée |
| Boutons gamepad (`BUTTON_*`, pad d'un gamepad) | `ABYSSAL_EV_GAMEPAD_BUTTON_DOWN/UP`, slot 0, précédé une fois par `ABYSSAL_EV_GAMEPAD_CONNECTED` |
| Premier pointeur tactile (écran tactile, souris, stylet) | bouton souris gauche : `MOUSE_MOVE` + `MOUSE_BUTTON_DOWN`, `MOUSE_MOVE`, `MOUSE_BUTTON_UP` (aussi sur annulation) |
| Souris hover | `MOUSE_MOVE` |

Non mappé en v0 : axes gamepad, défilement, autres pointeurs tactiles (`engine.h` n'a pas d'événement tactile).

Le mappage est dans `android_input.c` : fonctions pures qui lisent uniquement les constantes `<android/input.h>`, donc le fichier se construit avec le NDK et avec le compilateur hôte PC (test unitaire).