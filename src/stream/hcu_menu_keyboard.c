#include "stream/hcu_menu_keyboard.h"

#include <string.h>

/* The key grid. Rows 0..3 are character keys, row 4 is the control row (two columns per key).
 *   A B C D E F G H I J
 *   K L M N O P Q R S T
 *   U V W X Y Z - _ .
 *   0 1 2 3 4 5 6 7 8 9
 *   SHIFT  SPACE  DELETE  DONE  CANCEL */
static const char k_row_letters_a[] = "ABCDEFGHIJ";
static const char k_row_letters_b[] = "KLMNOPQRST";
static const char k_row_letters_c[] = "UVWXYZ-_.";
static const char k_row_digits[] = "0123456789";
static const int k_controls[HCU_MENU_KEYBOARD_CONTROL_KEYS] = {
	HCU_MENU_KEYBOARD_KEY_SHIFT, HCU_MENU_KEYBOARD_KEY_SPACE, HCU_MENU_KEYBOARD_KEY_BACKSPACE,
	HCU_MENU_KEYBOARD_KEY_DONE, HCU_MENU_KEYBOARD_KEY_CANCEL
};

unsigned hcu_menu_keyboard_rows(void)
{
	return HCU_MENU_KEYBOARD_ROWS;
}

unsigned hcu_menu_keyboard_cols(unsigned row)
{
	switch (row) {
	case 0: return (unsigned)(sizeof k_row_letters_a - 1u);
	case 1: return (unsigned)(sizeof k_row_letters_b - 1u);
	case 2: return (unsigned)(sizeof k_row_letters_c - 1u);
	case 3: return (unsigned)(sizeof k_row_digits - 1u);
	default: return HCU_MENU_KEYBOARD_CONTROL_KEYS;
	}
}

int hcu_menu_keyboard_key(unsigned row, unsigned col, unsigned shift)
{
	char c;
	if (row >= HCU_MENU_KEYBOARD_ROWS || col >= hcu_menu_keyboard_cols(row)) return 0;
	switch (row) {
	case 0: c = k_row_letters_a[col]; break;
	case 1: c = k_row_letters_b[col]; break;
	case 2: c = k_row_letters_c[col]; break;
	case 3: return k_row_digits[col];
	default: return k_controls[col];
	}
	if (c >= 'A' && c <= 'Z' && !shift) c = (char)(c - 'A' + 'a');
	return c;
}

static int printable(int c)
{
	return c >= 0x20 && c <= 0x7e;
}

void hcu_menu_keyboard_open(hcu_menu_keyboard *kb, const char *initial, unsigned max)
{
	unsigned i, n = 0;
	memset(kb, 0, sizeof(*kb));
	if (max < 1u) max = 1u;
	if (max > HCU_MENU_KEYBOARD_MAX) max = HCU_MENU_KEYBOARD_MAX;
	kb->max = max;
	for (i = 0; initial && initial[i] && n < max; ++i)
		if (printable((unsigned char)initial[i])) kb->text[n++] = initial[i];
	kb->text[n] = '\0';
	kb->length = n;
	/* an empty name starts capitalised: the first letter is upper case, then the keys go back to lower case */
	if (!n) { kb->shift = 1u; kb->auto_shift = 1u; }
}

static void backspace(hcu_menu_keyboard *kb)
{
	if (!kb->length) return;
	kb->text[--kb->length] = '\0';
	if (!kb->length) { kb->shift = 1u; kb->auto_shift = 1u; }
}

