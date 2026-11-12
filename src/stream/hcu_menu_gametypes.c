#include "stream/hcu_menu_gametypes.h"

#include <stddef.h>
#include <stdio.h>
#include <string.h>

/* ---- option rows ----
 * One table entry per retail spinner row, in the order the retail screens show them (not the order of the retail string
 * lists, where KILL IN ORDER / KILL PENALTY and the item rows are listed differently). The variant keeps the engine's
 * own encoding; `mode` says how it maps to the spinner's string index. */
enum { M_DIRECT, M_FLAG, M_SPEED };
typedef struct gt_row {
	uint16_t offset;
	uint8_t values;
	uint8_t mode;
	uint8_t team_sync;
} gt_row;
#define ROW(field, count, mode_) { (uint16_t)offsetof(hcu_main_menu_variant, field), (count), (mode_), 0 }
#define TEAM_ROW { (uint16_t)offsetof(hcu_main_menu_variant, teams), 2, M_FLAG, 1 }

static const gt_row k_ctf[] = {
	ROW(ctf_assault, 2, M_FLAG), ROW(ctf_single_flag, 6, M_DIRECT), ROW(ctf_flag_must_reset, 2, M_FLAG),
	ROW(ctf_flag_at_home, 2, M_FLAG), ROW(score_index, 5, M_DIRECT)
};
static const gt_row k_koth[] = { ROW(king_moving_hill, 2, M_FLAG), ROW(score_index, 5, M_DIRECT), TEAM_ROW };
static const gt_row k_slayer[] = {
	ROW(slayer_death_bonus, 2, M_FLAG), ROW(slayer_kill_in_order, 2, M_FLAG), ROW(slayer_kill_penalty, 2, M_FLAG),
	ROW(score_index, 5, M_DIRECT), TEAM_ROW
};
static const gt_row k_oddball[] = {
	ROW(oddball_trait_with_ball, 4, M_DIRECT), ROW(oddball_trait_without_ball, 4, M_DIRECT),
	ROW(oddball_speed_with_ball, 3, M_SPEED), ROW(oddball_ball_type, 3, M_DIRECT), ROW(oddball_random_start, 2, M_FLAG),
	ROW(oddball_ball_count, 16, M_DIRECT), ROW(score_index, 5, M_DIRECT), TEAM_ROW
};
static const gt_row k_race[] = {
	ROW(race_team_scoring, 3, M_DIRECT), ROW(race_type, 3, M_DIRECT), ROW(score_index, 6, M_DIRECT), TEAM_ROW
};
static const gt_row k_player[] = {
	ROW(lives, 4, M_DIRECT), ROW(maximum_health, 6, M_DIRECT), ROW(shields, 2, M_FLAG), ROW(respawn_time, 4, M_DIRECT),
	ROW(respawn_growth, 4, M_DIRECT), ROW(odd_man_out, 2, M_FLAG), ROW(invisible_players, 2, M_FLAG),
	ROW(suicide_penalty, 4, M_DIRECT)
};
static const gt_row k_item[] = {
	ROW(infinite_grenades, 2, M_FLAG), ROW(vehicle_set, 5, M_DIRECT), ROW(weapon_set, 10, M_DIRECT),
	ROW(starting_equipment, 2, M_DIRECT)
};
static const gt_row k_indicator[] = { ROW(radar_display, 3, M_DIRECT), ROW(other_players_radar, 2, M_FLAG),
	ROW(friends_on_screen, 2, M_FLAG) };

typedef struct gt_kind_def {
	const gt_row *rows;
	unsigned count;
	unsigned screen;
} gt_kind_def;
#define KIND(rows_, screen_) { (rows_), (unsigned)(sizeof(rows_) / sizeof((rows_)[0])), (screen_) }
static const gt_kind_def k_kinds[HCU_GT_KIND_COUNT] = {
	KIND(k_ctf, HCU_MENU_SCREEN_MP_RULES_CTF), KIND(k_koth, HCU_MENU_SCREEN_MP_RULES_KOTH),
	KIND(k_slayer, HCU_MENU_SCREEN_MP_RULES_SLAYER), KIND(k_oddball, HCU_MENU_SCREEN_MP_RULES_ODDBALL),
	KIND(k_race, HCU_MENU_SCREEN_MP_RULES_RACE), KIND(k_player, HCU_MENU_SCREEN_MP_PLAYER_OPTIONS),
	KIND(k_item, HCU_MENU_SCREEN_MP_ITEM_OPTIONS), KIND(k_indicator, HCU_MENU_SCREEN_MP_INDICATOR_OPTIONS)
};

