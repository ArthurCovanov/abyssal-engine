/**
 * @file    abyssal_launcher_app.c
 * @brief   GTK application class implementation for the Abyssal launcher.
 *
 * @details Defines `AbyssalLauncherApp` GObject type methods: construction
 *          with shared datas, activation (create main window, load CSS,
 *          center and present), and class_init wiring of GApplication
 *          vfuncs. The `open` handler is currently empty.
 *
 * @par Français
 *          Implémente le type GObject `AbyssalLauncherApp` : construction
 *          avec les datas partagées, activation (fenêtre principale, CSS,
 *          centrage et présentation), et class_init des vfuncs
 *          GApplication. Le handler `open` est vide pour l'instant.
 *
 * @note    Abyssal Engine
 */

#include <gtk/gtk.h>
#include "abyssal/tools/launcher/abyssal_launcher_app.h"
#include "abyssal/tools/launcher/abyssal_launcher_app_window.h"
#include "abyssal/tools/common/center_window.h"

G_DEFINE_TYPE(AbyssalLauncherApp, abyssal_launcher_app, GTK_TYPE_APPLICATION);

/**
 * @brief   Construct a new launcher application and attach @p datas.
 *
 * @par Français
 *          Construit une nouvelle application lanceur et y attache @p datas.
 *
 * @param[in] datas  Shared Abyssal datas pointer stored on the app.
 * @return  Newly allocated AbyssalLauncherApp.
 *
 * @see abyssal_launcher_app_new (header)
 */
AbyssalLauncherApp* abyssal_launcher_app_new(AbyssalDatas* datas)
{
	AbyssalLauncherApp *app = g_object_new(ABYSSAL_LAUNCHER_APP_TYPE, "application-id", "org.gtk.exampleapp", "flags", G_APPLICATION_HANDLES_OPEN, NULL);
	app->datas = datas;
	return app;
}

/**
 * @brief   Instance initializer (no extra setup yet).
 *
 * @par Français
 *          Initialiseur d'instance (rien de plus pour l'instant).
 *
 * @param[in,out] app  Application instance being initialized.
 */
void abyssal_launcher_app_init(AbyssalLauncherApp* app)
{
}

/**
 * @brief   Handle GApplication::open (currently a no-op).
 *
 * @par Français
 *          Gère GApplication::open (actuellement no-op).
 *
 * @param[in,out] app     Application receiving the open request.
 * @param[in]     files   Files to open (unused).
 * @param[in]     n_files Number of files (unused).
 * @param[in]     hint    Open hint string (unused).
 */
void abyssal_launcher_app_open(GApplication* app, GFile** files, int n_files, const char* hint)
{
}

/**
 * @brief   Load launcher CSS providers for global and per-window styles.
 *
 * @par Français
 *          Charge les providers CSS globaux et par fenêtre du lanceur.
 */
static void load_css()
{

	// Load and apply CSS / Charger et appliquer le CSS
	GtkCssProvider *css_provider_global = gtk_css_provider_new();
	gtk_css_provider_load_from_path(css_provider_global, "res/css/global.css");
	gtk_style_context_add_provider_for_display(gdk_display_get_default(), GTK_STYLE_PROVIDER(css_provider_global), GTK_STYLE_PROVIDER_PRIORITY_APPLICATION);
	g_object_unref(css_provider_global);

	GtkCssProvider *css_provider_app_window = gtk_css_provider_new();
	gtk_css_provider_load_from_path(css_provider_app_window, "res/css/brutal-launcher-app-window.css");
	gtk_style_context_add_provider_for_display(gdk_display_get_default(), GTK_STYLE_PROVIDER(css_provider_app_window), GTK_STYLE_PROVIDER_PRIORITY_APPLICATION);
	g_object_unref(css_provider_app_window);

	GtkCssProvider *css_provider_config_window = gtk_css_provider_new();
	gtk_css_provider_load_from_path(css_provider_config_window, "res/css/brutal-launcher-config-window.css");
	gtk_style_context_add_provider_for_display(gdk_display_get_default(), GTK_STYLE_PROVIDER(css_provider_config_window), GTK_STYLE_PROVIDER_PRIORITY_APPLICATION);
	g_object_unref(css_provider_config_window);

	GtkCssProvider *css_provider_about_window = gtk_css_provider_new();
	gtk_css_provider_load_from_path(css_provider_about_window, "res/css/brutal-launcher-about-window.css");
	gtk_style_context_add_provider_for_display(gdk_display_get_default(), GTK_STYLE_PROVIDER(css_provider_about_window), GTK_STYLE_PROVIDER_PRIORITY_APPLICATION);
	g_object_unref(css_provider_about_window);
}

/**
 * @brief   On activate: create main window, load CSS, open and center it.
 *
 * @par Français
 *          À l'activation : crée la fenêtre principale, charge le CSS,
 *          l'ouvre et la centre.
 *
 * @param[in,out] app  GApplication being activated.
 */
void abyssal_launcher_app_activate(GApplication* app)
{
	AbyssalLauncherAppWindow* window = abyssal_launcher_app_window_new(ABYSSAL_LAUNCHER_APP(app));

	load_css();

	abyssal_launcher_app_window_open(window, NULL);
	center_window_on_screen(GTK_WINDOW(window));
}

/**
 * @brief   Class initializer: wire activate and open virtual methods.
 *
 * @par Français
 *          Initialiseur de classe : branche les vfuncs activate et open.
 *
 * @param[in,out] class  AbyssalLauncherAppClass being set up.
 */
void abyssal_launcher_app_class_init(AbyssalLauncherAppClass* class)
{
	G_APPLICATION_CLASS(class)->activate = abyssal_launcher_app_activate;
	G_APPLICATION_CLASS(class)->open = abyssal_launcher_app_open;
}
