#ifndef HCU_MENU_SETTINGS_H
#define HCU_MENU_SETTINGS_H

/* The settings side of the front end, as retail has it: the player profile picker, its editor and sub-screens (name,
 * controller setup, advanced controls, colour), the delete and saving dialogs. Plus VIDEO & AUDIO, a spare-button
 * screen off the picker that retail does not have; its values live only in the system settings of
 * hcu_main_menu_state (SYSTEM.DAT), never in a profile.
 *
 * Everything here is plain C (host-tested): the page state machine, the profile model with its memory-card record codec
 * (versions 2 to 5) and the text of the video rows. The drawing (hcu_menu_settings_ui.c) is EE only. */

#include <stddef.h>
#include <stdint.h>

#include "stream/hcu_main_menu.h"

/* ---- profile model ---- */
void hcu_menu_profile_defaults(hcu_main_menu_profile *profile, unsigned slot);
/* Clamps every field to its range (a damaged or hand-edited record, an old record's leftovers). */
void hcu_menu_profile_sanitize(hcu_main_menu_profile *profile, unsigned slot);
/* Colour / preset names of the retail lists (the package's strings are the ones drawn; these serve the host and the
 * fallback). */
const char *hcu_menu_color_name(unsigned color);
const char *hcu_menu_button_preset_name(unsigned preset);
const char *hcu_menu_joystick_preset_name(unsigned preset);

/* The profile of a version 2, 3 or 4 record (HCU_MENU_PROFILE_V4_BYTES-byte struct: name[13], control_layout,
 * armor_color, look_inverted, look_sensitivity, vibration): the old control layout becomes a button and a joystick
 * preset, the armour colour its retail colour, the sensitivity is clamped. */
#define HCU_MENU_PROFILE_LEGACY_BYTES 18u
void hcu_menu_profile_from_legacy(hcu_main_menu_profile *profile, const uint8_t legacy[HCU_MENU_PROFILE_LEGACY_BYTES],
	unsigned slot);

/* ---- memory-card record (PROFILEn.DAT) ----
 * header 16 (magic "HPR2", version, checksum, slot), the profile, 16 saved game types, 32 reserved. Version 5 holds the
 * retail profile; 4 is the same with the old profile struct, 3 lacks the last byte (time_limit) of each game type, 2 has
 * only 4 game types. */
#define HCU_MENU_PROFILE_RECORD_VERSION 5u
#define HCU_MENU_PROFILE_BYTES 21u
/* A multiple of 16 bytes: the memory-card IOP transfers (mcRead/mcWrite) fail with -5 for other sizes. */
#define HCU_MENU_PROFILE_RECORD_RAW (16u + HCU_MENU_PROFILE_BYTES + \
	HCU_MAIN_MENU_SAVED_VARIANT_COUNT * sizeof(hcu_main_menu_variant) + 32u)
#define HCU_MENU_PROFILE_RECORD_BYTES ((HCU_MENU_PROFILE_RECORD_RAW + 15u) & ~15u)
/* Writes the current record; returns its size, or 0 when `cap` is too small. */
size_t hcu_menu_profile_record_encode(uint8_t *out, size_t cap, unsigned slot, const hcu_main_menu_profile *profile,
	const hcu_main_menu_variant variants[HCU_MAIN_MENU_SAVED_VARIANT_COUNT]);
/* Reads a record of `bytes` bytes (any version); returns its version, or 0 when it is not a valid record of `slot`.
 * `profile` is sanitised; `variants` is filled whole (zeroed past the ones the record holds). */
unsigned hcu_menu_profile_record_decode(const uint8_t *in, size_t bytes, unsigned slot, hcu_main_menu_profile *profile,
	hcu_main_menu_variant variants[HCU_MAIN_MENU_SAVED_VARIANT_COUNT]);

/* ---- the page flow ---- */
/* Buttons of one frame that the step's up/down/left/right/confirm/back arguments do not carry. Call before
 * hcu_main_menu_step; the step uses and clears them. */
enum {
	HCU_SET_CROSS = 1, HCU_SET_CIRCLE = 2, HCU_SET_SQUARE = 4, HCU_SET_TRIANGLE = 8, HCU_SET_START = 16, HCU_SET_R1 = 32
};
void hcu_menu_settings_buttons(hcu_main_menu_state *state, unsigned mask);
/* True for the pages this module runs. */
int hcu_menu_settings_handles(unsigned page);
/* TITLE -> SETTINGS: opens the profile picker. */
void hcu_menu_settings_enter(hcu_main_menu_state *state);
enum hcu_main_menu_action hcu_menu_settings_step(hcu_main_menu_state *state, int up, int down, int left, int right,
	int confirm, int back);
/* Time passes (milliseconds, any base): the saving splash closes about HCU_MENU_SAVING_MS after it first sees a tick. */
#define HCU_MENU_SAVING_MS 3000u
void hcu_menu_settings_tick(hcu_main_menu_state *state, uint32_t now_ms);
/* What the flow wants written to the memory card since the last call. */
typedef struct hcu_menu_settings_io {
	uint32_t save_profiles;   /* bit per slot */
	uint32_t delete_profiles; /* bit per slot */
	int save_system;
} hcu_menu_settings_io;
void hcu_menu_settings_take_io(hcu_main_menu_state *state, hcu_menu_settings_io *io);

/* The picker's spinner entries: the present profiles in slot order, then one "create new" entry while a slot is free.
 * `slots[i]` is the profile slot of entry i, -1 for the create entry. Returns the entry count (at least 1). */
unsigned hcu_menu_settings_entries(const hcu_main_menu_state *state, int slots[HCU_MAIN_MENU_PROFILE_COUNT + 1u]);
/* The entry showing `slot` (0 when absent). */
unsigned hcu_menu_settings_entry_of(const hcu_main_menu_state *state, unsigned slot);

/* ---- VIDEO & AUDIO rows ---- */
enum {
	HCU_VIDEO_RESOLUTION, HCU_VIDEO_ANIMATIONS, HCU_VIDEO_PARTICLES, HCU_VIDEO_VIEW_MODEL, HCU_VIDEO_TERRAIN,
	HCU_VIDEO_WIDESCREEN, HCU_VIDEO_HUD_INSET, HCU_VIDEO_FPS, HCU_VIDEO_SUBTITLES, HCU_VIDEO_FOV, HCU_VIDEO_ROW_COUNT
};
#define HCU_VIDEO_PAGE_ROWS 5u
#define HCU_MENU_FOV_MIN 60
#define HCU_MENU_FOV_MAX 120
#define HCU_MENU_FOV_STEP 5
const char *hcu_menu_video_label(unsigned row);
/* The value of a row as text (written into `out`). */
void hcu_menu_video_value(const hcu_main_menu_state *state, unsigned row, char *out, size_t size);
void hcu_menu_video_adjust(hcu_main_menu_state *state, unsigned row, int step);

#endif
