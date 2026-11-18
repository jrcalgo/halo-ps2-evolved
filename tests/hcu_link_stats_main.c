/* Link counters (hcu_link_stats): sequence gaps and reorders, queue pressure, corrections. */
#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#include "stream/hcu_link.h"

int main(void)
{
	hcu_link_stats s;
	hcu_link_control control;
	int i;
	hcu_link_reset();
	hcu_link_stats_get(&s, 1);
	assert(s.seq_skips == 0 && s.seq_reorders == 0);

	/* 10, 11, 13 (12 lost), 12 late, 13 repeated, 20 (14..19 lost). */
	hcu_link_stats_note_sequence(10);
	hcu_link_stats_note_sequence(11);
	hcu_link_stats_note_sequence(13);
	hcu_link_stats_note_sequence(12);
	hcu_link_stats_note_sequence(13);
	hcu_link_stats_note_sequence(20);
	hcu_link_stats_get(&s, 0);
	assert(s.seq_skips == 1 + 6);
	assert(s.seq_reorders == 2);
	/* The sequence wraps at 16 bits without counting a gap; a reconnect starts numbering afresh. */
	hcu_link_reset();
	hcu_link_stats_note_sequence(0xFFFEu);
	hcu_link_stats_note_sequence(0xFFFFu);
	hcu_link_stats_note_sequence(0x0000u);
	hcu_link_stats_note_sequence(0x0002u);
	hcu_link_stats_get(&s, 0);
	assert(s.seq_skips == 7 + 1 && s.seq_reorders == 2);

	/* Queue pressure: one HELLO plus controls coalesce into one; 8 more packets overflow the queue by one. */
	hcu_link_queue_hello("ps2");
	memset(&control, 0, sizeof control);
	for (i = 0; i < 5; ++i) {
		control.tick = (uint32_t)i;
		hcu_link_queue_control(&control);
	}
	for (i = 0; i < 7; ++i) hcu_link_queue_list();
	hcu_link_stats_get(&s, 0);
	assert(s.tx_replaced == 4);
	assert(s.tx_depth_max == 8);
	assert(s.tx_dropped == 1);

	/* Corrections: millimetres, sum and maximum, snaps; the maximum resets when read with reset_max. */
	hcu_link_stats_note_correction(0.010f, 0);
	hcu_link_stats_note_correction(0.250f, 0);
	hcu_link_stats_note_correction(4.000f, 1);
	hcu_link_stats_note_row_write(0.125f);
	hcu_link_stats_get(&s, 1);
	assert(s.corrections == 3 && s.snaps == 1);
	assert(s.correction_mm_sum >= 4259u && s.correction_mm_sum <= 4261u);
	assert(s.correction_mm_max >= 3999u && s.correction_mm_max <= 4000u);
	assert(s.row_writes == 1 && s.row_write_mm_max == 125u);
	hcu_link_stats_get(&s, 0);
	assert(s.correction_mm_max == 0 && s.row_write_mm_max == 0 && s.tx_depth_max == 0);
	assert(s.corrections == 3);

	/* Ingest counts accepted packets by type; a refused player table is counted as rejected. */
	{
		uint8_t welcome = 0, bad[5] = {1, 0, 0, 0, 3};
		hcu_link_stats before;
		hcu_link_stats_get(&before, 0);
		hcu_link_ingest(HCU_LINK_WELCOME, &welcome, 0);
		hcu_link_ingest(HCU_LINK_OBJECTS, bad, 5);
		hcu_link_stats_get(&s, 0);
		assert(s.packets == before.packets + 2);
		assert(s.rejected == before.rejected + 1 && s.player_tables == before.player_tables);
	}
	puts("link-stats-ok");
	return 0;
}