static const gt_row *row_def(unsigned kind, unsigned row)
{
	if (kind >= HCU_GT_KIND_COUNT || row >= k_kinds[kind].count) return NULL;
	return &k_kinds[kind].rows[row];
}

unsigned hcu_gt_row_count(unsigned kind)
{
	return kind < HCU_GT_KIND_COUNT ? k_kinds[kind].count : 0u;
}

unsigned hcu_gt_row_values(unsigned kind, unsigned row)
{
	const gt_row *r = row_def(kind, row);
	return r ? r->values : 0u;
}

unsigned hcu_gt_kind_screen(unsigned kind)
{
	return kind < HCU_GT_KIND_COUNT ? k_kinds[kind].screen : HCU_MENU_SCREEN_COUNT;
}

unsigned hcu_gt_get(unsigned kind, unsigned row, const hcu_main_menu_variant *v)
{
	const gt_row *r = row_def(kind, row);
	unsigned value;
	if (!r || !v) return 0;
	value = ((const uint8_t *)v)[r->offset];
	switch (r->mode) {
	case M_FLAG: return value ? 0u : 1u;
	case M_SPEED: return (value % 3u + 2u) % 3u;
	default: return value < r->values ? value : 0u;
	}
}

void hcu_gt_set(unsigned kind, unsigned row, hcu_main_menu_variant *v, unsigned retail)
{
	const gt_row *r = row_def(kind, row);
	uint8_t *field;
	if (!r || !v) return;
	if (retail >= r->values) retail %= r->values;
	field = &((uint8_t *)v)[r->offset];
	switch (r->mode) {
	case M_FLAG: *field = retail == 0u ? 1u : 0u; break;
	case M_SPEED: *field = (uint8_t)((retail + 1u) % 3u); break;
	default: *field = (uint8_t)retail; break;
	}
	if (r->team_sync) hcu_main_menu_variant_sync_team_type(v);
}

unsigned hcu_gt_help_index(unsigned kind, unsigned row, const hcu_main_menu_variant *v)
{
	unsigned i, index = 0;
	if (kind >= HCU_GT_KIND_COUNT) return 0;
	for (i = 0; i < row && i < k_kinds[kind].count; ++i) index += k_kinds[kind].rows[i].values;
	return index + hcu_gt_get(kind, row, v);
}

unsigned hcu_gt_help_total(unsigned kind)
{
	unsigned i, total = 0;
	if (kind >= HCU_GT_KIND_COUNT) return 0;
	for (i = 0; i < k_kinds[kind].count; ++i) total += k_kinds[kind].rows[i].values;
	return total;
}

unsigned hcu_gt_base_type(const hcu_main_menu_variant *v)
{
	if (!v) return HCU_GAME_SLAYER;
	if (v->game_type == HCU_GAME_TEAM_SLAYER) return HCU_GAME_SLAYER;
	return v->game_type < HCU_MAIN_MENU_BUILTIN_TYPE_COUNT ? v->game_type : (unsigned)HCU_GAME_SLAYER;
}

int hcu_gt_page_kind(const hcu_main_menu_state *state)
{
	switch (state->page) {
	case HCU_MAIN_MENU_PAGE_GT_RULES: return (int)hcu_gt_base_type(&state->gt.work);
	case HCU_MAIN_MENU_PAGE_GT_PLAYER: return HCU_GT_PLAYER;
	case HCU_MAIN_MENU_PAGE_GT_ITEM: return HCU_GT_ITEM;
	case HCU_MAIN_MENU_PAGE_GT_INDICATOR: return HCU_GT_INDICATOR;
	default: return -1;
	}
}

/* ---- the list ---- */

static unsigned profile_of(const hcu_main_menu_state *state)
{
	return state->port_profile[0] % HCU_MAIN_MENU_PROFILE_COUNT;
}

