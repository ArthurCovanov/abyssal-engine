/**
 * @file    abyssal_launcher_about_window.h
 * @brief   About dialog window for the Abyssal launcher.
 *
 * @details Declares `AbyssalLauncherAboutWindow`, a modal
 *          `GtkApplicationWindow` opened from the main window to show
 *          about information. Holds an OK button template child and a
 *          pointer to shared `AbyssalDatas`.
 *
 * @par Français
 *          Déclare `AbyssalLauncherAboutWindow`, fenêtre modale ouverte
 *          depuis la fenêtre principale pour l'écran À propos. Contient le
 *          bouton OK (template) et un pointeur vers `AbyssalDatas`.
 *
 * @note    Abyssal Engine
 */

#ifndef _INC_ABYSSAL_LAUNCHER_ABOUT_WINDOW_H_
#define _INC_ABYSSAL_LAUNCHER_ABOUT_WINDOW_H_

#include <gtk/gtk.h>
#include "abyssal/tools/launcher/abyssal_launcher_app.h"
#include "abyssal/tools/launcher/abyssal_launcher_app_window.h"

/**
 * @brief   About window instance fields.
 *
 * @par Français
 *          Champs d'instance de la fenêtre À propos.
 */
struct _AbyssalLauncherAboutWindow
{
	GtkApplicationWindow parent; /**< GTK window parent / Parent GtkApplicationWindow. */

	GtkWidget *ok_button; /**< Dismiss button / Bouton de fermeture. */

	AbyssalDatas* datas; /**< Shared engine/launcher datas / Données partagées. */
};

/** GObject type macro for AbyssalLauncherAboutWindow / Macro de type GObject. */
#define ABYSSAL_LAUNCHER_ABOUT_WINDOW_TYPE (abyssal_launcher_about_window_get_type())

G_DECLARE_FINAL_TYPE(AbyssalLauncherAboutWindow, abyssal_launcher_about_window, ABYSSAL_LAUNCHER, ABOUT_WINDOW, GtkApplicationWindow)

/**
 * @brief   Create a modal about window transient for @p win.
 *
 * @par Français
 *          Crée une fenêtre À propos modale, transitoire de @p win.
 *
 * @param[in] win  Parent main launcher window / Fenêtre principale parente.
 * @return  New about window / Nouvelle fenêtre À propos.
 */
AbyssalLauncherAboutWindow* abyssal_launcher_about_window_new(AbyssalLauncherAppWindow* win);

/**
 * @brief   Present the about window.
 *
 * @par Français
 *          Affiche la fenêtre À propos.
 *
 * @param[in,out] win   About window / Fenêtre À propos.
 * @param[in]     file  Optional file (unused) / Fichier optionnel (non utilisé).
 */
void abyssal_launcher_about_window_open(AbyssalLauncherAboutWindow* win, GFile* file);

#endif /* _INC_ABYSSAL_LAUNCHER_ABOUT_WINDOW_H_ */
