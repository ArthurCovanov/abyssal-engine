/**
 * @file    abyssal_launcher_configuration_window.c
 * @brief   Configuration dialog: GPU, language, debug and GPU calc.
 *
 * @details Implements the modal configuration window. On construction it
 *          fills GPU and locale dropdowns from shared datas, applies
 *          current config, and enables/disables GPU-calculation UI.
 *          Save writes config via `write_config` and sets restart; Escape
 *          or Cancel closes without saving.
 *
 * @par Français
 *          Implémente la fenêtre de configuration modale. À la création
 *          elle remplit GPU/locale depuis les datas, applique la config
 *          courante et active/désactive le calcul GPU. Enregistrer écrit
 *          via `write_config` et pose restart ; Escape/Annuler ferme sans
 *          sauver.
 *
 * @note    Abyssal Engine
 */

#include <gtk/gtk.h>
#include "abyssal/tools/launcher/abyssal_launcher_configuration_window.h"
#include "config.h"

G_DEFINE_TYPE(AbyssalLauncherConfigurationWindow, abyssal_launcher_configuration_window, GTK_TYPE_APPLICATION_WINDOW);

/**
 * @brief   Close the configuration window without saving.
 *
 * @par Français
 *          Ferme la fenêtre de configuration sans enregistrer.
 *
 * @param[in]     button    Cancel button.
 * @param[in,out] user_data Configuration window.
 */
static void on_cancel_button_clicked(GtkButton* button, gpointer user_data)
{
	GtkWindow *window = GTK_WINDOW(user_data);
	gtk_window_close(window);
}

/**
 * @brief   Key handler: Escape cancels the configuration dialog.
 *
 * @par Français
 *          Gestionnaire clavier : Escape annule la configuration.
 *
 * @param[in]     controller Key event controller.
 * @param[in]     keyval     GDK key value.
 * @param[in]     keycode    Hardware keycode.
 * @param[in]     state      Modifier mask.
 * @param[in,out] user_data  Configuration window.
 * @return  TRUE if Escape was handled, else FALSE.
 */
static gboolean on_key_press(GtkEventControllerKey *controller, guint keyval, guint keycode, GdkModifierType state, gpointer user_data)
{
	// Check for Escape / Vérifie si la touche pressée est Échap
	if (keyval == GDK_KEY_Escape)
	{
		//g_print("GDK_KEY_Escape\n");
		// Call cancel path if needed / Appelle une autre fonction si nécessaire
		on_cancel_button_clicked(NULL, user_data);
		return TRUE; // Stop event propagation / Empêche la propagation de l'événement
	}
	else
	{
		//g_print("%i\n", keyval);
	}
	return FALSE;
}

/**
 * @brief   Read UI widgets, write config, set restart and close.
 *
 * @par Français
 *          Lit les widgets UI, écrit la config, pose restart et ferme.
 *
 * @param[in]     button    Save button.
 * @param[in,out] user_data Configuration window.
 */
static void on_save_button_clicked(GtkButton* button, gpointer user_data)
{
	GtkWindow *window = GTK_WINDOW(user_data);

	GtkDropDown *gpu_selection = GTK_DROP_DOWN(gtk_widget_get_template_child(GTK_WIDGET(window), ABYSSAL_LAUNCHER_CONFIGURATION_WINDOW_TYPE, "gpu_selection"));
	GtkStringList *gpu_model = GTK_STRING_LIST(gtk_drop_down_get_model(gpu_selection));
	GtkDropDown *locale_selection = GTK_DROP_DOWN(gtk_widget_get_template_child(GTK_WIDGET(window), ABYSSAL_LAUNCHER_CONFIGURATION_WINDOW_TYPE, "locale_selection"));
	GtkCheckButton *debug_checkbox = GTK_CHECK_BUTTON(gtk_widget_get_template_child(GTK_WIDGET(window), ABYSSAL_LAUNCHER_CONFIGURATION_WINDOW_TYPE, "debug_checkbox"));
	GtkCheckButton *gpu_calculation_checkbox = GTK_CHECK_BUTTON(gtk_widget_get_template_child(GTK_WIDGET(window), ABYSSAL_LAUNCHER_CONFIGURATION_WINDOW_TYPE, "gpu_calculation_checkbox"));

	ABYSSAL_LAUNCHER_CONFIGURATION_WINDOW(window)->datas->config.gpu = (char*) gtk_string_list_get_string(gpu_model, gtk_drop_down_get_selected(gpu_selection));
	ABYSSAL_LAUNCHER_CONFIGURATION_WINDOW(window)->datas->config.lang = ABYSSAL_LAUNCHER_CONFIGURATION_WINDOW(window)->datas->config.langs[gtk_drop_down_get_selected(locale_selection)];
	ABYSSAL_LAUNCHER_CONFIGURATION_WINDOW(window)->datas->config.debug = gtk_check_button_get_active(debug_checkbox);
	ABYSSAL_LAUNCHER_CONFIGURATION_WINDOW(window)->datas->config.gpu_calculation = gtk_check_button_get_active(gpu_calculation_checkbox);

	write_config(ABYSSAL_LAUNCHER_CONFIGURATION_WINDOW(window)->datas->main_datas.config_ini, &(ABYSSAL_LAUNCHER_CONFIGURATION_WINDOW(window)->datas->config));
	ABYSSAL_LAUNCHER_CONFIGURATION_WINDOW(window)->datas->main_datas.restart = 1;

	gtk_window_close(window);
}

