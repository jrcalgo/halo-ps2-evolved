#ifndef HCU_MENU_SETTINGS_UI_H
#define HCU_MENU_SETTINGS_UI_H

/* The settings pages drawn from the retail front-end package (hcu_menu_settings.c is their logic): the profile picker
 * (3-wide spinner with colour swatches), the editor, the name screen with the on-screen keyboard, controller setup,
 * advanced controls, colour, the delete and saving dialogs, and VIDEO & AUDIO on the advanced-controls layout. */

#ifdef _EE
#include <stddef.h>
#include <packet2.h>
#include "platform/video.h"
#include "stream/hcu_main_menu.h"
#include "stream/hcu_menu_pages.h"

/* Makes the screens of `page` resident (one screen, or two for the dialogs, which draw over the page behind them).
 * Returns 0 or -1 when they do not fit. */
int hcu_menu_settings_ui_enter(hcu_menu_pages *pages, unsigned page, const video_t *video, void *dma_storage,
	size_t dma_bytes);
/* Makes the streamed pictures the page shows now resident (profile colours, the focused editor picture, the controller
 * diagram). */
void hcu_menu_settings_ui_prefetch(hcu_menu_pages *pages, const hcu_main_menu_state *state, const video_t *video,
	void *dma_storage, size_t dma_bytes);
void hcu_menu_settings_ui_draw(hcu_menu_pages *pages, const hcu_main_menu_state *state, packet2_t *packet,
	const video_t *video);
#endif

#endif
