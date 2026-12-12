/**
 * @file    android_app.h
 * @brief   Contract between the Android bridge and the application (engine
 *          API v10, engine-driven mode, DESIGN-0003 Q11).
 *
 * @details On Android the OS loop belongs to the bridge (android_main, the
 *          GameActivity thread, see android_bridge.c): it plays the role of
 *          abyssal_platform_glfw_run_app on PC. The application is linked
 *          into the same libabyssal_android.so and provides ONE symbol,
 *          abyssal_android_app, that fills its engine callbacks
 *          (abyssal_engine_app: init / update / render / shutdown). The
 *          bridge calls it once, before abyssal_engine_create, on the engine
 *          thread, and passes the result as config.app. Everything the
 *          callbacks need from Android (the APK assets for the shaders) comes
 *          through abyssal_android_context: no global state on either side.
 *          The application allocates its own state (app->user) and releases
 *          it in its shutdown callback (or, when it returns an error, before
 *          returning).
 *
 * @par Français
 *          Contrat entre le bridge Android et l'application (mode piloté par
 *          l'engine) : l'application fournit le symbole abyssal_android_app,
 *          appelé une fois par le bridge avant abyssal_engine_create, qui
 *          remplit ses callbacks ; le contexte donne l'accès aux assets de
 *          l'APK.
 *
 * @note    Abyssal Engine
 */

#ifndef _INC_ANDROID_APP_H_
#define _INC_ANDROID_APP_H_

#include <android/asset_manager.h>

#include "engine.h"

/** What the bridge gives to the application. Valid until abyssal_engine_destroy returns. */
typedef struct abyssal_android_context
{
	AAssetManager* assets;   /**< APK assets (shaders/...), read with android_assets_load_shaders. */
} abyssal_android_context;

/**
 * @brief   Provided by the APPLICATION: fill its engine callbacks.
 *
 * @param[in]  context  Android services for the callbacks (kept by the application if needed).
 * @param[out] app      Callbacks given to the engine as config.app (copied by the engine).
 * @return  RETURN_SUCCESS, or an error status: the bridge then finishes the
 *          activity without creating the engine.
 *
 * @par Français
 *          Fourni par l'APPLICATION : remplit ses callbacks moteur.
 */
abyssal_engine_status abyssal_android_app(const abyssal_android_context* context, abyssal_engine_app* app);

#endif /* _INC_ANDROID_APP_H_ */
