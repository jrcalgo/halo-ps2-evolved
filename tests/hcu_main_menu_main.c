#include <stdint.h>
#include <stdio.h>
#include <string.h>

#include "game/hcu_chain_players.h"
#include "stream/hcu_main_menu.h"
#include "stream/hcu_link.h"
#include "stream/hcu_menu_settings.h"
#include "stream/hcu_online_menu.h"

static int only_bloodgulch(unsigned map_index)
{
	return map_index == 9u;
}

static int append_str(uint8_t *dst, int cap, int at, const char *text)
{
	int n = hcu_link_put_string(dst + at, cap - at, text);
	return n < 0 ? -1 : at + n;
}

static int online_browser_joins_installed_map(void)
{
	hcu_main_menu_state state;
	uint8_t payload[128];
	uint8_t packet[256];
	int at, n, joined = 0;
	hcu_online_set_install_probe(only_bloodgulch);
	if (hcu_online_map_index("bloodgulch") != 9) return 80;
	if (hcu_online_map_index("BLOOD GULCH") != -1) return 81;
	if (hcu_online_map_index("ui") != -1) return 82;
	if (hcu_online_map_index("Bloodgulch") != 9) return 83;
	hcu_main_menu_state_init(&state);
	state.page = HCU_MAIN_MENU_PAGE_TYPE;
	state.row = HCU_MAIN_MENU_TYPE_ONLINE;
	/* System link opens the controller join (the profile pick) first; Cross joins, selects, then continues. */
	if (hcu_main_menu_step(&state, 0, 0, 0, 0, 1, 0) != HCU_MAIN_MENU_ACTION_NONE ||
		state.page != HCU_MAIN_MENU_PAGE_CONNECT || !state.link_flow) return 84;
	(void)hcu_main_menu_step(&state, 0, 0, 0, 0, 1, 0);
	(void)hcu_main_menu_step(&state, 0, 0, 0, 0, 1, 0);
	if (state.page != HCU_MAIN_MENU_PAGE_CONNECT || state.selected_mask != 1u) return 84;
	(void)hcu_main_menu_step(&state, 0, 0, 0, 0, 1, 0);
	if (state.page != HCU_MAIN_MENU_PAGE_ONLINE || state.player_count != 1u || state.joined_mask != 1u) return 84;
	payload[0] = 2;
	at = 1;
	payload[at++] = 0; payload[at++] = 0; payload[at++] = 0; payload[at++] = 7;
	payload[at++] = 2; payload[at++] = 16;
	at = append_str(payload, (int)sizeof payload, at, "MILENKO");
	at = append_str(payload, (int)sizeof payload, at, "bloodgulch");
	at = append_str(payload, (int)sizeof payload, at, "SLAYER");
	payload[at++] = 0; payload[at++] = 0; payload[at++] = 0; payload[at++] = 8;
	payload[at++] = 1; payload[at++] = 8;
	at = append_str(payload, (int)sizeof payload, at, "LOCKED");
	at = append_str(payload, (int)sizeof payload, at, "sidewinder");
	at = append_str(payload, (int)sizeof payload, at, "NOT ON CART");
	payload[at++] = HCU_LINK_KIND_CHUPA;
	payload[at++] = HCU_LINK_KIND_LAN;
	if (at < 0) return 85;
	if (hcu_link_ingest(HCU_LINK_WELCOME, (const uint8_t *)"\x02\x00", 2)) return 86;
	if (hcu_link_ingest(HCU_LINK_GAMES, payload, at)) return 87;
	/* the rows are the games (the LINK address is not a row): the first game is under the cursor */
	if (hcu_online_menu_row_count() != 2 || hcu_online_menu_selected() != 0) return 88;
	if (hcu_main_menu_step(&state, 0, 0, 0, 0, 1, 0) != HCU_MAIN_MENU_ACTION_NONE) return 89;
	while ((n = hcu_link_take_outbound(packet, (int)sizeof packet)) > 0) {
		int type = 0;
		if (hcu_link_decode(packet, n, &type, NULL, NULL, NULL) == 0 && type == HCU_LINK_JOIN)
			joined = 1;
	}
	if (!joined) return 90;
	if (hcu_main_menu_step(&state, 0, 1, 0, 0, 1, 0) != HCU_MAIN_MENU_ACTION_NONE) return 91;
	joined = 0;
	while ((n = hcu_link_take_outbound(packet, (int)sizeof packet)) > 0) {
		int type = 0;
		if (hcu_link_decode(packet, n, &type, NULL, NULL, NULL) == 0 && type == HCU_LINK_JOIN)
			joined = 1;
	}
	if (joined) return 92;
	{
		uint8_t load[64];
		int lat = append_str(load, (int)sizeof load, 0, "bloodgulch");
		lat = append_str(load, (int)sizeof load, lat, "slayer");
		load[lat++] = 0;
		load[lat++] = 0;
		hcu_link_ingest(HCU_LINK_LOAD, load, lat);
	}
	if (hcu_main_menu_step(&state, 0, 0, 0, 0, 0, 0) != HCU_MAIN_MENU_ACTION_NONE) return 93;
	if (!strstr(hcu_online_menu_status(), "ADMIT")) return 94;
	{
		uint8_t load[64];
		int lat = append_str(load, (int)sizeof load, 0, "bloodgulch");
		lat = append_str(load, (int)sizeof load, lat, "slayer");
		load[lat++] = 0;
		load[lat++] = 0;
		lat = append_str(load, (int)sizeof load, lat, "hcu1007");
		if (lat < 0) return 95;
		hcu_link_ingest(HCU_LINK_LOAD, load, lat);
	}
	if (hcu_main_menu_step(&state, 0, 0, 0, 0, 0, 0) != HCU_MAIN_MENU_ACTION_MULTIPLAYER) return 96;
	if (state.session.map != 9 || state.player_count != 1 ||
		state.session.variant.game_type != HCU_GAME_SLAYER ||
		state.session.variant.vehicle_set != 1 || !hcu_online_launch_pending() ||
		strcmp(hcu_online_launch_token(), "hcu1007") != 0) return 97;
	{
		uint8_t load[64];
		int lat = append_str(load, (int)sizeof load, 0, "bloodgulch");
		lat = append_str(load, (int)sizeof load, lat, "Classic CTF");
		load[lat++] = 1;
		load[lat++] = 0;
		lat = append_str(load, (int)sizeof load, lat, "hcu1007");
		if (lat < 0) return 98;
		load[lat++] = 1; /* admitted CTF engine */
		hcu_link_ingest(HCU_LINK_LOAD, load, lat);
	}
	if (hcu_main_menu_step(&state, 0, 0, 0, 0, 0, 0) != HCU_MAIN_MENU_ACTION_MULTIPLAYER) return 99;
	if (state.session.variant.game_type != HCU_GAME_CTF || !state.session.variant.teams) return 100;
	{
		uint8_t load[64];
		int lat = append_str(load, (int)sizeof load, 0, "bloodgulch");
		lat = append_str(load, (int)sizeof load, lat, "Moving Hill");
		load[lat++] = 1;
		load[lat++] = 0;
		lat = append_str(load, (int)sizeof load, lat, "hcu1007");
		if (lat < 0) return 101;
		load[lat++] = 4; /* admitted King engine */
		hcu_link_ingest(HCU_LINK_LOAD, load, lat);
	}
	if (hcu_main_menu_step(&state, 0, 0, 0, 0, 0, 0) != HCU_MAIN_MENU_ACTION_MULTIPLAYER) return 102;
	if (state.session.variant.game_type != HCU_GAME_KING || !state.session.variant.teams)
		return 103;
	return 0;
}

