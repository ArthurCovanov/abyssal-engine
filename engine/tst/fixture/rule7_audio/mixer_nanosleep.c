/*
 * Rule 7 negative control (mixer): a split-line nanosleep injected into the
 * compiled closure must make check_audio_render.sh fail. Committed fixture so
 * the gate cannot silently drop the self-test.
 * Not part of the engine library.
 */
#include "audio/audio_mixer.c"

extern int nanosleep(const void *, void *);

int injected(void)
{
	return nanosleep
	(0, 0);
}
