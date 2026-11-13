#include "stream/hcu_menu_pages.h"
#include "stream/hcu_menu_gametypes.h"
#include "stream/hcu_menu_gametypes_ui.h"
#include "stream/hcu_menu_link.h"
#include "stream/hcu_menu_settings.h"
#include "stream/hcu_menu_settings_ui.h"

#ifdef _EE
#include <stdio.h>
#include <string.h>

enum {
	T_BUILD_NUMBER, T_BLUELINE, T_MP_PIC, T_MP_TEXT, T_JOIN_TEXT, T_JOIN_PAD, T_PROFILE_PIC, T_PROFILE_PIC_DONE,
	T_PROFILE_SPINNER, T_PROFILE_DONE_NAME, T_PANEL_BKD, T_HEADER_TEAMS, T_CHOOSE_TEAMS, T_AUTOSTART_LABEL,
	T_AUTOSTART_TEXT, T_MACHINE_NAME, T_XBOX, T_PAD, T_PLAYER_NAME, T_TEAM_SPINNER, T_DELAY_BUTTON, T_DELAY_TEXT,
	T_GAME_PIC, T_MAP_PIC, T_MAP_TEXT, T_RULES_TEXT, T_MODE_TEXT, T_COUNT_TEXT, T_SCORE_VALUE, T_SCORE_TYPE,
	T_MAP_NAME, T_MAP_PICTURE = T_MAP_NAME + 3, T_MAP_DATA = T_MAP_PICTURE + 3, T_GT_NAME = T_MAP_DATA + 3,
	T_GT_PICTURE = T_GT_NAME + 3, T_GT_DATA = T_GT_PICTURE + 3, T_GT_LOCKED = T_GT_DATA + 3, T_COUNT
};
typedef char pages_tag_table_fits[T_COUNT <= HCU_MENU_PAGES_TAGS ? 1 : -1];

static const char *const k_tag_names[T_COUNT] = {
	"build_number", "blueline", "multiplayer_options_pic", "multiplayer_options_txt", "press_start_to_join",
	"press_start_to_join_controller", "qtr_screen_profile_color_pic", "qtr_screen_profile_color_pic_selected",
	"qtr_screen_profile_spinner", "qtr_screen_profile_selected_name", "qtr_screen_start2join", "header_select_teams",
	"choose_teams_text", "autostart_label", "autostart_text", "local_machine_name", "xbox_graphic", "controller_graphic",
	"local_player_name", "team_spinner", "x_butn", "=delay_game", "game_type_graphic", "mp_map_graphic",
	"map_name_text_box", "ruleset_text_box", "teams_text_box", "number_of_players_text_box",
	"score_limit_value_text_box", "score_limit_type_text_box",
	"mp_map_left_name", "mp_map_center_name", "mp_map_right_name",
	"mp_map_left_pic", "mp_map_center_pic", "mp_map_right_pic",
	"mp_map_left_data", "mp_map_center_data", "mp_map_right_data",
	"gametype_left_name", "gametype_center_name", "gametype_right_name",
	"gametype_left_pic", "gametype_center_pic", "gametype_right_pic",
	"gametype_left_data", "gametype_center_data", "gametype_right_data",
	"locked_gametype_icon"
};
typedef char pages_tag_names_fit[(sizeof(k_tag_names) / sizeof(k_tag_names[0])) == T_COUNT ? 1 : -1];

/* Strings of multiplayer_game_text (the retail pregame text list). */
enum {
	GT_CTF = 3, GT_SLAYER = 4, GT_ODDBALL = 5, GT_KING = 6, GT_RACE = 7, GT_TEAM_GAME = 12, GT_FREE_FOR_ALL = 13,
	GT_CAPTURES = 22, GT_MINUTES = 23, GT_FRAGS = 24, GT_LAPS = 25
};
/* retail multiplayer_options: the type list rows are coop, split screen, system link, edit game types */
enum { TYPE_ITEM_COOP = 0, TYPE_ITEM_SPLIT = 1 };
/* mp_options is drawn closed up: the hidden cooperative row leaves a gap this tall (canvas pixels) */
#define TYPE_GAP_CLOSE 33
/* controller_graphix frames: 0 unplugged, 1 plugged in, then three per controller number (lit blue, dark blue, red) */
enum { PAD_UNPLUGGED = 0, PAD_PLUGGED = 1, PAD_PLAYER_BASE = 3 };
#define COLOR_UNKNOWN_FRAME 18
#define PREGAME_ROW_TOP 205
#define PREGAME_ROW_PITCH 48

typedef struct page_ctx {
	hcu_menu_pages *pages;
	const hcu_main_menu_state *state;
	unsigned connected;
	unsigned port;           /* the panel being drawn (split-screen panels) */
	int panel_x, panel_y;
	unsigned rows;           /* pregame: number of player rows */
	unsigned row_port[4];    /* pregame: port shown on each row */
	char text[160];
} page_ctx;

