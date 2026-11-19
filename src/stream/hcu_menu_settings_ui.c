#include "stream/hcu_menu_settings_ui.h"

#ifdef _EE
#include <stdio.h>
#include <string.h>

#include "stream/hcu_menu_keyboard.h"
#include "stream/hcu_menu_settings.h"

#define UI_BLUE 0xff2896ffu
#define UI_WHITE 0xffffffffu

/* The widget tags (retail tag leaves) the hooks recognise. */
enum {
	T_ARROWS, T_NAME_L, T_NAME_C, T_NAME_R, T_PROFILE_PIC, T_EMPTY, T_LEVEL_LABEL, T_LEVEL, T_SKILL_LABEL, T_SKILL,
	T_CONTROLS, T_CONTROLS_LABEL, T_X_BUTN, T_DELETE, T_DESC_TEXT, T_DESC_PIC, T_PROFILE_LABEL, T_HELP, T_JOY_SPIN,
	T_BTN_SPIN, T_ADV_HELP, T_ADV_HEADER, T_CANCEL, T_ACCEPT_NEW, T_A_BUTN, T_COUNT
};
static const char *const k_tag_names[T_COUNT] = {
	"player_profiles_list", "player_profile_left_name", "player_profile_center_name", "player_profile_right_name",
	"qtr_screen_profile_color_pic", "empty_profile_slot_text", "current_level_label", "current_level",
	"skill_level_label", "skill_level", "joystick_controls", "joystick_controls_label", "x_butn", "=delete",
	"profile_edit_extended_desc_text", "profile_edit_extended_desc_pic", "profile_label", "controller_help",
	"joystick_config_spinner", "button_config_spinner", "advanced_controls_help", "header_advanced_controls",
	"=cancel", "=accept_new", "a_butn"
};

static struct {
	const void *key;       /* the package these were resolved for */
	int tag[T_COUNT];
	int bm_colors, bm_marine, bm_config, bm_options;
	int l_colors, l_buttons, l_joysticks, l_defaults, l_adv, l_edit, l_yesno;
	int font_large, font_small;
} s_n;

static void resolve(const hcu_menu_ui *ui)
{
	unsigned i;
	if (s_n.key == ui->name_off && ui->name_off) return;
	for (i = 0; i < T_COUNT; ++i) s_n.tag[i] = hcu_menu_ui_find_name(ui, k_tag_names[i]);
	s_n.bm_colors = hcu_menu_ui_find_bitmap(ui, "colors_sm");
	s_n.bm_marine = hcu_menu_ui_find_bitmap(ui, "player_color_marine_large");
	s_n.bm_config = hcu_menu_ui_find_bitmap(ui, "config_controller");
	s_n.bm_options = hcu_menu_ui_find_bitmap(ui, "profile_options");
	s_n.l_colors = hcu_menu_ui_find_list(ui, "colors_list");
	s_n.l_buttons = hcu_menu_ui_find_list(ui, "var_button_config");
	s_n.l_joysticks = hcu_menu_ui_find_list(ui, "var_joystick_config");
	s_n.l_defaults = hcu_menu_ui_find_list(ui, "joystick_set_defaults_descriptions");
	s_n.l_adv = hcu_menu_ui_find_list(ui, "cap_advanced_controller_strings");
	s_n.l_edit = hcu_menu_ui_find_list(ui, "profile_edit_descriptions");
	s_n.l_yesno = hcu_menu_ui_find_list(ui, "var_invert_joystick");
	s_n.font_large = s_n.font_small = 0;
	for (i = 0; i < ui->n_fonts; ++i) {
		if (hcu_menu_ui_name_is(ui, ui->fonts[i].name, "large_ui")) s_n.font_large = (int)i;
		if (hcu_menu_ui_name_is(ui, ui->fonts[i].name, "small_ui")) s_n.font_small = (int)i;
	}
	s_n.key = ui->name_off;
}

