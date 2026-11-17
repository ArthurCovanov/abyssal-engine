/**
 * @file    abyssal_launcher_about_window.c
 * @brief   About dialog implementation for the Abyssal launcher.
 *
 * @details Implements the modal about window: construction as transient
 *          for the main window, template init with OK button and Escape
 *          key handling, and presentation via gtk_window_present.
 *
 * @par Français
 *          Implémente la fenêtre À propos modale : construction
 *          transitoire de la principale, init template (bouton OK et
 *          Escape), présentation via gtk_window_present.
 *
 * @note    Abyssal Engine
 */

#include <gtk/gtk.h>
#include "abyssal/tools/launcher/abyssal_launcher_about_window.h"

G_DEFINE_TYPE(AbyssalLauncherAboutWindow, abyssal_launcher_about_window, GTK_TYPE_APPLICATION_WINDOW);

/**
 * @brief   Close the about window when OK is clicked.
 *
 * @par Français
 *          Ferme la fenêtre À propos quand OK est cliqué.
 *
 * @param[in]     button    OK button.
 * @param[in,out] user_data About window.
 */
static void on_ok_button_clicked(GtkButton* button, gpointer user_data)
{
	GtkWindow *window = GTK_WINDOW(user_data);
	gtk_window_close(window);
}

/**
 * @brief   Key handler: Escape closes the about window.
 *
 * @par Français
 *          Gestionnaire clavier : Escape ferme la fenêtre À propos.
 *
 * @param[in]     controller Key event controller.
 * @param[in]     keyval     GDK key value.
 * @param[in]     keycode    Hardware keycode.
 * @param[in]     state      Modifier mask.
 * @param[in,out] user_data  About window.
 * @return  TRUE if Escape was handled, else FALSE.
 */
static gboolean on_key_press(GtkEventControllerKey *controller, guint keyval, guint keycode, GdkModifierType state, gpointer user_data)
{
	// Check for Escape / Vérifie si la touche pressée est Échap
	if (keyval == GDK_KEY_Escape)
	{
		//g_print("GDK_KEY_Escape\n");
		// Call OK path if needed / Appelle une autre fonction si nécessaire
		on_ok_button_clicked(NULL, user_data);
		return TRUE; // Stop event propagation / Empêche la propagation de l'événement
	}
	else
	{
		//g_print("%i\n", keyval);
	}
	return FALSE;
}

/**
 * @brief   Create a modal about window transient for the main window.
 *
 * @par Français
 *          Crée une fenêtre À propos modale, transitoire de la principale.
 *
 * @param[in] win  Parent main launcher window.
 * @return  New AbyssalLauncherAboutWindow.
 *
 * @see abyssal_launcher_about_window_new (header)
 */
AbyssalLauncherAboutWindow* abyssal_launcher_about_window_new(AbyssalLauncherAppWindow* win)
{
	AbyssalLauncherAboutWindow* window = g_object_new(ABYSSAL_LAUNCHER_ABOUT_WINDOW_TYPE, "application", gtk_window_get_application(GTK_WINDOW(win)), NULL);

	window->datas = win->datas;

	// Set main window as parent of the about window
	// Définir la fenêtre principale (app) comme parent de la fenêtre de about
	gtk_window_set_transient_for(GTK_WINDOW(window), GTK_WINDOW(win));

	// Make modal to block the main window
	// Rendre la fenêtre modale pour bloquer la fenêtre principale
	gtk_window_set_modal(GTK_WINDOW(window), TRUE);

	return window;
}

/**
 * @brief   Init template and wire OK button plus Escape controller.
 *
 * @par Français
 *          Init template et branche le bouton OK plus le contrôleur Escape.
 *
 * @param[in,out] window  About window instance.
 */
static void abyssal_launcher_about_window_init(AbyssalLauncherAboutWindow* window)
{
	gtk_widget_init_template(GTK_WIDGET(window));
	//gtk_window_set_resizable(GTK_WINDOW(window), FALSE); // Interdire le redimensionnement

	GtkButton *ok_button = GTK_BUTTON(gtk_widget_get_template_child(GTK_WIDGET(window), ABYSSAL_LAUNCHER_ABOUT_WINDOW_TYPE, "ok_button"));

	if (!ok_button)
		g_warning("Failed to get ok_button widget");
	else
		g_signal_connect(ok_button, "clicked", G_CALLBACK(on_ok_button_clicked), window);

	GtkEventController *controller = gtk_event_controller_key_new();
	g_signal_connect(controller, "key-pressed", G_CALLBACK(on_key_press), window);
	gtk_widget_add_controller(GTK_WIDGET(window), controller);
}

/**
 * @brief   Class init: bind about UI resource and OK template child.
 *
 * @par Français
 *          Class init : lie la ressource UI et l'enfant template OK.
 *
 * @param[in,out] class  About window class.
 */
static void abyssal_launcher_about_window_class_init(AbyssalLauncherAboutWindowClass* class)
{
	gtk_widget_class_set_template_from_resource(GTK_WIDGET_CLASS(class), "/brutal/launcher/about_window.ui");
	gtk_widget_class_bind_template_child(GTK_WIDGET_CLASS(class), AbyssalLauncherAboutWindow, ok_button);
}

/**
 * @brief   Present the about window.
 *
 * @par Français
 *          Affiche la fenêtre À propos.
 *
 * @param[in,out] window  About window.
 * @param[in]     file    Optional file (unused).
 *
 * @see abyssal_launcher_about_window_open (header)
 */
void abyssal_launcher_about_window_open(AbyssalLauncherAboutWindow* window, GFile* file)
{
	gtk_window_present(GTK_WINDOW(window));
}
