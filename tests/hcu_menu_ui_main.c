/* Host test for the retail front-end package reader and VRAM planner (src/stream/hcu_menu_ui.c). */
#include "stream/hcu_menu_ui.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static int fail(int code, const char *what)
{
	fprintf(stderr, "hcu_menu_ui test %d: %s\n", code, what);
	return code;
}

int main(int argc, char **argv)
{
	FILE *f;
	long size;
	void *data;
	hcu_menu_ui ui;
	hcu_menu_ui_plan plan;
	unsigned s, length = 0, count = 0;
	int list, bitmap;
	const char *text;
	if (argc < 2) return fail(1, "usage: test PACKAGE");
	f = fopen(argv[1], "rb");
	if (!f) return fail(2, "open package");
	fseek(f, 0, SEEK_END); size = ftell(f); fseek(f, 0, SEEK_SET);
	data = malloc((size_t)size);
	if (!data || fread(data, 1, (size_t)size, f) != (size_t)size) return fail(3, "read package");
	fclose(f);
	if (hcu_menu_ui_open(&ui, data, (size_t)size)) return fail(4, "open");
	if (ui.n_screens != HCU_MENU_SCREEN_COUNT) return fail(5, "screen count");
	list = hcu_menu_ui_find_list(&ui, "main_menu_options");
	if (list < 0) return fail(6, "main_menu_options list");
	text = hcu_menu_ui_string(&ui, (unsigned)list, 2u, &length);
	if (!text || length != 11u || memcmp(text, "MULTIPLAYER", 11u)) return fail(7, "title string");
	if (hcu_menu_ui_find_bitmap(&ui, "mp_map_grafix") < 0) return fail(8, "map bitmap");
	if (hcu_menu_ui_find_bitmap(&ui, "no_such_bitmap") >= 0) return fail(9, "missing bitmap");
	if (hcu_menu_ui_string(&ui, (unsigned)list, 99u, NULL)) return fail(10, "string range");
	if (ui.n_fonts < 2u) return fail(11, "fonts");
	{
		/* large_ui has the digits and capitals */
		unsigned font = 0;
		const hcu_fe_glyph *g = hcu_menu_ui_glyph(&ui, font, 'A');
		if (!g || g->advance <= 0) return fail(12, "glyph A");
		if (hcu_menu_ui_text_width(&ui, font, "AA", 2u) != 2u * (unsigned)g->advance) return fail(13, "text width");
		if (hcu_menu_ui_text_width(&ui, font, "AA\nAAAA", 7u) != 2u * (unsigned)g->advance) return fail(14, "line width");
	}
	/* the pool the menu has: 126 pages, 48 palette slots */
	if (hcu_menu_ui_plan_init(&plan, &ui, 126u, 48u)) return fail(15, "plan init");
	for (s = 0; s < HCU_MENU_SCREEN_COUNT; ++s) {
		unsigned set_count = 0, i;
		const uint16_t *set = hcu_menu_ui_screen_set(&ui, s, &set_count);
		if (!set) return fail(16, "screen set");
		if (hcu_menu_ui_plan_screen(&plan, &ui, s)) {
			fprintf(stderr, "screen %u does not fit the pool\n", s);
			return fail(17, "plan screen");
		}
		/* resident frames must not overlap */
		for (i = 0; i < set_count; ++i) {
			unsigned j;
			const hcu_fe_frame *a = &ui.frames[set[i]];
			if (plan.page[set[i]] == HCU_FE_NONE) continue;
			for (j = i + 1u; j < set_count; ++j) {
				const hcu_fe_frame *b = &ui.frames[set[j]];
				if (set[j] == set[i] || plan.page[set[j]] == HCU_FE_NONE) continue;
				if (plan.page[set[i]] < plan.page[set[j]] + b->pages && plan.page[set[j]] < plan.page[set[i]] + a->pages)
					return fail(18, "overlapping frames");
			}
		}
		if (plan.pages_used > 126u) return fail(19, "pool overrun");
	}
	/* streaming: colour select's marine frames take three slots, the fourth evicts the oldest */
	if (hcu_menu_ui_plan_screen(&plan, &ui, HCU_MENU_SCREEN_COLOR_SELECT)) return fail(20, "colour plan");
	bitmap = hcu_menu_ui_find_bitmap(&ui, "player_color_marine_large");
	if (bitmap < 0 || !(ui.bitmaps[bitmap].flags & HCU_FE_BITMAP_STREAMED)) return fail(21, "marine streamed");
	{
		unsigned stream = 0, slot = 0, first = ui.bitmaps[bitmap].first_frame;
		if (hcu_menu_ui_plan_stream_slot(&plan, &ui, first + 1u, &stream, &slot) != 0) return fail(22, "slot 1 new");
		if (hcu_menu_ui_plan_stream_slot(&plan, &ui, first + 2u, &stream, &slot) != 0) return fail(23, "slot 2 new");
		if (hcu_menu_ui_plan_stream_slot(&plan, &ui, first + 1u, &stream, &slot) != 1) return fail(24, "slot 1 resident");
		if (hcu_menu_ui_plan_stream_slot(&plan, &ui, first + 3u, &stream, &slot) != 0) return fail(25, "slot 3 new");
		if (hcu_menu_ui_plan_stream_slot(&plan, &ui, first + 4u, &stream, &slot) != 0) return fail(26, "slot 4 evicts");
		/* frame 2 was the least recently used of the three, so it is gone; 1 and 3 remain */
		if (hcu_menu_ui_plan_stream_slot(&plan, &ui, first + 1u, &stream, &slot) != 1) return fail(27, "slot 1 kept");
		if (hcu_menu_ui_plan_stream_slot(&plan, &ui, first + 3u, &stream, &slot) != 1) return fail(28, "slot 3 kept");
	}
	(void)count;
	hcu_menu_ui_plan_free(&plan);
	hcu_menu_ui_close(&ui);
	free(data);
	printf("menu-ui-ok screens=%u\n", HCU_MENU_SCREEN_COUNT);
	return 0;
}