static uint32_t texture_hash(const uint16_t *pixels, unsigned count)
{
	uint32_t hash = 2166136261u;
	unsigned i;
	for (i = 0; i < count; ++i) {
		hash ^= pixels[i] & 0xffu; hash *= 16777619u;
		hash ^= pixels[i] >> 8; hash *= 16777619u;
	}
	return hash;
}

/* ---- the retail settings flow ---- */
static void press(hcu_main_menu_state *s, unsigned mask, int up, int down, int left, int right)
{
	hcu_menu_settings_buttons(s, mask);
	(void)hcu_main_menu_step(s, up, down, left, right, (mask & (HCU_SET_CROSS | HCU_SET_START)) != 0,
		(mask & HCU_SET_CIRCLE) != 0);
}
#define A(s) press((s), HCU_SET_CROSS, 0, 0, 0, 0)
#define B(s) press((s), HCU_SET_CIRCLE, 0, 0, 0, 0)
#define DIR(s, u, d, l, r) press((s), 0, (u), (d), (l), (r))

static unsigned enter_picker(hcu_main_menu_state *state)
{
	hcu_main_menu_state_init(state);
	state->item = HCU_MAIN_MENU_SETTINGS;
	A(state); /* TITLE: SETTINGS opens the profile picker */
	return state->page;
}

/* VIDEO & AUDIO is reached by R1 from the picker, shows its settings five rows at a time, keeps them only in the system
 * settings and never touches a profile; a profile edit never touches them. */
static int video_audio_independence(void)
{
	hcu_main_menu_state s;
	hcu_main_menu_profile before;
	uint8_t video_before[10], video_after[10];
	unsigned i;
	if (enter_picker(&s) != HCU_MAIN_MENU_PAGE_PROFILE_SELECT) return 190;
	s.profile_present_mask = 1u;
	s.profiles[0].invert_look = 1; s.profiles[0].look_sensitivity = 7; s.profiles[0].color = 11;
	before = s.profiles[0];
	press(&s, HCU_SET_R1, 0, 0, 0, 0);
	if (s.page != HCU_MAIN_MENU_PAGE_VIDEO_SETTINGS || s.row != 0u || s.settings.video_top != 0u) return 191;
	if (s.resolution != 3u || s.fov != 90u) return 192;
	DIR(&s, 0, 0, 0, 1);                      /* 3D RESOLUTION: wraps from HIGH DETAIL to STANDARD */
	if (s.resolution != 0u) return 193;
	for (i = 0; i < 9u; ++i) DIR(&s, 0, 1, 0, 0);
	if (s.row != 9u || s.settings.video_top != 5u) return 194; /* the window of five rows follows the focus */
	DIR(&s, 0, 0, 0, 1);
	if (s.fov != 95u) return 195;
	DIR(&s, 0, 0, 0, 1); DIR(&s, 0, 0, 0, 1);
	if (s.fov != 105u) return 196;
	for (i = 0; i < 12u; ++i) DIR(&s, 0, 0, 1, 0);
	if (s.fov != 60u) return 197;           /* clamped at both ends */
	s.fov = 90u;
	for (i = 0; i < 8u; ++i) DIR(&s, 0, 0, 0, 1);
	if (s.fov != 120u) return 198;
	DIR(&s, 0, 1, 0, 0);                    /* wraps to the first row and the window follows */
	if (s.row != 0u || s.settings.video_top != 0u) return 199;
	DIR(&s, 0, 1, 0, 0);
	DIR(&s, 0, 0, 0, 1);                    /* ANIMATIONS */
	if (!s.animation_rate) return 200;
	/* no video change touched a profile */
	if (memcmp(&s.profiles[0], &before, sizeof(before)) || s.profile_present_mask != 1u) return 201;
	if (s.settings.io_save_mask || s.settings.io_delete_mask) return 202;
	/* B returns to the picker and asks for the system settings to be saved, and only those */
	B(&s);
	if (s.page != HCU_MAIN_MENU_PAGE_PROFILE_SELECT) return 203;
	{
		hcu_menu_settings_io io;
		hcu_menu_settings_take_io(&s, &io);
		if (!io.save_system || io.save_profiles || io.delete_profiles) return 204;
	}
	/* a profile edit and save never changes the video settings */
	video_before[0] = s.resolution; video_before[1] = s.animation_rate; video_before[2] = s.particles;
	video_before[3] = s.view_model; video_before[4] = s.terrain_detail; video_before[5] = s.widescreen;
	video_before[6] = s.hud_inset; video_before[7] = s.fps_counter; video_before[8] = s.subtitles; video_before[9] = s.fov;
	A(&s);                                  /* edit profile 1 */
	DIR(&s, 0, 1, 0, 0); DIR(&s, 0, 1, 0, 0); A(&s);
	for (i = 0; i < 5u; ++i) { DIR(&s, 0, 0, 0, 1); DIR(&s, 0, 1, 0, 0); }
	A(&s);
	DIR(&s, 0, 1, 0, 0); DIR(&s, 0, 1, 0, 0); A(&s);
	DIR(&s, 0, 0, 0, 1); A(&s);
	DIR(&s, 0, 1, 0, 0); A(&s);              /* SAVE CHANGES */
	if (s.page != HCU_MAIN_MENU_PAGE_PROFILE_SAVING || memcmp(&s.profiles[0], &before, sizeof(before)) == 0) return 205;
	video_after[0] = s.resolution; video_after[1] = s.animation_rate; video_after[2] = s.particles;
	video_after[3] = s.view_model; video_after[4] = s.terrain_detail; video_after[5] = s.widescreen;
	video_after[6] = s.hud_inset; video_after[7] = s.fps_counter; video_after[8] = s.subtitles; video_after[9] = s.fov;
	if (memcmp(video_before, video_after, sizeof(video_before))) return 206;
	{
		hcu_menu_settings_io io;
		hcu_menu_settings_take_io(&s, &io);
		if (io.save_profiles != 1u || io.save_system) return 207;
	}
	return 0;
}

