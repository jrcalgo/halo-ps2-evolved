#ifndef HCU_MAIN_MENU_H
#define HCU_MAIN_MENU_H

#include <stddef.h>
#include <stdint.h>

#include "stream/hcu_menu_keyboard.h"

#define HCU_MAIN_MENU_PROFILE_COUNT 27
#define HCU_MAIN_MENU_PROFILE_NAME_LENGTH 12
#define HCU_MAIN_MENU_SAVED_VARIANT_COUNT 16
#define HCU_MAIN_MENU_MAP_COUNT 13
#define HCU_MAIN_MENU_GAME_TYPE_COUNT 6
/* The base game types the game type list offers (retail's five): CTF, King of the Hill, Slayer, Oddball, Race. The
 * variant selection index runs over these, then the saved game types. */
#define HCU_MAIN_MENU_BUILTIN_TYPE_COUNT 5

enum hcu_main_menu_item {
	HCU_MAIN_MENU_MULTIPLAYER,
	HCU_MAIN_MENU_SETTINGS,
	HCU_MAIN_MENU_ITEM_COUNT
};

enum hcu_main_menu_page {
	HCU_MAIN_MENU_PAGE_TITLE,
	HCU_MAIN_MENU_PAGE_CONNECT,
	HCU_MAIN_MENU_PAGE_LOBBY,
	HCU_MAIN_MENU_PAGE_GAME_OPTIONS,
	HCU_MAIN_MENU_PAGE_MODE_OPTIONS,
	HCU_MAIN_MENU_PAGE_PLAYER_OPTIONS,
	HCU_MAIN_MENU_PAGE_ITEM_OPTIONS,
	HCU_MAIN_MENU_PAGE_INDICATOR_OPTIONS,
	HCU_MAIN_MENU_PAGE_SAVE_VARIANT,
	HCU_MAIN_MENU_PAGE_PROFILE_SELECT,
	HCU_MAIN_MENU_PAGE_PROFILE_EDIT,
	HCU_MAIN_MENU_PAGE_PROFILE_NAME,
	/* Retail settings flow (hcu_menu_settings.c): the picker, the editor and its sub-screens, the delete and saving
	 * dialogs; VIDEO & AUDIO is a spare-button screen off the picker, independent of every profile. */
	HCU_MAIN_MENU_PAGE_CONTROLLER_OPTIONS,
	HCU_MAIN_MENU_PAGE_ADVANCED_CONTROLS,
	HCU_MAIN_MENU_PAGE_COLOR_SELECT,
	HCU_MAIN_MENU_PAGE_PROFILE_DELETE,
	HCU_MAIN_MENU_PAGE_PROFILE_SAVING,
	HCU_MAIN_MENU_PAGE_VIDEO_SETTINGS,
	/* Retail multiplayer flow (ui.map): type list, map list, game type list. */
	HCU_MAIN_MENU_PAGE_TYPE,
	HCU_MAIN_MENU_PAGE_MAP_SELECT,
	HCU_MAIN_MENU_PAGE_GAMETYPE_SELECT,
	HCU_MAIN_MENU_PAGE_ONLINE,
	/* Retail EDIT GAMETYPES flow (hcu_menu_gametypes.c). GAME_OPTIONS .. SAVE_VARIANT above are no longer used. */
	HCU_MAIN_MENU_PAGE_GT_LIST,
	HCU_MAIN_MENU_PAGE_GT_EDIT,
	HCU_MAIN_MENU_PAGE_GT_PICK,
	HCU_MAIN_MENU_PAGE_GT_RULES,
	HCU_MAIN_MENU_PAGE_GT_PLAYER,
	HCU_MAIN_MENU_PAGE_GT_ITEM,
	HCU_MAIN_MENU_PAGE_GT_INDICATOR,
	HCU_MAIN_MENU_PAGE_GT_NAME,
	HCU_MAIN_MENU_PAGE_GT_DELETE,
	HCU_MAIN_MENU_PAGE_GT_SAVING
};

/* Rows of the multiplayer type list. Retail's quick start (it only replays a cooperative game) and cooperative play are
 * not offered: the port has no campaign. Online opens the public server list. */
enum hcu_main_menu_type_row {
	HCU_MAIN_MENU_TYPE_SPLIT_SCREEN,
	HCU_MAIN_MENU_TYPE_ONLINE,
	HCU_MAIN_MENU_TYPE_EDIT_GAMETYPES,
	HCU_MAIN_MENU_TYPE_ROW_COUNT
};

enum hcu_main_menu_action {
	HCU_MAIN_MENU_ACTION_NONE,
	HCU_MAIN_MENU_ACTION_MULTIPLAYER,
	HCU_MAIN_MENU_ACTION_FIREFIGHT,
	HCU_MAIN_MENU_ACTION_SAVE_SETTINGS
};