unsigned hcu_gt_entry_count(const hcu_main_menu_state *state)
{
	const hcu_main_menu_variant *saved = state->saved_variants[profile_of(state)];
	unsigned slot, count = HCU_MAIN_MENU_BUILTIN_TYPE_COUNT;
	for (slot = 0; slot < HCU_MAIN_MENU_SAVED_VARIANT_COUNT; ++slot)
		if (saved[slot].valid) ++count;
	return count;
}

unsigned hcu_gt_entry_selection(const hcu_main_menu_state *state, unsigned index)
{
	const hcu_main_menu_variant *saved = state->saved_variants[profile_of(state)];
	unsigned slot, seen = HCU_MAIN_MENU_BUILTIN_TYPE_COUNT;
	if (index < HCU_MAIN_MENU_BUILTIN_TYPE_COUNT) return index;
	for (slot = 0; slot < HCU_MAIN_MENU_SAVED_VARIANT_COUNT; ++slot) {
		if (!saved[slot].valid) continue;
		if (seen++ == index) return HCU_MAIN_MENU_BUILTIN_TYPE_COUNT + slot;
	}
	return 0;
}

unsigned hcu_gt_entry_of_selection(const hcu_main_menu_state *state, unsigned selection)
{
	unsigned i, count = hcu_gt_entry_count(state);
	for (i = 0; i < count; ++i)
		if (hcu_gt_entry_selection(state, i) == selection) return i;
	return 0;
}

void hcu_gt_entry_variant(const hcu_main_menu_state *state, unsigned selection, hcu_main_menu_variant *out)
{
	const hcu_main_menu_variant *saved = state->saved_variants[profile_of(state)];
	unsigned slot;
	if (selection < HCU_MAIN_MENU_BUILTIN_TYPE_COUNT) {
		hcu_main_menu_variant_defaults(out, selection);
		return;
	}
	slot = selection - HCU_MAIN_MENU_BUILTIN_TYPE_COUNT;
	if (slot < HCU_MAIN_MENU_SAVED_VARIANT_COUNT && saved[slot].valid) *out = saved[slot];
	else hcu_main_menu_variant_defaults(out, HCU_GAME_SLAYER);
	hcu_main_menu_variant_sync_team_type(out);
}

const char *hcu_gt_entry_name(const hcu_main_menu_state *state, unsigned selection)
{
	if (selection < HCU_MAIN_MENU_BUILTIN_TYPE_COUNT) return "";
	return hcu_main_menu_gametype_name(state, selection - HCU_MAIN_MENU_BUILTIN_TYPE_COUNT);
}

/* ---- flow ---- */

int hcu_menu_gt_handles(unsigned page)
{
	return page >= HCU_MAIN_MENU_PAGE_GT_LIST && page <= HCU_MAIN_MENU_PAGE_GT_SAVING;
}

static unsigned wrap(unsigned value, int step, unsigned count)
{
	if (!count) return 0;
	if (step < 0) return value ? value - 1u : count - 1u;
	return value + 1u < count ? value + 1u : 0u;
}

/* Copies a name into a gametype name buffer, cut to the buffer. */
static void copy_name(char *dst, const char *src)
{
	size_t n = strlen(src);
	if (n > HCU_MAIN_MENU_GAMETYPE_NAME_LENGTH) n = HCU_MAIN_MENU_GAMETYPE_NAME_LENGTH;
	memcpy(dst, src, n);
	dst[n] = '\0';
}

static int free_slot(const hcu_main_menu_state *state)
{
	const hcu_main_menu_variant *saved = state->saved_variants[profile_of(state)];
	unsigned slot;
	for (slot = 0; slot < HCU_MAIN_MENU_SAVED_VARIANT_COUNT; ++slot)
		if (!saved[slot].valid) return (int)slot;
	return -1;
}

void hcu_menu_gt_enter(hcu_main_menu_state *state)
{
	state->page = HCU_MAIN_MENU_PAGE_GT_LIST;
	state->row = 0;
	state->gt.pos = 0;
	state->gt.source = 0xFFu;
	state->gt.dirty = 0;
}

