#ifndef HCU_ONLINE_INTERP_H
#define HCU_ONLINE_INTERP_H

/* Remote players drawn a little in the past, between two places the companion sent, instead of jumping to each table
 * as it arrives. Each table carries the companion's game tick (H6 version 3); the console keeps the last few places
 * of each unit by that tick and a render clock that runs at the console's own tick rate, held HCU_INTERP_DELAY ticks
 * behind the newest table. Past the newest place a unit is carried on along its last segment for at most
 * HCU_INTERP_EXTRAPOLATE ticks, then held. */

#include <stdint.h>

#include "stream/hcu_link.h"

#define HCU_INTERP_UNITS 16
#define HCU_INTERP_SAMPLES 4
#define HCU_INTERP_DELAY 4.f        /* ticks behind the newest table: one 10 Hz interval (3) and one of jitter */
#define HCU_INTERP_EXTRAPOLATE 1.f  /* ticks past the newest place a unit is carried on */
#define HCU_INTERP_RESET 15.f       /* a clock this far from its target jumps to it (a join, a stall) */
#define HCU_INTERP_TELEPORT 2.f     /* world units between two places: a respawn or a teleporter, not a path */

enum {
	HCU_INTERP_NONE = 0,     /* no place for that unit */
	HCU_INTERP_BETWEEN = 1,  /* between two places */
	HCU_INTERP_AHEAD = 2,    /* carried past the newest place */
	HCU_INTERP_HELD = 3      /* held: past the carry limit, or before the oldest place */
};

typedef struct hcu_online_interp_unit {
	uint32_t unit_id;
	uint8_t used, count, head; /* head: the newest sample */
	float tick[HCU_INTERP_SAMPLES];
	float x[HCU_INTERP_SAMPLES], y[HCU_INTERP_SAMPLES], z[HCU_INTERP_SAMPLES], yaw[HCU_INTERP_SAMPLES];
} hcu_online_interp_unit;

typedef struct hcu_online_interp {
	float clock;
	float newest;
	int valid;
	hcu_online_interp_unit units[HCU_INTERP_UNITS];
} hcu_online_interp;

void hcu_online_interp_reset(hcu_online_interp *interp);
/* A new player table taken at the companion's game tick `tick`. Units absent from it (or dead) are forgotten. */
void hcu_online_interp_push(hcu_online_interp *interp, uint32_t tick, const hcu_link_player_state *rows, int count);
/* The console ran `ticks` game ticks. */
void hcu_online_interp_advance(hcu_online_interp *interp, float ticks);
/* The unit's place at the render clock; returns an HCU_INTERP_* mode. */
int hcu_online_interp_place(const hcu_online_interp *interp, uint32_t unit_id, float *x, float *y, float *z, float *yaw);

#endif
