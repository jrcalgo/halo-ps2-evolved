/* Host test of the EDIT GAMETYPES model (src/stream/hcu_menu_gametypes.c). `flow` walks the retail flow; `table` prints
 * the row tables for tests/test_hcu_menu_gametypes.py, which checks them against the retail package. */
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#include "stream/hcu_main_menu.h"
#include "stream/hcu_menu_gametypes.h"

static hcu_main_menu_state s_state;
static uint32_t s_now;

typedef struct press {
	int up, down, left, right, cross, start, circle, square, triangle;
} press;

static void feed(press p)
{
	hcu_gt_input in;
	in.up = p.up; in.down = p.down; in.left = p.left; in.right = p.right; in.cross = p.cross; in.start = p.start;
	in.circle = p.circle; in.square = p.square; in.triangle = p.triangle; in.now_ms = s_now;
	(void)hcu_menu_gt_step(&s_state, &in);
}
#define UP feed((press){ .up = 1 })
#define DOWN feed((press){ .down = 1 })
#define LEFT feed((press){ .left = 1 })
#define RIGHT feed((press){ .right = 1 })
#define A feed((press){ .cross = 1 })
#define START feed((press){ .start = 1 })
#define B feed((press){ .circle = 1 })
#define X feed((press){ .square = 1 })
#define Y feed((press){ .triangle = 1 })
#define IDLE feed((press){ 0 })
#define EXPECT(cond, code) do { if (!(cond)) { printf("flow check failed: %s (line %d)\n", #cond, __LINE__); return (code); } } while (0)

static int value_mapping(void)
{
	hcu_main_menu_variant v;
	unsigned kind, row, value;
	/* every spinner index round trips through the engine encoding and stays in range */
	for (kind = 0; kind < HCU_GT_KIND_COUNT; ++kind) {
		for (row = 0; row < hcu_gt_row_count(kind); ++row) {
			for (value = 0; value < hcu_gt_row_values(kind, row); ++value) {
				hcu_main_menu_variant_defaults(&v, kind < HCU_GT_PLAYER ? kind : HCU_GAME_SLAYER);
				hcu_gt_set(kind, row, &v, value);
				EXPECT(hcu_gt_get(kind, row, &v) == value, 10);
			}
		}
	}
	/* YES is spinner index 0 and engine value 1; SPEED WITH BALL: NORMAL 0, SLOW 1, FAST 2 against engine 1, 2, 0 */
	hcu_main_menu_variant_defaults(&v, HCU_GAME_CTF);
	EXPECT(v.ctf_assault == 0 && hcu_gt_get(HCU_GT_CTF, 0, &v) == 1, 11);
	hcu_gt_set(HCU_GT_CTF, 0, &v, 0);
	EXPECT(v.ctf_assault == 1, 12);
	hcu_main_menu_variant_defaults(&v, HCU_GAME_ODDBALL);
	EXPECT(v.oddball_speed_with_ball == 1 && hcu_gt_get(HCU_GT_ODDBALL, 2, &v) == 0, 13);
	hcu_gt_set(HCU_GT_ODDBALL, 2, &v, 2);
	EXPECT(v.oddball_speed_with_ball == 0, 14);
	/* Slayer team play drives the game type */
	hcu_main_menu_variant_defaults(&v, HCU_GAME_SLAYER);
	hcu_gt_set(HCU_GT_SLAYER, 4, &v, 0);
	EXPECT(v.teams == 1 && v.game_type == HCU_GAME_TEAM_SLAYER && hcu_gt_base_type(&v) == HCU_GAME_SLAYER, 15);
	hcu_gt_set(HCU_GT_SLAYER, 4, &v, 1);
	EXPECT(v.teams == 0 && v.game_type == HCU_GAME_SLAYER, 16);
	/* the score spinners are the old score index (CTF 1/3/5/10/15, Slayer 5..50, Race 6 values) */
	EXPECT(hcu_gt_row_values(HCU_GT_RACE, 2) == 6 && hcu_gt_row_values(HCU_GT_SLAYER, 3) == 5, 17);
	/* the help strings: one per value of every row before, then the row's own */
	hcu_main_menu_variant_defaults(&v, HCU_GAME_CTF);
	EXPECT(hcu_gt_help_index(HCU_GT_CTF, 0, &v) == 1 && hcu_gt_help_index(HCU_GT_CTF, 1, &v) == 2, 18);
	EXPECT(hcu_gt_help_total(HCU_GT_CTF) == 17 && hcu_gt_help_total(HCU_GT_ODDBALL) == 39 &&
		hcu_gt_help_total(HCU_GT_PLAYER) == 28, 19);
	return 0;
}

