/* One distortion texel and a fake framebuffer pixel. ISO refraction is 11 and
 * the tint is (215, 214, 233). The shade has no sine term. */
#include "render/camo_shade.h"

#include <stdio.h>

static int near(float a, float b)
{
	float d = a - b;
	if (d < 0.0f) d = -d;
	return d < 1.0e-3f;
}

int main(void)
{
	float dx, dy, er, eg, eb, fr, fg, fb;
	float edge_face, edge_side;
	const int red = 200, green = 40;
	const float screen_r = 10.0f, screen_g = 20.0f, screen_b = 30.0f;
	halo_camo_offset(red, green, HALO_CAMO_REFRACTION, 1.0f, &dx, &dy);
	if (!near(dx, (200.0f - 127.5f) / 127.5f * 11.0f)) return 1;
	if (!near(dy, (40.0f - 127.5f) / 127.5f * 11.0f)) return 2;
	if (!near(HALO_CAMO_TINT_R, 215.0f) || !near(HALO_CAMO_TINT_G, 214.0f) ||
		!near(HALO_CAMO_TINT_B, 233.0f))
		return 3;
	edge_face = halo_camo_edge(0.0f, 0.0f, 1.0f, HALO_CAMO_FALLOFF);
	edge_side = halo_camo_edge(1.0f, 0.0f, 0.0f, HALO_CAMO_FALLOFF);
	if (!near(edge_face, 0.0f) || !near(edge_side, 1.0f)) return 4;
	halo_camo_shade(edge_face, HALO_CAMO_TINT_R, HALO_CAMO_TINT_G, HALO_CAMO_TINT_B,
		screen_r, screen_g, screen_b, &fr, &fg, &fb);
	if (!near(fr, screen_r) || !near(fg, screen_g) || !near(fb, screen_b)) return 5;
	halo_camo_shade(edge_side, HALO_CAMO_TINT_R, HALO_CAMO_TINT_G, HALO_CAMO_TINT_B,
		screen_r, screen_g, screen_b, &er, &eg, &eb);
	if (!near(er, screen_r * (215.0f / 255.0f))) return 6;
	if (!near(eg, screen_g * (214.0f / 255.0f))) return 7;
	if (!near(eb, screen_b * (233.0f / 255.0f))) return 8;
	/* Hyper-stealth endpoints. */
	if (!near(HALO_CAMO_HYPER_REFRACTION, 9.0f) || !near(HALO_CAMO_HYPER_FALLOFF, 9.0f)) return 9;
	printf("hcu camo shade tests passed\n");
	return 0;
}