static void type(hcu_menu_keyboard *kb, char c)
{
	if (kb->length >= kb->max) return;
	kb->text[kb->length++] = c;
	kb->text[kb->length] = '\0';
	if (kb->auto_shift && ((c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z'))) { kb->shift = 0u; kb->auto_shift = 0u; }
}

/* Trims leading and trailing spaces in place; returns the new length. */
static unsigned trim(hcu_menu_keyboard *kb)
{
	unsigned start = 0, end = kb->length;
	while (start < end && kb->text[start] == ' ') ++start;
	while (end > start && kb->text[end - 1u] == ' ') --end;
	if (start) memmove(kb->text, kb->text + start, end - start);
	kb->length = end - start;
	kb->text[kb->length] = '\0';
	return kb->length;
}

/* DONE and Start: an empty name (or one made only of spaces) is not accepted. */
static enum hcu_menu_keyboard_result accept(hcu_menu_keyboard *kb)
{
	unsigned start = 0;
	while (start < kb->length && kb->text[start] == ' ') ++start;
	if (start == kb->length) return HCU_MENU_KEYBOARD_EDITING;
	trim(kb);
	return HCU_MENU_KEYBOARD_ACCEPTED;
}

/* Moves between rows of different widths keeping the horizontal position (the control keys are twice as wide). */
static unsigned remap_col(unsigned col, unsigned from, unsigned to)
{
	unsigned out = col * to / from;
	return out < to ? out : to - 1u;
}

static void move_row(hcu_menu_keyboard *kb, int step)
{
	unsigned from = hcu_menu_keyboard_cols(kb->row), row;
	if (step < 0) row = kb->row ? kb->row - 1u : HCU_MENU_KEYBOARD_ROWS - 1u;
	else row = kb->row + 1u < HCU_MENU_KEYBOARD_ROWS ? kb->row + 1u : 0u;
	kb->col = remap_col(kb->col, from, hcu_menu_keyboard_cols(row));
	kb->row = row;
}

static void move_col(hcu_menu_keyboard *kb, int step)
{
	unsigned n = hcu_menu_keyboard_cols(kb->row);
	if (step < 0) kb->col = kb->col ? kb->col - 1u : n - 1u;
	else kb->col = kb->col + 1u < n ? kb->col + 1u : 0u;
}

enum hcu_menu_keyboard_result hcu_menu_keyboard_step(hcu_menu_keyboard *kb, int up, int down, int left, int right,
	int cross, int square, int circle, int start)
{
	if (kb->max < 1u || kb->max > HCU_MENU_KEYBOARD_MAX) kb->max = HCU_MENU_KEYBOARD_MAX;
	if (kb->row >= HCU_MENU_KEYBOARD_ROWS) kb->row = 0;
	if (kb->col >= hcu_menu_keyboard_cols(kb->row)) kb->col = 0;
	if (start) return accept(kb);
	if (circle) {
		if (!kb->length) return HCU_MENU_KEYBOARD_CANCELLED;
		backspace(kb);
		return HCU_MENU_KEYBOARD_EDITING;
	}
	if (square) {
		backspace(kb);
		return HCU_MENU_KEYBOARD_EDITING;
	}
	if (cross) {
		int key = hcu_menu_keyboard_key(kb->row, kb->col, kb->shift);
		switch (key) {
		case HCU_MENU_KEYBOARD_KEY_SHIFT: kb->shift ^= 1u; kb->auto_shift = 0u; break;
		case HCU_MENU_KEYBOARD_KEY_SPACE: type(kb, ' '); break;
		case HCU_MENU_KEYBOARD_KEY_BACKSPACE: backspace(kb); break;
		case HCU_MENU_KEYBOARD_KEY_DONE: return accept(kb);
		case HCU_MENU_KEYBOARD_KEY_CANCEL: return HCU_MENU_KEYBOARD_CANCELLED;
		default: if (printable(key)) type(kb, (char)key); break;
		}
		return HCU_MENU_KEYBOARD_EDITING;
	}
	if (up) move_row(kb, -1);
	else if (down) move_row(kb, 1);
	if (left) move_col(kb, -1);
	else if (right) move_col(kb, 1);
	return HCU_MENU_KEYBOARD_EDITING;
}

#ifdef _EE
/* ---- draw ---- */

#define KB_BLUE 0xff2896ffu
#define KB_WHITE 0xffffffffu
#define KB_PANEL_X0 80
#define KB_PANEL_Y0 88
#define KB_PANEL_X1 560
#define KB_PANEL_Y1 396
#define KB_GRID_X 110
#define KB_GRID_W 420
#define KB_GRID_Y 146
#define KB_ROW_PITCH 38
#define KB_CELL_H 34
#define KB_FIELD_Y0 100
#define KB_FIELD_Y1 134

static int find_font(const hcu_menu_ui *ui, const char *name)
{
	unsigned i;
	for (i = 0; i < ui->n_fonts; ++i)
		if (hcu_menu_ui_name_is(ui, ui->fonts[i].name, name)) return (int)i;
	return -1;
}

static void frame_rect(packet2_t *packet, const video_t *video, int x0, int y0, int x1, int y1, int t, uint32_t argb)
{
	hcu_menu_ui_draw_rect(packet, video, x0, y0, x1, y0 + t, argb);
	hcu_menu_ui_draw_rect(packet, video, x0, y1 - t, x1, y1, argb);
	hcu_menu_ui_draw_rect(packet, video, x0, y0 + t, x0 + t, y1 - t, argb);
	hcu_menu_ui_draw_rect(packet, video, x1 - t, y0 + t, x1, y1 - t, argb);
}

static const char *control_label(int key)
{
	switch (key) {
	case HCU_MENU_KEYBOARD_KEY_SHIFT: return "SHIFT";
	case HCU_MENU_KEYBOARD_KEY_SPACE: return "SPACE";
	case HCU_MENU_KEYBOARD_KEY_BACKSPACE: return "DELETE";
	case HCU_MENU_KEYBOARD_KEY_DONE: return "DONE";
	default: return "CANCEL";
	}
}

void hcu_menu_keyboard_draw(const hcu_menu_ui *ui, const hcu_menu_ui_vram *vram, packet2_t *packet,
	const video_t *video, const hcu_menu_keyboard *kb)
{
	static const char hint[] = "%a-button SELECT   %x-button DELETE   %b-button BACK   START DONE";
	int large = find_font(ui, "large_ui"), small = find_font(ui, "small_ui"), row, field_text_w;
	if (large < 0) large = small;
	if (small < 0) small = large;
	if (large < 0) return;
	/* panel: translucent dark with the retail blue frame */
	hcu_menu_ui_draw_rect(packet, video, KB_PANEL_X0, KB_PANEL_Y0, KB_PANEL_X1, KB_PANEL_Y1, 0xff000814u);
	frame_rect(packet, video, KB_PANEL_X0, KB_PANEL_Y0, KB_PANEL_X1, KB_PANEL_Y1, 2, KB_BLUE);
	/* the name being typed, with a cursor (a bar after the last character, or the field's end when it is full) */
	hcu_menu_ui_draw_rect(packet, video, KB_GRID_X, KB_FIELD_Y0, KB_GRID_X + KB_GRID_W, KB_FIELD_Y1, 0xff000000u);
	frame_rect(packet, video, KB_GRID_X, KB_FIELD_Y0, KB_GRID_X + KB_GRID_W, KB_FIELD_Y1, 1, KB_BLUE);
	hcu_menu_ui_draw_text(ui, vram, packet, video, (unsigned)large, kb->text, kb->length, KB_GRID_X + 8, KB_FIELD_Y0 + 6,
		KB_GRID_X + KB_GRID_W - 8, KB_FIELD_Y1, HCU_FE_JUST_LEFT, KB_WHITE);
	field_text_w = (int)hcu_menu_ui_text_width(ui, (unsigned)large, kb->text, kb->length);
	if (kb->length < kb->max)
		hcu_menu_ui_draw_rect(packet, video, KB_GRID_X + 9 + field_text_w, KB_FIELD_Y0 + 6, KB_GRID_X + 11 + field_text_w,
			KB_FIELD_Y1 - 6, KB_BLUE);
	/* the keys */
	for (row = 0; row < (int)HCU_MENU_KEYBOARD_ROWS; ++row) {
		unsigned cols = hcu_menu_keyboard_cols((unsigned)row), col;
		int cw = row == (int)HCU_MENU_KEYBOARD_ROWS - 1 ? KB_GRID_W / (int)cols : KB_GRID_W / 10;
		int x0 = KB_GRID_X + (KB_GRID_W - cw * (int)cols) / 2, y0 = KB_GRID_Y + row * KB_ROW_PITCH;
		for (col = 0; col < cols; ++col) {
			int key = hcu_menu_keyboard_key((unsigned)row, col, kb->shift);
			int focused = (unsigned)row == kb->row && col == kb->col;
			int cx0 = x0 + (int)col * cw, cx1 = cx0 + cw;
			uint32_t color = focused ? KB_WHITE : KB_BLUE;
			char one[2];
			if (focused) hcu_menu_ui_draw_rect(packet, video, cx0 + 1, y0, cx1 - 1, y0 + KB_CELL_H, 0xf00060d0u);
			else hcu_menu_ui_draw_rect(packet, video, cx0 + 1, y0, cx1 - 1, y0 + KB_CELL_H, 0x60000000u);
			if (key < 0) {
				/* SHIFT shows whether it is on by a white label */
				if (key == HCU_MENU_KEYBOARD_KEY_SHIFT && kb->shift) color = KB_WHITE;
				hcu_menu_ui_draw_text(ui, vram, packet, video, (unsigned)small, control_label(key),
					(unsigned)strlen(control_label(key)), cx0, y0 + 7, cx1, y0 + KB_CELL_H, HCU_FE_JUST_CENTER, color);
			} else {
				one[0] = (char)key; one[1] = '\0';
				hcu_menu_ui_draw_text(ui, vram, packet, video, (unsigned)large, one, 1u, cx0, y0 + 6, cx1,
					y0 + KB_CELL_H, HCU_FE_JUST_CENTER, color);
			}
		}
	}
	hcu_menu_ui_draw_text(ui, vram, packet, video, (unsigned)small, hint, (unsigned)(sizeof hint - 1u), KB_PANEL_X0,
		KB_PANEL_Y1 - 34, KB_PANEL_X1, KB_PANEL_Y1, HCU_FE_JUST_CENTER, KB_BLUE);
}
#endif
