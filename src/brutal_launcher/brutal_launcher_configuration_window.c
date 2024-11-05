#include <gtk/gtk.h>
#include "brutal_launcher/brutal_launcher_configuration_window.h"
#include "brutal_engine.hpp"
#include "config.h"

G_DEFINE_TYPE(BrutalLauncherConfigurationWindow, brutal_launcher_configuration_window, GTK_TYPE_APPLICATION_WINDOW);

static void on_cancel_button_clicked(GtkButton* button, gpointer user_data)
{
	GtkWindow *window = GTK_WINDOW(user_data);
	gtk_window_close(window);
}

static gboolean on_key_press(GtkEventControllerKey *controller, guint keyval, guint keycode, GdkModifierType state, gpointer user_data)
{
	// Vérifie si la touche pressée est Échap
	if (keyval == GDK_KEY_Escape)
	{
		//g_print("GDK_KEY_Escape\n");
		// Appelle une autre fonction si nécessaire
		on_cancel_button_clicked(NULL, user_data);
		return TRUE; // Empêche la propagation de l'événement
	}
	else
	{
		//g_print("%i\n", keyval);
	}
	return FALSE;
}

static void on_save_button_clicked(GtkButton* button, gpointer user_data)
{
	GtkWindow *window = GTK_WINDOW(user_data);

	GtkDropDown *gpu_selection = GTK_DROP_DOWN(gtk_widget_get_template_child(GTK_WIDGET(window), BRUTAL_LAUNCHER_CONFIGURATION_WINDOW_TYPE, "gpu_selection"));
	GtkStringList *gpu_model = GTK_STRING_LIST(gtk_drop_down_get_model(gpu_selection));
	GtkDropDown *locale_selection = GTK_DROP_DOWN(gtk_widget_get_template_child(GTK_WIDGET(window), BRUTAL_LAUNCHER_CONFIGURATION_WINDOW_TYPE, "locale_selection"));
	//GtkStringList *locale_model = GTK_STRING_LIST(gtk_drop_down_get_model(locale_selection));
	GtkCheckButton *debug_checkbox = GTK_CHECK_BUTTON(gtk_widget_get_template_child(GTK_WIDGET(window), BRUTAL_LAUNCHER_CONFIGURATION_WINDOW_TYPE, "debug_checkbox"));
	GtkCheckButton *gpu_calculation_checkbox = GTK_CHECK_BUTTON(gtk_widget_get_template_child(GTK_WIDGET(window), BRUTAL_LAUNCHER_CONFIGURATION_WINDOW_TYPE, "gpu_calculation_checkbox"));

	BRUTAL_LAUNCHER_CONFIGURATION_WINDOW(window)->main_datas->config->gpu = (char*) gtk_string_list_get_string(gpu_model, gtk_drop_down_get_selected(gpu_selection));
	//BRUTAL_LAUNCHER_CONFIGURATION_WINDOW(window)->main_datas->config->lang = locale_dropdown_to_string(gtk_drop_down_get_selected(locale_selection));
	//BRUTAL_LAUNCHER_CONFIGURATION_WINDOW(window)->main_datas->config->lang = (char*) gtk_string_list_get_string(locale_model, gtk_drop_down_get_selected(locale_selection));
	BRUTAL_LAUNCHER_CONFIGURATION_WINDOW(window)->main_datas->config->lang = BRUTAL_LAUNCHER_CONFIGURATION_WINDOW(window)->main_datas->config->langs[gtk_drop_down_get_selected(locale_selection)];
	BRUTAL_LAUNCHER_CONFIGURATION_WINDOW(window)->main_datas->config->debug = gtk_check_button_get_active(debug_checkbox);
	BRUTAL_LAUNCHER_CONFIGURATION_WINDOW(window)->main_datas->config->gpu_calculation = gtk_check_button_get_active(gpu_calculation_checkbox);

	//write_config("etc/config.ini", BRUTAL_LAUNCHER_CONFIGURATION_WINDOW(window)->main_datas->config);
	write_config(BRUTAL_LAUNCHER_CONFIGURATION_WINDOW(window)->main_datas->config_ini, BRUTAL_LAUNCHER_CONFIGURATION_WINDOW(window)->main_datas->config);
	BRUTAL_LAUNCHER_CONFIGURATION_WINDOW(window)->main_datas->restart = 1;
	/*printf("Version: %s\n", BRUTAL_LAUNCHER_CONFIGURATION_WINDOW(window)->main_datas->config->version);
	printf("Lang: %s\n", BRUTAL_LAUNCHER_CONFIGURATION_WINDOW(window)->main_datas->config->lang);
	printf("Debug: %i\n", BRUTAL_LAUNCHER_CONFIGURATION_WINDOW(window)->main_datas->config->debug);
	printf("GPU: %s\n", BRUTAL_LAUNCHER_CONFIGURATION_WINDOW(window)->main_datas->config->gpu);*/

	gtk_window_close(window);
}

