#include "stream/hcu_online_predict.h"

#include <math.h>
#include <string.h>

#define SNAP_DISTANCE 3.f
#define SMALL_DISTANCE 0.02f
#define VERTICAL_DISTANCE 0.25f
#define BLEND 0.35f

void hcu_online_body_reset(hcu_online_body *body)
{
	unsigned i;
	if (!body) return;
	memset(body, 0, sizeof *body);
	body->last_applied_tick = 0xffffffffu;
	for (i = 0; i < HCU_ONLINE_HISTORY; ++i)
		body->history_tick[i] = 0xffffffffu;
}

void hcu_online_body_record(hcu_online_body *body, uint32_t tick)
{
	unsigned slot;
	if (!body) return;
	slot = tick & (HCU_ONLINE_HISTORY - 1u);
	body->history_tick[slot] = tick;
	body->history_x[slot] = body->x;
	body->history_y[slot] = body->y;
	body->history_z[slot] = body->z;
}

static void shift_history(hcu_online_body *body, float dx, float dy, float dz)
{
	unsigned i;
	for (i = 0; i < HCU_ONLINE_HISTORY; ++i) {
		if (body->history_tick[i] == 0xffffffffu) continue;
		body->history_x[i] += dx;
		body->history_y[i] += dy;
		body->history_z[i] += dz;
	}
}

int hcu_online_body_correct(hcu_online_body *body, const hcu_link_self *self)
{
	unsigned slot;
	int found = 0, repeated;
	float px, py, pz, ex, ey, ez, horiz, dx, dy, dz;
	if (!body || !self || !self->alive) return 0;
	body->health = self->health;
	body->shields = self->shields;
	body->alive = 1;
	if (self->in_vehicle) {
		body->x = self->x;
		body->y = self->y;
		body->z = self->z;
		body->vx = 0.f;
		body->vy = 0.f;
		body->vz = 0.f;
		body->snap = 1;
		hcu_online_body_reset(body);
		body->x = self->x;
		body->y = self->y;
		body->z = self->z;
		body->health = self->health;
		body->shields = self->shields;
		body->alive = 1;
		body->snap = 1;
		body->last_serial = self->serial;
		return 1;
	}
	if (self->serial == body->last_serial) return 0;
	body->last_serial = self->serial;
	/* The companion repeats its last applied tick while no new control has reached it (its 0.2 s dead-man): the pose
	 * then is not the result of that tick, and blending towards it would pull the unit back. A snap-sized
	 * disagreement (a teleporter, a respawn) still goes through. */
	repeated = self->applied_tick == body->last_applied_tick;
	body->last_applied_tick = self->applied_tick;
	slot = self->applied_tick & (HCU_ONLINE_HISTORY - 1u);
	if (body->history_tick[slot] == self->applied_tick) {
		found = 1;
		px = body->history_x[slot];
		py = body->history_y[slot];
		pz = body->history_z[slot];
	} else {
		px = body->x;
		py = body->y;
		pz = body->z;
	}
	ex = self->x - px;
	ey = self->y - py;
	ez = self->z - pz;
	horiz = sqrtf(ex * ex + ey * ey);
	if (body->snap || horiz > SNAP_DISTANCE || fabsf(ez) > SNAP_DISTANCE) {
		if (found) {
			dx = ex;
			dy = ey;
			dz = ez;
			body->x += dx;
			body->y += dy;
			body->z += dz;
		} else {
			dx = self->x - body->x;
			dy = self->y - body->y;
			dz = self->z - body->z;
			body->x = self->x;
			body->y = self->y;
			body->z = self->z;
		}
		body->vx = self->vx;
		body->vy = self->vy;
		body->vz = self->vz;
		shift_history(body, dx, dy, dz);
		body->snap = 0;
		return 1;
	}
	if (!found || repeated) return 0;
	dx = dy = dz = 0.f;
	if (horiz > SMALL_DISTANCE) {
		dx = ex * BLEND;
		dy = ey * BLEND;
	}
	if (fabsf(ez) > VERTICAL_DISTANCE) dz = ez * BLEND;
	body->x += dx;
	body->y += dy;
	body->z += dz;
	shift_history(body, dx, dy, dz);
	return 0;
}

int hcu_online_remote_accepted(unsigned index)
{
	return index < HCU_ONLINE_DRAW_CAP;
}
