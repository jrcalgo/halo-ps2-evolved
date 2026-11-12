#include "stream/hcu_boot_diag.h"
#if defined(HALO_PS2_OPL_DIAG_TELEMETRY) && HALO_PS2_OPL_DIAG_TELEMETRY
#include "stream/hcu_opl_diag_telemetry.h"
#endif
#include "stream/hcu_main_menu.h"
#include "stream/hcu_map_table.h"
#include "stream/hcu_online_menu.h"
#include "stream/hcu_menu_pages.h"
#include "stream/hcu_menu_gametypes.h"
#include "stream/hcu_menu_settings.h"
#include "stream/hcu_link.h"
#include "game/hcu_chain_players.h"

#include <stddef.h>
#include <string.h>
#include <stdio.h>
#include <stdlib.h>

#if defined(__mips__)
#include "stream/hcu_spu_playback.h"
#include "stream/hcu_spu_stream.h"
#include "stream/hcu_file_bridge.h"
#include "stream/hcu_loading_screen.h"

/* Milliseconds since the menu began, from the EE system timer. The menu draws slower than 60 Hz on real
 * hardware and in the emulator, so animation and music timing cannot count frames. */
static unsigned menu_elapsed_ms(void);

static void menu_sound(const char *path, unsigned event, unsigned frame)
{
	hcu_sound_request request;
	if (!hcu_spu_ready()) return;
	memset(&request, 0, sizeof(request));
	request.event = (uint16_t)event;
	request.owner_kind = HCU_SOUND_OWNER_UNATTACHED;
	request.owner_datum = path[6] == 'm' ? 0x4843554du : frame;
	/* Keep the retail title music at its extracted tag gain. It is a single
	 * menu voice, so it does not need the extra attenuation used for UI SFX. */
	request.gain = path[6] == 'm' ? 1.0f : 0.8f;
	request.pitch = 1.0f;
	request.priority = path[6] == 'm' ? 1 : 3;
	request.game_time = menu_elapsed_ms();
	(void)frame;
	printf("HALO_PS2_LOCAL menu-sound begin path=%s event=%u\n", path, event);
	hcu_spu_request(&request, hcu_spu_name_hash(path));
	printf("HALO_PS2_LOCAL menu-sound end path=%s\n", path);
}
#endif

/* GS-ready assets derived from the user's retail Halo CE ui.map.  The ring's
 * landscape and plated hull remain separate, as they are in the retail scene.
 * The PS2 game loads these from its asset package to keep the ELF in budget. */
#if !defined(__mips__)
__asm__(
	".section .rodata\n"
	".balign 64\n"
	".global hcu_main_menu_ring_inner_t8\n"
	"hcu_main_menu_ring_inner_t8:\n"
	".incbin \"src/stream/assets/halo_ce_ring_inner.t8\"\n"
	".balign 64\n"
	".global hcu_main_menu_ring_outer_t8\n"
	"hcu_main_menu_ring_outer_t8:\n"
	".incbin \"src/stream/assets/halo_ce_ring_outer.t8\"\n"
	".balign 64\n"
	".global hcu_main_menu_map_atlas_rgb5a1\n"
	"hcu_main_menu_map_atlas_rgb5a1:\n"
	".incbin \"src/stream/assets/halo_ce_map_atlas.rgb5a1\"\n"
	".balign 64\n"
	".global hcu_main_menu_gametype_atlas_rgb5a1\n"
	"hcu_main_menu_gametype_atlas_rgb5a1:\n"
	".incbin \"src/stream/assets/halo_ce_gametype_atlas.rgb5a1\"\n"
	".balign 64\n"
	".global hcu_main_menu_logo_rgb5a1\n"
	"hcu_main_menu_logo_rgb5a1:\n"
	".incbin \"src/stream/assets/halo_ce_logo.rgb5a1\"\n"
	".balign 64\n"
	".global hcu_main_menu_buttons_rgb5a1\n"
	"hcu_main_menu_buttons_rgb5a1:\n"
	".incbin \"src/stream/assets/halo_ce_buttons.rgb5a1\"\n"
	".balign 64\n"
	".global hcu_main_menu_planet_t8\n"
	"hcu_main_menu_planet_t8:\n"
	".incbin \"src/stream/assets/halo_ce_planet.t8\"\n"
	".balign 64\n"
	".global hcu_main_menu_space_rgb5a1\n"
	"hcu_main_menu_space_rgb5a1:\n"
	".incbin \"src/stream/assets/halo_ce_space.rgb5a1\"\n"
	".balign 64\n"
	".global hcu_main_menu_stars_t8\n"
	"hcu_main_menu_stars_t8:\n"
	".incbin \"src/stream/assets/halo_ce_stars.t8\"\n"
	".balign 64\n"
	".global hcu_main_menu_galaxy_t8\n"
	"hcu_main_menu_galaxy_t8:\n"
	".incbin \"src/stream/assets/halo_ce_galaxy.t8\"\n"
	".balign 64\n"
	".global hcu_main_menu_hd_cluts\n"
	"hcu_main_menu_hd_cluts:\n"
	".incbin \"src/stream/assets/halo_ce_hd_cluts.bin\"\n"
	".balign 16\n"
	".global hcu_main_menu_sky_mesh_bin\n"
	"hcu_main_menu_sky_mesh_bin:\n"
	".incbin \"src/stream/assets/halo_ce_sky_mesh.bin\"\n"
	".global hcu_main_menu_sky_mesh_end\n"
	"hcu_main_menu_sky_mesh_end:\n"
	".balign 16\n"
	".global hcu_main_menu_mp_ui_bin\n"
	"hcu_main_menu_mp_ui_bin:\n"
	".incbin \"src/stream/assets/halo_ce_mp_ui.bin\"\n"
	".balign 16\n"
	".global hcu_main_menu_camera_bin\n"
	"hcu_main_menu_camera_bin:\n"
	".incbin \"src/stream/assets/halo_ce_camera.bin\"\n"
	".balign 16\n"
	".global hcu_main_menu_ring_mesh_bin\n"
	"hcu_main_menu_ring_mesh_bin:\n"
	".incbin \"src/stream/assets/halo_ce_ring_mesh.bin\"\n"
	".global hcu_main_menu_ring_mesh_end\n"
	"hcu_main_menu_ring_mesh_end:\n"
	".previous\n");

extern const uint8_t hcu_main_menu_ring_inner_t8[];
extern const uint8_t hcu_main_menu_ring_outer_t8[];
extern const uint16_t hcu_main_menu_map_atlas_rgb5a1[];
extern const uint16_t hcu_main_menu_gametype_atlas_rgb5a1[];
extern const uint16_t hcu_main_menu_logo_rgb5a1[];
extern const uint16_t hcu_main_menu_buttons_rgb5a1[];
extern const uint8_t hcu_main_menu_planet_t8[];
extern const uint16_t hcu_main_menu_space_rgb5a1[];
extern const uint8_t hcu_main_menu_stars_t8[];
extern const uint8_t hcu_main_menu_galaxy_t8[];
extern const uint8_t hcu_main_menu_hd_cluts[];
extern const uint8_t hcu_main_menu_sky_mesh_bin[];
extern const uint8_t hcu_main_menu_sky_mesh_end[];
extern const uint8_t hcu_main_menu_mp_ui_bin[];
extern const uint8_t hcu_main_menu_camera_bin[];
extern const uint8_t hcu_main_menu_ring_mesh_bin[];
extern const uint8_t hcu_main_menu_ring_mesh_end[];
#endif

/* Controller glyphs are small enough to keep in the ELF. A disc package that
 * already includes the atlas is preferred; an older package uses this copy. */
__asm__(
	".section .rodata\n"
	".balign 64\n"
	".global hcu_main_menu_glyphs_rgb5a1\n"
	"hcu_main_menu_glyphs_rgb5a1:\n"
	".incbin \"src/stream/assets/ps2_button_glyphs.rgb5a1\"\n"
	".previous\n");

extern const uint16_t hcu_main_menu_glyphs_rgb5a1[];

static const char *const s_title_items[HCU_MAIN_MENU_ITEM_COUNT] = {
	"MULTIPLAYER", "SETTINGS"
};

static const char *const s_maps[HCU_MAIN_MENU_MAP_COUNT] = {
	"BATTLE CREEK", "SIDEWINDER", "DAMNATION", "RAT RACE", "PRISONER",
	"HANG 'EM HIGH", "CHILL OUT", "DERELICT", "BOARDING ACTION",
	"BLOOD GULCH", "WIZARD", "CHIRON TL-34", "LONGEST"
};

static const char *const s_game_types[HCU_MAIN_MENU_GAME_TYPE_COUNT] = {
	"CAPTURE THE FLAG", "KING OF THE HILL", "SLAYER", "ODDBALL", "RACE",
	"TEAM SLAYER"
};

enum {
	LOBBY_GAME_TYPE, LOBBY_MAP, LOBBY_OPTIONS, LOBBY_SAVE, LOBBY_START,
	LOBBY_ROW_COUNT
};
/* Field of view slider: degrees across 16:9, a click of the D-pad moves it MENU_FOV_STEP. */
#define MENU_FOV_MIN 60
#define MENU_FOV_MAX 120
#define MENU_FOV_STEP 5
#define MENU_FOV_DEFAULT 90

static unsigned menu_wrap(unsigned value, int step, unsigned count)
{
	if (!count) return 0;
	if (step < 0) return value ? value - 1u : count - 1u;
	return value + 1u < count ? value + 1u : 0u;
}

static void menu_variant_defaults(hcu_main_menu_variant *variant, unsigned game_type)
{
	if (!variant) return;
	memset(variant, 0, sizeof(*variant));
	variant->valid = 1;
	variant->game_type = (uint8_t)(game_type % HCU_MAIN_MENU_GAME_TYPE_COUNT);
	variant->score_index = 1;
	variant->teams = variant->game_type == HCU_GAME_CTF ||
		variant->game_type == HCU_GAME_TEAM_SLAYER;
	variant->maximum_health = 1;
	variant->shields = 1;
	/* DEFAULT: every multiplayer vehicle the map places (warthog, ghost, scorpion). The set WARTHOG (2) made
	 * game_engine_remap_vehicle drop the ghost and the scorpion on every map. */
	variant->vehicle_set = 0;
	variant->radar_display = variant->game_type == HCU_GAME_SLAYER ||
		variant->game_type == HCU_GAME_TEAM_SLAYER ? 0 : 1;
	variant->other_players_radar = 1;
	variant->friends_on_screen = 1;
	variant->oddball_ball_count = 0;
	variant->oddball_speed_with_ball = 1; /* NORMAL in the retail spinner. */
	variant->suicide_penalty = 1;
	if (variant->game_type == HCU_GAME_CTF) variant->respawn_time = 2;
	else if (variant->game_type == HCU_GAME_KING || variant->game_type == HCU_GAME_ODDBALL)
		variant->respawn_time = 1;
	if (variant->game_type == HCU_GAME_SLAYER) {
		variant->score_index = 2; variant->suicide_penalty = 2;
	} else if (variant->game_type == HCU_GAME_TEAM_SLAYER) {
		variant->score_index = 4; variant->respawn_time = 2;
		variant->suicide_penalty = 2;
	} else if (variant->game_type == HCU_GAME_RACE) variant->suicide_penalty = 2;
	if (variant->game_type == HCU_GAME_ODDBALL) variant->vehicle_set = 1;
}

void hcu_main_menu_variant_defaults(hcu_main_menu_variant *variant, unsigned game_type)
{
	menu_variant_defaults(variant, game_type);
}

const char *hcu_main_menu_gametype_name(const hcu_main_menu_state *state, unsigned slot)
{
	if (!state || slot >= HCU_MAIN_MENU_SAVED_VARIANT_COUNT) return "";
	return state->gt.names[state->port_profile[0] % HCU_MAIN_MENU_PROFILE_COUNT][slot];
}

static hcu_main_menu_variant *menu_saved_variants(hcu_main_menu_state *state)
{
	return state->saved_variants[state->port_profile[0] % HCU_MAIN_MENU_PROFILE_COUNT];
}

static const hcu_main_menu_variant *menu_saved_variants_const(
	const hcu_main_menu_state *state)
{
	return state->saved_variants[state->port_profile[0] % HCU_MAIN_MENU_PROFILE_COUNT];
}

static void menu_profile_init(hcu_main_menu_profile *profile, unsigned index)
{
	hcu_menu_profile_defaults(profile, index);
}

void hcu_main_menu_state_init(hcu_main_menu_state *state)
{
	unsigned i;
	if (!state) return;
	memset(state, 0, sizeof(*state));
	state->particles = 1;
	state->subtitles = 1;
	state->resolution = 3u; /* saved menu index: High Detail */
	state->view_model = 1;
	state->widescreen = 1; /* ANAMORPHIC; menu_storage_load may override */
	state->fov = MENU_FOV_DEFAULT;
	memcpy(state->link_host, "192.168.1.224", 14);
	state->link_port = 6467;
	for (i = 0; i < HCU_MAIN_MENU_PROFILE_COUNT; ++i) {
		menu_profile_init(&state->profiles[i], i);
		if (i < 4u) state->port_profile[i] = (uint8_t)i;
	}
	for (i = 0; i < 4u; ++i) state->port_team[i] = (uint8_t)(i & 1u);
	state->session.map = 9;
	state->session.variant_index = HCU_GAME_SLAYER;
	menu_variant_defaults(&state->session.variant, HCU_GAME_SLAYER);
}

const char *hcu_main_menu_item_label(unsigned item)
{
	return item < HCU_MAIN_MENU_ITEM_COUNT ? s_title_items[item] : "";
}

const char *hcu_main_menu_map_label(unsigned map)
{
	return map < HCU_MAIN_MENU_MAP_COUNT ? s_maps[map] : "";
}

const char *hcu_main_menu_game_type_label(unsigned game_type)
{
	return game_type < HCU_MAIN_MENU_GAME_TYPE_COUNT ? s_game_types[game_type] : "";
}

static void menu_apply_variant_selection(hcu_main_menu_state *state, unsigned selection)
{
	hcu_main_menu_variant *saved = menu_saved_variants(state);
	state->session.variant_index = (uint8_t)selection;
	if (selection < HCU_MAIN_MENU_BUILTIN_TYPE_COUNT)
		menu_variant_defaults(&state->session.variant, selection);
	else {
		unsigned slot = selection - HCU_MAIN_MENU_BUILTIN_TYPE_COUNT;
		if (slot < HCU_MAIN_MENU_SAVED_VARIANT_COUNT && saved[slot].valid)
			state->session.variant = saved[slot];
	}
	hcu_main_menu_variant_sync_team_type(&state->session.variant);
}

void hcu_main_menu_variant_sync_team_type(hcu_main_menu_variant *variant)
{
	if (!variant) return;
	if (variant->game_type == HCU_GAME_SLAYER && variant->teams) variant->game_type = HCU_GAME_TEAM_SLAYER;
	else if (variant->game_type == HCU_GAME_TEAM_SLAYER && !variant->teams) variant->game_type = HCU_GAME_SLAYER;
}

/* A builtin or saved variant whose game type has no authored equipment on this
 * map is skipped. Slayer is always in the mask, so the walk terminates. */
static int menu_selection_supported(const hcu_main_menu_state *state, unsigned selection)
{
	const hcu_main_menu_variant *saved = menu_saved_variants_const(state);
	unsigned type;
	if (selection < HCU_MAIN_MENU_BUILTIN_TYPE_COUNT)
		type = selection;
	else {
		unsigned slot = selection - HCU_MAIN_MENU_BUILTIN_TYPE_COUNT;
		if (slot >= HCU_MAIN_MENU_SAVED_VARIANT_COUNT || !saved[slot].valid)
			return 0;
		type = saved[slot].game_type;
	}
	/* Editing game types is not tied to a map, so every type stays in the list. */
	if (state->edit_gametypes) return 1;
	return hcu_mp_map_supports(state->session.map, type);
}

static void menu_step_variant_selection(hcu_main_menu_state *state, int step)
{
	unsigned selection = hcu_main_menu_variant_neighbor(state, step);
	if (selection != state->session.variant_index) menu_apply_variant_selection(state, selection);
}

unsigned hcu_main_menu_variant_neighbor(const hcu_main_menu_state *state, int step)
{
	unsigned selection = state->session.variant_index;
	unsigned count = HCU_MAIN_MENU_BUILTIN_TYPE_COUNT + HCU_MAIN_MENU_SAVED_VARIANT_COUNT, tries;
	for (tries = 0; tries < count; ++tries) {
		selection = menu_wrap(selection, step, count);
		if (menu_selection_supported(state, selection)) return selection;
	}
	return state->session.variant_index;
}

static void menu_profile_owner_changed(hcu_main_menu_state *state)
{
	unsigned selection = state->session.variant_index;
	if (selection >= HCU_MAIN_MENU_BUILTIN_TYPE_COUNT) {
		unsigned slot = selection - HCU_MAIN_MENU_BUILTIN_TYPE_COUNT;
		const hcu_main_menu_variant *saved = menu_saved_variants_const(state);
		if (slot < HCU_MAIN_MENU_SAVED_VARIANT_COUNT && saved[slot].valid)
			state->session.variant = saved[slot];
		else
			menu_apply_variant_selection(state, HCU_GAME_SLAYER);
	}
}

static int menu_type_row_enabled(unsigned row)
{
	return row < HCU_MAIN_MENU_TYPE_ROW_COUNT;
}

