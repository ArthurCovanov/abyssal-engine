# Tests — `tst/`

## Inventaire

| Test | Fichier | Ce qui est couvert | Note |
|------|---------|--------------------|------|
| 010 | `tst/010_test_config_cli.c` | INI + CLI config (priorité défauts < INI < CLI) | Pas de GPU |
| 020 | `tst/020_test_glfw_input.c` | Callbacks / input GLFW | Fenêtre GLFW |
| 030 | `tst/030_test_gpu_pipelines.c` | Pipelines graphiques runtime (fenêtre + Vulkan GPU) | Code 77 si pas de GPU ; negative control |
| 040 | `tst/040_test_gpu_lifecycle.c` | Cycle de vie frame (destruction différée, minimisé, cycle surface, changement de format, teardown) | Code 77 si pas de GPU ; negative control |
| 041 | `tst/041_test_gpu_buffers.c` | Buffers + allocateur GPU (quad indexé instancié, uploads, OOM injecté, destruction en vol, rapport de fuite) | Code 77 si pas de GPU ; negative control |
| 042 | `tst/042_test_gpu_memory_budget.c` | Mode mémoire contrôlé (budgets par catégorie, refus avec détail, budget 1 octet) | Code 77 si pas de GPU |
| 050 | `tst/050_test_gpu_textures.c` | Textures, samplers, binding sets, anneau uniforme transitoire | Code 77 si pas de GPU ; negative control |
| 052 | `tst/052_test_gpu_passes.c` | Cibles de rendu et passes applicatives (S7) | Code 77 si pas de GPU ; negative control |
| smoke | `tst/smoke_pc.sh` | Test d'acceptation PC sur la démo (affichage + GPU) | `make smoke` |

## Règle de skip (code 77)

Les tests GPU retournent le code de sortie **77** quand il n'y a ni fenêtre système, ni GPU, ni shaders, ni couche de validation → considéré comme **skipped**, non comme échec. Dans CMake : `SKIP_RETURN_CODE 77`.

Dans `./build_win.sh gpu_tests` : tests 030, 040, 041, 042, 050.

## Dépendances des tests GPU

Les tests GPU dépendent des shaders démo (`abyssal_glfw_demo_shaders`) : ils s'exécutent à côté des shaders démo et lisent `res/shaders/*.spv`.

## Source

- `tst/`, `CMakeLists.txt`, `Makefile` (blocs `if(EXISTS ... tst/…)`)
- `README.md` §Build
