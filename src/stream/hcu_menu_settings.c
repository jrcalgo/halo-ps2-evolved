#include "stream/hcu_menu_settings.h"

#include <stdio.h>
#include <string.h>

/* ---------------------------------------------------------------------------------------------------------------- */
/* profile model                                                                                                      */
/* ---------------------------------------------------------------------------------------------------------------- */

static const char *const k_color_names[HCU_MAIN_MENU_COLOR_COUNT] = {
	"White", "Black", "Red", "Blue", "Gray", "Yellow", "Green", "Pink", "Purple", "Cyan", "Cobalt", "Orange", "Teal",
	"Sage", "Brown", "Tan", "Maroon", "Salmon"
};
static const char *const k_button_names[HCU_MAIN_MENU_BUTTON_PRESETS] = {
	"DEFAULT", "SOUTHPAW", "JUMPY", "BOXER", "GREEN THUMB"
};
static const char *const k_joystick_names[HCU_MAIN_MENU_JOYSTICK_PRESETS] = {
	"DEFAULT", "SOUTHPAW", "LEGACY", "LEGACY SOUTHPAW"
};

const char *hcu_menu_color_name(unsigned color)
{
	return k_color_names[color % HCU_MAIN_MENU_COLOR_COUNT];
}

const char *hcu_menu_button_preset_name(unsigned preset)
{
	return k_button_names[preset % HCU_MAIN_MENU_BUTTON_PRESETS];
}

const char *hcu_menu_joystick_preset_name(unsigned preset)
{
	return k_joystick_names[preset % HCU_MAIN_MENU_JOYSTICK_PRESETS];
}

void hcu_menu_profile_defaults(hcu_main_menu_profile *profile, unsigned slot)
{
	memset(profile, 0, sizeof(*profile));
	(void)snprintf(profile->name, sizeof(profile->name), "SPARTAN %u", slot + 1u);
	profile->name[HCU_MAIN_MENU_PROFILE_NAME_LENGTH] = '\0';
	profile->color = (uint8_t)hcu_main_menu_retail_color(slot % 8u);
	profile->look_sensitivity = HCU_MAIN_MENU_DEFAULT_SENSITIVITY;
	profile->vibration = 1;
}

void hcu_menu_profile_sanitize(hcu_main_menu_profile *profile, unsigned slot)
{
	unsigned i;
	profile->name[HCU_MAIN_MENU_PROFILE_NAME_LENGTH] = '\0';
	for (i = 0; profile->name[i]; ++i)
		if ((unsigned char)profile->name[i] < 0x20u || (unsigned char)profile->name[i] > 0x7eu) profile->name[i] = ' ';
	if (profile->color >= HCU_MAIN_MENU_COLOR_COUNT) profile->color = (uint8_t)hcu_main_menu_retail_color(slot % 8u);
	if (profile->button_preset >= HCU_MAIN_MENU_BUTTON_PRESETS) profile->button_preset = 0;
	if (profile->joystick_preset >= HCU_MAIN_MENU_JOYSTICK_PRESETS) profile->joystick_preset = 0;
	if (profile->look_sensitivity < 1u || profile->look_sensitivity > 10u)
		profile->look_sensitivity = HCU_MAIN_MENU_DEFAULT_SENSITIVITY;
	profile->invert_look = profile->invert_look != 0;
	profile->vibration = profile->vibration != 0;
	profile->invert_flight = profile->invert_flight != 0;
	profile->auto_center = profile->auto_center != 0;
}

