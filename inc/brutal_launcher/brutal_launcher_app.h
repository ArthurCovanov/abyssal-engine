#ifndef _INC_BRUTAL_LAUNCHER_APP_H_
#define _INC_BRUTAL_LAUNCHER_APP_H_

#include <gtk/gtk.h>

#include "main.h"

struct _BrutalLauncherApp
{
	GtkApplication parent;

	main_datas_t* main_datas;
};

#define BRUTAL_LAUNCHER_APP_TYPE (brutal_launcher_app_get_type())

G_DECLARE_FINAL_TYPE(BrutalLauncherApp, brutal_launcher_app, BRUTAL_LAUNCHER, APP, GtkApplication)

static void on_button1_clicked(GtkButton *button, gpointer user_data);
static void on_button2_clicked(GtkButton *button, gpointer user_data);
static void on_quit_button_clicked(GtkButton* button, gpointer user_data);
BrutalLauncherApp* brutal_launcher_app_new(main_datas_t* main_datas);
static void brutal_launcher_app_init(BrutalLauncherApp* app);
static void brutal_launcher_app_class_init(BrutalLauncherAppClass* class);
static void brutal_launcher_app_open(GApplication* app, GFile** files, int n_files, const char* hint);
static void brutal_launcher_app_activate(GApplication* app);

#endif /* INC_BRUTAL_LAUNCHER_APP_H_ */
