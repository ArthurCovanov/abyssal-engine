#include <gtk/gtk.h>
#include "brutal_launcher/brutal_launcher_app.h"

int main(int argc, char** argv)
{
	return g_application_run(G_APPLICATION(brutal_launcher_app_new()), argc, argv);
}