void hcu_menu_profile_from_legacy(hcu_main_menu_profile *profile, const uint8_t legacy[HCU_MENU_PROFILE_LEGACY_BYTES],
	unsigned slot)
{
	/* old control layouts: DEFAULT, SOUTHPAW, BOXER, GREEN THUMB, LEGACY as (button preset, joystick preset) */
	static const uint8_t layouts[5][2] = { { 0, 0 }, { 0, 1 }, { 3, 0 }, { 4, 0 }, { 0, 2 } };
	unsigned layout = legacy[13], armor = legacy[14];
	memset(profile, 0, sizeof(*profile));
	memcpy(profile->name, legacy, HCU_MAIN_MENU_PROFILE_NAME_LENGTH);
	profile->button_preset = layouts[layout < 5u ? layout : 0u][0];
	profile->joystick_preset = layouts[layout < 5u ? layout : 0u][1];
	profile->color = (uint8_t)hcu_main_menu_retail_color(armor < 8u ? armor : slot % 8u);
	profile->invert_look = legacy[15] != 0;
	profile->look_sensitivity = legacy[16];
	profile->vibration = legacy[17] != 0;
	hcu_menu_profile_sanitize(profile, slot);
}

/* ---------------------------------------------------------------------------------------------------------------- */
/* memory-card record                                                                                                 */
/* ---------------------------------------------------------------------------------------------------------------- */

#define MAGIC 0x32525048u /* HPR2 */
#define VARIANT_BYTES (sizeof(hcu_main_menu_variant))
/* time_limit is the last byte of a game type: a version 3 record is the same without it */
typedef char variant_time_is_last[(offsetof(hcu_main_menu_variant, time_limit) + 1u == sizeof(hcu_main_menu_variant)) ? 1 : -1];
/* The old records were whole C structs written with sizeof(): four-byte aligned, so two bytes of tail padding follow the
 * reserved area (v4 644, v3 628, v2 212 bytes with the current game type size); the fields themselves are packed. */
#define OLD_ROUND(n) (((n) + 3u) & ~3u)
#define V4_BYTES OLD_ROUND(16u + HCU_MENU_PROFILE_LEGACY_BYTES + HCU_MAIN_MENU_SAVED_VARIANT_COUNT * VARIANT_BYTES + 32u)
#define V3_BYTES (V4_BYTES - HCU_MAIN_MENU_SAVED_VARIANT_COUNT)
#define V2_BYTES OLD_ROUND(16u + HCU_MENU_PROFILE_LEGACY_BYTES + 4u * VARIANT_BYTES + 32u)

static uint32_t rd32(const uint8_t *p)
{
	return (uint32_t)p[0] | (uint32_t)p[1] << 8 | (uint32_t)p[2] << 16 | (uint32_t)p[3] << 24;
}

static void wr32(uint8_t *p, uint32_t v)
{
	p[0] = (uint8_t)v; p[1] = (uint8_t)(v >> 8); p[2] = (uint8_t)(v >> 16); p[3] = (uint8_t)(v >> 24);
}

/* FNV-1a over the record with the checksum field (bytes 8..11) as zero: the same function as the other memory-card
 * files of the menu, so every version keeps its checksum. */
static uint32_t checksum(const uint8_t *record, size_t size)
{
	uint32_t hash = 2166136261u;
	size_t i;
	for (i = 0; i < size; ++i) {
		uint8_t value = i >= 8u && i < 12u ? 0 : record[i];
		hash ^= value; hash *= 16777619u;
	}
	return hash;
}

size_t hcu_menu_profile_record_encode(uint8_t *out, size_t cap, unsigned slot, const hcu_main_menu_profile *profile,
	const hcu_main_menu_variant variants[HCU_MAIN_MENU_SAVED_VARIANT_COUNT])
{
	uint8_t *p;
	if (cap < HCU_MENU_PROFILE_RECORD_BYTES) return 0;
	memset(out, 0, HCU_MENU_PROFILE_RECORD_BYTES);
	wr32(out, MAGIC);
	wr32(out + 4, HCU_MENU_PROFILE_RECORD_VERSION);
	wr32(out + 12, slot);
	p = out + 16;
	memcpy(p, profile->name, sizeof(profile->name));
	p += sizeof(profile->name);
	*p++ = profile->color; *p++ = profile->button_preset; *p++ = profile->joystick_preset;
	*p++ = profile->look_sensitivity; *p++ = profile->invert_look; *p++ = profile->vibration;
	*p++ = profile->invert_flight; *p++ = profile->auto_center;
	memcpy(p, variants, HCU_MAIN_MENU_SAVED_VARIANT_COUNT * VARIANT_BYTES);
	wr32(out + 8, checksum(out, HCU_MENU_PROFILE_RECORD_BYTES));
	return HCU_MENU_PROFILE_RECORD_BYTES;
}