static void go(hcu_main_menu_state *state, unsigned page, unsigned row)
{
	state->page = (uint8_t)page;
	state->row = (uint8_t)row;
}

static void begin_edit(hcu_main_menu_state *state, unsigned selection)
{
	hcu_main_menu_gt *gt = &state->gt;
	gt->source = (uint8_t)selection;
	hcu_gt_entry_variant(state, selection, &gt->edit);
	copy_name(gt->edit_name, hcu_gt_entry_name(state, selection));
	gt->edit_row = 0;
	go(state, HCU_MAIN_MENU_PAGE_GT_EDIT, 0);
}

static void begin_create(hcu_main_menu_state *state)
{
	hcu_main_menu_gt *gt = &state->gt;
	gt->source = 0xFFu;
	hcu_main_menu_variant_defaults(&gt->edit, HCU_GAME_SLAYER);
	gt->edit_name[0] = '\0';
	gt->edit_row = 0;
	go(state, HCU_MAIN_MENU_PAGE_GT_EDIT, 0);
}

/* Choosing another base game type keeps the player, item and indicator options and starts that type's own rules. */
static void apply_type(hcu_main_menu_variant *edit, unsigned type)
{
	hcu_main_menu_variant fresh;
	if (hcu_gt_base_type(edit) == type) return;
	hcu_main_menu_variant_defaults(&fresh, type);
	fresh.lives = edit->lives; fresh.maximum_health = edit->maximum_health; fresh.shields = edit->shields;
	fresh.respawn_time = edit->respawn_time; fresh.respawn_growth = edit->respawn_growth;
	fresh.odd_man_out = edit->odd_man_out; fresh.invisible_players = edit->invisible_players;
	fresh.suicide_penalty = edit->suicide_penalty; fresh.infinite_grenades = edit->infinite_grenades;
	fresh.vehicle_set = edit->vehicle_set; fresh.weapon_set = edit->weapon_set;
	fresh.starting_equipment = edit->starting_equipment; fresh.radar_display = edit->radar_display;
	fresh.other_players_radar = edit->other_players_radar; fresh.friends_on_screen = edit->friends_on_screen;
	fresh.time_limit = edit->time_limit;
	*edit = fresh;
}

static void open_options(hcu_main_menu_state *state, unsigned page, unsigned edit_row)
{
	state->gt.work = state->gt.edit;
	state->gt.edit_row = (uint8_t)edit_row;
	go(state, page, 0);
}

static void save_changes(hcu_main_menu_state *state, uint32_t now_ms)
{
	hcu_main_menu_gt *gt = &state->gt;
	hcu_main_menu_variant *saved = state->saved_variants[profile_of(state)];
	char *name;
	int slot = gt->source != 0xFFu && gt->source >= HCU_MAIN_MENU_BUILTIN_TYPE_COUNT ?
		(int)(gt->source - HCU_MAIN_MENU_BUILTIN_TYPE_COUNT) : free_slot(state);
	if (slot < 0) { go(state, HCU_MAIN_MENU_PAGE_GT_LIST, 0); return; }   /* all sixteen slots are in use */
	hcu_main_menu_variant_sync_team_type(&gt->edit);
	gt->edit.valid = 1;
	saved[slot] = gt->edit;
	name = state->gt.names[profile_of(state)][slot];
	if (gt->edit_name[0]) copy_name(name, gt->edit_name);
	else snprintf(name, HCU_MAIN_MENU_GAMETYPE_NAME_LENGTH + 1u, "Custom %u", (unsigned)(slot + 1) % 100u);
	if (state->session.variant_index == HCU_MAIN_MENU_BUILTIN_TYPE_COUNT + (unsigned)slot)
		state->session.variant = saved[slot];
	gt->saved_slot = (uint8_t)slot;
	gt->source = (uint8_t)(HCU_MAIN_MENU_BUILTIN_TYPE_COUNT + (unsigned)slot);
	gt->dirty = 1;
	gt->saving_until_ms = now_ms + HCU_GT_SAVING_MS;
	go(state, HCU_MAIN_MENU_PAGE_GT_SAVING, 0);
}