static int is_tag(const hcu_menu_pages *pages, const hcu_fe_op *op, unsigned id)
{
	return pages->tag[id] >= 0 && (int)op->tag == pages->tag[id];
}

static unsigned wrap_step(unsigned value, int step, unsigned count)
{
	if (step < 0) return value ? value - 1u : count - 1u;
	return value + 1u < count ? value + 1u : 0u;
}

static unsigned frame_clamp(const hcu_menu_pages *pages, int bitmap, unsigned frame)
{
	const hcu_fe_bitmap *bm = &pages->ui.bitmaps[bitmap];
	return frame < bm->frame_count ? frame : (unsigned)bm->frame_count - 1u;
}

static void set_text(page_ctx *c, hcu_menu_ui_override *o, const char *text, unsigned length)
{
	if (length >= sizeof(c->text)) length = (unsigned)sizeof(c->text) - 1u;
	memcpy(c->text, text, length);
	c->text[length] = '\0';
	o->has_text = 1;
	o->text = c->text;
	o->text_length = length;
}

static void set_list_text(page_ctx *c, hcu_menu_ui_override *o, int list, unsigned index)
{
	unsigned length = 0;
	const char *s;
	if (list < 0) return;
	s = hcu_menu_ui_string(&c->pages->ui, (unsigned)list, index, &length);
	if (s) set_text(c, o, s, length);
}

/* A name that is wider than its box breaks at the space nearest the middle (the retail boxes are two lines tall). */
static void set_name_text(page_ctx *c, hcu_menu_ui_override *o, const hcu_fe_op *op, const char *text, unsigned length)
{
	unsigned i, best = 0, width;
	set_text(c, o, text, length);
	width = (unsigned)(op->x1 - op->x0);
	if (hcu_menu_ui_text_width(&c->pages->ui, op->font, c->text, o->text_length) <= width) return;
	for (i = 1; i + 1u < o->text_length; ++i) {
		if (c->text[i] != ' ') continue;
		if (!best || (i > o->text_length / 2u ? i - o->text_length / 2u : o->text_length / 2u - i) <
			(best > o->text_length / 2u ? best - o->text_length / 2u : o->text_length / 2u - best)) best = i;
	}
	if (best) c->text[best] = '\n';
}

static void profile_name(char out[HCU_MAIN_MENU_PROFILE_NAME_LENGTH + 1], const hcu_main_menu_profile *profile)
{
	int i;
	memcpy(out, profile->name, HCU_MAIN_MENU_PROFILE_NAME_LENGTH);
	out[HCU_MAIN_MENU_PROFILE_NAME_LENGTH] = '\0';
	for (i = HCU_MAIN_MENU_PROFILE_NAME_LENGTH - 1; i >= 0 && out[i] == ' '; --i) out[i] = '\0';
	if (!out[0]) strcpy(out, "UNNAMED");
}

static int port_is_guest(const hcu_main_menu_state *state, unsigned port)
{
	return (state->guest_mask >> port) & 1u;
}

static void set_port_name(page_ctx *c, hcu_menu_ui_override *o, unsigned port)
{
	char name[HCU_MAIN_MENU_PROFILE_NAME_LENGTH + 1];
	if (port_is_guest(c->state, port)) strcpy(name, "GUEST");
	else profile_name(name, &c->state->profiles[c->state->port_profile[port] % HCU_MAIN_MENU_PROFILE_COUNT]);
	set_text(c, o, name, (unsigned)strlen(name));
}

static unsigned port_color_frame(const hcu_main_menu_state *state, unsigned port)
{
	if (port_is_guest(state, port)) return COLOR_UNKNOWN_FRAME;
	return state->profiles[state->port_profile[port] % HCU_MAIN_MENU_PROFILE_COUNT].color % HCU_MAIN_MENU_COLOR_COUNT;
}

/* ---- game type and map facts ---- */

/* The base type (0..4) and team flag of a selection index of the game type list. */
static void selection_info(const hcu_main_menu_state *state, unsigned selection, unsigned *type, unsigned *teams,
	int *saved_slot)
{
	const hcu_main_menu_variant *saved = state->saved_variants[state->port_profile[0] % HCU_MAIN_MENU_PROFILE_COUNT];
	unsigned t, tm;
	*saved_slot = -1;
	if (selection == state->session.variant_index) {
		t = state->session.variant.game_type; tm = state->session.variant.teams;
	} else if (selection < HCU_MAIN_MENU_BUILTIN_TYPE_COUNT) {
		t = selection; tm = selection == HCU_GAME_CTF;
	} else {
		unsigned slot = selection - HCU_MAIN_MENU_BUILTIN_TYPE_COUNT;
		if (slot >= HCU_MAIN_MENU_SAVED_VARIANT_COUNT) slot = 0;
		t = saved[slot].game_type; tm = saved[slot].teams;
	}
	if (selection >= HCU_MAIN_MENU_BUILTIN_TYPE_COUNT) *saved_slot = (int)(selection - HCU_MAIN_MENU_BUILTIN_TYPE_COUNT);
	if (t == HCU_GAME_TEAM_SLAYER) { t = HCU_GAME_SLAYER; tm = 1; }
	*type = t < HCU_MAIN_MENU_BUILTIN_TYPE_COUNT ? t : HCU_GAME_SLAYER;
	*teams = tm != 0;
}

