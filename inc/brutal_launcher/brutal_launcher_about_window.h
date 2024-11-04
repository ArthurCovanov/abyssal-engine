#ifndef _INC_BRUTAL_LAUNCHER_ABOUT_WINDOW_H_
#define _INC_BRUTAL_LAUNCHER_ABOUT_WINDOW_H_

#include <gtk/gtk.h>
#include "brutal_launcher/brutal_launcher_app.h"
#include "brutal_launcher/brutal_launcher_app_window.h"

struct _BrutalLauncherAboutWindow
{
	GtkApplicationWindow parent;

	GtkWidget *ok_button;

	main_datas_t* main_datas;
};

#define BRUTAL_LAUNCHER_ABOUT_WINDOW_TYPE (brutal_launcher_about_window_get_type())

G_DECLARE_FINAL_TYPE(BrutalLauncherAboutWindow, brutal_launcher_about_window, BRUTAL_LAUNCHER, ABOUT_WINDOW, GtkApplicationWindow)

static void on_ok_button_clicked(GtkButton* button, gpointer user_data);
BrutalLauncherAboutWindow* brutal_launcher_about_window_new(BrutalLauncherAppWindow* win);
static void brutal_launcher_about_window_init(BrutalLauncherAboutWindow* win);
static void brutal_launcher_about_window_class_init(BrutalLauncherAboutWindowClass* class);
void brutal_launcher_about_window_open(BrutalLauncherAboutWindow* win, GFile* file);

#endif /* INC_BRUTAL_LAUNCHER_ABOUT_WINDOW_H_ */
