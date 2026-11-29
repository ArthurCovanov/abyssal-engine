/**
 * @file    layers_exceptions.h
 * @brief   X-macro exception list for window/configuration layers.
 *
 * @details Defines LAYERS_EXCEPTIONS consumed by return_codes.h to extend
 *          AbyssalReturnCode (configuration layer, window layer, surface
 *          creation failures).
 *
 * @par Français
 *          Liste X-macro d'exceptions pour les couches fenêtre/configuration.
 *          LAYERS_EXCEPTIONS est consommé par return_codes.h pour étendre
 *          AbyssalReturnCode.
 *
 * @note    Abyssal Engine
 */

#ifndef _LAYERS_EXCEPTION_H_
#define _LAYERS_EXCEPTION_H_

/** Layer-domain exception enumerators + messages. / Exceptions de couches + messages. */
#define LAYERS_EXCEPTIONS \
	EXCEPTION(CONFIGURATION_LAYER_EXCEPTION,           "Failed to init the configuration layer") \
	EXCEPTION(WINDOW_LAYER_EXCEPTION,                  "Failed to init the window layer") \
	EXCEPTION(WINDOW_LAYER_SURFACE_CREATION_EXCEPTION, "Failed to create the surface in the window layer")

#endif /* _LAYERS_EXCEPTION_H_ */