static unsigned type_text_index(unsigned type)
{
	static const uint8_t index[HCU_MAIN_MENU_BUILTIN_TYPE_COUNT] = { GT_CTF, GT_KING, GT_SLAYER, GT_ODDBALL, GT_RACE };
	return index[type];
}

static void game_type_name(page_ctx *c, hcu_menu_ui_override *o, const hcu_fe_op *op, unsigned selection)
{
	unsigned type, teams, length = 0;
	int slot;
	const char *s;
	selection_info(c->state, selection, &type, &teams, &slot);
	if (slot >= 0) {
		char name[24];
		(void)snprintf(name, sizeof name, "Saved %d", slot + 1);
		set_name_text(c, o, op, name, (unsigned)strlen(name));
		return;
	}
	s = hcu_menu_ui_string(&c->pages->ui, (unsigned)c->pages->list_game_text, type_text_index(type), &length);
	if (s) set_name_text(c, o, op, s, length);
}

/* The retail description list (game_variant_descriptions) has "Custom Game Type / type / teams" strings in pairs. */
static void game_type_data(page_ctx *c, hcu_menu_ui_override *o, unsigned selection)
{
	static const uint8_t first[HCU_MAIN_MENU_BUILTIN_TYPE_COUNT] = { 0, 6, 2, 4, 8 };
	unsigned type, teams;
	int slot;
	selection_info(c->state, selection, &type, &teams, &slot);
	set_list_text(c, o, c->pages->list_variant_text, first[type] + (type != HCU_GAME_CTF && teams ? 1u : 0u));
}

static void score_text(const hcu_main_menu_variant *v, char *out, size_t size)
{
	static const unsigned ctf[5] = { 1, 3, 5, 10, 15 }, general[5] = { 1, 2, 5, 10, 15 }, slayer[5] = { 5, 10, 15, 25, 50 },
		race[6] = { 1, 3, 5, 10, 15, 25 };
	unsigned value;
	switch (v->game_type) {
	case HCU_GAME_CTF: value = ctf[v->score_index % 5u]; break;
	case HCU_GAME_RACE: value = race[v->score_index % 6u]; break;
	case HCU_GAME_SLAYER: case HCU_GAME_TEAM_SLAYER: value = slayer[v->score_index % 5u]; break;
	default: value = general[v->score_index % 5u]; break;
	}
	(void)snprintf(out, size, "%u", value);
}

static unsigned score_type_index(unsigned game_type)
{
	switch (game_type) {
	case HCU_GAME_CTF: return GT_CAPTURES;
	case HCU_GAME_RACE: return GT_LAPS;
	case HCU_GAME_SLAYER: case HCU_GAME_TEAM_SLAYER: return GT_FRAGS;
	default: return GT_MINUTES;
	}
}

/* ---- hooks ---- */

static int hook_title(void *user, const hcu_fe_op *op, hcu_menu_ui_override *o)
{
	page_ctx *c = (page_ctx *)user;
	/* Retail offers LOAD CAMPAIGN and GAME DEMOS too; this port has neither, and the build number is a debug aid. */
	if (op->item == 0 || op->item == 3 || is_tag(c->pages, op, T_BUILD_NUMBER)) { o->hide = 1; return 1; }
	/* The items are pictures; their text ops are the focused row's caption, which the picture already shows. */
	if (op->kind == HCU_FE_OP_TEXT) { o->hide = 1; return 1; }
	return 0;
}

static int hook_type(void *user, const hcu_fe_op *op, hcu_menu_ui_override *o)
{
	page_ctx *c = (page_ctx *)user;
	hcu_menu_pages *pages = c->pages;
	unsigned item = c->state->row + TYPE_ITEM_SPLIT;
	if (op->item == TYPE_ITEM_COOP) { o->hide = 1; return 1; }
	if (op->item > TYPE_ITEM_COOP || is_tag(pages, op, T_BLUELINE)) {
		o->dy = -TYPE_GAP_CLOSE;
		if (op->item == TYPE_ITEM_SPLIT && op->kind == HCU_FE_OP_BITMAP) o->bitmap = pages->bitmap_top_item + 1;
		return 1;
	}
	if (is_tag(pages, op, T_MP_PIC)) { o->frame = (int)frame_clamp(pages, pages->bitmap_options, item); return 1; }
	if (is_tag(pages, op, T_MP_TEXT)) { set_list_text(c, o, pages->list_descriptions, item); return 1; }
	return 0;
}

