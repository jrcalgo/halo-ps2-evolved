/* Host test for the retail front-end package reader and VRAM planner (src/stream/hcu_menu_ui.c). */
#include "stream/hcu_menu_ui.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* A package read from memory in pieces, counting how many bytes the layer asked for. */
static const unsigned char *g_package;
static unsigned long g_read_bytes;
static int memory_read(void *user, uint32_t offset, void *dst, uint32_t bytes)
{
	(void)user;
	memcpy(dst, g_package + offset, bytes);
	g_read_bytes += bytes;
	return 0;
}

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
	/* streaming: colour select's marine frames take HCU_FE_STREAM_SLOTS slots, the next one evicts the oldest */
	if (hcu_menu_ui_plan_screen(&plan, &ui, HCU_MENU_SCREEN_COLOR_SELECT)) return fail(20, "colour plan");
	bitmap = hcu_menu_ui_find_bitmap(&ui, "player_color_marine_large");
	if (bitmap < 0 || !(ui.bitmaps[bitmap].flags & HCU_FE_BITMAP_STREAMED)) return fail(21, "marine streamed");
	{
		unsigned stream = 0, slot = 0, first = ui.bitmaps[bitmap].first_frame, k;
		for (k = 1; k <= HCU_FE_STREAM_SLOTS; ++k) {
			if (hcu_menu_ui_plan_stream_slot(&plan, &ui, first + k, &stream, &slot) != 0) return fail(22, "slot new");
			if (k == 2u && hcu_menu_ui_plan_stream_slot(&plan, &ui, first + 1u, &stream, &slot) != 1)
				return fail(24, "slot 1 resident");
		}
		if (hcu_menu_ui_plan_stream_slot(&plan, &ui, first + HCU_FE_STREAM_SLOTS + 1u, &stream, &slot) != 0)
			return fail(26, "next slot evicts");
		/* frame 2 was the least recently used (frame 1 was touched after it), so it is gone; 1 and the rest remain */
		if (hcu_menu_ui_plan_stream_slot(&plan, &ui, first + 1u, &stream, &slot) != 1) return fail(27, "slot 1 kept");
		if (hcu_menu_ui_plan_stream_slot(&plan, &ui, first + HCU_FE_STREAM_SLOTS, &stream, &slot) != 1)
			return fail(28, "last slot kept");
	}
	/* several screens at once: the union of their frames, each resident once */
	{
		unsigned panels[3] = { HCU_MENU_SCREEN_SPLIT_JOIN, HCU_MENU_SCREEN_SPLIT_PROFILE_SELECT,
			HCU_MENU_SCREEN_SPLIT_PROFILE_SELECTED };
		if (hcu_menu_ui_plan_screens(&plan, &ui, panels, 3u)) return fail(30, "split panels plan");
		if (plan.stream_count != 2u || plan.pages_used > 126u) return fail(31, "split panels streams (colours, controller)");
	}
	{
		const char *token = "%a-button to";
		unsigned consumed = 0;
		if (hcu_menu_ui_button_token(token, 12u, &consumed) != 0 || consumed != 9u) return fail(32, "button token");
		if (hcu_menu_ui_button_token("%d-button x", 11u, &consumed) != -1) return fail(33, "bad token");
		if (hcu_menu_ui_text_width(&ui, 0, "%a-button", 9u) != (unsigned)HCU_FE_BUTTON_ADVANCE) return fail(34, "token width");
	}
	/* the Xbox button pictures stand for the PS2 face buttons: A cross, B circle, X square, Y triangle */
	{
		static const struct { const char *name; int cell; } pads[] = {
			{ "a_butn", 0 }, { "b_butn", 1 }, { "x_butn", 2 }, { "y_butn", 3 }, { "a_butn_sm", 0 }, { "b_butn_sm", 1 }
		};
		unsigned k, b2;
		for (k = 0; k < sizeof(pads) / sizeof(pads[0]); ++k) {
			int index = hcu_menu_ui_find_bitmap(&ui, pads[k].name);
			if (index < 0) return fail(35, "button picture bitmap");
			if (hcu_menu_ui_pad_button(&ui, (unsigned)index) != pads[k].cell) return fail(36, "pad button cell");
		}
		if (hcu_menu_ui_pad_button(&ui, ui.n_bitmaps) != -1) return fail(37, "pad button out of range");
		for (b2 = 0; b2 < ui.n_bitmaps; ++b2) {
			int is_pad = 0;
			for (k = 0; k < sizeof(pads) / sizeof(pads[0]); ++k)
				if (hcu_menu_ui_name_is(&ui, ui.bitmaps[b2].name, pads[k].name)) is_pad = 1;
			if ((hcu_menu_ui_pad_button(&ui, b2) >= 0) != is_pad) return fail(38, "only the button pictures map to a pad button");
		}
	}
	/* streamed mode: the same names, strings, fonts, screen sets and small frames, with only a small part of the file held */
	{
		hcu_menu_ui streamed;
		unsigned a, b, set_a = 0, set_b = 0, i;
		const char *t1, *t2;
		g_package = (const unsigned char *)data; g_read_bytes = 0;
		if (hcu_menu_ui_open_stream(&streamed, (uint32_t)size, memory_read, NULL)) return fail(40, "open stream");
		if (g_read_bytes > (unsigned long)size / 20u) return fail(41, "stream open reads only the tables and the tail");
		if (streamed.n_frames != ui.n_frames || streamed.n_ops != ui.n_ops) return fail(42, "stream counts");
		t1 = hcu_menu_ui_string(&ui, (unsigned)list, 2u, &a);
		t2 = hcu_menu_ui_string(&streamed, (unsigned)list, 2u, &b);
		if (!t1 || !t2 || a != b || memcmp(t1, t2, a)) return fail(43, "stream string");
		if (hcu_menu_ui_text_width(&streamed, 1, "SPLIT SCREEN", 12u) != hcu_menu_ui_text_width(&ui, 1, "SPLIT SCREEN", 12u))
			return fail(44, "stream glyphs");
		for (s = 0; s < HCU_MENU_SCREEN_COUNT; ++s) {
			const uint16_t *x = hcu_menu_ui_screen_set(&ui, s, &set_a), *y = hcu_menu_ui_screen_set(&streamed, s, &set_b);
			if (!x || !y || set_a != set_b || memcmp(x, y, set_a * 2u)) return fail(45, "stream screen set");
		}
		for (i = 0; i < ui.n_frames; ++i) {
			const uint8_t *x = hcu_menu_ui_frame_small(&ui, i), *y = hcu_menu_ui_frame_small(&streamed, i);
			if ((ui.frames[i].flags & HCU_FE_FRAME_SOLID) && (!y || memcmp(x, y, 4u))) return fail(46, "stream solid colour");
			if ((ui.frames[i].flags & HCU_FE_FRAME_GRADIENT) && (!y || memcmp(x, y, 4u + 8u * (unsigned)(x[0] | x[1] << 8))))
				return fail(47, "stream gradient keys");
			if (!(ui.frames[i].flags & (HCU_FE_FRAME_SOLID | HCU_FE_FRAME_GRADIENT)) && y) return fail(48, "stream pixel frame");
		}
		for (i = 0, a = 0; i < ui.n_frames; ++i)
			if (!(ui.frames[i].flags & (HCU_FE_FRAME_SOLID | HCU_FE_FRAME_GRADIENT)) &&
				(unsigned)ui.frames[i].sw * ui.frames[i].sh > a) a = (unsigned)ui.frames[i].sw * ui.frames[i].sh;
		if (streamed.max_frame_bytes != a || a == 0) return fail(49, "stream upload buffer holds the largest picture");
		hcu_menu_ui_close(&streamed);
	}
	(void)count;
	hcu_menu_ui_plan_free(&plan);
	hcu_menu_ui_close(&ui);
	free(data);
	printf("menu-ui-ok screens=%u\n", HCU_MENU_SCREEN_COUNT);
	return 0;
}
