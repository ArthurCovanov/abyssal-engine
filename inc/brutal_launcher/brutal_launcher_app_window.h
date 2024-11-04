#ifndef _INC_BRUTAL_LAUNCHER_APP_WINDOW_H_
#define _INC_BRUTAL_LAUNCHER_APP_WINDOW_H_

#include <gtk/gtk.h>

#include "brutal_launcher/brutal_launcher_app.h"
#include "main.h"

struct _BrutalLauncherAppWindow
{
	GtkApplicationWindow parent;

	GtkWidget *play_button;
	GtkWidget *options_button;
	GtkWidget *about_button;
	GtkWidget *quit_button;

	GtkWidget *footer_version_number;

	main_datas_t* main_datas;
};

#define BRUTAL_LAUNCHER_APP_WINDOW_TYPE (brutal_launcher_app_window_get_type())

G_DECLARE_FINAL_TYPE(BrutalLauncherAppWindow, brutal_launcher_app_window, BRUTAL_LAUNCHER, APP_WINDOW, GtkApplicationWindow)

static void brutal_launcher_app_window_constructed (GObject *object);
BrutalLauncherAppWindow* brutal_launcher_app_window_new(BrutalLauncherApp* app);
static void brutal_launcher_app_window_init(BrutalLauncherAppWindow* win);
static void brutal_launcher_app_window_class_init(BrutalLauncherAppWindowClass* class);
void brutal_launcher_app_window_open(BrutalLauncherAppWindow* win, GFile* file);

#endif /* INC_BRUTAL_LAUNCHER_APP_WINDOW_H_ */
