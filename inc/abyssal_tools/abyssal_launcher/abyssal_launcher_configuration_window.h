#ifndef _INC_BRUTAL_LAUNCHER_CONFIGURATION_WINDOW_H_
#define _INC_BRUTAL_LAUNCHER_CONFIGURATION_WINDOW_H_

#include <gtk/gtk.h>
#include "abyssal_tools/abyssal_launcher/abyssal_launcher_app.h"
#include "abyssal_tools/abyssal_launcher/abyssal_launcher_app_window.h"

struct _BrutalLauncherConfigurationWindow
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

#define BRUTAL_LAUNCHER_CONFIGURATION_WINDOW_TYPE (abyssal_launcher_configuration_window_get_type())

G_DECLARE_FINAL_TYPE(BrutalLauncherConfigurationWindow, abyssal_launcher_configuration_window, BRUTAL_LAUNCHER, CONFIGURATION_WINDOW, GtkApplicationWindow)

BrutalLauncherConfigurationWindow* abyssal_launcher_configuration_window_new(BrutalLauncherAppWindow* win);
void abyssal_launcher_configuration_window_open(BrutalLauncherConfigurationWindow* win, GFile* file);

#endif /* INC_BRUTAL_LAUNCHER_CONFIGURATION_WINDOW_H_ */
