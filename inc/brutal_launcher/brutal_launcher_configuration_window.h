#ifndef _INC_BRUTAL_LAUNCHER_CONFIGURATION_WINDOW_H_
#define _INC_BRUTAL_LAUNCHER_CONFIGURATION_WINDOW_H_

#include <gtk/gtk.h>
#include "brutal_launcher/brutal_launcher_app.h"
#include "brutal_launcher/brutal_launcher_app_window.h"

struct _BrutalLauncherConfigurationWindow
{
	GtkApplicationWindow parent;

	GtkWidget *gpu_selection;
	GtkWidget *locale_selection;
	GtkWidget *debug_checkbox;
	GtkWidget *gpu_calculation_checkbox;
	GtkWidget *default_button;
	GtkWidget *save_button;
	GtkWidget *cancel_button;

	main_datas_t* main_datas;
};

#define BRUTAL_LAUNCHER_CONFIGURATION_WINDOW_TYPE (brutal_launcher_configuration_window_get_type())

G_DECLARE_FINAL_TYPE(BrutalLauncherConfigurationWindow, brutal_launcher_configuration_window, BRUTAL_LAUNCHER, CONFIGURATION_WINDOW, GtkApplicationWindow)

static void on_cancel_button_clicked(GtkButton* button, gpointer user_data);
BrutalLauncherConfigurationWindow* brutal_launcher_configuration_window_new(BrutalLauncherAppWindow* win);
static void brutal_launcher_configuration_window_init(BrutalLauncherConfigurationWindow* win);
static void brutal_launcher_configuration_window_class_init(BrutalLauncherConfigurationWindowClass* class);
void brutal_launcher_configuration_window_open(BrutalLauncherConfigurationWindow* win, GFile* file);

#endif /* INC_BRUTAL_LAUNCHER_CONFIGURATION_WINDOW_H_ */