unsigned hcu_menu_profile_record_decode(const uint8_t *in, size_t bytes, unsigned slot, hcu_main_menu_profile *profile,
	hcu_main_menu_variant variants[HCU_MAIN_MENU_SAVED_VARIANT_COUNT])
{
	unsigned version, i, stride, count;
	const uint8_t *src;
	size_t total;
	if (bytes < 16u || rd32(in) != MAGIC || rd32(in + 12) != slot) return 0;
	version = rd32(in + 4);
	switch (version) {
	case 5: total = HCU_MENU_PROFILE_RECORD_BYTES; break;
	case 4: total = V4_BYTES; break;
	case 3: total = V3_BYTES; break;
	case 2: total = V2_BYTES; break;
	default: return 0;
	}
	if (bytes != total || rd32(in + 8) != checksum(in, total)) return 0;
	if (version == 5) {
		const uint8_t *p = in + 16;
		memset(profile, 0, sizeof(*profile));
		memcpy(profile->name, p, sizeof(profile->name));
		p += sizeof(profile->name);
		profile->color = *p++; profile->button_preset = *p++; profile->joystick_preset = *p++;
		profile->look_sensitivity = *p++; profile->invert_look = *p++; profile->vibration = *p++;
		profile->invert_flight = *p++; profile->auto_center = *p++;
		hcu_menu_profile_sanitize(profile, slot);
		src = in + 16 + HCU_MENU_PROFILE_BYTES;
		stride = (unsigned)VARIANT_BYTES; count = HCU_MAIN_MENU_SAVED_VARIANT_COUNT;
	} else {
		hcu_menu_profile_from_legacy(profile, in + 16, slot);
		src = in + 16 + HCU_MENU_PROFILE_LEGACY_BYTES;
		stride = version == 3 ? (unsigned)VARIANT_BYTES - 1u : (unsigned)VARIANT_BYTES;
		count = version == 2 ? 4u : HCU_MAIN_MENU_SAVED_VARIANT_COUNT;
	}
	memset(variants, 0, HCU_MAIN_MENU_SAVED_VARIANT_COUNT * VARIANT_BYTES);
	for (i = 0; i < count; ++i) memcpy(&variants[i], src + (size_t)i * stride, stride);
	return version;
}

/* ---------------------------------------------------------------------------------------------------------------- */
/* the page flow                                                                                                      */
/* ---------------------------------------------------------------------------------------------------------------- */

enum { EDIT_NAME, EDIT_CONTROLLER, EDIT_ADVANCED, EDIT_COLOR, EDIT_SAVE, EDIT_ROWS };
enum { ADV_INVERT, ADV_SENSITIVITY, ADV_VIBRATION, ADV_FLIGHT, ADV_CENTER, ADV_ROWS };
enum { CTL_JOYSTICK, CTL_BUTTON, CTL_ROWS };

static unsigned wrap(unsigned value, int step, unsigned count)
{
	if (!count) return 0;
	if (step < 0) return value ? value - 1u : count - 1u;
	return value + 1u < count ? value + 1u : 0u;
}

