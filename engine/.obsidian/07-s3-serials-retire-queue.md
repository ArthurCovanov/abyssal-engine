# S3 — Numéros de série GPU, file de retrait, slots de frame

## Numéros de série

Une file graphique, `RENDERER_FRAMES_IN_FLIGHT` (2) slots de frame, chacun avec son tampon de commandes, son sémaphore d'acquisition d'image et sa clôture (alloués une fois avec le device ; les sémaphores de fin de rendu restent par image du swapchain). Chaque `frame_begin` ouvre le serial `recording + 1`, rendu ou non. `submitted` = serial du dernier `vkQueueSubmit` réussi ; `slot_serial[slot]` = serial que clôturera la clôture du slot ; `completed` = plus haut serial connu terminé (monoton).

## File de retrait

`destroy_*` invalide le handle (génération + 1) et pousse la ressource avec `serial = recording` (≥ tout submit qui a pu la voir). Le maillon est **intrusif** : il vit dans l'enregistrement de slot de la ressource, alloué avec la ressource, donc une destruction n'alloue jamais et n'échoue jamais par manque de mémoire. Les entrées restent en FIFO = ordre des serials ; un gestionnaire de libération par sorte de ressource (pipelines graphiques, buffers, envois).

Libération :
- à `frame_begin`, après l'attente de la clôture : les entrées dont le serial ≤ `completed`, les plus anciennes d'abord, au plus `retire_per_frame` (64 au démarrage) ;
- après toute attente device pleine : `completed = submitted`, toutes les entrées prêtes libérées d'un coup, sans borne ;
- à `abyssal_engine_destroy` : attente device, puis toute la file, puis le rapport de fuites.

Destruction pendant un enregistrement : autorisée. Si le pipeline détruit est celui lié dans la passe ouverte, il est délié ; les `cmd_push_constants` / `cmd_draw` suivants de la passe échouent avec `GRAPHICS_PIPELINE_HANDLE_EXCEPTION`.

## Attentes device restantes

`vkDeviceWaitIdle` ne sert qu'à :
1. recréation de swapchain (événement de redimensionnement, `OUT_OF_DATE` à l'acquisition, `OUT_OF_DATE` / `SUBOPTIMAL` au présent),
2. perte de surface (`SURFACE_DESTROYED`, `APP_CMD_TERM_WINDOW` d'Android, `VK_ERROR_SURFACE_LOST_KHR`),
3. destruction de l'engine (et recréation du device).

Détruire un pipeline n'attend plus jamais le GPU : il passe par la file de retrait. Chaque device wait est compté (`renderer_idle_count`).

## Liens

- [[01-architecture]] — couches et frontières
- `docs/architecture.md` §5 — mémoire (file de retrait, serials)
- `docs/engine-contract.md` §8.13 — cycle de vie et retrait différé
- `engine/src/resources/core/retire_queue.{h,c}`
- `engine/src/core/frame/frame_serial.{h,c}`

> **Source** : `docs/architecture.md` (§5), `docs/engine-contract.md` (§8.13). Vérifié contre les sources.