int find_gtk_string_list_index(GtkStringList *string_list, const char *value)
	{
	// Obtenir le nombre d'éléments dans la GtkStringList
	guint n_items = g_list_model_get_n_items(G_LIST_MODEL(string_list));

	// Parcourir chaque élément
	for (guint i = 0; i < n_items; i++)
	{
		// Obtenir l'élément à l'index i
		GObject *item = g_list_model_get_item(G_LIST_MODEL(string_list), i);
		const char *item_str = gtk_string_object_get_string(GTK_STRING_OBJECT(item));

		// Vérifier si l'élément correspond à la valeur recherchée
		if (g_strcmp0(item_str, value) == 0)
		{
			g_object_unref(item);  // Libérer la référence de l'élément obtenu
			return i;  // Retourner l'index de l'élément correspondant
		}

		g_object_unref(item);  // Libérer la référence de l'élément après comparaison
	}

	// Si aucun élément ne correspond, retourner -1
	return -1;
}

BrutalLauncherConfigurationWindow* brutal_launcher_configuration_window_new(BrutalLauncherAppWindow* win)
{
	BrutalLauncherConfigurationWindow* window = g_object_new(BRUTAL_LAUNCHER_CONFIGURATION_WINDOW_TYPE, "application", gtk_window_get_application(GTK_WINDOW(win)), NULL);

	GtkDropDown *gpu_selection = GTK_DROP_DOWN(gtk_widget_get_template_child(GTK_WIDGET(window), BRUTAL_LAUNCHER_CONFIGURATION_WINDOW_TYPE, "gpu_selection"));
	GtkDropDown *locale_selection = GTK_DROP_DOWN(gtk_widget_get_template_child(GTK_WIDGET(window), BRUTAL_LAUNCHER_CONFIGURATION_WINDOW_TYPE, "locale_selection"));
	GtkCheckButton *debug_checkbox = GTK_CHECK_BUTTON(gtk_widget_get_template_child(GTK_WIDGET(window), BRUTAL_LAUNCHER_CONFIGURATION_WINDOW_TYPE, "debug_checkbox"));
	GtkCheckButton *gpu_calculation_checkbox = GTK_CHECK_BUTTON(gtk_widget_get_template_child(GTK_WIDGET(window), BRUTAL_LAUNCHER_CONFIGURATION_WINDOW_TYPE, "gpu_calculation_checkbox"));

	window->main_datas = win->main_datas;



	/*const char *gpu_options[] =
	{
		"NVIDIA GTX 1080",
		"AMD Radeon RX 580",
		"Intel(R) Iris(R) Xe Graphics",
		"NVIDIA RTX 3080",
		NULL
	};*/

	// Créer un GtkStringList avec les options
	GtkStringList *string_list = gtk_string_list_new((const char * const *) win->main_datas->vulkanDatas.physicalDevicesNames);
	//GtkStringList *string_list = gtk_string_list_new((const char * const *) gpu_options);

	// Remplacer le modèle du GtkDropDown par le nouveau GtkStringList
	gtk_drop_down_set_model(gpu_selection, G_LIST_MODEL(string_list));
	int index = find_gtk_string_list_index(string_list, window->main_datas->config->gpu);
	index = (index < 0) ? 0 : index;
	gtk_drop_down_set_selected(gpu_selection, index);

	// Nettoyer après utilisation (le GtkDropDown prend la responsabilité de string_list)
	g_object_unref(string_list);

	// Créer un GtkStringList avec les options
	string_list = gtk_string_list_new((const char * const *) win->main_datas->config->langs);
	//GtkStringList *string_list = gtk_string_list_new((const char * const *) gpu_options);

	// Remplacer le modèle du GtkDropDown par le nouveau GtkStringList
	index = find_gtk_string_list_index(string_list, win->main_datas->config->lang);
	index = (index < 0) ? 0 : index;
	g_object_unref(string_list);

	string_list = gtk_string_list_new((const char * const *) win->main_datas->config->locale_langs);
	//GtkStringList *string_list = gtk_string_list_new((const char * const *) gpu_options);

	// Remplacer le modèle du GtkDropDown par le nouveau GtkStringList
	gtk_drop_down_set_model(locale_selection, G_LIST_MODEL(string_list));
	gtk_drop_down_set_selected(locale_selection, index);

	// Nettoyer après utilisation (le GtkDropDown prend la responsabilité de string_list)
	g_object_unref(string_list);



	//gtk_drop_down_set_selected(locale_selection, locale_dropdown_to_position(window->main_datas->config->lang));

	if(window->main_datas->config->debug)
		gtk_check_button_set_active(debug_checkbox, 1);

	if(window->main_datas->config->gpu_calculation)
		gtk_check_button_set_active(gpu_calculation_checkbox, 1);

	// Définir la fenêtre principale (app) comme parent de la fenêtre de configuration
	gtk_window_set_transient_for(GTK_WINDOW(window), GTK_WINDOW(win));

	// Rendre la fenêtre modale pour bloquer la fenêtre principale
	gtk_window_set_modal(GTK_WINDOW(window), TRUE);

	return window;
}