int hcu_menu_settings_handles(unsigned page)
{
	switch (page) {
	case HCU_MAIN_MENU_PAGE_PROFILE_SELECT: case HCU_MAIN_MENU_PAGE_PROFILE_EDIT: case HCU_MAIN_MENU_PAGE_PROFILE_NAME:
	case HCU_MAIN_MENU_PAGE_CONTROLLER_OPTIONS: case HCU_MAIN_MENU_PAGE_ADVANCED_CONTROLS:
	case HCU_MAIN_MENU_PAGE_COLOR_SELECT: case HCU_MAIN_MENU_PAGE_PROFILE_DELETE: case HCU_MAIN_MENU_PAGE_PROFILE_SAVING:
	case HCU_MAIN_MENU_PAGE_VIDEO_SETTINGS:
		return 1;
	default: return 0;
	}
}

void hcu_menu_settings_buttons(hcu_main_menu_state *state, unsigned mask)
{
	if (!state) return;
	state->settings.buttons = (uint16_t)mask;
	state->settings.buttons_valid = 1;
}

unsigned hcu_menu_settings_entries(const hcu_main_menu_state *state, int slots[HCU_MAIN_MENU_PROFILE_COUNT + 1u])
{
	unsigned slot, count = 0;
	for (slot = 0; slot < HCU_MAIN_MENU_PROFILE_COUNT; ++slot)
		if (state->profile_present_mask & (1u << slot)) slots[count++] = (int)slot;
	if (count < HCU_MAIN_MENU_PROFILE_COUNT) slots[count++] = -1;
	return count;
}

unsigned hcu_menu_settings_entry_of(const hcu_main_menu_state *state, unsigned slot)
{
	int slots[HCU_MAIN_MENU_PROFILE_COUNT + 1u];
	unsigned i, count = hcu_menu_settings_entries(state, slots);
	for (i = 0; i < count; ++i)
		if (slots[i] == (int)slot) return i;
	return 0;
}

static int first_empty_slot(const hcu_main_menu_state *state)
{
	unsigned slot;
	for (slot = 0; slot < HCU_MAIN_MENU_PROFILE_COUNT; ++slot)
		if (!(state->profile_present_mask & (1u << slot))) return (int)slot;
	return -1;
}

void hcu_menu_settings_enter(hcu_main_menu_state *state)
{
	if (!state) return;
	state->page = HCU_MAIN_MENU_PAGE_PROFILE_SELECT;
	state->row = (uint8_t)hcu_menu_settings_entry_of(state, state->port_profile[0]);
}

/* Opens the editor on `slot` (an existing profile, or an empty slot that becomes a new profile on SAVE CHANGES). */
static void begin_edit(hcu_main_menu_state *state, unsigned slot, int creating)
{
	hcu_menu_settings_state *s = &state->settings;
	if (creating) hcu_menu_profile_defaults(&s->edit, slot);
	else s->edit = state->profiles[slot];
	s->backup = s->edit;
	s->edit_slot = (uint8_t)slot;
	s->creating = creating != 0;
	state->profile_index = (uint8_t)slot;
	state->page = HCU_MAIN_MENU_PAGE_PROFILE_EDIT;
	state->row = EDIT_NAME;
}

int hcu_main_menu_create_profile(hcu_main_menu_state *state)
{
	int slot;
	if (!state || state->page != HCU_MAIN_MENU_PAGE_PROFILE_SELECT) return 0;
	slot = first_empty_slot(state);
	if (slot < 0) return 0;
	begin_edit(state, (unsigned)slot, 1);
	return 1;
}

static void trim_name(char *name)
{
	size_t n = strlen(name);
	while (n && name[n - 1u] == ' ') name[--n] = '\0';
}

static void back_to_picker(hcu_main_menu_state *state, unsigned slot)
{
	state->page = HCU_MAIN_MENU_PAGE_PROFILE_SELECT;
	state->row = (uint8_t)hcu_menu_settings_entry_of(state, slot);
}

