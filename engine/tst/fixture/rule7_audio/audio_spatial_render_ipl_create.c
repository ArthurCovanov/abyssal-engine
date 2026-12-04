/*
 * Rule 7 negative control (spatial hook TU): non-Apply ipl* symbols (create /
 * destroy / simulate) must NOT be allow-listed on the render path. Split across
 * lines so a naive single-line grep cannot be the only defence.
 * Not part of the engine library.
 */
int iplBinauralEffectCreate(void *context, void *settings, void **effect);

void audio_spatial_render(void *ctx, float *inout, unsigned frames)
{
	void *effect = 0;

	(void)inout;
	(void)frames;
	(void)iplBinauralEffectCreate
	(ctx, 0, &effect);
}
