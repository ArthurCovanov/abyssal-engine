/**
 * @file    abyssal_launcher_configuration_window.h
 * @brief   Configuration dialog for language, GPU and debug options.
 *
 * @details Declares `AbyssalLauncherConfigurationWindow`, a modal window
 *          where the user picks GPU, locale/language, debug mode and GPU
 *          calculation. Template children map to dropdowns, checkboxes and
 *          save/cancel buttons; settings are written back via `write_config`.
 *
 * @par Français
 *          Déclare `AbyssalLauncherConfigurationWindow`, fenêtre modale
 *          pour choisir GPU, langue/locale, mode debug et calcul GPU. Les
 *          enfants de template lient listes, cases et boutons ; la config
 *          est réécrite via `write_config`.
 *
 * @note    Abyssal Engine
 */

#ifndef _INC_ABYSSAL_LAUNCHER_CONFIGURATION_WINDOW_H_
#define _INC_ABYSSAL_LAUNCHER_CONFIGURATION_WINDOW_H_

#include <gtk/gtk.h>
#include "abyssal/tools/launcher/abyssal_launcher_app.h"
#include "abyssal/tools/launcher/abyssal_launcher_app_window.h"

/**
 * @brief   Configuration window instance fields.
 *
 * @par Français
 *          Champs d'instance de la fenêtre de configuration.
 */
struct _AbyssalLauncherConfigurationWindow
{
	GtkApplicationWindow parent; /**< GTK window parent / Parent GtkApplicationWindow. */

	GtkWidget *gpu_selection; /**< GPU dropdown / Liste déroulante GPU. */
	GtkWidget *locale_selection; /**< Language/locale dropdown / Liste langue/locale. */
	GtkWidget *debug_checkbox; /**< Debug mode toggle / Case mode debug. */
	GtkWidget *gpu_calculation_label; /**< GPU calc label / Label calcul GPU. */
	GtkWidget *gpu_calculation_checkbox; /**< GPU calc toggle / Case calcul GPU. */
	GtkWidget *gpu_calculation_checkbox_description; /**< Help when GPU calc available / Aide si dispo. */
	GtkWidget *gpu_calculation_checkbox_unavailable_description; /**< Help when unavailable / Aide si indispo. */
	GtkWidget *default_button; /**< Defaults button (UI-bound) / Bouton défauts (lié UI). */
	GtkWidget *save_button; /**< Save and restart / Bouton enregistrer. */
	GtkWidget *cancel_button; /**< Cancel without saving / Bouton annuler. */

	AbyssalDatas* datas; /**< Shared engine/launcher datas / Données partagées. */
};

/** GObject type macro for AbyssalLauncherConfigurationWindow / Macro de type. */
#define ABYSSAL_LAUNCHER_CONFIGURATION_WINDOW_TYPE (abyssal_launcher_configuration_window_get_type())

G_DECLARE_FINAL_TYPE(AbyssalLauncherConfigurationWindow, abyssal_launcher_configuration_window, ABYSSAL_LAUNCHER, CONFIGURATION_WINDOW, GtkApplicationWindow)

/**
 * @brief   Create a modal configuration window transient for @p win.
 *
 * @par Français
 *          Crée une fenêtre de configuration modale, transitoire de @p win.
 *
 * @param[in] win  Parent main launcher window / Fenêtre principale parente.
 * @return  New configuration window / Nouvelle fenêtre de configuration.
 */
AbyssalLauncherConfigurationWindow* abyssal_launcher_configuration_window_new(AbyssalLauncherAppWindow* win);

/**
 * @brief   Present the configuration window.
 *
 * @par Français
 *          Affiche la fenêtre de configuration.
 *
 * @param[in,out] win   Configuration window / Fenêtre de configuration.
 * @param[in]     file  Optional file (unused) / Fichier optionnel (non utilisé).
 */
void abyssal_launcher_configuration_window_open(AbyssalLauncherConfigurationWindow* win, GFile* file);

#endif /* _INC_ABYSSAL_LAUNCHER_CONFIGURATION_WINDOW_H_ */
