#include <gtk/gtk.h>
#include "brutal_launcher/brutal_launcher_app_window.h"
#include "brutal_launcher/brutal_launcher_configuration_window.h"
#include "brutal_launcher/brutal_launcher_about_window.h"
#include "brutal_launcher/center_window.h"

G_DEFINE_TYPE(BrutalLauncherAppWindow, brutal_launcher_app_window, GTK_TYPE_APPLICATION_WINDOW);

enum
{
	PROP_0,
	PROP_MAIN_DATAS,
	N_PROPERTIES
};

static GParamSpec *obj_properties[N_PROPERTIES] = { NULL, };

static void brutal_launcher_app_window_set_property(GObject* object, guint property_id, const GValue* value, GParamSpec* pspec)
{
	BrutalLauncherAppWindow *self = BRUTAL_LAUNCHER_APP_WINDOW (object);

	switch (property_id)
	{
		case PROP_MAIN_DATAS:
			self->main_datas = g_value_get_pointer(value); // stocke le config_t* dans la structure
		break;
		default:
			G_OBJECT_WARN_INVALID_PROPERTY_ID(object, property_id, pspec);
		break;
	}
}

static void brutal_launcher_app_window_get_property(GObject* object, guint property_id, GValue* value, GParamSpec* pspec)
{
	BrutalLauncherAppWindow *self = BRUTAL_LAUNCHER_APP_WINDOW (object);

	switch (property_id)
	{
		case PROP_MAIN_DATAS:
			g_value_set_pointer(value, self->main_datas); // renvoie le config_t*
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

/*// Callback lorsque la souris entre dans la zone du bouton
static void on_button_mouse_enter(GtkWidget *widget, gpointer user_data)
{
	//g_print("Move Focus\n");
	gtk_widget_grab_focus(widget);  // Donne le focus au bouton lorsque la souris le survole
	gtk_widget_set_can_focus(widget, FALSE);
}*/

#define _(String) gettext(String)
static void on_play_button_clicked(GtkButton *button, gpointer user_data)
{
	GtkWindow *window = GTK_WINDOW(user_data);
	BRUTAL_LAUNCHER_APP_WINDOW(user_data)->main_datas->launch = 1;
	gtk_window_close(window);
}

// Restaurer l'état normal de la fenêtre principale
void reset_main_window(GtkWidget *config_window, gpointer main_window)
{
	// Retirer la classe assombrie
	gtk_widget_remove_css_class(GTK_WIDGET(main_window), "disabled");

	if(BRUTAL_LAUNCHER_APP_WINDOW(main_window)->main_datas->restart)
		gtk_window_close(GTK_WINDOW(main_window));
}

static void on_options_button_clicked(GtkButton *button, gpointer user_data)
{
	BrutalLauncherConfigurationWindow* window = brutal_launcher_configuration_window_new((BrutalLauncherAppWindow*)user_data);
	
    gtk_widget_add_css_class(GTK_WIDGET(user_data), "disabled");
	g_signal_connect(window, "destroy", G_CALLBACK(reset_main_window), GTK_WIDGET(user_data));
	
	brutal_launcher_configuration_window_open(window, NULL);
	center_window_on_screen(GTK_WINDOW(window));
}

static void on_about_button_clicked(GtkButton* button, gpointer user_data)
{
	BrutalLauncherAboutWindow* window = brutal_launcher_about_window_new((BrutalLauncherAppWindow*)user_data);
	
    gtk_widget_add_css_class(GTK_WIDGET(user_data), "disabled");
	g_signal_connect(window, "destroy", G_CALLBACK(reset_main_window), GTK_WIDGET(user_data));
	
	brutal_launcher_about_window_open(window, NULL);
	center_window_on_screen(GTK_WINDOW(window));
}

static void on_quit_button_clicked(GtkButton* button, gpointer user_data)
{
	GtkWindow *window = GTK_WINDOW(user_data);
	gtk_window_close(window);
}

static void
brutal_launcher_app_window_constructed (GObject *object)
{
	printf("CONSTRUCTED\n");
    /*BrutalLauncherAppWindow *window = BRUTAL_LAUNCHER_APP_WINDOW(object);
	printf("BrutalLauncherAppWindow Constructed Version: %s\n", (window->config)->version);

    // Récupération de la version et mise à jour du label
    const char *version = window->config->version;
    gtk_label_set_text(GTK_LABEL(window->footer_version_number), version);

    // Appelle la méthode parente
    G_OBJECT_CLASS(brutal_launcher_app_window_parent_class)->constructed(object);*/
}


BrutalLauncherAppWindow* brutal_launcher_app_window_new(BrutalLauncherApp* app)
{
	BrutalLauncherAppWindow* window = g_object_new(BRUTAL_LAUNCHER_APP_WINDOW_TYPE, "application", app, "main_datas", app->main_datas, NULL);
	/*BrutalLauncherAppWindow* window = g_object_new(BRUTAL_LAUNCHER_APP_WINDOW_TYPE, "application", app, NULL);
	window->main_datas = app->main_datas;*/

	/*printf("BrutalLauncherAppWindow window Version: %s\n", (window->main_datas->config)->version);
    // Modifier le texte du label footer_version_number
    const char *version = window->main_datas->config->version;
    gtk_label_set_text(GTK_LABEL(window->footer_version_number), version);*/
	return window;
}

static void brutal_launcher_app_window_init(BrutalLauncherAppWindow* window)
{
	//printf("brutal_launcher_app_window_init Version: %s\n", window->config->version);
	gtk_widget_init_template(GTK_WIDGET(window));
	gtk_window_set_resizable(GTK_WINDOW(window), FALSE); // Interdire le redimensionnement

    /*const char *version = window->config->version;
    // Modifier le texte du label footer_version_number
    gtk_label_set_text(GTK_LABEL(window->footer_version_number), version);*/

	// Récupération des boutons depuis le fichier UI
	GtkButton *play_button = GTK_BUTTON(gtk_widget_get_template_child(GTK_WIDGET(window), BRUTAL_LAUNCHER_APP_WINDOW_TYPE, "play_button"));
	GtkButton *options_button = GTK_BUTTON(gtk_widget_get_template_child(GTK_WIDGET(window), BRUTAL_LAUNCHER_APP_WINDOW_TYPE, "options_button"));
	GtkButton *about_button = GTK_BUTTON(gtk_widget_get_template_child(GTK_WIDGET(window), BRUTAL_LAUNCHER_APP_WINDOW_TYPE, "about_button"));
	GtkButton *quit_button = GTK_BUTTON(gtk_widget_get_template_child(GTK_WIDGET(window), BRUTAL_LAUNCHER_APP_WINDOW_TYPE, "quit_button"));

	//setlocale(LC_ALL, "en_US");
	/*gtk_button_set_label(play_button, _("Play"));
	gtk_button_set_label(options_button, _("Options"));
	gtk_button_set_label(about_button, _("About"));
	gtk_button_set_label(quit_button, _("Quit"));*/

	/*g_signal_connect(GTK_WIDGET(play_button), "state-flags-changed", G_CALLBACK(on_button_mouse_enter), NULL);
	g_signal_connect(GTK_WIDGET(options_button), "state-flags-changed", G_CALLBACK(on_button_mouse_enter), NULL);
	g_signal_connect(GTK_WIDGET(about_button), "state-flags-changed", G_CALLBACK(on_button_mouse_enter), NULL);
	g_signal_connect(GTK_WIDGET(quit_button), "state-flags-changed", G_CALLBACK(on_button_mouse_enter), NULL);*/

	// Connexion des signaux
	if (!play_button)
		g_warning("Failed to get play_button widget");
	else
		g_signal_connect(play_button, "clicked", G_CALLBACK(on_play_button_clicked), window);

	if (!options_button)
		g_warning("Failed to get options_button widget");
	else
		g_signal_connect(options_button, "clicked", G_CALLBACK(on_options_button_clicked), window);

	if (!about_button)
		g_warning("Failed to get about_button widget");
	else
		g_signal_connect(about_button, "clicked", G_CALLBACK(on_about_button_clicked), window);

	if (!quit_button)
		g_warning("Failed to get quit_button widget");
	else
		g_signal_connect(quit_button, "clicked", G_CALLBACK(on_quit_button_clicked), window);

	GtkEventController *controller = gtk_event_controller_key_new();
	g_signal_connect(controller, "key-pressed", G_CALLBACK(on_key_press), window);
	gtk_widget_add_controller(GTK_WIDGET(window), controller);
}

static void brutal_launcher_app_window_class_init(BrutalLauncherAppWindowClass* class)
{
	
    GObjectClass *object_class = G_OBJECT_CLASS (class);
    // Déclare les fonctions set_property et get_property
    object_class->set_property = brutal_launcher_app_window_set_property;
    object_class->get_property = brutal_launcher_app_window_get_property;

    obj_properties[PROP_MAIN_DATAS] =
        g_param_spec_pointer("main_datas",			// nom de la propriété
                             "Main_Datas",			// nom utilisateur
                             "Main_Datas Object",	// description
                             G_PARAM_READWRITE);	// propriété accessible en lecture et en écriture

    g_object_class_install_property(object_class, PROP_MAIN_DATAS, obj_properties[PROP_MAIN_DATAS]);
	
    //object_class->constructed = brutal_launcher_app_window_constructed;
	
	gtk_widget_class_set_template_from_resource(GTK_WIDGET_CLASS(class), "/brutal/launcher/main_window.ui");
	gtk_widget_class_bind_template_child(GTK_WIDGET_CLASS(class), BrutalLauncherAppWindow, play_button);
	gtk_widget_class_bind_template_child(GTK_WIDGET_CLASS(class), BrutalLauncherAppWindow, options_button);
	gtk_widget_class_bind_template_child(GTK_WIDGET_CLASS(class), BrutalLauncherAppWindow, about_button);
	gtk_widget_class_bind_template_child(GTK_WIDGET_CLASS(class), BrutalLauncherAppWindow, quit_button);
	gtk_widget_class_bind_template_child(GTK_WIDGET_CLASS(class), BrutalLauncherAppWindow, footer_version_number);
}

void brutal_launcher_app_window_open(BrutalLauncherAppWindow* window, GFile* file)
{
	//printf("BrutalLauncherAppWindow window Version: %s\n", (window->main_datas->config)->version);
    // Modifier le texte du label footer_version_number
    const char *version = window->main_datas->config->version;
    gtk_label_set_text(GTK_LABEL(window->footer_version_number), version);
	gtk_window_present(GTK_WINDOW(window));
}
