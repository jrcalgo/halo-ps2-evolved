#include "stream/hcu_menu_link.h"

#ifdef _EE
#include <stdio.h>
#include <string.h>

#include "stream/hcu_link.h"
#include "stream/hcu_online_menu.h"

#define LIST_ROWS 9
#define NAME_PIXELS 205
/* Rows of retail's multiplayer_game_text (hcu_menu_pages.c has the same numbers) */
enum { GT_CTF = 3, GT_SLAYER = 4, GT_ODDBALL = 5, GT_KING = 6, GT_RACE = 7, GT_TEAM_GAME = 12, GT_FREE_FOR_ALL = 13 };
/* controller_graphix frames: 0 unplugged (the question mark), 1 plugged in, 3 the first controller lit blue */
enum { PAD_UNKNOWN = 0, PAD_PLUGGED = 1, PAD_FIRST_LIT = 3 };
#define PREGAME_ROW_TOP 205
#define PREGAME_ROW_PITCH 48
#define PREGAME_REMOTE_TOP 115
#define PREGAME_REMOTE_PITCH 97
#define PREGAME_LOCAL_RIGHT 323
#define COLOR_BLOCKED 0xff4a78b0u

enum {
	T_HEADER, T_STATUS, T_MAP, T_RULES, T_MODE, T_PLAYERS, T_SCORE, T_SCORE_TYPE, T_LOOKING, T_LABELS, T_CREATE_TEXT, T_Y_BUTTON,
	T_MAP_PIC, T_TYPE_PIC,
	T_MACHINE, T_LOCAL_NAME, T_CONSOLE, T_PAD, T_TEAM, T_REMOTE_NAME, T_CHOOSE_TEAMS, T_AUTO_LABEL, T_AUTO_TEXT,
	T_A_BUTTON, T_START_TEXT, T_X_BUTTON, T_DELAY_TEXT, T_COUNT
};
static const char *const k_tag_names[T_COUNT] = {
	"header_select_teams", "var_game_status", "var_map", "var_game_rules", "var_mode", "var_number_of_players", "var_score_limit",
	"var_score_limit_type", "looking_for_servers_text", "mp_game_description_labels", "create_game_button", "y_butn",
	"mp_map_graphic", "game_type_graphic",
	"local_machine_name", "local_player_name", "xbox_graphic", "controller_graphic", "team_spinner",
	"remote_machine_name", "choose_teams_text", "autostart_label", "autostart_text", "a_butn", "=start_game", "x_butn",
	"=delay_game"
};

typedef struct link_tags {
	const hcu_menu_ui *ui;
	int tag[T_COUNT];
	int bitmap_maps, bitmap_types, bitmap_pads;
} link_tags;
static link_tags s_tags;

typedef struct link_ctx {
	hcu_menu_pages *pages;
	const hcu_main_menu_state *state;
	int top;                  /* index of the game on the first list row */
	int selected;             /* game under the cursor, -1 for none */
	int count;                /* games in the list */
	const hcu_link_game *game;
	char text[96];
} link_ctx;

static void resolve(const hcu_menu_ui *ui)
{
	unsigned i;
	if (s_tags.ui == ui) return;
	memset(&s_tags, 0, sizeof s_tags);
	s_tags.ui = ui;
	for (i = 0; i < T_COUNT; ++i) s_tags.tag[i] = hcu_menu_ui_find_name(ui, k_tag_names[i]);
	s_tags.bitmap_maps = hcu_menu_ui_find_bitmap(ui, "mp_map_grafix");
	s_tags.bitmap_types = hcu_menu_ui_find_bitmap(ui, "game_type_grafix");
	s_tags.bitmap_pads = hcu_menu_ui_find_bitmap(ui, "controller_graphix");
}

static int is_tag(const hcu_fe_op *op, unsigned id)
{
	return s_tags.tag[id] >= 0 && (int)op->tag == s_tags.tag[id];
}

static void set_text(link_ctx *c, hcu_menu_ui_override *o, const char *text, unsigned length)
{
	if (length >= sizeof c->text) length = (unsigned)sizeof c->text - 1u;
	memcpy(c->text, text, length);
	c->text[length] = '\0';
	o->has_text = 1;
	o->text = c->text;
	o->text_length = length;
}

