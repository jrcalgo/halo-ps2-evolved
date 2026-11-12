#include "stream/hcu_menu_gametypes_ui.h"

#ifdef _EE
#include <string.h>

#include "stream/hcu_menu_gametypes.h"
#include "stream/hcu_menu_keyboard.h"

/* The widget tags (retail tag leaves) the hooks recognise. */
enum {
	T_NAME, T_PIC = T_NAME + 3, T_DATA = T_PIC + 3, T_LOCKED = T_DATA + 3, T_X_BUTN, T_DELETE, T_Y_BUTN, T_CREATE,
	T_EDIT_DESC, T_EDIT_PIC, T_GT_LABEL, T_PICK_DESC, T_PICK_PIC, T_RULES_LABEL, T_SAVING_TEXT, T_COUNT
};
static const char *const k_tag_names[T_COUNT] = {
	"gametype_left_name", "gametype_center_name", "gametype_right_name",
	"gametype_left_pic", "gametype_center_pic", "gametype_right_pic",
	"gametype_left_data", "gametype_center_data", "gametype_right_data",
	"locked_gametype_icon", "x_butn", "=delete", "y_butn", "=create_new",
	"playlist_edit_ext_desc_text", "playlist_edit_ext_desc_pic", "gametype_label",
	"rules_list_ext_desc_text", "rules_list_ext_desc_pic", "rules_label", "warning_saving_file_text"
};

/* Strings of multiplayer_game_text for the base types (CTF, KOTH, Slayer, Oddball, Race). */
static const uint8_t k_type_text[HCU_MAIN_MENU_BUILTIN_TYPE_COUNT] = { 3, 6, 4, 5, 7 };
/* game_variant_descriptions: where each base type's "Custom Game Type" pair starts (the pair is free for all / teams). */
static const uint8_t k_type_data[HCU_MAIN_MENU_BUILTIN_TYPE_COUNT] = { 0, 6, 2, 4, 8 };

static struct {
	const void *key;       /* the package these were resolved for */
	int tag[T_COUNT];
	int bm_options, bm_rules;
} s_n;

static void resolve(const hcu_menu_ui *ui)
{
	unsigned i;
	if (s_n.key == ui->name_off && ui->name_off) return;
	for (i = 0; i < T_COUNT; ++i) s_n.tag[i] = hcu_menu_ui_find_name(ui, k_tag_names[i]);
	s_n.bm_options = hcu_menu_ui_find_bitmap(ui, "gametype_options");
	s_n.bm_rules = hcu_menu_ui_find_bitmap(ui, "rules_options");
	s_n.key = ui->name_off;
}

typedef struct gctx {
	hcu_menu_pages *pages;
	const hcu_main_menu_state *state;
	unsigned count;          /* list entries */
	unsigned selection[3];   /* list: the selection index shown at each of the three items */
	int shown[3];            /* list: whether the item shows an entry */
	int kind;                /* option pages: the option kind */
	char text[160];
} gctx;

static int is_tag(const hcu_fe_op *op, unsigned id)
{
	return s_n.tag[id] >= 0 && (int)op->tag == s_n.tag[id];
}

static void set_text(gctx *c, hcu_menu_ui_override *o, const char *text, unsigned length)
{
	if (length >= sizeof(c->text)) length = (unsigned)sizeof(c->text) - 1u;
	memcpy(c->text, text, length);
	c->text[length] = '\0';
	o->has_text = 1;
	o->text = c->text;
	o->text_length = length;
}

static void set_list(gctx *c, hcu_menu_ui_override *o, int list, unsigned index)
{
	unsigned length = 0;
	const char *s;
	if (list < 0) return;
	s = hcu_menu_ui_string(&c->pages->ui, (unsigned)list, index, &length);
	if (s) set_text(c, o, s, length);
}

static unsigned clamp_frame(const hcu_menu_ui *ui, int bitmap, unsigned frame)
{
	const hcu_fe_bitmap *bm = &ui->bitmaps[bitmap];
	return frame < bm->frame_count ? frame : (unsigned)bm->frame_count - 1u;
}

/* A name that is wider than its box breaks at the space nearest the middle (the retail boxes are two lines tall). */
static void set_name_text(gctx *c, hcu_menu_ui_override *o, const hcu_fe_op *op, const char *text, unsigned length)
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

static unsigned team_flag(const hcu_main_menu_variant *v)
{
	return v->teams != 0 || v->game_type == HCU_GAME_TEAM_SLAYER;
}

