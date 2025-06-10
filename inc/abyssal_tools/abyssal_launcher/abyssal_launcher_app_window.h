#ifndef _INC_BRUTAL_LAUNCHER_APP_WINDOW_H_
#define _INC_BRUTAL_LAUNCHER_APP_WINDOW_H_

#include <gtk/gtk.h>

#include "abyssal_tools/abyssal_launcher/abyssal_launcher_app.h"

struct _BrutalLauncherAppWindow
{
	GtkApplicationWindow parent;

	GtkWidget *play_button;
	GtkWidget *options_button;
	GtkWidget *about_button;
	GtkWidget *quit_button;

	GtkWidget *footer_version_number;

	AbyssalDatas* datas;
};

#define BRUTAL_LAUNCHER_APP_WINDOW_TYPE (abyssal_launcher_app_window_get_type())

G_DECLARE_FINAL_TYPE(BrutalLauncherAppWindow, abyssal_launcher_app_window, BRUTAL_LAUNCHER, APP_WINDOW, GtkApplicationWindow)

BrutalLauncherAppWindow* abyssal_launcher_app_window_new(BrutalLauncherApp* app);
void abyssal_launcher_app_window_open(BrutalLauncherAppWindow* win, GFile* file);

#endif /* INC_BRUTAL_LAUNCHER_APP_WINDOW_H_ */