static void delete_entry(hcu_main_menu_state *state)
{
	hcu_main_menu_gt *gt = &state->gt;
	unsigned selection = hcu_gt_entry_selection(state, gt->pos), slot, count;
	if (selection < HCU_MAIN_MENU_BUILTIN_TYPE_COUNT) { go(state, HCU_MAIN_MENU_PAGE_GT_LIST, 0); return; }
	slot = selection - HCU_MAIN_MENU_BUILTIN_TYPE_COUNT;
	memset(&state->saved_variants[profile_of(state)][slot], 0, sizeof(hcu_main_menu_variant));
	memset(state->gt.names[profile_of(state)][slot], 0, HCU_MAIN_MENU_GAMETYPE_NAME_LENGTH + 1u);
	if (state->session.variant_index == selection) {
		state->session.variant_index = HCU_GAME_SLAYER;
		hcu_main_menu_variant_defaults(&state->session.variant, HCU_GAME_SLAYER);
	}
	gt->dirty = 1;
	count = hcu_gt_entry_count(state);
	if (gt->pos >= count) gt->pos = (uint8_t)(count - 1u);
	go(state, HCU_MAIN_MENU_PAGE_GT_LIST, 0);
}

/* A rules / player / item / indicator page: UP/DOWN pick the row, LEFT/RIGHT change its spinner, A accepts every change
 * of the page into the edited game type and goes back, B goes back without them. */
static void option_step(hcu_main_menu_state *state, const hcu_gt_input *in, unsigned back_page, unsigned back_row)
{
	hcu_main_menu_gt *gt = &state->gt;
	unsigned kind = (unsigned)hcu_gt_page_kind(state), rows = hcu_gt_row_count(kind);
	int step = in->left ? -1 : in->right ? 1 : 0;
	if (in->up) state->row = (uint8_t)wrap(state->row, -1, rows);
	else if (in->down) state->row = (uint8_t)wrap(state->row, 1, rows);
	if (state->row >= rows) state->row = 0;
	if (step) {
		unsigned values = hcu_gt_row_values(kind, state->row);
		hcu_gt_set(kind, state->row, &gt->work, wrap(hcu_gt_get(kind, state->row, &gt->work), step, values));
	}
	if (in->cross || in->start) {
		gt->edit = gt->work;
		hcu_main_menu_variant_sync_team_type(&gt->edit);
		go(state, back_page, back_row);
	} else if (in->circle) go(state, back_page, back_row);
}