/* `text` cut to fit `pixels` of the op's font (the retail boxes do not wrap or clip). */
static void set_fitted(link_ctx *c, hcu_menu_ui_override *o, const hcu_fe_op *op, const char *text, unsigned pixels)
{
	unsigned length = (unsigned)strlen(text);
	if (length >= sizeof c->text) length = (unsigned)sizeof c->text - 1u;
	while (length > 1u && hcu_menu_ui_text_width(&c->pages->ui, op->font, text, length) > pixels) --length;
	set_text(c, o, text, length);
}

/* A server-list row: the name, then the host's ping in milliseconds in a column at the row's right edge ("--" until it is
 * timed). The name gives up pixels to the column rather than the other way round. */
static void set_row_name(link_ctx *c, hcu_menu_ui_override *o, const hcu_fe_op *op, const hcu_link_game *row)
{
	char ping[10], text[sizeof c->text];
	unsigned name_len = (unsigned)strlen(row->name), width, column, length;
	const hcu_menu_ui *ui = &c->pages->ui;
	if (row->ping >= 0) snprintf(ping, sizeof ping, "%dms", (int)row->ping);
	else if (row->region[0]) snprintf(ping, sizeof ping, "%.6s", row->region); /* a master-listed server is not pinged */
	else snprintf(ping, sizeof ping, "--");
	column = NAME_PIXELS - hcu_menu_ui_text_width(ui, op->font, "9999ms", 6);
	if (name_len >= sizeof text - 16u) name_len = (unsigned)sizeof text - 16u;
	memcpy(text, row->name, name_len);
	while (name_len > 1u && hcu_menu_ui_text_width(ui, op->font, text, name_len) > column - 4u) --name_len;
	length = name_len;
	/* pad with spaces until the ping's right edge reaches the row's edge */
	for (;;) {
		unsigned end;
		text[length] = ' ';
		end = hcu_menu_ui_text_width(ui, op->font, text, length + 1u) +
			hcu_menu_ui_text_width(ui, op->font, ping, (unsigned)strlen(ping));
		if (end > NAME_PIXELS || length + 1u + strlen(ping) + 1u >= sizeof text) break;
		++length;
	}
	memcpy(text + length, ping, strlen(ping));
	length += (unsigned)strlen(ping);
	set_text(c, o, text, length);
}

static int fold_eq(const char *a, const char *b)
{
	for (; *a || *b; ++a, ++b) {
		char ca = *a, cb = *b;
		if (ca >= 'a' && ca <= 'z') ca = (char)(ca - 'a' + 'A');
		if (cb >= 'a' && cb <= 'z') cb = (char)(cb - 'a' + 'A');
		if (ca != cb) return 0;
	}
	return 1;
}

/* The base type (the game_type_grafix frame: 0 CTF, 1 king, 2 slayer, 3 oddball, 4 race), -1 when unknown, and the team flag. */
static int game_type_of(const hcu_link_game *game, int *teams)
{
	const char *name = game ? game->game_type : "";
	*teams = game && game->teams ? 1 : 0;
	if (game) {
		switch (game->engine) {
		case 1: return 0; /* CTF */
		case 2: return 2; /* Slayer engine, including custom variants */
		case 3: return 3; /* Oddball */
		case 4: return 1; /* King */
		case 5: return 4; /* Race */
		default: break;
		}
	}
	if (fold_eq(name, "SLAYER")) return 2;
	if (fold_eq(name, "TEAM SLAYER")) { *teams = 1; return 2; }
	if (fold_eq(name, "CTF")) { *teams = 1; return 0; }
	if (fold_eq(name, "KING") || fold_eq(name, "KOTH") || fold_eq(name, "KING OF THE HILL")) return 1;
	if (fold_eq(name, "ODDBALL")) return 3;
	if (fold_eq(name, "RACE")) return 4;
	return -1;
}

static unsigned game_type_text(int type)
{
	static const uint8_t index[5] = { GT_CTF, GT_KING, GT_SLAYER, GT_ODDBALL, GT_RACE };
	return index[type];
}

static const char *status_text(const char *block)
{
	if (!block[0]) return "Joinable";
	if (fold_eq(block, "FULL")) return "Game full";
	if (fold_eq(block, "NOT INSTALLED")) return "Map not installed";
	if (fold_eq(block, "NOT ON CART")) return "Map not available";
	if (fold_eq(block, "UNSUPPORTED")) return "Unsupported rules";
	if (fold_eq(block, "PASSWORD")) return "Password protected";
	if (fold_eq(block, "CLOSED")) return "Closed";
	return block;
}

static unsigned frame_in(const hcu_menu_ui *ui, int bitmap, unsigned frame)
{
	const hcu_fe_bitmap *bm = &ui->bitmaps[bitmap];
	return frame < bm->frame_count ? frame : (unsigned)bm->frame_count - 1u;
}

