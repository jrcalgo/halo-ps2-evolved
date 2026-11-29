#include "stream/hcu_online_menu.h"

/* Filled by the LOAD parser. Kept out of the link header so a mode change
 * does not force the rest of the menu image to rebuild. */
extern const char *hcu_link_load_mode(void);

#include "stream/hcu_link.h"
#include "stream/hcu_map_table.h"

#include <fcntl.h>
#include <stdio.h>
#include <string.h>
#include <unistd.h>

static int (*s_probe)(unsigned map_index);
static int s_launch;
static char s_launch_host[16];
static char s_launch_map[32];
static unsigned s_launch_game_type;
static char s_launch_token[40];
static unsigned s_launch_port = HCU_LINK_PORT_DEFAULT;
static char s_endpoint[16];
static unsigned s_endpoint_port = HCU_LINK_PORT_DEFAULT;
static int s_row;
static int s_have_selection;
static uint32_t s_selected_id;
static hcu_link_game s_joined;
static int s_joined_valid;
static int s_editing, s_edit_field, s_edit_changed;
static unsigned s_edit_octet[4], s_edit_port;
static char s_edit_text[96];

void hcu_online_menu_toggle_editor(hcu_main_menu_state *state)
{
	unsigned a, b, c, d;
	if (!state || hcu_link_in_lobby()) return;
	if (s_editing) { s_editing = 0; return; }
	if (sscanf(state->link_host, "%u.%u.%u.%u", &a, &b, &c, &d) != 4 ||
		a > 255u || b > 255u || c > 255u || d > 255u) return;
	s_edit_octet[0] = a; s_edit_octet[1] = b;
	s_edit_octet[2] = c; s_edit_octet[3] = d;
	s_edit_port = state->link_port ? state->link_port : HCU_LINK_PORT_DEFAULT;
	s_edit_field = 0;
	s_editing = 1;
}

const char *hcu_online_menu_editor_text(void)
{
	if (!s_editing) return NULL;
	snprintf(s_edit_text, sizeof s_edit_text,
		"COMPANION %u.%u.%u.%u:%u\n%s %d  UP/DOWN FIELD  LEFT/RIGHT VALUE  CROSS SAVE",
		s_edit_octet[0], s_edit_octet[1], s_edit_octet[2], s_edit_octet[3],
		s_edit_port, s_edit_field == 4 ? "PORT" : "OCTET", s_edit_field == 4 ? 0 : s_edit_field + 1);
	return s_edit_text;
}

int hcu_online_menu_take_settings_changed(void)
{
	int changed = s_edit_changed;
	s_edit_changed = 0;
	return changed;
}

static int default_probe(unsigned map_index)
{
	int fd;
	if (map_index >= HCU_MP_MAP_COUNT) return 0;
	fd = open(hcu_mp_maps[map_index].elf, O_RDONLY);
	if (fd < 0) return 0;
	close(fd);
	return 1;
}

void hcu_online_set_install_probe(int (*probe)(unsigned map_index))
{
	s_probe = probe;
}

static int fold_eq(const char *a, const char *b)
{
	unsigned i;
	if (!a || !b) return 0;
	for (i = 0; a[i] || b[i]; ++i) {
		unsigned char ca = (unsigned char)a[i], cb = (unsigned char)b[i];
		if (ca >= 'A' && ca <= 'Z') ca = (unsigned char)(ca - 'A' + 'a');
		if (cb >= 'A' && cb <= 'Z') cb = (unsigned char)(cb - 'A' + 'a');
		if (ca != cb) return 0;
	}
	return 1;
}

int hcu_online_map_index(const char *folder)
{
	unsigned i;
	if (!folder || !folder[0]) return -1;
	for (i = 0; i < HCU_MP_MAP_COUNT; ++i)
		if (fold_eq(folder, hcu_mp_maps[i].name)) return (int)i;
	return -1;
}

int hcu_online_map_installed(unsigned map_index)
{
	if (map_index >= HCU_MP_MAP_COUNT) return 0;
	if (s_probe) return s_probe(map_index) ? 1 : 0;
	return default_probe(map_index);
}

int hcu_online_type_blocked(const char *game_type)
{
	if (!game_type) return 1;
	return fold_eq(game_type, "NOT ON CART") || fold_eq(game_type, "CLOSED") ||
		fold_eq(game_type, "PASSWORD");
}

/* Same names the companion keeps. Co-op has no campaign on this cart. */
static int mode_supported(const char *mode, unsigned engine)
{
	if (engine >= 1 && engine <= 5) return 1;
	return fold_eq(mode, "SLAYER") || fold_eq(mode, "TEAM SLAYER") ||
		fold_eq(mode, "CTF") || fold_eq(mode, "ODDBALL") ||
		fold_eq(mode, "KING") || fold_eq(mode, "RACE");
}

