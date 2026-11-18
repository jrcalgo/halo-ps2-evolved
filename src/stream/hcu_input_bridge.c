/* Strong parent hook overriding the standalone HCU diagnostic no-op. */
#include "platform/pad.h"
#include "halo_ps2_input.h"

#if defined(HALO_PS2_TELEMETRY) && HALO_PS2_TELEMETRY
/* Player 1's fire, zoom and grenade buttons seen since the last read, for telemetry context (src/stream/hcu_main.c).
 * The pad is the reliable source: the units' trigger state reads zero by the time the frame renders. On this port
 * L1 (analog byte 6) fires and R1 (byte 7) throws a grenade: the host's control flags showed fire 0x800 from L1 and
 * throw 0x3000 from R1 (2026-11-13). Bit 0: fire held, bit 1: zoom (R3) pressed, bit 2: grenade held. */
static unsigned s_telemetry_pad_latch;

unsigned hcu_input_bridge_telemetry_latch(void)
{
	unsigned latch = s_telemetry_pad_latch;
	s_telemetry_pad_latch = 0;
	return latch;
}
#endif

void ps2_parent_pad_poll(void)
{
	pad_sample samples[4];
	int player;
	(void)pad_poll_players(samples);
#if defined(HALO_PS2_TELEMETRY) && HALO_PS2_TELEMETRY
	if (samples[0].connected) {
		if (samples[0].analog[6] > 0x80u) s_telemetry_pad_latch |= 1u;
		if (samples[0].buttons & 0x0004u) s_telemetry_pad_latch |= 2u;
		if (samples[0].analog[7] > 0x80u) s_telemetry_pad_latch |= 4u;
	}
#endif
	for (player = 0; player < 4; ++player)
		ps2_input_publish_dualshock((unsigned long)player,
			samples[player].connected, samples[player].buttons,
			samples[player].lx, samples[player].ly,
			samples[player].rx, samples[player].ry,
			samples[player].analog);
}
