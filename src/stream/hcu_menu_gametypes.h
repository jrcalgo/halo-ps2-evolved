#ifndef HCU_MENU_GAMETYPES_H
#define HCU_MENU_GAMETYPES_H

/* The retail EDIT GAMETYPES flow (ui.map multiplayer_setup): MP_PROFILE_SELECT (the list of game types: A edits, X
 * deletes, Y creates), MP_PROFILE_EDIT (CHANGE NAME / GAME OPTIONS / PLAYER OPTIONS / ITEM OPTIONS / INDICATOR OPTIONS /
 * SAVE CHANGES), MP_GAMETYPE_PICK (the base type), the per-type rules pages and the player / item / indicator option
 * pages, the name screen with the keyboard, the delete confirmation and the saving splash.
 *
 * This file is the model and the step: plain C, host tested (tests/hcu_menu_gametypes_main.c). The package-driven draw
 * is EE only (hcu_menu_gametypes_ui.c). Rows and value counts are table driven; the host test checks every count
 * against the retail string lists of the package. */

#include "stream/hcu_main_menu.h"
#include "stream/hcu_menu_screens.h"

/* The option screens that share the same row mechanics. */
enum hcu_gt_kind {
	HCU_GT_CTF, HCU_GT_KOTH, HCU_GT_SLAYER, HCU_GT_ODDBALL, HCU_GT_RACE, HCU_GT_PLAYER, HCU_GT_ITEM, HCU_GT_INDICATOR,
	HCU_GT_KIND_COUNT
};
#define HCU_GT_MAX_ROWS 8u
#define HCU_GT_EDIT_ROWS 6u

/* Rows of an option screen, in the retail display order. */
unsigned hcu_gt_row_count(unsigned kind);
/* Number of values the row's retail spinner has (its string list length). */
unsigned hcu_gt_row_values(unsigned kind, unsigned row);
/* The row's retail spinner index (the index into its string list) for the variant, and the same written back. The
 * variant keeps the engine's own encoding (index 1 = YES for flags, SPEED WITH BALL 0 = FAST ...); only the display
 * and the spinner index differ. set also runs the Slayer team-play type sync. */
unsigned hcu_gt_get(unsigned kind, unsigned row, const hcu_main_menu_variant *v);
void hcu_gt_set(unsigned kind, unsigned row, hcu_main_menu_variant *v, unsigned retail_index);
/* Index of the focused row's help string in the screen's `cap_*` list: the values of the rows before it plus its own
 * value (each row has one help string per value). The sum over all rows is the list length. */
unsigned hcu_gt_help_index(unsigned kind, unsigned row, const hcu_main_menu_variant *v);
unsigned hcu_gt_help_total(unsigned kind);
/* The screen (HCU_MENU_SCREEN_*) of an option kind. */
unsigned hcu_gt_kind_screen(unsigned kind);
/* The base game type (HCU_GAME_CTF .. HCU_GAME_RACE; Team Slayer is Slayer) of a variant. */
unsigned hcu_gt_base_type(const hcu_main_menu_variant *v);
/* The option kind an HCU_MAIN_MENU_PAGE_GT_* option page shows (the rules page follows the edited type); -1 when the
 * page is not an option page. */
int hcu_gt_page_kind(const hcu_main_menu_state *state);

/* Entries of the list: the five base types, then the valid saved slots of the first player's profile. */
unsigned hcu_gt_entry_count(const hcu_main_menu_state *state);
/* The selection index of entry `index` (0..4 base type, 5 + slot). */
unsigned hcu_gt_entry_selection(const hcu_main_menu_state *state, unsigned index);
/* The entry index of a selection index, or 0 when it is not in the list. */
unsigned hcu_gt_entry_of_selection(const hcu_main_menu_state *state, unsigned selection);
/* The variant and display name of a selection (a base type shows its defaults and an empty name). */
void hcu_gt_entry_variant(const hcu_main_menu_state *state, unsigned selection, hcu_main_menu_variant *out);
const char *hcu_gt_entry_name(const hcu_main_menu_state *state, unsigned selection);

/* True for the pages of this flow. */
int hcu_menu_gt_handles(unsigned page);
/* Opens the list (from the multiplayer type list's EDIT GAMETYPES row). */
void hcu_menu_gt_enter(hcu_main_menu_state *state);

/* One frame of input. `now_ms` is a monotonic millisecond clock (the saving splash closes after HCU_GT_SAVING_MS). */
#define HCU_GT_SAVING_MS 3000u
typedef struct hcu_gt_input {
	int up, down, left, right;
	int cross, start, circle, square, triangle;   /* A / A or start, B, X, Y of the retail screens */
	uint32_t now_ms;
} hcu_gt_input;
enum hcu_main_menu_action hcu_menu_gt_step(hcu_main_menu_state *state, const hcu_gt_input *in);

#endif