typedef struct sctx {
	hcu_menu_pages *pages;
	const hcu_main_menu_state *state;
	unsigned row;            /* the focused row of the editor / option pages */
	unsigned count;          /* picker entries */
	int slots[HCU_MAIN_MENU_PROFILE_COUNT + 1u];
	int kind[3];             /* picker: what each of the three items shows: 0 nothing, 1 a profile, 2 the create slot */
	int slot[3];
	unsigned colors[3];      /* colour picker: the colour of each item */
	unsigned video_first;    /* VIDEO & AUDIO: the row the screen's first item slot shows in this pass */
	int video_rows_only;     /* VIDEO & AUDIO second pass: only the item rows, the rest is already drawn */
	char text[160];
} sctx;

static int is_tag(const hcu_fe_op *op, unsigned id)
{
	return s_n.tag[id] >= 0 && (int)op->tag == s_n.tag[id];
}

static void set_text(sctx *c, hcu_menu_ui_override *o, const char *text, unsigned length)
{
	if (length >= sizeof(c->text)) length = (unsigned)sizeof(c->text) - 1u;
	memcpy(c->text, text, length);
	c->text[length] = '\0';
	o->has_text = 1;
	o->text = c->text;
	o->text_length = length;
}

static void set_list(sctx *c, hcu_menu_ui_override *o, int list, unsigned index)
{
	unsigned length = 0;
	const char *s;
	if (list < 0) return;
	s = hcu_menu_ui_string(&c->pages->ui, (unsigned)list, index, &length);
	if (s) set_text(c, o, s, length);
}

static void profile_name(char out[HCU_MAIN_MENU_PROFILE_NAME_LENGTH + 1], const hcu_main_menu_profile *profile)
{
	int i;
	memcpy(out, profile->name, HCU_MAIN_MENU_PROFILE_NAME_LENGTH);
	out[HCU_MAIN_MENU_PROFILE_NAME_LENGTH] = '\0';
	for (i = HCU_MAIN_MENU_PROFILE_NAME_LENGTH - 1; i >= 0 && out[i] == ' '; --i) out[i] = '\0';
	if (!out[0]) strcpy(out, "UNNAMED");
}

static unsigned clamp_frame(const hcu_menu_ui *ui, int bitmap, unsigned frame)
{
	const hcu_fe_bitmap *bm = &ui->bitmaps[bitmap];
	return frame < bm->frame_count ? frame : (unsigned)bm->frame_count - 1u;
}

/* ---- the picker ---- */

static void picker_entries(sctx *c)
{
	const hcu_main_menu_state *state = c->state;
	unsigned row, pos;
	c->count = hcu_menu_settings_entries(state, c->slots);
	row = state->row % c->count;
	for (pos = 0; pos < 3u; ++pos) {
		unsigned idx;
		int valid;
		if (pos == 1u) { idx = row; valid = 1; }
		else if (pos == 0u) { idx = (row + c->count - 1u) % c->count; valid = c->count >= 3u; }
		else { idx = (row + 1u) % c->count; valid = c->count >= 2u; }
		c->kind[pos] = !valid ? 0 : c->slots[idx] >= 0 ? 1 : 2;
		c->slot[pos] = c->slots[idx];
	}
}