static void build_v4_record(uint8_t *rec, size_t *bytes, unsigned slot, const char *name, unsigned layout, unsigned armor,
	unsigned inverted, unsigned sensitivity, unsigned vibration)
{
	/* a hand-built version 4 record: header, the 18-byte old profile, 16 game types, 32 reserved */
	const size_t variant = sizeof(hcu_main_menu_variant);
	/* old records were sizeof() of a 4-byte aligned struct: two bytes of tail padding (644 bytes with 16 types) */
	const size_t total = (16u + 18u + HCU_MAIN_MENU_SAVED_VARIANT_COUNT * variant + 32u + 3u) & ~(size_t)3u;
	uint8_t *p = rec;
	uint32_t hash = 2166136261u;
	size_t i;
	memset(rec, 0, total);
	p[0] = 'H'; p[1] = 'P'; p[2] = 'R'; p[3] = '2'; /* 0x32525048 little endian */
	p[4] = 4; p[12] = (uint8_t)slot;
	strncpy((char *)rec + 16, name, 12);
	rec[16 + 13] = (uint8_t)layout; rec[16 + 14] = (uint8_t)armor; rec[16 + 15] = (uint8_t)inverted;
	rec[16 + 16] = (uint8_t)sensitivity; rec[16 + 17] = (uint8_t)vibration;
	rec[16 + 18 + 0] = 1; rec[16 + 18 + 1] = HCU_GAME_KING; /* saved game type 0: valid king of the hill */
	rec[16 + 18 + variant * 5 + 0] = 1; rec[16 + 18 + variant * 5 + 1] = HCU_GAME_ODDBALL;
	rec[16 + 18 + variant * 5 + variant - 1] = 3; /* its time_limit */
	for (i = 0; i < total; ++i) {
		uint8_t value = i >= 8u && i < 12u ? 0 : rec[i];
		hash ^= value; hash *= 16777619u;
	}
	rec[8] = (uint8_t)hash; rec[9] = (uint8_t)(hash >> 8); rec[10] = (uint8_t)(hash >> 16); rec[11] = (uint8_t)(hash >> 24);
	*bytes = total;
}

static int profile_model(void)
{
	uint8_t rec[HCU_MENU_PROFILE_RECORD_BYTES + 64u];
	size_t bytes;
	hcu_main_menu_profile profile;
	hcu_main_menu_variant variants[HCU_MAIN_MENU_SAVED_VARIANT_COUNT];
	/* version 4 -> 5: every old control layout maps to its retail presets, the armour colour to its retail colour */
	static const uint8_t buttons[5] = { 0, 0, 3, 4, 0 }, joysticks[5] = { 0, 1, 0, 0, 2 }, armor[8] = { 0, 2, 3, 6, 11, 8, 5, 7 };
	unsigned layout, color;
	for (layout = 0; layout < 5u; ++layout) {
		build_v4_record(rec, &bytes, 7, "OLD NAME", layout, 3, 1, 8, 0);
		if (hcu_menu_profile_record_decode(rec, bytes, 7, &profile, variants) != 4u) return 120;
		if (profile.button_preset != buttons[layout] || profile.joystick_preset != joysticks[layout]) return 121;
		if (strcmp(profile.name, "OLD NAME") || profile.color != 6u || !profile.invert_look ||
			profile.look_sensitivity != 8u || profile.vibration || profile.invert_flight || profile.auto_center) return 122;
	}
	for (color = 0; color < 8u; ++color) {
		build_v4_record(rec, &bytes, 0, "C", 0, color, 0, 5, 1);
		if (hcu_menu_profile_record_decode(rec, bytes, 0, &profile, variants) != 4u || profile.color != armor[color]) return 123;
	}
	build_v4_record(rec, &bytes, 2, "S", 0, 0, 0, 0, 1); /* sensitivity 0 and 99 are clamped to the retail default */
	if (hcu_menu_profile_record_decode(rec, bytes, 2, &profile, variants) != 4u || profile.look_sensitivity != 3u) return 124;
	build_v4_record(rec, &bytes, 2, "S", 0, 0, 0, 99, 1);
	if (hcu_menu_profile_record_decode(rec, bytes, 2, &profile, variants) != 4u || profile.look_sensitivity != 3u) return 125;
	/* the saved game types survive the migration, including the last byte */
	build_v4_record(rec, &bytes, 4, "G", 0, 0, 0, 5, 1);
	if (hcu_menu_profile_record_decode(rec, bytes, 4, &profile, variants) != 4u || !variants[0].valid ||
		variants[0].game_type != HCU_GAME_KING || !variants[5].valid || variants[5].game_type != HCU_GAME_ODDBALL ||
		variants[5].time_limit != 3u || variants[1].valid) return 126;
	/* a wrong slot, a damaged byte and a wrong size are refused */
	build_v4_record(rec, &bytes, 4, "G", 0, 0, 0, 5, 1);
	if (hcu_menu_profile_record_decode(rec, bytes, 5, &profile, variants)) return 127;
	rec[17] ^= 1u;
	if (hcu_menu_profile_record_decode(rec, bytes, 4, &profile, variants)) return 128;
	rec[17] ^= 1u;
	if (hcu_menu_profile_record_decode(rec, bytes - 1u, 4, &profile, variants)) return 129;
	/* version 5 round trip: every field */
	memset(&profile, 0, sizeof(profile));
	strcpy(profile.name, "Tester One");
	profile.color = 17; profile.button_preset = 4; profile.joystick_preset = 3; profile.look_sensitivity = 10;
	profile.invert_look = 1; profile.vibration = 0; profile.invert_flight = 1; profile.auto_center = 1;
	memset(variants, 0, sizeof(variants));
	variants[3].valid = 1; variants[3].game_type = HCU_GAME_RACE; variants[3].time_limit = 5;
	bytes = hcu_menu_profile_record_encode(rec, sizeof(rec), 11, &profile, variants);
	if (bytes != HCU_MENU_PROFILE_RECORD_BYTES) return 130;
	{
		hcu_main_menu_profile back;
		hcu_main_menu_variant back_variants[HCU_MAIN_MENU_SAVED_VARIANT_COUNT];
		if (hcu_menu_profile_record_decode(rec, bytes, 11, &back, back_variants) != 5u) return 131;
		if (memcmp(&back, &profile, sizeof(back)) || memcmp(back_variants, variants, sizeof(variants))) return 132;
	}
	if (hcu_menu_profile_record_encode(rec, bytes - 1u, 11, &profile, variants)) return 133;
	/* out of range fields of a version 5 record are clamped */
	profile.color = 40; profile.button_preset = 9; profile.joystick_preset = 9; profile.look_sensitivity = 0;
	bytes = hcu_menu_profile_record_encode(rec, sizeof(rec), 11, &profile, variants);
	if (hcu_menu_profile_record_decode(rec, bytes, 11, &profile, variants) != 5u || profile.color >= 18u ||
		profile.button_preset || profile.joystick_preset || profile.look_sensitivity != 3u) return 134;
	return 0;
}

