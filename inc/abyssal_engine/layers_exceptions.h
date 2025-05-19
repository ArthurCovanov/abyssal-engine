#ifndef _LAYERS_EXCEPTION_H_
#define _LAYERS_EXCEPTION_H_

#define LAYERS_EXCEPTIONS \
	EXCEPTION(CONFIGURATION_LAYER_EXCEPTION,           "Failed to init the configuration layer") \
	EXCEPTION(WINDOW_LAYER_EXCEPTION,                  "Failed to init the window layer") \
	EXCEPTION(WINDOW_LAYER_SURFACE_CREATION_EXCEPTION, "Failed to create the surface in the window layer")

#endif // _LAYERS_EXCEPTION_H_
