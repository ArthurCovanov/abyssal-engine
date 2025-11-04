#ifndef _INC_ABYSSAL_LAUNCHER_APP_H_
#define _INC_ABYSSAL_LAUNCHER_APP_H_

#include <gtk/gtk.h>

#include "abyssal_engine/abyssal_engine.h"

struct _AbyssalLauncherApp
{
	GtkApplication parent;

	AbyssalDatas* datas;
};

#define ABYSSAL_LAUNCHER_APP_TYPE (abyssal_launcher_app_get_type())

G_DECLARE_FINAL_TYPE(AbyssalLauncherApp, abyssal_launcher_app, ABYSSAL_LAUNCHER, APP, GtkApplication)

AbyssalLauncherApp* abyssal_launcher_app_new(AbyssalDatas* datas);

#endif /* INC_ABYSSAL_LAUNCHER_APP_H_ */