static int settings_flow(void)
{
	hcu_main_menu_state s, other;
	hcu_menu_settings_io io;
	int slots[HCU_MAIN_MENU_PROFILE_COUNT + 1u];
	unsigned i;
	int r = profile_model();
	if (r) return r;
	/* SETTINGS opens the retail profile picker directly; there is no hub. */
	if (enter_picker(&s) != HCU_MAIN_MENU_PAGE_PROFILE_SELECT) return 140;
	/* No profile exists yet: the picker holds the single "create new" slot. */
	if (hcu_menu_settings_entries(&s, slots) != 1u || slots[0] != -1) return 141;
	B(&s);
	if (s.page != HCU_MAIN_MENU_PAGE_TITLE || s.item != HCU_MAIN_MENU_SETTINGS) return 142;
	A(&s);
	/* A on the create slot opens the editor on slot 1; B cancels without creating anything. */
	A(&s);
	if (s.page != HCU_MAIN_MENU_PAGE_PROFILE_EDIT || s.settings.edit_slot != 0u || !s.settings.creating) return 143;
	B(&s);
	if (s.page != HCU_MAIN_MENU_PAGE_PROFILE_SELECT || s.profile_present_mask) return 144;
	hcu_menu_settings_take_io(&s, &io);
	if (io.save_profiles || io.delete_profiles || io.save_system) return 145;
	/* Y creates a new profile from the picker too. */
	press(&s, HCU_SET_TRIANGLE, 0, 0, 0, 0);
	if (s.page != HCU_MAIN_MENU_PAGE_PROFILE_EDIT || !s.settings.creating) return 146;
	/* CHANGE NAME: the keyboard. Delete the default name, type a letter, accept with Start. */
	A(&s);
	if (s.page != HCU_MAIN_MENU_PAGE_PROFILE_NAME) return 147;
	for (i = 0; i < 12u; ++i) press(&s, HCU_SET_SQUARE, 0, 0, 0, 0);
	press(&s, HCU_SET_CROSS, 0, 0, 0, 0); /* the first key: A, capitalised on an empty name */
	DIR(&s, 0, 0, 0, 1);
	press(&s, HCU_SET_CROSS, 0, 0, 0, 0); /* b */
	press(&s, HCU_SET_START, 0, 0, 0, 0);
	if (s.page != HCU_MAIN_MENU_PAGE_PROFILE_EDIT || s.row != 0u || strcmp(s.settings.edit.name, "Ab")) return 148;
	/* a cancelled keyboard keeps the old name */
	A(&s);
	press(&s, HCU_SET_SQUARE, 0, 0, 0, 0); press(&s, HCU_SET_SQUARE, 0, 0, 0, 0); press(&s, HCU_SET_SQUARE, 0, 0, 0, 0);
	press(&s, HCU_SET_CIRCLE, 0, 0, 0, 0);
	if (s.page != HCU_MAIN_MENU_PAGE_PROFILE_EDIT || strcmp(s.settings.edit.name, "Ab")) return 149;
	/* CONTROLLER SETUP: two spinners; A accepts, B cancels the sub-screen only. */
	DIR(&s, 0, 1, 0, 0);
	A(&s);
	if (s.page != HCU_MAIN_MENU_PAGE_CONTROLLER_OPTIONS || s.row != 0u) return 150;
	DIR(&s, 0, 0, 0, 1);
	DIR(&s, 0, 1, 0, 0);
	DIR(&s, 0, 0, 1, 0); /* button preset DEFAULT, left wraps to GREEN THUMB */
	if (s.settings.edit.joystick_preset != 1u || s.settings.edit.button_preset != 4u) return 151;
	B(&s);
	if (s.page != HCU_MAIN_MENU_PAGE_PROFILE_EDIT || s.row != 1u || s.settings.edit.joystick_preset != 0u ||
		s.settings.edit.button_preset != 0u) return 152;
	A(&s);
	DIR(&s, 0, 0, 0, 1); DIR(&s, 0, 0, 0, 1); DIR(&s, 0, 0, 0, 1); DIR(&s, 0, 0, 0, 1);
	if (s.settings.edit.joystick_preset != 0u) return 153; /* four presets wrap round */
	DIR(&s, 0, 1, 0, 0);
	DIR(&s, 0, 0, 0, 1); DIR(&s, 0, 0, 0, 1); DIR(&s, 0, 0, 0, 1);
	A(&s);
	if (s.page != HCU_MAIN_MENU_PAGE_PROFILE_EDIT || s.settings.edit.button_preset != 3u) return 154;
	/* ADVANCED SETUP: five rows. */
	DIR(&s, 0, 1, 0, 0);
	A(&s);
	if (s.page != HCU_MAIN_MENU_PAGE_ADVANCED_CONTROLS) return 155;
	DIR(&s, 0, 0, 0, 1);                       /* INVERT THUMBSTICK: yes */
	DIR(&s, 0, 1, 0, 0);
	for (i = 0; i < 9u; ++i) DIR(&s, 0, 0, 0, 1); /* LOOK SENSITIVITY 3 -> 12: wraps 4..10, 1, 2 */
	DIR(&s, 0, 1, 0, 0);
	DIR(&s, 0, 0, 1, 0);                       /* CONTROLLER VIBRATION: off */
	DIR(&s, 0, 1, 0, 0);
	DIR(&s, 0, 0, 0, 1);                       /* INVERT FLIGHT CONTROL: yes */
	DIR(&s, 0, 1, 0, 0);
	DIR(&s, 0, 0, 0, 1);                       /* AUTO-CENTER: yes */
	DIR(&s, 0, 1, 0, 0);
	if (s.row != 0u) return 156;
	if (!s.settings.edit.invert_look || s.settings.edit.look_sensitivity != 2u || s.settings.edit.vibration ||
		!s.settings.edit.invert_flight || !s.settings.edit.auto_center) return 157;
	A(&s);
	if (s.page != HCU_MAIN_MENU_PAGE_PROFILE_EDIT || s.row != 2u) return 158;
	/* CHANGE COLOR: 18 colours, the spinner starts on the current one; A picks, B keeps. */
	DIR(&s, 0, 1, 0, 0);
	A(&s);
	if (s.page != HCU_MAIN_MENU_PAGE_COLOR_SELECT || s.row != s.settings.edit.color) return 159;
	DIR(&s, 0, 0, 1, 0);
	if (s.row != 17u) return 160;
	B(&s);
	if (s.page != HCU_MAIN_MENU_PAGE_PROFILE_EDIT || s.row != 3u) return 161;
	A(&s);
	DIR(&s, 0, 0, 0, 1); DIR(&s, 0, 0, 0, 1); DIR(&s, 0, 0, 0, 1);
	A(&s);
	if (s.settings.edit.color != 3u) return 162;
	/* nothing is in the slot until SAVE CHANGES */
	if (s.profile_present_mask || strcmp(s.profiles[0].name, "SPARTAN 1")) return 163;
	DIR(&s, 0, 1, 0, 0);
	if (s.row != 4u) return 164;
	A(&s);
	if (s.page != HCU_MAIN_MENU_PAGE_PROFILE_SAVING || s.profile_present_mask != 1u) return 165;
	if (strcmp(s.profiles[0].name, "Ab") || s.profiles[0].color != 3u || s.profiles[0].button_preset != 3u ||
		!s.profiles[0].invert_look || s.profiles[0].look_sensitivity != 2u || s.profiles[0].vibration ||
		!s.profiles[0].invert_flight || !s.profiles[0].auto_center) return 166;
	hcu_menu_settings_take_io(&s, &io);
	if (io.save_profiles != 1u || io.delete_profiles || io.save_system) return 167;
	/* the saving splash closes on its own about three seconds after its first tick */
	hcu_menu_settings_tick(&s, 1000u);
	hcu_menu_settings_tick(&s, 3999u);
	if (s.page != HCU_MAIN_MENU_PAGE_PROFILE_SAVING) return 168;
	hcu_menu_settings_tick(&s, 4000u);
	if (s.page != HCU_MAIN_MENU_PAGE_PROFILE_SELECT || s.row != 0u) return 169;
	if (hcu_menu_settings_entries(&s, slots) != 2u || slots[0] != 0 || slots[1] != -1) return 170;
	/* the picker spins over the profiles and the create slot */
	DIR(&s, 0, 0, 0, 1);
	if (s.row != 1u) return 171;
	DIR(&s, 0, 0, 0, 1);
	if (s.row != 0u) return 172;
	/* X asks before deleting: B cancels, A deletes the profile and its card file */
	press(&s, HCU_SET_SQUARE, 0, 0, 0, 0);
	if (s.page != HCU_MAIN_MENU_PAGE_PROFILE_DELETE) return 173;
	B(&s);
	if (s.page != HCU_MAIN_MENU_PAGE_PROFILE_SELECT || s.profile_present_mask != 1u) return 174;
	other = s;
	press(&s, HCU_SET_SQUARE, 0, 0, 0, 0);
	A(&s);
	if (s.page != HCU_MAIN_MENU_PAGE_PROFILE_SELECT || s.profile_present_mask) return 175;
	hcu_menu_settings_take_io(&s, &io);
	if (io.delete_profiles != 1u || io.save_profiles) return 176;
	/* X on the create slot does nothing */
	press(&s, HCU_SET_SQUARE, 0, 0, 0, 0);
	if (s.page != HCU_MAIN_MENU_PAGE_PROFILE_SELECT) return 177;
	/* Editing an existing profile: B on the editor leaves the stored profile untouched. */
	s = other;
	A(&s);
	if (s.page != HCU_MAIN_MENU_PAGE_PROFILE_EDIT || s.settings.creating || strcmp(s.settings.edit.name, "Ab")) return 178;
	DIR(&s, 0, 1, 0, 0); DIR(&s, 0, 1, 0, 0); A(&s);
	DIR(&s, 0, 0, 1, 0);
	A(&s);
	if (s.page != HCU_MAIN_MENU_PAGE_PROFILE_EDIT || s.settings.edit.invert_look) return 179; /* it was inverted: now not */
	B(&s);
	if (s.page != HCU_MAIN_MENU_PAGE_PROFILE_SELECT || !s.profiles[0].invert_look) return 180;
	hcu_menu_settings_take_io(&s, &io);
	if (io.save_profiles || io.delete_profiles) return 181;
	return video_audio_independence();
}