static int builtin_defaults(void)
{
	/* the five builtin entries are the same rules the lobby always produced */
	hcu_main_menu_variant d, e;
	unsigned t;
	hcu_main_menu_state_init(&s_state);
	EXPECT(hcu_gt_entry_count(&s_state) == 5, 20);
	for (t = 0; t < 5u; ++t) {
		hcu_main_menu_variant_defaults(&d, t);
		hcu_gt_entry_variant(&s_state, t, &e);
		EXPECT(memcmp(&d, &e, sizeof d) == 0 && e.valid && e.game_type == t && e.time_limit == 0, 21);
	}
	return 0;
}

static int flow(void)
{
	unsigned i;
	hcu_main_menu_state_init(&s_state);
	s_now = 1000;
	/* the type list's EDIT GAMETYPES row opens the list */
	s_state.page = HCU_MAIN_MENU_PAGE_TYPE;
	s_state.row = HCU_MAIN_MENU_TYPE_EDIT_GAMETYPES;
	(void)hcu_main_menu_step(&s_state, 0, 0, 0, 0, 1, 0);
	EXPECT(s_state.page == HCU_MAIN_MENU_PAGE_GT_LIST && s_state.gt.pos == 0, 30);
	RIGHT; EXPECT(s_state.gt.pos == 1, 31);
	LEFT; LEFT; EXPECT(s_state.gt.pos == 4, 32);   /* wraps over the five builtin entries */
	/* the builtin game types cannot be deleted */
	X; EXPECT(s_state.page == HCU_MAIN_MENU_PAGE_GT_LIST, 33);
	/* Y creates a new game type and opens the editor on CHANGE NAME */
	Y;
	EXPECT(s_state.page == HCU_MAIN_MENU_PAGE_GT_EDIT && s_state.row == 0 && s_state.gt.source == 0xFF &&
		s_state.gt.edit.game_type == HCU_GAME_SLAYER, 34);
	/* GAME OPTIONS: the type list opens on the current type; ODDBALL, then the rules page */
	DOWN; A;
	EXPECT(s_state.page == HCU_MAIN_MENU_PAGE_GT_PICK && s_state.row == HCU_GAME_SLAYER, 35);
	DOWN; A;
	EXPECT(s_state.page == HCU_MAIN_MENU_PAGE_GT_RULES && s_state.gt.edit.game_type == HCU_GAME_ODDBALL &&
		hcu_gt_page_kind(&s_state) == HCU_GT_ODDBALL, 36);
	for (i = 0; i < 6u; ++i) DOWN;
	RIGHT;   /* MINUTES/POINTS TO WIN 2 -> 5 */
	EXPECT(s_state.gt.work.score_index == 2 && s_state.gt.edit.score_index == 1, 37);
	B;   /* B leaves without the change */
	EXPECT(s_state.page == HCU_MAIN_MENU_PAGE_GT_PICK && s_state.gt.edit.score_index == 1, 38);
	A;
	for (i = 0; i < 6u; ++i) DOWN;
	RIGHT; RIGHT;
	DOWN;    /* TEAM PLAY: NO -> YES by LEFT (wraps over two values) */
	EXPECT(s_state.row == 7 && s_state.gt.work.teams == 0, 39);
	LEFT;
	EXPECT(s_state.gt.work.teams == 1, 40);
	A;       /* A accepts every change of the page and goes back to the type list */
	EXPECT(s_state.page == HCU_MAIN_MENU_PAGE_GT_PICK && s_state.gt.edit.score_index == 3 && s_state.gt.edit.teams == 1, 41);
	B;
	EXPECT(s_state.page == HCU_MAIN_MENU_PAGE_GT_EDIT && s_state.row == 1, 42);
	/* PLAYER OPTIONS: NUMBER OF LIVES INFINITE -> 1, accept with Start */
	DOWN; A;
	EXPECT(s_state.page == HCU_MAIN_MENU_PAGE_GT_PLAYER && hcu_gt_page_kind(&s_state) == HCU_GT_PLAYER, 43);
	RIGHT; START;
	EXPECT(s_state.page == HCU_MAIN_MENU_PAGE_GT_EDIT && s_state.row == 2 && s_state.gt.edit.lives == 1, 44);
	/* ITEM OPTIONS and INDICATOR OPTIONS open, B discards */
	DOWN; A; EXPECT(s_state.page == HCU_MAIN_MENU_PAGE_GT_ITEM, 45);
	RIGHT; B; EXPECT(s_state.page == HCU_MAIN_MENU_PAGE_GT_EDIT && s_state.row == 3 && s_state.gt.edit.infinite_grenades == 0, 46);
	DOWN; A; EXPECT(s_state.page == HCU_MAIN_MENU_PAGE_GT_INDICATOR, 47);
	B; EXPECT(s_state.page == HCU_MAIN_MENU_PAGE_GT_EDIT && s_state.row == 4, 48);
	/* CHANGE NAME opens the keyboard; type "Ab", DONE */
	for (i = 0; i < 4u; ++i) UP;
	EXPECT(s_state.row == 0, 49);
	A; EXPECT(s_state.page == HCU_MAIN_MENU_PAGE_GT_NAME, 50);
	A;                                  /* the first key (A, upper case on an empty name) */
	RIGHT; A;                           /* b */
	START;
	EXPECT(s_state.page == HCU_MAIN_MENU_PAGE_GT_EDIT && strcmp(s_state.gt.edit_name, "Ab") == 0, 51);
	A; B;                               /* the keyboard's circle on a name with text backspaces, then cancels when empty */
	EXPECT(s_state.page == HCU_MAIN_MENU_PAGE_GT_NAME && strcmp(s_state.gt.keyboard.text, "A") == 0, 52);
	B; B; EXPECT(s_state.page == HCU_MAIN_MENU_PAGE_GT_EDIT && strcmp(s_state.gt.edit_name, "Ab") == 0, 53);
	/* SAVE CHANGES: the splash shows for three seconds, then the list opens on the saved game type */
	for (i = 0; i < 5u; ++i) DOWN;
	EXPECT(s_state.row == 5, 54);
	A;
	EXPECT(s_state.page == HCU_MAIN_MENU_PAGE_GT_SAVING && s_state.gt.dirty, 55);
	EXPECT(s_state.saved_variants[0][0].valid && s_state.saved_variants[0][0].game_type == HCU_GAME_ODDBALL &&
		s_state.saved_variants[0][0].lives == 1 && s_state.saved_variants[0][0].score_index == 3 &&
		s_state.saved_variants[0][0].teams == 1 && strcmp(hcu_main_menu_gametype_name(&s_state, 0), "Ab") == 0, 56);
	s_now += HCU_GT_SAVING_MS - 1u; IDLE;
	EXPECT(s_state.page == HCU_MAIN_MENU_PAGE_GT_SAVING, 57);
	s_now += 1u; IDLE;
	EXPECT(s_state.page == HCU_MAIN_MENU_PAGE_GT_LIST && hcu_gt_entry_count(&s_state) == 6 && s_state.gt.pos == 5, 58);
	/* editing it again keeps the slot and the name */
	A; EXPECT(s_state.page == HCU_MAIN_MENU_PAGE_GT_EDIT && s_state.gt.source == 5 && strcmp(s_state.gt.edit_name, "Ab") == 0, 59);
	EXPECT(s_state.gt.edit.game_type == HCU_GAME_ODDBALL && s_state.gt.edit.score_index == 3, 60);
	B; EXPECT(s_state.page == HCU_MAIN_MENU_PAGE_GT_LIST && s_state.gt.pos == 5, 61);
	/* editing a builtin saves a copy in a free slot under a generated name */
	s_state.gt.pos = 0; A; for (i = 0; i < 5u; ++i) DOWN; A; s_now += HCU_GT_SAVING_MS; IDLE;
	EXPECT(s_state.page == HCU_MAIN_MENU_PAGE_GT_LIST && hcu_gt_entry_count(&s_state) == 7 &&
		s_state.saved_variants[0][1].valid && s_state.saved_variants[0][1].game_type == HCU_GAME_CTF &&
		strcmp(hcu_main_menu_gametype_name(&s_state, 1), "Custom 2") == 0, 62);
	/* X asks first; B keeps it, A deletes it; the session falls back to Slayer when it used the deleted type */
	s_state.session.variant_index = HCU_MAIN_MENU_BUILTIN_TYPE_COUNT + 0u;
	s_state.gt.pos = 5; X;
	EXPECT(s_state.page == HCU_MAIN_MENU_PAGE_GT_DELETE, 63);
	B; EXPECT(s_state.page == HCU_MAIN_MENU_PAGE_GT_LIST && s_state.saved_variants[0][0].valid, 64);
	X; A;
	EXPECT(s_state.page == HCU_MAIN_MENU_PAGE_GT_LIST && !s_state.saved_variants[0][0].valid &&
		hcu_gt_entry_count(&s_state) == 6 && s_state.gt.dirty && !*hcu_main_menu_gametype_name(&s_state, 0) &&
		s_state.session.variant_index == HCU_GAME_SLAYER, 65);
	/* the profile owns its game types: another profile does not see them */
	s_state.port_profile[0] = 1;
	EXPECT(hcu_gt_entry_count(&s_state) == 5, 66);
	s_state.port_profile[0] = 0;
	/* all sixteen slots used: Y does nothing and SAVE CHANGES of a builtin returns to the list */
	for (i = 0; i < HCU_MAIN_MENU_SAVED_VARIANT_COUNT; ++i) s_state.saved_variants[0][i].valid = 1;
	s_state.gt.pos = 0; Y;
	EXPECT(s_state.page == HCU_MAIN_MENU_PAGE_GT_LIST, 67);
	/* B on the list returns to the type list on EDIT GAMETYPES */
	B;
	EXPECT(s_state.page == HCU_MAIN_MENU_PAGE_TYPE && s_state.row == HCU_MAIN_MENU_TYPE_EDIT_GAMETYPES, 68);
	return 0;
}

static int table(void)
{
	unsigned kind, row;
	for (kind = 0; kind < HCU_GT_KIND_COUNT; ++kind) {
		printf("kind %u screen %u rows %u help %u\n", kind, hcu_gt_kind_screen(kind), hcu_gt_row_count(kind),
			hcu_gt_help_total(kind));
		for (row = 0; row < hcu_gt_row_count(kind); ++row) printf("row %u %u %u\n", kind, row, hcu_gt_row_values(kind, row));
	}
	return 0;
}

int main(int argc, char **argv)
{
	int result;
	if (argc > 1 && !strcmp(argv[1], "table")) return table();
	result = value_mapping();
	if (!result) result = builtin_defaults();
	if (!result) result = flow();
	if (result) { printf("gametypes-fail %d\n", result); return result; }
	printf("gametypes-ok\n");
	return 0;
}