static unsigned mode_game_type(const char *mode, int teams, unsigned engine)
{
	switch (engine) {
	case 1: return HCU_GAME_CTF;
	case 2: return teams ? HCU_GAME_TEAM_SLAYER : HCU_GAME_SLAYER;
	case 3: return HCU_GAME_ODDBALL;
	case 4: return HCU_GAME_KING;
	case 5: return HCU_GAME_RACE;
	default: break;
	}
	if (fold_eq(mode, "CTF")) return HCU_GAME_CTF;
	if (fold_eq(mode, "ODDBALL")) return HCU_GAME_ODDBALL;
	if (fold_eq(mode, "KING")) return HCU_GAME_KING;
	if (fold_eq(mode, "RACE")) return HCU_GAME_RACE;
	return teams || fold_eq(mode, "TEAM SLAYER") ? HCU_GAME_TEAM_SLAYER : HCU_GAME_SLAYER;
}

/* Why this row cannot be joined, or NULL when Cross may join it. */
static const char *row_block(const hcu_link_game *game)
{
	int map_index;
	if (!game) return "NOT INSTALLED";
	if (fold_eq(game->game_type, "NOT ON CART")) return "NOT ON CART";
	if (fold_eq(game->game_type, "CLOSED")) return "CLOSED";
	if (fold_eq(game->game_type, "PASSWORD")) return "PASSWORD";
	map_index = hcu_online_map_index(game->map);
	if (map_index < 0 || !hcu_online_map_installed((unsigned)map_index))
		return "NOT INSTALLED";
	if (!mode_supported(game->game_type, game->engine)) return "UNSUPPORTED";
	if (!hcu_mp_map_supports((unsigned)map_index,
		mode_game_type(game->game_type, game->teams, game->engine)))
		return "UNSUPPORTED";
	if (game->most && game->players >= game->most) return "FULL";
	return NULL;
}

void hcu_online_menu_enter(hcu_main_menu_state *state)
{
	const char *host = state && state->link_host[0] ? state->link_host : "192.168.1.224";
	unsigned port = state && state->link_port ? state->link_port : HCU_LINK_PORT_DEFAULT;
	s_row = 0;
	s_have_selection = 0;
	s_joined_valid = 0;
	s_editing = 0;
	s_edit_changed = 0;
	s_launch = 0;
	s_launch_map[0] = '\0';
	s_launch_game_type = HCU_GAME_SLAYER;
	s_launch_token[0] = '\0';
	strncpy(s_endpoint, host, sizeof s_endpoint - 1);
	s_endpoint[sizeof s_endpoint - 1] = '\0';
	s_endpoint_port = port;
	hcu_link_reset();
	hcu_link_set_resume(NULL);
	if (state && state->profiles[state->port_profile[0]].name[0])
		hcu_link_queue_name(state->profiles[state->port_profile[0]].name);
	hcu_online_menu_refresh(state);
}

void hcu_online_menu_refresh(hcu_main_menu_state *state)
{
	const char *host = state && state->link_host[0] ? state->link_host : "192.168.1.224";
	unsigned port = state && state->link_port ? state->link_port : HCU_LINK_PORT_DEFAULT;
	if (hcu_link_state() != HCU_LINK_CONNECTED || hcu_link_net_failed()) {
		hcu_link_set_status("WAITING FOR THE SERVER LIST");
		if (hcu_link_net_start(host, port) != 0)
			hcu_link_set_status("THE DIRECTORY DID NOT ANSWER");
	}
	hcu_link_queue_list();
}

static void remember_selection(void)
{
	const hcu_link_game *games = NULL;
	int n;
	if (hcu_link_in_lobby()) {
		s_have_selection = 0;
		return;
	}
	n = hcu_link_games(&games);
	if (s_row < 0 || s_row >= n) {
		s_have_selection = 0;
		return;
	}
	s_selected_id = games[s_row].id;
	s_have_selection = 1;
}

/* A refresh can reorder the list. The cursor follows the server id. */
static void reselect(void)
{
	const hcu_link_game *games = NULL;
	int n, i;
	if (!s_have_selection || hcu_link_in_lobby()) return;
	n = hcu_link_games(&games);
	for (i = 0; i < n; ++i) {
		if (games[i].id == s_selected_id) {
			s_row = i;
			return;
		}
	}
	s_row = 0;
	s_have_selection = 0;
}

