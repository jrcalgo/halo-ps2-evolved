#include <assert.h>
#include <math.h>
#include <stdio.h>
#include <string.h>

#include "stream/hcu_online_interp.h"

static hcu_link_player_state row(uint32_t unit, float x)
{
	hcu_link_player_state r;
	memset(&r, 0, sizeof r);
	r.unit_id = unit;
	r.alive = 1;
	r.x = x;
	return r;
}

/* A remote strafing at 0.1 wu a tick, tables every 2 ticks (15 Hz) that arrive 0-2 ticks late: the drawn place moves
 * the same distance every tick (no second difference) once the clock has settled. */
static void test_smooth_under_jitter(void)
{
	hcu_online_interp in;
	static const int late[] = {0, 2, 1, 0, 2, 2, 0, 1, 0, 2, 1, 1, 0, 2, 0, 0, 1, 2, 0, 1};
	float drawn[200], x, y, z, yaw, clock_before = -1e9f;
	int tick, n = 0, k;
	hcu_online_interp_reset(&in);
	for (tick = 0; tick < 200; ++tick) {
		/* tables sent at even ticks reach the console `late` ticks after */
		for (k = 0; k < 100; ++k) {
			int sent = k * 2;
			if (sent + late[k % 20] == tick) {
				hcu_link_player_state r = row(7, 0.1f * (float)sent);
				hcu_online_interp_push(&in, (uint32_t)(1000 + sent), &r, 1);
			}
		}
		hcu_online_interp_advance(&in, 1.f);
		assert(in.clock >= clock_before - 0.5f); /* the clock never jumps back more than a pull */
		clock_before = in.clock;
		if (hcu_online_interp_place(&in, 7, &x, &y, &z, &yaw) != HCU_INTERP_NONE) drawn[n++] = x;
	}
	assert(n > 150);
	for (k = 60; k < n; ++k) {
		float second = drawn[k] - 2.f * drawn[k - 1] + drawn[k - 2];
		assert(fabsf(second) < 0.03f); /* the raw tables would jump 0.2 then 0 */
	}
}

/* No table for a while: carried on for at most one tick, then held still. */
static void test_late_then_hold(void)
{
	hcu_online_interp in;
	hcu_link_player_state r;
	float x, y, z, yaw;
	int i, mode = 0;
	hcu_online_interp_reset(&in);
	for (i = 0; i <= 10; i += 2) {
		r = row(3, 0.1f * (float)i);
		hcu_online_interp_push(&in, (uint32_t)i, &r, 1);
		hcu_online_interp_advance(&in, 2.f);
	}
	for (i = 0; i < 10; ++i) {
		hcu_online_interp_advance(&in, 1.f);
		mode = hcu_online_interp_place(&in, 3, &x, &y, &z, &yaw);
		assert(x <= 1.0f + 0.1f * HCU_INTERP_EXTRAPOLATE + 1e-4f); /* newest place 1.0, one tick of carry at most */
	}
	assert(mode == HCU_INTERP_AHEAD || mode == HCU_INTERP_HELD);
	/* the next table resumes the path without a jump back */
	r = row(3, 2.0f);
	hcu_online_interp_push(&in, 20, &r, 1);
	hcu_online_interp_place(&in, 3, &x, &y, &z, &yaw);
	assert(x >= 1.0f - 1e-4f);
}

/* A lost table: the place is drawn between the two either side of the gap. Duplicates replace; older are ignored. */
static void test_lost_duplicate_old(void)
{
	hcu_online_interp in;
	hcu_link_player_state r;
	float x, y, z, yaw;
	hcu_online_interp_reset(&in);
	r = row(5, 0.f); hcu_online_interp_push(&in, 100, &r, 1);
	r = row(5, 0.4f); hcu_online_interp_push(&in, 104, &r, 1); /* 102 lost */
	in.clock = 102.f;
	assert(hcu_online_interp_place(&in, 5, &x, &y, &z, &yaw) == HCU_INTERP_BETWEEN && fabsf(x - 0.2f) < 1e-4f);
	r = row(5, 0.5f); hcu_online_interp_push(&in, 104, &r, 1); /* same tick: replaces */
	r = row(5, 9.f); hcu_online_interp_push(&in, 103, &r, 1);  /* older: ignored */
	in.clock = 104.f;
	assert(hcu_online_interp_place(&in, 5, &x, &y, &z, &yaw) == HCU_INTERP_BETWEEN && fabsf(x - 0.5f) < 1e-4f);
}

/* A respawn far away is not a path; a unit missing from a table is forgotten; the local player is never kept. */
static void test_teleport_and_forget(void)
{
	hcu_online_interp in;
	hcu_link_player_state rows[2];
	float x, y, z, yaw;
	hcu_online_interp_reset(&in);
	rows[0] = row(9, 0.f); rows[1] = row(4, 0.f); rows[1].local = 1;
	hcu_online_interp_push(&in, 10, rows, 2);
	assert(hcu_online_interp_place(&in, 4, &x, &y, &z, &yaw) == HCU_INTERP_NONE);
	rows[0] = row(9, 50.f);
	hcu_online_interp_push(&in, 12, rows, 1);
	in.clock = 11.f;
	hcu_online_interp_place(&in, 9, &x, &y, &z, &yaw);
	assert(x == 50.f); /* never drawn halfway across the map */
	hcu_online_interp_push(&in, 14, NULL, 0);
	assert(hcu_online_interp_place(&in, 9, &x, &y, &z, &yaw) == HCU_INTERP_NONE);
	/* a rejoin: the companion's clock restarts lower */
	rows[0] = row(9, 1.f);
	hcu_online_interp_push(&in, 2, rows, 1);
	assert(hcu_online_interp_place(&in, 9, &x, &y, &z, &yaw) != HCU_INTERP_NONE && x == 1.f);
}

int main(void)
{
	test_smooth_under_jitter();
	test_late_then_hold();
	test_lost_duplicate_old();
	test_teleport_and_forget();
	puts("online-interp-ok");
	return 0;
}