static int hook_select(void *user, const hcu_fe_op *op, hcu_menu_ui_override *o)
{
	sctx *c = (sctx *)user;
	const hcu_main_menu_state *state = c->state;
	if (op->item < 0) {
		if (is_tag(op, T_ARROWS) && c->count < 2u) { o->hide = 1; return 1; }
		/* X deletes the focused profile: there is nothing to delete on the create slot */
		if ((is_tag(op, T_X_BUTN) || is_tag(op, T_DELETE)) && c->kind[1] != 1) { o->hide = 1; return 1; }
		return 0;
	}
	if (op->item > 2) return 0;
	if (c->kind[op->item] == 0) { o->hide = 1; return 1; }
	if (is_tag(op, T_LEVEL_LABEL) || is_tag(op, T_LEVEL) || is_tag(op, T_SKILL_LABEL) || is_tag(op, T_SKILL)) {
		o->hide = 1;   /* the campaign's progress: the port has no campaign */
		return 1;
	}
	if (c->kind[op->item] == 2) {
		/* the create slot shows only its invitation */
		const int keep = is_tag(op, T_EMPTY) || (op->kind == HCU_FE_OP_BITMAP && (int)op->a != s_n.bm_colors);
		if (keep) return 0;
		o->hide = 1;
		return 1;
	}
	{
		const hcu_main_menu_profile *profile = &state->profiles[c->slot[op->item] % HCU_MAIN_MENU_PROFILE_COUNT];
		char name[HCU_MAIN_MENU_PROFILE_NAME_LENGTH + 1];
		if (is_tag(op, T_EMPTY)) { o->hide = 1; return 1; }
		if (is_tag(op, T_NAME_L) || is_tag(op, T_NAME_C) || is_tag(op, T_NAME_R)) {
			profile_name(name, profile);
			set_text(c, o, name, (unsigned)strlen(name));
			return 1;
		}
		if (op->kind == HCU_FE_OP_BITMAP && (int)op->a == s_n.bm_colors) {
			o->frame = (int)clamp_frame(&c->pages->ui, s_n.bm_colors, profile->color);
			return 1;
		}
		if (is_tag(op, T_CONTROLS)) { set_list(c, o, s_n.l_defaults, profile->invert_look ? 1u : 0u); return 1; }
	}
	return 0;
}

/* ---- the editor ---- */

static int hook_edit(void *user, const hcu_fe_op *op, hcu_menu_ui_override *o)
{
	sctx *c = (sctx *)user;
	const hcu_main_menu_profile *edit = &c->state->settings.edit;
	if (is_tag(op, T_DESC_TEXT)) { set_list(c, o, s_n.l_edit, c->row); return 1; }
	if (is_tag(op, T_DESC_PIC)) { o->frame = (int)clamp_frame(&c->pages->ui, s_n.bm_options, c->row); return 1; }
	if (is_tag(op, T_PROFILE_LABEL)) {
		/* the name follows "Current Profile:", the last line of the description */
		char name[HCU_MAIN_MENU_PROFILE_NAME_LENGTH + 1];
		unsigned length = 0, i, last = 0, width;
		const char *s = hcu_menu_ui_string(&c->pages->ui, (unsigned)s_n.l_edit, c->row, &length);
		profile_name(name, edit);
		if (!s) return 0;
		for (i = 0; i < length; ++i)
			if (s[i] == '\n') last = i + 1u;
		width = hcu_menu_ui_text_width(&c->pages->ui, op->font, s + last, length - last);
		set_text(c, o, name, (unsigned)strlen(name));
		o->has_bounds = 1; o->x0 = 294 + (int)width + 8; o->y0 = op->y0; o->x1 = 590; o->y1 = op->y1;
		return 1;
	}
	return 0;
}

/* ---- controller setup ---- */

static int hook_controller(void *user, const hcu_fe_op *op, hcu_menu_ui_override *o)
{
	sctx *c = (sctx *)user;
	const hcu_main_menu_profile *edit = &c->state->settings.edit;
	if (is_tag(op, T_HELP)) {
		/* thumbstick diagrams are frames 0..3, button diagrams 4..8 */
		o->frame = (int)clamp_frame(&c->pages->ui, s_n.bm_config,
			c->state->row == 0u ? edit->joystick_preset : 4u + edit->button_preset);
		return 1;
	}
	if (op->kind == HCU_FE_OP_TEXT && is_tag(op, T_JOY_SPIN)) { set_list(c, o, s_n.l_joysticks, edit->joystick_preset); return 1; }
	if (op->kind == HCU_FE_OP_TEXT && is_tag(op, T_BTN_SPIN)) { set_list(c, o, s_n.l_buttons, edit->button_preset); return 1; }
	return 0;
}

/* ---- advanced controls, and VIDEO & AUDIO on the same layout ---- */

