#include <gtk/gtk.h>
#include "abyssal_tools/abyssal_launcher/abyssal_launcher_app_window.h"
#include "abyssal_tools/abyssal_launcher/abyssal_launcher_configuration_window.h"
#include "abyssal_tools/abyssal_launcher/abyssal_launcher_about_window.h"
#include "abyssal_tools/abyssal_launcher/center_window.h"

#include <pthread.h>
#include "abyssal_engine/abyssal_engine.h"

G_DEFINE_TYPE(AbyssalLauncherAppWindow, abyssal_launcher_app_window, GTK_TYPE_APPLICATION_WINDOW);


// Fonction pour gérer l'événement de focus
void on_button_focus(GtkWidget *widget, GParamSpec *pspec, gpointer user_data)
{
	// Vérifie si le bouton est actuellement focus
	gboolean has_focus = gtk_widget_has_focus(widget);
	if (has_focus)
	{
		// Utilisation d'un thread pour ne pas bloquer l'interface utilisateur
		pthread_t thread;
		pthread_create(&thread, NULL, (void *(*)(void *))playSword, NULL);
		pthread_detach(thread); // Évite de gérer manuellement la fin du thread
	}
}

enum
{
	PROP_0,
	PROP_MAIN_DATAS,
	N_PROPERTIES
};

static GParamSpec *obj_properties[N_PROPERTIES] = { NULL, };

void on_play_button_clicked(GtkButton *button, gpointer user_data)
{
	GtkWindow *window = GTK_WINDOW(user_data);
	ABYSSAL_LAUNCHER_APP_WINDOW(user_data)->datas->main_datas.launch = 1;
	gtk_window_close(window);
}

// Restaurer l'état normal de la fenêtre principale
void reset_main_window(GtkWidget *config_window, gpointer main_window)
{
	// Retirer la classe assombrie
	gtk_widget_remove_css_class(GTK_WIDGET(main_window), "disabled");

	if(ABYSSAL_LAUNCHER_APP_WINDOW(main_window)->datas->main_datas.restart)
		gtk_window_close(GTK_WINDOW(main_window));
}

void on_options_button_clicked(GtkButton *button, gpointer user_data)
{
	AbyssalLauncherConfigurationWindow* window = abyssal_launcher_configuration_window_new((AbyssalLauncherAppWindow*)user_data);
	
	gtk_widget_add_css_class(GTK_WIDGET(user_data), "disabled");
	g_signal_connect(window, "destroy", G_CALLBACK(reset_main_window), GTK_WIDGET(user_data));
	
	abyssal_launcher_configuration_window_open(window, NULL);
	center_window_on_screen(GTK_WINDOW(window));
}

void on_about_button_clicked(GtkButton* button, gpointer user_data)
{
	AbyssalLauncherAboutWindow* window = abyssal_launcher_about_window_new((AbyssalLauncherAppWindow*)user_data);
	
	gtk_widget_add_css_class(GTK_WIDGET(user_data), "disabled");
	g_signal_connect(window, "destroy", G_CALLBACK(reset_main_window), GTK_WIDGET(user_data));
	
	abyssal_launcher_about_window_open(window, NULL);
	center_window_on_screen(GTK_WINDOW(window));
}

void on_quit_button_clicked(GtkButton* button, gpointer user_data)
{
	GtkWindow *window = GTK_WINDOW(user_data);
	ABYSSAL_LAUNCHER_APP_WINDOW(user_data)->datas->main_datas.launch = 0;
	gtk_window_close(window);
}

void abyssal_launcher_app_window_set_property(GObject* object, guint property_id, const GValue* value, GParamSpec* pspec)
{
	AbyssalLauncherAppWindow *self = ABYSSAL_LAUNCHER_APP_WINDOW(object);

	switch (property_id)
	{
		case PROP_MAIN_DATAS:
			self->datas = g_value_get_pointer(value); // stocke le config_t* dans la structure
		break;
		default:
			G_OBJECT_WARN_INVALID_PROPERTY_ID(object, property_id, pspec);
		break;
	}
}

void abyssal_launcher_app_window_get_property(GObject* object, guint property_id, GValue* value, GParamSpec* pspec)
{
	AbyssalLauncherAppWindow *self = ABYSSAL_LAUNCHER_APP_WINDOW(object);

	switch (property_id)
	{
		case PROP_MAIN_DATAS:
			g_value_set_pointer(value, self->datas); // renvoie le config_t*
		break;
		default:
			G_OBJECT_WARN_INVALID_PROPERTY_ID(object, property_id, pspec);
		break;
	}
}

static gboolean on_key_press(GtkEventControllerKey *controller, guint keyval, guint keycode, GdkModifierType state, gpointer user_data)
{
	// Vérifie si la touche pressée est Échap
	if (keyval == GDK_KEY_Escape)
	{
		//g_print("GDK_KEY_Escape\n");
		// Appelle une autre fonction si nécessaire
		on_quit_button_clicked(NULL, user_data);
		return TRUE; // Empêche la propagation de l'événement
	}
	else
	{
		//g_print("%i\n", keyval);
	}
	return FALSE;
}


