# Contrat de thread — libabyssal_engine

## Règle

Le **thread engine** est le thread qui appelle `abyssal_engine_create`.

- Toute fonction d'une instance s'exécute sur ce thread, les callbacks de l'app inclus (appelés de l'intérieur de l'appel qui les déclenche).
- Aucune fonction ne verrouille.
- Chaque point d'entrée est tagué par son état autorisé.
- Avec `settings.debug` et `host.thread_id` définis, chaque point d'entrée compare le thread appelant au thread engine et refuse un appel d'un autre thread avec `ENGINE_THREAD_EXCEPTION` (sinon pas de vérification : coût zéro).
- Depuis S3, `abyssal_engine_destroy` est vérifié aussi : appelé d'un autre thread avec la vérification active, il ne libère rien, définit `last_error` à `ENGINE_THREAD_EXCEPTION` et logue une erreur.

## Callbacks host

Les callbacks GLFW tournent dans `glfwPollEvents`, sur le même thread. L'hôte Android remplit `thread_id` avec `gettid`, le PC avec `GetCurrentThreadId` / `pthread_self`.

## Pourquoi une fuite est plus sûre qu'une destruction sous le mauvais thread

`abyssal_engine_destroy` appelé d'un autre thread avec vérification active ne libère rien : une fuite est préférable à une destruction concurrente avec le thread engine.

## Liens

- [[01-architecture]] — couches et frontières
- [[02-fonctionnement-frame]] — machine à états de la frame
- `docs/architecture.md` §7 — threading
- `docs/engine-contract.md` §8.11 — allocateur hôte, thread engine

> **Source** : `docs/architecture.md` (§7), `docs/engine-contract.md` (§8.11, §8.12). Vérifié contre les sources.