/* The package string of a yes/no value (YES first). */
static void set_yesno(sctx *c, hcu_menu_ui_override *o, int yes)
{
	set_list(c, o, s_n.l_yesno, yes ? 0u : 1u);
}

static void advanced_value(sctx *c, hcu_menu_ui_override *o, unsigned row)
{
	const hcu_main_menu_profile *edit = &c->state->settings.edit;
	char number[8];
	switch (row) {
	case 0: set_yesno(c, o, edit->invert_look); break;
	case 1: (void)snprintf(number, sizeof number, "%u", (unsigned)edit->look_sensitivity); set_text(c, o, number, (unsigned)strlen(number)); break;
	case 2: set_yesno(c, o, edit->vibration); break;
	case 3: set_yesno(c, o, edit->invert_flight); break;
	default: set_yesno(c, o, edit->auto_center); break;
	}
}

/* Help text: the retail string of the focused row's current value (cap_advanced_controller_strings: 0 inverted, 1 not,
 * 2..11 the sensitivities, then a pair per vibration, flight and auto-centre). */
static unsigned advanced_help_index(const hcu_main_menu_profile *edit, unsigned row)
{
	switch (row) {
	case 0: return edit->invert_look ? 0u : 1u;
	case 1: return 2u + (unsigned)edit->look_sensitivity - 1u;
	case 2: return edit->vibration ? 12u : 13u;
	case 3: return edit->invert_flight ? 14u : 15u;
	default: return edit->auto_center ? 16u : 17u;
	}
}

static int hook_advanced(void *user, const hcu_fe_op *op, hcu_menu_ui_override *o)
{
	sctx *c = (sctx *)user;
	if (is_tag(op, T_ADV_HELP)) { set_list(c, o, s_n.l_adv, advanced_help_index(&c->state->settings.edit, c->row)); return 1; }
	if (op->kind == HCU_FE_OP_TEXT && op->item >= 0 && op->item < 5 && op->just == HCU_FE_JUST_CENTER) {
		advanced_value(c, o, (unsigned)op->item);
		return 1;
	}
	return 0;
}

#define VIDEO_CENTER 445

/* VIDEO & AUDIO shows all its rows at once on the advanced-controls layout, which has five item slots: the screen is
 * drawn once for rows 0-4 and once more (item slots only) for rows 5-9, each row moved to its place in a list as tall
 * as the retail rows plus the help box below them (hidden on this page). The layout is measured from the screen's own
 * ops on the first frame: the label y of item slots 0 and 1, and the help box's bottom. */
static int s_video_y0, s_video_pitch, s_video_bottom;

static int video_row_dy(unsigned row, unsigned slot)
{
	int pitch;
	if (s_video_pitch <= 0 || s_video_bottom <= s_video_y0) return 0;
	pitch = (s_video_bottom - s_video_y0) / (int)HCU_VIDEO_ROW_COUNT;
	if (pitch > s_video_pitch) pitch = s_video_pitch;
	return (int)row * pitch - (int)slot * s_video_pitch;
}

static int video_layout_known(void) { return s_video_pitch > 0 && s_video_bottom > s_video_y0; }

