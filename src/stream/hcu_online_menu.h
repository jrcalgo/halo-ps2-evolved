#ifndef HCU_ONLINE_MENU_H
#define HCU_ONLINE_MENU_H

#include "stream/hcu_main_menu.h"
#include "stream/hcu_link.h"

void hcu_online_set_install_probe(int (*probe)(unsigned map_index));
int hcu_online_map_index(const char *folder);
int hcu_online_map_installed(unsigned map_index);
int hcu_online_type_blocked(const char *game_type);

void hcu_online_menu_enter(hcu_main_menu_state *state);
void hcu_online_menu_refresh(hcu_main_menu_state *state);
/* Triangle edits the four IPv4 octets and TCP port; Cross saves, Circle cancels. */
void hcu_online_menu_toggle_editor(hcu_main_menu_state *state);
const char *hcu_online_menu_editor_text(void);
int hcu_online_menu_take_settings_changed(void);
enum hcu_main_menu_action hcu_online_menu_step(hcu_main_menu_state *state,
	int up, int down, int left, int right, int confirm, int back);

/* Rows are the games of the directory list, in its order (the LINK address is not a row). */
int hcu_online_menu_row_count(void);
/* The game at a row (0 when there is none, or in a lobby), the reason Cross cannot join it ("" when it can), and the
 * directory address as host:port. */
int hcu_online_menu_game(int index, const hcu_link_game **game);
const char *hcu_online_menu_block(int index);
/* The game Cross joined (a copy from that moment), NULL before any join: the pregame shows it while the Link holds the lobby. */
const hcu_link_game *hcu_online_menu_joined(void);
const char *hcu_online_menu_endpoint(void);
int hcu_online_menu_selected(void);
void hcu_online_menu_row(int index, char *label, unsigned label_cap,
	char *value, unsigned value_cap);
const char *hcu_online_menu_status(void);
const char *hcu_online_menu_title(void);

int hcu_online_launch_pending(void);
const char *hcu_online_launch_host(void);
unsigned hcu_online_launch_port(void);
const char *hcu_online_launch_map(void);
unsigned hcu_online_launch_game_type(void);
const char *hcu_online_launch_token(void);

#endif
