# Règles de langage et de codage — libabyssal_engine

## Règle de langage (décision utilisateur, 2026-11-27, DESIGN-0003 A.6)

1. Tout ce qui est dans ce repository est **C** : engine, backend, allocateur, code plateforme (GLFW, Android), outils internes. L'engine est un engine en C.
   - **Exception** : les tests Catch2 restent en C++ (`.cpp`, `engine/tst/000–006`).
   - **Exception documentée** : `engine/tst/032_test_cxx_headers.cpp` est du C++ mais n'est **pas** Catch2 ; il existe seulement pour prouver qu'un consommateur C++ compile et lie contre les en-têtes publics.
2. Les bibliothèques personnelles `libs/c_utils` et `libs/vulkan_utils` sont en C.
3. Les applications, outils de développement et tout ce qui est proche de la couche application s'écrivent en **C++** désormais. Les applications existantes 00/01 restent telles quelles (pas de réécriture ni migration) : la règle régit les travaux neufs.
4. Les en-têtes publics de l'engine (`engine.h`, `core/return_codes.h`, `core/*_exceptions.h`) restent valides en C utilisables depuis C++ : déclarations dans des gardes `#ifdef __cplusplus extern "C" { ... }` (vérifié par le test 032).

Le C++ existant dans la build (`LANGUAGES C CXX`, édition de liens en C++) est laissé en l'état.

## Règles de codage (docs/CONVENTIONS.md §7)

- Pas de `goto`.
- Pas de variables globales mutables.
- Les règles complètes sont dans `docs/CONVENTIONS.md` §7.

## Politique SPIR-V build (docs/CONVENTIONS.md §6)

- Les `.spv` sont générés à la build depuis les sources GLSL (glslangValidator requis).
- Aucun `.spv` n'est committé ni installé sous `share/`.
- Le moteur ne possède aucun chemin de shader ni `resources_dir` : les shaders sont des descriptions en mémoire uniquement (depuis API v4).

## Vérifications automatisées dans engine/

- `tst/check_glfw_free.sh` — `engine/` ne doit contenir aucune référence à GLFW (sources, fichiers de build, archive).
- `tst/check_frame_alloc.sh` — le chemin nominal de la frame ne doit allouer ni host ni GPU.

## Liens

- [[01-architecture]] — couches et frontières
- `docs/CONVENTIONS.md` — conventions complètes
- `engine/tst/check_glfw_free.sh`
- `engine/tst/check_frame_alloc.sh`

> **Source** : `docs/CONVENTIONS.md` (§6, §7), `README.md`. Règle de langage : décision utilisateur 2026-11-27.