static int hook_video(void *user, const hcu_fe_op *op, hcu_menu_ui_override *o)
{
	sctx *c = (sctx *)user;
	const hcu_main_menu_state *state = c->state;
	char value[24];
	unsigned row;
	if (op->item < 0 || op->item >= (int)HCU_VIDEO_PAGE_ROWS) {
		if (c->video_rows_only) { o->hide = 1; return 1; }
		if (is_tag(op, T_ADV_HELP)) s_video_bottom = op->y1;
		if (is_tag(op, T_ADV_HEADER) || is_tag(op, T_ADV_HELP) || is_tag(op, T_A_BUTN) || is_tag(op, T_ACCEPT_NEW)) {
			o->hide = 1;
			return 1;
		}
		if (is_tag(op, T_CANCEL)) { set_text(c, o, "=BACK", 5); return 1; }
		return 0;
	}
	if (!c->video_rows_only && op->kind == HCU_FE_OP_TEXT && op->just != HCU_FE_JUST_CENTER) {
		if (op->item == 0) s_video_y0 = op->y0;
		else if (op->item == 1) s_video_pitch = op->y0 - s_video_y0;
	}
	row = c->video_first + (unsigned)op->item;
	if (row >= HCU_VIDEO_ROW_COUNT) { o->hide = 1; return 1; }
	o->dy = video_row_dy(row, (unsigned)op->item);
	if (op->kind == HCU_FE_OP_TEXT) {
		if (op->just == HCU_FE_JUST_CENTER) {
			hcu_menu_video_value(state, row, value, sizeof value);
			set_text(c, o, value, (unsigned)strlen(value));
			/* the retail value box is three letters wide: widen it around its centre */
			o->has_bounds = 1; o->x0 = VIDEO_CENTER - 150; o->x1 = VIDEO_CENTER + 150; o->y0 = op->y0; o->y1 = op->y1;
		} else {
			const char *label = hcu_menu_video_label(row);
			set_text(c, o, label, (unsigned)strlen(label));
		}
	} else if (op->kind == HCU_FE_OP_BITMAP && (op->flags & (HCU_FE_OPF_ARROW_LEFT | HCU_FE_OPF_ARROW_RIGHT))) {
		int half;
		hcu_menu_video_value(state, row, value, sizeof value);
		half = (int)hcu_menu_ui_text_width(&c->pages->ui, (unsigned)s_n.font_large, value, (unsigned)strlen(value)) / 2;
		half -= 12;
		if (half < 0) half = 0;
		o->dx = (op->flags & HCU_FE_OPF_ARROW_LEFT) ? -half : half;
	}
	return 1;
}

/* ---- colour ---- */

static int hook_color(void *user, const hcu_fe_op *op, hcu_menu_ui_override *o)
{
	sctx *c = (sctx *)user;
	if (op->item < 0 || op->item > 2) return 0;
	if (op->kind == HCU_FE_OP_TEXT) { set_list(c, o, s_n.l_colors, c->colors[op->item]); return 1; }
	if (op->kind == HCU_FE_OP_BITMAP && (int)op->a == s_n.bm_marine) {
		o->frame = (int)clamp_frame(&c->pages->ui, s_n.bm_marine, c->colors[op->item]);
		return 1;
	}
	return 0;
}

/* ---- screens ---- */

static void screens_of(unsigned page, unsigned screens[2], unsigned *count)
{
	*count = 1;
	switch (page) {
	case HCU_MAIN_MENU_PAGE_PROFILE_SELECT: screens[0] = HCU_MENU_SCREEN_PROFILE_SELECT; break;
	case HCU_MAIN_MENU_PAGE_PROFILE_DELETE:
		screens[0] = HCU_MENU_SCREEN_PROFILE_SELECT; screens[1] = HCU_MENU_SCREEN_PROFILE_DELETE_CONFIRM; *count = 2; break;
	case HCU_MAIN_MENU_PAGE_PROFILE_EDIT: screens[0] = HCU_MENU_SCREEN_PROFILE_EDIT; break;
	case HCU_MAIN_MENU_PAGE_PROFILE_SAVING:
		screens[0] = HCU_MENU_SCREEN_PROFILE_EDIT; screens[1] = HCU_MENU_SCREEN_PROFILE_SAVING; *count = 2; break;
	case HCU_MAIN_MENU_PAGE_PROFILE_NAME: screens[0] = HCU_MENU_SCREEN_PROFILE_NAME; break;
	case HCU_MAIN_MENU_PAGE_CONTROLLER_OPTIONS: screens[0] = HCU_MENU_SCREEN_CONTROLLER_OPTIONS; break;
	case HCU_MAIN_MENU_PAGE_COLOR_SELECT: screens[0] = HCU_MENU_SCREEN_COLOR_SELECT; break;
	default: screens[0] = HCU_MENU_SCREEN_ADVANCED_CONTROLS; break; /* advanced controls and VIDEO & AUDIO */
	}
}