static unsigned panel_of(const hcu_menu_pages *pages, const hcu_fe_op *op)
{
	unsigned p;
	for (p = 0; p < 4u; ++p)
		if (op->x0 >= pages->panel_x[p] && op->x0 < pages->panel_x[p] + 255 && op->y0 >= pages->panel_y[p] &&
			op->y0 < pages->panel_y[p] + 165) return p;
	return 4u;
}

static unsigned join_pad_frame(unsigned connected, unsigned port)
{
	return (connected >> port) & 1u ? PAD_PLUGGED : PAD_UNPLUGGED;
}

static int hook_join(void *user, const hcu_fe_op *op, hcu_menu_ui_override *o)
{
	page_ctx *c = (page_ctx *)user;
	unsigned port;
	if (!is_tag(c->pages, op, T_JOIN_TEXT) && !is_tag(c->pages, op, T_JOIN_PAD)) return 0;
	port = panel_of(c->pages, op);
	if (port >= 4u) return 0;
	/* a joined controller's panel shows its profile spinner instead of the invitation */
	if ((c->state->joined_mask >> port) & 1u) { o->hide = 1; return 1; }
	if (is_tag(c->pages, op, T_JOIN_PAD)) o->frame = (int)join_pad_frame(c->connected, port);
	return 1;
}

static int hook_panel(void *user, const hcu_fe_op *op, hcu_menu_ui_override *o)
{
	page_ctx *c = (page_ctx *)user;
	hcu_menu_pages *pages = c->pages;
	o->dx = c->panel_x;
	o->dy = c->panel_y;
	if (op->kind == HCU_FE_OP_BITMAP && (is_tag(pages, op, T_PROFILE_PIC) || is_tag(pages, op, T_PROFILE_PIC_DONE)))
		o->frame = (int)frame_clamp(pages, pages->bitmap_colors, port_color_frame(c->state, c->port));
	else if (op->kind == HCU_FE_OP_TEXT && (is_tag(pages, op, T_PROFILE_SPINNER) || is_tag(pages, op, T_PROFILE_DONE_NAME)))
		set_port_name(c, o, c->port);
	return 1;
}

static int hook_maps(void *user, const hcu_fe_op *op, hcu_menu_ui_override *o)
{
	page_ctx *c = (page_ctx *)user;
	hcu_menu_pages *pages = c->pages;
	unsigned pos, map;
	if (op->item < 0 || op->item > 2) return 0;
	pos = (unsigned)op->item;
	map = c->state->session.map;
	if (pos == 0) map = wrap_step(map, -1, HCU_MAIN_MENU_MAP_COUNT);
	else if (pos == 2) map = wrap_step(map, 1, HCU_MAIN_MENU_MAP_COUNT);
	if (is_tag(pages, op, T_MAP_NAME + pos)) {
		unsigned length = 0;
		const char *name = hcu_menu_ui_string(&pages->ui, (unsigned)pages->list_map_names, map, &length);
		if (name) set_name_text(c, o, op, name, length);
	} else if (is_tag(pages, op, T_MAP_PICTURE + pos)) {
		const hcu_fe_bitmap *bm = &pages->ui.bitmaps[op->a];
		o->frame = (int)(map < bm->frame_count ? map : bm->frame_count - 1u);
	} else if (is_tag(pages, op, T_MAP_DATA + pos)) set_list_text(c, o, pages->list_map_data, map);
	else return 0;
	return 1;
}

static int hook_gametypes(void *user, const hcu_fe_op *op, hcu_menu_ui_override *o)
{
	page_ctx *c = (page_ctx *)user;
	hcu_menu_pages *pages = c->pages;
	unsigned pos, selection, type, teams;
	int slot;
	if (op->item < 0 || op->item > 2) return 0;
	pos = (unsigned)op->item;
	selection = c->state->session.variant_index;
	if (pos == 0) selection = hcu_main_menu_variant_neighbor(c->state, -1);
	else if (pos == 2) selection = hcu_main_menu_variant_neighbor(c->state, 1);
	if (is_tag(pages, op, T_GT_LOCKED)) { o->hide = 1; return 1; }
	if (is_tag(pages, op, T_GT_NAME + pos)) game_type_name(c, o, op, selection);
	else if (is_tag(pages, op, T_GT_PICTURE + pos)) {
		selection_info(c->state, selection, &type, &teams, &slot);
		o->frame = (int)frame_clamp(pages, op->a, type);
	} else if (is_tag(pages, op, T_GT_DATA + pos)) game_type_data(c, o, selection);
	else return 0;
	return 1;
}

