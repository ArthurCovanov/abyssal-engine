/*
 * Rule 7 positive control (spatial hook TU): our glue may import memset and
 * ipl*Apply only (Steam Audio apply entry points; library exception like
 * miniaudio). Must PASS the spatial allow-list of check_audio_render.sh.
 * Declares Apply symbols without linking phonon. Not part of the engine library.
 */
#include <string.h>

/* Minimal stand-ins so the fixture compiles without phonon headers. */
typedef struct IPLAudioBuffer_ {
	int dummy;
} IPLAudioBuffer;

int iplBinauralEffectApply(void *effect, void *params, IPLAudioBuffer *in, IPLAudioBuffer *out);
int iplDirectEffectApply(void *effect, void *params, IPLAudioBuffer *in, IPLAudioBuffer *out);

void audio_spatial_render(void *ctx, float *inout, unsigned frames)
{
	IPLAudioBuffer buf;

	(void)inout;
	(void)frames;
	memset(&buf, 0, sizeof(buf));
	(void)iplBinauralEffectApply(ctx, 0, &buf, &buf);
	(void)iplDirectEffectApply(ctx, 0, &buf, &buf);
}