/* ---- server list ---- */

static int hook_list(void *user, const hcu_fe_op *op, hcu_menu_ui_override *o)
{
	link_ctx *c = (link_ctx *)user;
	const hcu_menu_ui *ui = &c->pages->ui;
	const hcu_link_game *g = c->game;
	char number[24];
	unsigned length = 0;
	int type, teams;
	const char *s;
	/* the list rows: the games from the top of the window; the focus frame comes from the view */
	if (op->item >= 0 && op->item < LIST_ROWS && op->kind == HCU_FE_OP_TEXT) {
		const hcu_link_game *row = NULL;
		int index = c->top + op->item;
		if (!hcu_online_menu_game(index, &row)) { o->hide = 1; return 1; }
		/* retail's rows 7 and 8 carry text boxes 5 pixels up and left of the others (a retail layout slip): keep the column */
		if (op->item >= 7) {
			o->has_bounds = 1;
			o->x0 = 58; o->y0 = op->y0 + 5; o->x1 = op->x1 + 5; o->y1 = op->y1 + 5;
		}
		set_row_name(c, o, op, row);
		if (hcu_online_menu_block(index)[0] && index != c->selected) { o->has_color = 1; o->argb = COLOR_BLOCKED; }
		return 1;
	}
	/* retail's Y plate and CREATE GAME are not offered here; its text slot carries the refresh prompt instead (Square runs
	 * the refresh, and "%x-button" is the PS2 Square glyph) */
	if (is_tag(op, T_Y_BUTTON)) { o->hide = 1; return 1; }
	if (is_tag(op, T_CREATE_TEXT)) {
		static const char prompt[] = "%x-button REFRESH";
		set_text(c, o, prompt, (unsigned)(sizeof prompt - 1u));
		return 1;
	}
	if (is_tag(op, T_LOOKING)) {
		/* retail's own line while the list is empty, then what the Link is doing (the directory's state) */
		const char *status = hcu_online_menu_status();
		const char *editing = hcu_online_menu_editor_text();
		if (editing) { set_text(c, o, editing, (unsigned)strlen(editing)); return 1; }
		if (c->count > 0) { o->hide = 1; return 1; }
		s = hcu_menu_ui_string(ui, op->a, op->b, &length);
		snprintf(c->text, sizeof c->text, "%.*s\n\n%s", (int)length, s ? s : "", status);
		o->has_text = 1; o->text = c->text; o->text_length = 0;
		return 1;
	}
	if (is_tag(op, T_LABELS)) {
		/* retail's six lines, without the score limit the directory does not report */
		const char lines[] = "Game Status:\r\nMap:\r\nGame Rules:\r\nMode:\r\nNumber of Players:";
		set_text(c, o, lines, (unsigned)(sizeof lines - 1u));
		return 1;
	}
	if (is_tag(op, T_SCORE) || is_tag(op, T_SCORE_TYPE)) { o->hide = 1; return 1; }
	if (is_tag(op, T_STATUS)) {
		/* the package's line is 'Searching for available games...', wider than the screen edge allows from here */
		if (hcu_online_menu_editor_text()) { set_text(c, o, "EDIT COMPANION", 14); return 1; }
		if (!g) { set_text(c, o, "Searching...", 12); return 1; }
		s = status_text(hcu_online_menu_block(c->selected));
		set_text(c, o, s, (unsigned)strlen(s));
		return 1;
	}
	if (is_tag(op, T_MAP) || is_tag(op, T_RULES) || is_tag(op, T_MODE) || is_tag(op, T_PLAYERS) ||
		is_tag(op, T_MAP_PIC) || is_tag(op, T_TYPE_PIC)) {
		int map;
		if (!g) { o->hide = 1; return 1; }
		map = hcu_online_map_index(g->map);
		type = game_type_of(g, &teams);
		if (is_tag(op, T_MAP)) {
			s = map >= 0 ? hcu_menu_ui_string(ui, (unsigned)c->pages->list_map_names, (unsigned)map, &length) : NULL;
			if (s) set_text(c, o, s, length);
			else set_fitted(c, o, op, g->map, 200);
		} else if (is_tag(op, T_RULES)) {
			s = type >= 0 ? hcu_menu_ui_string(ui, (unsigned)c->pages->list_game_text, game_type_text(type), &length) : NULL;
			if (s) set_text(c, o, s, length);
			else set_fitted(c, o, op, g->game_type, 200);
		} else if (is_tag(op, T_MODE)) {
			s = hcu_menu_ui_string(ui, (unsigned)c->pages->list_game_text,
				(teams || fold_eq(g->game_type, "TEAM SLAYER")) ? GT_TEAM_GAME : GT_FREE_FOR_ALL, &length);
			if (s) set_text(c, o, s, length);
		} else if (is_tag(op, T_PLAYERS)) {
			snprintf(number, sizeof number, "%u/%u", (unsigned)g->players, (unsigned)g->most);
			set_text(c, o, number, (unsigned)strlen(number));
		} else if (is_tag(op, T_MAP_PIC)) {
			if (map < 0) o->hide = 1; else o->frame = (int)frame_in(ui, (int)op->a, (unsigned)map);
		} else {
			if (type < 0) o->hide = 1; else o->frame = (int)frame_in(ui, (int)op->a, (unsigned)type);
		}
		return 1;
	}
	return 0;
}