static unsigned pregame_pad_frame(const hcu_main_menu_state *state, unsigned port)
{
	unsigned frame = PAD_PLAYER_BASE + port * 3u;
	if (state->session.variant.teams) frame += (state->port_team[port] & 1u) ? 1u : 2u;
	return frame;
}

static int hook_pregame(void *user, const hcu_fe_op *op, hcu_menu_ui_override *o)
{
	page_ctx *c = (page_ctx *)user;
	hcu_menu_pages *pages = c->pages;
	const hcu_main_menu_state *state = c->state;
	const hcu_main_menu_variant *v = &state->session.variant;
	unsigned type, teams, row = 0, port = 0, has_row;
	int slot;
	char number[16];
	has_row = is_tag(pages, op, T_PAD) || is_tag(pages, op, T_PLAYER_NAME) || is_tag(pages, op, T_TEAM_SPINNER);
	if (has_row) {
		row = (unsigned)((op->y0 - PREGAME_ROW_TOP) / PREGAME_ROW_PITCH);
		if (row >= c->rows) { o->hide = 1; return 1; }
		port = c->row_port[row];
	}
	if (is_tag(pages, op, T_HEADER_TEAMS)) { o->frame = v->teams ? 0 : 1; return 1; }
	if (is_tag(pages, op, T_XBOX)) { o->frame = 1; return 1; }
	if (is_tag(pages, op, T_MACHINE_NAME)) { set_text(c, o, "PLAYSTATION 2", 13); return 1; }
	if (is_tag(pages, op, T_PAD)) { o->frame = (int)pregame_pad_frame(state, port); return 1; }
	if (is_tag(pages, op, T_PLAYER_NAME)) { set_port_name(c, o, port); return 1; }
	if (is_tag(pages, op, T_TEAM_SPINNER)) {
		if (!v->teams) { o->hide = 1; return 1; }
		if (op->kind == HCU_FE_OP_TEXT) set_list_text(c, o, pages->list_teams, state->port_team[port] & 1u);
		return 1;
	}
	if (is_tag(pages, op, T_CHOOSE_TEAMS)) { if (!v->teams) o->hide = 1; return 1; }
	/* the retail "Game Start in: 0:03" shows while the start countdown runs; a local game has no delay button */
	if (is_tag(pages, op, T_AUTOSTART_LABEL) || is_tag(pages, op, T_AUTOSTART_TEXT)) {
		const unsigned seconds = hcu_main_menu_start_seconds(state);
		if (!seconds) { o->hide = 1; return 1; }
		if (is_tag(pages, op, T_AUTOSTART_TEXT)) {
			(void)snprintf(number, sizeof number, "0:%02u", seconds);
			set_text(c, o, number, (unsigned)strlen(number));
		}
		return 1;
	}
	if (is_tag(pages, op, T_DELAY_BUTTON) || is_tag(pages, op, T_DELAY_TEXT)) { o->hide = 1; return 1; }
	selection_info(state, state->session.variant_index, &type, &teams, &slot);
	if (is_tag(pages, op, T_GAME_PIC)) { o->frame = (int)frame_clamp(pages, op->a, type); return 1; }
	if (is_tag(pages, op, T_MAP_PIC)) { o->frame = (int)frame_clamp(pages, op->a, state->session.map); return 1; }
	if (is_tag(pages, op, T_MAP_TEXT)) { set_list_text(c, o, pages->list_map_names, state->session.map); return 1; }
	if (is_tag(pages, op, T_RULES_TEXT)) { game_type_name(c, o, op, state->session.variant_index); return 1; }
	if (is_tag(pages, op, T_MODE_TEXT)) { set_list_text(c, o, pages->list_game_text, v->teams ? GT_TEAM_GAME : GT_FREE_FOR_ALL); return 1; }
	if (is_tag(pages, op, T_COUNT_TEXT)) {
		(void)snprintf(number, sizeof number, "%u", (unsigned)state->player_count);
		set_text(c, o, number, (unsigned)strlen(number));
		return 1;
	}
	if (is_tag(pages, op, T_SCORE_VALUE)) {
		score_text(v, number, sizeof number);
		set_text(c, o, number, (unsigned)strlen(number));
		return 1;
	}
	if (is_tag(pages, op, T_SCORE_TYPE)) { set_list_text(c, o, pages->list_game_text, score_type_index(v->game_type)); return 1; }
	return 0;
}

/* ---- setup ---- */

