/**
 * @file    commons.h
 * @brief   Umbrella header for shared GTK launcher helper utilities.
 *
 * @details Aggregates common tool headers used by the launcher (currently
 *          window centering). Provides `extern "C"` guards for C++ consumers.
 *
 * @par Français
 *          En-tête parapluie des utilitaires GTK partagés du lanceur
 *          (centrage de fenêtre pour l'instant). Garde `extern "C"` pour
 *          les consommateurs C++.
 *
 * @note    Abyssal Engine
 */

#ifndef INC_ABYSSAL_TOOLS_COMMON_H_
#define INC_ABYSSAL_TOOLS_COMMON_H_

/* C++ linkage: keep C symbol names unmangled for mixed C/C++ builds. */
/* Liaison C++ : conserver les noms de symboles C non mangled. */
#ifdef __cplusplus
extern "C"
{
#endif

#include "abyssal/tools/common/center_window.h"

#ifdef __cplusplus
}
#endif

#endif /* INC_ABYSSAL_TOOLS_COMMON_H_ */