enum hcu_main_menu_game_type {
	HCU_GAME_CTF,
	HCU_GAME_KING,
	HCU_GAME_SLAYER,
	HCU_GAME_ODDBALL,
	HCU_GAME_RACE,
	/* Slayer with team play on. It is not offered as a game type of its own (team play is a rules option); the
	 * session carries it so the gameplay image and the map table keep their game type numbers. */
	HCU_GAME_TEAM_SLAYER
};

/* A player profile as retail keeps it (profile record version 5). Colour is the retail colors_list index (White, Black,
 * Red, Blue, Gray, Yellow, Green, Pink, Purple, Cyan, Cobalt, Orange, Teal, Sage, Brown, Tan, Maroon, Salmon). */
#define HCU_MAIN_MENU_COLOR_COUNT 18
#define HCU_MAIN_MENU_BUTTON_PRESETS 5   /* DEFAULT, SOUTHPAW, JUMPY, BOXER, GREEN THUMB */
#define HCU_MAIN_MENU_JOYSTICK_PRESETS 4 /* DEFAULT, SOUTHPAW, LEGACY, LEGACY SOUTHPAW */
#define HCU_MAIN_MENU_DEFAULT_SENSITIVITY 3
typedef struct hcu_main_menu_profile {
	char name[HCU_MAIN_MENU_PROFILE_NAME_LENGTH + 1];
	uint8_t color;            /* 0..17 */
	uint8_t button_preset;    /* 0..4 */
	uint8_t joystick_preset;  /* 0..3 */
	uint8_t look_sensitivity; /* 1..10 */
	uint8_t invert_look;
	uint8_t vibration;        /* 1 = on */
	uint8_t invert_flight;
	uint8_t auto_center;
} hcu_main_menu_profile;

typedef struct hcu_main_menu_variant {
	uint8_t valid;
	uint8_t game_type;
	/* Retail Halo CE game-type rules.  Values are spinner indices matching
	 * the choices stored by the Xbox UI rather than reduced on/off aliases. */
	uint8_t score_index;
	uint8_t teams;
	uint8_t ctf_assault;
	uint8_t ctf_single_flag;
	uint8_t ctf_flag_must_reset;
	uint8_t ctf_flag_at_home;
	uint8_t king_moving_hill;
	uint8_t slayer_death_bonus;
	uint8_t slayer_kill_in_order;
	uint8_t slayer_kill_penalty;
	uint8_t oddball_trait_with_ball;
	uint8_t oddball_trait_without_ball;
	uint8_t oddball_speed_with_ball;
	uint8_t oddball_ball_type;
	uint8_t oddball_random_start;
	uint8_t oddball_ball_count;
	uint8_t race_team_scoring;
	uint8_t race_type;

	/* Player options. */
	uint8_t lives;
	uint8_t maximum_health;
	uint8_t shields;
	uint8_t respawn_time;
	uint8_t respawn_growth;
	uint8_t odd_man_out;
	uint8_t invisible_players;
	uint8_t suicide_penalty;

	/* Item and indicator options. */
	uint8_t infinite_grenades;
	uint8_t vehicle_set;
	uint8_t weapon_set;
	uint8_t starting_equipment;
	uint8_t radar_display;
	uint8_t other_players_radar;
	uint8_t friends_on_screen;
	/* Minutes index: NONE, 5, 10, 15, 30, 60. Last so a version-3 save is
	 * the same bytes with this field absent. */
	uint8_t time_limit;
} hcu_main_menu_variant;

typedef struct hcu_main_menu_session {
	uint8_t map;
	uint8_t variant_index;
	uint8_t player_count;
	uint8_t widescreen;
	hcu_main_menu_variant variant;
} hcu_main_menu_session;

/* The settings flow's working state (hcu_menu_settings.c). Nothing here is saved. */
typedef struct hcu_menu_settings_state {
	hcu_main_menu_profile edit;    /* the profile being edited: committed to the slot by SAVE CHANGES */
	hcu_main_menu_profile backup;  /* `edit` as it was when a sub-screen opened (B restores it) */
	hcu_menu_keyboard keyboard;    /* the name being typed */
	uint8_t edit_slot;             /* the profile slot of `edit` */
	uint8_t creating;              /* `edit_slot` is a new profile (not present until it is saved) */
	uint8_t delete_slot;
	uint8_t video_top;             /* first video row shown (unused: the page shows every row) */
	uint8_t buttons_valid;         /* `buttons` holds this frame's presses (see hcu_menu_settings_buttons) */
	uint8_t io_save_system;
	uint16_t buttons;
	uint32_t io_save_mask;         /* profile slots to write to the card, deleted slots to remove */
	uint32_t io_delete_mask;
	uint32_t now_ms;
	uint32_t saving_until_ms;      /* 0 until the saving splash saw its first tick */
} hcu_menu_settings_state;

