/**
 * @file    android_stdio.h
 * @brief   Forward the process stdout/stderr to logcat (diagnostics only).
 *
 * @details Android discards stdout/stderr of an app process. The engine
 *          renderer prints its Vulkan diagnostics with printf (the errors also
 *          go through host.log), so the Android runtime can redirect both
 *          streams into a pipe read by ONE platform thread that writes each
 *          line to logcat (tag "AbyssalStdout"). The thread never calls the
 *          engine; the frame thread stays the only engine thread. Built when
 *          ABYSSAL_ANDROID_STDIO_TO_LOGCAT is defined (Debug builds by default,
 *          see CMakeLists.txt); otherwise android_stdio_redirect is a no-op.
 *
 * @par Français
 *          Redirige stdout/stderr vers logcat (diagnostic, un thread de
 *          plateforme qui ne touche jamais au moteur).
 *
 * @note    Abyssal Engine
 */

#ifndef _INC_ANDROID_STDIO_H_
#define _INC_ANDROID_STDIO_H_

#ifdef __cplusplus
extern "C"
{
#endif

/** Start the redirection once per process (later calls do nothing). 0 = ok or disabled. */
int android_stdio_redirect(void);

#ifdef __cplusplus
}
#endif

#endif /* _INC_ANDROID_STDIO_H_ */
