#ifndef _INC_ABYSSAL_LAUNCHER_CONFIGURATION_WINDOW_H_
#define _INC_ABYSSAL_LAUNCHER_CONFIGURATION_WINDOW_H_

#include <gtk/gtk.h>
#include "abyssal_tools/abyssal_launcher/abyssal_launcher_app.h"
#include "abyssal_tools/abyssal_launcher/abyssal_launcher_app_window.h"

struct _AbyssalLauncherConfigurationWindow
{
	GtkApplicationWindow parent;

	GtkWidget *gpu_selection;
	GtkWidget *locale_selection;
	GtkWidget *debug_checkbox;
	GtkWidget *gpu_calculation_label;
	GtkWidget *gpu_calculation_checkbox;
	GtkWidget *gpu_calculation_checkbox_description;
	GtkWidget *gpu_calculation_checkbox_unavailable_description;
	GtkWidget *default_button;
	GtkWidget *save_button;
	GtkWidget *cancel_button;

	AbyssalDatas* datas;
};

#define ABYSSAL_LAUNCHER_CONFIGURATION_WINDOW_TYPE (abyssal_launcher_configuration_window_get_type())

G_DECLARE_FINAL_TYPE(AbyssalLauncherConfigurationWindow, abyssal_launcher_configuration_window, ABYSSAL_LAUNCHER, CONFIGURATION_WINDOW, GtkApplicationWindow)

AbyssalLauncherConfigurationWindow* abyssal_launcher_configuration_window_new(AbyssalLauncherAppWindow* win);
void abyssal_launcher_configuration_window_open(AbyssalLauncherConfigurationWindow* win, GFile* file);

#endif /* INC_ABYSSAL_LAUNCHER_CONFIGURATION_WINDOW_H_ */