/**
 * @brief   Find the index of @p value in a GtkStringList.
 *
 * @par Français
 *          Trouve l'index de @p value dans une GtkStringList.
 *
 * @param[in] string_list  List model to search.
 * @param[in] value        String to look up.
 * @return  Zero-based index, or -1 if not found.
 */
int find_gtk_string_list_index(GtkStringList *string_list, const char *value)
	{
	// Get number of items in the GtkStringList
	// Obtenir le nombre d'éléments dans la GtkStringList
	guint n_items = g_list_model_get_n_items(G_LIST_MODEL(string_list));

	// Walk each item / Parcourir chaque élément
	for (guint i = 0; i < n_items; i++)
	{
		// Get item at index i / Obtenir l'élément à l'index i
		GObject *item = g_list_model_get_item(G_LIST_MODEL(string_list), i);
		const char *item_str = gtk_string_object_get_string(GTK_STRING_OBJECT(item));

		// Match against the searched value
		// Vérifier si l'élément correspond à la valeur recherchée
		if (g_strcmp0(item_str, value) == 0)
		{
			g_object_unref(item);  // Release item ref / Libérer la référence de l'élément obtenu
			return i;  // Return matching index / Retourner l'index de l'élément correspondant
		}

		g_object_unref(item);  // Release after compare / Libérer la référence de l'élément après comparaison
	}

	// No match / Si aucun élément ne correspond, retourner -1
	return -1;
}

/**
 * @brief   Build configuration UI from current datas and make it modal.
 *
 * @par Français
 *          Construit l'UI de config depuis les datas et la rend modale.
 *
 * @param[in] win  Parent main launcher window.
 * @return  New AbyssalLauncherConfigurationWindow.
 *
 * @see abyssal_launcher_configuration_window_new (header)
 *
 * @warning Locale dropdown model uses `locale_langs` while the selected
 *          index is resolved against `config.langs` / `config.lang`.
 * @warning Le modèle locale utilise `locale_langs` alors que l'index est
 *          résolu sur `config.langs` / `config.lang`.
 */
