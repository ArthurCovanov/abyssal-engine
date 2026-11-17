/**
 * @file    abyssal_launcher.h
 * @brief   Umbrella header for the GTK4 Abyssal launcher module.
 *
 * @details Public entry point that re-exports all launcher window and
 *          application headers. Wrap includes in `extern "C"` so C++
 *          translation units can link against the C launcher API without
 *          name mangling.
 *
 * @par Français
 *          En-tête parapluie du module lanceur GTK4 Abyssal. Réexporte les
 *          en-têtes des fenêtres et de l'application. Entoure les includes
 *          d'un `extern "C"` pour le lien C++ sans mangling.
 *
 * @note    Abyssal Engine
 */

#ifndef INC_ABYSSAL_LAUNCHER_H_
#define INC_ABYSSAL_LAUNCHER_H_

/* C++ linkage: keep C symbol names unmangled for mixed C/C++ builds. */
/* Liaison C++ : conserver les noms de symboles C non mangled. */
#ifdef __cplusplus
extern "C"
{
#endif

#include "abyssal/tools/launcher/abyssal_launcher_about_window.h"
#include "abyssal/tools/launcher/abyssal_launcher_app.h"
#include "abyssal/tools/launcher/abyssal_launcher_app_window.h"
#include "abyssal/tools/launcher/abyssal_launcher_configuration_window.h"

#ifdef __cplusplus
}
#endif

#endif /* INC_ABYSSAL_LAUNCHER_H_ */