static void brutal_launcher_configuration_window_init(BrutalLauncherConfigurationWindow* window)
{
	gtk_widget_init_template(GTK_WIDGET(window));
	gtk_window_set_resizable(GTK_WINDOW(window), FALSE); // Interdire le redimensionnement

	// Charger et appliquer le CSS
	//GtkCssProvider *css_provider = gtk_css_provider_new();
//	gtk_css_provider_load_from_path(css_provider, "assets/css/brutal_launcher.css");
//	gtk_style_context_add_provider_for_display(gdk_display_get_default(), GTK_STYLE_PROVIDER(css_provider), GTK_STYLE_PROVIDER_PRIORITY_APPLICATION);
//	g_object_unref(css_provider);

	GtkButton *save_button = GTK_BUTTON(gtk_widget_get_template_child(GTK_WIDGET(window), BRUTAL_LAUNCHER_CONFIGURATION_WINDOW_TYPE, "save_button"));
	GtkButton *cancel_button = GTK_BUTTON(gtk_widget_get_template_child(GTK_WIDGET(window), BRUTAL_LAUNCHER_CONFIGURATION_WINDOW_TYPE, "cancel_button"));
	//GtkCheckButton *debug_checkbox = GTK_CHECK_BUTTON(gtk_widget_get_template_child(GTK_WIDGET(window), BRUTAL_LAUNCHER_CONFIGURATION_WINDOW_TYPE, "debug_checkbox"));

	if (!save_button)
		g_warning("Failed to get save_button widget");
	else
		g_signal_connect(save_button, "clicked", G_CALLBACK(on_save_button_clicked), window);

	if (!cancel_button)
		g_warning("Failed to get cancel_button widget");
	else
		g_signal_connect(cancel_button, "clicked", G_CALLBACK(on_cancel_button_clicked), window);

	GtkEventController *controller = gtk_event_controller_key_new();
	g_signal_connect(controller, "key-pressed", G_CALLBACK(on_key_press), window);
	gtk_widget_add_controller(GTK_WIDGET(window), controller);

	// Valeur par défaut souhaitée
    //gtk_drop_down_set_selected(GTK_DROP_DOWN(window->gpu_selection), 1);

/*	GtkDropDown *dropdown = GTK_DROP_DOWN(window->gpu_selection);
	GtkStringList *model = GTK_STRING_LIST(gtk_drop_down_get_model(dropdown));

	// Texte que tu veux sélectionner
	gchar *gpu_to_select = "AMD"; // Change ça pour le texte désiré

	guint i = 0;
	for(i = 0; i < G_MAXUINT; i++)
	{
		const char* value = gtk_string_list_get_string(model, i);
		if(NULL == value)
			break;
		else if(0 == strcmp(gpu_to_select, value))
			gtk_drop_down_set_selected(GTK_DROP_DOWN(window->gpu_selection), i);
	}
	// guint searched = gtk_string_list_find(model, item_to_select); // Only available since GTK-4.18

	dropdown = GTK_DROP_DOWN(window->locale_selection);
	model = GTK_STRING_LIST(gtk_drop_down_get_model(dropdown));

	// Texte que tu veux sélectionner
	gchar *locale_to_select = "AMD"; // Change ça pour le texte désiré

	for(i = 0; i < G_MAXUINT; i++)
	{
		const char* value = gtk_string_list_get_string(model, i);
		printf("locale(%i) : %s\n", i, value);
		if(NULL == value)
			break;
		else if(0 == strcmp(locale_to_select, value))
			gtk_drop_down_set_selected(GTK_DROP_DOWN(window->locale_selection), i);
	}*/
	
	
	/*GtkDropDown *gpu_selection = GTK_DROP_DOWN(gtk_widget_get_template_child(GTK_WIDGET(window), BRUTAL_LAUNCHER_CONFIGURATION_WINDOW_TYPE, "gpu_selection"));


    GtkListItemFactory *new_factory = gtk_signal_list_item_factory_new();
    g_signal_connect(new_factory, "setup", G_CALLBACK(new_setup_list_item), NULL);
	char* vals = {"A", NULL};
    g_signal_connect(new_factory, "bind", G_CALLBACK(new_bind_list_item), &vals);
    g_signal_connect(new_factory, "notify", G_CALLBACK(new_setup_list_item), NULL);
    gtk_drop_down_set_factory(gpu_selection, GTK_LIST_ITEM_FACTORY(new_factory));*/
}

