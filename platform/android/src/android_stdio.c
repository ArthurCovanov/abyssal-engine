/**
 * @file    android_stdio.c
 * @brief   stdout/stderr -> logcat forwarding thread (see android_stdio.h).
 *
 * @par Français
 *          Thread de recopie stdout/stderr vers logcat.
 *
 * @note    Abyssal Engine
 */

#include "android_stdio.h"

#ifdef ABYSSAL_ANDROID_STDIO_TO_LOGCAT

#include <pthread.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

#include <android/log.h>

#define ANDROID_STDIO_LOG_TAG "AbyssalStdout"

/* No file-scope state: the read end of the pipe travels in the thread
 * argument, and "already redirected" is read back from the process's own
 * stdout (a FIFO once redirected; /dev/null for an Android app otherwise). */

/** Read the pipe (fd in @p arg) and write one logcat entry per line. */
static void* stdio_thread(void* arg)
{
	const int read_fd = (int)(intptr_t)arg;
	char line[1024];
	size_t used = 0;

	for(;;)
	{
		ssize_t got = read(read_fd, line + used, sizeof(line) - 1u - used);
		size_t start = 0;
		size_t i;

		if(0 >= got)
			break;
		used += (size_t)got;
		for(i = 0; i < used; i++)
		{
			if('\n' == line[i])
			{
				line[i] = '\0';
				if(i > start)
					__android_log_write(ANDROID_LOG_INFO, ANDROID_STDIO_LOG_TAG, line + start);
				start = i + 1u;
			}
		}
		if(start < used && 0u == start && used >= sizeof(line) - 1u)
		{
			/* Line longer than the buffer: flush it as is */
			line[used] = '\0';
			__android_log_write(ANDROID_LOG_INFO, ANDROID_STDIO_LOG_TAG, line);
			used = 0;
		}
		else
		{
			memmove(line, line + start, used - start);
			used -= start;
		}
	}
	return NULL;
}

/** True when stdout already feeds a pipe (a previous android_stdio_redirect in this process). */
static int stdio_already_redirected(void)
{
	struct stat st;

	return 0 == fstat(STDOUT_FILENO, &st) && S_ISFIFO(st.st_mode);
}

int android_stdio_redirect(void)
{
	pthread_t thread;
	int stdio_pipe[2] = { -1, -1 };

	if(stdio_already_redirected())
		return 0;
	setvbuf(stdout, NULL, _IOLBF, 0);
	setvbuf(stderr, NULL, _IONBF, 0);
	if(0 != pipe(stdio_pipe))
		return -1;
	dup2(stdio_pipe[1], STDOUT_FILENO);
	dup2(stdio_pipe[1], STDERR_FILENO);
	if(0 != pthread_create(&thread, NULL, stdio_thread, (void*)(intptr_t)stdio_pipe[0]))
		return -1;
	pthread_detach(thread);
	return 0;
}

#else

int android_stdio_redirect(void)
{
	return 0;
}

#endif