static const unsigned k_join_screens[3] = {
	HCU_MENU_SCREEN_SPLIT_JOIN, HCU_MENU_SCREEN_SPLIT_PROFILE_SELECT, HCU_MENU_SCREEN_SPLIT_PROFILE_SELECTED
};
/* the system link join is the same four panels under its own screen */
static const unsigned k_link_join_screens[3] = {
	HCU_MENU_SCREEN_LINK_JOIN, HCU_MENU_SCREEN_SPLIT_PROFILE_SELECT, HCU_MENU_SCREEN_SPLIT_PROFILE_SELECTED
};

static int op_list(const hcu_menu_pages *pages, unsigned screen, int tag)
{
	unsigned count = 0, i;
	const hcu_fe_op *ops = hcu_menu_ui_screen_ops(&pages->ui, screen, &count);
	for (i = 0; ops && i < count; ++i)
		if ((int)ops[i].tag == tag && ops[i].kind == HCU_FE_OP_TEXT && ops[i].a != HCU_FE_NONE) return (int)ops[i].a;
	return -1;
}

int hcu_menu_pages_open(hcu_menu_pages *pages, uint32_t package_bytes, hcu_menu_ui_read_fn read, void *read_user,
	const hcu_menu_ui_vram *vram, const video_t *video, void *dma_storage, size_t dma_bytes)
{
	unsigned i, count = 0, panels = 0;
	const hcu_fe_op *ops;
	memset(pages, 0, sizeof(*pages));
	pages->vram = *vram;
	pages->resident = pages->failed = HCU_MENU_PAGES_NONE;
	if (hcu_menu_ui_open_stream(&pages->ui, package_bytes, read, read_user)) return -1;
	if (hcu_menu_ui_plan_init(&pages->plan, &pages->ui, vram->pool_pages, vram->clut_slots)) {
		hcu_menu_ui_close(&pages->ui);
		return -1;
	}
	for (i = 0; i < T_COUNT; ++i) pages->tag[i] = hcu_menu_ui_find_name(&pages->ui, k_tag_names[i]);
	pages->bitmap_top_item = hcu_menu_ui_find_bitmap(&pages->ui, "list_item_bkd_top");
	pages->bitmap_options = hcu_menu_ui_find_bitmap(&pages->ui, "mp_options");
	pages->bitmap_colors = hcu_menu_ui_find_bitmap(&pages->ui, "colors_sm");
	pages->bitmap_controllers = hcu_menu_ui_find_bitmap(&pages->ui, "controller_graphix");
	pages->list_descriptions = hcu_menu_ui_find_list(&pages->ui, "multiplayer_option_descriptions");
	pages->list_game_text = hcu_menu_ui_find_list(&pages->ui, "multiplayer_game_text");
	pages->list_teams = hcu_menu_ui_find_list(&pages->ui, "teams");
	pages->list_variant_text = hcu_menu_ui_find_list(&pages->ui, "game_variant_descriptions");
	/* the multiplayer map names and data are the lists the map screen's own text ops carry */
	pages->list_map_names = op_list(pages, HCU_MENU_SCREEN_MAP_SELECT, pages->tag[T_MAP_NAME + 1]);
	pages->list_map_data = op_list(pages, HCU_MENU_SCREEN_MAP_SELECT, pages->tag[T_MAP_DATA + 1]);
	ops = hcu_menu_ui_screen_ops(&pages->ui, HCU_MENU_SCREEN_SPLIT_JOIN, &count);
	for (i = 0; ops && i < count && panels < 4u; ++i)
		if ((int)ops[i].tag == pages->tag[T_PANEL_BKD]) {
			pages->panel_x[panels] = ops[i].x0;
			pages->panel_y[panels] = ops[i].y0;
			++panels;
		}
	if (panels != 4u || pages->bitmap_top_item < 0 || pages->bitmap_options < 0 || pages->bitmap_colors < 0 ||
		pages->bitmap_controllers < 0 || pages->list_descriptions < 0 || pages->list_game_text < 0 ||
		pages->list_teams < 0 || pages->list_variant_text < 0 || pages->list_map_names < 0 || pages->list_map_data < 0 ||
		hcu_menu_ui_upload_fonts(&pages->ui, vram, video, dma_storage, dma_bytes)) {
		hcu_menu_ui_plan_free(&pages->plan);
		hcu_menu_ui_close(&pages->ui);
		return -1;
	}
	pages->open = 1;
	return 0;
}

void hcu_menu_pages_close(hcu_menu_pages *pages)
{
	if (!pages || !pages->open) return;
	hcu_menu_ui_plan_free(&pages->plan);
	hcu_menu_ui_close(&pages->ui);
	pages->open = 0;
}