/* The name a game type shows: its saved name, or for a base type the retail name of the type. */
static void entry_name(gctx *c, hcu_menu_ui_override *o, const hcu_fe_op *op, unsigned selection,
	const hcu_main_menu_variant *v)
{
	const char *name = hcu_gt_entry_name(c->state, selection);
	if (name[0]) { set_name_text(c, o, op, name, (unsigned)strlen(name)); return; }
	{
		unsigned length = 0;
		const char *s = hcu_menu_ui_string(&c->pages->ui, (unsigned)c->pages->list_game_text,
			k_type_text[hcu_gt_base_type(v)], &length);
		if (s) set_name_text(c, o, op, s, length);
	}
}

/* ---- the list ---- */

static void list_entries(gctx *c)
{
	const unsigned pos = c->state->gt.pos;
	c->count = hcu_gt_entry_count(c->state);
	if (c->count == 0u) c->count = 1u;
	c->shown[1] = 1;
	c->shown[0] = c->count >= 3u;
	c->shown[2] = c->count >= 2u;
	c->selection[1] = hcu_gt_entry_selection(c->state, pos % c->count);
	c->selection[0] = hcu_gt_entry_selection(c->state, (pos + c->count - 1u) % c->count);
	c->selection[2] = hcu_gt_entry_selection(c->state, (pos + 1u) % c->count);
}

static int hook_list(void *user, const hcu_fe_op *op, hcu_menu_ui_override *o)
{
	gctx *c = (gctx *)user;
	hcu_main_menu_variant v;
	unsigned pos;
	if (op->item < 0) {
		/* the base game types cannot be deleted, and a full card cannot take another */
		if ((is_tag(op, T_X_BUTN) || is_tag(op, T_DELETE)) && c->selection[1] < HCU_MAIN_MENU_BUILTIN_TYPE_COUNT) {
			o->hide = 1;
			return 1;
		}
		if ((is_tag(op, T_Y_BUTN) || is_tag(op, T_CREATE)) &&
			hcu_gt_entry_count(c->state) >= HCU_MAIN_MENU_BUILTIN_TYPE_COUNT + HCU_MAIN_MENU_SAVED_VARIANT_COUNT) {
			o->hide = 1;
			return 1;
		}
		return 0;
	}
	if (op->item > 2) return 0;
	pos = (unsigned)op->item;
	if (!c->shown[pos]) { o->hide = 1; return 1; }
	if (is_tag(op, T_LOCKED)) { o->hide = 1; return 1; }
	hcu_gt_entry_variant(c->state, c->selection[pos], &v);
	if (is_tag(op, T_NAME + pos)) entry_name(c, o, op, c->selection[pos], &v);
	else if (is_tag(op, T_PIC + pos)) o->frame = (int)clamp_frame(&c->pages->ui, op->a, hcu_gt_base_type(&v));
	else if (is_tag(op, T_DATA + pos)) {
		const unsigned type = hcu_gt_base_type(&v);
		set_list(c, o, c->pages->list_variant_text, k_type_data[type] + (type != HCU_GAME_CTF && team_flag(&v) ? 1u : 0u));
	} else return 0;
	return 1;
}

/* ---- the editor and the base type list ---- */

/* The label under a description: the name of the game type being edited. */
static void edited_name(gctx *c, hcu_menu_ui_override *o, const hcu_fe_op *op)
{
	const hcu_main_menu_gt *gt = &c->state->gt;
	const char *name = gt->edit_name;
	unsigned length = (unsigned)strlen(name);
	if (!length) {
		name = hcu_menu_ui_string(&c->pages->ui, (unsigned)c->pages->list_game_text, k_type_text[hcu_gt_base_type(&gt->edit)],
			&length);
		if (!name) return;
	}
	/* one line, widened to the panel's edge: the retail box is narrower than "Capture the Flag" */
	set_text(c, o, name, length);
	o->has_bounds = 1; o->x0 = op->x0; o->y0 = op->y0; o->x1 = 592; o->y1 = op->y1;
}

static int hook_edit(void *user, const hcu_fe_op *op, hcu_menu_ui_override *o)
{
	gctx *c = (gctx *)user;
	const unsigned row = c->state->row;
	if (is_tag(op, T_EDIT_DESC)) { set_list(c, o, (int)op->a, row); return 1; }
	if (is_tag(op, T_EDIT_PIC)) { o->frame = (int)clamp_frame(&c->pages->ui, s_n.bm_options, row); return 1; }
	if (is_tag(op, T_GT_LABEL)) { edited_name(c, o, op); return 1; }
	return 0;
}

