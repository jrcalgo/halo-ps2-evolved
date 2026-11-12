#ifndef HCU_MENU_LINK_H
#define HCU_MENU_LINK_H

/* The system link screens drawn from the retail front-end package: the server list (LINK_SERVER_LIST) and the connected
 * pregame (LINK_PREGAME). The controller join before them is the split-screen join drawn with LINK_JOIN
 * (hcu_menu_pages.c). The game list and its rules live in hcu_online_menu.c; this only draws them. */

#ifdef _EE
#include <stddef.h>
#include <packet2.h>
#include "platform/video.h"
#include "stream/hcu_main_menu.h"
#include "stream/hcu_menu_pages.h"

/* The retail screen of the online page right now: the pregame while the Link holds a lobby, else the server list. */
unsigned hcu_menu_link_screen(void);
/* Makes the streamed pictures the screen shows now resident (the focused game's map and rules, the controller icons). */
void hcu_menu_link_prefetch(hcu_menu_pages *pages, const hcu_main_menu_state *state, const video_t *video,
	void *dma_storage, size_t dma_bytes);
void hcu_menu_link_draw(hcu_menu_pages *pages, const hcu_main_menu_state *state, packet2_t *packet,
	const video_t *video);
#endif

#endif
