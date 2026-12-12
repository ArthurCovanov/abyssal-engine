# 05 — Boucle de frames

Détenue par la plateforme (`android_main`) :

1. `ALooper_pollOnce` jusqu'à ce que la file soit vide (timeout 0 quand repris avec une fenêtre et un moteur, bloquant `-1` sinon, donc une app en pause ne tourne pas à vide) ;
2. Les entrées GameActivity bufferisées → `android_input.c` → lot de jusqu'à 256 `abyssal_engine_event` ;
3. vérification de la taille de la fenêtre ;
4. `abyssal_engine_frame(engine, now_ns, events, count, &stats)` avec `now_ns` de `clock_gettime(CLOCK_MONOTONIC)`. À l'intérieur de l'appel, le moteur exécute l'`update` de l'app par step fixe, acquiert l'image, exécute le `render` de l'app (passes, commandes) sauf si la frame est sautée, soumet et présente.

Une frame est aussi exécutée alors que l'app est inactive quand des événements de surface sont en attente, donc le moteur les voit rapidement. Une frame échouée (statut différent de `RETURN_SUCCESS`) est journalisée (statut + `abyssal_engine_last_error`) et termine l'activité ; les frames sautées et un échec différé de construction du pipeline (signalé une fois dans `stats.pipeline_failure` avec un statut de frame `RETURN_SUCCESS`) sont journalisés et ne la terminent pas. `host.thread_id` = `gettid()` (vérification de thread de débogage du moteur).