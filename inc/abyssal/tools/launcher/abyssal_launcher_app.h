/**
 * @file    abyssal_launcher_app.h
 * @brief   GTK application type for the Abyssal launcher.
 *
 * @details Declares `AbyssalLauncherApp`, a final `GtkApplication` subclass
 *          that owns a pointer to shared engine datas (`AbyssalDatas`) and
 *          drives activation of the main launcher window.
 *
 * @par Français
 *          Déclare `AbyssalLauncherApp`, sous-classe finale de
 *          `GtkApplication` qui détient un pointeur vers les données
 *          partagées du moteur (`AbyssalDatas`) et active la fenêtre
 *          principale du lanceur.
 *
 * @note    Abyssal Engine
 */

#ifndef _INC_ABYSSAL_LAUNCHER_APP_H_
#define _INC_ABYSSAL_LAUNCHER_APP_H_

#include <gtk/gtk.h>

#include "abyssal_engine/abyssal_engine.h"

/**
 * @brief   Launcher application instance data.
 *
 * @par Français
 *          Données d'instance de l'application lanceur.
 */
struct _AbyssalLauncherApp
{
	GtkApplication parent; /**< GTK application parent / Parent GtkApplication. */

	AbyssalDatas* datas; /**< Shared engine/launcher datas / Données partagées moteur/lanceur. */
};

/** GObject type macro for AbyssalLauncherApp / Macro de type GObject. */
#define ABYSSAL_LAUNCHER_APP_TYPE (abyssal_launcher_app_get_type())

G_DECLARE_FINAL_TYPE(AbyssalLauncherApp, abyssal_launcher_app, ABYSSAL_LAUNCHER, APP, GtkApplication)

/**
 * @brief   Create a new launcher application bound to @p datas.
 *
 * @par Français
 *          Crée une nouvelle application lanceur liée à @p datas.
 *
 * @param[in] datas  Shared Abyssal datas / Données Abyssal partagées.
 * @return  New AbyssalLauncherApp instance / Nouvelle instance.
 */
AbyssalLauncherApp* abyssal_launcher_app_new(AbyssalDatas* datas);

#endif /* _INC_ABYSSAL_LAUNCHER_APP_H_ */