AbyssalLauncherConfigurationWindow* abyssal_launcher_configuration_window_new(AbyssalLauncherAppWindow* win)
{
	AbyssalLauncherConfigurationWindow* window = g_object_new(ABYSSAL_LAUNCHER_CONFIGURATION_WINDOW_TYPE, "application", gtk_window_get_application(GTK_WINDOW(win)), NULL);

	GtkDropDown *gpu_selection = GTK_DROP_DOWN(gtk_widget_get_template_child(GTK_WIDGET(window), ABYSSAL_LAUNCHER_CONFIGURATION_WINDOW_TYPE, "gpu_selection"));
	GtkDropDown *locale_selection = GTK_DROP_DOWN(gtk_widget_get_template_child(GTK_WIDGET(window), ABYSSAL_LAUNCHER_CONFIGURATION_WINDOW_TYPE, "locale_selection"));
	GtkCheckButton *debug_checkbox = GTK_CHECK_BUTTON(gtk_widget_get_template_child(GTK_WIDGET(window), ABYSSAL_LAUNCHER_CONFIGURATION_WINDOW_TYPE, "debug_checkbox"));
	GtkLabel *gpu_calculation_label = GTK_LABEL(gtk_widget_get_template_child(GTK_WIDGET(window), ABYSSAL_LAUNCHER_CONFIGURATION_WINDOW_TYPE, "gpu_calculation_label"));
	GtkCheckButton *gpu_calculation_checkbox = GTK_CHECK_BUTTON(gtk_widget_get_template_child(GTK_WIDGET(window), ABYSSAL_LAUNCHER_CONFIGURATION_WINDOW_TYPE, "gpu_calculation_checkbox"));
	GtkLabel *gpu_calculation_checkbox_description = GTK_LABEL(gtk_widget_get_template_child(GTK_WIDGET(window), ABYSSAL_LAUNCHER_CONFIGURATION_WINDOW_TYPE, "gpu_calculation_checkbox_description"));
	GtkLabel *gpu_calculation_checkbox_unavailable_description = GTK_LABEL(gtk_widget_get_template_child(GTK_WIDGET(window), ABYSSAL_LAUNCHER_CONFIGURATION_WINDOW_TYPE, "gpu_calculation_checkbox_unavailable_description"));

	window->datas = win->datas;

	// Build GtkStringList of GPU options
	// Créer un GtkStringList avec les options
	GtkStringList *string_list = gtk_string_list_new((const char * const *) win->datas->main_datas.vulkanDatas.physicalDevicesNames);
	//GtkStringList *string_list = gtk_string_list_new((const char * const *) gpu_options);

	// Replace dropdown model with the new list
	// Remplacer le modèle du GtkDropDown par le nouveau GtkStringList
	gtk_drop_down_set_model(gpu_selection, G_LIST_MODEL(string_list));
	int index = find_gtk_string_list_index(string_list, window->datas->config.gpu);
	index = (index < 0) ? 0 : index;
	gtk_drop_down_set_selected(gpu_selection, index);

	// Drop local ref (dropdown owns the model)
	// Nettoyer après utilisation (le GtkDropDown prend la responsabilité de string_list)
	g_object_unref(string_list);

	// Build list from language codes to resolve selected index
	// Créer un GtkStringList avec les options
	string_list = gtk_string_list_new((const char * const *) win->datas->config.langs);
	//GtkStringList *string_list = gtk_string_list_new((const char * const *) gpu_options);

	// Resolve current language index
	// Remplacer le modèle du GtkDropDown par le nouveau GtkStringList
	index = find_gtk_string_list_index(string_list, win->datas->config.lang);
	index = (index < 0) ? 0 : index;
	g_object_unref(string_list);

	string_list = gtk_string_list_new((const char * const *) win->datas->config.locale_langs);

	// Install locale display names and selected index
	// Remplacer le modèle du GtkDropDown par le nouveau GtkStringList
	gtk_drop_down_set_model(locale_selection, G_LIST_MODEL(string_list));
	gtk_drop_down_set_selected(locale_selection, index);

	// Drop local ref (dropdown owns the model)
	// Nettoyer après utilisation (le GtkDropDown prend la responsabilité de string_list)
	g_object_unref(string_list);



	if(window->datas->config.debug)
		gtk_check_button_set_active(debug_checkbox, 1);

	if(window->datas->config.gpu_calculation)
		gtk_check_button_set_active(gpu_calculation_checkbox, 1);

	if(1 > window->datas->config.available_gpu_calculation)
	{
		gtk_widget_add_css_class(GTK_WIDGET(gpu_calculation_label), "disabled");
		gtk_widget_set_sensitive(GTK_WIDGET(gpu_calculation_checkbox), FALSE);
		gtk_widget_set_visible(GTK_WIDGET(gpu_calculation_checkbox_description), FALSE);
		gtk_widget_set_visible(GTK_WIDGET(gpu_calculation_checkbox_unavailable_description), TRUE);
	}
	else
	{
		gtk_widget_set_sensitive(GTK_WIDGET(gpu_calculation_checkbox), TRUE);
		gtk_widget_set_visible(GTK_WIDGET(gpu_calculation_checkbox_description), TRUE);
		gtk_widget_set_visible(GTK_WIDGET(gpu_calculation_checkbox_unavailable_description), FALSE);
	}

	// Set main window as parent of the configuration window
	// Définir la fenêtre principale (app) comme parent de la fenêtre de configuration
	gtk_window_set_transient_for(GTK_WINDOW(window), GTK_WINDOW(win));

	// Make modal to block the main window
	// Rendre la fenêtre modale pour bloquer la fenêtre principale
	gtk_window_set_modal(GTK_WINDOW(window), TRUE);

	return window;
}