enum hcu_main_menu_action hcu_main_menu_step(hcu_main_menu_state *state,
	int up, int down, int left, int right, int confirm, int back)
{
	if (!state) return HCU_MAIN_MENU_ACTION_NONE;
	if (hcu_menu_gt_handles(state->page)) {
		/* The EDIT GAMETYPES flow (the run loop calls hcu_menu_gt_step itself with X, Y and Start as well). */
		hcu_gt_input in;
		memset(&in, 0, sizeof(in));
		in.up = up; in.down = down; in.left = left; in.right = right; in.cross = confirm; in.circle = back;
		return hcu_menu_gt_step(state, &in);
	}
	if (state->page == HCU_MAIN_MENU_PAGE_CONNECT) {
		/* The run loop feeds each controller to hcu_main_menu_join_event; here the one pad is port 0. */
		unsigned used;
		if (confirm && (state->selected_mask & 1u) && hcu_main_menu_join_continue(state))
			return HCU_MAIN_MENU_ACTION_NONE;
		used = hcu_main_menu_join_event(state, 0, (left ? HCU_JOIN_LEFT : 0u) | (right ? HCU_JOIN_RIGHT : 0u) |
			(confirm ? HCU_JOIN_CONFIRM : 0u) | (back ? HCU_JOIN_BACK : 0u));
		if (back && !(used & HCU_JOIN_USED) && !state->joined_mask) {
			state->page = HCU_MAIN_MENU_PAGE_TYPE;
			state->row = state->link_flow ? HCU_MAIN_MENU_TYPE_ONLINE : HCU_MAIN_MENU_TYPE_SPLIT_SCREEN;
		}
		return HCU_MAIN_MENU_ACTION_NONE;
	}
	if (state->page == HCU_MAIN_MENU_PAGE_TITLE) {
		if (up) state->item = (uint8_t)menu_wrap(state->item, -1, HCU_MAIN_MENU_ITEM_COUNT);
		else if (down) state->item = (uint8_t)menu_wrap(state->item, 1, HCU_MAIN_MENU_ITEM_COUNT);
		if (!confirm) return HCU_MAIN_MENU_ACTION_NONE;
		state->row = 0;
		switch (state->item) {
		case HCU_MAIN_MENU_MULTIPLAYER:
			state->page = HCU_MAIN_MENU_PAGE_TYPE;
			state->row = HCU_MAIN_MENU_TYPE_SPLIT_SCREEN;
			break;
		default: hcu_menu_settings_enter(state); break;
		}
		return HCU_MAIN_MENU_ACTION_NONE;
	}
	/* the retail settings flow (profile picker and its screens) and VIDEO & AUDIO */
	if (hcu_menu_settings_handles(state->page))
		return hcu_menu_settings_step(state, up, down, left, right, confirm, back);
	if (back) {
		switch (state->page) {
		case HCU_MAIN_MENU_PAGE_TYPE: state->page = HCU_MAIN_MENU_PAGE_TITLE; break;
		case HCU_MAIN_MENU_PAGE_ONLINE:
			/* in a joined game's pregame this leaves the game; otherwise it returns to the type list */
			return hcu_online_menu_step(state, 0, 0, 0, 0, 0, 1);
		case HCU_MAIN_MENU_PAGE_MAP_SELECT: state->page = HCU_MAIN_MENU_PAGE_CONNECT; break;
		case HCU_MAIN_MENU_PAGE_GAMETYPE_SELECT:
			state->page = state->edit_gametypes ? HCU_MAIN_MENU_PAGE_TYPE : HCU_MAIN_MENU_PAGE_MAP_SELECT;
			break;
		case HCU_MAIN_MENU_PAGE_LOBBY: state->page = HCU_MAIN_MENU_PAGE_GAMETYPE_SELECT; break;
		default: state->page = HCU_MAIN_MENU_PAGE_TITLE; break;
		}
		state->row = state->page == HCU_MAIN_MENU_PAGE_TYPE ? (state->edit_gametypes ?
				HCU_MAIN_MENU_TYPE_EDIT_GAMETYPES : HCU_MAIN_MENU_TYPE_SPLIT_SCREEN) : 0;
		return HCU_MAIN_MENU_ACTION_NONE;
	}
	if (state->page == HCU_MAIN_MENU_PAGE_TYPE) {
		if (up || down) {
			unsigned row = state->row;
			do row = menu_wrap(row, up ? -1 : 1, HCU_MAIN_MENU_TYPE_ROW_COUNT);
			while (!menu_type_row_enabled(row));
			state->row = (uint8_t)row;
		}
		if (!confirm || !menu_type_row_enabled(state->row)) return HCU_MAIN_MENU_ACTION_NONE;
		if (state->row == HCU_MAIN_MENU_TYPE_ONLINE) {
			/* System link: the controller join (retail's profile pick) first, then the server list. */
			state->edit_gametypes = 0;
			state->link_flow = 1;
			state->page = HCU_MAIN_MENU_PAGE_CONNECT;
			state->row = 0;
			state->joined_mask = state->selected_mask = state->guest_mask = 0;
			state->player_count = 0;
			return HCU_MAIN_MENU_ACTION_NONE;
		}
		state->link_flow = 0;
		state->edit_gametypes = state->row == HCU_MAIN_MENU_TYPE_EDIT_GAMETYPES;
		if (state->edit_gametypes) { hcu_menu_gt_enter(state); return HCU_MAIN_MENU_ACTION_NONE; }
		/* A type edited with the whole list open may not exist on the saved map. */
		if (!state->edit_gametypes && !menu_selection_supported(state, state->session.variant_index))
			menu_apply_variant_selection(state, HCU_GAME_SLAYER);
		state->page = state->edit_gametypes ? HCU_MAIN_MENU_PAGE_GAMETYPE_SELECT : HCU_MAIN_MENU_PAGE_CONNECT;
		state->row = 0;
		if (!state->edit_gametypes) {
			state->joined_mask = state->selected_mask = state->guest_mask = 0;
			state->player_count = 0;
		}
		return HCU_MAIN_MENU_ACTION_NONE;
	}
	if (state->page == HCU_MAIN_MENU_PAGE_ONLINE)
		return hcu_online_menu_step(state, up, down, left, right, confirm, back);
	if (state->page == HCU_MAIN_MENU_PAGE_MAP_SELECT) {
		if (left || right) {
			state->session.map = (uint8_t)menu_wrap(state->session.map, left ? -1 : 1, HCU_MAIN_MENU_MAP_COUNT);
			if (!menu_selection_supported(state, state->session.variant_index))
				menu_apply_variant_selection(state, HCU_GAME_SLAYER);
		}
		if (confirm) { state->page = HCU_MAIN_MENU_PAGE_GAMETYPE_SELECT; state->row = 0; }
		return HCU_MAIN_MENU_ACTION_NONE;
	}
	if (state->page == HCU_MAIN_MENU_PAGE_GAMETYPE_SELECT) {
		if (left || right)
			menu_step_variant_selection(state, left ? -1 : 1);
		if (confirm) {
			state->page = HCU_MAIN_MENU_PAGE_LOBBY; state->row = 0;
		}
		return HCU_MAIN_MENU_ACTION_NONE;
	}
	if (state->page == HCU_MAIN_MENU_PAGE_LOBBY) {
		/* The retail pregame: only the teams are chosen here (left/right per pad), then A starts the game. */
		if (left || right) hcu_main_menu_pregame_team(state, 0, left ? -1 : 1);
		if (confirm && state->player_count) {
			hcu_main_menu_variant_sync_team_type(&state->session.variant);
			return HCU_MAIN_MENU_ACTION_MULTIPLAYER;
		}
		return HCU_MAIN_MENU_ACTION_NONE;
	}
	return HCU_MAIN_MENU_ACTION_NONE;
}

static unsigned menu_port_count(const hcu_main_menu_state *state)
{
	unsigned count = 0, p;
	for (p = 0; p < 4u; ++p) count += (state->joined_mask >> p) & 1u;
	return count;
}

unsigned hcu_main_menu_join_event(hcu_main_menu_state *state, unsigned port, unsigned events)
{
	unsigned bit = 1u << port, result = 0;
	if (!state || port >= 4u) return 0;
	if (!(state->joined_mask & bit)) {
		if (events & HCU_JOIN_CONFIRM) {
			state->joined_mask |= (uint8_t)bit;
			state->selected_mask &= (uint8_t)~bit;
			state->guest_mask &= (uint8_t)~bit;
			state->player_count = (uint8_t)menu_port_count(state);
			result = HCU_JOIN_USED;
		}
		return result;
	}
	if (state->guest_mask & bit) return 0;
	if (state->selected_mask & bit) {
		if (events & HCU_JOIN_BACK) { state->selected_mask &= (uint8_t)~bit; result = HCU_JOIN_USED; }
		return result;
	}
	if (events & HCU_JOIN_BACK) {
		state->joined_mask &= (uint8_t)~bit;
		state->player_count = (uint8_t)menu_port_count(state);
		return HCU_JOIN_USED | HCU_JOIN_LEFT_PANEL;
	}
	if (events & (HCU_JOIN_LEFT | HCU_JOIN_RIGHT)) {
		unsigned old = state->port_profile[port];
		if (events & HCU_JOIN_LEFT)
			state->port_profile[port] = (uint8_t)menu_wrap(state->port_profile[port], -1, HCU_MAIN_MENU_PROFILE_COUNT);
		if (events & HCU_JOIN_RIGHT)
			state->port_profile[port] = (uint8_t)menu_wrap(state->port_profile[port], 1, HCU_MAIN_MENU_PROFILE_COUNT);
		if (port == 0 && old != state->port_profile[port]) menu_profile_owner_changed(state);
		result |= HCU_JOIN_USED;
	}
	if (events & HCU_JOIN_CONFIRM) {
		state->selected_mask |= (uint8_t)bit;
		result |= HCU_JOIN_USED | HCU_JOIN_SELECTED;
	}
	return result;
}

int hcu_main_menu_join_continue(hcu_main_menu_state *state)
{
	if (!state || !state->joined_mask ||
		(state->selected_mask & state->joined_mask) != state->joined_mask) return 0;
	state->player_count = (uint8_t)menu_port_count(state);
	if (state->link_flow) {
		/* A system link game has one local player: the first controller that joined, as local player 0. */
		unsigned p = 0;
		while (p < 3u && !((state->joined_mask >> p) & 1u)) ++p;
		state->port_profile[0] = state->port_profile[p];
		state->joined_mask = state->selected_mask = 1u;
		state->guest_mask = 0;
		state->player_count = 1;
		state->page = HCU_MAIN_MENU_PAGE_ONLINE;
		state->row = 0;
		hcu_online_menu_enter(state);
		return 1;
	}
	state->page = HCU_MAIN_MENU_PAGE_MAP_SELECT;
	state->row = 0;
	return 1;
}

void hcu_main_menu_pregame_team(hcu_main_menu_state *state, unsigned port, int step)
{
	(void)step;
	if (!state || port >= 4u || !state->session.variant.teams) return;
	state->port_team[port] ^= 1u;
}

unsigned hcu_main_menu_retail_color(unsigned armor_color)
{
	static const uint8_t retail[8] = { 0, 2, 3, 6, 11, 8, 5, 7 };
	return retail[armor_color % 8u];
}

void hcu_main_menu_fill_players(const hcu_main_menu_state *state, hcu_chain_player_cfg *out, unsigned *count)
{
	unsigned mask, p, n = 0;
	for (p = 0; p < HCU_CHAIN_PLAYER_MAX; ++p) hcu_chain_player_cfg_default(&out[p]);
	if (count) *count = 0;
	if (!state) return;
	/* A launch with no joined controller (the online browser) is one player on port 0. */
	mask = state->joined_mask ? state->joined_mask : 1u;
	for (p = 0; p < 4u && n < HCU_CHAIN_PLAYER_MAX; ++p) {
		hcu_chain_player_cfg *cfg = &out[n];
		if (!((mask >> p) & 1u)) continue;
		if (!((state->guest_mask >> p) & 1u)) {
			const hcu_main_menu_profile *profile = &state->profiles[state->port_profile[p] % HCU_MAIN_MENU_PROFILE_COUNT];
			cfg->color = profile->color < HCU_CHAIN_PLAYER_COLOR_COUNT ? profile->color : 0u;
			cfg->button_preset = profile->button_preset < HCU_MAIN_MENU_BUTTON_PRESETS ? profile->button_preset : 0u;
			cfg->joystick_preset = profile->joystick_preset < HCU_MAIN_MENU_JOYSTICK_PRESETS ? profile->joystick_preset : 0u;
			cfg->look_sensitivity = profile->look_sensitivity >= 1u && profile->look_sensitivity <= 10u ?
				profile->look_sensitivity : 3u;
			cfg->invert_look = profile->invert_look ? 1u : 0u;
			cfg->vibration_disabled = profile->vibration ? 0u : 1u;
			cfg->invert_flight = profile->invert_flight ? 1u : 0u;
			cfg->auto_center = profile->auto_center ? 1u : 0u;
		}
		cfg->team = state->session.variant.teams ? (uint8_t)(state->port_team[p] & 1u) : 0u;
		++n;
	}
	if (count) *count = n;
}

#if !defined(__mips__)
/* The top-left 128x128 of a PSMT8 ring texture as RGB5A1 through its palette (CLUT slots are in the GS's CSM1
 * order). */
static void menu_t8_corner(uint16_t *pixels, const uint8_t *texture, unsigned texture_width, const uint8_t *clut)
{
	for (unsigned y = 0; y < 128u; ++y)
		for (unsigned x = 0; x < 128u; ++x) {
			unsigned index = texture[y * texture_width + x];
			unsigned slot = (index & 0xE7u) | ((index & 0x08u) << 1) | ((index & 0x10u) >> 1);
			const uint8_t *c = clut + slot * 4u;
			pixels[y * 128u + x] = (uint16_t)((c[0] >> 3) | ((c[1] >> 3) << 5) | ((c[2] >> 3) << 10) | 0x8000u);
		}
}

int hcu_main_menu_build_ring_texture(uint16_t *pixels, unsigned width,
	unsigned height)
{
	if (!pixels || width != 128u || height != 128u) return -1;
	menu_t8_corner(pixels, hcu_main_menu_ring_inner_t8, 1024u, hcu_main_menu_hd_cluts);
	return 0;
}

int hcu_main_menu_build_ring_outer_texture(uint16_t *pixels, unsigned width,
	unsigned height)
{
	if (!pixels || width != 128u || height != 128u) return -1;
	menu_t8_corner(pixels, hcu_main_menu_ring_outer_t8, 1024u, hcu_main_menu_hd_cluts + 1024u);
	return 0;
}
#endif

/* Cell order matches tools/build_hcu_menu_assets.py GLYPH_SOURCES. */
enum {
	MENU_GLYPH_CROSS = 0, MENU_GLYPH_CIRCLE, MENU_GLYPH_SQUARE, MENU_GLYPH_TRIANGLE,
	MENU_GLYPH_START, MENU_GLYPH_SELECT, MENU_GLYPH_L1, MENU_GLYPH_L2,
	MENU_GLYPH_R1, MENU_GLYPH_R2, MENU_GLYPH_L3, MENU_GLYPH_R3, MENU_GLYPH_DPAD,
	MENU_GLYPH_COUNT
};

enum { MENU_PROMPT_TEXT = 0, MENU_PROMPT_ICON = 1 };

typedef struct menu_prompt_piece {
	uint8_t kind;
	uint8_t icon;
	uint16_t length;
	const char *text;
} menu_prompt_piece;

_Static_assert(MENU_GLYPH_COUNT == HCU_MAIN_MENU_GLYPH_COUNT, "glyph count");

static const char *const menu_glyph_tag[] = {
	"[cross]", "[circle]", "[square]", "[triangle]", "[start]", "[select]",
	"[l1]", "[l2]", "[r1]", "[r2]", "[l3]", "[r3]", "[dpad]"
};

_Static_assert(sizeof(menu_glyph_tag) / sizeof(menu_glyph_tag[0]) == MENU_GLYPH_COUNT,
	"glyph tags");

