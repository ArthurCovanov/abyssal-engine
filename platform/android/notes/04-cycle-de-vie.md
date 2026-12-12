# 04 — Cycle de vie Android → événements moteur

| Android (`native_app_glue`) | Action runtime / événement moteur |
|-----------------------------|-----------------------------------|
| démarrage de `android_main` | `abyssal_android_app` remplit `config.app` ; `abyssal_engine_create` (CPU uniquement) exécute l'`init` de l'app (shaders lus depuis les assets, `abyssal_engine_create_graphics_pipeline`, tampons shader libérés) |
| `APP_CMD_INIT_WINDOW` | `ABYSSAL_EV_SURFACE_CREATED` avec `ANativeWindow_getWidth/Height` (pixels) |
| `APP_CMD_TERM_WINDOW` | `ABYSSAL_EV_SURFACE_DESTROYED`, délivré par un `abyssal_engine_handle_events` **immédiat** (pas de frame, pas de step) dans le gestionnaire de commande, donc le moteur libère le swapchain et le `VkSurfaceKHR` tandis que l'`ANativeWindow` existe encore |
| `APP_CMD_WINDOW_RESIZED`, `APP_CMD_CONTENT_RECT_CHANGED`, `APP_CMD_CONFIG_CHANGED`, + vérification de taille à chaque itération de boucle | `ABYSSAL_EV_SURFACE_RESIZED` quand la taille de la fenêtre diffère de la dernière taille envoyée |
| `APP_CMD_PAUSE` / `APP_CMD_RESUME` | les frames s'arrêtent / redémarrent ; le moteur n'est **pas** détruit (l'écart de temps est absorbé par le clamp de rattrapage du moteur) |
| touche Retour | `ABYSSAL_EV_QUIT` → `stats.quit_requested` → `GameActivity_finish` |
| `android_main` retourne (`destroyRequested`) | `abyssal_engine_destroy` (exécute le `shutdown` de l'app, puis le moteur libère chaque octet via son allocateur hôte) |

`configChanges` dans le manifeste garde l'activité vivante sur rotation / redimensionnement : ceux-ci arrivent comme des redimensionnements de fenêtre (`SURFACE_RESIZED`) au lieu d'un destroy/recrée complet.