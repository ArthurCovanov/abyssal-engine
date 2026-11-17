/**
 * @file    abyssal_launcher_app_window.h
 * @brief   Main launcher window (play / options / about / quit).
 *
 * @details Declares `AbyssalLauncherAppWindow`, the primary UI shown before
 *          the engine starts. Template children bind to buttons and the
 *          footer version label; `datas` holds shared configuration and
 *          launch flags.
 *
 * @par Français
 *          Déclare `AbyssalLauncherAppWindow`, UI principale affichée avant
 *          le démarrage du moteur. Les enfants de template lient les boutons
 *          et le label de version ; `datas` contient la configuration et les
 *          drapeaux de lancement.
 *
 * @note    Abyssal Engine
 */

#ifndef _INC_ABYSSAL_LAUNCHER_APP_WINDOW_H_
#define _INC_ABYSSAL_LAUNCHER_APP_WINDOW_H_

#include <gtk/gtk.h>

#include "abyssal/tools/launcher/abyssal_launcher_app.h"

/**
 * @brief   Main launcher window instance fields.
 *
 * @par Français
 *          Champs d'instance de la fenêtre principale du lanceur.
 */
struct _AbyssalLauncherAppWindow
{
	GtkApplicationWindow parent; /**< GTK window parent / Parent GtkApplicationWindow. */

	GtkWidget *play_button; /**< Start engine button / Bouton lancer le moteur. */
	GtkWidget *options_button; /**< Open configuration button / Bouton options. */
	GtkWidget *about_button; /**< Open about dialog button / Bouton à propos. */
	GtkWidget *quit_button; /**< Quit without launching / Bouton quitter. */

	GtkWidget *footer_version_number; /**< Version label in footer / Label version bas de page. */

	AbyssalDatas* datas; /**< Shared engine/launcher datas / Données partagées. */
};

/** GObject type macro for AbyssalLauncherAppWindow / Macro de type GObject. */
#define ABYSSAL_LAUNCHER_APP_WINDOW_TYPE (abyssal_launcher_app_window_get_type())

G_DECLARE_FINAL_TYPE(AbyssalLauncherAppWindow, abyssal_launcher_app_window, ABYSSAL_LAUNCHER, APP_WINDOW, GtkApplicationWindow)

/**
 * @brief   Create the main launcher window for @p app.
 *
 * @par Français
 *          Crée la fenêtre principale du lanceur pour @p app.
 *
 * @param[in] app  Owning launcher application / Application lanceur propriétaire.
 * @return  New window instance / Nouvelle instance de fenêtre.
 */
AbyssalLauncherAppWindow* abyssal_launcher_app_window_new(AbyssalLauncherApp* app);

/**
 * @brief   Present the main window and refresh the version label.
 *
 * @par Français
 *          Affiche la fenêtre principale et met à jour le label de version.
 *
 * @param[in,out] win   Window to present / Fenêtre à présenter.
 * @param[in]     file  Optional file (unused) / Fichier optionnel (non utilisé).
 */
void abyssal_launcher_app_window_open(AbyssalLauncherAppWindow* win, GFile* file);

#endif /* _INC_ABYSSAL_LAUNCHER_APP_WINDOW_H_ */
