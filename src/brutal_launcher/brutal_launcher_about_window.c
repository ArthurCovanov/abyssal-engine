#include <gtk/gtk.h>
#include "brutal_launcher/brutal_launcher_about_window.h"
#include "brutal_engine.hpp"

G_DEFINE_TYPE(BrutalLauncherAboutWindow, brutal_launcher_about_window, GTK_TYPE_APPLICATION_WINDOW);

static void on_ok_button_clicked(GtkButton* button, gpointer user_data)
{
	GtkWindow *window = GTK_WINDOW(user_data);
	gtk_window_close(window);
}

static gboolean on_key_press(GtkEventControllerKey *controller, guint keyval, guint keycode, GdkModifierType state, gpointer user_data)
{
	// Vérifie si la touche pressée est Échap
	if (keyval == GDK_KEY_Escape)
	{
		//g_print("GDK_KEY_Escape\n");
		// Appelle une autre fonction si nécessaire
		on_ok_button_clicked(NULL, user_data);
		return TRUE; // Empêche la propagation de l'événement
	}
	else
	{
		//g_print("%i\n", keyval);
	}
	return FALSE;
}

BrutalLauncherAboutWindow* brutal_launcher_about_window_new(BrutalLauncherAppWindow* win)
{
	BrutalLauncherAboutWindow* window = g_object_new(BRUTAL_LAUNCHER_ABOUT_WINDOW_TYPE, "application", gtk_window_get_application(GTK_WINDOW(win)), NULL);

	window->main_datas = win->main_datas;

	// Définir la fenêtre principale (app) comme parent de la fenêtre de about
	gtk_window_set_transient_for(GTK_WINDOW(window), GTK_WINDOW(win));

	// Rendre la fenêtre modale pour bloquer la fenêtre principale
	gtk_window_set_modal(GTK_WINDOW(window), TRUE);

	return window;
}

static void brutal_launcher_about_window_init(BrutalLauncherAboutWindow* window)
{
	gtk_widget_init_template(GTK_WIDGET(window));
	//gtk_window_set_resizable(GTK_WINDOW(window), FALSE); // Interdire le redimensionnement

	// Charger et appliquer le CSS
	//GtkCssProvider *css_provider = gtk_css_provider_new();
	//gtk_css_provider_load_from_path(css_provider, "assets/css/brutal_launcher.css");
	//gtk_style_context_add_provider_for_display(gdk_display_get_default(), GTK_STYLE_PROVIDER(css_provider), GTK_STYLE_PROVIDER_PRIORITY_APPLICATION);
	//g_object_unref(css_provider);

	GtkButton *ok_button = GTK_BUTTON(gtk_widget_get_template_child(GTK_WIDGET(window), BRUTAL_LAUNCHER_ABOUT_WINDOW_TYPE, "ok_button"));

	if (!ok_button)
		g_warning("Failed to get ok_button widget");
	else
		g_signal_connect(ok_button, "clicked", G_CALLBACK(on_ok_button_clicked), window);

	GtkEventController *controller = gtk_event_controller_key_new();
	g_signal_connect(controller, "key-pressed", G_CALLBACK(on_key_press), window);
	gtk_widget_add_controller(GTK_WIDGET(window), controller);
}

static void brutal_launcher_about_window_class_init(BrutalLauncherAboutWindowClass* class)
{
	gtk_widget_class_set_template_from_resource(GTK_WIDGET_CLASS(class), "/brutal/launcher/about_window.ui");
	gtk_widget_class_bind_template_child(GTK_WIDGET_CLASS(class), BrutalLauncherAboutWindow, ok_button);
}

void brutal_launcher_about_window_open(BrutalLauncherAboutWindow* window, GFile* file)
{
	gtk_window_present(GTK_WINDOW(window));
}