AbyssalLauncherAppWindow* abyssal_launcher_app_window_new(AbyssalLauncherApp* app)
{
	AbyssalLauncherAppWindow* window = g_object_new(ABYSSAL_LAUNCHER_APP_WINDOW_TYPE, "application", app, "datas", app->datas, NULL);
	return window;
}

void abyssal_launcher_app_window_init(AbyssalLauncherAppWindow* window)
{
	gtk_widget_init_template(GTK_WIDGET(window));
	gtk_window_set_resizable(GTK_WINDOW(window), FALSE); // Interdire le redimensionnement

	// Récupération des boutons depuis le fichier UI
	GtkButton *play_button = GTK_BUTTON(gtk_widget_get_template_child(GTK_WIDGET(window), ABYSSAL_LAUNCHER_APP_WINDOW_TYPE, "play_button"));
	GtkButton *options_button = GTK_BUTTON(gtk_widget_get_template_child(GTK_WIDGET(window), ABYSSAL_LAUNCHER_APP_WINDOW_TYPE, "options_button"));
	GtkButton *about_button = GTK_BUTTON(gtk_widget_get_template_child(GTK_WIDGET(window), ABYSSAL_LAUNCHER_APP_WINDOW_TYPE, "about_button"));
	GtkButton *quit_button = GTK_BUTTON(gtk_widget_get_template_child(GTK_WIDGET(window), ABYSSAL_LAUNCHER_APP_WINDOW_TYPE, "quit_button"));

	// Connexion des signaux
	if (!play_button)
		g_warning("Failed to get play_button widget");
	else
	{
		g_signal_connect(play_button, "clicked", G_CALLBACK(on_play_button_clicked), window);
		g_signal_connect(play_button, "notify::has-focus", G_CALLBACK(on_button_focus), NULL);
	}

	if (!options_button)
		g_warning("Failed to get options_button widget");
	else
	{
		g_signal_connect(options_button, "clicked", G_CALLBACK(on_options_button_clicked), window);
		//g_signal_connect(options_button, "notify::has-focus", G_CALLBACK(on_button_focus), NULL);
	}
	if (!about_button)
		g_warning("Failed to get about_button widget");
	else
	{
		g_signal_connect(about_button, "clicked", G_CALLBACK(on_about_button_clicked), window);
		//g_signal_connect(about_button, "notify::has-focus", G_CALLBACK(on_button_focus), NULL);
	}
	if (!quit_button)
		g_warning("Failed to get quit_button widget");
	else
	{
		g_signal_connect(quit_button, "clicked", G_CALLBACK(on_quit_button_clicked), window);
		//g_signal_connect(quit_button, "notify::has-focus", G_CALLBACK(on_button_focus), NULL);
	}

	GtkEventController *controller = gtk_event_controller_key_new();
	g_signal_connect(controller, "key-pressed", G_CALLBACK(on_key_press), window);
	gtk_widget_add_controller(GTK_WIDGET(window), controller);
}

void abyssal_launcher_app_window_class_init(AbyssalLauncherAppWindowClass* class)
{	
	GObjectClass *object_class = G_OBJECT_CLASS (class);
	// Déclare les fonctions set_property et get_property
	object_class->set_property = abyssal_launcher_app_window_set_property;
	object_class->get_property = abyssal_launcher_app_window_get_property;

	obj_properties[PROP_MAIN_DATAS] =	g_param_spec_pointer("datas",	// nom de la propriété
										"Datas",						// nom utilisateur
										"Datas Object",					// description
										G_PARAM_READWRITE);				// propriété accessible en lecture et en écriture

	g_object_class_install_property(object_class, PROP_MAIN_DATAS, obj_properties[PROP_MAIN_DATAS]);
	
	gtk_widget_class_set_template_from_resource(GTK_WIDGET_CLASS(class), "/brutal/launcher/main_window.ui");
	gtk_widget_class_bind_template_child(GTK_WIDGET_CLASS(class), AbyssalLauncherAppWindow, play_button);
	gtk_widget_class_bind_template_child(GTK_WIDGET_CLASS(class), AbyssalLauncherAppWindow, options_button);
	gtk_widget_class_bind_template_child(GTK_WIDGET_CLASS(class), AbyssalLauncherAppWindow, about_button);
	gtk_widget_class_bind_template_child(GTK_WIDGET_CLASS(class), AbyssalLauncherAppWindow, quit_button);
	gtk_widget_class_bind_template_child(GTK_WIDGET_CLASS(class), AbyssalLauncherAppWindow, footer_version_number);
}

void abyssal_launcher_app_window_open(AbyssalLauncherAppWindow* window, GFile* file)
{
	// Modifier le texte du label footer_version_number
	const char *version = window->datas->config.version;
	gtk_label_set_text(GTK_LABEL(window->footer_version_number), version);
	gtk_window_present(GTK_WINDOW(window));
}
