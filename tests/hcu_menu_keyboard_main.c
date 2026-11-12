/* Host test for the on-screen name keyboard (src/stream/hcu_menu_keyboard.c). */
#include "stream/hcu_menu_keyboard.h"

#include <stdio.h>
#include <string.h>

static int g_fail;
#define CHECK(c) do { if (!(c)) { fprintf(stderr, "keyboard check failed line %d: %s\n", __LINE__, #c); g_fail = 1; } } while (0)

typedef enum hcu_menu_keyboard_result R;
static R step(hcu_menu_keyboard *kb, int u, int d, int l, int r, int x, int sq, int ci, int st)
{
	return hcu_menu_keyboard_step(kb, u, d, l, r, x, sq, ci, st);
}
static R nav(hcu_menu_keyboard *kb, int u, int d, int l, int r) { return step(kb, u, d, l, r, 0, 0, 0, 0); }
static R cross(hcu_menu_keyboard *kb) { return step(kb, 0, 0, 0, 0, 1, 0, 0, 0); }
static void goto_key(hcu_menu_keyboard *kb, unsigned row, unsigned col) { kb->row = row; kb->col = col; }
static R press(hcu_menu_keyboard *kb, unsigned row, unsigned col) { goto_key(kb, row, col); return cross(kb); }

