#ifndef HCU_MENU_PAGES_H
#define HCU_MENU_PAGES_H

/* The menu pages drawn from the retail front-end package (hcu_menu_ui): title, multiplayer type, split-screen join and
 * profile panels, map and game type lists, pregame. Each page chooses its retail screen, keeps the frames of that
 * screen resident, and supplies what the retail game computes in code (the focused row, the neighbouring map names, the
 * profile names, the team and score text) through the layer's override hook. Pages that are not listed here are still
 * drawn by hcu_main_menu.c. */

#include <stddef.h>

#include "stream/hcu_main_menu.h"
#include "stream/hcu_menu_ui.h"

#ifdef _EE
#include <packet2.h>
#include "platform/video.h"

#define HCU_MENU_PAGES_TAGS 52u

typedef struct hcu_menu_pages {
	hcu_menu_ui ui;
	hcu_menu_ui_plan plan;
	hcu_menu_ui_vram vram;
	int tag[HCU_MENU_PAGES_TAGS];   /* name index of each widget tag the hooks recognise, -1 when the package lacks it */
	int bitmap_top_item, bitmap_options, bitmap_colors, bitmap_controllers;
	int list_descriptions, list_game_text, list_teams, list_variant_text, list_map_names, list_map_data;
	int panel_x[4], panel_y[4];     /* origin of the four split-screen panels on the canvas */
	unsigned resident;              /* page whose frames are resident; HCU_MENU_PAGES_NONE when none */
	unsigned failed;                /* page whose frames did not fit, so it is not retried */
	int open;
} hcu_menu_pages;

#define HCU_MENU_PAGES_NONE 0xFFFFu

/* The package stays in its file: `read` (see hcu_menu_ui_open_stream) must stay valid until close. Resolves the names
 * the pages use, plans the pool and uploads the fonts. Returns 0 or -1. */
int hcu_menu_pages_open(hcu_menu_pages *pages, uint32_t package_bytes, hcu_menu_ui_read_fn read, void *read_user,
	const hcu_menu_ui_vram *vram, const video_t *video, void *dma_storage, size_t dma_bytes);
void hcu_menu_pages_close(hcu_menu_pages *pages);
/* True when the page is drawn by this module. */
int hcu_menu_pages_handles(unsigned page);
/* Makes the page's screen resident (on a page change) and the streamed frames it shows now (the focused picture, the
 * profile colours, the controller icons). `connected_mask` has a bit per pad that is plugged in. Returns 1 when the page
 * can be drawn. It uses `dma_storage`, so call it before building the frame packet. */
int hcu_menu_pages_prepare(hcu_menu_pages *pages, const hcu_main_menu_state *state, unsigned connected_mask,
	const video_t *video, void *dma_storage, size_t dma_bytes);
void hcu_menu_pages_draw(hcu_menu_pages *pages, const hcu_main_menu_state *state, unsigned connected_mask,
	packet2_t *packet, const video_t *video);
#endif

#endif