int hcu_menu_pages_handles(unsigned page)
{
	if (hcu_menu_settings_handles(page)) return 1; /* the settings pages: hcu_menu_settings_ui.c */
	if (hcu_menu_gt_handles(page)) return 1;       /* the EDIT GAMETYPES pages: hcu_menu_gametypes_ui.c */
	switch (page) {
	case HCU_MAIN_MENU_PAGE_TITLE: case HCU_MAIN_MENU_PAGE_TYPE: case HCU_MAIN_MENU_PAGE_CONNECT:
	case HCU_MAIN_MENU_PAGE_MAP_SELECT: case HCU_MAIN_MENU_PAGE_GAMETYPE_SELECT: case HCU_MAIN_MENU_PAGE_LOBBY:
	case HCU_MAIN_MENU_PAGE_ONLINE:
		return 1;
	default: return 0;
	}
}

static void want_frame(hcu_menu_pages *pages, const video_t *video, void *dma_storage, size_t dma_bytes, int bitmap,
	unsigned frame)
{
	const hcu_fe_bitmap *bm = &pages->ui.bitmaps[bitmap];
	if (frame >= bm->frame_count) frame = bm->frame_count - 1u;
	(void)hcu_menu_ui_prefetch(&pages->ui, &pages->plan, &pages->vram, video, dma_storage, dma_bytes, bm->first_frame + frame);
}

static unsigned pregame_rows(const hcu_main_menu_state *state, unsigned row_port[4])
{
	unsigned p, rows = 0;
	for (p = 0; p < 4u; ++p)
		if ((state->joined_mask >> p) & 1u) row_port[rows++] = p;
	return rows;
}

int hcu_menu_pages_prepare(hcu_menu_pages *pages, const hcu_main_menu_state *state, unsigned connected_mask,
	const video_t *video, void *dma_storage, size_t dma_bytes)
{
	unsigned page = state->page, p;
	/* the screen's identity: the system link join and the link pregame share a page with another screen */
	const unsigned key = page | (page == HCU_MAIN_MENU_PAGE_CONNECT && state->link_flow ? 0x100u : 0u) |
		(page == HCU_MAIN_MENU_PAGE_ONLINE && hcu_menu_link_screen() == HCU_MENU_SCREEN_LINK_PREGAME ? 0x200u : 0u) |
		/* the rules page shows the screen of the edited game type's base type */
		(page == HCU_MAIN_MENU_PAGE_GT_RULES ? (1u + hcu_gt_base_type(&state->gt.work)) << 10 : 0u);
	if (!pages->open || !hcu_menu_pages_handles(page)) return 0;
	if (pages->resident != key) {
		unsigned screen;
		int result;
		if (pages->failed == key) return 0;
		switch (page) {
		case HCU_MAIN_MENU_PAGE_TITLE: screen = HCU_MENU_SCREEN_TITLE; break;
		case HCU_MAIN_MENU_PAGE_TYPE: screen = HCU_MENU_SCREEN_MP_TYPE; break;
		case HCU_MAIN_MENU_PAGE_MAP_SELECT: screen = HCU_MENU_SCREEN_MAP_SELECT; break;
		case HCU_MAIN_MENU_PAGE_GAMETYPE_SELECT: screen = HCU_MENU_SCREEN_GAMETYPE_SELECT; break;
		case HCU_MAIN_MENU_PAGE_ONLINE: screen = hcu_menu_link_screen(); break;
		default: screen = HCU_MENU_SCREEN_PREGAME; break;
		}
		result = hcu_menu_settings_handles(page) ?
			hcu_menu_settings_ui_enter(pages, page, video, dma_storage, dma_bytes) :
			hcu_menu_gt_handles(page) ? hcu_menu_gt_ui_enter(pages, state, video, dma_storage, dma_bytes) :
			page == HCU_MAIN_MENU_PAGE_CONNECT ?
			hcu_menu_ui_enter_screens(&pages->ui, &pages->plan, &pages->vram, video, dma_storage, dma_bytes,
				state->link_flow ? k_link_join_screens : k_join_screens, 3u) :
			hcu_menu_ui_enter(&pages->ui, &pages->plan, &pages->vram, video, dma_storage, dma_bytes, screen);
		if (result) {
			printf("HALO_PS2_FAIL menu-ui page=%u frames do not fit or upload failed (pages=%u clut=%u)\n", page,
				pages->plan.pages_used, pages->plan.clut_used);
			pages->failed = key;
			pages->resident = HCU_MENU_PAGES_NONE;
			return 0;
		}
		pages->resident = key;
		printf("HALO_PS2_LOCAL menu-ui page=%u pool=%u/%u pages clut=%u/%u streams=%u\n", page, pages->plan.pages_used,
			pages->plan.pool_pages, pages->plan.clut_used, pages->plan.clut_slots, pages->plan.stream_count);
	}
	switch (page) {
	case HCU_MAIN_MENU_PAGE_TYPE:
		want_frame(pages, video, dma_storage, dma_bytes, pages->bitmap_options, state->row + TYPE_ITEM_SPLIT);
		break;
	case HCU_MAIN_MENU_PAGE_CONNECT:
		for (p = 0; p < 4u; ++p) {
			if ((state->joined_mask >> p) & 1u)
				want_frame(pages, video, dma_storage, dma_bytes, pages->bitmap_colors, port_color_frame(state, p));
			else
				want_frame(pages, video, dma_storage, dma_bytes, pages->bitmap_controllers, join_pad_frame(connected_mask, p));
		}
		break;
	case HCU_MAIN_MENU_PAGE_LOBBY:
		for (p = 0; p < 4u; ++p)
			if ((state->joined_mask >> p) & 1u)
				want_frame(pages, video, dma_storage, dma_bytes, pages->bitmap_controllers, pregame_pad_frame(state, p));
		break;
	case HCU_MAIN_MENU_PAGE_ONLINE:
		hcu_menu_link_prefetch(pages, state, video, dma_storage, dma_bytes);
		break;
	default:
		if (hcu_menu_settings_handles(page)) hcu_menu_settings_ui_prefetch(pages, state, video, dma_storage, dma_bytes);
		else if (hcu_menu_gt_handles(page)) hcu_menu_gt_ui_prefetch(pages, state, video, dma_storage, dma_bytes);
		break;
	}
	return 1;
}

