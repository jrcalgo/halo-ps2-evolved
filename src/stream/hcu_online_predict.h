/* Position correction for the local biped. The numbers are Halo 64's
 * (submodules/halo-64/port/n64/game/n64_online_game.c): a small error eases,
 * a large one snaps, and the ease runs once per Link frame. */
#ifndef HCU_ONLINE_PREDICT_H
#define HCU_ONLINE_PREDICT_H

#include "stream/hcu_link.h"

#define HCU_ONLINE_HISTORY 128
#define HCU_ONLINE_DRAW_CAP 64

typedef struct hcu_online_body {
	float x, y, z;
	float vx, vy, vz;
	float health, shields;
	int alive;
	uint32_t history_tick[HCU_ONLINE_HISTORY];
	float history_x[HCU_ONLINE_HISTORY];
	float history_y[HCU_ONLINE_HISTORY];
	float history_z[HCU_ONLINE_HISTORY];
	uint32_t last_serial;
	uint32_t last_applied_tick; /* the companion's applied tick of the last correction (0xffffffff: none yet) */
	int snap;
} hcu_online_body;

void hcu_online_body_reset(hcu_online_body *body);
void hcu_online_body_record(hcu_online_body *body, uint32_t tick);
/* Returns 1 when the correction snapped, 0 when it eased or waited. */
int hcu_online_body_correct(hcu_online_body *body, const hcu_link_self *self);
int hcu_online_remote_accepted(unsigned index);

#endif
