package abyssal.graphics.mobile.vulkan_engine

import com.google.androidgamesdk.GameActivity

/**
 * Thin host of the native runtime (libabyssal_android.so, platform/android/src).
 *
 * GameActivity owns the window and forwards lifecycle, surface and input to
 * android_main (C, NDK). No rendering, no engine call and no JNI method here:
 * the engine is driven from C only.
 */
class MainActivity : GameActivity() {
    companion object {
        init {
            System.loadLibrary("abyssal_android")
        }
    }
}