void hcu_menu_pages_draw(hcu_menu_pages *pages, const hcu_main_menu_state *state, unsigned connected_mask,
	packet2_t *packet, const video_t *video)
{
	page_ctx c;
	hcu_menu_ui_view view;
	unsigned p;
	memset(&c, 0, sizeof(c));
	c.pages = pages; c.state = state; c.connected = connected_mask;
	view.focus = -1; view.hook = NULL; view.user = &c;
	if (hcu_menu_settings_handles(state->page)) { hcu_menu_settings_ui_draw(pages, state, packet, video); return; }
	if (hcu_menu_gt_handles(state->page)) { hcu_menu_gt_ui_draw(pages, state, packet, video); return; }
	switch (state->page) {
	case HCU_MAIN_MENU_PAGE_TITLE:
		view.focus = state->item + 1; view.hook = hook_title;
		hcu_menu_ui_draw_screen(&pages->ui, &pages->plan, &pages->vram, packet, video, HCU_MENU_SCREEN_TITLE, &view);
		break;
	case HCU_MAIN_MENU_PAGE_TYPE:
		view.focus = (int)(state->row + TYPE_ITEM_SPLIT); view.hook = hook_type;
		hcu_menu_ui_draw_screen(&pages->ui, &pages->plan, &pages->vram, packet, video, HCU_MENU_SCREEN_MP_TYPE, &view);
		break;
	case HCU_MAIN_MENU_PAGE_CONNECT:
		view.hook = hook_join;
		hcu_menu_ui_draw_screen(&pages->ui, &pages->plan, &pages->vram, packet, video,
			state->link_flow ? HCU_MENU_SCREEN_LINK_JOIN : HCU_MENU_SCREEN_SPLIT_JOIN, &view);
		view.hook = hook_panel;
		for (p = 0; p < 4u; ++p) {
			if (!((state->joined_mask >> p) & 1u)) continue;
			c.port = p; c.panel_x = pages->panel_x[p]; c.panel_y = pages->panel_y[p];
			hcu_menu_ui_draw_screen(&pages->ui, &pages->plan, &pages->vram, packet, video,
				(state->selected_mask >> p) & 1u ? HCU_MENU_SCREEN_SPLIT_PROFILE_SELECTED : HCU_MENU_SCREEN_SPLIT_PROFILE_SELECT,
				&view);
		}
		break;
	case HCU_MAIN_MENU_PAGE_MAP_SELECT:
		view.focus = 1; view.hook = hook_maps;
		hcu_menu_ui_draw_screen(&pages->ui, &pages->plan, &pages->vram, packet, video, HCU_MENU_SCREEN_MAP_SELECT, &view);
		break;
	case HCU_MAIN_MENU_PAGE_GAMETYPE_SELECT:
		view.focus = 1; view.hook = hook_gametypes;
		hcu_menu_ui_draw_screen(&pages->ui, &pages->plan, &pages->vram, packet, video, HCU_MENU_SCREEN_GAMETYPE_SELECT, &view);
		break;
	case HCU_MAIN_MENU_PAGE_ONLINE:
		hcu_menu_link_draw(pages, state, packet, video);
		break;
	default:
		c.rows = pregame_rows(state, c.row_port);
		view.hook = hook_pregame;
		hcu_menu_ui_draw_screen(&pages->ui, &pages->plan, &pages->vram, packet, video, HCU_MENU_SCREEN_PREGAME, &view);
		break;
	}
}
#endif
