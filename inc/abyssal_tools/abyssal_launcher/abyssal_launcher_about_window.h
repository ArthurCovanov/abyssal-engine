#ifndef _INC_ABYSSAL_LAUNCHER_ABOUT_WINDOW_H_
#define _INC_ABYSSAL_LAUNCHER_ABOUT_WINDOW_H_

#include <gtk/gtk.h>
#include "abyssal_tools/abyssal_launcher/abyssal_launcher_app.h"
#include "abyssal_tools/abyssal_launcher/abyssal_launcher_app_window.h"

struct _AbyssalLauncherAboutWindow
{
	GtkApplicationWindow parent;

	GtkWidget *ok_button;

	AbyssalDatas* datas;
};

#define ABYSSAL_LAUNCHER_ABOUT_WINDOW_TYPE (abyssal_launcher_about_window_get_type())

G_DECLARE_FINAL_TYPE(AbyssalLauncherAboutWindow, abyssal_launcher_about_window, ABYSSAL_LAUNCHER, ABOUT_WINDOW, GtkApplicationWindow)

AbyssalLauncherAboutWindow* abyssal_launcher_about_window_new(AbyssalLauncherAppWindow* win);
void abyssal_launcher_about_window_open(AbyssalLauncherAboutWindow* win, GFile* file);

#endif /* INC_ABYSSAL_LAUNCHER_ABOUT_WINDOW_H_ */
