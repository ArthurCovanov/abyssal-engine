/*
 * Rule 7 negative control (spatial hook TU): split-line nanosleep inside
 * audio_spatial_render must fail the compiled-closure gate. Committed before
 * the real hook lands so the allow-list cannot drift open unnoticed.
 * Not part of the engine library.
 */
extern int nanosleep(const void *, void *);

void audio_spatial_render(void *ctx, float *inout, unsigned frames)
{
	(void)ctx;
	(void)inout;
	(void)frames;
	(void)nanosleep
	(0, 0);
}