enum hcu_main_menu_action hcu_menu_gt_step(hcu_main_menu_state *state, const hcu_gt_input *in)
{
	hcu_main_menu_gt *gt;
	if (!state || !in) return HCU_MAIN_MENU_ACTION_NONE;
	gt = &state->gt;
	switch (state->page) {
	case HCU_MAIN_MENU_PAGE_GT_LIST: {
		unsigned count = hcu_gt_entry_count(state);
		if (gt->pos >= count) gt->pos = 0;
		if (in->left) gt->pos = (uint8_t)wrap(gt->pos, -1, count);
		else if (in->right) gt->pos = (uint8_t)wrap(gt->pos, 1, count);
		if (in->cross || in->start) begin_edit(state, hcu_gt_entry_selection(state, gt->pos));
		else if (in->circle) go(state, HCU_MAIN_MENU_PAGE_TYPE, HCU_MAIN_MENU_TYPE_EDIT_GAMETYPES);
		else if (in->square) {
			/* the base game types cannot be deleted */
			if (hcu_gt_entry_selection(state, gt->pos) >= HCU_MAIN_MENU_BUILTIN_TYPE_COUNT)
				go(state, HCU_MAIN_MENU_PAGE_GT_DELETE, 0);
		} else if (in->triangle) {
			if (free_slot(state) >= 0) begin_create(state);
		}
		break;
	}
	case HCU_MAIN_MENU_PAGE_GT_EDIT:
		if (in->up) state->row = (uint8_t)wrap(state->row, -1, HCU_GT_EDIT_ROWS);
		else if (in->down) state->row = (uint8_t)wrap(state->row, 1, HCU_GT_EDIT_ROWS);
		if (state->row >= HCU_GT_EDIT_ROWS) state->row = 0;
		if (in->cross || in->start) {
			switch (state->row) {
			case 0:
				hcu_menu_keyboard_open(&gt->keyboard, gt->edit_name, HCU_MAIN_MENU_GAMETYPE_NAME_LENGTH);
				gt->edit_row = 0;
				go(state, HCU_MAIN_MENU_PAGE_GT_NAME, 0);
				break;
			case 1: gt->edit_row = 1; gt->pick_row = (uint8_t)hcu_gt_base_type(&gt->edit);
				go(state, HCU_MAIN_MENU_PAGE_GT_PICK, gt->pick_row); break;
			case 2: open_options(state, HCU_MAIN_MENU_PAGE_GT_PLAYER, 2); break;
			case 3: open_options(state, HCU_MAIN_MENU_PAGE_GT_ITEM, 3); break;
			case 4: open_options(state, HCU_MAIN_MENU_PAGE_GT_INDICATOR, 4); break;
			default: save_changes(state, in->now_ms); break;
			}
		} else if (in->circle) {
			gt->pos = (uint8_t)(gt->source != 0xFFu ? hcu_gt_entry_of_selection(state, gt->source) : 0u);
			go(state, HCU_MAIN_MENU_PAGE_GT_LIST, 0);
		}
		break;
	case HCU_MAIN_MENU_PAGE_GT_PICK:
		if (in->up) state->row = (uint8_t)wrap(state->row, -1, HCU_MAIN_MENU_BUILTIN_TYPE_COUNT);
		else if (in->down) state->row = (uint8_t)wrap(state->row, 1, HCU_MAIN_MENU_BUILTIN_TYPE_COUNT);
		if (state->row >= HCU_MAIN_MENU_BUILTIN_TYPE_COUNT) state->row = 0;
		if (in->cross || in->start) {
			gt->pick_row = state->row;
			apply_type(&gt->edit, state->row);
			open_options(state, HCU_MAIN_MENU_PAGE_GT_RULES, 1);
		} else if (in->circle) go(state, HCU_MAIN_MENU_PAGE_GT_EDIT, 1);
		break;
	case HCU_MAIN_MENU_PAGE_GT_RULES: option_step(state, in, HCU_MAIN_MENU_PAGE_GT_PICK, gt->pick_row); break;
	case HCU_MAIN_MENU_PAGE_GT_PLAYER: option_step(state, in, HCU_MAIN_MENU_PAGE_GT_EDIT, 2); break;
	case HCU_MAIN_MENU_PAGE_GT_ITEM: option_step(state, in, HCU_MAIN_MENU_PAGE_GT_EDIT, 3); break;
	case HCU_MAIN_MENU_PAGE_GT_INDICATOR: option_step(state, in, HCU_MAIN_MENU_PAGE_GT_EDIT, 4); break;
	case HCU_MAIN_MENU_PAGE_GT_NAME: {
		enum hcu_menu_keyboard_result result = hcu_menu_keyboard_step(&gt->keyboard, in->up, in->down, in->left,
			in->right, in->cross, in->square, in->circle, in->start);
		if (result == HCU_MENU_KEYBOARD_ACCEPTED) {
			copy_name(gt->edit_name, gt->keyboard.text);
			go(state, HCU_MAIN_MENU_PAGE_GT_EDIT, 0);
		} else if (result == HCU_MENU_KEYBOARD_CANCELLED) go(state, HCU_MAIN_MENU_PAGE_GT_EDIT, 0);
		break;
	}
	case HCU_MAIN_MENU_PAGE_GT_DELETE:
		if (in->cross || in->start) delete_entry(state);
		else if (in->circle) go(state, HCU_MAIN_MENU_PAGE_GT_LIST, 0);
		break;
	case HCU_MAIN_MENU_PAGE_GT_SAVING:
		if ((int32_t)(in->now_ms - gt->saving_until_ms) >= 0) {
			gt->pos = (uint8_t)hcu_gt_entry_of_selection(state, HCU_MAIN_MENU_BUILTIN_TYPE_COUNT + gt->saved_slot);
			go(state, HCU_MAIN_MENU_PAGE_GT_LIST, 0);
		}
		break;
	default: break;
	}
	return HCU_MAIN_MENU_ACTION_NONE;
}
