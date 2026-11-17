/**
 * @file    abyssal_launcher_app_window.c
 * @brief   Main launcher window: play, options, about and quit actions.
 *
 * @details Implements `AbyssalLauncherAppWindow` as a templated
 *          GtkApplicationWindow. Buttons set launch/restart flags on
 *          shared datas, open configuration/about modals (dimming the
 *          main window), and Escape maps to quit. Focus on Play can
 *          trigger a sword sound on a detached pthread.
 *
 * @par Français
 *          Implémente `AbyssalLauncherAppWindow` (GtkApplicationWindow
 *          templated). Les boutons posent les drapeaux launch/restart,
 *          ouvrent config/à propos (assombrissement de la principale),
 *          Escape quitte. Le focus Play peut jouer un son d'épée via
 *          pthread détaché.
 *
 * @note    Abyssal Engine
 */

#include <gtk/gtk.h>
#include "abyssal/tools/launcher/abyssal_launcher_app_window.h"
#include "abyssal/tools/launcher/abyssal_launcher_configuration_window.h"
#include "abyssal/tools/launcher/abyssal_launcher_about_window.h"
#include "abyssal/tools/common/center_window.h"

#include <pthread.h>
#include "abyssal_engine/abyssal_engine.h"

G_DEFINE_TYPE(AbyssalLauncherAppWindow, abyssal_launcher_app_window, GTK_TYPE_APPLICATION_WINDOW);


/**
 * @brief   On button focus, play the sword sound in a detached thread.
 *
 * @par Français
 *          Au focus d'un bouton, joue le son d'épée dans un thread détaché.
 *
 * @param[in] widget    Widget that gained or lost focus.
 * @param[in] pspec     GObject property spec for the notify signal.
 * @param[in] user_data Unused.
 */
void on_button_focus(GtkWidget *widget, GParamSpec *pspec, gpointer user_data)
{
	// Check whether the button currently has focus
	// Vérifie si le bouton est actuellement focus
	gboolean has_focus = gtk_widget_has_focus(widget);
	if (has_focus)
	{
		// Use a thread so the UI is not blocked
		// Utilisation d'un thread pour ne pas bloquer l'interface utilisateur
		pthread_t thread;
		pthread_create(&thread, NULL, (void *(*)(void *))playSword, NULL);
		pthread_detach(thread); // Avoid joining the thread / Évite de gérer manuellement la fin du thread
	}
}

/** GObject property ids for the main window / Ids de propriétés GObject. */
enum
{
	PROP_0,
	PROP_MAIN_DATAS,
	N_PROPERTIES
};

static GParamSpec *obj_properties[N_PROPERTIES] = { NULL, };

/**
 * @brief   Handle Play: set launch flag and close the main window.
 *
 * @par Français
 *          Gère Play : pose le drapeau launch et ferme la fenêtre.
 *
 * @param[in]     button    Play button (unused beyond signal).
 * @param[in,out] user_data Main window (AbyssalLauncherAppWindow*).
 */
void on_play_button_clicked(GtkButton *button, gpointer user_data)
{
	GtkWindow *window = GTK_WINDOW(user_data);
	ABYSSAL_LAUNCHER_APP_WINDOW(user_data)->datas->main_datas.launch = 1;
	gtk_window_close(window);
}

/**
 * @brief   Restore main window after a modal closes; quit if restart set.
 *
 * @par Français
 *          Restaure la fenêtre principale après une modale ; quitte si
 *          restart est posé.
 *
 * @param[in]     config_window Destroyed modal (unused).
 * @param[in,out] main_window   Main launcher window.
 */
void reset_main_window(GtkWidget *config_window, gpointer main_window)
{
	// Remove the dimmed CSS class
	// Retirer la classe assombrie
	gtk_widget_remove_css_class(GTK_WIDGET(main_window), "disabled");

	if(ABYSSAL_LAUNCHER_APP_WINDOW(main_window)->datas->main_datas.restart)
		gtk_window_close(GTK_WINDOW(main_window));
}

/**
 * @brief   Open the configuration modal and dim the main window.
 *
 * @par Français
 *          Ouvre la modale de configuration et assombrit la principale.
 *
 * @param[in]     button    Options button.
 * @param[in,out] user_data Main window.
 */
void on_options_button_clicked(GtkButton *button, gpointer user_data)
{
	AbyssalLauncherConfigurationWindow* window = abyssal_launcher_configuration_window_new((AbyssalLauncherAppWindow*)user_data);

	gtk_widget_add_css_class(GTK_WIDGET(user_data), "disabled");
	g_signal_connect(window, "destroy", G_CALLBACK(reset_main_window), GTK_WIDGET(user_data));

	abyssal_launcher_configuration_window_open(window, NULL);
	center_window_on_screen(GTK_WINDOW(window));
}