/* Saved game type names and the EDIT GAMETYPES editor session (hcu_menu_gametypes.c). The names are stored apart from the
 * profile record (GTNAMES.DAT on the memory card); `edit` is the game type being edited, `work` the copy a rules page
 * changes until A accepts it. */
#define HCU_MAIN_MENU_GAMETYPE_NAME_LENGTH 15
typedef struct hcu_main_menu_gt {
	char names[HCU_MAIN_MENU_PROFILE_COUNT][HCU_MAIN_MENU_SAVED_VARIANT_COUNT][HCU_MAIN_MENU_GAMETYPE_NAME_LENGTH + 1];
	char edit_name[HCU_MAIN_MENU_GAMETYPE_NAME_LENGTH + 1];
	hcu_main_menu_variant edit, work;
	hcu_menu_keyboard keyboard;
	uint32_t saving_until_ms;
	uint8_t pos;           /* focused entry of the list (builtin types first, then the valid saved slots) */
	uint8_t source;        /* selection index being edited (0..4 builtin, 5+slot), 0xFF for a new game type */
	uint8_t edit_row;      /* row of the editor to return to */
	uint8_t pick_row;      /* row of the type list to return to */
	uint8_t saved_slot;    /* slot just written, shown focused when the splash closes */
	uint8_t dirty;         /* the card needs writing (the run loop clears it) */
} hcu_main_menu_gt;

typedef struct hcu_main_menu_state {
	uint8_t item;
	uint8_t page;
	uint8_t row;
	uint8_t profile_index;
	uint8_t name_cursor;
	/* Set by EDIT GAMETYPES: the game type list opens the rules pages instead of the lobby. */
	uint8_t edit_gametypes;
	/* Split-screen controller ports: joined to the game, and of those the ones that have selected a profile. */
	uint8_t joined_mask;
	uint8_t selected_mask;
	uint8_t guest_mask;
	uint8_t player_count;
	/* Team of each port in the pregame: 0 red, 1 blue. Used only while the variant has teams. */
	uint8_t port_team[4];
	uint32_t profile_present_mask;
	uint8_t port_profile[4];

	/* Console-wide presentation settings. */
	uint8_t resolution;
	uint8_t animation_rate;
	uint8_t particles;
	uint8_t view_model;
	uint8_t terrain_detail;
	uint8_t widescreen;
	uint8_t hud_inset;
	uint8_t fps_counter;
	uint8_t subtitles;
	/* First-person field of view in degrees across 16:9, 60 to 120 (the slider on the video page). */
	uint8_t fov;
	/* Directory address. Stored in SYSTEM.DAT's reserved bytes. Port 6467. */
	char link_host[16];
	uint16_t link_port;
	/* The type list's SYSTEM LINK row opened the controller join: it ends in the server list, not the map list. */
	uint8_t link_flow;

	hcu_main_menu_profile profiles[HCU_MAIN_MENU_PROFILE_COUNT];
	hcu_menu_settings_state settings;
	hcu_main_menu_session session;
	/* Each profile owns its own saved game types on the memory card. */
	hcu_main_menu_variant saved_variants[HCU_MAIN_MENU_PROFILE_COUNT]
		[HCU_MAIN_MENU_SAVED_VARIANT_COUNT];
	hcu_main_menu_gt gt;
	/* The pregame's start countdown (retail "Game Start in:"): A/Cross starts it, B/Circle cancels it, and the game
	 * launches when HCU_MAIN_MENU_START_COUNTDOWN_MS have passed on the clock the run loop feeds in. */
	uint8_t start_active;
	uint32_t clock_ms;
	uint32_t start_ms;
} hcu_main_menu_state;

#define HCU_MAIN_MENU_START_COUNTDOWN_MS 3000u
/* The run loop's millisecond clock; the countdown is measured against it. */
void hcu_main_menu_set_clock(hcu_main_menu_state *state, unsigned now_ms);
/* Whole seconds left on the pregame countdown, rounded up (3, 2, 1); 0 when it is not running. */
unsigned hcu_main_menu_start_seconds(const hcu_main_menu_state *state);

void hcu_main_menu_state_init(hcu_main_menu_state *state);
/* The retail default rules of a base game type (HCU_GAME_CTF .. HCU_GAME_RACE). */
void hcu_main_menu_variant_defaults(hcu_main_menu_variant *variant, unsigned game_type);
/* The name of a saved game type (slot 0..15 of the first player's profile); "" when the slot is empty. */
const char *hcu_main_menu_gametype_name(const hcu_main_menu_state *state, unsigned slot);
enum hcu_main_menu_action hcu_main_menu_step(hcu_main_menu_state *state,
	int up, int down, int left, int right, int confirm, int back);
