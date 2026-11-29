/* Host test for the system link server list model (src/stream/hcu_online_menu.c): rows are the directory's games,
 * the LINK address is not a row, a joined game is remembered for the pregame, back in the pregame leaves it. */
#include "stream/hcu_online_menu.h"

#include <stdio.h>
#include <string.h>

static int g_fail;
#define CHECK(c) do { if (!(c)) { fprintf(stderr, "online check failed line %d: %s\n", __LINE__, #c); g_fail = 1; } } while (0)

static int only_bloodgulch(unsigned map_index) { return map_index == 9u; }

static int put(uint8_t *dst, int at, const char *text)
{
	return at + hcu_link_put_string(dst + at, 64, text);
}

static int took_type(int wanted)
{
	uint8_t packet[256];
	int n, found = 0;
	while ((n = hcu_link_take_outbound(packet, (int)sizeof packet)) > 0) {
		int type = 0;
		if (hcu_link_decode(packet, n, &type, NULL, NULL, NULL) == 0 && type == wanted) found = 1;
	}
	return found;
}

int main(void)
{
	static hcu_main_menu_state state;
	uint8_t payload[160];
	const hcu_link_game *game = NULL;
	int at;
	hcu_online_set_install_probe(only_bloodgulch);
	memcpy(state.link_host, "192.168.1.224", 14);
	state.link_port = 6467;
	memcpy(state.profiles[0].name, "Chief", 5);
	hcu_online_menu_enter(&state);
	CHECK(strcmp(hcu_online_menu_endpoint(), "192.168.1.224:6467") == 0);
	hcu_online_menu_toggle_editor(&state);
	CHECK(hcu_online_menu_editor_text() != NULL);
	hcu_online_menu_step(&state, 1, 0, 0, 0, 0, 0); /* port field */
	hcu_online_menu_step(&state, 0, 0, 0, 1, 0, 0);
	hcu_online_menu_step(&state, 0, 0, 0, 0, 1, 0);
	CHECK(state.link_port == 6468 && hcu_online_menu_take_settings_changed());
	CHECK(strcmp(hcu_online_menu_endpoint(), "192.168.1.224:6468") == 0);
	hcu_online_menu_toggle_editor(&state);
	hcu_online_menu_step(&state, 0, 0, 0, 1, 0, 0);
	hcu_online_menu_step(&state, 0, 0, 0, 0, 0, 1); /* cancel */
	CHECK(strcmp(state.link_host, "192.168.1.224") == 0);

	/* no games: no rows, the cursor stays at 0, Cross and the D-pad do nothing */
	CHECK(hcu_online_menu_row_count() == 0 && hcu_online_menu_selected() == 0);
	CHECK(!hcu_online_menu_game(0, &game) && game == NULL && hcu_online_menu_block(0)[0] == '\0');
	hcu_online_menu_step(&state, 0, 1, 0, 0, 0, 0);
	hcu_online_menu_step(&state, 1, 0, 0, 0, 1, 0);
	CHECK(hcu_online_menu_selected() == 0 && !took_type(HCU_LINK_JOIN));
	CHECK(hcu_online_menu_joined() == NULL);

	/* two games: id 7 plays slayer on an installed map, id 8 is not on the cart */
	at = 0;
	payload[at++] = 2;
	payload[at++] = 0; payload[at++] = 0; payload[at++] = 0; payload[at++] = 7;
	payload[at++] = 2; payload[at++] = 16;
	at = put(payload, at, "MILENKO"); at = put(payload, at, "bloodgulch"); at = put(payload, at, "SLAYER");
	payload[at++] = 0; payload[at++] = 0; payload[at++] = 0; payload[at++] = 8;
	payload[at++] = 1; payload[at++] = 8;
	at = put(payload, at, "LOCKED"); at = put(payload, at, "sidewinder"); at = put(payload, at, "NOT ON CART");
	payload[at++] = HCU_LINK_KIND_CHUPA; payload[at++] = HCU_LINK_KIND_LAN;
	CHECK(hcu_link_ingest(HCU_LINK_WELCOME, (const uint8_t *)"\x02\x00", 2) == 0);
	CHECK(hcu_link_ingest(HCU_LINK_GAMES, payload, at) == 0);
	hcu_online_menu_step(&state, 0, 0, 0, 0, 0, 0);
	CHECK(hcu_online_menu_row_count() == 2 && hcu_online_menu_selected() == 0);
	CHECK(hcu_online_menu_game(0, &game) && game && strcmp(game->name, "MILENKO") == 0 && game->id == 7u);
	CHECK(hcu_online_menu_block(0)[0] == '\0');
	CHECK(strcmp(hcu_online_menu_block(1), "NOT ON CART") == 0);
	CHECK(!hcu_online_menu_game(2, &game) && !hcu_online_menu_game(-1, &game));

	/* the cursor wraps over the games only, and follows a game when the list reorders */
	hcu_online_menu_step(&state, 1, 0, 0, 0, 0, 0);
	CHECK(hcu_online_menu_selected() == 1 && state.row == 1);
	hcu_online_menu_step(&state, 0, 1, 0, 0, 0, 0);
	CHECK(hcu_online_menu_selected() == 0);
	hcu_online_menu_step(&state, 0, 1, 0, 0, 0, 0);
	CHECK(hcu_online_menu_selected() == 1);
	/* a blocked game is not joined; its reason is the status */
	hcu_online_menu_step(&state, 0, 0, 0, 0, 1, 0);
	CHECK(!took_type(HCU_LINK_JOIN) && strcmp(hcu_online_menu_status(), "NOT ON CART") == 0 && !hcu_online_menu_joined());
	/* the joinable one is, and is remembered */
	hcu_online_menu_step(&state, 0, 1, 0, 0, 0, 0);
	CHECK(hcu_online_menu_selected() == 0);
	hcu_online_menu_step(&state, 0, 0, 0, 0, 1, 0);
	CHECK(took_type(HCU_LINK_JOIN));
	CHECK(hcu_online_menu_joined() && hcu_online_menu_joined()->id == 7u &&
		strcmp(hcu_online_menu_joined()->name, "MILENKO") == 0);

	/* in the pregame there are no rows, and back leaves the game but stays on the page */
	CHECK(hcu_link_ingest(HCU_LINK_SCORES, (const uint8_t *)"\x04", 1) == 0);
	if (hcu_link_in_lobby()) {
		state.page = HCU_MAIN_MENU_PAGE_ONLINE;
		CHECK(hcu_online_menu_row_count() == 0 && !hcu_online_menu_game(0, &game));
		(void)took_type(HCU_LINK_LEAVE);
		hcu_online_menu_step(&state, 0, 0, 0, 0, 0, 1);
		CHECK(took_type(HCU_LINK_LEAVE) && state.page == HCU_MAIN_MENU_PAGE_ONLINE);
		CHECK(strstr(hcu_online_menu_status(), "LEAVING") != NULL);
	} else {
		fprintf(stderr, "online check: the lobby flag was not set by the SCORES packet\n");
		g_fail = 1;
	}
	hcu_link_ingest(HCU_LINK_ENDED, NULL, 0);
	/* back on the list goes to the type list's system link row */
	state.page = HCU_MAIN_MENU_PAGE_ONLINE;
	hcu_online_menu_step(&state, 0, 0, 0, 0, 0, 1);
	CHECK(state.page == HCU_MAIN_MENU_PAGE_TYPE && state.row == HCU_MAIN_MENU_TYPE_ONLINE);
	if (!g_fail) printf("online-menu-ok\n");
	return g_fail;
}