int main(void)
{
	hcu_main_menu_state state;
	uint16_t a[128 * 128], b[128 * 128];
	unsigned i, changed = 0;

	hcu_main_menu_state_init(&state);
	if (state.item != HCU_MAIN_MENU_MULTIPLAYER ||
		state.page != HCU_MAIN_MENU_PAGE_TITLE || !state.particles ||
		!state.profiles[0].vibration || state.profiles[0].look_sensitivity != 3 || state.session.map != 9 ||
		state.resolution != 3u) return 1; /* High Detail is the new-save default. */
	if (strcmp(hcu_main_menu_item_label(0), "MULTIPLAYER") ||
		strcmp(hcu_main_menu_item_label(1), "SETTINGS") ||
		*hcu_main_menu_item_label(2) ||
		strcmp(hcu_main_menu_map_label(9), "BLOOD GULCH") ||
		strcmp(hcu_main_menu_game_type_label(HCU_GAME_SLAYER), "SLAYER")) return 2;
	(void)hcu_main_menu_step(&state, 1, 0, 0, 0, 0, 0);
	if (state.item != HCU_MAIN_MENU_SETTINGS) return 3;
	(void)hcu_main_menu_step(&state, 0, 1, 0, 0, 0, 0);
	if (state.item != HCU_MAIN_MENU_MULTIPLAYER) return 4;
	/* Retail order: type list, controllers, map, game type, then the lobby. */
	if (hcu_main_menu_step(&state, 0, 0, 0, 0, 1, 0) != HCU_MAIN_MENU_ACTION_NONE ||
		state.page != HCU_MAIN_MENU_PAGE_TYPE ||
		state.row != HCU_MAIN_MENU_TYPE_SPLIT_SCREEN) return 5;
	/* The list is split screen, online, edit gametypes. Online opens the Link browser. */
	if (HCU_MAIN_MENU_TYPE_ROW_COUNT != 3u) return 49;
	(void)hcu_main_menu_step(&state, 0, 1, 0, 0, 0, 0);
	if (state.row != HCU_MAIN_MENU_TYPE_ONLINE) return 50;
	(void)hcu_main_menu_step(&state, 0, 1, 0, 0, 0, 0);
	if (state.row != HCU_MAIN_MENU_TYPE_EDIT_GAMETYPES) return 51;
	(void)hcu_main_menu_step(&state, 0, 1, 0, 0, 0, 0);
	if (state.row != HCU_MAIN_MENU_TYPE_SPLIT_SCREEN) return 52;
	state.row = HCU_MAIN_MENU_TYPE_ONLINE;
	if (hcu_main_menu_step(&state, 0, 0, 0, 0, 1, 0) != HCU_MAIN_MENU_ACTION_NONE ||
		state.page != HCU_MAIN_MENU_PAGE_CONNECT || !state.link_flow) return 53;
	/* Back on the empty join returns to the type list's system link row */
	if (hcu_main_menu_step(&state, 0, 0, 0, 0, 0, 1) != HCU_MAIN_MENU_ACTION_NONE ||
		state.page != HCU_MAIN_MENU_PAGE_TYPE || state.row != HCU_MAIN_MENU_TYPE_ONLINE) return 53;
	(void)hcu_main_menu_step(&state, 0, 0, 0, 0, 1, 0);
	(void)hcu_main_menu_step(&state, 0, 0, 0, 0, 1, 0);
	(void)hcu_main_menu_step(&state, 0, 0, 0, 0, 1, 0);
	(void)hcu_main_menu_step(&state, 0, 0, 0, 0, 1, 0);
	if (state.page != HCU_MAIN_MENU_PAGE_ONLINE) return 53;
	if (hcu_main_menu_step(&state, 0, 0, 0, 0, 0, 1) != HCU_MAIN_MENU_ACTION_NONE ||
		state.page != HCU_MAIN_MENU_PAGE_TYPE ||
		state.row != HCU_MAIN_MENU_TYPE_ONLINE) return 53;
	state.row = HCU_MAIN_MENU_TYPE_SPLIT_SCREEN;
	(void)hcu_main_menu_step(&state, 0, 0, 0, 0, 1, 0);
	if (state.page != HCU_MAIN_MENU_PAGE_CONNECT || state.edit_gametypes || state.link_flow) return 54;
	(void)hcu_main_menu_step(&state, 0, 0, 0, 0, 1, 0);
	if (state.player_count != 1 || state.page != HCU_MAIN_MENU_PAGE_CONNECT) return 6;
	/* A second press selects the profile, a third continues to the map list. */
	(void)hcu_main_menu_step(&state, 0, 0, 0, 0, 1, 0);
	if (state.selected_mask != 1u || state.page != HCU_MAIN_MENU_PAGE_CONNECT) return 70;
	(void)hcu_main_menu_step(&state, 0, 0, 0, 0, 1, 0);
	if (state.page != HCU_MAIN_MENU_PAGE_MAP_SELECT) return 55;
	(void)hcu_main_menu_step(&state, 0, 0, 0, 1, 0, 0);
	if (state.session.map != 10) return 56;
	(void)hcu_main_menu_step(&state, 0, 0, 1, 0, 0, 0);
	(void)hcu_main_menu_step(&state, 0, 0, 0, 0, 1, 0);
	if (state.page != HCU_MAIN_MENU_PAGE_GAMETYPE_SELECT) return 57;
	(void)hcu_main_menu_step(&state, 0, 0, 0, 0, 1, 0);
	if (state.page != HCU_MAIN_MENU_PAGE_LOBBY) return 7;
	/* Back steps through game type and map to the controllers, then the type list. */
	(void)hcu_main_menu_step(&state, 0, 0, 0, 0, 0, 1);
	if (state.page != HCU_MAIN_MENU_PAGE_GAMETYPE_SELECT) return 58;
	(void)hcu_main_menu_step(&state, 0, 0, 0, 0, 0, 1);
	if (state.page != HCU_MAIN_MENU_PAGE_MAP_SELECT) return 59;
	(void)hcu_main_menu_step(&state, 0, 0, 0, 0, 0, 1);
	if (state.page != HCU_MAIN_MENU_PAGE_CONNECT) return 60;
	/* On the join page a back press un-selects the profile, then leaves the panel, then leaves the page. */
	(void)hcu_main_menu_step(&state, 0, 0, 0, 0, 0, 1);
	if (state.selected_mask || state.joined_mask != 1u) return 62;
	(void)hcu_main_menu_step(&state, 0, 0, 0, 0, 0, 1);
	if (state.joined_mask || state.page != HCU_MAIN_MENU_PAGE_CONNECT) return 91;
	(void)hcu_main_menu_step(&state, 0, 0, 0, 0, 0, 1);
	if (state.page != HCU_MAIN_MENU_PAGE_TYPE) return 61;
	/* EDIT GAMETYPES opens the list, rules pages and save without a map or players. */
	{
		hcu_main_menu_state edit = state;
		edit.row = HCU_MAIN_MENU_TYPE_EDIT_GAMETYPES;
		/* the retail flow (list, editor, rules pages, save) is walked in tests/hcu_menu_gametypes_main.c */
		(void)hcu_main_menu_step(&edit, 0, 0, 0, 0, 1, 0);
		if (edit.page != HCU_MAIN_MENU_PAGE_GT_LIST || !edit.edit_gametypes) return 63;
		(void)hcu_main_menu_step(&edit, 0, 0, 0, 0, 1, 0);
		if (edit.page != HCU_MAIN_MENU_PAGE_GT_EDIT) return 64;
		(void)hcu_main_menu_step(&edit, 0, 0, 0, 0, 0, 1);
		if (edit.page != HCU_MAIN_MENU_PAGE_GT_LIST) return 66;
		(void)hcu_main_menu_step(&edit, 0, 0, 0, 0, 0, 1);
		if (edit.page != HCU_MAIN_MENU_PAGE_TYPE || edit.row != HCU_MAIN_MENU_TYPE_EDIT_GAMETYPES) return 68;
	}
	/* Walk forward to the pregame again. */
	state.row = HCU_MAIN_MENU_TYPE_SPLIT_SCREEN;
	for (i = 0; i < 6u; ++i) /* type, join, select, continue, map, game type */
		(void)hcu_main_menu_step(&state, 0, 0, 0, 0, 1, 0);
	if (state.page != HCU_MAIN_MENU_PAGE_LOBBY) return 69;
	/* The pregame has no options row: rules are edited from EDIT GAMETYPES (the page is entered directly here). */
	state.row = 0;
	(void)hcu_main_menu_step(&state, 0, 0, 0, 0, 1, 0);
	if (state.page != HCU_MAIN_MENU_PAGE_LOBBY) return 8;
	/* a confirm on the pregame starts a 3 second countdown; the game launches when it runs out, B cancels it */
	if (!state.player_count) state.player_count = 1;
	state.start_active = 0;
	hcu_main_menu_set_clock(&state, 10000u);
	if (hcu_main_menu_step(&state, 0, 0, 0, 0, 1, 0) != HCU_MAIN_MENU_ACTION_NONE) return 8;
	if (hcu_main_menu_start_seconds(&state) != 3u) return 8;
	hcu_main_menu_set_clock(&state, 11200u);
	if (hcu_main_menu_start_seconds(&state) != 2u ||
		hcu_main_menu_step(&state, 0, 0, 0, 0, 0, 0) != HCU_MAIN_MENU_ACTION_NONE) return 8;
	(void)hcu_main_menu_step(&state, 0, 0, 0, 0, 0, 1);
	if (hcu_main_menu_start_seconds(&state) != 0 || state.page != HCU_MAIN_MENU_PAGE_LOBBY) return 8;
	hcu_main_menu_set_clock(&state, 20000u);
	(void)hcu_main_menu_step(&state, 0, 0, 0, 0, 1, 0);
	hcu_main_menu_set_clock(&state, 22999u);
	if (hcu_main_menu_step(&state, 0, 0, 0, 0, 0, 0) != HCU_MAIN_MENU_ACTION_NONE) return 8;
	hcu_main_menu_set_clock(&state, 23000u);
	if (hcu_main_menu_step(&state, 0, 0, 0, 0, 0, 0) != HCU_MAIN_MENU_ACTION_MULTIPLAYER) return 8;
	state.page = HCU_MAIN_MENU_PAGE_LOBBY;
	/* A fresh Slayer variant places every multiplayer vehicle (DEFAULT), not the warthog alone. */
	if (state.session.variant.vehicle_set != 0) return 106;
	{
		const int flow = settings_flow();
		if (flow) return flow;
	}
	if (hcu_main_menu_build_ring_texture(a, 128, 128) ||
		hcu_main_menu_build_ring_texture(b, 128, 128) || memcmp(a, b, sizeof(a)) ||
		!texture_hash(a, 128 * 128)) return 20;
	for (i = 0; i < 128u * 128u; ++i) {
		if (!(a[i] & 0x8000u)) return 21;
		if (i && a[i] != a[0]) changed++;
	}
	if (changed < 12000u || hcu_main_menu_build_ring_texture(a, 64, 64) == 0)
		return 22;
	if (hcu_main_menu_build_ring_outer_texture(b, 128, 128) ||
		!texture_hash(b, 128 * 128) || !memcmp(a, b, sizeof(a)) ||
		hcu_main_menu_build_ring_outer_texture(b, 64, 64) == 0)
		return 23;
	changed = 0;
	for (i = 0; i < 128u * 128u; ++i) {
		if (!(b[i] & 0x8000u)) return 24;
		if (i && b[i] != b[0]) changed++;
	}
	if (changed < 12000u) return 25;
	hcu_main_menu_state_init(&state);
	state.item = HCU_MAIN_MENU_SETTINGS;
	(void)hcu_main_menu_step(&state, 0, 0, 0, 0, 1, 0);
	if (state.page != HCU_MAIN_MENU_PAGE_PROFILE_SELECT) return 27;
	/* the retail picker's create slot opens the editor on the first free slot */
	(void)hcu_main_menu_step(&state, 0, 0, 0, 0, 1, 0);
	if (state.page != HCU_MAIN_MENU_PAGE_PROFILE_EDIT || state.profile_index != 0u) return 28;
	{
		extern const uint16_t hcu_main_menu_glyphs_rgb5a1[];
		unsigned opaque = 0, clear = 0, cell;
		static const char *const prompts[][2] = {
			{ "CROSS SELECT   CIRCLE BACK", "[cross] SELECT   [circle] BACK" },
			{ "LEFT/RIGHT PROFILE   CROSS LOAD/JOIN   TRIANGLE GUEST   START CONTINUE",
				"[dpad] PROFILE   [cross] LOAD/JOIN   [triangle] GUEST   [start] CONTINUE" },
			{ "CROSS JOIN/SELECT   CIRCLE LEAVE   START PLAY",
				"[cross] JOIN/SELECT   [circle] LEAVE   [start] PLAY" },
			{ "LEFT/RIGHT CHANGE   CROSS SELECT   CIRCLE BACK",
				"[dpad] CHANGE   [cross] SELECT   [circle] BACK" },
			{ "PLAYER 1 PROFILE   UP/DOWN SCROLL   CROSS SAVE   CIRCLE BACK",
				"PLAYER 1 PROFILE   [dpad] SCROLL   [cross] SAVE   [circle] BACK" },
			{ "CROSS LOAD   SQUARE CREATE   CIRCLE BACK",
				"[cross] LOAD   [square] CREATE   [circle] BACK" },
			{ "CROSS/LEFT/RIGHT CHANGE   CIRCLE BACK",
				"[cross]/[dpad] CHANGE   [circle] BACK" },
			{ "LEFT/RIGHT CURSOR   UP/DOWN CHARACTER   CROSS DONE",
				"[dpad] CURSOR   [dpad] CHARACTER   [cross] DONE" },
			{ "EACH PROFILE KEEPS ITS OWN CONTROLS", "EACH PROFILE KEEPS ITS OWN CONTROLS" },
			{ "CROSS PROFILE  TRIANGLE GUEST", "[cross] PROFILE  [triangle] GUEST" },
			{ "PRESS CROSS", "PRESS [cross]" },
			{ "PRESS SELECT", "PRESS [select]" },
			{ "SELECT BACK", "[select] BACK" },
			{ "L1 STRAFE   L2 ZOOM   R1 FIRE   R2 THROW   L3 CROUCH   R3 MELEE",
				"[l1] STRAFE   [l2] ZOOM   [r1] FIRE   [r2] THROW   [l3] CROUCH   [r3] MELEE" },
			{ "STARTING EQUIPMENT", "STARTING EQUIPMENT" },
			{ "UP/DOWN", "[dpad]" },
			{ "LEFT", "[dpad]" },
			{ "RIGHT", "[dpad]" }
		};
		char described[256];
		for (i = 0; i < sizeof(prompts) / sizeof(prompts[0]); ++i) {
			if (hcu_main_menu_describe_prompt(prompts[i][0], described, sizeof(described)) ||
				strcmp(described, prompts[i][1])) {
				printf("prompt-mismatch in='%s' out='%s' want='%s'\n",
					prompts[i][0], described, prompts[i][1]);
				return 32;
			}
		}
		if (hcu_main_menu_describe_prompt(NULL, described, sizeof(described)) == 0) return 33;
		for (i = 0; i < HCU_MAIN_MENU_GLYPH_ATLAS_W * HCU_MAIN_MENU_GLYPH_ATLAS_H; ++i) {
			if (hcu_main_menu_glyphs_rgb5a1[i] & 0x8000u) ++opaque;
			else ++clear;
		}
		if (opaque < 800u || clear < 800u) return 34;
		for (cell = 0; cell < HCU_MAIN_MENU_GLYPH_COUNT; ++cell) {
			unsigned covered = 0, y, x;
			for (y = 0; y < HCU_MAIN_MENU_GLYPH_CELL; ++y)
				for (x = 0; x < HCU_MAIN_MENU_GLYPH_CELL; ++x) {
					unsigned index = y * HCU_MAIN_MENU_GLYPH_ATLAS_W +
						cell * HCU_MAIN_MENU_GLYPH_CELL + x;
					if (hcu_main_menu_glyphs_rgb5a1[index] & 0x8000u) ++covered;
				}
			if (!covered) return 35;
		}
		for (i = HCU_MAIN_MENU_GLYPH_COUNT * HCU_MAIN_MENU_GLYPH_CELL;
			i < HCU_MAIN_MENU_GLYPH_ATLAS_W; ++i) {
			unsigned y;
			for (y = 0; y < HCU_MAIN_MENU_GLYPH_ATLAS_H; ++y)
				if (hcu_main_menu_glyphs_rgb5a1[y * HCU_MAIN_MENU_GLYPH_ATLAS_W + i] & 0x8000u)
					return 36;
		}
	}
	{
		/* Split-screen join: a press on a pad opens its panel, left/right cycle, cross selects, circle steps back. */
		hcu_main_menu_state join;
		hcu_chain_player_cfg cfg[HCU_CHAIN_PLAYER_MAX];
		unsigned count = 0;
		hcu_main_menu_state_init(&join);
		join.page = HCU_MAIN_MENU_PAGE_CONNECT;
		if (hcu_main_menu_join_event(&join, 1, HCU_JOIN_LEFT) || join.joined_mask) return 71;
		if (hcu_main_menu_join_event(&join, 1, HCU_JOIN_CONFIRM) != HCU_JOIN_USED || join.joined_mask != 2u ||
			join.player_count != 1u || join.selected_mask) return 72;
		if (hcu_main_menu_join_continue(&join)) return 73;
		(void)hcu_main_menu_join_event(&join, 1, HCU_JOIN_RIGHT);
		if (join.port_profile[1] != 2u) return 74;
		(void)hcu_main_menu_join_event(&join, 1, HCU_JOIN_LEFT);
		(void)hcu_main_menu_join_event(&join, 1, HCU_JOIN_LEFT);
		if (join.port_profile[1] != 0u) return 75;
		if (!(hcu_main_menu_join_event(&join, 1, HCU_JOIN_CONFIRM) & HCU_JOIN_SELECTED) || join.selected_mask != 2u) return 76;
		/* A selected pad ignores left/right; circle un-selects, then a second circle leaves the panel. */
		if (hcu_main_menu_join_event(&join, 1, HCU_JOIN_RIGHT)) return 77;
		(void)hcu_main_menu_join_event(&join, 1, HCU_JOIN_BACK);
		if (join.selected_mask || join.joined_mask != 2u) return 78;
		if (!(hcu_main_menu_join_event(&join, 1, HCU_JOIN_BACK) & HCU_JOIN_LEFT_PANEL) || join.joined_mask ||
			join.player_count) return 79;
		/* Two players: Start continues only once every joined pad has selected. */
		(void)hcu_main_menu_join_event(&join, 0, HCU_JOIN_CONFIRM);
		(void)hcu_main_menu_join_event(&join, 3, HCU_JOIN_CONFIRM);
		(void)hcu_main_menu_join_event(&join, 0, HCU_JOIN_CONFIRM);
		if (hcu_main_menu_join_continue(&join) || join.page != HCU_MAIN_MENU_PAGE_CONNECT) return 80;
		(void)hcu_main_menu_join_event(&join, 3, HCU_JOIN_RIGHT);
		(void)hcu_main_menu_join_event(&join, 3, HCU_JOIN_CONFIRM);
		if (!hcu_main_menu_join_continue(&join) || join.page != HCU_MAIN_MENU_PAGE_MAP_SELECT ||
			join.player_count != 2u) return 81;
		/* Pregame teams: Left/Right flips a port's team only while the variant has teams. */
		join.session.variant.teams = 0;
		join.port_team[0] = 0;
		hcu_main_menu_pregame_team(&join, 0, 1);
		if (join.port_team[0] != 0u) return 82;
		join.session.variant.teams = 1;
		hcu_main_menu_pregame_team(&join, 0, 1);
		if (join.port_team[0] != 1u) return 83;
		hcu_main_menu_pregame_team(&join, 0, -1);
		if (join.port_team[0] != 0u) return 84;
		/* The launch settings are the joined ports compacted to 0..n-1, with each profile's colour and team. */
		join.port_team[3] = 1;
		join.profiles[join.port_profile[0]].color = 2;
		join.profiles[join.port_profile[3]].color = 6;
		hcu_main_menu_fill_players(&join, cfg, &count);
		if (count != 2u || cfg[0].color != 2u || cfg[0].team != 0u ||
			cfg[1].color != 6u || cfg[1].team != 1u || !cfg[0].valid) return 85;
		if (hcu_main_menu_retail_color(0) != 0u || hcu_main_menu_retail_color(1) != 2u ||
			hcu_main_menu_retail_color(7) != 7u) return 86;
		join.session.variant.teams = 0;
		hcu_main_menu_fill_players(&join, cfg, &count);
		if (cfg[1].team != 0u) return 87;
		/* Slayer and its team flag are one rule; the game type follows the flag. */
		hcu_main_menu_variant_sync_team_type(&join.session.variant);
		join.session.variant.game_type = HCU_GAME_SLAYER;
		join.session.variant.teams = 1;
		hcu_main_menu_variant_sync_team_type(&join.session.variant);
		if (join.session.variant.game_type != HCU_GAME_TEAM_SLAYER) return 88;
		join.session.variant.teams = 0;
		hcu_main_menu_variant_sync_team_type(&join.session.variant);
		if (join.session.variant.game_type != HCU_GAME_SLAYER) return 89;
		/* Back from the join page with nobody joined returns to the type list. */
		hcu_main_menu_state_init(&join);
		join.page = HCU_MAIN_MENU_PAGE_CONNECT;
		(void)hcu_main_menu_step(&join, 0, 0, 0, 0, 0, 1);
		if (join.page != HCU_MAIN_MENU_PAGE_TYPE) return 90;
	}
	{
		int online = online_browser_joins_installed_map();
		if (online) return online;
	}
	printf("main-menu-ok texture-hash=%08x changed=%u\n",
		texture_hash(a, 128 * 128) ^ texture_hash(b, 128 * 128), changed);
	return 0;
}