static int row_count(void)
{
	const hcu_link_game *games = NULL;
	int games_n;
	if (hcu_link_in_lobby()) return 0;
	games_n = hcu_link_games(&games);
	return games_n > 0 ? games_n : 0;
}

enum hcu_main_menu_action hcu_online_menu_step(hcu_main_menu_state *state,
	int up, int down, int left, int right, int confirm, int back)
{
	char map[32];
	int teams = 0, team = 0, count;
	if (s_editing) {
		if (back) { s_editing = 0; return HCU_MAIN_MENU_ACTION_NONE; }
		if (up) s_edit_field = (s_edit_field + 4) % 5;
		if (down) s_edit_field = (s_edit_field + 1) % 5;
		if (left || right) {
			int step = right ? 1 : -1;
			if (s_edit_field == 4)
				s_edit_port = (unsigned)((int)s_edit_port + step < 1 ? 65535 :
					(int)s_edit_port + step > 65535 ? 1 : (int)s_edit_port + step);
			else
				s_edit_octet[s_edit_field] = (s_edit_octet[s_edit_field] + (right ? 1u : 255u)) & 255u;
		}
		if (confirm && state) {
			snprintf(state->link_host, sizeof state->link_host, "%u.%u.%u.%u",
				s_edit_octet[0], s_edit_octet[1], s_edit_octet[2], s_edit_octet[3]);
			state->link_port = (uint16_t)s_edit_port;
			strncpy(s_endpoint, state->link_host, sizeof s_endpoint - 1);
			s_endpoint[sizeof s_endpoint - 1] = '\0';
			s_endpoint_port = s_edit_port;
			s_edit_changed = 1;
			s_editing = 0;
			hcu_link_net_disconnect();
			hcu_link_reset();
			hcu_online_menu_refresh(state);
		}
		return HCU_MAIN_MENU_ACTION_NONE;
	}
	if (back) {
		/* In the pregame, back leaves the game and the server list follows when the Link answers. */
		if (hcu_link_in_lobby()) {
			hcu_link_queue_leave();
			hcu_link_set_status("LEAVING THE GAME");
			return HCU_MAIN_MENU_ACTION_NONE;
		}
		if (state) {
			state->page = HCU_MAIN_MENU_PAGE_TYPE;
			state->row = HCU_MAIN_MENU_TYPE_ONLINE;
			state->edit_gametypes = 0;
		}
		return HCU_MAIN_MENU_ACTION_NONE;
	}
	if (hcu_link_take_load(map, (int)sizeof map, &teams, &team)) {
		const char *token = hcu_link_load_token();
		int index = hcu_online_map_index(map);
		/* A LOAD with no resume token was not admitted. Stay on the browser. */
		if (!token || !token[0]) {
			hcu_link_set_status("THE SERVER DID NOT ADMIT THIS CONSOLE");
			return HCU_MAIN_MENU_ACTION_NONE;
		}
		if (!mode_supported(hcu_link_load_mode(), hcu_link_load_engine())) {
			hcu_link_set_status("THAT MODE IS NOT SUPPORTED");
			hcu_link_queue_leave();
			return HCU_MAIN_MENU_ACTION_NONE;
		}
		if (index >= 0 && hcu_online_map_installed((unsigned)index) &&
			state) {
			const char *mode = hcu_link_load_mode();
			unsigned played = mode_game_type(mode, teams, hcu_link_load_engine());
			if (!hcu_mp_map_supports((unsigned)index, played)) {
				hcu_link_set_status("THIS MAP DOES NOT SUPPORT THAT MODE");
				hcu_link_queue_leave();
				return HCU_MAIN_MENU_ACTION_NONE;
			}
			state->session.map = (uint8_t)index;
			state->session.variant.valid = 1;
			state->session.variant.game_type = (uint8_t)played;
			state->session.variant.teams = (uint8_t)teams;
			state->session.variant.king_moving_hill = 0;
			state->session.variant.vehicle_set = 1; /* NONE: the Link owns the vehicles */
			/* One local pad. The match roster is the companion scoreboard. */
			state->player_count = 1;
			state->session.player_count = 1;
			state->edit_gametypes = 0;
			s_launch = 1;
			s_launch_game_type = played;
			strncpy(s_launch_map, map, sizeof s_launch_map - 1);
			s_launch_map[sizeof s_launch_map - 1] = '\0';
			strncpy(s_launch_host, state->link_host, sizeof s_launch_host - 1);
			s_launch_host[sizeof s_launch_host - 1] = '\0';
			s_launch_port = state->link_port ? state->link_port : HCU_LINK_PORT_DEFAULT;
			strncpy(s_launch_token, token, sizeof s_launch_token - 1);
			s_launch_token[sizeof s_launch_token - 1] = '\0';
			strncpy(hcu_chain_link_host, s_launch_host, sizeof hcu_chain_link_host - 1);
			hcu_chain_link_host[sizeof hcu_chain_link_host - 1] = '\0';
			hcu_chain_link_port = s_launch_port;
			hcu_chain_online = 1;
			return HCU_MAIN_MENU_ACTION_MULTIPLAYER;
		}
		hcu_link_queue_leave();
	}
	reselect();
	count = row_count();
	if (count > 0) {
		if (s_row >= count) s_row = count - 1;
		if (up) s_row = (s_row + count - 1) % count;
		if (down) s_row = (s_row + 1) % count;
	} else {
		s_row = 0;
	}
	if (state) state->row = (uint8_t)s_row;
	(void)right;
	if (confirm && count > 0 && !hcu_link_in_lobby()) {
		const hcu_link_game *games = NULL;
		int n = hcu_link_games(&games);
		int index = s_row;
		if (index < n) {
			const char *blocked = row_block(&games[index]);
			if (blocked)
				hcu_link_set_status(blocked);
			else {
				hcu_link_set_status("JOINING");
				s_joined = games[index];
				s_joined_valid = 1;
				hcu_link_queue_join(games[index].id);
				printf("HALO_PS2_LOCAL link-join id=%u map=%s\n",
					games[index].id, games[index].map);
			}
		}
	}
	remember_selection();
	return HCU_MAIN_MENU_ACTION_NONE;
}

