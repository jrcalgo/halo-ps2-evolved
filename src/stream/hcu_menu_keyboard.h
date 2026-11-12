#ifndef HCU_MENU_KEYBOARD_H
#define HCU_MENU_KEYBOARD_H

/* On-screen keyboard for the profile and gametype name screens. Retail uses the Xbox system keyboard (not in ui.map), so
 * this is drawn from retail fonts and flat rectangles over the retail name screen. The state and step are plain C
 * (host-tested); the draw is EE only and lives in hcu_menu_keyboard.c. */

#include <stdint.h>

#define HCU_MENU_KEYBOARD_MAX 16u

enum hcu_menu_keyboard_result {
	HCU_MENU_KEYBOARD_EDITING = 0,
	HCU_MENU_KEYBOARD_ACCEPTED = 1,   /* the DONE key or Start: `text` holds the name */
	HCU_MENU_KEYBOARD_CANCELLED = 2   /* Circle with nothing to delete, or the CANCEL key: `text` is whatever was typed: the caller discards it */
};

typedef struct hcu_menu_keyboard {
	char text[HCU_MENU_KEYBOARD_MAX + 1u];
	unsigned max;       /* capacity in characters, 1..HCU_MENU_KEYBOARD_MAX (profile names 11? retail: 11 + NUL; use 11) */
	unsigned length;
	unsigned row, col;  /* focused key */
	unsigned shift;     /* 0 lower case, 1 upper case (retail names are mixed case) */
	unsigned auto_shift; /* 1 while the shift came from an empty name: the first letter typed turns it off again */
} hcu_menu_keyboard;

/* The key grid: rows 0..3 are character keys (A-J, K-T, U-Z - _ ., 0-9), row 4 holds the control keys. */
#define HCU_MENU_KEYBOARD_ROWS 5u
#define HCU_MENU_KEYBOARD_CONTROL_KEYS 5u
enum {
	HCU_MENU_KEYBOARD_KEY_SHIFT = -1,
	HCU_MENU_KEYBOARD_KEY_SPACE = -2,
	HCU_MENU_KEYBOARD_KEY_BACKSPACE = -3,
	HCU_MENU_KEYBOARD_KEY_DONE = -4,
	HCU_MENU_KEYBOARD_KEY_CANCEL = -5
};
unsigned hcu_menu_keyboard_rows(void);
unsigned hcu_menu_keyboard_cols(unsigned row);
/* The key at (row, col): its printable character for the shift state, one of the negative control codes, 0 when out of range. */
int hcu_menu_keyboard_key(unsigned row, unsigned col, unsigned shift);

/* Opens with `initial` (may be empty/NULL) and room for `max` characters. */
void hcu_menu_keyboard_open(hcu_menu_keyboard *kb, const char *initial, unsigned max);
/* One input step: D-pad moves the focused key, `cross` types it (or runs DONE / SHIFT / SPACE / BACKSPACE / CANCEL),
 * `square` backspaces, `circle` backspaces and cancels when empty, `start` accepts. */
enum hcu_menu_keyboard_result hcu_menu_keyboard_step(hcu_menu_keyboard *kb, int up, int down, int left, int right,
	int cross, int square, int circle, int start);

#ifdef _EE
#include <packet2.h>
#include "platform/video.h"
#include "stream/hcu_menu_ui.h"
/* Draws the keyboard panel and the name being typed (retail large_ui font, canvas coordinates). */
void hcu_menu_keyboard_draw(const hcu_menu_ui *ui, const hcu_menu_ui_vram *vram, packet2_t *packet,
	const video_t *video, const hcu_menu_keyboard *kb);
#endif

#endif
