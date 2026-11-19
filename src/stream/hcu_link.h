/* Cable between the PS2 and the server directory on the LAN. The directory
 * reads the public game list. The console does not. */
#ifndef HCU_LINK_H
#define HCU_LINK_H

#include <stdint.h>

#define HCU_LINK_VERSION 3 /* 3: the player table carries the companion's game tick */
#define HCU_LINK_DATATYPE 0x48u
#define HCU_LINK_HEADER_SIZE 8
#define HCU_LINK_PAYLOAD_MAX 4096
#define HCU_LINK_PACKET_MAX (HCU_LINK_HEADER_SIZE + HCU_LINK_PAYLOAD_MAX)
#define HCU_LINK_GAMES_MAX 32
#define HCU_LINK_PLAYERS_MAX 16
/* 5-byte frame prefix + 90 x 44-byte records fits the 4096-byte H6 payload. */
#define HCU_LINK_WORLD_OBJECTS_MAX 90
#define HCU_LINK_PORT_DEFAULT 6467u

enum hcu_link_type {
	HCU_LINK_HELLO = 1,
	HCU_LINK_INPUT = 2,
	HCU_LINK_LIST = 3,
	HCU_LINK_JOIN = 4,
	HCU_LINK_HOST = 5,
	HCU_LINK_LEAVE = 6,
	HCU_LINK_CONTROL = 7,
	HCU_LINK_NAME = 8,
	HCU_LINK_WELCOME = 64,
	HCU_LINK_STATUS = 65,
	HCU_LINK_GAMES = 66,
	HCU_LINK_LOAD = 67,
	HCU_LINK_FRAME = 68,
	HCU_LINK_ENDED = 69,
	HCU_LINK_OBJECTS = 70,
	HCU_LINK_FRAME_END = 71,
	HCU_LINK_SELF = 72,
	HCU_LINK_SCORES = 73,
	HCU_LINK_WORLD_OBJECTS = 74,
	HCU_LINK_DAMAGE = 75,
	HCU_LINK_LOADOUT = 76,
	HCU_LINK_SOUND = 77,
	HCU_LINK_AIM = 78,
	HCU_LINK_PLAYER_CONTROL = 79
};

enum hcu_link_state {
	HCU_LINK_IDLE = 0,
	HCU_LINK_WAITING = 1,
	HCU_LINK_CONNECTED = 2
};

enum hcu_link_kind {
	HCU_LINK_KIND_LAN = 0,
	HCU_LINK_KIND_CHUPA = 1,
	HCU_LINK_KIND_OPENCE = 2,
	HCU_LINK_KIND_EITHER = 3,
	HCU_LINK_KIND_UNKNOWN = 255
};

typedef struct hcu_link_game {
	uint32_t id;
	uint8_t players, most, kind, engine, teams;
	/* the host's round trip in milliseconds, -1 when it is not known (an older directory never says) */
	int16_t ping;
	/* a master-listed server's region ("NA-CA"), which the host never pings; "" when none */
	char region[7];
	char name[32];
	char map[32];
	char game_type[24];
} hcu_link_game;

typedef struct hcu_link_control {
	uint32_t tick;
	uint8_t local_player;
	uint32_t flags;
	float yaw, pitch, throttle_i, throttle_j, trigger;
	int8_t weapon, grenade, zoom;
	/* the companion's game tick the console draws the other players at (its render clock); 0 = not drawing any */
	uint32_t view_tick;
} hcu_link_control;

typedef struct hcu_link_self {
	uint32_t serial;
	uint32_t applied_tick;
	int alive;
	int in_vehicle;
	float x, y, z;
	float vx, vy, vz;
	float yaw, pitch;
	float health, shields;
} hcu_link_self;

typedef struct hcu_link_player_state {
	uint32_t player_id;
	uint32_t unit_id;
	uint8_t alive, local, team;
	/* the player's primary armour colour (the host's unit's base_change_colors[0]; the team's in a team game) as RGB565, 0 = untinted */
	uint16_t armor_rgb565;
	float x, y, z, yaw, health, shields;
} hcu_link_player_state;

