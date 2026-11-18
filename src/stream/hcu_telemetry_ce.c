/* Telemetry game context read from CE state (telemetry builds only; tools/ee-world.mk WORLD_HCU_TELEMETRY).
 * Compiled with the CE headers like hcu_online_runtime.c; the symbols it reads are closure roots
 * (tools/hcu_ps2_closure.py). */
#include <stdint.h>
#include <stdlib.h>
#include <string.h>
/* cseries and the game headers declare strnlen and random with the Xbox signatures. newlib already declared
 * them above; hide the Xbox names (as hcu_online_runtime.c does). */
#define strnlen halo_telemetry_hide_strnlen
#define random halo_telemetry_hide_random
#include "cseries.h"
#include "game/players.h"
#include "objects/objects.h"
#include "units/units.h"
#undef strnlen
#undef random

#include "stream/hcu_telemetry_wire.h"

struct player_control *player_control_get(short local_player_index);

/* HCU_TW_CONTEXT_FLAGS without the view count (the parent adds it from the frame snapshot). */
uint32_t hcu_telemetry_ce_flags(void)
{
	uint32_t flags = 0;
	short local = local_player_count();
	if (local > 0) {
		struct player_control *control = player_control_get(0);
		long unit_index = control ? control->unit_index : NONE;
		if (unit_index != NONE) {
			/* The unit's trigger state (bit 6) is diagnostic: in the 2026-11-18 PCSX2 runs it, and player_control's
			 * trigger, read zero at render time while the player fired. Bit 0 comes from the pad (hcu_main.c). */
			struct unit_datum *unit = unit_get(unit_index);
			flags |= 1u << 5;
			if (unit) {
				if ((unit->unit.control_flags & FLAG(_unit_control_weapon_primary_trigger_bit)) ||
					unit->unit.primary_trigger > 0.5f)
					flags |= 1u << 6;
				if (unit->unit.current_zoom_level >= 0)
					flags |= ((uint32_t)(unit->unit.current_zoom_level + 1) & 7u) << 1;
				if (unit->object.parent_object_index != NONE) flags |= 1u << 4;
			}
		}
	}
	if (player_data) flags |= ((uint32_t)player_data->actual_count & 0xFFu) << 16;
	flags |= ((uint32_t)(local > 0 ? local : 0) & 0xFFu) << 24;
	return flags;
}
