# Modules — organisation de `platform/glfw`

Chaque entrée indique le rôle, les dépendances internes et les dépendances externes. Le moteur `engine/` est une dépendance externe (limite d'interface) pour tous les modules.

| Répertoire | Fichiers principaux | Rôle | Dépendances internes | Dépendances externes |
|------------|---------------------|------|----------------------|----------------------|
| `src/api/` | `platform_glfw.{h,c}` | Contrat public du runtime PC | `engine/` (types `engine.h`) | aucune |
| `src/runtime/` | `glfw_main.c` | `abyssal_platform_glfw_run_app`, boucle, teardown | `src/*`, `engine/` | GLFW |
| `src/window/` | `glfw_window.{h,c}`, `glfw_surface.{h,c}` | Fenêtre, surface WSI (callback hôte) | `src/config/` | GLFW, Vulkan |
| `src/input/` | `glfw_input.{h,c}` | Callbacks GLFW → anneau d'événements (ring à capacité fixe, pas d'allocation) + gamepads | `src/` | GLFW |
| `src/config/` | `config.{h,c}`, `cli.{h,c}` | INI + CLI (priorité défauts < INI < CLI) | aucune | inih |
| `src/resources/` | `file_loader.c` | Lecture de fichiers entiers (SPIR-V, données app) — `malloc` aligné `uint32_t` | aucune | aucune |
| `demo/` | `main.c`, `triangle_scene.{c,h}`, `shaders/*` | Démonstration triangle tournant (une scène via callbacks) | `src/api/` | shaders `.spv` générés |
| `tst/` | `010…052_test_*.c`, `smoke_pc.sh` | Tests CLI/config, input, GPU pipelines/lifecycle/buffers/memory/textures/passes | `src/`, `engine/` | GLFW, Vulkan, shaders `.spv` |

## Flux de données typique (mode engine-driven)

```
main() → abyssal_platform_glfw_run_app()
   → cli_parse + options plateforme (--max-frames, --windowed, --stats, …)
   → chdir <game>/ (parent de bin/)
   → abyssal_platform_glfw_load_settings()  (défauts < etc/config.ini < CLI)
   → abyssal_platform_glfw_init()           (fenêtre, callbacks, SURFACE_CREATED)
   → abyssal_platform_glfw_fill_host()      (thread_id, extensions, surface callback)
   → abyssal_engine_create()  ← app.init crée les pipelines (load_shaders + create_graphics_pipeline)
   → abyssal_platform_glfw_run()
        poll_events → abyssal_engine_frame(now_ns)
        (update par pas fixe, render quand la frame n'est pas ignorée)
   → abyssal_engine_destroy()  ← app.shutdown
   → abyssal_platform_glfw_shutdown()
```

## Fichiers générés (à ne pas committer)

- `res/shaders/*.spv` : compilés depuis `demo/shaders/*.{vert,frag}` par `glslangValidator` (gitignoré)
- `bin/main.exe` : exécutable démo
- `lib/libabyssal_platform_glfw.a` : bibliothèque statique
- `lib/pkgconfig/abyssal_platform_glfw.pc` : fichier pkg-config
- `obj/*.o`, `bld/` : intermédiaires de build

## Source

- `src/api/platform_glfw.h`
- `graph.md` (dépendances internes de ce dossier uniquement)
- `CMakeLists.txt` / `Makefile` (cibles et sources)