/* Keeps the cursor inside the nine visible rows by scrolling as little as possible. */
static void list_window(link_ctx *c)
{
	static int top;
	int count = hcu_online_menu_row_count(), sel = hcu_online_menu_selected();
	c->count = count;
	c->selected = count > 0 ? (sel < count ? sel : count - 1) : -1;
	if (top > count - LIST_ROWS) top = count - LIST_ROWS;
	if (top < 0) top = 0;
	if (c->selected >= 0) {
		if (c->selected < top) top = c->selected;
		if (c->selected >= top + LIST_ROWS) top = c->selected - LIST_ROWS + 1;
	}
	c->top = top;
	c->game = NULL;
	if (c->selected >= 0) (void)hcu_online_menu_game(c->selected, &c->game);
}

/* ---- pregame ---- */

static int hook_pregame(void *user, const hcu_fe_op *op, hcu_menu_ui_override *o)
{
	link_ctx *c = (link_ctx *)user;
	const hcu_link_game *host = hcu_online_menu_joined();
	int remote = op->x0 >= PREGAME_LOCAL_RIGHT, row = 0, panel = 0;
	if (remote) panel = (op->y0 - PREGAME_REMOTE_TOP) / PREGAME_REMOTE_PITCH;
	else row = op->y0 >= PREGAME_ROW_TOP ? (op->y0 - PREGAME_ROW_TOP) / PREGAME_ROW_PITCH : -1;
	if (is_tag(op, T_HEADER)) {
		/* the header art has SELECT TEAMS and ENLISTED PLAYERS frames: teams when the joined game has them */
		int teams = 0;
			if (host) (void)game_type_of(host, &teams);
		o->frame = teams ? 0 : 1;
		return 1;
	}
	if (is_tag(op, T_MACHINE)) {
		if (op->kind == HCU_FE_OP_TEXT) { set_text(c, o, "PLAYSTATION 2", 13); return 1; }
		return 0;
	}
	if (is_tag(op, T_CHOOSE_TEAMS) || is_tag(op, T_AUTO_LABEL) || is_tag(op, T_A_BUTTON) || is_tag(op, T_START_TEXT) ||
		is_tag(op, T_X_BUTTON) || is_tag(op, T_DELAY_TEXT)) { o->hide = 1; return 1; }
	if (is_tag(op, T_AUTO_TEXT)) {
		/* the message field: what the Link says, centred over the whole field */
		const char *status = hcu_link_status();
		const char *message = status[0] && strcmp(status, "JOINING") ? status : "Waiting for the host to start the game...";
		o->has_bounds = 1; o->x0 = 77; o->y0 = 82; o->x1 = 575; o->y1 = 102;
		o->has_just = 1; o->just = HCU_FE_JUST_CENTER;
		set_text(c, o, message, (unsigned)strlen(message));
		return 1;
	}
	if (is_tag(op, T_TEAM)) { o->hide = 1; return 1; }
	if (is_tag(op, T_LOCAL_NAME) || (is_tag(op, T_PAD) && !remote)) {
		/* one local player; the other three rows stay empty */
		if (row != 0) { o->hide = 1; return 1; }
		if (is_tag(op, T_PAD)) { o->frame = PAD_FIRST_LIT; return 1; }
		{
			const hcu_main_menu_profile *p = &c->state->profiles[c->state->port_profile[0] % HCU_MAIN_MENU_PROFILE_COUNT];
			char name[HCU_MAIN_MENU_PROFILE_NAME_LENGTH + 1];
			int i;
			memcpy(name, p->name, HCU_MAIN_MENU_PROFILE_NAME_LENGTH);
			name[HCU_MAIN_MENU_PROFILE_NAME_LENGTH] = '\0';
			for (i = HCU_MAIN_MENU_PROFILE_NAME_LENGTH - 1; i >= 0 && name[i] == ' '; --i) name[i] = '\0';
			if (!name[0]) strcpy(name, "UNNAMED");
			set_text(c, o, name, (unsigned)strlen(name));
		}
		return 1;
	}
	if (is_tag(op, T_CONSOLE)) {
		o->frame = (!remote || (panel == 0 && host)) ? 1 : 0;
		return 1;
	}
	if (is_tag(op, T_REMOTE_NAME)) {
		if (panel != 0 || !host) { o->hide = 1; return 1; }
		set_fitted(c, o, op, host->name, 118);
		return 1;
	}
	if (is_tag(op, T_PAD) && remote) {
		/* the host's panel lights one controller per player it reports (four at most), the others stay unknown */
		unsigned slot = (op->x0 >= 515 ? 1u : 0u) + (op->y0 - (PREGAME_REMOTE_TOP + panel * PREGAME_REMOTE_PITCH) >= 38 ? 2u : 0u);
		o->frame = (panel == 0 && host && slot < (host->players ? host->players : 1u)) ? PAD_PLUGGED : PAD_UNKNOWN;
		return 1;
	}
	return 0;
}