/**
 * @brief   Init template, disable resize, wire save/cancel and Escape.
 *
 * @par Français
 *          Init template, interdit le resize, branche save/cancel et Escape.
 *
 * @param[in,out] window  Configuration window instance.
 */
static void abyssal_launcher_configuration_window_init(AbyssalLauncherConfigurationWindow* window)
{
	gtk_widget_init_template(GTK_WIDGET(window));
	gtk_window_set_resizable(GTK_WINDOW(window), FALSE); // Disallow resizing / Interdire le redimensionnement

	GtkButton *save_button = GTK_BUTTON(gtk_widget_get_template_child(GTK_WIDGET(window), ABYSSAL_LAUNCHER_CONFIGURATION_WINDOW_TYPE, "save_button"));
	GtkButton *cancel_button = GTK_BUTTON(gtk_widget_get_template_child(GTK_WIDGET(window), ABYSSAL_LAUNCHER_CONFIGURATION_WINDOW_TYPE, "cancel_button"));
	//GtkCheckButton *debug_checkbox = GTK_CHECK_BUTTON(gtk_widget_get_template_child(GTK_WIDGET(window), ABYSSAL_LAUNCHER_CONFIGURATION_WINDOW_TYPE, "debug_checkbox"));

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
}

/**
 * @brief   Class init: bind configuration UI resource and template children.
 *
 * @par Français
 *          Class init : lie la ressource UI et les enfants de template.
 *
 * @param[in,out] class  Configuration window class.
 */
static void abyssal_launcher_configuration_window_class_init(AbyssalLauncherConfigurationWindowClass* class)
{
	gtk_widget_class_set_template_from_resource(GTK_WIDGET_CLASS(class), "/brutal/launcher/configuration_window.ui");
	gtk_widget_class_bind_template_child(GTK_WIDGET_CLASS(class), AbyssalLauncherConfigurationWindow, gpu_selection);
	gtk_widget_class_bind_template_child(GTK_WIDGET_CLASS(class), AbyssalLauncherConfigurationWindow, locale_selection);
	gtk_widget_class_bind_template_child(GTK_WIDGET_CLASS(class), AbyssalLauncherConfigurationWindow, debug_checkbox);
	gtk_widget_class_bind_template_child(GTK_WIDGET_CLASS(class), AbyssalLauncherConfigurationWindow, gpu_calculation_label);
	gtk_widget_class_bind_template_child(GTK_WIDGET_CLASS(class), AbyssalLauncherConfigurationWindow, gpu_calculation_checkbox);
	gtk_widget_class_bind_template_child(GTK_WIDGET_CLASS(class), AbyssalLauncherConfigurationWindow, gpu_calculation_checkbox_description);
	gtk_widget_class_bind_template_child(GTK_WIDGET_CLASS(class), AbyssalLauncherConfigurationWindow, gpu_calculation_checkbox_unavailable_description);
	//gtk_widget_class_bind_template_child(GTK_WIDGET_CLASS(class), AbyssalLauncherConfigurationWindow, default_button);
	gtk_widget_class_bind_template_child(GTK_WIDGET_CLASS(class), AbyssalLauncherConfigurationWindow, save_button);
	gtk_widget_class_bind_template_child(GTK_WIDGET_CLASS(class), AbyssalLauncherConfigurationWindow, cancel_button);
}

/**
 * @brief   Present the configuration window.
 *
 * @par Français
 *          Affiche la fenêtre de configuration.
 *
 * @param[in,out] window  Configuration window.
 * @param[in]     file    Optional file (unused).
 *
 * @see abyssal_launcher_configuration_window_open (header)
 */
void abyssal_launcher_configuration_window_open(AbyssalLauncherConfigurationWindow* window, GFile* file)
{
	gtk_window_present(GTK_WINDOW(window));
}
