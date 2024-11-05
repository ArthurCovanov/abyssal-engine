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

BrutalLauncherApp* brutal_launcher_app_new(main_datas_t* main_datas);

#endif /* INC_BRUTAL_LAUNCHER_APP_H_ */