int hcu_online_menu_row_count(void) { return row_count(); }
int hcu_online_menu_selected(void) { return s_row; }

int hcu_online_menu_game(int index, const hcu_link_game **game)
{
	const hcu_link_game *games = NULL;
	int n;
	if (game) *game = NULL;
	if (index < 0 || hcu_link_in_lobby()) return 0;
	n = hcu_link_games(&games);
	if (index >= n) return 0;
	if (game) *game = &games[index];
	return 1;
}

const hcu_link_game *hcu_online_menu_joined(void)
{
	return s_joined_valid ? &s_joined : NULL;
}

const char *hcu_online_menu_block(int index)
{
	const hcu_link_game *game = NULL;
	const char *why;
	if (!hcu_online_menu_game(index, &game)) return "";
	why = row_block(game);
	return why ? why : "";
}

const char *hcu_online_menu_endpoint(void)
{
	static char text[32];
	snprintf(text, sizeof text, "%s:%u", s_endpoint[0] ? s_endpoint : "192.168.1.224", s_endpoint_port);
	return text;
}

void hcu_online_menu_row(int index, char *label, unsigned label_cap,
	char *value, unsigned value_cap)
{
	const hcu_link_game *g = NULL;
	if (label && label_cap) label[0] = '\0';
	if (value && value_cap) value[0] = '\0';
	if (hcu_link_in_lobby()) {
		if (label && index == 0) snprintf(label, label_cap, "LOBBY");
		if (value && index == 0) snprintf(value, value_cap, "WAITING");
		return;
	}
	if (!hcu_online_menu_game(index, &g)) return;
	{
		const char *blocked = row_block(g);
		const char *kind = hcu_link_kind_label(g->kind);
		if (label) snprintf(label, label_cap, "%s", g->name);
		if (value) {
			if (blocked)
				snprintf(value, value_cap, "%s", blocked);
			else if (kind[0])
				snprintf(value, value_cap, "%s %s %s %u/%u", kind, g->map, g->game_type,
					g->players, g->most);
			else
				snprintf(value, value_cap, "%s %s %u/%u", g->map, g->game_type,
					g->players, g->most);
		}
	}
}

const char *hcu_online_menu_status(void)
{
	if (hcu_link_status()[0]) return hcu_link_status();
	if (hcu_link_state() == HCU_LINK_CONNECTED) return "LOOKING FOR GAMES";
	if (hcu_link_state() == HCU_LINK_WAITING) return "WAITING FOR THE SERVER LIST";
	return "START THE SERVER DIRECTORY";
}

const char *hcu_online_menu_title(void)
{
	return hcu_link_in_lobby() ? "LOBBY" : "ONLINE";
}

int hcu_online_launch_pending(void) { return s_launch; }
const char *hcu_online_launch_host(void) { return s_launch_host; }
unsigned hcu_online_launch_port(void) { return s_launch_port; }
const char *hcu_online_launch_map(void) { return s_launch_map; }
unsigned hcu_online_launch_game_type(void) { return s_launch_game_type; }
const char *hcu_online_launch_token(void) { return s_launch_token; }
