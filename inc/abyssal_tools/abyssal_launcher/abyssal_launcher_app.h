#ifndef _INC_BRUTAL_LAUNCHER_APP_H_
#define _INC_BRUTAL_LAUNCHER_APP_H_

#include <gtk/gtk.h>

#include "abyssal_engine/abyssal_engine.h"

struct _BrutalLauncherApp
{
	GtkApplication parent;

	AbyssalDatas* datas;
};

#define BRUTAL_LAUNCHER_APP_TYPE (abyssal_launcher_app_get_type())

G_DECLARE_FINAL_TYPE(BrutalLauncherApp, abyssal_launcher_app, BRUTAL_LAUNCHER, APP, GtkApplication)

BrutalLauncherApp* abyssal_launcher_app_new(AbyssalDatas* datas);

#endif /* INC_BRUTAL_LAUNCHER_APP_H_ */
