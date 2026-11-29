/* Host check: the radar sweep UV window follows motion_sensor_tick, and the
 * composite radius is 42 or 32. It is not a uniform 0.45 scale of the disc. */
#include "motion_sensor_sweep.h"

#include <math.h>
#include <stdio.h>
#include <stdlib.h>

static int near(float a, float b)
{
	float d = a - b;
	if (d < 0.0f) d = -d;
	return d < 1.0e-4f;
}

static float theta_from_seconds(float seconds)
{
	return halo_ps2_motion_sweep_theta(seconds);
}

int main(void)
{
	static const float seconds[] = { 0.0f, 0.5f, 1.0f, 2.0f, 2.05f, 2.1f, 4.2f };
	unsigned i;
	if (!near(halo_ps2_motion_sweep_radius(1), 42.0f)) return 1;
	if (!near(halo_ps2_motion_sweep_radius(2), 32.0f)) return 2;
	if (!near(halo_ps2_motion_sweep_radius(4), 32.0f)) return 3;
	for (i = 0; i < sizeof(seconds) / sizeof(seconds[0]); i++) {
		float theta = theta_from_seconds(seconds[i]);
		float low, high, half;
		float x0, y0, x1, y1, u0, v0, u1, v1;
		float width;
		/* motion_sensor_tick: fmod(t, 2.1), active while < 2.0375. */
		float sweep_time = seconds[i] - 2.1f * (float)(long)(seconds[i] / 2.1f);
		float expect = sweep_time < 2.0375f ? 1.0f / ((sweep_time + 0.0625f) * 1.1f) : 0.4f;
		if (!near(theta, expect)) {
			fprintf(stderr, "theta %f != %f at t=%f\n", theta, expect, seconds[i]);
			return 4;
		}
		halo_ps2_motion_sweep_uv(theta, &low, &high);
		half = theta * 0.5f;
		if (!near(low, 0.5f - half) || !near(high, 0.5f + half)) return 5;
		if (!near((low + high) * 0.5f, 0.5f)) return 6;
		if (!(high - low > 0.0f) || near(high - low, 0.45f)) return 7;
		if (!halo_ps2_motion_sweep_window(0.0f, 0.0f, 42.0f, low, high,
			&x0, &y0, &x1, &y1, &u0, &v0, &u1, &v1))
			return 8;
		width = x1 - x0;
		/* The visible slice is the [0,1] part of the window, not 0.45 * diameter. */
		if (near(width, 0.45f * 84.0f)) return 9;
		if (u0 < u1 || v0 > v1) return 10;
		if (u0 > 1.0f || u1 < 0.0f || v0 < 0.0f || v1 > 1.0f) return 11;
	}
	/* At the start of the cycle the ring is a small slice of the 42px disc. */
	{
		float theta = halo_ps2_motion_sweep_theta(0.0f);
		float low, high, x0, y0, x1, y1, u0, v0, u1, v1, width;
		halo_ps2_motion_sweep_uv(theta, &low, &high);
		if (!halo_ps2_motion_sweep_window(100.0f, 200.0f, 42.0f, low, high,
			&x0, &y0, &x1, &y1, &u0, &v0, &u1, &v1))
			return 12;
		width = x1 - x0;
		if (!(width < 20.0f)) {
			fprintf(stderr, "start width %f theta %f\n", width, theta);
			return 13;
		}
		if (!near(u0, 1.0f) || !near(u1, 0.0f)) return 14;
	}
	printf("hcu motion sweep tests passed\n");
	return 0;
}
