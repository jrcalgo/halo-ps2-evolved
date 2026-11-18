#include "stream/hcu_online_interp.h"

#include <math.h>
#include <string.h>

#define INTERP_PI 3.14159265f

void hcu_online_interp_reset(hcu_online_interp *interp)
{
	if (interp) memset(interp, 0, sizeof *interp);
}

static hcu_online_interp_unit *find_unit(hcu_online_interp *interp, uint32_t unit_id)
{
	int i;
	for (i = 0; i < HCU_INTERP_UNITS; ++i)
		if (interp->units[i].used && interp->units[i].unit_id == unit_id) return &interp->units[i];
	return NULL;
}

static void add_sample(hcu_online_interp_unit *unit, float tick, const hcu_link_player_state *row)
{
	unsigned slot;
	if (unit->count) {
		float dx = row->x - unit->x[unit->head], dy = row->y - unit->y[unit->head], dz = row->z - unit->z[unit->head];
		/* the same tick again (the companion sent without running a tick): the newer place replaces it */
		if (tick <= unit->tick[unit->head]) {
			if (tick < unit->tick[unit->head]) return;
			slot = unit->head;
			goto write;
		}
		/* a respawn or a teleporter: no path between the two places */
		if (dx * dx + dy * dy + dz * dz > HCU_INTERP_TELEPORT * HCU_INTERP_TELEPORT) unit->count = 0;
	}
	slot = unit->count ? (unit->head + 1u) % HCU_INTERP_SAMPLES : 0u;
	unit->head = (uint8_t)slot;
	if (unit->count < HCU_INTERP_SAMPLES) unit->count++;
write:
	unit->tick[slot] = tick;
	unit->x[slot] = row->x;
	unit->y[slot] = row->y;
	unit->z[slot] = row->z;
	unit->yaw[slot] = row->yaw;
}

void hcu_online_interp_push(hcu_online_interp *interp, uint32_t tick, const hcu_link_player_state *rows, int count)
{
	uint8_t seen[HCU_INTERP_UNITS];
	float target;
	int i, k;
	if (!interp || (!rows && count > 0)) return;
	memset(seen, 0, sizeof seen);
	/* ticks as floats from the first table on keep their precision (a match is far below 2^24 ticks) */
	/* the companion's clock went back (it rejoined): start over */
	if (interp->valid && (int32_t)(tick - (uint32_t)interp->newest) < -(int32_t)HCU_INTERP_RESET)
		hcu_online_interp_reset(interp);
	for (i = 0; i < count; ++i) {
		const hcu_link_player_state *row = &rows[i];
		hcu_online_interp_unit *unit;
		if (!row->alive || row->local || row->unit_id == 0xffffffffu) continue;
		unit = find_unit(interp, row->unit_id);
		if (!unit) {
			for (k = 0; k < HCU_INTERP_UNITS && interp->units[k].used; ++k) {}
			if (k == HCU_INTERP_UNITS) continue;
			unit = &interp->units[k];
			memset(unit, 0, sizeof *unit);
			unit->used = 1;
			unit->unit_id = row->unit_id;
		}
		add_sample(unit, (float)tick, row);
		seen[unit - interp->units] = 1;
	}
	for (k = 0; k < HCU_INTERP_UNITS; ++k)
		if (!seen[k]) interp->units[k].used = 0;
	if (!interp->valid || (float)tick > interp->newest) interp->newest = (float)tick;
	target = interp->newest - HCU_INTERP_DELAY;
	if (!interp->valid || fabsf(interp->clock - target) > HCU_INTERP_RESET) {
		interp->clock = target;
		interp->valid = 1;
	} else {
		/* a small pull towards the target: the two machines' tick rates drift, and tables arrive in bursts */
		interp->clock += (target - interp->clock) * 0.1f;
	}
}

void hcu_online_interp_advance(hcu_online_interp *interp, float ticks)
{
	if (!interp || !interp->valid || ticks <= 0.f) return;
	interp->clock += ticks;
	/* never further ahead than a unit may be carried: a stalled link holds the clock instead of running away */
	if (interp->clock > interp->newest + HCU_INTERP_EXTRAPOLATE) interp->clock = interp->newest + HCU_INTERP_EXTRAPOLATE;
}

static float yaw_lerp(float a, float b, float t)
{
	float d = b - a;
	while (d > INTERP_PI) d -= 2.f * INTERP_PI;
	while (d < -INTERP_PI) d += 2.f * INTERP_PI;
	return a + d * t;
}

int hcu_online_interp_place(const hcu_online_interp *interp, uint32_t unit_id, float *x, float *y, float *z, float *yaw)
{
	const hcu_online_interp_unit *unit = NULL;
	unsigned newest, older, i;
	float clock, t;
	int k;
	if (!interp || !interp->valid) return HCU_INTERP_NONE;
	for (k = 0; k < HCU_INTERP_UNITS; ++k)
		if (interp->units[k].used && interp->units[k].unit_id == unit_id) { unit = &interp->units[k]; break; }
	if (!unit || !unit->count) return HCU_INTERP_NONE;
	clock = interp->clock;
	newest = unit->head;
	if (clock >= unit->tick[newest]) {
		float ahead = clock - unit->tick[newest];
		*x = unit->x[newest]; *y = unit->y[newest]; *z = unit->z[newest]; *yaw = unit->yaw[newest];
		if (ahead <= 0.f) return HCU_INTERP_BETWEEN;
		if (unit->count < 2) return HCU_INTERP_HELD;
		older = (newest + HCU_INTERP_SAMPLES - 1u) % HCU_INTERP_SAMPLES;
		{
			float span = unit->tick[newest] - unit->tick[older];
			float carry = ahead < HCU_INTERP_EXTRAPOLATE ? ahead : HCU_INTERP_EXTRAPOLATE;
			if (span <= 0.f) return HCU_INTERP_HELD;
			*x += (unit->x[newest] - unit->x[older]) / span * carry;
			*y += (unit->y[newest] - unit->y[older]) / span * carry;
			*z += (unit->z[newest] - unit->z[older]) / span * carry;
			return ahead <= HCU_INTERP_EXTRAPOLATE ? HCU_INTERP_AHEAD : HCU_INTERP_HELD;
		}
	}
	/* walk back from the newest place to the pair around the clock */
	for (i = 1; i < unit->count; ++i) {
		unsigned later = (newest + HCU_INTERP_SAMPLES - (i - 1u)) % HCU_INTERP_SAMPLES;
		older = (newest + HCU_INTERP_SAMPLES - i) % HCU_INTERP_SAMPLES;
		if (clock >= unit->tick[older]) {
			float span = unit->tick[later] - unit->tick[older];
			t = span > 0.f ? (clock - unit->tick[older]) / span : 1.f;
			*x = unit->x[older] + (unit->x[later] - unit->x[older]) * t;
			*y = unit->y[older] + (unit->y[later] - unit->y[older]) * t;
			*z = unit->z[older] + (unit->z[later] - unit->z[older]) * t;
			*yaw = yaw_lerp(unit->yaw[older], unit->yaw[later], t);
			return HCU_INTERP_BETWEEN;
		}
	}
	/* before the oldest place kept (a unit that just appeared): its oldest place */
	older = (newest + HCU_INTERP_SAMPLES - (unit->count - 1u)) % HCU_INTERP_SAMPLES;
	*x = unit->x[older]; *y = unit->y[older]; *z = unit->z[older]; *yaw = unit->yaw[older];
	return HCU_INTERP_HELD;
}