/* Authoritative renderable native object state. Definition is the shared CE
 * object definition/tag index used to resolve the PS2 map model resource. */
typedef struct hcu_link_world_object {
	uint32_t id, generation, definition;
	uint16_t type, flags;
	float x, y, z, yaw, scale;
	float health, shields;
} hcu_link_world_object;

/* One complete, authoritative player table. It replaces the prior table only
 * after every record has passed bounds and finite-value checks. */
int hcu_link_player_snapshot(uint32_t *serial, const hcu_link_player_state **players);
/* The companion's game tick the latest player table was taken at. */
uint32_t hcu_link_player_tick(void);
int hcu_link_world_snapshot(uint32_t *serial, const hcu_link_world_object **objects);

/* A damage effect the Link's player took: damage effect tag by name hash, scale, total damage, world direction and the
 * lit indicator bits (0 up, 1 left/right pair, 2 down, 3 the other side). serial grows with each new event. */
typedef struct hcu_link_damage {
	uint32_t serial, definition;
	float scale, total_damage, dx, dy, dz;
	uint8_t indicators;
} hcu_link_damage;
/* Returns 1 and the newest event when its serial is past *seen (then advances it), else 0. */
/* What the Link's player carries: the weapon slot in hand (-1 none), grenades, and four weapon slots (definition by tag
 * name hash, 0 for an empty slot, with rounds loaded, rounds in reserve and heat). */
typedef struct hcu_link_loadout {
	uint32_t serial;
	int8_t current;
	uint8_t grenades[2];
	struct { uint32_t definition; int16_t loaded, total; float heat; } slot[4];
} hcu_link_loadout;
int hcu_link_take_loadout(uint32_t *seen, hcu_link_loadout *out);
int hcu_link_parse_loadout(const uint8_t *payload, int len, hcu_link_loadout *out);
int hcu_link_take_damage(uint32_t *seen, hcu_link_damage *out);

/* One sound the host heard that the console's own engine did not play: the tag-name hash of the sound (impulse) or
 * looping sound, what to do with it, its host source id (loops) and world position. */
enum { HCU_LINK_SOUND_IMPULSE = 0, HCU_LINK_SOUND_LOOP = 1, HCU_LINK_SOUND_STOP = 2 };
typedef struct hcu_link_sound {
	uint32_t definition, source, tick;
	uint8_t kind, scale, alternate;
	float x, y, z, fade;
} hcu_link_sound;
/* What drives a remote player's unit animation (host packet 79): its control record, weapon slot and held weapon. The
 * console runs it on a stand-in biped of its own. Rows are keyed by the host's unit id, as the player table's are. */
#define HCU_LINK_CONTROLS_MAX 16
typedef struct hcu_link_player_control {
	uint32_t unit_id, weapon_hash;
	uint16_t control_flags;
	int8_t throttle_i, throttle_j;
	float yaw, pitch;
	uint8_t trigger;
	int8_t weapon_slot, grenade_slot, anim_state, aiming_speed;
	uint8_t bits, zoom;
} hcu_link_player_control;
enum { HCU_LINK_CONTROL_MELEE = 1, HCU_LINK_CONTROL_GRENADE = 2, HCU_LINK_CONTROL_SEATED = 4 };
int hcu_link_parse_controls(const uint8_t *payload, int len, hcu_link_player_control *out, int max);
/* The latest table (count; rows valid until the next packet). `serial` counts packets since the link was reset. */
int hcu_link_player_controls(uint32_t *serial, const hcu_link_player_control **rows);

/* The host engine's autoaim level for the console's player, 0..1 (1 = an enemy under the crosshair). Returns how many AIM
 * packets have arrived since the link was reset (0 = none); a changing count is a live link. */