static int hook_pick(void *user, const hcu_fe_op *op, hcu_menu_ui_override *o)
{
	gctx *c = (gctx *)user;
	const hcu_main_menu_gt *gt = &c->state->gt;
	const unsigned row = c->state->row;
	if (is_tag(op, T_PICK_DESC)) { set_list(c, o, (int)op->a, row); return 1; }
	if (is_tag(op, T_PICK_PIC)) { o->frame = (int)clamp_frame(&c->pages->ui, s_n.bm_rules, row); return 1; }
	if (is_tag(op, T_RULES_LABEL)) {
		/* the retail label names the rules in force: the edited game type, while its base type is the focused row */
		if (row == hcu_gt_base_type(&gt->edit)) edited_name(c, o, op);
		else o->hide = 1;
		return 1;
	}
	return 0;
}

/* ---- the option pages ---- */

static int list_is_help(const hcu_menu_ui *ui, unsigned list)
{
	unsigned length = 0;
	const char *name;
	if (list >= ui->n_lists) return 0;
	name = hcu_menu_ui_name(ui, ui->lists[list].name, &length);
	return name && length >= 4u && memcmp(name, "cap_", 4) == 0;
}

static int hook_options(void *user, const hcu_fe_op *op, hcu_menu_ui_override *o)
{
	gctx *c = (gctx *)user;
	const hcu_main_menu_variant *work = &c->state->gt.work;
	const unsigned kind = (unsigned)c->kind;
	if (op->kind != HCU_FE_OP_TEXT || op->a == HCU_FE_NONE) return 0;
	if (op->item >= 0) {
		if ((unsigned)op->item >= hcu_gt_row_count(kind) || op->just != HCU_FE_JUST_CENTER) return 0;
		set_list(c, o, (int)op->a, hcu_gt_get(kind, (unsigned)op->item, work));
		return 1;
	}
	if (list_is_help(&c->pages->ui, op->a)) {
		set_list(c, o, (int)op->a, hcu_gt_help_index(kind, c->state->row, work));
		return 1;
	}
	return 0;
}

/* ---- the saving dialog ---- */

static int hook_saving(void *user, const hcu_fe_op *op, hcu_menu_ui_override *o)
{
	gctx *c = (gctx *)user;
	static const char text[] = "Saving... please don't\r\nturn off your PS2\r\nconsole.";
	if (op->kind == HCU_FE_OP_TEXT && is_tag(op, T_SAVING_TEXT)) { set_text(c, o, text, (unsigned)sizeof(text) - 1u); return 1; }
	return 0;
}

/* ---- screens ---- */

static unsigned option_screen(const hcu_main_menu_state *state)
{
	return hcu_gt_kind_screen((unsigned)hcu_gt_page_kind(state));
}

int hcu_menu_gt_ui_enter(hcu_menu_pages *pages, const hcu_main_menu_state *state, const video_t *video, void *dma_storage,
	size_t dma_bytes)
{
	unsigned screens[2], count = 1;
	resolve(&pages->ui);
	switch (state->page) {
	case HCU_MAIN_MENU_PAGE_GT_LIST: screens[0] = HCU_MENU_SCREEN_MP_PROFILE_SELECT; break;
	case HCU_MAIN_MENU_PAGE_GT_DELETE:
		screens[0] = HCU_MENU_SCREEN_MP_PROFILE_SELECT; screens[1] = HCU_MENU_SCREEN_MP_DELETE_CONFIRM; count = 2; break;
	case HCU_MAIN_MENU_PAGE_GT_EDIT: screens[0] = HCU_MENU_SCREEN_MP_PROFILE_EDIT; break;
	case HCU_MAIN_MENU_PAGE_GT_SAVING:
		screens[0] = HCU_MENU_SCREEN_MP_PROFILE_EDIT; screens[1] = HCU_MENU_SCREEN_PROFILE_SAVING; count = 2; break;
	case HCU_MAIN_MENU_PAGE_GT_NAME: screens[0] = HCU_MENU_SCREEN_MP_PROFILE_NAME; break;
	case HCU_MAIN_MENU_PAGE_GT_PICK: screens[0] = HCU_MENU_SCREEN_MP_GAMETYPE_PICK; break;
	default: screens[0] = option_screen(state); break;
	}
	if (count == 1u)
		return hcu_menu_ui_enter(&pages->ui, &pages->plan, &pages->vram, video, dma_storage, dma_bytes, screens[0]);
	return hcu_menu_ui_enter_screens(&pages->ui, &pages->plan, &pages->vram, video, dma_storage, dma_bytes, screens, count);
}

