# 02 — Build

## Prérequis

- Android SDK avec NDK **27.0.12077973** (pinné `ndkVersion`)
- CMake 3.22.1
- JDK 17+ (le `jbr` d'Android Studio)
- Réseau ou un cache Gradle chaud (AGP 8.10.1, Gradle 8.11.1, `androidx.games:games-activity:1.2.2`)
- `compileSdk` 35, `minSdk` 33, ABIs `arm64-v8a` et `x86_64`
- Le workspace doit contenir `abyssal-engine/`, `libs/vulkan_utils/` et `apps/00_Abyssal_Engine_Demo/src/shaders/`

## Commande

```bash
cd abyssal-engine/platform/android
./gradlew assembleDebug   # APK : app/build/outputs/apk/debug/app-debug.apk
```

### Sur MSYS2

Le script `gradlew` peut ne pas détecter le shell (`uname` = `MSYS_NT`) et échouer avec `ClassNotFoundException: org.gradle.wrapper.GradleWrapperMain`. Lancer le jar du wrapper directement :

```bash
JAVA_HOME="C:/Program Files/Android/Android Studio/jbr" \
"$JAVA_HOME/bin/java" -classpath "$(cygpath -m "$PWD")/gradle/wrapper/gradle-wrapper.jar" \
    org.gradle.wrapper.GradleWrapperMain assembleDebug
```

Android Studio : ouvrir ce répertoire et build/run normalement.

## Propriétés Gradle

| Propriété | Par défaut | Rôle |
|-----------|------------|------|
| `-Pabyssal.workspaceDir=<path>` | `../../..` depuis ce dépôt | Racine du workspace (nécessaire si build depuis un checkout hors du workspace, ex. un git worktree) |
| `-Pabyssal.shaderDir=<path>` | `<workspace>/apps/00_Abyssal_Engine_Demo/src/shaders` | Répertoire GLSL |

## Shaders

L'application possède le code shader ; le moteur possède le pipeline et n'a ni compilateur GLSL ni accès fichier. Politique canonique du workspace (PC `glslangValidator`, `.spv` généré non commité) : voir `abyssal-engine/docs/CONVENTIONS.md` §6 (SPIR-V build policy).

La tâche `compileAbyssalShaders` (`buildSrc/`) lance le NDK `shader-tools/<host>/glslc --target-env=vulkan1.0` sur `triangle.vert` et `base.frag` et enregistre la sortie comme assets générés, packagés comme `assets/shaders/triangle.vert.spv` et `assets/shaders/base.frag.spv`. Rien de généré n'est commité.

L'`init` de l'application démo (`demo/android_demo_app.c`, exécuté dans `abyssal_engine_create`) les liste dans une table (`android_shader_asset` : stage, chemin asset, point d'entrée `main`). `android_assets_load_shaders` lit chacun avec `AAssetManager` (le bridge passe l'`AAssetManager` dans `abyssal_android_context`) dans un `abyssal_engine_shader_desc` et crée le pipeline de l'application avec `abyssal_engine_create_graphics_pipeline` (API moteur v10 : pas de `config.graphics_pipeline`) : une plage de push constant, stage VERTEX, offset 0, 8 octets (`angle`, `aspect` de `triangle.vert`, poussé par le `render` de l'app), aucun jeu de descripteurs, aucune entrée de vertex (`gl_VertexIndex` uniquement), états par défaut (triangle list, fill, culling face arrière, horaire, pas de test de profondeur, pas de blend, 1 échantillon), une attache couleur swapchain. Le moteur copie toute la description, SPIR-V et points d'entrée inclus (les tampons sont libérés juste après) ; `config.allocator` reste à zéro (allocateur hôte par défaut du moteur).

## Test hôte

Test unitaire du mappage d'entrée (PC, MSYS2 UCRT64 gcc, en-têtes NDK via `-idirafter`) :

```bash
export PATH=/c/msys64/ucrt64/bin:$PATH; unset TMPDIR; export TMP=$LOCALAPPDATA/Temp TEMP=$LOCALAPPDATA/Temp
bash tst/run_host_tests.sh   # ABYSSAL_ENGINE_DIR / ANDROID_NDK_HOME surchargent les défauts
```

## Appareil ou émulateur

```bash
adb install -r app/build/outputs/apk/debug/app-debug.apk
adb shell am start -n abyssal.graphics.mobile.vulkan_engine/.MainActivity
adb logcat -s AbyssalAndroid AbyssalEngine AbyssalStdout
```

Log attendu : `engine ... created`, `APP_CMD_INIT_WINDOW -> SURFACE_CREATED WxH`, `first frame rendered`, lignes `stats:` périodiques ; sur Home : `APP_CMD_PAUSE`, `APP_CMD_TERM_WINDOW -> SURFACE_DESTROYED` ; sur Back : `finishing activity (quit requested)`, `engine destroyed`, `android_main: end`.