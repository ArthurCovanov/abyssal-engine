#include <gtk/gtk.h>
#include "brutal_launcher/brutal_launcher_app.h"
#include "brutal_launcher/brutal_launcher_app_window.h"
#include "brutal_launcher/center_window.h"

G_DEFINE_TYPE(BrutalLauncherApp, brutal_launcher_app, GTK_TYPE_APPLICATION);

BrutalLauncherApp* brutal_launcher_app_new(main_datas_t* main_datas)
{
	BrutalLauncherApp *app = g_object_new(BRUTAL_LAUNCHER_APP_TYPE, "application-id", "org.gtk.exampleapp", "flags", G_APPLICATION_HANDLES_OPEN, NULL);
	app->main_datas = main_datas;
	//printf("BrutalLauncherApp Version: %s\n", app->main_datas->config->version);
	return app;
}

static void brutal_launcher_app_init(BrutalLauncherApp* app)
{
}

static void brutal_launcher_app_class_init(BrutalLauncherAppClass* class)
{
	G_APPLICATION_CLASS(class)->activate = brutal_launcher_app_activate;
	G_APPLICATION_CLASS(class)->open = brutal_launcher_app_open;
}

static void brutal_launcher_app_open(GApplication* app, GFile** files, int n_files, const char* hint)
{
	/*GList* windows;
	BrutalLauncherAppWindow* win;
	int i;

	windows = gtk_application_get_windows(GTK_APPLICATION(app));
	if(windows)
		win = BRUTAL_LAUNCHER_APP_WINDOW(windows->data);
	else
		win = brutal_launcher_app_window_new(BRUTAL_LAUNCHER_APP(app), BRUTAL_LAUNCHER_APP(app)->config);

	for(i = 0; i < n_files; i++)
		brutal_launcher_app_window_open(win, files[i]);

	gtk_window_present(GTK_WINDOW(win));*/
}

static void load_css()
{

	// Charger et appliquer le CSS
	GtkCssProvider *css_provider_global = gtk_css_provider_new();
	gtk_css_provider_load_from_path(css_provider_global, "assets/css/global.css");
	gtk_style_context_add_provider_for_display(gdk_display_get_default(), GTK_STYLE_PROVIDER(css_provider_global), GTK_STYLE_PROVIDER_PRIORITY_APPLICATION);
	g_object_unref(css_provider_global);

	GtkCssProvider *css_provider_app_window = gtk_css_provider_new();
	gtk_css_provider_load_from_path(css_provider_app_window, "assets/css/brutal-launcher-app-window.css");
	gtk_style_context_add_provider_for_display(gdk_display_get_default(), GTK_STYLE_PROVIDER(css_provider_app_window), GTK_STYLE_PROVIDER_PRIORITY_APPLICATION);
	g_object_unref(css_provider_app_window);

	GtkCssProvider *css_provider_config_window = gtk_css_provider_new();
	gtk_css_provider_load_from_path(css_provider_config_window, "assets/css/brutal-launcher-config-window.css");
	gtk_style_context_add_provider_for_display(gdk_display_get_default(), GTK_STYLE_PROVIDER(css_provider_config_window), GTK_STYLE_PROVIDER_PRIORITY_APPLICATION);
	g_object_unref(css_provider_config_window);

	GtkCssProvider *css_provider_about_window = gtk_css_provider_new();
	gtk_css_provider_load_from_path(css_provider_about_window, "assets/css/brutal-launcher-about-window.css");
	gtk_style_context_add_provider_for_display(gdk_display_get_default(), GTK_STYLE_PROVIDER(css_provider_about_window), GTK_STYLE_PROVIDER_PRIORITY_APPLICATION);
	g_object_unref(css_provider_about_window);
}

static void brutal_launcher_app_activate(GApplication* app)
{
	//printf("BRUTAL_LAUNCHER_APP(app)->main_datas->config->version: %s\n", BRUTAL_LAUNCHER_APP(app)->main_datas->config->version);
	BrutalLauncherAppWindow* window = brutal_launcher_app_window_new(BRUTAL_LAUNCHER_APP(app));

	load_css();

	brutal_launcher_app_window_open(window, NULL);
	center_window_on_screen(GTK_WINDOW(window));
}