uint32_t hcu_link_aim(float *level);
int hcu_link_parse_aim(const uint8_t *payload, int len, float *level);
/* Pops the oldest queued sound (0 when none). The queue holds a second's worth and drops the oldest past that. */
int hcu_link_take_sound(hcu_link_sound *out);
/* Parses one SOUND payload into out[0..max); returns the row count, or -1 for a malformed payload. */
int hcu_link_parse_sound(const uint8_t *payload, int len, hcu_link_sound *out, int max);
int hcu_link_parse_damage(const uint8_t *payload, int len, hcu_link_damage *out);

int hcu_link_encode(uint8_t *dst, int cap, int type, const uint8_t *payload,
	int payload_len, uint16_t sequence);
int hcu_link_decode(const uint8_t *packet, int size, int *type,
	const uint8_t **payload, int *payload_len, uint16_t *sequence);

int hcu_link_usb_wrap(uint8_t *dst, int cap, const uint8_t *h6, int h6_len);
/* Pull one UNFLoader datagram out of a stream buffer. Returns the H6 size,
 * or 0 if a whole packet is not yet available, or -1 if the header is junk. */
int hcu_link_usb_pull(uint8_t *buf, int *len, uint8_t *h6, int h6_cap);

int hcu_link_put_string(uint8_t *dst, int cap, const char *text);
int hcu_link_encode_hello(uint8_t *dst, int cap, const char *build, uint16_t seq);
int hcu_link_encode_input(uint8_t *dst, int cap, uint32_t frame, uint16_t seq);
int hcu_link_encode_list(uint8_t *dst, int cap, uint16_t seq);
int hcu_link_encode_join(uint8_t *dst, int cap, uint32_t id, uint16_t seq);
int hcu_link_encode_leave(uint8_t *dst, int cap, uint16_t seq);
int hcu_link_encode_name(uint8_t *dst, int cap, const char *name, uint16_t seq);
int hcu_link_encode_control(uint8_t *dst, int cap, const hcu_link_control *control,
	uint16_t seq);

const char *hcu_link_kind_label(int kind);
int hcu_link_parse_games(const uint8_t *payload, int len, hcu_link_game *out, int cap);
int hcu_link_parse_load(const uint8_t *payload, int len, char *map, int map_cap,
	int *teams, int *team, char *token, int token_cap);
int hcu_link_parse_self(const uint8_t *payload, int len, hcu_link_self *self,
	float *health, float *shields);

void hcu_link_reset(void);
void hcu_link_set_status(const char *text);
enum hcu_link_state hcu_link_state(void);
const char *hcu_link_status(void);
int hcu_link_games(const hcu_link_game **games);
int hcu_link_take_load(char *map, int map_cap, int *teams, int *team);
const char *hcu_link_load_token(void);
unsigned hcu_link_load_engine(void);
int hcu_link_latest_self(hcu_link_self *self);
int hcu_link_in_lobby(void);
/* Session scoreboard. marks bits stick across packets in one connection:
 * 1 both players at zero, 2 the other player scored, 4 that player left. */
int hcu_link_score_count(void);
int hcu_link_score_marks(void);
int hcu_link_score_at(int index, char *name, int cap, int *score, int *local_player);
int hcu_link_score_pose(int index, float *x, float *y, float *z);
void hcu_link_set_resume(const char *token);
const char *hcu_link_resume(void);

/* Link counters for telemetry (cumulative since reset; the *_max fields hold the largest value since the last
 * hcu_link_stats_get with reset_max). Counted in every build: they cost a few adds per packet. */