int hcu_menu_settings_ui_enter(hcu_menu_pages *pages, unsigned page, const video_t *video, void *dma_storage,
	size_t dma_bytes)
{
	unsigned screens[2], count;
	resolve(&pages->ui);
	screens_of(page, screens, &count);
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

void hcu_menu_settings_ui_prefetch(hcu_menu_pages *pages, const hcu_main_menu_state *state, const video_t *video,
	void *dma_storage, size_t dma_bytes)
{
	unsigned i;
	resolve(&pages->ui);
	switch (state->page) {
	case HCU_MAIN_MENU_PAGE_PROFILE_SELECT: case HCU_MAIN_MENU_PAGE_PROFILE_DELETE: {
		sctx c;
		memset(&c, 0, sizeof c);
		c.state = state;
		picker_entries(&c);
		for (i = 0; i < 3u; ++i)
			if (c.kind[i] == 1)
				want(pages, s_n.bm_colors, state->profiles[c.slot[i] % HCU_MAIN_MENU_PROFILE_COUNT].color, video,
					dma_storage, dma_bytes);
		break;
	}
	case HCU_MAIN_MENU_PAGE_PROFILE_EDIT:
		want(pages, s_n.bm_options, state->row, video, dma_storage, dma_bytes);
		break;
	case HCU_MAIN_MENU_PAGE_PROFILE_SAVING:
		want(pages, s_n.bm_options, 4u, video, dma_storage, dma_bytes);
		break;
	case HCU_MAIN_MENU_PAGE_CONTROLLER_OPTIONS:
		want(pages, s_n.bm_config, state->row == 0u ? state->settings.edit.joystick_preset :
			4u + state->settings.edit.button_preset, video, dma_storage, dma_bytes);
		break;
	case HCU_MAIN_MENU_PAGE_COLOR_SELECT:
		for (i = 0; i < 3u; ++i)
			want(pages, s_n.bm_marine, (state->row + HCU_MAIN_MENU_COLOR_COUNT + i - 1u) % HCU_MAIN_MENU_COLOR_COUNT,
				video, dma_storage, dma_bytes);
		break;
	default: break;
	}
}

/* Draws the PS2 R1 glyph and its label under the picker's key bar (retail has no such button). */
static void draw_r1_entry(hcu_menu_pages *pages, packet2_t *packet, const video_t *video)
{
	const hcu_menu_ui *ui = &pages->ui;
	static const char label[] = "VIDEO & AUDIO";
	const int x = 78, y = 440;
	hcu_menu_ui_draw_glyph(&pages->vram, packet, video, 8u, x, y + (int)ui->fonts[s_n.font_large].ascent - 15);
	hcu_menu_ui_draw_text(ui, &pages->vram, packet, video, (unsigned)s_n.font_large, label, (unsigned)sizeof(label) - 1u,
		x + HCU_FE_BUTTON_ADVANCE + 4, y, x + 320, y + 22, HCU_FE_JUST_LEFT, UI_BLUE);
}

void hcu_menu_settings_ui_draw(hcu_menu_pages *pages, const hcu_main_menu_state *state, packet2_t *packet,
	const video_t *video)
{
	sctx c;
	hcu_menu_ui_view view;
	const hcu_menu_ui *ui = &pages->ui;
	const hcu_menu_ui_plan *plan = &pages->plan;
	const hcu_menu_ui_vram *vram = &pages->vram;
	unsigned i;
	resolve(ui);
	memset(&c, 0, sizeof c);
	c.pages = pages; c.state = state; c.row = state->row;
	view.focus = -1; view.hook = NULL; view.user = &c;
	switch (state->page) {
	case HCU_MAIN_MENU_PAGE_PROFILE_SELECT: case HCU_MAIN_MENU_PAGE_PROFILE_DELETE:
		picker_entries(&c);
		view.focus = 1; view.hook = hook_select;
		hcu_menu_ui_draw_screen(ui, plan, vram, packet, video, HCU_MENU_SCREEN_PROFILE_SELECT, &view);
		if (state->page == HCU_MAIN_MENU_PAGE_PROFILE_SELECT) draw_r1_entry(pages, packet, video);
		else hcu_menu_ui_draw_screen(ui, plan, vram, packet, video, HCU_MENU_SCREEN_PROFILE_DELETE_CONFIRM, NULL);
		break;
	case HCU_MAIN_MENU_PAGE_PROFILE_EDIT: case HCU_MAIN_MENU_PAGE_PROFILE_SAVING:
		if (state->page == HCU_MAIN_MENU_PAGE_PROFILE_SAVING) c.row = 4u;
		view.focus = (int)c.row; view.hook = hook_edit;
		hcu_menu_ui_draw_screen(ui, plan, vram, packet, video, HCU_MENU_SCREEN_PROFILE_EDIT, &view);
		if (state->page == HCU_MAIN_MENU_PAGE_PROFILE_SAVING)
			hcu_menu_ui_draw_screen(ui, plan, vram, packet, video, HCU_MENU_SCREEN_PROFILE_SAVING, NULL);
		break;
	case HCU_MAIN_MENU_PAGE_PROFILE_NAME:
		hcu_menu_ui_draw_screen(ui, plan, vram, packet, video, HCU_MENU_SCREEN_PROFILE_NAME, NULL);
		hcu_menu_keyboard_draw(ui, vram, packet, video, &state->settings.keyboard);
		break;
	case HCU_MAIN_MENU_PAGE_CONTROLLER_OPTIONS:
		view.focus = (int)state->row; view.hook = hook_controller;
		hcu_menu_ui_draw_screen(ui, plan, vram, packet, video, HCU_MENU_SCREEN_CONTROLLER_OPTIONS, &view);
		break;
	case HCU_MAIN_MENU_PAGE_COLOR_SELECT:
		for (i = 0; i < 3u; ++i)
			c.colors[i] = (state->row + HCU_MAIN_MENU_COLOR_COUNT + i - 1u) % HCU_MAIN_MENU_COLOR_COUNT;
		view.focus = 1; view.hook = hook_color;
		hcu_menu_ui_draw_screen(ui, plan, vram, packet, video, HCU_MENU_SCREEN_COLOR_SELECT, &view);
		break;
	case HCU_MAIN_MENU_PAGE_ADVANCED_CONTROLS:
		view.focus = (int)state->row; view.hook = hook_advanced;
		hcu_menu_ui_draw_screen(ui, plan, vram, packet, video, HCU_MENU_SCREEN_ADVANCED_CONTROLS, &view);
		break;
	default: /* VIDEO & AUDIO: every row at once, in two passes over the five item slots */
		c.video_first = 0; c.video_rows_only = 0;
		view.focus = state->row < HCU_VIDEO_PAGE_ROWS ? (int)state->row : -1; view.hook = hook_video;
		hcu_menu_ui_draw_screen(ui, plan, vram, packet, video, HCU_MENU_SCREEN_ADVANCED_CONTROLS, &view);
		if (video_layout_known()) {
			c.video_first = HCU_VIDEO_PAGE_ROWS; c.video_rows_only = 1;
			view.focus = state->row >= HCU_VIDEO_PAGE_ROWS ? (int)state->row - (int)HCU_VIDEO_PAGE_ROWS : -1;
			hcu_menu_ui_draw_screen(ui, plan, vram, packet, video, HCU_MENU_SCREEN_ADVANCED_CONTROLS, &view);
		}
		/* no retail header: the title in the header's place */
		hcu_menu_ui_draw_text(ui, vram, packet, video, (unsigned)s_n.font_large, "VIDEO & AUDIO", 13u, 64, 44, 460, 80,
			HCU_FE_JUST_LEFT, UI_BLUE);
		break;
	}
}
#endif