static void want(hcu_menu_pages *pages, int bitmap, unsigned frame, const video_t *video, void *dma_storage,
	size_t dma_bytes)
{
	const hcu_fe_bitmap *bm;
	if (bitmap < 0) return;
	bm = &pages->ui.bitmaps[bitmap];
	if (!bm->frame_count) return;
	if (frame >= bm->frame_count) frame = (unsigned)bm->frame_count - 1u;
	(void)hcu_menu_ui_prefetch(&pages->ui, &pages->plan, &pages->vram, video, dma_storage, dma_bytes, bm->first_frame + frame);
}

void hcu_menu_gt_ui_prefetch(hcu_menu_pages *pages, const hcu_main_menu_state *state, const video_t *video,
	void *dma_storage, size_t dma_bytes)
{
	resolve(&pages->ui);
	switch (state->page) {
	case HCU_MAIN_MENU_PAGE_GT_EDIT: want(pages, s_n.bm_options, state->row, video, dma_storage, dma_bytes); break;
	case HCU_MAIN_MENU_PAGE_GT_SAVING: want(pages, s_n.bm_options, 5u, video, dma_storage, dma_bytes); break;
	case HCU_MAIN_MENU_PAGE_GT_PICK: want(pages, s_n.bm_rules, state->row, video, dma_storage, dma_bytes); break;
	default: break;
	}
}

void hcu_menu_gt_ui_draw(hcu_menu_pages *pages, const hcu_main_menu_state *state, packet2_t *packet, const video_t *video)
{
	gctx c;
	hcu_menu_ui_view view;
	const hcu_menu_ui *ui = &pages->ui;
	const hcu_menu_ui_plan *plan = &pages->plan;
	const hcu_menu_ui_vram *vram = &pages->vram;
	resolve(ui);
	memset(&c, 0, sizeof c);
	c.pages = pages; c.state = state; c.kind = hcu_gt_page_kind(state);
	view.focus = -1; view.hook = NULL; view.user = &c;
	switch (state->page) {
	case HCU_MAIN_MENU_PAGE_GT_LIST: case HCU_MAIN_MENU_PAGE_GT_DELETE:
		list_entries(&c);
		view.focus = 1; view.hook = hook_list;
		hcu_menu_ui_draw_screen(ui, plan, vram, packet, video, HCU_MENU_SCREEN_MP_PROFILE_SELECT, &view);
		if (state->page == HCU_MAIN_MENU_PAGE_GT_DELETE)
			hcu_menu_ui_draw_screen(ui, plan, vram, packet, video, HCU_MENU_SCREEN_MP_DELETE_CONFIRM, NULL);
		break;
	case HCU_MAIN_MENU_PAGE_GT_EDIT: case HCU_MAIN_MENU_PAGE_GT_SAVING: {
		hcu_main_menu_state shown = *state;
		/* the splash draws over the editor with SAVE CHANGES focused */
		if (state->page == HCU_MAIN_MENU_PAGE_GT_SAVING) shown.row = 5;
		c.state = &shown;
		view.focus = (int)shown.row; view.hook = hook_edit;
		hcu_menu_ui_draw_screen(ui, plan, vram, packet, video, HCU_MENU_SCREEN_MP_PROFILE_EDIT, &view);
		if (state->page == HCU_MAIN_MENU_PAGE_GT_SAVING) {
			view.focus = -1; view.hook = hook_saving;
			hcu_menu_ui_draw_screen(ui, plan, vram, packet, video, HCU_MENU_SCREEN_PROFILE_SAVING, &view);
		}
		break;
	}
	case HCU_MAIN_MENU_PAGE_GT_NAME:
		hcu_menu_ui_draw_screen(ui, plan, vram, packet, video, HCU_MENU_SCREEN_MP_PROFILE_NAME, NULL);
		hcu_menu_keyboard_draw(ui, vram, packet, video, &state->gt.keyboard);
		break;
	case HCU_MAIN_MENU_PAGE_GT_PICK:
		view.focus = (int)state->row; view.hook = hook_pick;
		hcu_menu_ui_draw_screen(ui, plan, vram, packet, video, HCU_MENU_SCREEN_MP_GAMETYPE_PICK, &view);
		break;
	default:
		if (c.kind < 0) break;
		view.focus = (int)state->row; view.hook = hook_options;
		hcu_menu_ui_draw_screen(ui, plan, vram, packet, video, option_screen(state), &view);
		break;
	}
}
#endif