static void commit_profile(hcu_main_menu_state *state)
{
	hcu_menu_settings_state *s = &state->settings;
	unsigned slot = s->edit_slot;
	hcu_menu_profile_sanitize(&s->edit, slot);
	trim_name(s->edit.name);
	if (!s->edit.name[0]) (void)snprintf(s->edit.name, sizeof s->edit.name, "SPARTAN %u", slot + 1u);
	if (s->creating) memset(state->saved_variants[slot], 0, sizeof(state->saved_variants[slot]));
	state->profiles[slot] = s->edit;
	state->profile_present_mask |= (uint32_t)(1u << slot);
	s->io_save_mask |= (uint32_t)(1u << slot);
	s->creating = 0;
}

static void delete_profile(hcu_main_menu_state *state, unsigned slot)
{
	hcu_menu_profile_defaults(&state->profiles[slot], slot);
	memset(state->saved_variants[slot], 0, sizeof(state->saved_variants[slot]));
	state->profile_present_mask &= ~(uint32_t)(1u << slot);
	state->settings.io_delete_mask |= (uint32_t)(1u << slot);
	state->settings.io_save_mask &= ~(uint32_t)(1u << slot);
}

void hcu_menu_video_adjust(hcu_main_menu_state *state, unsigned row, int step)
{
	switch (row) {
	case HCU_VIDEO_RESOLUTION: state->resolution = (uint8_t)wrap(state->resolution, step, 4); break;
	case HCU_VIDEO_ANIMATIONS: state->animation_rate ^= 1; break;
	case HCU_VIDEO_PARTICLES: state->particles ^= 1; break;
	case HCU_VIDEO_VIEW_MODEL: state->view_model = (uint8_t)wrap(state->view_model, step, 4); break;
	case HCU_VIDEO_TERRAIN: state->terrain_detail = (uint8_t)wrap(state->terrain_detail, step, 4); break;
	case HCU_VIDEO_WIDESCREEN: state->widescreen ^= 1; break;
	case HCU_VIDEO_HUD_INSET: state->hud_inset = (uint8_t)wrap(state->hud_inset, step, 6); break;
	case HCU_VIDEO_FPS: state->fps_counter ^= 1; break;
	case HCU_VIDEO_SUBTITLES: state->subtitles ^= 1; break;
	case HCU_VIDEO_FOV: {
		int fov = (int)state->fov + step * HCU_MENU_FOV_STEP;
		state->fov = (uint8_t)(fov < HCU_MENU_FOV_MIN ? HCU_MENU_FOV_MIN : fov > HCU_MENU_FOV_MAX ? HCU_MENU_FOV_MAX : fov);
		break;
	}
	default: break;
	}
}

const char *hcu_menu_video_label(unsigned row)
{
	static const char *const labels[HCU_VIDEO_ROW_COUNT] = {
		"3D RESOLUTION:", "ANIMATIONS:", "PARTICLES:", "VIEW MODEL:", "TERRAIN DETAIL:", "WIDESCREEN:", "HUD INSET:",
		"FPS COUNTER:", "SUBTITLES:", "FIELD OF VIEW:"
	};
	return row < HCU_VIDEO_ROW_COUNT ? labels[row] : "";
}

void hcu_menu_video_value(const hcu_main_menu_state *state, unsigned row, char *out, size_t size)
{
	static const char *const resolutions[4] = { "STANDARD", "MEDIUM", "CHUNKY", "HIGH DETAIL" };
	static const char *const view_models[4] = { "LOW", "MEDIUM", "HIGH", "OFF IN SPLIT" };
	static const char *const terrain[4] = { "FULL", "HIGH", "MEDIUM", "LOW" };
	const char *text = "";
	char number[16];
	switch (row) {
	case HCU_VIDEO_RESOLUTION: text = resolutions[state->resolution % 4u]; break;
	case HCU_VIDEO_ANIMATIONS: text = state->animation_rate ? "HALF RATE" : "FULL RATE"; break;
	case HCU_VIDEO_PARTICLES: text = state->particles ? "ON" : "OFF"; break;
	case HCU_VIDEO_VIEW_MODEL: text = view_models[state->view_model % 4u]; break;
	case HCU_VIDEO_TERRAIN: text = terrain[state->terrain_detail % 4u]; break;
	case HCU_VIDEO_WIDESCREEN: text = state->widescreen ? "ANAMORPHIC" : "OFF"; break;
	case HCU_VIDEO_HUD_INSET:
		if (state->hud_inset) { (void)snprintf(number, sizeof number, "%u PIXELS", state->hud_inset * 4u); text = number; }
		else text = "OFF";
		break;
	case HCU_VIDEO_FPS: text = state->fps_counter ? "ON" : "OFF"; break;
	case HCU_VIDEO_SUBTITLES: text = state->subtitles ? "ON" : "OFF"; break;
	case HCU_VIDEO_FOV: (void)snprintf(number, sizeof number, "%u", (unsigned)state->fov); text = number; break;
	default: break;
	}
	(void)snprintf(out, size, "%s", text);
}

