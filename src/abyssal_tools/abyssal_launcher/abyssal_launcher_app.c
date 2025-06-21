#include <gtk/gtk.h>
#include "abyssal_tools/abyssal_launcher/abyssal_launcher_app.h"
#include "abyssal_tools/abyssal_launcher/abyssal_launcher_app_window.h"
#include "abyssal_tools/abyssal_launcher/center_window.h"

G_DEFINE_TYPE(AbyssalLauncherApp, abyssal_launcher_app, GTK_TYPE_APPLICATION);

AbyssalLauncherApp* abyssal_launcher_app_new(AbyssalDatas* datas)
{
	AbyssalLauncherApp *app = g_object_new(ABYSSAL_LAUNCHER_APP_TYPE, "application-id", "org.gtk.exampleapp", "flags", G_APPLICATION_HANDLES_OPEN, NULL);
	app->datas = datas;
	return app;
}

void abyssal_launcher_app_init(AbyssalLauncherApp* app)
{
}

void abyssal_launcher_app_open(GApplication* app, GFile** files, int n_files, const char* hint)
{
}

static void load_css()
{

	// Charger et appliquer le CSS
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

void abyssal_launcher_app_activate(GApplication* app)
{
	AbyssalLauncherAppWindow* window = abyssal_launcher_app_window_new(ABYSSAL_LAUNCHER_APP(app));

	load_css();

	abyssal_launcher_app_window_open(window, NULL);
	center_window_on_screen(GTK_WINDOW(window));
}

void abyssal_launcher_app_class_init(AbyssalLauncherAppClass* class)
{
	G_APPLICATION_CLASS(class)->activate = abyssal_launcher_app_activate;
	G_APPLICATION_CLASS(class)->open = abyssal_launcher_app_open;
}