int main(void)
{
	hcu_menu_keyboard kb;
	unsigned row, col;

	/* the grid: every key is a printable character or a control, 39 characters and 5 controls */
	{
		unsigned chars = 0, controls = 0;
		for (row = 0; row < hcu_menu_keyboard_rows(); ++row)
			for (col = 0; col < hcu_menu_keyboard_cols(row); ++col) {
				int k = hcu_menu_keyboard_key(row, col, 1);
				if (k < 0) ++controls; else { CHECK(k >= 0x21 && k <= 0x7e); ++chars; }
			}
		CHECK(chars == 39u && controls == 5u);
		CHECK(hcu_menu_keyboard_key(0, 0, 1) == 'A' && hcu_menu_keyboard_key(0, 0, 0) == 'a');
		CHECK(hcu_menu_keyboard_key(2, 8, 0) == '.' && hcu_menu_keyboard_key(3, 9, 0) == '9');
		CHECK(hcu_menu_keyboard_key(9, 0, 0) == 0 && hcu_menu_keyboard_key(0, 99, 0) == 0);
	}

	/* an empty name opens capitalised, the first letter turns shift off */
	hcu_menu_keyboard_open(&kb, NULL, 11);
	CHECK(kb.shift == 1 && kb.length == 0 && kb.row == 0 && kb.col == 0);
	CHECK(press(&kb, 0, 1) == HCU_MENU_KEYBOARD_EDITING);   /* B */
	CHECK(kb.shift == 0 && strcmp(kb.text, "B") == 0);
	press(&kb, 1, 4);                                       /* o */
	press(&kb, 0, 1);                                       /* b */
	CHECK(strcmp(kb.text, "Bob") == 0);

	/* the SHIFT key is a sticky toggle */
	press(&kb, 4, 0);
	CHECK(kb.shift == 1);
	press(&kb, 0, 0); press(&kb, 0, 2);
	CHECK(strcmp(kb.text, "BobAC") == 0 && kb.shift == 1);
	press(&kb, 4, 0);
	CHECK(kb.shift == 0);
	press(&kb, 3, 7); press(&kb, 2, 6); press(&kb, 2, 7); press(&kb, 2, 8);
	CHECK(strcmp(kb.text, "BobAC7-_.") == 0);
	press(&kb, 4, 1);                                       /* SPACE */
	CHECK(strcmp(kb.text, "BobAC7-_. ") == 0);

	/* backspace: the DELETE key, Square and Circle */
	press(&kb, 4, 2);
	CHECK(strcmp(kb.text, "BobAC7-_.") == 0);
	CHECK(step(&kb, 0, 0, 0, 0, 0, 1, 0, 0) == HCU_MENU_KEYBOARD_EDITING && strcmp(kb.text, "BobAC7-_") == 0);
	CHECK(step(&kb, 0, 0, 0, 0, 0, 0, 1, 0) == HCU_MENU_KEYBOARD_EDITING && strcmp(kb.text, "BobAC7-") == 0);
	CHECK(kb.length == strlen(kb.text));

	/* Circle on an empty name cancels, Square on an empty name does nothing */
	hcu_menu_keyboard_open(&kb, "", 11);
	CHECK(step(&kb, 0, 0, 0, 0, 0, 1, 0, 0) == HCU_MENU_KEYBOARD_EDITING && kb.length == 0);
	CHECK(step(&kb, 0, 0, 0, 0, 0, 0, 1, 0) == HCU_MENU_KEYBOARD_CANCELLED);
	hcu_menu_keyboard_open(&kb, "Ab", 11);
	CHECK(step(&kb, 0, 0, 0, 0, 0, 0, 1, 0) == HCU_MENU_KEYBOARD_EDITING && strcmp(kb.text, "A") == 0);
	CHECK(step(&kb, 0, 0, 0, 0, 0, 0, 1, 0) == HCU_MENU_KEYBOARD_EDITING && kb.length == 0);
	CHECK(kb.shift == 1);                                   /* an emptied name is capitalised again */
	CHECK(step(&kb, 0, 0, 0, 0, 0, 0, 1, 0) == HCU_MENU_KEYBOARD_CANCELLED);
	CHECK(press(&kb, 4, 4) == HCU_MENU_KEYBOARD_CANCELLED);

	/* max length: further characters are dropped, the initial text is cut and cleaned */
	hcu_menu_keyboard_open(&kb, "abcdefghijklmnop", 4);
	CHECK(kb.length == 4 && strcmp(kb.text, "abcd") == 0);
	press(&kb, 0, 5);
	CHECK(kb.length == 4 && strcmp(kb.text, "abcd") == 0);
	press(&kb, 4, 1);
	CHECK(kb.length == 4);
	hcu_menu_keyboard_open(&kb, "a\tb\x7f\xc3z", 11);
	CHECK(strcmp(kb.text, "abz") == 0);
	hcu_menu_keyboard_open(&kb, "x", 0);
	CHECK(kb.max == 1);
	hcu_menu_keyboard_open(&kb, NULL, 99);
	CHECK(kb.max == HCU_MENU_KEYBOARD_MAX);
	{
		unsigned i;
		for (i = 0; i < 40; ++i) press(&kb, 0, (unsigned)(i % 10));
		CHECK(kb.length == HCU_MENU_KEYBOARD_MAX && kb.text[HCU_MENU_KEYBOARD_MAX] == '\0');
	}

	/* D-pad wraps inside a row and between rows */
	hcu_menu_keyboard_open(&kb, NULL, 11);
	nav(&kb, 0, 0, 1, 0);
	CHECK(kb.row == 0 && kb.col == 9);
	nav(&kb, 0, 0, 0, 1);
	CHECK(kb.col == 0);
	nav(&kb, 1, 0, 0, 0);
	CHECK(kb.row == 4);
	nav(&kb, 0, 1, 0, 0);
	CHECK(kb.row == 0);
	goto_key(&kb, 4, 4);
	nav(&kb, 0, 0, 0, 1);
	CHECK(kb.row == 4 && kb.col == 0);
	nav(&kb, 0, 0, 1, 0);
	CHECK(kb.col == 4);
	/* the narrower rows keep the horizontal position and the cursor always stays on a key */
	for (row = 0; row < hcu_menu_keyboard_rows(); ++row)
		for (col = 0; col < hcu_menu_keyboard_cols(row); ++col) {
			unsigned i;
			goto_key(&kb, row, col);
			for (i = 0; i < 12; ++i) {
				nav(&kb, 0, 1, 0, 0);
				CHECK(kb.row < hcu_menu_keyboard_rows() && kb.col < hcu_menu_keyboard_cols(kb.row));
				CHECK(hcu_menu_keyboard_key(kb.row, kb.col, 0) != 0);
			}
		}
	goto_key(&kb, 3, 9);
	nav(&kb, 0, 1, 0, 0);
	CHECK(kb.row == 4 && kb.col == 4);                      /* digit 9 over CANCEL */
	goto_key(&kb, 4, 0);
	nav(&kb, 1, 0, 0, 0);
	CHECK(kb.row == 3 && kb.col == 0);

	/* accept: DONE and Start; an empty (or all-space) name is never accepted, spaces are trimmed */
	hcu_menu_keyboard_open(&kb, NULL, 11);
	CHECK(press(&kb, 4, 3) == HCU_MENU_KEYBOARD_EDITING);
	CHECK(step(&kb, 0, 0, 0, 0, 0, 0, 0, 1) == HCU_MENU_KEYBOARD_EDITING);
	press(&kb, 4, 1); press(&kb, 4, 1);
	CHECK(press(&kb, 4, 3) == HCU_MENU_KEYBOARD_EDITING && kb.length == 2);
	CHECK(step(&kb, 0, 0, 0, 0, 0, 0, 0, 1) == HCU_MENU_KEYBOARD_EDITING);
	press(&kb, 0, 5);                                       /* F */
	press(&kb, 4, 1);
	CHECK(step(&kb, 0, 0, 0, 0, 0, 0, 0, 1) == HCU_MENU_KEYBOARD_ACCEPTED);
	CHECK(strcmp(kb.text, "F") == 0 && kb.length == 1);
	hcu_menu_keyboard_open(&kb, "Master Chief", 11);
	CHECK(kb.length == 11 && strcmp(kb.text, "Master Chie") == 0);
	CHECK(press(&kb, 4, 3) == HCU_MENU_KEYBOARD_ACCEPTED && strcmp(kb.text, "Master Chie") == 0);

	if (!g_fail) printf("menu-keyboard-ok\n");
	return g_fail;
}