static void adjust_advanced(hcu_main_menu_profile *p, unsigned row, int step)
{
	switch (row) {
	case ADV_INVERT: p->invert_look ^= 1; break;
	case ADV_SENSITIVITY: p->look_sensitivity = (uint8_t)(wrap((unsigned)p->look_sensitivity - 1u, step, 10u) + 1u); break;
	case ADV_VIBRATION: p->vibration ^= 1; break;
	case ADV_FLIGHT: p->invert_flight ^= 1; break;
	case ADV_CENTER: p->auto_center ^= 1; break;
	default: break;
	}
}

static void video_focus(hcu_main_menu_state *state)
{
	hcu_menu_settings_state *s = &state->settings;
	if (state->row < s->video_top) s->video_top = state->row;
	if (state->row >= s->video_top + HCU_VIDEO_PAGE_ROWS) s->video_top = (uint8_t)(state->row - HCU_VIDEO_PAGE_ROWS + 1u);
}

enum hcu_main_menu_action hcu_menu_settings_step(hcu_main_menu_state *state, int up, int down, int left, int right,
	int confirm, int back)
{
	hcu_menu_settings_state *s;
	unsigned raw, slot, count;
	int slots[HCU_MAIN_MENU_PROFILE_COUNT + 1u];
	if (!state) return HCU_MAIN_MENU_ACTION_NONE;
	s = &state->settings;
	raw = s->buttons_valid ? s->buttons : ((confirm ? HCU_SET_CROSS : 0u) | (back ? HCU_SET_CIRCLE : 0u));
	s->buttons_valid = 0; s->buttons = 0;
	switch (state->page) {
	case HCU_MAIN_MENU_PAGE_PROFILE_SELECT:
		count = hcu_menu_settings_entries(state, slots);
		if (state->row >= count) state->row = (uint8_t)(count - 1u);
		if (left || right) state->row = (uint8_t)wrap(state->row, left ? -1 : 1, count);
		slot = slots[state->row] >= 0 ? (unsigned)slots[state->row] : 0u;
		if (back) {
			state->page = HCU_MAIN_MENU_PAGE_TITLE; state->item = HCU_MAIN_MENU_SETTINGS; state->row = 0;
		} else if (raw & HCU_SET_R1) {
			state->page = HCU_MAIN_MENU_PAGE_VIDEO_SETTINGS; state->row = 0; s->video_top = 0;
		} else if ((raw & HCU_SET_SQUARE) && slots[state->row] >= 0) {
			s->delete_slot = (uint8_t)slot;
			state->page = HCU_MAIN_MENU_PAGE_PROFILE_DELETE;
		} else if (raw & HCU_SET_TRIANGLE) {
			(void)hcu_main_menu_create_profile(state);
		} else if (confirm) {
			if (slots[state->row] >= 0) begin_edit(state, slot, 0);
			else (void)hcu_main_menu_create_profile(state);
		}
		return HCU_MAIN_MENU_ACTION_NONE;
	case HCU_MAIN_MENU_PAGE_PROFILE_DELETE:
		slot = s->delete_slot;
		if (confirm) {
			delete_profile(state, slot);
			count = hcu_menu_settings_entries(state, slots);
			state->page = HCU_MAIN_MENU_PAGE_PROFILE_SELECT;
			if (state->row >= count) state->row = (uint8_t)(count - 1u);
		} else if (back) back_to_picker(state, slot);
		return HCU_MAIN_MENU_ACTION_NONE;
	case HCU_MAIN_MENU_PAGE_PROFILE_EDIT:
		if (back) {
			/* cancel: nothing is written; a profile that was being created never exists */
			back_to_picker(state, s->creating ? HCU_MAIN_MENU_PROFILE_COUNT : s->edit_slot);
			if (s->creating) state->row = (uint8_t)(hcu_menu_settings_entries(state, slots) - 1u);
			s->creating = 0;
			return HCU_MAIN_MENU_ACTION_NONE;
		}
		if (up) state->row = (uint8_t)wrap(state->row, -1, EDIT_ROWS);
		else if (down) state->row = (uint8_t)wrap(state->row, 1, EDIT_ROWS);
		if (!confirm) return HCU_MAIN_MENU_ACTION_NONE;
		switch (state->row) {
		case EDIT_NAME:
			hcu_menu_keyboard_open(&s->keyboard, s->edit.name, HCU_MAIN_MENU_PROFILE_NAME_LENGTH);
			state->page = HCU_MAIN_MENU_PAGE_PROFILE_NAME;
			break;
		case EDIT_CONTROLLER:
			s->backup = s->edit; state->page = HCU_MAIN_MENU_PAGE_CONTROLLER_OPTIONS; state->row = 0; break;
		case EDIT_ADVANCED:
			s->backup = s->edit; state->page = HCU_MAIN_MENU_PAGE_ADVANCED_CONTROLS; state->row = 0; break;
		case EDIT_COLOR:
			s->backup = s->edit; state->page = HCU_MAIN_MENU_PAGE_COLOR_SELECT; state->row = s->edit.color; break;
		default:
			commit_profile(state);
			s->saving_until_ms = 0;
			state->page = HCU_MAIN_MENU_PAGE_PROFILE_SAVING;
			break;
		}
		return HCU_MAIN_MENU_ACTION_NONE;
	case HCU_MAIN_MENU_PAGE_PROFILE_NAME: {
		enum hcu_menu_keyboard_result result = hcu_menu_keyboard_step(&s->keyboard, up, down, left, right,
			(raw & HCU_SET_CROSS) != 0, (raw & HCU_SET_SQUARE) != 0, (raw & HCU_SET_CIRCLE) != 0,
			(raw & HCU_SET_START) != 0);
		if (result == HCU_MENU_KEYBOARD_ACCEPTED) {
			char name[HCU_MAIN_MENU_PROFILE_NAME_LENGTH + 1u];
			memset(name, 0, sizeof name);
			memcpy(name, s->keyboard.text, s->keyboard.length < HCU_MAIN_MENU_PROFILE_NAME_LENGTH ?
				s->keyboard.length : HCU_MAIN_MENU_PROFILE_NAME_LENGTH);
			trim_name(name);
			if (name[0]) memcpy(s->edit.name, name, sizeof name);
		}
		if (result != HCU_MENU_KEYBOARD_EDITING) { state->page = HCU_MAIN_MENU_PAGE_PROFILE_EDIT; state->row = EDIT_NAME; }
		return HCU_MAIN_MENU_ACTION_NONE;
	}
	case HCU_MAIN_MENU_PAGE_CONTROLLER_OPTIONS:
		if (back) { s->edit = s->backup; state->page = HCU_MAIN_MENU_PAGE_PROFILE_EDIT; state->row = EDIT_CONTROLLER; return 0; }
		if (confirm) { state->page = HCU_MAIN_MENU_PAGE_PROFILE_EDIT; state->row = EDIT_CONTROLLER; return 0; }
		if (up || down) state->row = (uint8_t)wrap(state->row, up ? -1 : 1, CTL_ROWS);
		if (left || right) {
			if (state->row == CTL_JOYSTICK)
				s->edit.joystick_preset = (uint8_t)wrap(s->edit.joystick_preset, left ? -1 : 1, HCU_MAIN_MENU_JOYSTICK_PRESETS);
			else s->edit.button_preset = (uint8_t)wrap(s->edit.button_preset, left ? -1 : 1, HCU_MAIN_MENU_BUTTON_PRESETS);
		}
		return HCU_MAIN_MENU_ACTION_NONE;
	case HCU_MAIN_MENU_PAGE_ADVANCED_CONTROLS:
		if (back) { s->edit = s->backup; state->page = HCU_MAIN_MENU_PAGE_PROFILE_EDIT; state->row = EDIT_ADVANCED; return 0; }
		if (confirm) { state->page = HCU_MAIN_MENU_PAGE_PROFILE_EDIT; state->row = EDIT_ADVANCED; return 0; }
		if (up || down) state->row = (uint8_t)wrap(state->row, up ? -1 : 1, ADV_ROWS);
		if (left || right) adjust_advanced(&s->edit, state->row, left ? -1 : 1);
		return HCU_MAIN_MENU_ACTION_NONE;
	case HCU_MAIN_MENU_PAGE_COLOR_SELECT:
		if (back) { s->edit = s->backup; state->page = HCU_MAIN_MENU_PAGE_PROFILE_EDIT; state->row = EDIT_COLOR; return 0; }
		if (left || right) state->row = (uint8_t)wrap(state->row, left ? -1 : 1, HCU_MAIN_MENU_COLOR_COUNT);
		if (confirm) {
			s->edit.color = (uint8_t)(state->row % HCU_MAIN_MENU_COLOR_COUNT);
			state->page = HCU_MAIN_MENU_PAGE_PROFILE_EDIT; state->row = EDIT_COLOR;
		}
		return HCU_MAIN_MENU_ACTION_NONE;
	case HCU_MAIN_MENU_PAGE_PROFILE_SAVING:
		/* closes on its own (hcu_menu_settings_tick) */
		return HCU_MAIN_MENU_ACTION_NONE;
	default: /* VIDEO & AUDIO */
		if (back) {
			s->io_save_system = 1;
			back_to_picker(state, state->port_profile[0]);
			return HCU_MAIN_MENU_ACTION_NONE;
		}
		if (up || down) {
			state->row = (uint8_t)wrap(state->row, up ? -1 : 1, HCU_VIDEO_ROW_COUNT);
			video_focus(state);
		}
		if (left || right) hcu_menu_video_adjust(state, state->row, left ? -1 : 1);
		return HCU_MAIN_MENU_ACTION_NONE;
	}
}

void hcu_menu_settings_tick(hcu_main_menu_state *state, uint32_t now_ms)
{
	hcu_menu_settings_state *s;
	if (!state) return;
	s = &state->settings;
	s->now_ms = now_ms;
	if (state->page != HCU_MAIN_MENU_PAGE_PROFILE_SAVING) return;
	if (!s->saving_until_ms) {
		s->saving_until_ms = now_ms + HCU_MENU_SAVING_MS;
		if (!s->saving_until_ms) s->saving_until_ms = 1;
		return;
	}
	if ((int32_t)(now_ms - s->saving_until_ms) >= 0) {
		s->saving_until_ms = 0;
		back_to_picker(state, s->edit_slot);
	}
}

void hcu_menu_settings_take_io(hcu_main_menu_state *state, hcu_menu_settings_io *io)
{
	hcu_menu_settings_state *s = &state->settings;
	io->save_profiles = s->io_save_mask;
	io->delete_profiles = s->io_delete_mask;
	io->save_system = s->io_save_system;
	s->io_save_mask = s->io_delete_mask = 0;
	s->io_save_system = 0;
}