static int menu_word_char(unsigned char c)
{
	return (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9');
}

static int menu_button_word(const char *s, int *icon, unsigned *length)
{
	static const struct { const char *word; uint8_t icon; } words[] = {
		{ "TRIANGLE", MENU_GLYPH_TRIANGLE }, { "CIRCLE", MENU_GLYPH_CIRCLE },
		{ "SQUARE", MENU_GLYPH_SQUARE }, { "SELECT", MENU_GLYPH_SELECT },
		{ "CROSS", MENU_GLYPH_CROSS }, { "START", MENU_GLYPH_START },
		{ "RIGHT", MENU_GLYPH_DPAD }, { "LEFT", MENU_GLYPH_DPAD },
		{ "DOWN", MENU_GLYPH_DPAD }, { "L1", MENU_GLYPH_L1 },
		{ "L2", MENU_GLYPH_L2 }, { "L3", MENU_GLYPH_L3 },
		{ "R1", MENU_GLYPH_R1 }, { "R2", MENU_GLYPH_R2 },
		{ "R3", MENU_GLYPH_R3 }, { "UP", MENU_GLYPH_DPAD }
	};
	unsigned i;
	for (i = 0; i < sizeof(words) / sizeof(words[0]); ++i) {
		unsigned n = (unsigned)strlen(words[i].word);
		if (strncmp(s, words[i].word, n) == 0 && !menu_word_char((unsigned char)s[n])) {
			*icon = words[i].icon; *length = n; return 1;
		}
	}
	return 0;
}

/* A slash group is a button only when every piece is a button name. */
static int menu_button_group(const char *s, int *icons, const char **slash,
	unsigned *parts, unsigned *total)
{
	const char *p = s;
	unsigned n = 0;
	while (n < 6u) {
		int icon; unsigned len;
		if (!menu_button_word(p, &icon, &len)) return 0;
		icons[n] = icon; slash[n] = n ? p - 1 : NULL; ++n; p += len;
		if (*p != '/') break;
		++p;
	}
	*parts = n; *total = (unsigned)(p - s);
	return 1;
}

static int menu_piece_add(menu_prompt_piece *out, unsigned max, unsigned *count,
	uint8_t kind, uint8_t icon, const char *text, unsigned length)
{
	if (kind == MENU_PROMPT_TEXT && !length) return 0;
	if (kind == MENU_PROMPT_TEXT && *count && out[*count - 1u].kind == MENU_PROMPT_TEXT &&
		out[*count - 1u].text + out[*count - 1u].length == text) {
		out[*count - 1u].length = (uint16_t)(out[*count - 1u].length + length);
		return 0;
	}
	if (*count >= max) return -1;
	out[*count].kind = kind; out[*count].icon = icon;
	out[*count].text = text; out[*count].length = (uint16_t)length;
	++*count;
	return 0;
}

static int menu_emit_buttons(menu_prompt_piece *out, unsigned max, unsigned *count,
	const int *icons, const char **slash, unsigned parts)
{
	unsigned i = 0;
	while (i < parts) {
		if (icons[i] == MENU_GLYPH_DPAD) {
			unsigned j = i;
			while (j < parts && icons[j] == MENU_GLYPH_DPAD) ++j;
			if (i && menu_piece_add(out, max, count, MENU_PROMPT_TEXT, 0, slash[i], 1)) return -1;
			if (menu_piece_add(out, max, count, MENU_PROMPT_ICON, MENU_GLYPH_DPAD, NULL, 1)) return -1;
			i = j;
		} else {
			if (i && menu_piece_add(out, max, count, MENU_PROMPT_TEXT, 0, slash[i], 1)) return -1;
			if (menu_piece_add(out, max, count, MENU_PROMPT_ICON, (uint8_t)icons[i], NULL, 1)) return -1;
			++i;
		}
	}
	return 0;
}

static int menu_prompt_parse(const char *text, menu_prompt_piece *out, unsigned max,
	unsigned *count)
{
	const char *p = text, *run = text;
	unsigned run_len = 0, spaces = 0;
	int clause_icon = 0;
	*count = 0;
	if (!text) return -1;
	while (*p) {
		int icons[6]; const char *slash[6]; unsigned parts = 0, total = 0;
		if (menu_word_char((unsigned char)*p) &&
			menu_button_group(p, icons, slash, &parts, &total)) {
			/* SELECT after a button in the same clause is the verb, not the key. */
			int verb = parts == 1u && icons[0] == MENU_GLYPH_SELECT && clause_icon;
			if (!verb) {
				if (menu_piece_add(out, max, count, MENU_PROMPT_TEXT, 0, run, run_len)) return -1;
				if (menu_emit_buttons(out, max, count, icons, slash, parts)) return -1;
				p += total; run = p; run_len = 0; spaces = 0; clause_icon = 1;
				continue;
			}
		}
		if (!run_len) run = p;
		++run_len;
		if (*p == ' ') { ++spaces; if (spaces >= 2u) clause_icon = 0; }
		else spaces = 0;
		++p;
	}
	return menu_piece_add(out, max, count, MENU_PROMPT_TEXT, 0, run, run_len);
}

int hcu_main_menu_describe_prompt(const char *prompt, char *out, size_t out_size)
{
	menu_prompt_piece pieces[48];
	unsigned count = 0, i, used = 0;
	if (!prompt || !out || !out_size) return -1;
	if (menu_prompt_parse(prompt, pieces, 48, &count)) return -1;
	for (i = 0; i < count; ++i) {
		const char *src; unsigned len;
		if (pieces[i].kind == MENU_PROMPT_ICON) {
			if (pieces[i].icon >= MENU_GLYPH_COUNT) return -1;
			src = menu_glyph_tag[pieces[i].icon]; len = (unsigned)strlen(src);
		} else { src = pieces[i].text; len = pieces[i].length; }
		if (used + len >= out_size) return -1;
		memcpy(out + used, src, len); used += len;
	}
	out[used] = '\0';
	return 0;
}

#ifdef _EE

#include <dma.h>
#include <draw.h>
#include <fcntl.h>
#include <gs_psm.h>
#include <kernel.h>
#include <timer.h>
#include <delaythread.h>
#include <libmc.h>
#include <loadfile.h>
#include <math.h>
#include <packet2.h>
#include <stdio.h>
#include <tamtypes.h>

#include "platform/pad.h"
#include "render/chain.h"
#include "render/gs.h"
#include "render/text.h"
#include "render/upload.h"

#define MENU_PACKET_QW 24576u
/* Ring, planet and sky textures are PSMT8 (tools/build_hcu_menu_assets.py RING_*_SIZE). Retail: inner ring 2048x128
 * (the GS cannot address a texture wider than 1024), outer ring 1024x512, planet 512x512. */
#define MENU_RING_INNER_W 1024u
#define MENU_RING_INNER_H 128u
#define MENU_RING_OUTER_W 1024u
#define MENU_RING_OUTER_H 512u
#define MENU_RING_INNER_BYTES (MENU_RING_INNER_W * MENU_RING_INNER_H)
#define MENU_RING_OUTER_BYTES (MENU_RING_OUTER_W * MENU_RING_OUTER_H)
#define MENU_MAP_ATLAS_W 512u
#define MENU_MAP_ATLAS_H 256u
#define MENU_MAP_ATLAS_BYTES (MENU_MAP_ATLAS_W * MENU_MAP_ATLAS_H * 2u)
#define MENU_TYPE_ATLAS_W 256u
#define MENU_TYPE_ATLAS_H 256u
#define MENU_TYPE_ATLAS_BYTES (MENU_TYPE_ATLAS_W * MENU_TYPE_ATLAS_H * 2u)
#define MENU_LOGO_BYTES (512u * 128u * 2u)
#define MENU_BUTTONS_BYTES (256u * 256u * 2u)
#define MENU_PLANET_SIZE 512u
#define MENU_PLANET_BYTES (MENU_PLANET_SIZE * MENU_PLANET_SIZE)
#define MENU_STARS_SIZE 256u
#define MENU_STARS_BYTES (MENU_STARS_SIZE * MENU_STARS_SIZE)
#define MENU_GALAXY_W 1024u
#define MENU_GALAXY_H 128u
#define MENU_GALAXY_BYTES (MENU_GALAXY_W * MENU_GALAXY_H)
#define MENU_HD_CLUTS_BYTES (5u * 1024u)
#define MENU_SKY_MESH_MAGIC "HSK1"
#define MENU_SKY_VERTEX_BYTES 20u
#define MENU_CAMERA_COUNT 11u
#define MENU_CAMERA_RECORD_BYTES 40u
#define MENU_CAMERA_HEADER_BYTES 56u
#define MENU_CAMERA_BYTES (MENU_CAMERA_HEADER_BYTES + MENU_CAMERA_COUNT * MENU_CAMERA_RECORD_BYTES)
#define MENU_RING_MESH_PARTS 3u

typedef struct {
	const uint8_t *triangles;
	uint32_t triangle_count;
	uint32_t material;
} menu_ring_mesh_part;

/* A mesh vertex is position (3 floats), UV (2 floats) and a light byte baked by tools/build_hcu_menu_assets.py. */
#define MENU_RING_VERTEX_BYTES 24u
#define MENU_RING_TRIANGLE_BYTES (3u * MENU_RING_VERTEX_BYTES)
static menu_ring_mesh_part s_menu_ring_mesh_parts[MENU_RING_MESH_PARTS];
static uint8_t *s_menu_ring_mesh_owner;
static const uint8_t *s_menu_ring_mesh_data;

static void menu_ring_mesh_clear(void)
{
	free(s_menu_ring_mesh_owner);
	s_menu_ring_mesh_owner = NULL;
	s_menu_ring_mesh_data = NULL;
	memset(s_menu_ring_mesh_parts, 0, sizeof(s_menu_ring_mesh_parts));
}

static int menu_ring_mesh_import(const uint8_t *blob, size_t bytes, int copy)
{
	uint32_t count, i;
	size_t offset = 8u;
	const uint8_t *data = blob;
	uint8_t *owned = NULL;
	if (!blob || bytes < 8u || memcmp(blob, "HMR2", 4)) return -1;
	memcpy(&count, blob + 4, sizeof(count));
	if (count != MENU_RING_MESH_PARTS) return -1;
	for (i = 0; i < count; ++i) {
		uint32_t kind, triangles;
		if (offset + 8u > bytes) return -1;
		memcpy(&kind, blob + offset, 4); memcpy(&triangles, blob + offset + 4u, 4);
		if (kind >= MENU_RING_MESH_PARTS || triangles > 3000u ||
			offset + 8u + (size_t)triangles * MENU_RING_TRIANGLE_BYTES > bytes) return -1;
		offset += 8u + (size_t)triangles * MENU_RING_TRIANGLE_BYTES;
	}
	if (offset != bytes) return -1;
	if (copy) {
		owned = (uint8_t *)malloc(bytes);
		if (!owned) return -1;
		memcpy(owned, blob, bytes);
		data = owned;
	}
	menu_ring_mesh_clear();
	s_menu_ring_mesh_owner = owned;
	s_menu_ring_mesh_data = data;
	offset = 8u;
	for (i = 0; i < count; ++i) {
		uint32_t kind, triangles;
		memcpy(&kind, data + offset, 4); memcpy(&triangles, data + offset + 4u, 4);
		s_menu_ring_mesh_parts[kind].material = kind;
		s_menu_ring_mesh_parts[kind].triangle_count = triangles;
		s_menu_ring_mesh_parts[kind].triangles = data + offset + 8u;
		offset += 8u + (size_t)triangles * MENU_RING_TRIANGLE_BYTES;
	}
	return 0;
}
#define MENU_FONT_BYTES (TEXT_ATLAS_W * TEXT_ATLAS_H)
#define MENU_CLUT_BYTES (256u * sizeof(uint32_t))
#define MENU_PAGE_WORDS 2048u
/* GS texture pages after the frame and Z buffers (video->tex_base), 288 in all. Background and glyphs first, then the
 * retail front-end layer (hcu_menu_ui): font atlases, their shared alpha palette, the palette slots and the pool the
 * screens' frames are uploaded into when a screen is entered. */
#define MENU_RING_INNER_PAGE 0u     /* 1024x128 T8: 16 pages */
#define MENU_RING_OUTER_PAGE 16u    /* 1024x512 T8: 64 pages */
#define MENU_PLANET_PAGE 80u        /* 512x512 T8: 32 pages, 80..111 */
/* The glyph atlas is 256x16 PSMCT16: four pages wide and one page tall. */
#define MENU_GLYPH_PAGE 112u
#define MENU_GLYPH_PAGES 4u
#define MENU_SPACE_PAGE 116u        /* 128x128 CT16: 4 pages */
#define MENU_STARS_PAGE 120u        /* 256x256 T8: 8 pages */
#define MENU_GALAXY_PAGE 128u       /* 1024x128 T8: 16 pages */
#define MENU_HD_CLUT_PAGE 144u      /* five 16x16 CT32 palettes: ring inner, ring outer, planet, stars, galaxy */
#define MENU_HD_CLUT_WORDS 256u
#define MENU_HD_CLUT(n) (MENU_HD_CLUT_PAGE * MENU_PAGE_WORDS + (n) * MENU_HD_CLUT_WORDS)
#define MENU_FONT_PAGE 145u         /* the 5x7 debug font the not yet migrated pages still use */
#define MENU_CLUT_PAGE 146u
#define MENU_UI_FONT_PAGE 147u      /* the retail font atlases */
#define MENU_UI_FONT_PAGES 8u
#define MENU_UI_FONT_CLUT_PAGE 155u
#define MENU_UI_CLUT_PAGE 156u      /* palette slots, 8 to a page */
#define MENU_UI_CLUT_SLOTS 48u
#define MENU_UI_POOL_PAGE 162u
#define MENU_UI_POOL_PAGES 126u
#define MENU_TEXTURE_PAGES (MENU_UI_POOL_PAGE + MENU_UI_POOL_PAGES)
/* menu_textures.bin still carries the old map, game type, logo and button atlases and the multiplayer art block
 * (tools/build_hcu_menu_assets.py); they are skipped, not uploaded. */
#define MENU_MP_UI_BYTES (16u + 2u * 1024u + 384u * 48u * 10u + 256u * 128u * 7u)

static float s_menu_camera_points[MENU_CAMERA_COUNT][10];
static float s_menu_ring_position[3];
static float s_menu_ring_basis[9];
static int s_menu_camera_ready;
static struct {
	int started;
	unsigned last_frame;
	float time;
	float position[3], velocity[3], acceleration[3];
	float forward[3], up[3], spin_velocity[3], spin_acceleration[3];
	float fov;
} s_menu_camera;

static void menu_camera_import(const uint8_t *blob, size_t bytes)
{
	uint32_t count;
	if (!blob || bytes < MENU_CAMERA_HEADER_BYTES || memcmp(blob, "HCM3", 4)) return;
	memcpy(&count, blob + 4, sizeof(count));
	if (count != MENU_CAMERA_COUNT || bytes < MENU_CAMERA_BYTES) return;
	memcpy(s_menu_ring_position, blob + 8, sizeof(s_menu_ring_position));
	memcpy(s_menu_ring_basis, blob + 20, sizeof(s_menu_ring_basis));
	memcpy(s_menu_camera_points, blob + MENU_CAMERA_HEADER_BYTES, sizeof(s_menu_camera_points));
	memset(&s_menu_camera, 0, sizeof(s_menu_camera));
	s_menu_camera_ready = 1;
}

/* Halo's observer glides toward each target over 400 ticks; ring_loop
 * retargets it every 200 ticks, so the camera keeps moving through the path. */
static float menu_camera_glide(float displacement, float *velocity,
	float *acceleration, float remaining, float dt)
{
	float i1, i2, i3, i4, i5, v, a, b, c, r, r2, delta;
	if (remaining <= dt || remaining <= 0.0f) {
		*velocity = *acceleration = 0.0f;
		return displacement;
	}
	i1 = 1.0f / remaining; i2 = i1 * i1; i3 = i2 * i1;
	i4 = i3 * i1; i5 = i4 * i1;
	v = -*velocity;
	a = *acceleration * i3 * 0.5f - (v * i4 * 3.0f + displacement * i5 * 6.0f);
	b = v * i3 * 7.0f + displacement * i4 * 15.0f - *acceleration * i2;
	c = *acceleration * i1 * 0.5f - (v * i2 * 4.0f + displacement * i3 * 10.0f);
	r = remaining - dt; r2 = r * r;
	delta = a * r2 * r2 * r + b * r2 * r2 + c * r2 * r + displacement;
	*velocity = -(5.0f * a * r2 * r2 + 4.0f * b * r2 * r + 3.0f * c * r2);
	*acceleration = 20.0f * a * r2 * r + 12.0f * b * r2 + 6.0f * c * r;
	return delta;
}

static void menu_camera_cross(const float *a, const float *b, float *out)
{
	out[0] = a[1] * b[2] - a[2] * b[1];
	out[1] = a[2] * b[0] - a[0] * b[2];
	out[2] = a[0] * b[1] - a[1] * b[0];
}

static void menu_camera_normalize(float *v)
{
	float length = sqrtf(v[0] * v[0] + v[1] * v[1] + v[2] * v[2]);
	if (length > 1e-6f) { v[0] /= length; v[1] /= length; v[2] /= length; }
}

static void menu_camera_rotate(float *v, const float *axis, float angle)
{
	float cross[3], s = sinf(angle), c = cosf(angle);
	float dot = axis[0] * v[0] + axis[1] * v[1] + axis[2] * v[2];
	menu_camera_cross(axis, v, cross);
	for (unsigned i = 0; i < 3u; ++i)
		v[i] = v[i] * c + cross[i] * s + axis[i] * dot * (1.0f - c);
}

static void menu_camera_rotation_to(const float *forward, const float *up,
	const float *point, float *out)
{
	float left[3], target_left[3], m[3][3], angle, s;
	const float *target_forward = point + 3, *target_up = point + 6;
	menu_camera_cross(up, forward, left);
	menu_camera_cross(target_up, target_forward, target_left);
	for (int i = 0; i < 3; ++i) for (int j = 0; j < 3; ++j)
		m[i][j] = target_forward[i] * forward[j] + target_left[i] * left[j] + target_up[i] * up[j];
	angle = acosf(fmaxf(-1.0f, fminf(1.0f,
		(m[0][0] + m[1][1] + m[2][2] - 1.0f) * 0.5f)));
	s = sinf(angle);
	if (angle < 1e-4f || s < 1e-4f) { out[0] = out[1] = out[2] = 0.0f; return; }
	out[0] = (m[2][1] - m[1][2]) / (2.0f * s) * angle;
	out[1] = (m[0][2] - m[2][0]) / (2.0f * s) * angle;
	out[2] = (m[1][0] - m[0][1]) / (2.0f * s) * angle;
}

/* EE system time counts the 147.456 MHz bus clock. */
static uint64_t s_menu_clock_start;
static unsigned menu_elapsed_ms(void)
{
	return (unsigned)((GetTimerSystemTime() - s_menu_clock_start) / 147456u);
}

static void menu_camera_update(unsigned frame)
{
	const float interval = 200.0f / 30.0f, transition = 400.0f / 30.0f;
	const float *point;
	float dt, since, remaining, turn[3], step[3], angle;
	int command;
	if (!s_menu_camera_ready) return;
	if (!s_menu_camera.started) {
		point = s_menu_camera_points[0];
		memcpy(s_menu_camera.position, point, 3u * sizeof(float));
		memcpy(s_menu_camera.forward, point + 3, 3u * sizeof(float));
		memcpy(s_menu_camera.up, point + 6, 3u * sizeof(float));
		s_menu_camera.fov = point[9];
		s_menu_camera.last_frame = menu_elapsed_ms();
		s_menu_camera.started = 1;
		return;
	}
	/* Halo's menu camera runs in game time (30 ticks a second), so it moves by wall-clock seconds
	 * whatever rate the menu draws at. A long stall (a memory card write) is not caught up. */
	{
		unsigned now = menu_elapsed_ms();
		dt = (float)(now - s_menu_camera.last_frame) * 0.001f;
		s_menu_camera.last_frame = now;
	}
	(void)frame;
	if (dt <= 0.0f) return;
	if (dt > 0.25f) dt = 0.25f;
	s_menu_camera.time += dt;
	/* Point zero seeds the camera pose. Point one is the first destination,
	 * so begin the glide immediately instead of spending one full keyframe
	 * interval (6.67 s) targeting the starting pose again. */
	command = (int)(s_menu_camera.time / interval) + 1;
	since = s_menu_camera.time - (float)command * interval;
	remaining = transition - since;
	point = s_menu_camera_points[(unsigned)command % MENU_CAMERA_COUNT];
	for (unsigned k = 0; k < 3u; ++k)
		s_menu_camera.position[k] += menu_camera_glide(point[k] - s_menu_camera.position[k],
			&s_menu_camera.velocity[k], &s_menu_camera.acceleration[k], remaining, dt);
	menu_camera_rotation_to(s_menu_camera.forward, s_menu_camera.up, point, turn);
	for (unsigned k = 0; k < 3u; ++k)
		step[k] = menu_camera_glide(turn[k], &s_menu_camera.spin_velocity[k],
			&s_menu_camera.spin_acceleration[k], remaining, dt);
	angle = sqrtf(step[0] * step[0] + step[1] * step[1] + step[2] * step[2]);
	if (angle > 1e-6f) {
		float axis[3] = {step[0] / angle, step[1] / angle, step[2] / angle}, left[3];
		menu_camera_rotate(s_menu_camera.forward, axis, angle);
		menu_camera_rotate(s_menu_camera.up, axis, angle);
		menu_camera_normalize(s_menu_camera.forward);
		menu_camera_cross(s_menu_camera.up, s_menu_camera.forward, left);
		menu_camera_cross(s_menu_camera.forward, left, s_menu_camera.up);
		menu_camera_normalize(s_menu_camera.up);
	}
	if (point[9] > 0.1f) s_menu_camera.fov = point[9];
}
#define MENU_GLYPH_W HCU_MAIN_MENU_GLYPH_ATLAS_W
#define MENU_GLYPH_H HCU_MAIN_MENU_GLYPH_ATLAS_H
#define MENU_GLYPH_SRC HCU_MAIN_MENU_GLYPH_CELL
#define MENU_GLYPH_BYTES (MENU_GLYPH_W * MENU_GLYPH_H * 2u)
#define MENU_SPACE_BYTES (128u * 128u * 2u)
_Static_assert(MENU_GLYPH_W == 256u && MENU_GLYPH_H == 16u, "glyph atlas page fit");
_Static_assert(MENU_RING_OUTER_PAGE == MENU_RING_INNER_PAGE + 16u && MENU_PLANET_PAGE == MENU_RING_OUTER_PAGE + 64u,
	"planet follows the ring textures");
_Static_assert(MENU_GLYPH_PAGE == MENU_PLANET_PAGE + 32u, "glyph page follows the planet");
_Static_assert(MENU_TEXTURE_PAGES <= 288u, "menu textures fit the video memory left after the frame and Z buffers");
_Static_assert(MENU_SPACE_PAGE == MENU_GLYPH_PAGE + MENU_GLYPH_PAGES, "space page follows glyph atlas");
_Static_assert(MENU_STARS_PAGE == MENU_SPACE_PAGE + 4u && MENU_GALAXY_PAGE == MENU_STARS_PAGE + 8u &&
	MENU_HD_CLUT_PAGE == MENU_GALAXY_PAGE + 16u, "sky textures follow the glyph atlas");
_Static_assert(MENU_UI_FONT_PAGE == MENU_CLUT_PAGE + 1u && MENU_UI_FONT_CLUT_PAGE == MENU_UI_FONT_PAGE + MENU_UI_FONT_PAGES &&
	MENU_UI_CLUT_PAGE == MENU_UI_FONT_CLUT_PAGE + 1u && MENU_UI_POOL_PAGE == MENU_UI_CLUT_PAGE + MENU_UI_CLUT_SLOTS / 8u,
	"the front-end layer's pages are contiguous");
#define MENU_PAD_UP 0x0010u
#define MENU_PAD_RIGHT 0x0020u
#define MENU_PAD_DOWN 0x0040u
#define MENU_PAD_LEFT 0x0080u
#define MENU_DEAD_LOW 72u
#define MENU_DEAD_HIGH 184u

typedef struct menu_pad_event {
	pad_sample sample;
	unsigned edges;
} menu_pad_event;

typedef struct menu_input {
	unsigned previous[4];
	unsigned repeat_direction;
	unsigned repeat_frames;
} menu_input;

static hcu_main_menu_profile s_kept_profiles[HCU_MAIN_MENU_PROFILE_COUNT];
static hcu_main_menu_variant s_kept_variants[HCU_MAIN_MENU_PROFILE_COUNT]
	[HCU_MAIN_MENU_SAVED_VARIANT_COUNT];
static unsigned s_kept_ready;
static hcu_main_menu_session s_selected_session;
static int s_menu_widescreen = 1;
static unsigned s_selected_render_profile = 3u;
static unsigned s_selected_fov = 90u;

static hcu_chain_player_cfg s_selected_players[HCU_CHAIN_PLAYER_MAX];
static unsigned s_selected_player_count;

void hcu_main_menu_selected_players(hcu_chain_player_cfg out[HCU_CHAIN_PLAYER_MAX], unsigned *count)
{
	unsigned i;
	for (i = 0; i < HCU_CHAIN_PLAYER_MAX; ++i) {
		if (i < s_selected_player_count) out[i] = s_selected_players[i];
		else hcu_chain_player_cfg_default(&out[i]);
	}
	if (count) *count = s_selected_player_count ? s_selected_player_count : 1u;
}

const hcu_main_menu_session *hcu_main_menu_selected_session(void)
{
	return &s_selected_session;
}

unsigned hcu_main_menu_selected_render_profile(void)
{
	return s_selected_render_profile < 4u ? s_selected_render_profile : 3u;
}

unsigned hcu_main_menu_selected_fov(void)
{
	return s_selected_fov >= 60u && s_selected_fov <= 120u ? s_selected_fov : 90u;
}

#define MENU_SYSTEM_MAGIC 0x32535948u /* HYS2 */
#define MENU_SAVE_VERSION 2u
/* The profile records (PROFILEn.DAT, versions 2 to 5) are encoded and decoded by hcu_menu_settings.c. */

typedef struct menu_system_record {
	uint32_t magic;
	uint32_t version;
	uint32_t checksum;
	uint8_t settings[10]; /* [9] is the field of view in degrees; 0 in older saves (the default) */
	uint8_t reserved[42];
} menu_system_record;

static uint8_t s_menu_profile_save[(HCU_MENU_PROFILE_RECORD_BYTES + 63u) & ~63u] __attribute__((aligned(64)));
static menu_system_record s_menu_system_save __attribute__((aligned(64)));
static int s_menu_mc_ready;
/* libmc takes the PS2 file I/O open flags, not newlib's: newlib's O_RDONLY is 0 and O_WRONLY 1, which libmc reads as "no
 * access" and "read only", so reads failed with -5 and writes created empty files. */
#define MENU_MC_READ 0x0001
#define MENU_MC_WRITE 0x0002
#define MENU_MC_CREATE 0x0200
#define MENU_MC_TRUNCATE 0x0400
static int s_menu_mc_checked;

static uint32_t menu_save_checksum(const void *record, size_t size)
{
	const uint8_t *bytes = (const uint8_t *)record;
	uint32_t hash = 2166136261u; unsigned i;
	for (i = 0; i < size; ++i) {
		uint8_t value = i >= 8u && i < 12u ? 0 : bytes[i];
		hash ^= value; hash *= 16777619u;
	}
	return hash;
}

static int menu_mc_sync_result(int request)
{
	int result = -1, command = 0;
	unsigned waited_ms = 0;
	if (request < 0)
		return -1;
	/* mcGetInfo never returns while the telemetry OPL's network stack is
	 * resident. Two seconds is enough for a live card; the boot watchdog
	 * fires at ten. -200 fails the existing "not a PS2 card" check. */
	while (waited_ms < 2000u) {
		int ready = mcSync(MC_NOWAIT, &command, &result);
		if (ready < 0)
			return -1;
		if (ready > 0)
			return result;
		DelayThread(1000);
		waited_ms++;
	}
	printf("HALO_PS2_LOCAL main-menu-memory-card-timeout\n");
	return -200;
}

static int menu_storage_ready(void)
{
	int type = 0, free_clusters = 0, formatted = 0, result;
	if (s_menu_mc_checked) return s_menu_mc_ready;
	s_menu_mc_checked = 1;
	/* XSIO2MAN is already owned by the pad service.  The memory-card pair is
	 * additive and failure is non-fatal (the menu still keeps session data). */
	(void)SifLoadModule("rom0:XMCMAN", 0, NULL);
	(void)SifLoadModule("rom0:XMCSERV", 0, NULL);
	if (mcInit(MC_TYPE_XMC) < 0) {
		printf("HALO_PS2_LOCAL main-menu-memory-card-init-failed\n");
		return 0;
	}
	result = menu_mc_sync_result(mcGetInfo(0, 0, &type, &free_clusters, &formatted));
	if (result < -1 || type != MC_TYPE_PS2) {
		printf("HALO_PS2_LOCAL main-menu-memory-card-absent result=%d type=%d\n", result, type);
		return 0;
	}
	s_menu_mc_ready = 1;
	printf("HALO_PS2_LOCAL main-menu-memory-card-ready free=%d formatted=%d\n",
		free_clusters, formatted);
	return 1;
}

static void menu_sanitize_variant(hcu_main_menu_variant *v)
{
	if (!v->valid || v->game_type >= HCU_MAIN_MENU_GAME_TYPE_COUNT) {
		memset(v, 0, sizeof(*v)); return;
	}
	v->score_index %= v->game_type == HCU_GAME_RACE ? 6 : 5;
	v->teams = v->teams != 0; v->ctf_assault = v->ctf_assault != 0;
	v->ctf_single_flag %= 6; v->ctf_flag_must_reset = v->ctf_flag_must_reset != 0;
	v->ctf_flag_at_home = v->ctf_flag_at_home != 0; v->king_moving_hill = v->king_moving_hill != 0;
	v->slayer_death_bonus = v->slayer_death_bonus != 0; v->slayer_kill_in_order = v->slayer_kill_in_order != 0;
	v->slayer_kill_penalty = v->slayer_kill_penalty != 0;
	v->oddball_trait_with_ball %= 4; v->oddball_trait_without_ball %= 4;
	v->oddball_speed_with_ball %= 3; v->oddball_ball_type %= 3;
	v->oddball_random_start = v->oddball_random_start != 0; v->oddball_ball_count %= 16;
	v->race_team_scoring %= 3; v->race_type %= 3; v->lives %= 4;
	v->maximum_health %= 6; v->shields = v->shields != 0; v->respawn_time %= 4;
	v->respawn_growth %= 4; v->odd_man_out = v->odd_man_out != 0;
	v->invisible_players = v->invisible_players != 0; v->suicide_penalty %= 4;
	v->infinite_grenades = v->infinite_grenades != 0; v->vehicle_set %= 5;
	v->weapon_set %= 11; v->starting_equipment = v->starting_equipment != 0;
	v->radar_display %= 3; v->other_players_radar = v->other_players_radar != 0;
	v->friends_on_screen = v->friends_on_screen != 0;
	v->time_limit %= 6;
}

static void menu_profile_path(char *path, size_t size, unsigned profile)
{
	snprintf(path, size, "/HALOPS2/PROFILE%u.DAT", profile + 1u);
}

static int menu_storage_load_profile(hcu_main_menu_state *state, unsigned p)
{
	unsigned v, version; int fd, read_bytes; char path[32];
	hcu_main_menu_profile profile; hcu_main_menu_variant variants[HCU_MAIN_MENU_SAVED_VARIANT_COUNT];
	if (p >= HCU_MAIN_MENU_PROFILE_COUNT || !menu_storage_ready()) return 0;
	menu_profile_path(path, sizeof(path), p);
	fd = menu_mc_sync_result(mcOpen(0, 0, path, MENU_MC_READ));
	if (fd < 0) {
		if (p == 0) printf("HALO_PS2_LOCAL profile-load-open slot=1 result=%d\n", fd);
		return 0;
	}
	read_bytes = menu_mc_sync_result(mcRead(fd, s_menu_profile_save, sizeof(s_menu_profile_save)));
	(void)menu_mc_sync_result(mcClose(fd));
	if (read_bytes <= 0) {
		printf("HALO_PS2_LOCAL profile-load-read slot=%u result=%d\n", p + 1u, read_bytes);
		return 0;
	}
	version = hcu_menu_profile_record_decode(s_menu_profile_save, (size_t)read_bytes, p, &profile, variants);
	if (!version) {
		printf("HALO_PS2_LOCAL profile-load-decode-failed slot=%u bytes=%d\n", p + 1u, read_bytes);
		return 0;
	}
	state->profiles[p] = profile;
	memcpy(state->saved_variants[p], variants, sizeof(state->saved_variants[p]));
	state->profile_present_mask |= (uint32_t)(1u << p);
	for (v = 0; v < HCU_MAIN_MENU_SAVED_VARIANT_COUNT; ++v)
		menu_sanitize_variant(&state->saved_variants[p][v]);
	printf("HALO_PS2_LOCAL profile-loaded slot=%u version=%u bytes=%d\n", p + 1u, version, read_bytes);
	return 1;
}

/* The names of the saved game types (EDIT GAMETYPES), one file for all profiles next to the profile records. */
#define MENU_GTNAMES_MAGIC 0x4E544748u /* HGTN */
typedef struct menu_gtnames_record {
	uint32_t magic, version, checksum;
	char names[HCU_MAIN_MENU_PROFILE_COUNT][HCU_MAIN_MENU_SAVED_VARIANT_COUNT][HCU_MAIN_MENU_GAMETYPE_NAME_LENGTH + 1];
} menu_gtnames_record;
static menu_gtnames_record s_menu_gtnames_save __attribute__((aligned(64)));
static char s_kept_gtnames[HCU_MAIN_MENU_PROFILE_COUNT][HCU_MAIN_MENU_SAVED_VARIANT_COUNT]
	[HCU_MAIN_MENU_GAMETYPE_NAME_LENGTH + 1];

static void menu_storage_load_gt_names(hcu_main_menu_state *state)
{
	int fd, read_bytes;
	unsigned p, s;
	if (!menu_storage_ready()) return;
	fd = menu_mc_sync_result(mcOpen(0, 0, "/HALOPS2/GTNAMES.DAT", MENU_MC_READ));
	if (fd < 0) return;
	read_bytes = menu_mc_sync_result(mcRead(fd, &s_menu_gtnames_save, sizeof(s_menu_gtnames_save)));
	(void)menu_mc_sync_result(mcClose(fd));
	if (read_bytes != (int)sizeof(s_menu_gtnames_save) || s_menu_gtnames_save.magic != MENU_GTNAMES_MAGIC ||
		s_menu_gtnames_save.version != 1u ||
		s_menu_gtnames_save.checksum != menu_save_checksum(&s_menu_gtnames_save, sizeof(s_menu_gtnames_save))) return;
	memcpy(state->gt.names, s_menu_gtnames_save.names, sizeof(state->gt.names));
	for (p = 0; p < HCU_MAIN_MENU_PROFILE_COUNT; ++p)
		for (s = 0; s < HCU_MAIN_MENU_SAVED_VARIANT_COUNT; ++s)
			state->gt.names[p][s][HCU_MAIN_MENU_GAMETYPE_NAME_LENGTH] = '\0';
}

static void menu_storage_save_gt_names(const hcu_main_menu_state *state)
{
	int fd, written;
	if (!menu_storage_ready()) return;
	memset(&s_menu_gtnames_save, 0, sizeof(s_menu_gtnames_save));
	s_menu_gtnames_save.magic = MENU_GTNAMES_MAGIC;
	s_menu_gtnames_save.version = 1u;
	memcpy(s_menu_gtnames_save.names, state->gt.names, sizeof(s_menu_gtnames_save.names));
	s_menu_gtnames_save.checksum = menu_save_checksum(&s_menu_gtnames_save, sizeof(s_menu_gtnames_save));
	(void)menu_mc_sync_result(mcMkDir(0, 0, "/HALOPS2"));
	fd = menu_mc_sync_result(mcOpen(0, 0, "/HALOPS2/GTNAMES.DAT", MENU_MC_WRITE | MENU_MC_CREATE | MENU_MC_TRUNCATE));
	if (fd < 0) { printf("HALO_PS2_FAIL gametype-names-save open=%d\n", fd); return; }
	written = menu_mc_sync_result(mcWrite(fd, &s_menu_gtnames_save, sizeof(s_menu_gtnames_save)));
	(void)menu_mc_sync_result(mcFlush(fd)); (void)menu_mc_sync_result(mcClose(fd));
	printf("HALO_PS2_LOCAL gametype-names-save result=%d bytes=%u\n", written == (int)sizeof(s_menu_gtnames_save),
		(unsigned)sizeof(s_menu_gtnames_save));
}

static void menu_storage_load(hcu_main_menu_state *state)
{
	unsigned p; int fd, read_bytes;
	if (!menu_storage_ready()) return;
	for (p = 0; p < HCU_MAIN_MENU_PROFILE_COUNT; ++p)
		(void)menu_storage_load_profile(state, p);
	menu_storage_load_gt_names(state);
	fd = menu_mc_sync_result(mcOpen(0, 0, "/HALOPS2/SYSTEM.DAT", MENU_MC_READ));
	if (fd >= 0) {
		read_bytes = menu_mc_sync_result(mcRead(fd, &s_menu_system_save, sizeof(s_menu_system_save)));
		(void)menu_mc_sync_result(mcClose(fd));
		if (read_bytes == (int)sizeof(s_menu_system_save) &&
			s_menu_system_save.magic == MENU_SYSTEM_MAGIC &&
			s_menu_system_save.version == MENU_SAVE_VERSION &&
			s_menu_system_save.checksum == menu_save_checksum(&s_menu_system_save, sizeof(s_menu_system_save))) {
			state->resolution = s_menu_system_save.settings[0] % 4;
			state->animation_rate = s_menu_system_save.settings[1] != 0;
			state->particles = s_menu_system_save.settings[2] != 0;
			state->view_model = s_menu_system_save.settings[3] % 4;
			state->terrain_detail = s_menu_system_save.settings[4] % 4;
			state->widescreen = s_menu_system_save.settings[5] != 0;
			state->hud_inset = s_menu_system_save.settings[6] % 6;
			state->fps_counter = s_menu_system_save.settings[7] != 0;
			state->subtitles = s_menu_system_save.settings[8] != 0;
			state->fov = s_menu_system_save.settings[9] >= MENU_FOV_MIN && s_menu_system_save.settings[9] <= MENU_FOV_MAX &&
				!(s_menu_system_save.settings[9] % MENU_FOV_STEP) ? s_menu_system_save.settings[9] : MENU_FOV_DEFAULT;
			if (s_menu_system_save.reserved[0]) {
				unsigned port;
				memcpy(state->link_host, s_menu_system_save.reserved, 15);
				state->link_host[15] = '\0';
				port = (unsigned)s_menu_system_save.reserved[16] |
					((unsigned)s_menu_system_save.reserved[17] << 8);
				if (port) state->link_port = (uint16_t)port;
			}
		}
	}
}

static void menu_storage_save_profile(const hcu_main_menu_state *state, unsigned p)
{
	int fd, written; char path[32]; size_t bytes;
	if (!menu_storage_ready() || p >= HCU_MAIN_MENU_PROFILE_COUNT) return;
	bytes = hcu_menu_profile_record_encode(s_menu_profile_save, sizeof(s_menu_profile_save), p, &state->profiles[p],
		state->saved_variants[p]);
	if (!bytes) return;
	(void)menu_mc_sync_result(mcMkDir(0, 0, "/HALOPS2"));
	menu_profile_path(path, sizeof(path), p);
	fd = menu_mc_sync_result(mcOpen(0, 0, path, MENU_MC_WRITE | MENU_MC_CREATE | MENU_MC_TRUNCATE));
	if (fd < 0) { printf("HALO_PS2_FAIL profile-save slot=%u open=%d\n", p + 1u, fd); return; }
	written = menu_mc_sync_result(mcWrite(fd, s_menu_profile_save, (unsigned)bytes));
	(void)menu_mc_sync_result(mcFlush(fd)); (void)menu_mc_sync_result(mcClose(fd));
	printf("HALO_PS2_LOCAL profile-save slot=%u result=%d bytes=%u\n", p + 1u, written == (int)bytes, (unsigned)bytes);
}

static void menu_storage_delete_profile(unsigned p)
{
	char path[32]; int result;
	if (!menu_storage_ready() || p >= HCU_MAIN_MENU_PROFILE_COUNT) return;
	menu_profile_path(path, sizeof(path), p);
	result = menu_mc_sync_result(mcDelete(0, 0, path));
	printf("HALO_PS2_LOCAL profile-delete slot=%u result=%d\n", p + 1u, result);
}

/* SYSTEM.DAT alone: the video and audio settings and the link address, never a profile. */
static int menu_storage_save_system(const hcu_main_menu_state *state)
{
	int fd, written;
	if (!menu_storage_ready()) return 0;
	(void)menu_mc_sync_result(mcMkDir(0, 0, "/HALOPS2"));
	memset(&s_menu_system_save, 0, sizeof(s_menu_system_save));
	s_menu_system_save.magic = MENU_SYSTEM_MAGIC; s_menu_system_save.version = MENU_SAVE_VERSION;
	s_menu_system_save.settings[0] = state->resolution; s_menu_system_save.settings[1] = state->animation_rate;
	s_menu_system_save.settings[2] = state->particles; s_menu_system_save.settings[3] = state->view_model;
	s_menu_system_save.settings[4] = state->terrain_detail; s_menu_system_save.settings[5] = state->widescreen;
	s_menu_system_save.settings[6] = state->hud_inset; s_menu_system_save.settings[7] = state->fps_counter;
	s_menu_system_save.settings[8] = state->subtitles;
	s_menu_system_save.settings[9] = state->fov;
	memcpy(s_menu_system_save.reserved, state->link_host, 15);
	s_menu_system_save.reserved[16] = (uint8_t)state->link_port;
	s_menu_system_save.reserved[17] = (uint8_t)(state->link_port >> 8);
	s_menu_system_save.checksum = menu_save_checksum(&s_menu_system_save, sizeof(s_menu_system_save));
	fd = menu_mc_sync_result(mcOpen(0, 0, "/HALOPS2/SYSTEM.DAT", MENU_MC_WRITE | MENU_MC_CREATE | MENU_MC_TRUNCATE));
	if (fd < 0) return 0;
	written = menu_mc_sync_result(mcWrite(fd, &s_menu_system_save, sizeof(s_menu_system_save)));
	(void)menu_mc_sync_result(mcFlush(fd)); (void)menu_mc_sync_result(mcClose(fd));
	printf("HALO_PS2_LOCAL system-save result=%d bytes=%u\n",
		written == (int)sizeof(s_menu_system_save), (unsigned)sizeof(s_menu_system_save));
	return written == (int)sizeof(s_menu_system_save);
}

static int menu_storage_save(const hcu_main_menu_state *state)
{
	unsigned p;
	if (!menu_storage_ready()) return 0;
	for (p = 0; p < HCU_MAIN_MENU_PROFILE_COUNT; ++p)
		if (state->profile_present_mask & (1u << p))
			menu_storage_save_profile(state, p);
	return menu_storage_save_system(state);
}

static uint64_t menu_rgbaq(unsigned r, unsigned g) { return (uint64_t)r | (uint64_t)g << 32; }
static uint64_t menu_baq(unsigned b, unsigned a) { return (uint64_t)b | (uint64_t)a << 32; }
static uint64_t menu_xy(int x, int y)
{
	return (uint64_t)((2048 - VIDEO_WIDTH / 2 + x) * 16) |
		(uint64_t)((2048 - VIDEO_HEIGHT / 2 + y) * 16) << 32;
}

static void menu_vertex(packet2_t *packet, int x, int y, int u, int v,
	unsigned r, unsigned g, unsigned b, unsigned a)
{
	packet2_add_u64(packet, menu_rgbaq(r, g)); packet2_add_u64(packet, menu_baq(b, a));
	packet2_add_u64(packet, (uint64_t)(u * 16) | (uint64_t)(v * 16) << 32); packet2_add_u64(packet, 0);
	packet2_add_u64(packet, menu_xy(x, y)); packet2_add_u64(packet, 0x00ffffffu);
}

static void menu_vertex_3d(packet2_t *packet, int x, int y, int u16, int v16,
	uint32_t z, unsigned shade, unsigned alpha)
{
	packet2_add_u64(packet, menu_rgbaq(shade, shade)); packet2_add_u64(packet, menu_baq(shade, alpha));
	packet2_add_u64(packet, (uint64_t)(uint32_t)u16 | (uint64_t)(uint32_t)v16 << 32);
	packet2_add_u64(packet, 0);
	packet2_add_u64(packet, menu_xy(x, y)); packet2_add_u64(packet, z & 0x00ffffffu);
}

static void menu_flat_vertex(packet2_t *packet, int x, int y,
	unsigned r, unsigned g, unsigned b, unsigned a)
{
	packet2_add_u64(packet, menu_rgbaq(r, g)); packet2_add_u64(packet, menu_baq(b, a));
	packet2_add_u64(packet, menu_xy(x, y)); packet2_add_u64(packet, 0x00ffffffu);
}

static void menu_flat_rect(packet2_t *packet, int x0, int y0, int x1, int y1,
	unsigned r, unsigned g, unsigned b, unsigned a)
{
	packet2_add_u64(packet, GIF_TAG(2, 0, 1,
		GS_PRIM(GSX_PRIM_SPRITE, 0, 0, 0, a < 0x80u, 0, 1, 0, 0), GIFX_FLG_PACKED, 2));
	packet2_add_u64(packet, 0x51);
	menu_flat_vertex(packet, x0, y0, r, g, b, a); menu_flat_vertex(packet, x1, y1, r, g, b, a);
}

static void menu_frame(packet2_t *packet, int x0, int y0, int x1, int y1)
{
	menu_flat_rect(packet, x0, y0, x1, y0 + 2, 112, 190, 255, 0x78);
	menu_flat_rect(packet, x0, y1 - 2, x1, y1, 112, 190, 255, 0x78);
	menu_flat_rect(packet, x0, y0 + 2, x0 + 2, y1 - 2, 112, 190, 255, 0x78);
	menu_flat_rect(packet, x1 - 2, y0 + 2, x1, y1 - 2, 112, 190, 255, 0x78);
}

static void menu_flat_state(packet2_t *packet, const video_t *video)
{
	packet2_add_u64(packet, GIF_TAG(3, 0, 0, 0, GIFX_FLG_PACKED, 1)); packet2_add_u64(packet, GIF_REGS_AD);
	packet2_add_u64(packet, GS_ALPHA(0, 1, 0, 1, 0)); packet2_add_u64(packet, GS_A_ALPHA_1);
	packet2_add_u64(packet, GS_ZBUF(video->z.address / MENU_PAGE_WORDS, GS_PSMZ24, 1));
	packet2_add_u64(packet, GS_A_ZBUF_1);
	packet2_add_u64(packet, GS_TEST(0, 1, 0, 0, 0, 0, 1, 1)); packet2_add_u64(packet, GS_A_TEST_1);
}

static void menu_texture_state_clut(packet2_t *packet, const video_t *video,
	unsigned page, unsigned psm, unsigned tw, unsigned th, unsigned tbw,
	unsigned clut_words, int nearest)
{
	uint32_t base = video->tex_base + page * MENU_PAGE_WORDS;
	uint32_t clut = video->tex_base + clut_words;
	unsigned filter = nearest ? 0u : 1u;
	packet2_add_u64(packet, GIF_TAG(6, 0, 0, 0, GIFX_FLG_PACKED, 1)); packet2_add_u64(packet, GIF_REGS_AD);
	packet2_add_u64(packet, GS_TEX0(base / 64u, tbw, psm, tw, th, 1, 0,
		clut / 64u, GS_PSMCT32, 0, 0, 1)); packet2_add_u64(packet, GS_A_TEX0_1);
	packet2_add_u64(packet, GS_TEX1(1, 0, filter, filter, 0, 0, 0)); packet2_add_u64(packet, GS_A_TEX1_1);
	packet2_add_u64(packet, GS_CLAMP(0, 0, 0, 0, 0, 0)); packet2_add_u64(packet, GS_A_CLAMP_1);
	packet2_add_u64(packet, GS_ALPHA(0, 1, 0, 1, 0)); packet2_add_u64(packet, GS_A_ALPHA_1);
	packet2_add_u64(packet, GS_TEST(0, 1, 0, 0, 0, 0, 1, 1)); packet2_add_u64(packet, GS_A_TEST_1);
	packet2_add_u64(packet, 0); packet2_add_u64(packet, GS_A_TEXFLUSH);
}

static void menu_texture_state(packet2_t *packet, const video_t *video,
	unsigned page, unsigned psm, unsigned tw, unsigned th, unsigned tbw,
	unsigned clut_page, int nearest)
{
	menu_texture_state_clut(packet, video, page, psm, tw, th, tbw, clut_page * MENU_PAGE_WORDS, nearest);
}

static void menu_image_draw(packet2_t *packet, const video_t *video, unsigned page,
	unsigned tw, unsigned th, unsigned tbw, int x0, int y0, int x1, int y1,
	int u0, int v0, int u1, int v1, int cutout)
{
	menu_texture_state(packet, video, page, GS_PSMCT16S, tw, th, tbw, 0, 0);
	if (cutout) {
		/* A cleared RGB5A1 bit is the empty plate around the title art. */
		packet2_add_u64(packet, GIF_TAG(2, 0, 0, 0, GIFX_FLG_PACKED, 1));
		packet2_add_u64(packet, GIF_REGS_AD);
		packet2_add_u64(packet, 0x80ull << 32); packet2_add_u64(packet, GS_A_TEXA);
		packet2_add_u64(packet, GS_TEST(1, 6, 0, 0, 0, 0, 1, 1)); packet2_add_u64(packet, GS_A_TEST_1);
	}
	packet2_add_u64(packet, GIF_TAG(2, 0, 1,
		GS_PRIM(GSX_PRIM_SPRITE, 0, 1, 0, 1, 0, 1, 0, 0), GIFX_FLG_PACKED, 3));
	packet2_add_u64(packet, 0x531);
	menu_vertex(packet, x0, y0, u0, v0, 128, 128, 128, 0x80);
	menu_vertex(packet, x1, y1, u1, v1, 128, 128, 128, 0x80);
}

static void menu_image(packet2_t *packet, const video_t *video, unsigned page,
	unsigned tw, unsigned th, unsigned tbw, int x0, int y0, int x1, int y1,
	int u0, int v0, int u1, int v1)
{
	menu_image_draw(packet, video, page, tw, th, tbw, x0, y0, x1, y1, u0, v0, u1, v1, 0);
}

typedef struct { float x, y, z, u, v, light; } menu_ring_vertex;

static menu_ring_vertex menu_ring_to_camera(const float *local, const float *uv)
{
	menu_ring_vertex out;
	float world[3], delta[3], right[3];
	for (unsigned k = 0; k < 3u; ++k)
		world[k] = s_menu_ring_position[k] + s_menu_ring_basis[k] * local[0] +
			s_menu_ring_basis[3u + k] * local[1] + s_menu_ring_basis[6u + k] * local[2];
	for (unsigned k = 0; k < 3u; ++k) delta[k] = world[k] - s_menu_camera.position[k];
	menu_camera_cross(s_menu_camera.forward, s_menu_camera.up, right);
	out.x = delta[0] * right[0] + delta[1] * right[1] + delta[2] * right[2];
	out.y = delta[0] * s_menu_camera.up[0] + delta[1] * s_menu_camera.up[1] + delta[2] * s_menu_camera.up[2];
	out.z = delta[0] * s_menu_camera.forward[0] + delta[1] * s_menu_camera.forward[1] + delta[2] * s_menu_camera.forward[2];
	out.u = uv[0]; out.v = uv[1]; out.light = 128.0f;
	return out;
}

/* Retail draws the sky model (sky\\sky_ui\\sky_ui) at the camera: each vertex sits at camera * 0.999 + v / 1024, so it
 * turns with the view and moves only 0.1% with the camera's position (render_sky.c). */
static menu_ring_vertex menu_sky_to_camera(const float *sky, float u, float v)
{
	menu_ring_vertex out;
	float delta[3], right[3];
	for (unsigned k = 0; k < 3u; ++k) delta[k] = sky[k] * (1.0f / 1024.0f) - s_menu_camera.position[k] * 0.001f;
	menu_camera_cross(s_menu_camera.forward, s_menu_camera.up, right);
	out.x = delta[0] * right[0] + delta[1] * right[1] + delta[2] * right[2];
	out.y = delta[0] * s_menu_camera.up[0] + delta[1] * s_menu_camera.up[1] + delta[2] * s_menu_camera.up[2];
	out.z = delta[0] * s_menu_camera.forward[0] + delta[1] * s_menu_camera.forward[1] + delta[2] * s_menu_camera.forward[2];
	out.u = u; out.v = v; out.light = 128.0f;
	return out;
}

#define MENU_RING_CLIP_VERTICES 12u

static float menu_ring_clip_distance(menu_ring_vertex v, unsigned plane,
	float horizontal, float vertical)
{
	switch (plane) {
	case 0: return v.z - 0.05f;
	case 1: return v.x + v.z * horizontal;
	case 2: return v.z * horizontal - v.x;
	case 3: return v.y + v.z * vertical;
	case 4: return v.z * vertical - v.y;
	default: return 96.0f - v.z;
	}
}

static unsigned menu_ring_clip(const menu_ring_vertex input[3],
	menu_ring_vertex output[MENU_RING_CLIP_VERTICES])
{
	menu_ring_vertex a[MENU_RING_CLIP_VERTICES], b[MENU_RING_CLIP_VERTICES];
	menu_ring_vertex *source = a, *destination = b, *swap;
	float fov = s_menu_camera.fov > 0.1f ? s_menu_camera.fov : 1.22173f;
	float horizontal = tanf(fov * 0.5f);
	float vertical = horizontal * (float)VIDEO_HEIGHT / (float)VIDEO_WIDTH;
	/* The GS output is anamorphically stretched to 16:9. Widen only the
	 * horizontal world frustum; keep the vertical field of view unchanged. */
	if (s_menu_widescreen) horizontal *= (4.0f / 3.0f);
	unsigned count = 3u;
	memcpy(a, input, 3u * sizeof(*input));
	/* Clip against the complete view frustum before perspective division. Near-
	 * plane-only clipping projected vertices to enormous coordinates, then the
	 * GS coordinate clamp turned crossing triangles into full-screen wedges. */
	for (unsigned plane = 0; plane < 6u && count; ++plane) {
		unsigned written = 0;
		menu_ring_vertex previous = source[count - 1u];
		float previous_distance = menu_ring_clip_distance(previous, plane,
			horizontal, vertical);
		int previous_inside = previous_distance >= 0.0f;
		for (unsigned i = 0; i < count; ++i) {
			menu_ring_vertex current = source[i];
			float current_distance = menu_ring_clip_distance(current, plane,
				horizontal, vertical);
			int current_inside = current_distance >= 0.0f;
			if (previous_inside != current_inside && written < MENU_RING_CLIP_VERTICES) {
				float t = previous_distance / (previous_distance - current_distance);
				destination[written++] = (menu_ring_vertex){
					previous.x + (current.x - previous.x) * t,
					previous.y + (current.y - previous.y) * t,
					previous.z + (current.z - previous.z) * t,
					previous.u + (current.u - previous.u) * t,
					previous.v + (current.v - previous.v) * t,
					previous.light + (current.light - previous.light) * t};
			}
			if (current_inside && written < MENU_RING_CLIP_VERTICES)
				destination[written++] = current;
			previous = current;
			previous_distance = current_distance;
			previous_inside = current_inside;
		}
		count = written;
		swap = source; source = destination; destination = swap;
	}
	if (count) memcpy(output, source, count * sizeof(*output));
	return count;
}

/* Project a camera-space vertex to screen pixels with the menu camera's field of view (clamped to the GS range). */
static void menu_ring_project(menu_ring_vertex v, int *out_x, int *out_y)
{
	float fov = s_menu_camera.fov > 0.1f ? s_menu_camera.fov : 1.22173f;
	float focal_x = (float)VIDEO_WIDTH * 0.5f / tanf(fov * 0.5f);
	float focal_y = (float)VIDEO_HEIGHT * 0.5f /
		(tanf(fov * 0.5f) * (float)VIDEO_HEIGHT / (float)VIDEO_WIDTH);
	int x, y;
	if (s_menu_widescreen) focal_x *= (3.0f / 4.0f);
	x = (int)((float)VIDEO_WIDTH * 0.5f + v.x * focal_x / v.z);
	y = (int)((float)VIDEO_HEIGHT * 0.5f - v.y * focal_y / v.z);
	if (x < -2048) x = -2048; if (x > 2047) x = 2047;
	if (y < -2048) y = -2048; if (y > 2047) y = 2047;
	*out_x = x; *out_y = y;
}

static void menu_ring_emit_vertex(packet2_t *packet, const video_t *video,
	menu_ring_vertex v, unsigned material, float base_u, float base_v)
{
	unsigned tw = material == 1u ? MENU_RING_OUTER_W : MENU_RING_INNER_W;
	unsigned th = material == 1u ? MENU_RING_OUTER_H : MENU_RING_INNER_H;
	/* The texture is REPEAT-wrapped by the GS, so only the polygon's shared integer offset is removed. Wrapping each
	 * vertex separately (the old fmodf) sent a triangle that crosses a tile edge across the whole texture. */
	float u = (v.u - base_u) * (float)tw, vv = (v.v - base_v) * (float)th;
	int x, y;
	uint32_t z = (uint32_t)(0x00ffffffu * (0.02f / v.z));
	menu_ring_project(v, &x, &y);
	if (u < 0.0f) u = 0.0f;
	if (vv < 0.0f) vv = 0.0f;
	if (u > 4095.0f) u = 4095.0f;
	if (vv > 4095.0f) vv = 4095.0f;
	/* Halo 64's baked menu light (the sky light on the hull, the shadow on the landscapes), Gouraud-shaded. */
	{
		int shade = (int)(v.light + 0.5f);
		if (shade < 0) shade = 0; if (shade > 255) shade = 255;
		menu_vertex_3d(packet, x, y, (int)(u * 16.0f), (int)(vv * 16.0f), z,
			(unsigned)shade, 0x80u);
	}
	(void)video;
}

static void menu_depth_state(packet2_t *packet, const video_t *video,
	unsigned zmask, unsigned ztest)
{
	packet2_add_u64(packet, GIF_TAG(2, 0, 0, 0, GIFX_FLG_PACKED, 1));
	packet2_add_u64(packet, GIF_REGS_AD);
	packet2_add_u64(packet, GS_ZBUF(video->z.address / MENU_PAGE_WORDS, GS_PSMZ24, zmask));
	packet2_add_u64(packet, GS_A_ZBUF_1);
	packet2_add_u64(packet, GS_TEST(0, 1, 0, 0, 0, 0, 1, ztest));
	packet2_add_u64(packet, GS_A_TEST_1);
}

static unsigned menu_ring_triangle_polygon(const menu_ring_mesh_part *part,
	unsigned tri, menu_ring_vertex polygon[MENU_RING_CLIP_VERTICES])
{
	menu_ring_vertex source[3];
	for (unsigned j = 0; j < 3u; ++j) {
		float local[3], uv[2];
		const uint8_t *raw = part->triangles + ((size_t)tri * 3u + j) * MENU_RING_VERTEX_BYTES;
		uint32_t light;
		memcpy(local, raw, sizeof(local)); memcpy(uv, raw + 12u, sizeof(uv)); memcpy(&light, raw + 20u, sizeof(light));
		source[j] = menu_ring_to_camera(local, uv);
		source[j].light = (float)light;
	}
	return menu_ring_clip(source, polygon);
}

static void menu_ring_draw_part(packet2_t *packet, const video_t *video,
	const menu_ring_mesh_part *part)
{
	menu_ring_vertex polygon[MENU_RING_CLIP_VERTICES];
	unsigned tri, vertex_count = 0;
	if (!part->triangles || !part->triangle_count) return;
	for (tri = 0; tri < part->triangle_count; ++tri) {
		unsigned n = menu_ring_triangle_polygon(part, tri, polygon);
		if (n >= 3u) vertex_count += (n - 2u) * 3u;
	}
	if (!vertex_count) return;
	if (part->material == 1u)
		menu_texture_state_clut(packet, video, MENU_RING_OUTER_PAGE, GS_PSMT8, 10, 9, MENU_RING_OUTER_W / 64u,
			MENU_HD_CLUT(1), 0);
	else
		menu_texture_state_clut(packet, video, MENU_RING_INNER_PAGE, GS_PSMT8, 10, 7, MENU_RING_INNER_W / 64u,
			MENU_HD_CLUT(0), 0);
	menu_depth_state(packet, video, 0u, 2u);
	packet2_add_u64(packet, GIF_TAG(vertex_count, 0, 1,
		GS_PRIM(GSX_PRIM_TRIANGLE, 1, 1, 0, 0, 0, 1, 0, 0),
		GIFX_FLG_PACKED, 3));
	packet2_add_u64(packet, 0x531);
	for (tri = 0; tri < part->triangle_count; ++tri) {
		unsigned n = menu_ring_triangle_polygon(part, tri, polygon);
		float base_u = 0.0f, base_v = 0.0f;
		if (n >= 3u) {
			float min_u = polygon[0].u, min_v = polygon[0].v;
			for (unsigned j = 1; j < n; ++j) {
				if (polygon[j].u < min_u) min_u = polygon[j].u;
				if (polygon[j].v < min_v) min_v = polygon[j].v;
			}
			base_u = floorf(min_u); base_v = floorf(min_v);
		}
		for (unsigned j = 1; j + 1 < n; ++j) {
			menu_ring_emit_vertex(packet, video, polygon[0], part->material, base_u, base_v);
			menu_ring_emit_vertex(packet, video, polygon[j], part->material, base_u, base_v);
			menu_ring_emit_vertex(packet, video, polygon[j + 1u], part->material, base_u, base_v);
		}
	}
}

static void menu_ring(packet2_t *packet, const video_t *video, unsigned frame)
{
	(void)frame;
	if (!s_menu_camera_ready || !s_menu_ring_mesh_data || !s_menu_camera.started) return;
	menu_ring_draw_part(packet, video, &s_menu_ring_mesh_parts[1]);
	menu_ring_draw_part(packet, video, &s_menu_ring_mesh_parts[0]);
	/* The ring's shadow part is not drawn: its brightness is baked into the landscapes' vertices, as in Halo 64. */
	menu_depth_state(packet, video, 1u, 1u);
}

/* The retail sky (sky\sky_ui\sky_ui) is drawn at the camera, turning with the view and moving only 0.1% with its
 * position. tools/build_hcu_menu_assets.py exports its space sphere (320 triangles) and galaxy band (16) already turned
 * by the model's node rotation, with their own texture coordinates. The space shader is the star mask times the star
 * bitmap (tiled 16 x 10 over the sphere) plus the nebula bitmap (once); the galaxy shader adds its band to the sky. */
static uint8_t *s_menu_sky_owner;
static const uint8_t *s_menu_sky_space, *s_menu_sky_galaxy;
static unsigned s_menu_sky_space_tris, s_menu_sky_galaxy_tris;

static size_t menu_sky_mesh_bytes(const uint8_t *blob, size_t bytes)
{
	uint32_t space, galaxy;
	size_t total;
	if (!blob || bytes < 12u || memcmp(blob, MENU_SKY_MESH_MAGIC, 4u)) return 0;
	memcpy(&space, blob + 4, 4u); memcpy(&galaxy, blob + 8, 4u);
	if (space > 1024u || galaxy > 256u) return 0;
	total = 12u + (size_t)(space + galaxy) * 3u * MENU_SKY_VERTEX_BYTES;
	return total <= bytes ? total : 0;
}

static int menu_sky_mesh_import(const uint8_t *blob, size_t bytes)
{
	uint32_t space, galaxy;
	size_t total = menu_sky_mesh_bytes(blob, bytes);
	uint8_t *owned;
	if (!total) return -1;
	owned = (uint8_t *)malloc(total);
	if (!owned) return -1;
	memcpy(owned, blob, total);
	memcpy(&space, owned + 4, 4u); memcpy(&galaxy, owned + 8, 4u);
	free(s_menu_sky_owner);
	s_menu_sky_owner = owned;
	s_menu_sky_space = owned + 12u;
	s_menu_sky_galaxy = owned + 12u + (size_t)space * 3u * MENU_SKY_VERTEX_BYTES;
	s_menu_sky_space_tris = space; s_menu_sky_galaxy_tris = galaxy;
	return 0;
}

static void menu_sky_mesh_clear(void)
{
	free(s_menu_sky_owner);
	s_menu_sky_owner = NULL; s_menu_sky_space = s_menu_sky_galaxy = NULL;
	s_menu_sky_space_tris = s_menu_sky_galaxy_tris = 0;
}

static unsigned menu_sky_triangle(const uint8_t *triangles, unsigned tri, float u_scale, float v_scale,
	menu_ring_vertex polygon[MENU_RING_CLIP_VERTICES])
{
	menu_ring_vertex source[3];
	for (unsigned j = 0; j < 3u; ++j) {
		float raw[5];
		memcpy(raw, triangles + ((size_t)tri * 3u + j) * MENU_SKY_VERTEX_BYTES, sizeof(raw));
		source[j] = menu_sky_to_camera(raw, raw[3] * u_scale, raw[4] * v_scale);
	}
	return menu_ring_clip(source, polygon);
}

/* One layer of the sky mesh. u_scale and v_scale are the shader's map scales; the polygon's whole tile offset is
 * removed before the texel conversion (as for the ring) so the GS's wrap does the tiling. `additive` adds the layer to
 * what is behind it (the stars and the galaxy); otherwise it replaces it (the nebula). */
static void menu_sky_layer(packet2_t *packet, const video_t *video, const uint8_t *triangles, unsigned count,
	unsigned page, unsigned psm, unsigned tw_log2, unsigned th_log2, unsigned tw, unsigned th,
	unsigned clut_words, float u_scale, float v_scale, int additive, unsigned shade)
{
	menu_ring_vertex polygon[MENU_RING_CLIP_VERTICES];
	unsigned tri, vertex_count = 0, j;
	if (!triangles || !count) return;
	for (tri = 0; tri < count; ++tri) {
		unsigned n = menu_sky_triangle(triangles, tri, u_scale, v_scale, polygon);
		if (n >= 3u) vertex_count += (n - 2u) * 3u;
	}
	if (!vertex_count) return;
	menu_texture_state_clut(packet, video, page, psm, tw_log2, th_log2, tw / 64u, clut_words, 0);
	menu_depth_state(packet, video, 1u, 1u);
	if (additive) {
		/* Cs + Cd: (Cs - 0) * FIX(1.0) + Cd */
		packet2_add_u64(packet, GIF_TAG(1, 0, 0, 0, GIFX_FLG_PACKED, 1));
		packet2_add_u64(packet, GIF_REGS_AD);
		packet2_add_u64(packet, GS_ALPHA(0, 2, 2, 1, 0x80)); packet2_add_u64(packet, GS_A_ALPHA_1);
	}
	packet2_add_u64(packet, GIF_TAG(vertex_count, 0, 1,
		GS_PRIM(GSX_PRIM_TRIANGLE, 1, 1, 0, additive ? 1 : 0, 0, 1, 0, 0), GIFX_FLG_PACKED, 3));
	packet2_add_u64(packet, 0x531);
	for (tri = 0; tri < count; ++tri) {
		unsigned n = menu_sky_triangle(triangles, tri, u_scale, v_scale, polygon);
		float base_u = 0.0f, base_v = 0.0f;
		if (n < 3u) continue;
		{
			float min_u = polygon[0].u, min_v = polygon[0].v;
			for (j = 1; j < n; ++j) {
				if (polygon[j].u < min_u) min_u = polygon[j].u;
				if (polygon[j].v < min_v) min_v = polygon[j].v;
			}
			base_u = floorf(min_u); base_v = floorf(min_v);
		}
		for (j = 1; j + 1 < n; ++j) {
			const menu_ring_vertex *v3[3] = { &polygon[0], &polygon[j], &polygon[j + 1u] };
			for (unsigned k = 0; k < 3u; ++k) {
				float u = (v3[k]->u - base_u) * (float)tw, v = (v3[k]->v - base_v) * (float)th;
				int x, y;
				menu_ring_project(*v3[k], &x, &y);
				if (u < 0.0f) u = 0.0f;
				if (v < 0.0f) v = 0.0f;
				if (u > 4095.0f) u = 4095.0f;
				if (v > 4095.0f) v = 4095.0f;
				menu_vertex_3d(packet, x, y, (int)(u * 16.0f), (int)(v * 16.0f), 0u, shade, 0x80u);
			}
		}
	}
}

/* The nebula bitmap is dim blue; the retail menu is nearly black between its stars, so it is drawn at about 0.6. */
#define MENU_NEBULA_SHADE 80u

/* The sky behind everything: nebula, then the stars, then the galaxy band. */
static void menu_sky_draw(packet2_t *packet, const video_t *video)
{
	menu_sky_layer(packet, video, s_menu_sky_space, s_menu_sky_space_tris, MENU_SPACE_PAGE, GS_PSMCT16S,
		7, 7, 128u, 128u, 0u, 1.0f, 1.0f, 0, MENU_NEBULA_SHADE);
	menu_sky_layer(packet, video, s_menu_sky_space, s_menu_sky_space_tris, MENU_STARS_PAGE, GS_PSMT8,
		8, 8, MENU_STARS_SIZE, MENU_STARS_SIZE, MENU_HD_CLUT(3), 16.0f, 10.0f, 1, 128u);
	menu_sky_layer(packet, video, s_menu_sky_galaxy, s_menu_sky_galaxy_tris, MENU_GALAXY_PAGE, GS_PSMT8,
		10, 7, MENU_GALAXY_W, MENU_GALAXY_H, MENU_HD_CLUT(4), 1.0f, 1.0f, 1, 128u);
	menu_depth_state(packet, video, 1u, 1u);
}

/* The big world (Threshold, bitmap 512x512), placed exactly as the retail menu has it. It is one flat quad of the
 * sky model (sky\sky_ui\sky_ui, shader sky_x10\shaders\threshold) in model space (the node's 80 degree turn is cancelled by its inverse bind matrix); the
 * sky is drawn at the camera (camera * 0.999 + v / 1024), so only its direction and size count: centre at azimuth
 * 27.9, elevation 11.6 degrees, about 59 x 54 degrees across. The corners are read from
 * the retail ui.map (tools/build_hcu_menu_assets.py write_sky_mesh reads the same model). Sky units are the model's
 * (1/1024). */
typedef struct { float corner[4][3]; float uv[4][2]; unsigned page, log2_size, size; } menu_sky_quad;
static menu_sky_quad s_menu_planet_quad;
static int s_menu_planet_quad_ready;

static void menu_planet_quad_build(void)
{
	static const float corners[4][3] = {
		{ 15909.2f, -3028.1f, -697.3f }, { 8624.6f, 7997.6f, -7881.6f },
		{ 11339.8f, 2553.3f, 12501.7f }, { 4055.1f, 13579.1f, 5317.4f } };
	/* The model's coordinates are the 1..2 range minus one. */
	static const float uv[4][2] = { { 0.005f, 0.002f }, { 0.995f, 0.002f }, { 0.004f, 0.993f }, { 0.995f, 0.995f } };
	memcpy(s_menu_planet_quad.corner, corners, sizeof(corners));
	memcpy(s_menu_planet_quad.uv, uv, sizeof(uv));
	s_menu_planet_quad.page = MENU_PLANET_PAGE; s_menu_planet_quad.log2_size = 9u;
	s_menu_planet_quad.size = MENU_PLANET_SIZE;
	s_menu_planet_quad_ready = 1;
}

/* The GS interpolates the texture coordinates linearly in screen space, so a big quad seen at an angle needs cutting
 * into cells or its two triangles disagree along their shared diagonal (a dotted seam across the planet). */
#define MENU_SKY_GRID 12u

static menu_ring_vertex menu_sky_grid_vertex(const menu_sky_quad *quad, unsigned gx, unsigned gy)
{
	float fx = (float)gx / (float)MENU_SKY_GRID, fy = (float)gy / (float)MENU_SKY_GRID, p[3];
	for (unsigned k = 0; k < 3u; ++k) {
		float top = quad->corner[0][k] + (quad->corner[1][k] - quad->corner[0][k]) * fx;
		float bottom = quad->corner[2][k] + (quad->corner[3][k] - quad->corner[2][k]) * fx;
		p[k] = top + (bottom - top) * fy;
	}
	return menu_sky_to_camera(p,
		quad->uv[0][0] + (quad->uv[1][0] - quad->uv[0][0]) * fx,
		quad->uv[0][1] + (quad->uv[2][1] - quad->uv[0][1]) * fy);
}

/* Cell (cx, cy)'s triangle t (0: upper left, 1: lower right), clipped to the view. */
static unsigned menu_sky_cell_polygon(const menu_sky_quad *quad, unsigned cx, unsigned cy, unsigned t,
	menu_ring_vertex polygon[MENU_RING_CLIP_VERTICES])
{
	menu_ring_vertex a = menu_sky_grid_vertex(quad, cx, cy), b = menu_sky_grid_vertex(quad, cx + 1u, cy);
	menu_ring_vertex c = menu_sky_grid_vertex(quad, cx, cy + 1u), d = menu_sky_grid_vertex(quad, cx + 1u, cy + 1u);
	menu_ring_vertex source[3];
	if (t == 0u) { source[0] = a; source[1] = b; source[2] = c; }
	else { source[0] = b; source[1] = d; source[2] = c; }
	return menu_ring_clip(source, polygon);
}

static void menu_sky_quad_draw(packet2_t *packet, const video_t *video, const menu_sky_quad *quad)
{
	menu_ring_vertex polygon[MENU_RING_CLIP_VERTICES];
	unsigned vertex_count = 0, cx, cy, t, j;
	for (cy = 0; cy < MENU_SKY_GRID; ++cy)
		for (cx = 0; cx < MENU_SKY_GRID; ++cx)
			for (t = 0; t < 2u; ++t) {
				unsigned n = menu_sky_cell_polygon(quad, cx, cy, t, polygon);
				if (n >= 3u) vertex_count += (n - 2u) * 3u;
			}
	if (!vertex_count) return;
	menu_texture_state_clut(packet, video, quad->page, GS_PSMT8, quad->log2_size, quad->log2_size,
		quad->size / 64u, MENU_HD_CLUT(2), 0);
	menu_depth_state(packet, video, 1u, 1u);  /* no depth write; it also resets TEST, so set the cutout after it */
	/* Palette index 0 is the empty space around the planet (alpha 0): skip it, and blend the limb by the palette's
	 * alpha. */
	packet2_add_u64(packet, GIF_TAG(1, 0, 0, 0, GIFX_FLG_PACKED, 1));
	packet2_add_u64(packet, GIF_REGS_AD);
	packet2_add_u64(packet, GS_TEST(1, 6, 0, 0, 0, 0, 1, 1)); packet2_add_u64(packet, GS_A_TEST_1);
	packet2_add_u64(packet, GIF_TAG(vertex_count, 0, 1,
		GS_PRIM(GSX_PRIM_TRIANGLE, 1, 1, 0, 1, 0, 1, 0, 0), GIFX_FLG_PACKED, 3));
	packet2_add_u64(packet, 0x531);
	for (cy = 0; cy < MENU_SKY_GRID; ++cy)
		for (cx = 0; cx < MENU_SKY_GRID; ++cx)
			for (t = 0; t < 2u; ++t) {
				unsigned n = menu_sky_cell_polygon(quad, cx, cy, t, polygon);
				for (j = 1; j + 1 < n; ++j) {
					const menu_ring_vertex *v3[3] = { &polygon[0], &polygon[j], &polygon[j + 1u] };
					for (unsigned k = 0; k < 3u; ++k) {
						int x, y;
						menu_ring_project(*v3[k], &x, &y);
						menu_vertex_3d(packet, x, y, (int)(v3[k]->u * (float)quad->size * 16.0f),
							(int)(v3[k]->v * (float)quad->size * 16.0f), 0u, 128u, 0x80u);
					}
				}
			}
	menu_depth_state(packet, video, 1u, 1u);
}

static void menu_planet(packet2_t *packet, const video_t *video, unsigned frame)
{
	(void)frame;
	if (!s_menu_camera_ready || !s_menu_camera.started) return;
	if (!s_menu_planet_quad_ready) menu_planet_quad_build();
	menu_sky_quad_draw(packet, video, &s_menu_planet_quad);
}

static unsigned menu_text_width(const char *text, unsigned scale)
{
	return (unsigned)strlen(text) * TEXT_CELL_W * scale;
}

static void menu_text_span(packet2_t *packet, const video_t *video, int x, int y,
	unsigned scale, unsigned r, unsigned g, unsigned b, unsigned a,
	const char *text, unsigned length)
{
	unsigned count = 0, i;
	if (!text || !length) return;
	for (i = 0; i < length; ++i) if (text[i] != ' ') ++count;
	if (!count) return;
	menu_texture_state(packet, video, MENU_FONT_PAGE, GS_PSMT8, 7, 6,
		TEXT_ATLAS_W / 64u, MENU_CLUT_PAGE, 0);
	packet2_add_u64(packet, GIF_TAG(count * 2u, 0, 1,
		GS_PRIM(GSX_PRIM_SPRITE, 0, 1, 0, 1, 0, 1, 0, 0), GIFX_FLG_PACKED, 3));
	packet2_add_u64(packet, 0x531);
	for (i = 0; i < length; ++i) {
		unsigned ch = (unsigned char)text[i], cell, u, v;
		if (ch >= 'a' && ch <= 'z') ch -= 32;
		if (ch == ' ') continue;
		if (ch < 32u || ch >= 128u) ch = '?';
		cell = ch - 32u; u = (cell % 16u) * 8u; v = (cell / 16u) * 8u;
		menu_vertex(packet, x + (int)(i * TEXT_CELL_W * scale), y, (int)u, (int)v, r, g, b, a);
		menu_vertex(packet, x + (int)((i * TEXT_CELL_W + TEXT_CELL_W) * scale),
			y + (int)(TEXT_CELL_H * scale), (int)(u + TEXT_CELL_W),
			(int)(v + TEXT_CELL_H), r, g, b, a);
	}
}

static void menu_text(packet2_t *packet, const video_t *video, int x, int y,
	unsigned scale, unsigned r, unsigned g, unsigned b, unsigned a, const char *text)
{
	menu_text_span(packet, video, x, y, scale, r, g, b, a, text, (unsigned)strlen(text));
}

static void menu_glyph(packet2_t *packet, const video_t *video, int x, int y,
	unsigned size, unsigned icon)
{
	int u;
	if (icon >= (unsigned)MENU_GLYPH_COUNT) return;
	u = (int)icon * (int)MENU_GLYPH_SRC;
	/* Nearest keeps the 1px transparent gutter from blending into the next cell.
	 * RGB5A1 stores transparency as a cleared alpha bit. TEXA must map that bit
	 * to alpha 0, and the test must discard it, or the GS paints a black square. */
	menu_texture_state(packet, video, MENU_GLYPH_PAGE, GS_PSMCT16S, 8, 4,
		MENU_GLYPH_W / 64u, 0, 1);
	packet2_add_u64(packet, GIF_TAG(2, 0, 0, 0, GIFX_FLG_PACKED, 1));
	packet2_add_u64(packet, GIF_REGS_AD);
	packet2_add_u64(packet, 0x80ull << 32); packet2_add_u64(packet, GS_A_TEXA);
	packet2_add_u64(packet, GS_TEST(1, 6, 0, 0, 0, 0, 1, 1)); packet2_add_u64(packet, GS_A_TEST_1);
	packet2_add_u64(packet, GIF_TAG(2, 0, 1,
		GS_PRIM(GSX_PRIM_SPRITE, 0, 1, 0, 1, 0, 1, 0, 0), GIFX_FLG_PACKED, 3));
	packet2_add_u64(packet, 0x531);
	menu_vertex(packet, x, y, u, 0, 128, 128, 128, 0x80);
	menu_vertex(packet, x + (int)size, y + (int)size,
		u + (int)MENU_GLYPH_SRC - 1, (int)MENU_GLYPH_SRC - 1, 128, 128, 128, 0x80);
}

static unsigned menu_prompt_width(const menu_prompt_piece *pieces, unsigned count,
	unsigned scale)
{
	unsigned i, width = 0;
	for (i = 0; i < count; ++i) {
		width += pieces[i].kind == MENU_PROMPT_ICON ? MENU_GLYPH_SRC * scale :
			pieces[i].length * TEXT_CELL_W * scale;
	}
	return width;
}

static void menu_prompt_pieces(packet2_t *packet, const video_t *video, int x, int y,
	unsigned scale, unsigned r, unsigned g, unsigned b, unsigned a,
	const menu_prompt_piece *pieces, unsigned count)
{
	unsigned i; int cursor = x;
	int icon_y = y + ((int)(TEXT_CELL_H * scale) - (int)(MENU_GLYPH_SRC * scale)) / 2;
	for (i = 0; i < count; ++i) {
		unsigned advance;
		if (pieces[i].kind == MENU_PROMPT_ICON) {
			menu_glyph(packet, video, cursor, icon_y, MENU_GLYPH_SRC * scale, pieces[i].icon);
			advance = MENU_GLYPH_SRC * scale;
		} else {
			menu_text_span(packet, video, cursor, y, scale, r, g, b, a,
				pieces[i].text, pieces[i].length);
			advance = pieces[i].length * TEXT_CELL_W * scale;
		}
		cursor += (int)advance;
	}
}

static void menu_text_center(packet2_t *packet, const video_t *video, int y,
	unsigned scale, unsigned r, unsigned g, unsigned b, unsigned a, const char *text)
{
	menu_text(packet, video, (VIDEO_WIDTH - (int)menu_text_width(text, scale)) / 2,
		y, scale, r, g, b, a, text);
}

static void menu_prompt_center(packet2_t *packet, const video_t *video, int y,
	unsigned scale, unsigned r, unsigned g, unsigned b, unsigned a, const char *text)
{
	menu_prompt_piece pieces[48]; unsigned count = 0, width;
	if (!text || menu_prompt_parse(text, pieces, 48, &count)) {
		menu_text_center(packet, video, y, scale, r, g, b, a, text ? text : "");
		return;
	}
	width = menu_prompt_width(pieces, count, scale);
	menu_prompt_pieces(packet, video, (VIDEO_WIDTH - (int)width) / 2, y,
		scale, r, g, b, a, pieces, count);
}

static void menu_space_background(packet2_t *packet, const video_t *video,
	unsigned frame)
{
	menu_camera_update(frame);
	if (s_menu_camera_ready && s_menu_camera.started && s_menu_sky_space) {
		menu_sky_draw(packet, video);
		return;
	}
	/* No sky mesh or camera path (an older package): the nebula bitmap alone, flat. */
	menu_image(packet, video, MENU_SPACE_PAGE, 7, 7, 2,
		0, 0, VIDEO_WIDTH, VIDEO_HEIGHT, 0, 0, 255, 255);
}

static void menu_page(packet2_t *packet, const video_t *video, const char *title, const char *footer)
{
	menu_flat_rect(packet, 14, 18, 498, 430, 0, 7, 22, 0x64); menu_frame(packet, 14, 18, 498, 430);
	menu_text(packet, video, 34, 34, 3, 225, 236, 248, 0x80, title);
	menu_flat_rect(packet, 32, 66, 480, 68, 84, 145, 220, 0x68);
	if (footer) menu_prompt_center(packet, video, 408, 1, 82, 128, 181, 0x72, footer);
}


static void menu_row(packet2_t *packet, const video_t *video, int x0, int x1,
	int y, int selected, const char *label, const char *value)
{
	/* A long value (KING OF THE HILL) drops to the small font rather than run into the label. */
	unsigned value_scale = 2;
	if (value && menu_text_width(label, 2) + menu_text_width(value, 2) + 40u > (unsigned)(x1 - x0)) value_scale = 1;
	if (selected) { menu_flat_rect(packet, x0, y, x1, y + 30, 27, 67, 116, 0x58); menu_frame(packet, x0, y, x1, y + 30); }
	menu_text(packet, video, x0 + 10, y + 7, 2, selected ? 231 : 126,
		selected ? 239 : 185, selected ? 248 : 236, 0x80, label);
	if (value) {
		int x = x1 - 10 - (int)menu_text_width(value, value_scale);
		menu_text(packet, video, x, y + (value_scale == 1 ? 11 : 7), value_scale, selected ? 255 : 143,
			selected ? 255 : 199, selected ? 255 : 239, 0x80, value);
	}
}

/* A track from x0 to x1 at y with a filled part and a knob at position/range (the video page's field of view). */


#define MENU_TEXTURE_SLOTS 14u
/* menu_load_textures fills these: 0 ring inner T8, 1 ring outer T8, 2 map atlas, 3 game type atlas, 4 logo, 5 buttons,
 * 6 planet T8, 7 glyphs, 8 space, 9 stars T8, 10 galaxy T8, 11 the five HD palettes, 12 retail multiplayer art (or
 * NULL). The package is the same sequence (tools/build_hcu_menu_assets.py), then the multiplayer art, the sky mesh,
 * the camera path and the ring mesh. */
static int menu_load_textures(const void *textures[MENU_TEXTURE_SLOTS], void **allocation)
{
#if defined(__mips__)
	static const size_t sizes[12] = {
		MENU_RING_INNER_BYTES, MENU_RING_OUTER_BYTES, MENU_MAP_ATLAS_BYTES, MENU_TYPE_ATLAS_BYTES,
		MENU_LOGO_BYTES, MENU_BUTTONS_BYTES, MENU_PLANET_BYTES, MENU_GLYPH_BYTES, MENU_SPACE_BYTES,
		MENU_STARS_BYTES, MENU_GALAXY_BYTES, MENU_HD_CLUTS_BYTES };
	size_t texture_bytes = 0, at, sky_bytes;
	unsigned long file_size = 0, read_size = 0;
	uint8_t *data;
	int file;
	unsigned i;
	for (i = 0; i < 12u; ++i) texture_bytes += sizes[i];
	hcu_boot_diag_note("tex open", 0, 0, 0);
	file = hcu_file_bridge_open("D:\\packages\\menu_textures.bin", &file_size);
	if (file < 0 || file_size < texture_bytes + 12u + MENU_CAMERA_BYTES + 8u) {
		if (file >= 0) hcu_file_bridge_close(file);
		return -1;
	}
	data = (uint8_t *)malloc((size_t)file_size);
	if (!data) { hcu_file_bridge_close(file); return -1; }
	hcu_boot_diag_note("tex read", (unsigned)file, (unsigned)file_size, 0);
	if (!hcu_file_bridge_read(file, data, (unsigned long)file_size, &read_size) ||
		read_size != file_size) {
		hcu_file_bridge_close(file); free(data); return -1;
	}
	hcu_file_bridge_close(file);
	at = 0;
	for (i = 0; i < 12u; ++i) { textures[i] = data + at; at += sizes[i]; }
	textures[12] = NULL;
	if (file_size >= at + MENU_MP_UI_BYTES && !memcmp(data + at, "HMUI", 4u)) {
		textures[12] = data + at;
		at += MENU_MP_UI_BYTES;
	}
	sky_bytes = menu_sky_mesh_bytes(data + at, (size_t)file_size - at);
	if (!sky_bytes || file_size < at + sky_bytes + MENU_CAMERA_BYTES + 8u) { free(data); return -1; }
	{
		const size_t path_at = at + sky_bytes;
		menu_camera_import(data + path_at, MENU_CAMERA_BYTES);
		if (menu_ring_mesh_import(data + path_at + MENU_CAMERA_BYTES,
			(size_t)file_size - path_at - MENU_CAMERA_BYTES, 1) ||
			menu_sky_mesh_import(data + at, sky_bytes)) {
			free(data); return -1;
		}
	}
	*allocation = data;
#else
	textures[0] = hcu_main_menu_ring_inner_t8;
	textures[1] = hcu_main_menu_ring_outer_t8;
	textures[2] = hcu_main_menu_map_atlas_rgb5a1;
	textures[3] = hcu_main_menu_gametype_atlas_rgb5a1;
	textures[4] = hcu_main_menu_logo_rgb5a1;
	textures[5] = hcu_main_menu_buttons_rgb5a1;
	textures[6] = hcu_main_menu_planet_t8;
	textures[7] = hcu_main_menu_glyphs_rgb5a1;
	textures[8] = hcu_main_menu_space_rgb5a1;
	textures[9] = hcu_main_menu_stars_t8;
	textures[10] = hcu_main_menu_galaxy_t8;
	textures[11] = hcu_main_menu_hd_cluts;
	textures[12] = hcu_main_menu_mp_ui_bin;
	menu_camera_import(hcu_main_menu_camera_bin, MENU_CAMERA_BYTES);
	if (menu_ring_mesh_import(hcu_main_menu_ring_mesh_bin,
		(size_t)(hcu_main_menu_ring_mesh_end - hcu_main_menu_ring_mesh_bin), 0) ||
		menu_sky_mesh_import(hcu_main_menu_sky_mesh_bin,
			(size_t)(hcu_main_menu_sky_mesh_end - hcu_main_menu_sky_mesh_bin))) return -1;
	*allocation = NULL;
#endif
	return 0;
}

static int menu_upload_assets(video_t *video, void *dma_storage, size_t dma_bytes,
	uint8_t *font, uint32_t *clut, const void *textures[MENU_TEXTURE_SLOTS])
{
	chain_t chain;
	const uint32_t hd_clut_block = (video->tex_base + MENU_HD_CLUT_PAGE * MENU_PAGE_WORDS) / 64u;
	if (dma_bytes < 512u * 16u) return -1;
	if ((uint64_t)video->tex_base +
		(uint64_t)MENU_TEXTURE_PAGES * MENU_PAGE_WORDS > VIDEO_VRAM_WORDS)
		return -1;
	text_build_atlas(font); text_build_clut(clut);
	SyncDCache((void *)textures[0], (uint8_t *)textures[0] + MENU_RING_INNER_BYTES);
	SyncDCache((void *)textures[1], (uint8_t *)textures[1] + MENU_RING_OUTER_BYTES);
	SyncDCache((void *)textures[6], (uint8_t *)textures[6] + MENU_PLANET_BYTES);
	SyncDCache((void *)textures[7], (uint8_t *)textures[7] + MENU_GLYPH_BYTES);
	SyncDCache((void *)textures[8], (uint8_t *)textures[8] + MENU_SPACE_BYTES);
	SyncDCache((void *)textures[9], (uint8_t *)textures[9] + MENU_STARS_BYTES);
	SyncDCache((void *)textures[10], (uint8_t *)textures[10] + MENU_GALAXY_BYTES);
	SyncDCache((void *)textures[11], (uint8_t *)textures[11] + MENU_HD_CLUTS_BYTES);
	SyncDCache(font, font + MENU_FONT_BYTES); SyncDCache(clut, (uint8_t *)clut + MENU_CLUT_BYTES);
	chain_init(&chain, dma_storage, 512u);
	if (gs_upload(&chain, textures[0], MENU_RING_INNER_BYTES,
		(video->tex_base + MENU_RING_INNER_PAGE * MENU_PAGE_WORDS) / 64u,
		MENU_RING_INNER_W / 64u, GS_PSMT8, MENU_RING_INNER_W, MENU_RING_INNER_H) ||
		gs_upload(&chain, textures[1], MENU_RING_OUTER_BYTES,
		(video->tex_base + MENU_RING_OUTER_PAGE * MENU_PAGE_WORDS) / 64u,
		MENU_RING_OUTER_W / 64u, GS_PSMT8, MENU_RING_OUTER_W, MENU_RING_OUTER_H) ||
		gs_upload(&chain, textures[6], MENU_PLANET_BYTES,
			(video->tex_base + MENU_PLANET_PAGE * MENU_PAGE_WORDS) / 64u,
			MENU_PLANET_SIZE / 64u, GS_PSMT8, MENU_PLANET_SIZE, MENU_PLANET_SIZE) ||
		gs_upload(&chain, textures[7], MENU_GLYPH_BYTES,
			(video->tex_base + MENU_GLYPH_PAGE * MENU_PAGE_WORDS) / 64u,
			MENU_GLYPH_W / 64u, GS_PSMCT16S, MENU_GLYPH_W, MENU_GLYPH_H) ||
		gs_upload(&chain, textures[8], MENU_SPACE_BYTES,
			(video->tex_base + MENU_SPACE_PAGE * MENU_PAGE_WORDS) / 64u,
			2u, GS_PSMCT16S, 128u, 128u) ||
		gs_upload(&chain, textures[9], MENU_STARS_BYTES,
			(video->tex_base + MENU_STARS_PAGE * MENU_PAGE_WORDS) / 64u,
			MENU_STARS_SIZE / 64u, GS_PSMT8, MENU_STARS_SIZE, MENU_STARS_SIZE) ||
		gs_upload(&chain, textures[10], MENU_GALAXY_BYTES,
			(video->tex_base + MENU_GALAXY_PAGE * MENU_PAGE_WORDS) / 64u,
			MENU_GALAXY_W / 64u, GS_PSMT8, MENU_GALAXY_W, MENU_GALAXY_H) ||
		gs_upload(&chain, font, MENU_FONT_BYTES,
		(video->tex_base + MENU_FONT_PAGE * MENU_PAGE_WORDS) / 64u,
		TEXT_ATLAS_W / 64u, GS_PSMT8, TEXT_ATLAS_W, TEXT_ATLAS_H) ||
		gs_upload(&chain, clut, MENU_CLUT_BYTES,
		(video->tex_base + MENU_CLUT_PAGE * MENU_PAGE_WORDS) / 64u,
		1u, GS_PSMCT32, 16u, 16u)) return -1;
	for (unsigned i = 0; i < 5u; ++i)
		if (gs_upload(&chain, (const uint8_t *)textures[11] + i * 1024u, 1024u,
			hd_clut_block + i * (MENU_HD_CLUT_WORDS / 64u), 1u, GS_PSMCT32, 16u, 16u)) return -1;
	chain_end(&chain, 0); SyncDCache(dma_storage, (uint8_t *)dma_storage + chain_qwords(&chain) * 16u);
	dma_channel_send_chain(DMA_CHANNEL_GIF, dma_storage, 0, 0, 0); dma_wait_fast();
	return chain.overflow ? -1 : 0;
}

static void menu_read_input(menu_input *input, menu_pad_event events[4],
	int *up, int *down, int *left, int *right, int *confirm, int *back, int *start)
{
	pad_sample pads[4]; unsigned p, direction = 0;
	*up = *down = *left = *right = *confirm = *back = *start = 0;
	(void)pad_poll_players(pads);
	for (p = 0; p < 4u; ++p) {
		unsigned edges = pads[p].buttons & ~input->previous[p];
		input->previous[p] = pads[p].buttons; events[p].sample = pads[p]; events[p].edges = edges;
		*up |= (edges & MENU_PAD_UP) != 0; *down |= (edges & MENU_PAD_DOWN) != 0;
		*left |= (edges & MENU_PAD_LEFT) != 0; *right |= (edges & MENU_PAD_RIGHT) != 0;
		*confirm |= (edges & PAD_BTN_CROSS) != 0; *back |= (edges & PAD_BTN_CIRCLE) != 0;
		*start |= (edges & PAD_BTN_START) != 0;
		if (!direction && pads[p].connected) {
			if (pads[p].ly < MENU_DEAD_LOW) direction = 1; else if (pads[p].ly > MENU_DEAD_HIGH) direction = 2;
			else if (pads[p].lx < MENU_DEAD_LOW) direction = 3; else if (pads[p].lx > MENU_DEAD_HIGH) direction = 4;
		}
	}
	if (!direction) { input->repeat_direction = 0; input->repeat_frames = 0; }
	else if (direction != input->repeat_direction) {
		input->repeat_direction = direction; input->repeat_frames = 18;
		*up |= direction == 1; *down |= direction == 2; *left |= direction == 3; *right |= direction == 4;
	} else if (input->repeat_frames && --input->repeat_frames == 0) {
		input->repeat_frames = 6;
		*up |= direction == 1; *down |= direction == 2; *left |= direction == 3; *right |= direction == 4;
	}
}

/* A pad that is pulled out leaves its panel (a guest has no pad of its own). */
static void menu_drop_unplugged(hcu_main_menu_state *state, const menu_pad_event events[4])
{
	unsigned p;
	for (p = 0; p < 4u; ++p) {
		const unsigned bit = 1u << p;
		if (events[p].sample.connected || !(state->joined_mask & bit) || (state->guest_mask & bit)) continue;
		state->joined_mask &= (uint8_t)~bit; state->selected_mask &= (uint8_t)~bit;
		state->player_count = (uint8_t)menu_port_count(state);
	}
}

/* Feeds each controller's presses to the join page (one panel per port: join, then pick a profile) and returns the
 * HCU_JOIN_* flags of everything that happened. */
static unsigned menu_join_pads(hcu_main_menu_state *state, const menu_pad_event events[4])
{
	unsigned p, used = 0;
	menu_drop_unplugged(state, events);
	for (p = 0; p < 4u; ++p) {
		const int joined = (state->joined_mask >> p) & 1u;
		unsigned edges = events[p].edges, ev = 0;
		if (!events[p].sample.connected) continue;
		if (edges & MENU_PAD_LEFT) ev |= HCU_JOIN_LEFT;
		if (edges & MENU_PAD_RIGHT) ev |= HCU_JOIN_RIGHT;
		/* Cross or Start joins; once joined, only Cross selects (Start then continues the whole group). */
		if (edges & (joined ? PAD_BTN_CROSS : (PAD_BTN_CROSS | PAD_BTN_START))) ev |= HCU_JOIN_CONFIRM;
		if (edges & PAD_BTN_CIRCLE) ev |= HCU_JOIN_BACK;
		if (ev) used |= hcu_main_menu_join_event(state, p, ev);
	}
	return used;
}

/* The front-end package stays on disc (7 MB, far more than the menu's heap); the layer reads from it through this. */
static int menu_frontend_read(void *user, uint32_t offset, void *dst, uint32_t bytes)
{
#if defined(__mips__)
	const int token = *(const int *)user;
	unsigned long got = 0;
	if (hcu_file_bridge_seek(token, (long)offset, 0) < 0) return -1;
	return hcu_file_bridge_read(token, dst, bytes, &got) && got == bytes ? 0 : -1;
#else
	(void)user; (void)offset; (void)dst; (void)bytes;
	return -1;
#endif
}

/* Opens D:\packages\menu_frontend.bin; returns its descriptor token (or -1) and size. */
static int menu_open_frontend(unsigned long *size)
{
#if defined(__mips__)
	int file = hcu_file_bridge_open("D:\\packages\\menu_frontend.bin", size);
	if (file < 0 || !*size) {
		printf("HALO_PS2_FAIL menu-ui package open rc=%d size=%lu\n", file, *size);
		if (file >= 0) hcu_file_bridge_close(file);
		return -1;
	}
	return file;
#else
	*size = 0;
	return -1;
#endif
}

static void menu_ui_vram(hcu_menu_ui_vram *vram)
{
	vram->font_page = MENU_UI_FONT_PAGE; vram->font_pages = MENU_UI_FONT_PAGES;
	vram->font_clut_page = MENU_UI_FONT_CLUT_PAGE; vram->button_page = MENU_GLYPH_PAGE;
	vram->clut_page = MENU_UI_CLUT_PAGE; vram->clut_slots = MENU_UI_CLUT_SLOTS;
	vram->pool_page = MENU_UI_POOL_PAGE; vram->pool_pages = MENU_UI_POOL_PAGES;
}

#if defined(__mips__)
/* Queues one of the three loop recordings (stream pieces 1..3) at random, none twice before the others have played
 * and never the one that just played. `played` is a mask of the loops heard, `last` the loop picked last (3: none). */
static int menu_theme_queue_loop(unsigned *seed, unsigned *played, unsigned *last)
{
	unsigned free_mask, pick, tries;
	if (*played == 7u) *played = *last < 3u ? 1u << *last : 0u;
	free_mask = ~*played & 7u;
	*seed = *seed * 1664525u + 1013904223u;
	pick = (*seed >> 16) % 3u;
	for (tries = 0; tries < 3u && !(free_mask & (1u << pick)); ++tries) pick = (pick + 1u) % 3u;
	if (hcu_spu_stream_queue(1u + pick) != 0) return -1;
	*played |= 1u << pick; *last = pick;
	return 0;
}
#endif

static void menu_online(packet2_t *packet, const video_t *video, const hcu_main_menu_state *state)
{
	char label[32], value[48];
	int count = hcu_online_menu_row_count();
	int selected = hcu_online_menu_selected();
	int first = selected > 5 ? selected - 5 : 0;
	int i;
	(void)state;
	menu_page(packet, video, hcu_online_menu_title(), "CROSS SELECT   SQUARE REFRESH   CIRCLE BACK");
	menu_text(packet, video, 40, 78, 1, 143, 199, 239, 0x80, hcu_online_menu_status());
	for (i = 0; i < 6 && first + i < count; ++i) {
		hcu_online_menu_row(first + i, label, sizeof label, value, sizeof value);
		menu_row(packet, video, 32, 470, 110 + i * 40, first + i == selected, label, value);
	}
}

enum hcu_main_menu_action hcu_main_menu_run(video_t *video,
	void *dma_storage, size_t dma_bytes, arena_t *scratch)
{
	hcu_main_menu_state state; menu_input input; menu_pad_event events[4]; packet2_t packet;
	enum hcu_main_menu_action action = HCU_MAIN_MENU_ACTION_NONE; size_t mark;
	uint8_t *font; uint32_t *clut; unsigned frame = 0;
	hcu_menu_pages pages; hcu_menu_ui_vram ui_vram; int frontend = -1; unsigned long frontend_size = 0; int pages_ok = 0;
#if defined(__mips__)
	/* Retail title1: the intro, then a loop recording picked at random each time the loop comes round (three of
	 * them, never one twice before the others have played). theme_phase 0: intro not started, 1: waiting for the
	 * next piece at theme_next_ms, 2: the old single loop (a bank without the other recordings). */
	int theme_phase = 0; unsigned theme_next_ms = 0, theme_played = 0, theme_last = 3u, theme_seed = 0;
	int theme_streamed = 0; /* the music plays from disc (hcu_spu_stream) at its retail rate */
	unsigned theme_stream_logged = 0;
	static const char *const theme_loops[3] = { "sound\\music\\title1\\loops", "sound\\music\\title1\\loops2",
		"sound\\music\\title1\\loops3" };
#endif
	const void *textures[MENU_TEXTURE_SLOTS]; void *texture_allocation = NULL;
	if (!video || !dma_storage || dma_bytes < MENU_PACKET_QW * 16u || !scratch)
		return HCU_MAIN_MENU_ACTION_MULTIPLAYER;
	hcu_boot_diag_note("menu enter", 0, 0, 0);
	mark = arena_mark(scratch);
	font = (uint8_t *)arena_alloc(scratch, MENU_FONT_BYTES, 64u);
	clut = (uint32_t *)arena_alloc(scratch, MENU_CLUT_BYTES, 64u);
	if (!font || !clut || menu_load_textures(textures, &texture_allocation)) {
#if defined(__mips__)
		hcu_loading_screen_end();
#endif
		free(texture_allocation);
		menu_ring_mesh_clear(); menu_sky_mesh_clear();
		arena_release(scratch, mark); printf("HALO_PS2_FAIL main-menu asset load\n"); return HCU_MAIN_MENU_ACTION_MULTIPLAYER;
	}
#if defined(__mips__)
	/* Finish the boot sweep while the loading image still owns its GS pages.
	 * Uploading the menu atlases first replaces those pages and makes the tail
	 * frames display atlas tiles instead of the loading screen. */
	hcu_loading_screen_end();
#endif
	hcu_boot_diag_note("menu upload", 0, 0, 0);
	if (menu_upload_assets(video, dma_storage, dma_bytes, font, clut, textures)) {
		free(texture_allocation);
		menu_ring_mesh_clear(); menu_sky_mesh_clear();
		arena_release(scratch, mark); printf("HALO_PS2_FAIL main-menu asset upload\n"); return HCU_MAIN_MENU_ACTION_MULTIPLAYER;
	}
	free(texture_allocation);
	menu_ui_vram(&ui_vram);
	frontend = menu_open_frontend(&frontend_size);
	pages_ok = frontend >= 0 && hcu_menu_pages_open(&pages, (uint32_t)frontend_size, menu_frontend_read, &frontend, &ui_vram,
		video, dma_storage, dma_bytes) == 0;
	if (!pages_ok) printf("HALO_PS2_FAIL menu-ui front-end package unusable (descriptor=%d bytes=%lu)\n", frontend,
		frontend_size);
	hcu_main_menu_state_init(&state);
	hcu_boot_diag_note("card load", 0, 0, 0);
	menu_storage_load(&state);
	video_set_render_profile(video, state.resolution);
	s_selected_render_profile = state.resolution; s_selected_fov = state.fov;
	s_menu_widescreen = state.widescreen != 0;
	if (state.widescreen)
		printf("HALO_PS2_LOCAL fov-default degrees=%u widescreen=anamorphic\n", (unsigned)state.fov);
	hcu_boot_diag_note("menu SPU", 0, 0, 0);
	{
		int spu_result = hcu_spu_init();
		hcu_boot_diag_note("menu SPU ret", (unsigned)spu_result, 0, 0);
		if (spu_result == 0) {
			spu_result = hcu_spu_load_bank("D:\\packages\\menu_audio.hsb");
			hcu_boot_diag_note("menu bank ret", (unsigned)spu_result, 0, 0);
			if (spu_result == 0) {
				int stream_result = hcu_spu_stream_open_path("D:\\packages\\menu_music.hms");
				hcu_boot_diag_note("menu music ret", (unsigned)stream_result, 0, 0);
			}
		}
	}
	if (s_kept_ready) { memcpy(state.profiles, s_kept_profiles, sizeof(s_kept_profiles)); memcpy(state.saved_variants, s_kept_variants, sizeof(s_kept_variants)); memcpy(state.gt.names, s_kept_gtnames, sizeof(s_kept_gtnames)); }
	memset(&input, 0, sizeof(input)); memset(events, 0, sizeof(events)); memset(&packet, 0, sizeof(packet));
	packet.max_qwords_count = MENU_PACKET_QW; packet.type = P2_TYPE_NORMAL; packet.mode = P2_MODE_NORMAL;
	packet.base = packet.next = (qword_t *)dma_storage;
	s_menu_clock_start = GetTimerSystemTime();
	s_menu_camera.started = 0;
	printf("HALO_PS2_LOCAL main-menu-ready items=%u texture=%ux%u maps=%u profiles=%u\n",
		(unsigned)HCU_MAIN_MENU_ITEM_COUNT, MENU_RING_OUTER_W, MENU_RING_OUTER_H,
		(unsigned)HCU_MAIN_MENU_MAP_COUNT, (unsigned)HCU_MAIN_MENU_PROFILE_COUNT);
#if defined(__mips__)
	/* Retail title1: the intro, then a loop recording picked at random each time the loop comes round. From disc when
	 * the stream file is there (all four recordings at 44.1 kHz stereo), else from the resident bank. */
	if (hcu_spu_stream_ready()) {
		theme_seed = (unsigned)GetTimerSystemTime() | 1u;
		if (hcu_spu_stream_queue(0) == 0 && menu_theme_queue_loop(&theme_seed, &theme_played, &theme_last) == 0 &&
			hcu_spu_stream_start(hcu_spu_volume_for(1.0f, 1.0f)) == 0) {
			theme_streamed = 1;
			printf("HALO_PS2_LOCAL menu-music stream start pieces=%u\n", (unsigned)hcu_spu_stream_piece_count());
		} else {
			printf("HALO_PS2_LOCAL menu-music stream start failed, resident music\n");
		}
	}
	if (!theme_streamed)
		menu_sound("sound\\music\\title1\\in", HCU_SOUND_EVENT_IMPULSE, 0);
#endif
	while (action == HCU_MAIN_MENU_ACTION_NONE) {
		int up, down, left, right, confirm, back, start, retail;
		unsigned connected = 0, pad;
		unsigned previous_page = state.page;
		/* Keep the selected 3D profile attached to the shared renderer state so it takes
		 * effect on the first gameplay frame after the menu exits. */
		video_set_render_profile(video, state.resolution);
		s_selected_render_profile = state.resolution; s_selected_fov = state.fov;
		if (frame == 0) printf("HALO_PS2_LOCAL main-menu-frame stage=input\n");
		menu_read_input(&input, events, &up, &down, &left, &right, &confirm, &back, &start);
		if (up || down || left || right || confirm || back || start)
			printf("HALO_PS2_LOCAL menu-nav page=%u row=%u item=%u up=%d down=%d left=%d right=%d confirm=%d back=%d\n",
				state.page, state.row, state.item, up, down, left, right, confirm, back);
		if (state.page == HCU_MAIN_MENU_PAGE_ONLINE)
			hcu_link_net_pump();
#if defined(__mips__)
		hcu_spu_tick(menu_elapsed_ms());
		/* The intro is 33.29 s; each next piece starts on the frame nearest the end of the one before (scheduled
		 * from the first start, so the frame rounding does not add up) and the port leaves no audible pause. */
		if (theme_streamed) {
			/* keep the next recording queued while the current one plays; the refills run from here */
			if (hcu_spu_stream_queued() < 1u) (void)menu_theme_queue_loop(&theme_seed, &theme_played, &theme_last);
			hcu_spu_stream_tick();
			theme_phase = 3;
			{
				hcu_spu_stream_stats stream_stats;
				hcu_spu_stream_get_stats(&stream_stats);
				if (stream_stats.refills >= theme_stream_logged + 16u) {
					theme_stream_logged = stream_stats.refills;
					printf("HALO_PS2_LOCAL menu-music stream refills=%u underruns=%u read_fails=%u pieces=%u at=%ums\n",
						(unsigned)stream_stats.refills, (unsigned)stream_stats.underruns,
						(unsigned)stream_stats.read_fails, (unsigned)stream_stats.pieces_started, menu_elapsed_ms());
				}
			}
		}
		if (!theme_phase) {
			unsigned intro = hcu_spu_sound_length_ms(hcu_spu_name_hash("sound\\music\\title1\\in"));
			theme_next_ms = intro ? intro : 33290u;
			theme_seed = (unsigned)GetTimerSystemTime() | 1u;
			theme_phase = 1;
		}
		if (theme_phase == 1 && menu_elapsed_ms() + 20u >= theme_next_ms) {
			unsigned pick, length = 0, free_mask, tries;
			if (theme_played == 7u) theme_played = theme_last < 3u ? 1u << theme_last : 0u;
			free_mask = ~theme_played & 7u;
			theme_seed = theme_seed * 1664525u + 1013904223u;
			pick = (theme_seed >> 16) % 3u;
			for (tries = 0; tries < 3u && !(free_mask & (1u << pick)); ++tries) pick = (pick + 1u) % 3u;
			length = hcu_spu_sound_length_ms(hcu_spu_name_hash(theme_loops[pick]));
			if (length) {
				menu_sound(theme_loops[pick], HCU_SOUND_EVENT_IMPULSE, frame);
				theme_played |= 1u << pick; theme_last = pick; theme_next_ms += length;
			} else {
				menu_sound(theme_loops[0], HCU_SOUND_EVENT_LOOPING_START, frame);
				theme_phase = 2;
			}
		}
		if (confirm || start)
			menu_sound("sound\\sfx\\ui\\forward", HCU_SOUND_EVENT_IMPULSE, frame);
		else if (back)
			menu_sound("sound\\sfx\\ui\\back", HCU_SOUND_EVENT_IMPULSE, frame);
		else if (up || down || left || right)
			menu_sound("sound\\sfx\\ui\\cursor", HCU_SOUND_EVENT_IMPULSE, frame);
#endif
		if (hcu_menu_settings_handles(state.page)) {
			/* the settings flow takes Square, Triangle, R1 and the keyboard's keys beside the merged arguments */
			unsigned mask = 0, port;
			for (port = 0; port < 4u; ++port) {
				const unsigned edges = events[port].edges;
				mask |= ((edges & PAD_BTN_CROSS) ? HCU_SET_CROSS : 0u) | ((edges & PAD_BTN_CIRCLE) ? HCU_SET_CIRCLE : 0u) |
					((edges & PAD_BTN_SQUARE) ? HCU_SET_SQUARE : 0u) | ((edges & PAD_BTN_TRIANGLE) ? HCU_SET_TRIANGLE : 0u) |
					((edges & PAD_BTN_START) ? HCU_SET_START : 0u) | ((edges & PAD_BTN_R1) ? HCU_SET_R1 : 0u);
			}
			hcu_menu_settings_buttons(&state, mask);
		}
#if defined(__mips__)
		hcu_menu_settings_tick(&state, menu_elapsed_ms());
#endif
		if (state.page == HCU_MAIN_MENU_PAGE_CONNECT) {
			const unsigned used = menu_join_pads(&state, events);
#ifdef HCU_MENU_TEST_GUESTS
			/* Test builds only: one pad fills the other slots with guests (Up adds one, Down removes the last). */
			if (up && state.player_count < 4u) {
				unsigned p;
				for (p = 0; p < 4u; ++p) {
					if ((state.joined_mask >> p) & 1u) continue;
					state.joined_mask |= (uint8_t)(1u << p); state.guest_mask |= (uint8_t)(1u << p);
					state.selected_mask |= (uint8_t)(1u << p);
					state.player_count = (uint8_t)menu_port_count(&state);
					break;
				}
			} else if (down) {
				unsigned p;
				for (p = 4u; p-- > 0u; ) {
					if (!((state.guest_mask >> p) & 1u)) continue;
					state.joined_mask &= (uint8_t)~(1u << p); state.guest_mask &= (uint8_t)~(1u << p);
					state.selected_mask &= (uint8_t)~(1u << p);
					state.player_count = (uint8_t)menu_port_count(&state);
					break;
				}
			}
#endif
			if (start && !(used & HCU_JOIN_USED)) (void)hcu_main_menu_join_continue(&state);
			if (state.page == HCU_MAIN_MENU_PAGE_CONNECT && back && !used && !state.joined_mask) {
				state.page = HCU_MAIN_MENU_PAGE_TYPE;
				state.row = state.link_flow ? HCU_MAIN_MENU_TYPE_ONLINE : HCU_MAIN_MENU_TYPE_SPLIT_SCREEN;
			}
		} else if (state.page == HCU_MAIN_MENU_PAGE_LOBBY) {
			unsigned p;
			menu_drop_unplugged(&state, events);
			for (p = 0; p < 4u; ++p) {
				if (!events[p].sample.connected || !((state.joined_mask >> p) & 1u)) continue;
				if (events[p].edges & MENU_PAD_LEFT) hcu_main_menu_pregame_team(&state, p, -1);
				if (events[p].edges & MENU_PAD_RIGHT) hcu_main_menu_pregame_team(&state, p, 1);
			}
			if (!state.player_count) { state.page = HCU_MAIN_MENU_PAGE_CONNECT; state.row = 0; }
			else action = hcu_main_menu_step(&state, up, down, 0, 0, confirm || start, back);
		} else if (hcu_menu_gt_handles(state.page)) {
			/* EDIT GAMETYPES: A is Cross, B Circle, X Square (delete), Y Triangle (create); Start also accepts. */
			hcu_gt_input gt_in;
			unsigned gp, gt_edges = 0;
			for (gp = 0; gp < 4u; ++gp) gt_edges |= events[gp].edges;
			memset(&gt_in, 0, sizeof(gt_in));
			gt_in.up = up; gt_in.down = down; gt_in.left = left; gt_in.right = right;
			gt_in.cross = confirm; gt_in.start = start; gt_in.circle = back;
			gt_in.square = (gt_edges & PAD_BTN_SQUARE) != 0; gt_in.triangle = (gt_edges & PAD_BTN_TRIANGLE) != 0;
			gt_in.now_ms = menu_elapsed_ms();
			action = hcu_menu_gt_step(&state, &gt_in);
		} else action = hcu_main_menu_step(&state, up, down, left, right,
			confirm || start, back);
		if (state.gt.dirty) {
			/* a game type was saved or deleted: its profile record and the names file go to the card */
			const unsigned owner = state.port_profile[0] % HCU_MAIN_MENU_PROFILE_COUNT;
			state.gt.dirty = 0;
			state.profile_present_mask |= (uint32_t)(1u << owner);
			menu_storage_save_profile(&state, owner);
			menu_storage_save_gt_names(&state);
		}
		/* Keep this captured value current even when the user changes settings and
		 * starts a game before the next menu frame. */
		s_selected_render_profile = state.resolution; s_selected_fov = state.fov;
		video_set_render_profile(video, state.resolution);
		if (state.page == HCU_MAIN_MENU_PAGE_ONLINE && (events[0].edges & PAD_BTN_SQUARE))
			hcu_online_menu_refresh(&state);
		{
			/* what the settings flow wants on the card: profiles (SAVE CHANGES), deleted profiles, SYSTEM.DAT (leaving
			 * VIDEO & AUDIO). A profile write never touches SYSTEM.DAT and the other way round. */
			hcu_menu_settings_io io;
			unsigned slot;
			hcu_menu_settings_take_io(&state, &io);
			for (slot = 0; slot < HCU_MAIN_MENU_PROFILE_COUNT; ++slot) {
				if (io.delete_profiles & (1u << slot)) menu_storage_delete_profile(slot);
				if (io.save_profiles & (1u << slot)) menu_storage_save_profile(&state, slot);
			}
			if (io.save_system) printf("HALO_PS2_LOCAL system-settings-save result=%d\n", menu_storage_save_system(&state));
		}
		if (action == HCU_MAIN_MENU_ACTION_SAVE_SETTINGS) {
			int saved = menu_storage_save(&state);
			printf("HALO_PS2_LOCAL settings-save result=%d\n", saved);
			action = HCU_MAIN_MENU_ACTION_NONE;
		}
		memcpy(s_kept_profiles, state.profiles, sizeof(s_kept_profiles));
		memcpy(s_kept_variants, state.saved_variants, sizeof(s_kept_variants)); s_kept_ready = 1;
		memcpy(s_kept_gtnames, state.gt.names, sizeof(s_kept_gtnames));
		if (state.page != previous_page && state.widescreen &&
			previous_page == HCU_MAIN_MENU_PAGE_VIDEO_SETTINGS)
			printf("HALO_PS2_LOCAL fov-default degrees=%u widescreen=anamorphic\n", (unsigned)state.fov);
		s_menu_widescreen = state.widescreen != 0;
		for (pad = 0; pad < 4u; ++pad) connected |= events[pad].sample.connected ? 1u << pad : 0u;
		/* Frames are uploaded through the packet's own DMA storage, so this comes before the frame is built. */
		retail = pages_ok && hcu_menu_pages_prepare(&pages, &state, connected, video, dma_storage, dma_bytes);
		packet2_reset(&packet, 0); video_add_setup_env(video, &packet);
		if (frame == 0) printf("HALO_PS2_LOCAL main-menu-frame stage=setup\n");
		{ static const u8 top[3] = {2,5,14}, horizon[3] = {5,10,23}; video_add_sky(video, &packet, top, horizon, 310); }
		menu_flat_state(&packet, video);
		/* Leave enough space in the fixed DMA packet for options and profiles. */
		menu_space_background(&packet, video, frame);
		menu_planet(&packet, video, frame);
		menu_ring(&packet, video, frame);
		if (retail) hcu_menu_pages_draw(&pages, &state, connected, &packet, video);
		else switch (state.page) {
		/* the retail pages: a missing or failed front-end package leaves the background alone */
		case HCU_MAIN_MENU_PAGE_TITLE: case HCU_MAIN_MENU_PAGE_CONNECT: case HCU_MAIN_MENU_PAGE_TYPE:
		case HCU_MAIN_MENU_PAGE_MAP_SELECT: case HCU_MAIN_MENU_PAGE_GAMETYPE_SELECT: case HCU_MAIN_MENU_PAGE_LOBBY: break;
		case HCU_MAIN_MENU_PAGE_ONLINE: menu_online(&packet, video, &state); break;
		default: break; /* the settings pages are drawn from the front-end package only */
		}
		if ((size_t)(packet.next - packet.base) >= MENU_PACKET_QW - 16u) {
			printf("HALO_PS2_FAIL main-menu packet full qwords=%u\n", (unsigned)(packet.next - packet.base));
			break;
		}
		if (frame == 0) printf("HALO_PS2_LOCAL main-menu-frame stage=built qwords=%u\n",
			(unsigned)(packet.next - packet.base));
		packet2_update(&packet, draw_finish(packet.next));
		if ((size_t)(packet.next - packet.base) > MENU_PACKET_QW) {
			printf("HALO_PS2_FAIL main-menu packet overflow qwords=%u\n", (unsigned)(packet.next - packet.base));
			action = HCU_MAIN_MENU_ACTION_MULTIPLAYER;
		}
		dma_channel_send_packet2(&packet, DMA_CHANNEL_GIF, 1);
		if (frame == 0) printf("HALO_PS2_LOCAL main-menu-frame stage=sent\n");
		dma_wait_fast();
		if (frame == 0) printf("HALO_PS2_LOCAL main-menu-frame stage=dma-done\n");
		draw_wait_finish();
		if (frame == 0) printf("HALO_PS2_LOCAL main-menu-frame stage=finish\n");
#if defined(HALO_PS2_OPL_DIAG_TELEMETRY) && HALO_PS2_OPL_DIAG_TELEMETRY && defined(__mips__)
		hcu_opl_diag_telemetry_tick(menu_elapsed_ms());
#endif
		video_present(video); ++frame;
		if (frame == 1) {
			hcu_boot_diag_stage(HCU_BOOT_MENU, 0);
			printf("HALO_PS2_LOCAL main-menu-frame stage=presented\n");
		}
	}
#if defined(__mips__)
	if (theme_streamed) {
		hcu_spu_stream_stop();
		{
			hcu_spu_stream_stats stream_stats;
			hcu_spu_stream_get_stats(&stream_stats);
			printf("HALO_PS2_LOCAL menu-music stream stop refills=%u underruns=%u read_fails=%u pieces=%u\n",
				(unsigned)stream_stats.refills, (unsigned)stream_stats.underruns,
				(unsigned)stream_stats.read_fails, (unsigned)stream_stats.pieces_started);
		}
	}
	menu_sound("sound\\music\\title1\\in", HCU_SOUND_EVENT_STOP, frame);
	menu_sound(theme_loops[0], HCU_SOUND_EVENT_LOOPING_STOP, frame);
	menu_sound(theme_loops[0], HCU_SOUND_EVENT_STOP, frame);
	menu_sound(theme_loops[1], HCU_SOUND_EVENT_STOP, frame);
	menu_sound(theme_loops[2], HCU_SOUND_EVENT_STOP, frame);
#endif
	menu_storage_save(&state);
	if (action == HCU_MAIN_MENU_ACTION_MULTIPLAYER) {
		s_selected_session = state.session;
		s_selected_session.player_count = state.player_count;
		s_selected_session.widescreen = state.widescreen;
		hcu_main_menu_fill_players(&state, s_selected_players, &s_selected_player_count);
	}
	if (pages_ok) hcu_menu_pages_close(&pages);
#if defined(__mips__)
	if (frontend >= 0) hcu_file_bridge_close(frontend);
#endif
	menu_ring_mesh_clear(); menu_sky_mesh_clear();
	arena_release(scratch, mark);
	printf("HALO_PS2_LOCAL main-menu-selected item=%s map=%s game=%s players=%u frames=%u\n",
		action == HCU_MAIN_MENU_ACTION_FIREFIGHT ? "firefight" : "multiplayer",
		s_maps[state.session.map], s_game_types[state.session.variant.game_type], state.player_count, frame);
	return action;
}

#endif