static void brutal_launcher_configuration_window_class_init(BrutalLauncherConfigurationWindowClass* class)
{
	gtk_widget_class_set_template_from_resource(GTK_WIDGET_CLASS(class), "/brutal/launcher/configuration_window.ui");
	gtk_widget_class_bind_template_child(GTK_WIDGET_CLASS(class), BrutalLauncherConfigurationWindow, gpu_selection);
	gtk_widget_class_bind_template_child(GTK_WIDGET_CLASS(class), BrutalLauncherConfigurationWindow, locale_selection);
	gtk_widget_class_bind_template_child(GTK_WIDGET_CLASS(class), BrutalLauncherConfigurationWindow, debug_checkbox);
	gtk_widget_class_bind_template_child(GTK_WIDGET_CLASS(class), BrutalLauncherConfigurationWindow, gpu_calculation_checkbox);
	gtk_widget_class_bind_template_child(GTK_WIDGET_CLASS(class), BrutalLauncherConfigurationWindow, default_button);
	gtk_widget_class_bind_template_child(GTK_WIDGET_CLASS(class), BrutalLauncherConfigurationWindow, save_button);
	gtk_widget_class_bind_template_child(GTK_WIDGET_CLASS(class), BrutalLauncherConfigurationWindow, cancel_button);
}

void brutal_launcher_configuration_window_open(BrutalLauncherConfigurationWindow* window, GFile* file)
{
	gtk_window_present(GTK_WINDOW(window));
}