typedef struct hcu_link_stats {
	uint32_t rx_bytes;          /* bytes received from the socket */
	uint32_t packets;           /* H6 packets decoded */
	uint32_t player_tables;     /* OBJECTS tables accepted (a new serial) */
	uint32_t self_packets;      /* SELF/FRAME packets accepted */
	uint32_t world_tables;      /* WORLD_OBJECTS tables accepted */
	uint32_t sound_packets;
	uint32_t control_tables;    /* PLAYER_CONTROL tables */
	uint32_t rejected;          /* player/world tables refused (old serial, bad length, non-finite) */
	uint32_t seq_skips;         /* H6 sequence numbers never seen (the companion's dropped sends) */
	uint32_t seq_reorders;      /* H6 sequence numbers older than the newest seen */
	uint32_t send_blocked;      /* sends that would block */
	uint32_t tx_dropped;        /* outbound packets refused by the full queue */
	uint32_t tx_replaced;       /* unsent controls overwritten by a newer one */
	uint32_t tx_depth_max;      /* outbound queue depth */
	uint32_t apply_cycles;      /* EE cycles in the online tick (correction, proxies, remotes) */
	uint32_t corrections;       /* local-body corrections applied (new SELF serial) */
	uint32_t correction_mm_sum;
	uint32_t correction_mm_max;
	uint32_t snaps;             /* corrections that snapped */
	uint32_t row_writes;        /* local player-table rows seen (no longer written onto the unit) */
	uint32_t row_write_mm_max;  /* largest distance between that row and the unit */
	uint32_t remote_ahead;      /* remote-player ticks drawn past the newest place (carried on) */
	uint32_t remote_held;       /* remote-player ticks held still (no newer place) */
	uint32_t remote_jerk_mm_max;     /* a remote player's drawn place: largest second difference a tick */
	uint32_t remote_raw_jerk_mm_max; /* the same for the latest table's place (what was drawn before smoothing) */
} hcu_link_stats;
void hcu_link_stats_get(hcu_link_stats *out, int reset_max);
void hcu_link_stats_note_rx(uint32_t bytes);
void hcu_link_stats_note_send_blocked(void);
void hcu_link_stats_note_sequence(uint16_t sequence);
void hcu_link_stats_note_apply(uint32_t cycles);
void hcu_link_stats_note_correction(float distance, int snapped);
void hcu_link_stats_note_row_write(float distance);
/* One console tick of the watched remote player: its HCU_INTERP_* mode and the second differences (world units). */
void hcu_link_stats_note_remote(int mode, float jerk, float raw_jerk);

/* Feed one decoded H6 packet from the Link. Version other than 2 drops the session
 * back to waiting. Returns 0 on accept, -1 on a bad header version. */
int hcu_link_ingest(int type, const uint8_t *payload, int len);

void hcu_link_queue_hello(const char *build);
void hcu_link_queue_list(void);
void hcu_link_queue_join(uint32_t id);
void hcu_link_queue_leave(void);
void hcu_link_queue_name(const char *name);
void hcu_link_queue_input(uint32_t frame);
void hcu_link_queue_control(const hcu_link_control *control);
/* Copy the next outbound H6 packet. Returns its size, or 0. */
int hcu_link_take_outbound(uint8_t *dst, int cap);

int hcu_link_net_prepare(void);
int hcu_link_net_start(const char *host, unsigned port);
/* Close the socket and leave DEV9, NETMAN, SMAP and lwIP resident. */
void hcu_link_net_disconnect(void);
/* Socket plus lwIP. Used immediately before the LoadExec IOP reset. */
void hcu_link_net_stop(void);
int hcu_link_net_failed(void);
void hcu_link_net_pump(void);
/* Telemetry bring-up: 1 once the stack has an address (static or a DHCP lease). */
int hcu_link_net_up(void);
/* 1 once DEV9/NETMAN/SMAP and lwIP are loaded (by a match's link, never by telemetry). */
int hcu_link_net_drivers_loaded(void);
/* Advance DEV9/NETMAN/SMAP/lwIP and the address only; never opens the directory connection. */
void hcu_link_net_pump_until_address(void);
/* Called by hcu_link_net_stop before lwIP is torn down (telemetry closes its socket). */
void hcu_link_net_on_stop(void (*fn)(void));
void hcu_online_service_frame(void);
void hcu_online_set_paused(int paused);

/* Set by the gameplay ELF's chain argv. The menu launch writes them too. */
extern int hcu_chain_online;
extern char hcu_chain_link_host[16];
extern unsigned hcu_chain_link_port;

#endif