/* ---- entry points ---- */

unsigned hcu_menu_link_screen(void)
{
	return hcu_link_in_lobby() ? HCU_MENU_SCREEN_LINK_PREGAME : HCU_MENU_SCREEN_LINK_SERVER_LIST;
}

static void want_bitmap_frame(hcu_menu_pages *pages, const video_t *video, void *dma_storage, size_t dma_bytes,
	int bitmap, unsigned frame)
{
	const hcu_fe_bitmap *bm;
	if (bitmap < 0) return;
	bm = &pages->ui.bitmaps[bitmap];
	if (!bm->frame_count) return;
	if (frame >= bm->frame_count) frame = bm->frame_count - 1u;
	(void)hcu_menu_ui_prefetch(&pages->ui, &pages->plan, &pages->vram, video, dma_storage, dma_bytes, bm->first_frame + frame);
}

void hcu_menu_link_prefetch(hcu_menu_pages *pages, const hcu_main_menu_state *state, const video_t *video,
	void *dma_storage, size_t dma_bytes)
{
	(void)state;
	resolve(&pages->ui);
	if (hcu_menu_link_screen() == HCU_MENU_SCREEN_LINK_PREGAME) {
		want_bitmap_frame(pages, video, dma_storage, dma_bytes, s_tags.bitmap_pads, PAD_UNKNOWN);
		want_bitmap_frame(pages, video, dma_storage, dma_bytes, s_tags.bitmap_pads, PAD_PLUGGED);
		want_bitmap_frame(pages, video, dma_storage, dma_bytes, s_tags.bitmap_pads, PAD_FIRST_LIT);
	} else {
		link_ctx c;
		memset(&c, 0, sizeof c);
		c.pages = pages; c.state = state;
		list_window(&c);
		if (c.game) {
			int teams, map = hcu_online_map_index(c.game->map), type = game_type_of(c.game, &teams);
			if (map >= 0) want_bitmap_frame(pages, video, dma_storage, dma_bytes, s_tags.bitmap_maps, (unsigned)map);
			if (type >= 0) want_bitmap_frame(pages, video, dma_storage, dma_bytes, s_tags.bitmap_types, (unsigned)type);
		}
	}
}

void hcu_menu_link_draw(hcu_menu_pages *pages, const hcu_main_menu_state *state, packet2_t *packet,
	const video_t *video)
{
	link_ctx c;
	hcu_menu_ui_view view;
	unsigned screen = hcu_menu_link_screen();
	memset(&c, 0, sizeof c);
	c.pages = pages; c.state = state;
	resolve(&pages->ui);
	view.user = &c;
	if (screen == HCU_MENU_SCREEN_LINK_PREGAME) {
		view.focus = -1; view.hook = hook_pregame;
	} else {
		list_window(&c);
		view.focus = c.selected >= 0 ? c.selected - c.top : -1;
		view.hook = hook_list;
	}
	hcu_menu_ui_draw_screen(&pages->ui, &pages->plan, &pages->vram, packet, video, screen, &view);
}
#endif
