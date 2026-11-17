/**
 * @file    center_window.c
 * @brief   Platform-specific helpers to center a GTK window on screen.
 *
 * @details Implements `center_window_on_screen` for Win32 (FindWindow +
 *          SetWindowPos) and Linux/X11 (GDK X11 surface + XMoveWindow).
 *          Other platforms get an empty stub. Used by the launcher when
 *          presenting main and modal windows.
 *
 * @par Français
 *          Implémente `center_window_on_screen` pour Win32 (FindWindow +
 *          SetWindowPos) et Linux/X11 (surface GDK X11 + XMoveWindow).
 *          Stub vide ailleurs. Utilisé par le lanceur à l'affichage des
 *          fenêtres principale et modales.
 *
 * @note    Abyssal Engine
 */

#include <gtk/gtk.h>
#include "abyssal/tools/common/center_window.h"

#ifdef _WIN32

#include <windows.h>

/**
 * @brief   Center @p window on the primary monitor (Win32).
 *
 * @par Français
 *          Centre @p window sur le moniteur principal (Win32).
 *
 * @param[in,out] window  GTK window whose Win32 HWND is moved.
 *
 * @warning Relies on `gtk_window_get_title` + `FindWindow`; fails if the
 *          title is empty, duplicated, or not yet mapped.
 * @warning Depends on FindWindow(title) ; échoue si titre vide, dupliqué
 *          ou fenêtre pas encore mappée.
 */
void center_window_on_screen(GtkWindow *window)
{
	const char *window_title = gtk_window_get_title(window);
	// g_print("Title : %s\n", window_title);
	HWND hwnd = FindWindow(NULL, window_title);

	if (hwnd == NULL)
	{
		g_print("Erreur : Impossible de trouver la fenêtre avec le titre spécifié.\n");
		return;
	}

	RECT rect;
	GetWindowRect(hwnd, &rect);

	int width = rect.right - rect.left;
	int height = rect.bottom - rect.top;

	int screen_width = GetSystemMetrics(SM_CXSCREEN);
	int screen_height = GetSystemMetrics(SM_CYSCREEN);

	int x = (screen_width - width) / 2;
	int y = (screen_height - height) / 2;

	SetWindowPos(hwnd, HWND_TOP, x, y, 0, 0, SWP_NOSIZE | SWP_NOZORDER);
}

#elif defined(__linux__)

#include <X11/Xlib.h>
#include <X11/Xutil.h>
#include <gdk/x11/gdkx.h>

/**
 * @brief   Center @p window on the primary monitor (X11/GDK).
 *
 * @par Français
 *          Centre @p window sur le moniteur principal (X11/GDK).
 *
 * @param[in,out] window  GTK window moved via its X11 window id.
 *
 * @warning X11 only; Wayland surfaces are rejected.
 * @warning X11 uniquement ; les surfaces Wayland sont refusées.
 */
void center_window_on_screen(GtkWindow *window)
{
	// Get the surface associated with the GTK4 window
	// Obtenir la surface associée à la fenêtre GTK4
	GdkSurface *surface = gtk_native_get_surface(GTK_NATIVE(window));

	if (!GDK_IS_X11_SURFACE(surface))
	{
		g_printerr("Cette fonction ne supporte que les systèmes basés sur X11.\n");
		return;
	}

	// Get the associated X11 window id
	// Obtenir l'ID de la fenêtre X11 associée
	Window x11_window = gdk_x11_surface_get_xid(surface);

	// Get display and primary monitor
	// Obtenir l'affichage et l'écran
	GdkDisplay *gdk_display = gdk_surface_get_display(surface);
	GdkMonitor *monitor = gdk_x11_display_get_primary_monitor(gdk_display);

	if (monitor == NULL)
	{
		g_printerr("Aucun moniteur primaire détecté.\n");
		return;
	}

	// Get monitor geometry
	// Obtenir la géométrie de l'écran
	GdkRectangle monitor_geometry;
	gdk_monitor_get_geometry(monitor, &monitor_geometry);

	// Get GTK4 window default size
	// Obtenir la taille de la fenêtre GTK4
	int window_width, window_height;
	gtk_window_get_default_size(window, &window_width, &window_height);

	if (window_width <= 0 || window_height <= 0)
	{
		g_printerr("Dimensions de la fenêtre invalides %i - %i.\n", window_width, window_height);
		return;
	}

	// Compute top-left coordinates to center the window
	// Calculer les coordonnées pour centrer la fenêtre
	int x = monitor_geometry.x + (monitor_geometry.width - window_width) / 2;
	int y = monitor_geometry.y + (monitor_geometry.height - window_height) / 2;

	// Get the native X11 Display
	// Obtenir l'affichage X11
	Display *display = GDK_DISPLAY_XDISPLAY(gdk_display);

	// Move the window and flush the X queue
	// Déplacer la fenêtre
	XMoveWindow(display, x11_window, x, y);
	XFlush(display);  // Force X11 command update / Forcer la mise à jour des commandes X11
}

#else // Sorry nothing. Go fuck yourself I guess :)

/**
 * @brief   No-op stub when the platform is neither Win32 nor Linux/X11.
 *
 * @par Français
 *          Stub no-op si la plateforme n'est ni Win32 ni Linux/X11.
 *
 * @param[in,out] window  Unused / Non utilisé.
 */
void center_window_on_screen(GtkWindow *window) { }

#endif