/**
 * @brief   Open the about modal and dim the main window.
 *
 * @par Français
 *          Ouvre la modale À propos et assombrit la principale.
 *
 * @param[in]     button    About button.
 * @param[in,out] user_data Main window.
 */
void on_about_button_clicked(GtkButton* button, gpointer user_data)
{
	AbyssalLauncherAboutWindow* window = abyssal_launcher_about_window_new((AbyssalLauncherAppWindow*)user_data);

	gtk_widget_add_css_class(GTK_WIDGET(user_data), "disabled");
	g_signal_connect(window, "destroy", G_CALLBACK(reset_main_window), GTK_WIDGET(user_data));

	abyssal_launcher_about_window_open(window, NULL);
	center_window_on_screen(GTK_WINDOW(window));
}

/**
 * @brief   Handle Quit: clear launch flag and close the main window.
 *
 * @par Français
 *          Gère Quitter : efface le drapeau launch et ferme la fenêtre.
 *
 * @param[in]     button    Quit button.
 * @param[in,out] user_data Main window.
 */
void on_quit_button_clicked(GtkButton* button, gpointer user_data)
{
	GtkWindow *window = GTK_WINDOW(user_data);
	ABYSSAL_LAUNCHER_APP_WINDOW(user_data)->datas->main_datas.launch = 0;
	gtk_window_close(window);
}

/**
 * @brief   GObject set_property: store the shared datas pointer.
 *
 * @par Français
 *          GObject set_property : stocke le pointeur datas partagé.
 *
 * @param[in,out] object      Window instance.
 * @param[in]     property_id Property identifier.
 * @param[in]     value       New property value.
 * @param[in]     pspec       Property specification.
 */
void abyssal_launcher_app_window_set_property(GObject* object, guint property_id, const GValue* value, GParamSpec* pspec)
{
	AbyssalLauncherAppWindow *self = ABYSSAL_LAUNCHER_APP_WINDOW(object);

	switch (property_id)
	{
		case PROP_MAIN_DATAS:
			self->datas = g_value_get_pointer(value); // store config_t* in the struct / stocke le config_t* dans la structure
		break;
		default:
			G_OBJECT_WARN_INVALID_PROPERTY_ID(object, property_id, pspec);
		break;
	}
}

/**
 * @brief   GObject get_property: return the shared datas pointer.
 *
 * @par Français
 *          GObject get_property : renvoie le pointeur datas partagé.
 *
 * @param[in]  object      Window instance.
 * @param[in]  property_id Property identifier.
 * @param[out] value       Location for the property value.
 * @param[in]  pspec       Property specification.
 */
void abyssal_launcher_app_window_get_property(GObject* object, guint property_id, GValue* value, GParamSpec* pspec)
{
	AbyssalLauncherAppWindow *self = ABYSSAL_LAUNCHER_APP_WINDOW(object);

	switch (property_id)
	{
		case PROP_MAIN_DATAS:
			g_value_set_pointer(value, self->datas); // return config_t* / renvoie le config_t*
		break;
		default:
			G_OBJECT_WARN_INVALID_PROPERTY_ID(object, property_id, pspec);
		break;
	}
}

/**
 * @brief   Key handler: Escape triggers quit.
 *
 * @par Français
 *          Gestionnaire clavier : Escape déclenche quitter.
 *
 * @param[in]     controller Key event controller.
 * @param[in]     keyval     GDK key value.
 * @param[in]     keycode    Hardware keycode.
 * @param[in]     state      Modifier mask.
 * @param[in,out] user_data  Main window.
 * @return  TRUE if Escape was handled, else FALSE.
 */
static gboolean on_key_press(GtkEventControllerKey *controller, guint keyval, guint keycode, GdkModifierType state, gpointer user_data)
{
	// Check for Escape / Vérifie si la touche pressée est Échap
	if (keyval == GDK_KEY_Escape)
	{
		//g_print("GDK_KEY_Escape\n");
		// Call quit path if needed / Appelle une autre fonction si nécessaire
		on_quit_button_clicked(NULL, user_data);
		return TRUE; // Stop event propagation / Empêche la propagation de l'événement
	}
	else
	{
		//g_print("%i\n", keyval);
	}
	return FALSE;
}


