/**
 * @file    graphic_exceptions.h
 * @brief   Exception code macros for the graphic engine subsystem.
 *
 * @details X-macro list expanded by the return-code / exception machinery.
 *          Defines GRAPHICS_INIT_EXCEPTION and GRAPHICS_RENDER_EXCEPTION.
 *
 * @par Français
 *          Macros de codes d'exception pour le sous-système graphique.
 *          Liste en X-macro développée par le mécanisme de codes de retour.
 *          Définit GRAPHICS_INIT_EXCEPTION et GRAPHICS_RENDER_EXCEPTION.
 *
 * @note    Abyssal Engine
 */
#ifndef GRAPHICS_EXCEPTIONS_H
#define GRAPHICS_EXCEPTIONS_H

/**
 * @brief   X-macro rows: graphic init and render failure exceptions.
 *
 * @par Français
 *          Lignes X-macro : exceptions d'échec d'init et de rendu graphique.
 */
#define GRAPHICS_EXCEPTIONS \
	EXCEPTION(GRAPHICS_INIT_EXCEPTION,   "Failed to init the graphic engine") \
	EXCEPTION(GRAPHICS_RENDER_EXCEPTION, "Failed to render surface")

#endif /* GRAPHICS_EXCEPTIONS_H */
