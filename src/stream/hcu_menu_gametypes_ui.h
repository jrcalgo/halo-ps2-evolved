#ifndef HCU_MENU_GAMETYPES_UI_H
#define HCU_MENU_GAMETYPES_UI_H

/* The EDIT GAMETYPES pages drawn from the retail front-end package (hcu_menu_gametypes.c is their logic): the 3-wide game
 * type list (MP_PROFILE_SELECT), the editor (MP_PROFILE_EDIT), the base type list (MP_GAMETYPE_PICK), the per-type rules
 * pages, the player / item / indicator pages, the name screen with the keyboard, and the delete and saving dialogs. */

#ifdef _EE
#include <stddef.h>
#include <packet2.h>
#include "platform/video.h"
#include "stream/hcu_main_menu.h"
#include "stream/hcu_menu_pages.h"

/* Makes the screens of the page resident (one screen, or two for the dialogs, which draw over the page behind them).
 * Returns 0 or -1 when they do not fit. */
int hcu_menu_gt_ui_enter(hcu_menu_pages *pages, const hcu_main_menu_state *state, const video_t *video, void *dma_storage,
	size_t dma_bytes);
/* Makes the streamed picture the page shows now resident (the focused row's description picture). */
void hcu_menu_gt_ui_prefetch(hcu_menu_pages *pages, const hcu_main_menu_state *state, const video_t *video,
	void *dma_storage, size_t dma_bytes);
void hcu_menu_gt_ui_draw(hcu_menu_pages *pages, const hcu_main_menu_state *state, packet2_t *packet, const video_t *video);
#endif

#endif
