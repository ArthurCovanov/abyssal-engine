# 09 — Kotlin / `MainActivity`

```kotlin
package abyssal.graphics.mobile.vulkan_engine

import com.google.androidgamesdk.GameActivity

class MainActivity : GameActivity() {
    companion object {
        init {
            System.loadLibrary("abyssal_android")
        }
    }
}
```

## Rôle

Hôte natif mince du runtime (`libabyssal_android.so`, `platform/android/src`). `GameActivity` possède la fenêtre et transmet le cycle de vie, la surface et l'entrée à `android_main` (C, NDK).

- Aucun rendu
- Aucun appel moteur
- Aucune méthode JNI
- Le moteur est appelé uniquement depuis le thread C (`android_main`)

## Namespace / ID

- `namespace = "abyssal.graphics.mobile.vulkan_engine"`
- `applicationId = "abyssal.graphics.mobile.vulkan_engine"`
- Activity de lancement : `.MainActivity`