/* Events of one controller on the split-screen join page (the screen has four panels, one per port). */
enum {
	HCU_JOIN_LEFT = 1, HCU_JOIN_RIGHT = 2, HCU_JOIN_CONFIRM = 4, HCU_JOIN_BACK = 8
};
/* Results: the event did something to the port, the port has just selected its profile (load it from the card), the
 * port left the join (its panel is empty again). */
enum {
	HCU_JOIN_USED = 1, HCU_JOIN_SELECTED = 2, HCU_JOIN_LEFT_PANEL = 4
};
/* A press on a pad that is not joined joins that controller and opens its profile spinner (left and right cycle the
 * profiles, confirm selects one, back un-selects it, back again leaves). Returns HCU_JOIN_* flags. */
unsigned hcu_main_menu_join_event(hcu_main_menu_state *state, unsigned port, unsigned events);
/* Start with at least one player joined and every joined player's profile selected continues to the map list. */
int hcu_main_menu_join_continue(hcu_main_menu_state *state);
/* Pregame: left/right on a joined port's pad changes its team (only while the variant has teams). */
void hcu_main_menu_pregame_team(hcu_main_menu_state *state, unsigned port, int step);
/* The game type the list offers `step` entries from the current one (skips what the map cannot play). */
unsigned hcu_main_menu_variant_neighbor(const hcu_main_menu_state *state, int step);
/* Slayer and its team play flag are one rule: the session's game type follows the flag. */
void hcu_main_menu_variant_sync_team_type(hcu_main_menu_variant *variant);
/* Retail colour index (colors_list in ui.map, the engine's primary_color_index) of an old (version 2-4) profile's armour
 * colour 0..7: the migration of those records. */
unsigned hcu_main_menu_retail_color(unsigned armor_color);
/* The per-player settings the gameplay image is launched with (see game/hcu_chain_players.h): the joined ports'
 * selected profiles compacted to local index 0..n-1, `out` holding HCU_CHAIN_PLAYER_MAX entries. */
struct hcu_chain_player_cfg;
void hcu_main_menu_fill_players(const hcu_main_menu_state *state, struct hcu_chain_player_cfg *out, unsigned *count);
/* Creates a profile in the first empty memory-card slot and opens its editor (the picker's Y button). */
int hcu_main_menu_create_profile(hcu_main_menu_state *state);
const char *hcu_main_menu_item_label(unsigned item);
const char *hcu_main_menu_map_label(unsigned map);
const char *hcu_main_menu_game_type_label(unsigned game_type);

/* RGB5A1 controller glyphs. Thirteen 16x16 cells in a 256x16 atlas, in order:
 * cross, circle, square, triangle, start, select, L1, L2, R1, R2, L3, R3, d-pad. */
#define HCU_MAIN_MENU_GLYPH_CELL 16u
#define HCU_MAIN_MENU_GLYPH_COUNT 13u
#define HCU_MAIN_MENU_GLYPH_ATLAS_W 256u
#define HCU_MAIN_MENU_GLYPH_ATLAS_H 16u

/* Rewrites button names in a footer or prompt as icon tags. Action words stay
 * text. Tags are [cross] [circle] [square] [triangle] [start] [select]
 * [l1] [l2] [r1] [r2] [l3] [r3] [dpad]. Returns 0, or -1 if the buffer is short. */
int hcu_main_menu_describe_prompt(const char *prompt, char *out, size_t out_size);

/* Copies the retail RGB5A1 landscape texture used by the ring's inner face. */
int hcu_main_menu_build_ring_texture(uint16_t *pixels, unsigned width,
	unsigned height);
/* Copies the retail RGB5A1 plated hull texture used by the ring's outer face. */
int hcu_main_menu_build_ring_outer_texture(uint16_t *pixels, unsigned width,
	unsigned height);

#ifdef _EE
#include "core/mem.h"
#include "platform/video.h"

/* Runs the interactive title and local-multiplayer setup screens. `dma_storage`
 * is borrowed only while the renderer is idle; scratch is restored on return. */
enum hcu_main_menu_action hcu_main_menu_run(video_t *video,
	void *dma_storage, size_t dma_bytes, arena_t *scratch);
/* Valid only after hcu_main_menu_run returns MULTIPLAYER. */
const hcu_main_menu_session *hcu_main_menu_selected_session(void);
unsigned hcu_main_menu_selected_render_profile(void);
/* The video page's field of view in degrees (60 to 120), 90 by default. */
unsigned hcu_main_menu_selected_fov(void);
#endif

#endif
