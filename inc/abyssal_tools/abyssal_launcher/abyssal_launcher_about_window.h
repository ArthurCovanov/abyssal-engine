#ifndef _INC_BRUTAL_LAUNCHER_ABOUT_WINDOW_H_
#define _INC_BRUTAL_LAUNCHER_ABOUT_WINDOW_H_

#include <gtk/gtk.h>
#include "abyssal_tools/abyssal_launcher/abyssal_launcher_app.h"
#include "abyssal_tools/abyssal_launcher/abyssal_launcher_app_window.h"

struct _BrutalLauncherAboutWindow
{
	GtkApplicationWindow parent;

	GtkWidget *ok_button;

	AbyssalDatas* datas;
};

#define BRUTAL_LAUNCHER_ABOUT_WINDOW_TYPE (abyssal_launcher_about_window_get_type())

G_DECLARE_FINAL_TYPE(BrutalLauncherAboutWindow, abyssal_launcher_about_window, BRUTAL_LAUNCHER, ABOUT_WINDOW, GtkApplicationWindow)

BrutalLauncherAboutWindow* abyssal_launcher_about_window_new(BrutalLauncherAppWindow* win);
void abyssal_launcher_about_window_open(BrutalLauncherAboutWindow* win, GFile* file);

#endif /* INC_BRUTAL_LAUNCHER_ABOUT_WINDOW_H_ */
