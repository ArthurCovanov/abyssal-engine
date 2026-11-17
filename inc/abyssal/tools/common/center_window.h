/**
 * @file    center_window.h
 * @brief   Center a GTK window on the primary display.
 *
 * @details Declares `center_window_on_screen`, used by the launcher to place
 *          main and modal windows at the screen center. Platform-specific
 *          implementations live in the matching .c file (Win32 / X11).
 *
 * @par Français
 *          Déclare `center_window_on_screen`, utilisée par le lanceur pour
 *          centrer les fenêtres principale et modales. Les implémentations
 *          par plateforme sont dans le .c associé (Win32 / X11).
 *
 * @note    Abyssal Engine
 */

#ifndef _INC_ABYSSAL_TOOL_COMMON_CENTER_WINDOW_H_
#define _INC_ABYSSAL_TOOL_COMMON_CENTER_WINDOW_H_

#include <gtk/gtk.h>

/**
 * @brief   Move @p window to the center of the primary screen.
 *
 * @par Français
 *          Déplace @p window au centre de l'écran principal.
 *
 * @param[in,out] window  GTK window to center / Fenêtre GTK à centrer.
 */
void center_window_on_screen(GtkWindow *window);

#endif /* _INC_ABYSSAL_TOOL_COMMON_CENTER_WINDOW_H_ */
