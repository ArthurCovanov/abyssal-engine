#ifndef _INC_ABYSSAL_LAUNCHER_APP_WINDOW_H_
#define _INC_ABYSSAL_LAUNCHER_APP_WINDOW_H_

#include <gtk/gtk.h>

#include "abyssal_tools/abyssal_launcher/abyssal_launcher_app.h"

struct _AbyssalLauncherAppWindow
{
	GtkApplicationWindow parent;

	GtkWidget *play_button;
	GtkWidget *options_button;
	GtkWidget *about_button;
	GtkWidget *quit_button;

	GtkWidget *footer_version_number;

	AbyssalDatas* datas;
};

#define ABYSSAL_LAUNCHER_APP_WINDOW_TYPE (abyssal_launcher_app_window_get_type())

G_DECLARE_FINAL_TYPE(AbyssalLauncherAppWindow, abyssal_launcher_app_window, ABYSSAL_LAUNCHER, APP_WINDOW, GtkApplicationWindow)

AbyssalLauncherAppWindow* abyssal_launcher_app_window_new(AbyssalLauncherApp* app);
void abyssal_launcher_app_window_open(AbyssalLauncherAppWindow* win, GFile* file);

#endif /* INC_ABYSSAL_LAUNCHER_APP_WINDOW_H_ */