/**
 * @brief   Construct the main window bound to @p app and its datas.
 *
 * @par Français
 *          Construit la fenêtre principale liée à @p app et ses datas.
 *
 * @param[in] app  Owning launcher application.
 * @return  New AbyssalLauncherAppWindow.
 *
 * @see abyssal_launcher_app_window_new (header)
 */
AbyssalLauncherAppWindow* abyssal_launcher_app_window_new(AbyssalLauncherApp* app)
{
	AbyssalLauncherAppWindow* window = g_object_new(ABYSSAL_LAUNCHER_APP_WINDOW_TYPE, "application", app, "datas", app->datas, NULL);
	return window;
}

/**
 * @brief   Init template, disable resize, wire buttons and Escape.
 *
 * @par Français
 *          Init template, interdit le resize, branche boutons et Escape.
 *
 * @param[in,out] window  Window instance being initialized.
 */
void abyssal_launcher_app_window_init(AbyssalLauncherAppWindow* window)
{
	gtk_widget_init_template(GTK_WIDGET(window));
	gtk_window_set_resizable(GTK_WINDOW(window), FALSE); // Disallow resizing / Interdire le redimensionnement

	// Fetch buttons from the UI template
	// Récupération des boutons depuis le fichier UI
	GtkButton *play_button = GTK_BUTTON(gtk_widget_get_template_child(GTK_WIDGET(window), ABYSSAL_LAUNCHER_APP_WINDOW_TYPE, "play_button"));
	GtkButton *options_button = GTK_BUTTON(gtk_widget_get_template_child(GTK_WIDGET(window), ABYSSAL_LAUNCHER_APP_WINDOW_TYPE, "options_button"));
	GtkButton *about_button = GTK_BUTTON(gtk_widget_get_template_child(GTK_WIDGET(window), ABYSSAL_LAUNCHER_APP_WINDOW_TYPE, "about_button"));
	GtkButton *quit_button = GTK_BUTTON(gtk_widget_get_template_child(GTK_WIDGET(window), ABYSSAL_LAUNCHER_APP_WINDOW_TYPE, "quit_button"));

	// Connect signals / Connexion des signaux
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

/**
 * @brief   Class init: properties, UI resource template and child binds.
 *
 * @par Français
 *          Class init : propriétés, template UI ressource et liaisons.
 *
 * @param[in,out] class  Window class being set up.
 */
void abyssal_launcher_app_window_class_init(AbyssalLauncherAppWindowClass* class)
{
	GObjectClass *object_class = G_OBJECT_CLASS (class);
	// Declare set_property and get_property
	// Déclare les fonctions set_property et get_property
	object_class->set_property = abyssal_launcher_app_window_set_property;
	object_class->get_property = abyssal_launcher_app_window_get_property;

	obj_properties[PROP_MAIN_DATAS] =	g_param_spec_pointer("datas",	// property name / nom de la propriété
										"Datas",						// nick / nom utilisateur
										"Datas Object",					// blurb / description
										G_PARAM_READWRITE);				// read/write / lecture et écriture

	g_object_class_install_property(object_class, PROP_MAIN_DATAS, obj_properties[PROP_MAIN_DATAS]);

	gtk_widget_class_set_template_from_resource(GTK_WIDGET_CLASS(class), "/brutal/launcher/main_window.ui");
	gtk_widget_class_bind_template_child(GTK_WIDGET_CLASS(class), AbyssalLauncherAppWindow, play_button);
	gtk_widget_class_bind_template_child(GTK_WIDGET_CLASS(class), AbyssalLauncherAppWindow, options_button);
	gtk_widget_class_bind_template_child(GTK_WIDGET_CLASS(class), AbyssalLauncherAppWindow, about_button);
	gtk_widget_class_bind_template_child(GTK_WIDGET_CLASS(class), AbyssalLauncherAppWindow, quit_button);
	gtk_widget_class_bind_template_child(GTK_WIDGET_CLASS(class), AbyssalLauncherAppWindow, footer_version_number);
}

/**
 * @brief   Set footer version text and present the window.
 *
 * @par Français
 *          Pose le texte de version du footer et présente la fenêtre.
 *
 * @param[in,out] window  Main window to show.
 * @param[in]     file    Optional file (unused).
 *
 * @see abyssal_launcher_app_window_open (header)
 */
void abyssal_launcher_app_window_open(AbyssalLauncherAppWindow* window, GFile* file)
{
	// Update footer_version_number label text
	// Modifier le texte du label footer_version_number
	const char *version = window->datas->config.version;
	gtk_label_set_text(GTK_LABEL(window->footer_version_number), version);
	gtk_window_present(GTK_WINDOW(window));
}
