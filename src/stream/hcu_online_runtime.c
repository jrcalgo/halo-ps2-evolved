#include <stdlib.h>
#include <string.h>
#include <math.h>
#if defined(HCU_ONLINE_WORLD_PROBE) && HCU_ONLINE_WORLD_PROBE
#include <stdio.h>
#endif
/* cseries and the game headers declare strnlen and random with the Xbox
 * signatures. newlib already declared them above; hide the Xbox names. */
#define strnlen halo_online_hide_strnlen
#define random halo_online_hide_random
#include "cseries.h"
#include "game/game.h"
#include "game/players.h"
#include "game/game_engine.h"
#include "objects/objects.h"
#include "effects/player_effects.h"
#include "camera/observer.h"
#include "camera/director.h"
#include "items/weapons.h"
#include "units/units.h"
#include "units/unit_control_data.h"
#undef strnlen
#undef random

/* struct tag_iterator (source/cache/cache_files.h): 20 bytes, walked with tag_iterator_next. */
struct hcu_tag_iterator { unsigned char reserved0[4]; long absolute_index; unsigned char reserved8[8]; long group_tag; };
void tag_iterator_new(struct hcu_tag_iterator *iterator, long group_tag);
long tag_iterator_next(struct hcu_tag_iterator *iterator);
char *tag_get_name(long tag_index);
void unit_network_add_weapon(long unit_index, long weapon_index, short slot);
void unit_network_forget_weapon(long unit_index, short slot);
#include "stream/hcu_link.h"
#include "stream/hcu_online_predict.h"
#include "stream/hcu_online_interp.h"
#include "stream/hcu_online_pose.h"
#include "stream/hcu_snapshot_bank.h"

#include <string.h>

static hcu_online_body s_body;
static int s_body_ready;
static int s_tick_hook;
static int s_paused;
static hcu_link_control s_action;
static uint32_t s_local_world_serial;

void hcu_online_set_paused(int paused)
{
	s_paused = paused ? 1 : 0;
}

static uint32_t hcu_online_view_tick(void);
#if defined(HALO_PS2_TELEMETRY) && HALO_PS2_TELEMETRY
static void test_aim(hcu_link_control *control);
#endif

void hcu_online_note_action(struct player_action const *action)
{
	if (!hcu_chain_online || !action || s_paused) return;
	s_action.tick = (uint32_t)game_time_get();
	s_action.local_player = 0;
	s_action.flags = action->control_flags;
	s_action.yaw = action->desired_facing.yaw;
	s_action.pitch = action->desired_facing.pitch;
	s_action.throttle_i = action->throttle.i;
	s_action.throttle_j = action->throttle.j;
	s_action.trigger = action->primary_trigger;
	s_action.weapon = (int8_t)action->desired_weapon_index;
	s_action.grenade = (int8_t)action->desired_grenade_index;
	s_action.zoom = (int8_t)action->desired_zoom_level;
	s_action.view_tick = hcu_online_view_tick();
#if defined(HALO_PS2_TELEMETRY) && HALO_PS2_TELEMETRY
	test_aim(&s_action);
#endif
	hcu_link_queue_control(&s_action);
}

static long s_local_unit_index = -1;

static struct object_datum *local_object(void)
{
	long player_index = local_player_get_player_index(0);
	struct player_datum *player = player_try_and_get(player_index);
	s_local_unit_index = -1;
	if (!player || player->unit_index == -1) return NULL;
	s_local_unit_index = player->unit_index;
	return object_try_and_get(player->unit_index);
}

/* The Link's position for the console's unit. A plain write of the position leaves the unit's map location, node matrices
 * and so the camera where the unit was (a respawn, a teleporter or a vehicle left the console's view standing still while
 * its unit was elsewhere), so a jump goes through the engine's own move; the small corrections of a walking unit stay plain
 * writes, as the engine's physics moves a unit between ticks. */
static uint32_t online_cycles(void)
{
#if defined(_EE)
	uint32_t c;
	__asm__ volatile("mfc0 %0, $9" : "=r"(c));
	return c;
#else
	return 0u;
#endif
}

static void place_local(struct object_datum *object, float x, float y, float z)
{
	float dx = x - object->object.position.x, dy = y - object->object.position.y, dz = z - object->object.position.z;
	if (s_local_unit_index != -1 && dx * dx + dy * dy + dz * dz > 1.0f) {
		real_point3d point;
		point.x = x; point.y = y; point.z = z;
		object_set_position(s_local_unit_index, &point, NULL, NULL);
		return;
	}
	object->object.position.x = x;
	object->object.position.y = y;
	object->object.position.z = z;
}

/* The host says the console's player is dead (after it was seen alive): the console's unit then takes the engine's own
 * death (animation, death camera, the player's respawn), instead of walking on at zero health until the host respawns it. */
static int s_host_seen_alive;
static int s_host_dead;
static int s_host_alive_now;

/* The engine asks this when the console's player is dead (game_engine_should_spawn_player): 1 = wait, the host still has the
 * player dead; 2 = spawn now, the host has it alive again; 0 = the engine's own rule (not in a match, or never seen alive). */
/* A death the host decided for the console's player (the engine then counts it only: no suicide, no message). */
int halo_ps2_online_quiet_death(long player_index)
{
	(void)player_index;
	return hcu_chain_online && s_host_dead;
}

int halo_ps2_online_respawn_gate(long player_index)
{
	(void)player_index;
	if (!hcu_chain_online) return 0;
	if (s_host_dead) return 1;
	if (s_host_seen_alive && s_host_alive_now) return 2;
	return 0;
}

static void lock_local_damage(void)
{
	struct object_datum *object;
	if (!hcu_chain_online) return;
	if (s_host_dead) return;
	object = local_object();
	if (object)
		object->object.damage_flags |= (1u << _object_cannot_take_damage_bit);
}

static void apply_damage(void);
static void apply_loadout(void);
static void apply_sounds(void);
static void apply_aim(void);
static void apply_proxies(struct object_datum *local, const hcu_link_player_state *players, int player_count);

/* Telemetry builds: the largest EE cycles of each part of apply_tick over 150 calls, printed to the log (the LINK
 * record carries only the total). */
#if defined(HALO_PS2_TELEMETRY) && HALO_PS2_TELEMETRY
enum { COST_DAMAGE, COST_LOADOUT, COST_SOUNDS, COST_AIM, COST_PROXIES, COST_REST, COST_PARTS };
static uint32_t s_cost_max[COST_PARTS], s_cost_at;
static unsigned s_cost_calls;
#define COST_MARK(part) do { uint32_t now_ = online_cycles(); if (now_ - s_cost_at > s_cost_max[part]) \
	s_cost_max[part] = now_ - s_cost_at; s_cost_at = now_; } while (0)
static void cost_report(void)
{
	int k;
	if (++s_cost_calls < 150u) return;
	{
		extern uint32_t hcu_online_echoes_skipped(void);
		printf("HALO_PS2_LOCAL online-cost max_us damage=%u loadout=%u sounds=%u aim=%u proxies=%u rest=%u echoes=%u\n",
			(unsigned)(s_cost_max[0] / 295u), (unsigned)(s_cost_max[1] / 295u), (unsigned)(s_cost_max[2] / 295u),
			(unsigned)(s_cost_max[3] / 295u), (unsigned)(s_cost_max[4] / 295u), (unsigned)(s_cost_max[5] / 295u),
			(unsigned)hcu_online_echoes_skipped());
	}
	for (k = 0; k < COST_PARTS; ++k) s_cost_max[k] = 0;
	s_cost_calls = 0;
}
#else
#define COST_MARK(part) ((void)0)
#define cost_report() ((void)0)
#endif

static void apply_tick_parts(void);

/* Remote players at the render clock (hcu_online_interp.c): what the proxies are placed at and the far copies drawn at.
 * The local player's row is passed through as it came. */
static hcu_online_interp s_interp;

/* The companion's tick the other players are drawn at: the companion widens its hit reports' look-back by how far this
 * is behind it (step 6 of the responsiveness plan). */
static uint32_t hcu_online_view_tick(void)
{
	return s_interp.valid && s_interp.clock > 0.f ? (uint32_t)s_interp.clock : 0u;
}
static uint32_t s_interp_serial;
static long s_interp_time = -1;
static hcu_link_player_state s_smoothed[HCU_LINK_PLAYERS_MAX];
static int s_smoothed_count = -1;
/* the watched remote (the nearest to the local player: the one being looked at and fought) for the jerk counters: its
 * last two drawn and raw places */
static struct { uint32_t unit_id; int have; float drawn[2][3], raw[2][3]; } s_watch;

#if defined(HALO_PS2_TELEMETRY) && HALO_PS2_TELEMETRY
/* Test aid (telemetry builds, L2 held): the sent control looks at the centre of the nearest remote player where this
 * console draws it, from the first-person camera. Hits then measure aiming at what the screen shows. */
int hcu_input_bridge_test_aim_held(void);
static void test_aim(hcu_link_control *control)
{
	struct observer_result const *camera;
	float best = 0.f, dx, dy, dz;
	int i, pick = -1;
	if (!hcu_input_bridge_test_aim_held() || s_smoothed_count <= 0) return;
	camera = observer_get_camera(0);
	if (!camera) return;
	for (i = 0; i < s_smoothed_count; ++i) {
		float d2;
		if (s_smoothed[i].local || !s_smoothed[i].alive || s_smoothed[i].unit_id == 0xffffffffu) continue;
		dx = s_smoothed[i].x - camera->position.x;
		dy = s_smoothed[i].y - camera->position.y;
		d2 = dx * dx + dy * dy;
		if (pick < 0 || d2 < best) { pick = i; best = d2; }
	}
	if (pick < 0) return;
	dx = s_smoothed[pick].x - camera->position.x;
	dy = s_smoothed[pick].y - camera->position.y;
	dz = s_smoothed[pick].z + 0.3f - camera->position.z; /* within a 0.7 wu body whether its origin is feet or centre */
	control->yaw = atan2f(dy, dx);
	control->pitch = atan2f(dz, sqrtf(dx * dx + dy * dy));
}
#endif

static float second_difference(float now[3], float history[2][3])
{
	float dx = now[0] - 2.f * history[1][0] + history[0][0], dy = now[1] - 2.f * history[1][1] + history[0][1],
		dz = now[2] - 2.f * history[1][2] + history[0][2];
	return sqrtf(dx * dx + dy * dy + dz * dz);
}

static const hcu_link_player_state *smooth_players(uint32_t serial, const hcu_link_player_state *players, int count)
{
	long now = game_time_get();
	int i, ticked = 0, watch = -1;
	float watch_d2 = 0.f;
	if (count > HCU_LINK_PLAYERS_MAX) count = HCU_LINK_PLAYERS_MAX;
	for (i = 0; i < count; ++i) {
		if (!players[i].local) continue;
		{
			int j;
			for (j = 0; j < count; ++j) {
				float dx = players[j].x - players[i].x, dy = players[j].y - players[i].y, d2 = dx * dx + dy * dy;
				if (players[j].local || !players[j].alive || players[j].unit_id == 0xffffffffu) continue;
				if (watch < 0 || d2 < watch_d2) { watch = j; watch_d2 = d2; }
			}
		}
		break;
	}
	if (s_interp_time >= 0 && now > s_interp_time) {
		long ran = now - s_interp_time;
		hcu_online_interp_advance(&s_interp, (float)(ran > 30 ? 30 : ran));
		ticked = 1;
	}
	s_interp_time = now;
	if (serial && serial != s_interp_serial) {
		hcu_online_interp_push(&s_interp, hcu_link_player_tick(), players, count);
		s_interp_serial = serial;
	}
	for (i = 0; i < count; ++i) {
		hcu_link_player_state *out = &s_smoothed[i];
		int mode;
		*out = players[i];
		if (players[i].local || !players[i].alive) continue;
		mode = hcu_online_interp_place(&s_interp, players[i].unit_id, &out->x, &out->y, &out->z, &out->yaw);
		if (ticked && i == watch) {
			float drawn[3], raw[3];
			drawn[0] = out->x; drawn[1] = out->y; drawn[2] = out->z;
			raw[0] = players[i].x; raw[1] = players[i].y; raw[2] = players[i].z;
			if (s_watch.unit_id != players[i].unit_id || mode == HCU_INTERP_NONE) s_watch.have = 0;
			s_watch.unit_id = players[i].unit_id;
			/* a respawn or teleporter is not a jerk */
			if (s_watch.have >= 1) {
				float dx = raw[0] - s_watch.raw[1][0], dy = raw[1] - s_watch.raw[1][1];
				if (dx * dx + dy * dy > HCU_INTERP_TELEPORT * HCU_INTERP_TELEPORT) s_watch.have = 0;
			}
			if (s_watch.have >= 2)
				hcu_link_stats_note_remote(mode, second_difference(drawn, s_watch.drawn), second_difference(raw, s_watch.raw));
			memcpy(s_watch.drawn[0], s_watch.drawn[1], sizeof s_watch.drawn[0]);
			memcpy(s_watch.raw[0], s_watch.raw[1], sizeof s_watch.raw[0]);
			memcpy(s_watch.drawn[1], drawn, sizeof drawn);
			memcpy(s_watch.raw[1], raw, sizeof raw);
			if (s_watch.have < 2) s_watch.have++;
		}
	}
	s_smoothed_count = count;
	return s_smoothed;
}

static void apply_tick(void)
{
#if defined(HALO_PS2_TELEMETRY) && HALO_PS2_TELEMETRY
	s_cost_at = online_cycles();
#endif
	apply_tick_parts();
	COST_MARK(COST_REST);
	cost_report();
}

static void apply_tick_parts(void)
{
	struct object_datum *object;
	hcu_link_self self;
	const hcu_link_player_state *players;
	uint32_t world_serial;
	int player_count, i;
	if (!hcu_chain_online) return;
	object = local_object();
	apply_damage();
	COST_MARK(COST_DAMAGE);
	apply_loadout();
	COST_MARK(COST_LOADOUT);
	apply_sounds();
	COST_MARK(COST_SOUNDS);
	apply_aim();
	COST_MARK(COST_AIM);
	player_count = hcu_link_player_snapshot(&world_serial, &players);
	players = smooth_players(world_serial, players, player_count);
	apply_proxies(object, players, player_count);
	COST_MARK(COST_PROXIES);
	if (object && TEST_FLAG(object->object.damage_flags, _object_dead_bit)) object = NULL; /* a corpse is left alone until the engine respawns the player */
	if (object && world_serial && world_serial != s_local_world_serial) {
		for (i = 0; i < player_count; ++i) {
			if (!players[i].local) continue;
			if (players[i].alive) {
				/* The row is the companion's pose now, not at a tick the console has a history for: writing it onto
				 * the unit undid the local tick ten times a second (up to 20 cm, docs/reports/online-responsiveness-
				 * baseline-2026-11-18.md). Position comes only from SELF through hcu_online_body_correct; the row's
				 * distance is still counted, to see how far the two disagree. */
				{
					float dx = players[i].x - object->object.position.x, dy = players[i].y - object->object.position.y,
						dz = players[i].z - object->object.position.z;
					hcu_link_stats_note_row_write(sqrtf(dx * dx + dy * dy + dz * dz));
				}
				object->object.body_vitality = players[i].health;
				object->object.shield_vitality = players[i].shields;
			} else {
				object->object.body_vitality = 0.f;
				object->object.shield_vitality = 0.f;
			}
			s_local_world_serial = world_serial;
			break;
		}
	}
	if (!hcu_link_latest_self(&self)) return;
	#if defined(HCU_ONLINE_WORLD_PROBE) && HCU_ONLINE_WORLD_PROBE
	{
		static unsigned ticks;
		static int last_alive = -1;
		if (self.alive != last_alive || (++ticks % 120u) == 0u) {
			printf("HALO_PS2_PROBE tick n=%u alive=%d obj=%d pos=%.1f,%.1f,%.1f gt=%ld\n", ticks, (int)self.alive,
				object ? 1 : 0, object ? (double)object->object.position.x : 0.0,
				object ? (double)object->object.position.y : 0.0, object ? (double)object->object.position.z : 0.0,
				(long)game_time_get());
			{
				struct observer_result const *cam = observer_get_camera(0);
				if (cam) printf("HALO_PS2_PROBE camera pos=%.1f,%.1f,%.1f fwd=%.2f,%.2f,%.2f\n", (double)cam->position.x,
					(double)cam->position.y, (double)cam->position.z, (double)cam->forward.i, (double)cam->forward.j,
					(double)cam->forward.k);
			}
			last_alive = self.alive;
		}
	}
	#endif
	if (!s_body_ready) {
		hcu_online_body_reset(&s_body);
		s_body_ready = 1;
	}
	if (object) {
		s_body.x = object->object.position.x;
		s_body.y = object->object.position.y;
		s_body.z = object->object.position.z;
		s_body.vx = object->object.translational_velocity.i;
		s_body.vy = object->object.translational_velocity.j;
		s_body.vz = object->object.translational_velocity.k;
	}
	#if defined(HCU_ONLINE_WORLD_PROBE) && HCU_ONLINE_WORLD_PROBE
	{
		static long last_death_print = -100;
		long gt = game_time_get();
		if (!self.alive && gt - last_death_print >= 6) {
			struct player_datum *pd = player_try_and_get(local_player_get_player_index(0));
			last_death_print = gt;
			printf("HALO_PS2_PROBE death gt=%ld obj=%d dead_bit=%d unit=%ld persp=%d timer=%ld deaths=%d\n", gt, object ? 1 : 0,
				object ? (TEST_FLAG(object->object.damage_flags, _object_dead_bit) ? 1 : 0) : -1, pd ? (long)pd->unit_index : -2L,
				(int)director_get_perspective(0), pd ? (long)pd->respawn_timer : -1L, pd ? (int)pd->statistics.deaths : -1);
			{
				wchar_t wide[96];
				char narrow[96];
				int ok = pd ? (int)game_engine_get_state_message(local_player_get_player_index(0), wide, 96) : -1, i;
				for (i = 0; i < 95 && ok > 0 && wide[i]; ++i) narrow[i] = (char)(wide[i] < 127 ? wide[i] : '?');
				narrow[i < 95 ? i : 95] = 0;
				if (ok <= 0) narrow[0] = 0;
				printf("HALO_PS2_PROBE death-message ok=%d text=\"%s\"\n", ok, narrow);
			}
		}
	}
	#endif
	hcu_online_body_record(&s_body, (uint32_t)game_time_get());
	s_host_dead = !self.alive && s_host_seen_alive;
	s_host_alive_now = self.alive;
	if (self.alive) s_host_seen_alive = 1;
	if (!self.alive) {
		static long kill_flagged_tick = -1000;
		long now = game_time_get();
		s_body.alive = 0;
		s_body.snap = 1;
		if (object && s_host_dead && !TEST_FLAG(object->object.damage_flags, _object_dead_bit)) {
			/* The engine's own death, flagged once (again only if it has not taken effect for two seconds): every flagging is
			 * a kill the engine handles, with its message and respawn penalty, which showed as "committed suicide" over and
			 * over while the host still had the player dead. No statistics: the host keeps the score. */
			if (now - kill_flagged_tick > 60) {
				object->object.damage_flags &= ~FLAG(_object_cannot_take_damage_bit);
				unit_kill_no_statistics(s_local_unit_index);
				kill_flagged_tick = now;
			}
		}
		if (object) {
			object->object.body_vitality = 0.f;
			object->object.shield_vitality = 0.f;
			object->object.translational_velocity.i = 0.f;
			object->object.translational_velocity.j = 0.f;
			object->object.translational_velocity.k = 0.f;
		}
		return;
	}
	{
		const uint32_t serial_before = s_body.last_serial;
		const float bx = s_body.x, by = s_body.y, bz = s_body.z;
		const int snapped = hcu_online_body_correct(&s_body, &self);
		if (s_body.last_serial != serial_before && !self.in_vehicle) {
			const float dx = s_body.x - bx, dy = s_body.y - by, dz = s_body.z - bz;
			hcu_link_stats_note_correction(sqrtf(dx * dx + dy * dy + dz * dz), snapped);
		}
	}
	if (!object) return;
	place_local(object, s_body.x, s_body.y, s_body.z);
	object->object.translational_velocity.i = s_body.vx;
	object->object.translational_velocity.j = s_body.vy;
	object->object.translational_velocity.k = s_body.vz;
	object->object.body_vitality = s_body.health;
	object->object.shield_vitality = s_body.shields;
	object->object.damage_flags |= (1u << _object_cannot_take_damage_bit);
}

void hcu_online_after_objects(void)
{
	uint32_t t0;
	if (!hcu_chain_online) return;
	s_tick_hook = 1;
	t0 = online_cycles();
	apply_tick();
	hcu_link_stats_note_apply(online_cycles() - t0);
}

static unsigned s_remote_count;
#if defined(HCU_ONLINE_WORLD_PROBE) && HCU_ONLINE_WORLD_PROBE
static unsigned s_remote_probe_rows;
#endif

void hcu_online_note_remote_count(unsigned count)
{
	s_remote_count = count;
}


/* A tag's name hash (the host sends it for an object's definition: the console's tag table is not in the host's
 * order). Case and the path separator do not count. */
static unsigned long name_hash(const char *name)
{
	unsigned long crc = 0xFFFFFFFFul;
	for (; name && *name; name++) {
		unsigned char c = (unsigned char)*name;
		int bit;
		if (c >= 'A' && c <= 'Z') c = (unsigned char)(c + 32);
		if (c == '/') c = '\\';
		crc ^= c;
		for (bit = 0; bit < 8; bit++)
			crc = (crc >> 1) ^ (0xEDB88320ul & (0ul - (crc & 1ul)));
	}
	return ~crc & 0xFFFFFFFFul;
}

/* The loaded object tag (biped, vehicle, weapon, equipment, projectile) with that name hash, NONE if the map has
 * none. The table is made once per tag table. */
#if defined(HCU_ONLINE_WORLD_PROBE) && HCU_ONLINE_WORLD_PROBE
static unsigned s_world_probe_rows;
#endif
/* A damage effect the Link's player took: the console runs no damage of its own online, so the Link names the effect by
 * its tag's name hash and the console plays it through the engine's player effects (screen flash, shake, rumble, and the
 * indicators the HUD lights). */
static uint32_t s_damage_seen;

/* Cached (a full scan hashed every damage tag's name: 0.5 ms a hit); made again when the first damage tag changes. */
static long damage_tag_by_hash(unsigned long hash)
{
	enum { CACHE = 16 };
	static unsigned long cache_hash[CACHE];
	static long cache_tag[CACHE];
	static int cache_count, cache_next;
	static long cache_for_first = -1;
	static char const *cache_for_name;
	struct hcu_tag_iterator it;
	long tag, found = NONE;
	int i;
	tag_iterator_new(&it, 'jpt!');
	tag = tag_iterator_next(&it);
	if (tag != cache_for_first || (tag != NONE && tag_get_name(tag) != cache_for_name)) {
		cache_count = cache_next = 0;
		cache_for_first = tag;
		cache_for_name = tag != NONE ? tag_get_name(tag) : (char const *)0;
	}
	for (i = 0; i < cache_count; ++i)
		if (cache_hash[i] == hash) return cache_tag[i];
	for (; tag != NONE; tag = tag_iterator_next(&it)) {
		char const *name = tag_get_name(tag);
		if (name && name_hash(name) == hash) { found = tag; break; }
	}
	i = cache_count < CACHE ? cache_count++ : cache_next++ % CACHE;
	cache_hash[i] = hash; cache_tag[i] = found;
	return found;
}

static void apply_damage(void)
{
	hcu_link_damage damage;
	struct player_effect_port_event event;
	long tag;
	if (!hcu_link_take_damage(&s_damage_seen, &damage)) return;
	tag = damage_tag_by_hash((unsigned long)damage.definition);
	#if defined(HCU_ONLINE_WORLD_PROBE) && HCU_ONLINE_WORLD_PROBE
	printf("HALO_PS2_PROBE damage serial=%u hash=%08x tag=%ld scale=%.2f total=%.1f ind=%u\n", damage.serial,
		(unsigned)damage.definition, tag, (double)damage.scale, (double)damage.total_damage, (unsigned)damage.indicators);
	#endif
	if (tag == NONE) return;
	memset(&event, 0, sizeof event);
	event.definition_index = tag;
	event.scale = damage.scale;
	event.total_damage = damage.total_damage;
	event.direction.i = damage.dx;
	event.direction.j = damage.dy;
	event.direction.k = damage.dz;
	event.indicators = damage.indicators;
	player_effect_port_apply_event(local_player_get_player_index(0), &event);
}

static long object_tag_by_hash(unsigned long hash)
{
	enum { TABLE_MAX = 192 };
	static unsigned long table_hash[TABLE_MAX];
	static long table_tag[TABLE_MAX];
	static int table_count;
	static char const *table_for_name;
	static long table_for_first = -1;
	static const long groups[5] = { 'bipd', 'vehi', 'weap', 'eqip', 'proj' };
	int i;
	if (!hash) return NONE;
	/* The table is made again when the first biped tag is another tag (a map was loaded). */
	{
		struct hcu_tag_iterator probe;
		long first;
		tag_iterator_new(&probe, 'bipd');
		first = tag_iterator_next(&probe);
		if (first != table_for_first || (first != NONE && tag_get_name(first) != table_for_name)) {
			int g;
			table_count = 0;
			table_for_first = first;
			table_for_name = first != NONE ? tag_get_name(first) : (char const *)0;
			for (g = 0; g < 5; ++g) {
				struct hcu_tag_iterator it;
				long tag;
				tag_iterator_new(&it, groups[g]);
				for (tag = tag_iterator_next(&it); tag != NONE && table_count < TABLE_MAX; tag = tag_iterator_next(&it)) {
					char const *name = tag_get_name(tag);
					if (!name) continue;
					table_hash[table_count] = name_hash(name);
					table_tag[table_count] = tag;
					++table_count;
				}
			}
		}
	}
	for (i = 0; i < table_count; ++i)
		if (table_hash[i] == hash) return table_tag[i];
	return NONE;
}

/* ---- Stand-in bipeds for the nearest remote players.
 * A remote player the console draws as a copy of its own skeleton cannot walk, aim or hold a weapon of its own. The nearest
 * few are instead real engine bipeds, driven each tick by the host's control record for that player (packet 79: throttle,
 * aim, crouch/jump, held weapon) through the same unit_control the engine's players use, so the engine animates them.
 * The host's position is the truth: the stand-in's own physics walks it, and a drift is pulled back. Everyone else, and a
 * player whose biped could not be made, stays a copy (the remote loop below skips only the stand-in's players). */
#define PROXY_MAX 8
#define PROXY_NEAR 40.f
#define PROXY_KEEP 50.f
#define PROXY_CORPSE_TICKS 90
struct proxy_slot {
	uint32_t unit_id;
	long unit_index, weapon_index;
	uint32_t weapon_hash;
	long died_at;
	uint8_t used, dying;
};
static struct proxy_slot s_proxies[PROXY_MAX];
static long s_proxy_definition = NONE;

static struct unit_datum *proxy_unit(const struct proxy_slot *slot)
{
	return slot->used && slot->unit_index != NONE ? unit_try_and_get(slot->unit_index) : NULL;
}

/* Whether the player with that host unit id is drawn by a live stand-in (a corpse is the engine's, drawn as it lies). */
static int proxy_live(uint32_t unit_id)
{
	int i;
	for (i = 0; i < PROXY_MAX; ++i)
		if (s_proxies[i].used && s_proxies[i].unit_id == unit_id && proxy_unit(&s_proxies[i])) return 1;
	return 0;
}

static void proxy_release(struct proxy_slot *slot)
{
	if (slot->used && slot->unit_index != NONE && unit_try_and_get(slot->unit_index)) object_delete(slot->unit_index);
	memset(slot, 0, sizeof *slot);
	slot->unit_index = slot->weapon_index = NONE;
}

/* The proxy's team, for the engine's allegiance checks (aim assist's targets are enemies only: aim_assist.c).
 * A unit made with no team counts as everyone's enemy, so teammates pulled the console's aim as enemies did.
 * The console's own player has its engine's team, not the host's numbering, so the host's teams are compared:
 * a remote on the console player's host team (its own row) takes the console player's engine team, any other
 * a different one. In free for all every player has a host team of its own, so all are enemies. */
static void proxy_team(long unit_index, const hcu_link_player_state *remote, const hcu_link_player_state *players,
	int player_count)
{
	struct player_datum *me = player_try_and_get(local_player_get_player_index(0));
	struct object_datum *object = object_try_and_get(unit_index);
	int j, my_host_team = -1;
	short mine, team;
	if (!me || !object) return;
	for (j = 0; j < player_count; ++j) if (players[j].local) { my_host_team = players[j].team; break; }
	mine = me->team_index;
	if (my_host_team >= 0 && remote->team == my_host_team) team = mine;
	else team = mine == 0 ? 1 : 0;
	object->object.owner_team_index = team;
}

static long proxy_new(const hcu_link_player_state *remote)
{
	struct object_placement_data data;
	unsigned v = remote->armor_rgb565;
	long unit_index;
	float c, s;
	object_placement_data_new(&data, s_proxy_definition, NONE);
	data.position.x = remote->x; data.position.y = remote->y; data.position.z = remote->z + 0.05f;
	c = cosf(remote->yaw); s = sinf(remote->yaw);
	data.forward.i = c; data.forward.j = s; data.forward.k = 0.f;
	data.up.i = 0.f; data.up.j = 0.f; data.up.k = 1.f;
	if (v) {
		real_rgb_color tint;
		int k;
		tint.red = (float)((v >> 11) & 31u) / 31.f;
		tint.green = (float)((v >> 5) & 63u) / 63.f;
		tint.blue = (float)(v & 31u) / 31.f;
		for (k = 0; k < NUMBER_OF_OBJECT_CHANGE_COLORS; ++k) data.change_colors[k] = tint;
	}
	unit_index = object_new(&data);
	/* Without this the engine's unit update zeroes the throttle and control flags every tick (a unit nobody controls stands
	 * still, looking where it faces): players get it at spawn. */
	if (unit_index != NONE) unit_set_actively_controlled(unit_index, TRUE);
	return unit_index;
}

/* The held weapon: a new weapon object of the host's tag in the stand-in's hands (the one it held is dropped from the world). */
static void proxy_hold(struct proxy_slot *slot, uint32_t hash)
{
	long tag;
	struct object_placement_data data;
	long weapon;
	if (hash == slot->weapon_hash) return;
	slot->weapon_hash = hash;
	if (slot->weapon_index != NONE && object_try_and_get(slot->weapon_index)) object_delete(slot->weapon_index);
	slot->weapon_index = NONE;
	if (!hash) return;
	tag = object_tag_by_hash(hash);
	if (tag == NONE) return;
	object_placement_data_new(&data, tag, NONE);
	weapon = object_new(&data);
	if (weapon == NONE) return;
	if (!unit_add_weapon_to_inventory(slot->unit_index, weapon, TRUE)) { object_delete(weapon); return; }
	slot->weapon_index = weapon;
}

/* Pull the stand-in toward the host's place: a small error a fraction a tick as a plain write (the engine's physics moves a
 * unit between ticks), a jump through the engine's own move so its location and node matrices follow. */
static void proxy_place(long unit_index, const hcu_link_player_state *remote)
{
	struct object_datum *object = object_try_and_get(unit_index);
	float dx, dy, dz, d2;
	if (!object) return;
	dx = remote->x - object->object.position.x;
	dy = remote->y - object->object.position.y;
	dz = remote->z - object->object.position.z;
	d2 = dx * dx + dy * dy + dz * dz;
	/* The target is the render clock's place (smooth_players), not the latest table: taken as it is. Far off (a
	 * respawn, a proxy just made) it is set through the engine, which moves the unit's cluster too. */
	if (d2 > 4.f) {
		real_point3d point;
		point.x = remote->x; point.y = remote->y; point.z = remote->z;
		object_set_position(unit_index, &point, NULL, NULL);
	} else {
		object->object.position.x = remote->x;
		object->object.position.y = remote->y;
		object->object.position.z = remote->z;
	}
}

/* Stage 2 of the remote animation work: movement, aim, crouch, jump and the held weapon. The trigger, grenade, melee, reload,
 * action and weapon-swap inputs are masked until the firing stage. */
#define PROXY_ALLOWED_FLAGS (FLAG(_unit_control_crouch_modifier_bit) | FLAG(_unit_control_jump_bit) | \
	FLAG(_unit_control_integrated_light_bit) | FLAG(_unit_control_exact_facing_bit) | \
	FLAG(_unit_control_look_dont_turn_bit) | FLAG(_unit_control_force_alert_bit))

static void proxy_drive(struct proxy_slot *slot, const hcu_link_player_control *control)
{
	struct unit_control_data data;
	float cp, sp, c, s;
	memset(&data, 0, sizeof data);
	data.animation_state = _unit_animation_state_in_combat;
	data.aiming_speed = 0;
	data.control_flags = (word)(control->control_flags & PROXY_ALLOWED_FLAGS);
	data.weapon_index = control->weapon_slot >= 0 && control->weapon_slot < MAXIMUM_WEAPONS_PER_UNIT ? control->weapon_slot : NONE;
	data.grenade_index = NONE;
	data.zoom_level = NONE;
	data.throttle.i = (float)control->throttle_i / 127.f;
	data.throttle.j = (float)control->throttle_j / 127.f;
	data.throttle.k = 0.f;
	data.primary_trigger = 0.f;
	cp = cosf(control->pitch); sp = sinf(control->pitch);
	c = cosf(control->yaw); s = sinf(control->yaw);
	data.aiming_vector.i = cp * c; data.aiming_vector.j = cp * s; data.aiming_vector.k = sp;
	data.looking_vector = data.aiming_vector;
	data.facing_vector.i = c; data.facing_vector.j = s; data.facing_vector.k = 0.f;
	unit_control(slot->unit_index, &data);
}

static void apply_proxies(struct object_datum *local, const hcu_link_player_state *players, int player_count)
{
	uint32_t control_serial;
	const hcu_link_player_control *controls;
	int control_count = hcu_link_player_controls(&control_serial, &controls);
	long now = game_time_get();
	int i, j;
	struct { float d2; int index; } pick[PROXY_MAX];
	int picked = 0;
	if (!hcu_chain_online) return;
	if (local) s_proxy_definition = local->definition_index;
	/* retire: a proxy whose unit is gone, whose player left, or a corpse that lay long enough */
	for (i = 0; i < PROXY_MAX; ++i) {
		struct proxy_slot *slot = &s_proxies[i];
		const hcu_link_player_state *remote = NULL;
		if (!slot->used) continue;
		if (!proxy_unit(slot)) { memset(slot, 0, sizeof *slot); slot->unit_index = slot->weapon_index = NONE; continue; }
		for (j = 0; j < player_count; ++j) if (players[j].unit_id == slot->unit_id) { remote = &players[j]; break; }
		if (slot->dying) {
			if (now - slot->died_at > PROXY_CORPSE_TICKS) proxy_release(slot);
			continue;
		}
		if (!remote) { proxy_release(slot); continue; }
		if (!remote->alive) {
			/* the engine's own death, no statistics (the unit is no player's), then it lies for a while */
			slot->dying = 1;
			slot->died_at = now;
			unit_kill_no_statistics(slot->unit_index);
			continue;
		}
	}
	if (!local || s_proxy_definition == NONE) return;
	/* choose: the nearest remote players alive, within range (those that already have one a little farther) */
	for (j = 0; j < player_count; ++j) {
		const hcu_link_player_state *remote = &players[j];
		float dx = remote->x - local->object.position.x, dy = remote->y - local->object.position.y;
		float dz = remote->z - local->object.position.z, d2 = dx * dx + dy * dy + dz * dz, limit;
		int have = 0, k;
		if (!remote->alive || remote->local || remote->unit_id == 0xffffffffu) continue;
		for (k = 0; k < PROXY_MAX; ++k) if (s_proxies[k].used && s_proxies[k].unit_id == remote->unit_id) have = 1;
		limit = have ? PROXY_KEEP : PROXY_NEAR;
		if (d2 > limit * limit) continue;
		if (picked < PROXY_MAX) { pick[picked].d2 = d2; pick[picked].index = j; ++picked; }
		else {
			int worst = 0;
			for (k = 1; k < picked; ++k) if (pick[k].d2 > pick[worst].d2) worst = k;
			if (d2 < pick[worst].d2) { pick[worst].d2 = d2; pick[worst].index = j; }
		}
	}
	/* a proxy whose player is no longer among the nearest goes back to being a copy */
	for (i = 0; i < PROXY_MAX; ++i) {
		int keep = 0;
		if (!s_proxies[i].used || s_proxies[i].dying) continue;
		for (j = 0; j < picked; ++j) if (players[pick[j].index].unit_id == s_proxies[i].unit_id) keep = 1;
		if (!keep) proxy_release(&s_proxies[i]);
	}
	for (j = 0; j < picked; ++j) {
		const hcu_link_player_state *remote = &players[pick[j].index];
		struct proxy_slot *slot = NULL;
		const hcu_link_player_control *control = NULL;
		int k;
		for (k = 0; k < PROXY_MAX; ++k) if (s_proxies[k].used && s_proxies[k].unit_id == remote->unit_id) slot = &s_proxies[k];
		for (k = 0; k < control_count; ++k) if (controls[k].unit_id == remote->unit_id) control = &controls[k];
		if (!slot) {
			long unit_index;
			for (k = 0; k < PROXY_MAX && s_proxies[k].used; ++k) {}
			if (k == PROXY_MAX || !control) continue;
			unit_index = proxy_new(remote);
			if (unit_index == NONE) continue;
			slot = &s_proxies[k];
			memset(slot, 0, sizeof *slot);
			slot->used = 1; slot->unit_id = remote->unit_id; slot->unit_index = unit_index; slot->weapon_index = NONE;
			#if defined(HCU_ONLINE_WORLD_PROBE) && HCU_ONLINE_WORLD_PROBE
			printf("HALO_PS2_PROBE proxy new unit=%u console=%ld at=%.1f,%.1f,%.1f\n", (unsigned)remote->unit_id, unit_index,
				(double)remote->x, (double)remote->y, (double)remote->z);
			#endif
		}
		if (!control) continue;
		proxy_team(slot->unit_index, remote, players, player_count);
		proxy_hold(slot, control->weapon_hash);
		proxy_place(slot->unit_index, remote);
		proxy_drive(slot, control);
	}
}

/* The red reticle: the host's autoaim level for the console's player replaces the engine's own while AIM packets keep
 * arriving (a silent link, or no match, gives the engine's back). */
void halo_ps2_remote_autoaim_set(real level);
static void apply_aim(void)
{
	static uint32_t seen;
	static long last_tick = -1000;
	float level;
	uint32_t count = hcu_link_aim(&level);
	long now = game_time_get();
	#if defined(HCU_ONLINE_WORLD_PROBE) && HCU_ONLINE_WORLD_PROBE
	{
		static float shown = -1.f;
		if (count && level != shown) { shown = level; printf("HALO_PS2_PROBE aim level=%.2f count=%u\n", (double)level, (unsigned)count); }
	}
	#endif
	if (count != seen) { seen = count; last_tick = now; }
	halo_ps2_remote_autoaim_set(count && now - last_tick <= 15 ? (real)level : -1.0f);
}

/* The sound or looping sound tag with that name hash, NONE when the map has none (kept, so a sound this map lacks is
 * not searched for again). A small cache: a fight uses a handful of sounds, and a miss scans the tag names once. */
static long sound_tag_by_hash(uint32_t hash, int looping)
{
	enum { CACHE = 64 };
	static uint32_t cache_hash[CACHE];
	static long cache_tag[CACHE];
	static uint8_t cache_loop[CACHE];
	static int cache_count, cache_next;
	static char const *cache_for_name;
	static long cache_for_first = -1;
	struct hcu_tag_iterator it;
	long tag, found = NONE;
	int i;
	/* The cache is made again when the first sound tag is another tag (a map was loaded). */
	tag_iterator_new(&it, 'snd!');
	tag = tag_iterator_next(&it);
	if (tag != cache_for_first || (tag != NONE && tag_get_name(tag) != cache_for_name)) {
		cache_count = cache_next = 0;
		cache_for_first = tag;
		cache_for_name = tag != NONE ? tag_get_name(tag) : (char const *)0;
	}
	for (i = 0; i < cache_count; ++i)
		if (cache_hash[i] == hash && cache_loop[i] == (uint8_t)looping) return cache_tag[i];
	tag_iterator_new(&it, looping ? 'lsnd' : 'snd!');
	for (tag = tag_iterator_next(&it); tag != NONE; tag = tag_iterator_next(&it)) {
		char const *name = tag_get_name(tag);
		if (name && (uint32_t)name_hash(name) == hash) { found = tag; break; }
	}
	i = cache_count < CACHE ? cache_count++ : cache_next++ % CACHE;
	cache_hash[i] = hash; cache_tag[i] = found; cache_loop[i] = (uint8_t)looping;
	return found;
}

/* What the Link's host heard that the console's engine did not play (other players' gunfire, footsteps, explosions, a
 * vehicle's engine): impulses play once from their place; a loop is refreshed each time the host sends it and stopped
 * when the host says so, or when it has not been refreshed for 20 ticks (an object that went away sends no stop). */
void halo_ps2_remote_sound_impulse(long definition_index, real_point3d const *position, real scale);
void halo_ps2_remote_sound_loop(long definition_index, long identifier, boolean stop, boolean started, boolean alternate,
	real_point3d const *position, real fade_time);
#define REMOTE_LOOPS 16
#define REMOTE_LOOP_EXPIRY_TICKS 20
/* Starting a sound costs ~150 us of EE (its BSP location, then the sound engine): 12 a tick while the console fired
 * cost 1.7 ms a frame (docs/reports/online-responsiveness-baseline-2026-11-18.md). Impulses past the budget are dropped,
 * not kept: a gunshot heard a tick late is wrong, and rows come nearest first. */
#define REMOTE_SOUNDS_PER_TICK 4
/* The console's own impulses of the last half second: the host hears the console's rounds strike too and sends the
 * same sound back a round trip later. A remote impulse of a tag the console played within 3 m that recently is that
 * echo, and is not played again. */
#define LOCAL_IMPULSES 16
#define LOCAL_IMPULSE_TICKS 15
#define LOCAL_IMPULSE_DISTANCE 3.f
static struct { long tag, tick; float x, y, z; } s_local_impulses[LOCAL_IMPULSES];
static unsigned s_local_impulse_next;
static uint32_t s_echoes_skipped;

void hcu_online_note_local_impulse(long definition_index, real_point3d const *position)
{
	unsigned slot;
	if (!hcu_chain_online || !position) return;
	slot = s_local_impulse_next++ % LOCAL_IMPULSES;
	s_local_impulses[slot].tag = definition_index;
	s_local_impulses[slot].tick = game_time_get();
	s_local_impulses[slot].x = position->x;
	s_local_impulses[slot].y = position->y;
	s_local_impulses[slot].z = position->z;
}

uint32_t hcu_online_echoes_skipped(void)
{
	return s_echoes_skipped;
}

static int local_echo(long tag, float x, float y, float z, long now)
{
	unsigned i;
	for (i = 0; i < LOCAL_IMPULSES; ++i) {
		float dx = s_local_impulses[i].x - x, dy = s_local_impulses[i].y - y, dz = s_local_impulses[i].z - z;
		if (s_local_impulses[i].tag != tag || now - s_local_impulses[i].tick > LOCAL_IMPULSE_TICKS ||
			now < s_local_impulses[i].tick) continue;
		if (dx * dx + dy * dy + dz * dz <= LOCAL_IMPULSE_DISTANCE * LOCAL_IMPULSE_DISTANCE) return 1;
	}
	return 0;
}
#define REMOTE_SOUND_SAME_DISTANCE 2.f
static struct { uint32_t source; long tag; long last; real_point3d position; uint8_t used, alternate; } s_remote_loops[REMOTE_LOOPS];

static void remote_loop_stop(int slot, real fade)
{
	halo_ps2_remote_sound_loop(s_remote_loops[slot].tag, (long)(0x70000000u | (unsigned)slot), TRUE, TRUE,
		s_remote_loops[slot].alternate != 0, NULL, fade);
	s_remote_loops[slot].used = 0;
}

static void apply_sounds(void)
{
	hcu_link_sound sound;
	long now = game_time_get();
	int played = 0, i, started_count = 0;
	struct { uint32_t hash; float x, y, z; } started[REMOTE_SOUNDS_PER_TICK];
	for (i = 0; i < REMOTE_LOOPS; ++i)
		if (s_remote_loops[i].used && now - s_remote_loops[i].last > REMOTE_LOOP_EXPIRY_TICKS) remote_loop_stop(i, 0.f);
	while (hcu_link_take_sound(&sound)) {
		real_point3d position;
		long tag;
		int over = played >= REMOTE_SOUNDS_PER_TICK;
		position.x = sound.x; position.y = sound.y; position.z = sound.z;
		if (sound.kind == HCU_LINK_SOUND_IMPULSE) {
			int same = 0;
			if (over) continue;
			/* Many rounds striking one wall in a tick sound as one: the same sound within 2 m plays once. */
			for (i = 0; i < started_count; ++i) {
				float dx = started[i].x - sound.x, dy = started[i].y - sound.y, dz = started[i].z - sound.z;
				if (started[i].hash == sound.definition &&
					dx * dx + dy * dy + dz * dz < REMOTE_SOUND_SAME_DISTANCE * REMOTE_SOUND_SAME_DISTANCE) { same = 1; break; }
			}
			if (same) continue;
			++played;
			started[started_count].hash = sound.definition;
			started[started_count].x = sound.x; started[started_count].y = sound.y; started[started_count].z = sound.z;
			++started_count;
			tag = sound_tag_by_hash(sound.definition, 0);
			#if defined(HCU_ONLINE_WORLD_PROBE) && HCU_ONLINE_WORLD_PROBE
			printf("HALO_PS2_PROBE sound impulse hash=%08x tag=%ld scale=%u at=%.1f,%.1f,%.1f\n", (unsigned)sound.definition,
				tag, (unsigned)sound.scale, (double)sound.x, (double)sound.y, (double)sound.z);
			#endif
			if (tag != NONE && local_echo(tag, sound.x, sound.y, sound.z, now)) { s_echoes_skipped++; continue; }
			if (tag != NONE) halo_ps2_remote_sound_impulse(tag, &position, (real)sound.scale / 255.f);
			continue;
		}
		{
			int slot = -1, free_slot = -1;
			for (i = 0; i < REMOTE_LOOPS; ++i) {
				if (s_remote_loops[i].used && s_remote_loops[i].source == sound.source) { slot = i; break; }
				if (!s_remote_loops[i].used && free_slot < 0) free_slot = i;
			}
			if (sound.kind == HCU_LINK_SOUND_STOP) {
				if (slot >= 0) remote_loop_stop(slot, sound.fade);
				continue;
			}
			/* Past the budget a playing loop is only kept alive (its place is moved by the next refresh); a new one waits
			 * for the host's next refresh. */
			if (over) {
				if (slot >= 0) s_remote_loops[slot].last = now;
				continue;
			}
			++played;
			tag = sound_tag_by_hash(sound.definition, 1);
			#if defined(HCU_ONLINE_WORLD_PROBE) && HCU_ONLINE_WORLD_PROBE
			if (slot < 0) printf("HALO_PS2_PROBE sound loop hash=%08x tag=%ld source=%u\n", (unsigned)sound.definition, tag,
				(unsigned)sound.source);
			#endif
			if (tag == NONE) continue;
			if (slot < 0) {
				if (free_slot < 0) continue;
				slot = free_slot;
				s_remote_loops[slot].used = 1; s_remote_loops[slot].source = sound.source;
				s_remote_loops[slot].tag = tag; s_remote_loops[slot].alternate = sound.alternate;
				halo_ps2_remote_sound_loop(tag, (long)(0x70000000u | (unsigned)slot), FALSE, FALSE, sound.alternate != 0,
					&position, 0.f);
			} else {
				halo_ps2_remote_sound_loop(tag, (long)(0x70000000u | (unsigned)slot), FALSE, TRUE, sound.alternate != 0,
					&position, 0.f);
			}
			s_remote_loops[slot].last = now;
			s_remote_loops[slot].position = position;
		}
	}
}

/* The weapons, ammunition and grenades the Link's player carries: the host has applied the game's rules, so the console's
 * unit takes them over. Changes act once, when the Link's copy changes (a pickup the console made itself stays until the
 * Link's copy shows the same, not snapped back a round trip early); the rounds follow the Link's whenever the trigger is
 * not held (while it is, the console's own count is ahead of the Link's by the round trip). */
static uint32_t s_loadout_seen;
static uint32_t s_loadout_prev_def[4];
static int s_loadout_prev_valid;
static int s_loadout_prev_current;
static uint8_t s_loadout_prev_grenades[2];

static void apply_loadout(void)
{
	hcu_link_loadout lo;
	struct unit_datum *unit;
	long unit_index;
	int slot;
	if (!hcu_link_take_loadout(&s_loadout_seen, &lo)) return;
	{
		struct player_datum *player = player_try_and_get(local_player_get_player_index(0));
		if (!player || player->unit_index == NONE) return;
		unit_index = player->unit_index;
	}
	unit = unit_try_and_get(unit_index);
	if (!unit) return;
	for (slot = 0; slot < 4; ++slot) {
		long have = unit->unit.weapon_object_indices[slot];
		struct weapon_datum *weapon = have == NONE ? NULL : weapon_try_and_get(have);
		int changed = !s_loadout_prev_valid || s_loadout_prev_def[slot] != lo.slot[slot].definition;
		if (changed) {
			long tag = lo.slot[slot].definition ? object_tag_by_hash((unsigned long)lo.slot[slot].definition) : NONE;
			if (lo.slot[slot].definition && tag == NONE) { s_loadout_prev_def[slot] = lo.slot[slot].definition; continue; }
			if (!lo.slot[slot].definition) {
				if (weapon) { unit_network_forget_weapon(unit_index, (short)slot); object_delete(have); weapon = NULL; }
			} else if (!weapon || weapon->definition_index != tag) {
				struct object_placement_data placement;
				long made;
				if (weapon) { unit_network_forget_weapon(unit_index, (short)slot); object_delete(have); weapon = NULL; }
				object_placement_data_new(&placement, tag, unit_index);
				made = object_new(&placement);
				if (made != NONE && object_get(made)->object.type == _object_type_weapon) {
					unit_network_add_weapon(unit_index, made, (short)slot);
					weapon = weapon_try_and_get(made);
				} else if (made != NONE) {
					object_delete(made);
				}
			}
			s_loadout_prev_def[slot] = lo.slot[slot].definition;
			#if defined(HCU_ONLINE_WORLD_PROBE) && HCU_ONLINE_WORLD_PROBE
			printf("HALO_PS2_PROBE loadout-slot slot=%d hash=%08x console_now=%ld(def=%ld)\n", slot, (unsigned)lo.slot[slot].definition,
				unit->unit.weapon_object_indices[slot], weapon ? weapon->definition_index : -1L);
			#endif
		}
		if (weapon && weapon->weapon.primary_trigger < 0.1f) {
			weapon->weapon.magazines[0].rounds_loaded = lo.slot[slot].loaded;
			weapon->weapon.magazines[0].rounds_total = lo.slot[slot].total;
			weapon->weapon.heat = lo.slot[slot].heat;
		}
	}
	if (!s_loadout_prev_valid || s_loadout_prev_current != lo.current) {
		if (lo.current >= 0 && lo.current < 4 && unit->unit.weapon_object_indices[lo.current] != NONE)
			unit->unit.desired_weapon_index = lo.current;
		s_loadout_prev_current = lo.current;
	}
	if (!s_loadout_prev_valid || s_loadout_prev_grenades[0] != lo.grenades[0])
		unit->unit.grenade_counts[0] = (char)lo.grenades[0];
	if (!s_loadout_prev_valid || s_loadout_prev_grenades[1] != lo.grenades[1])
		unit->unit.grenade_counts[1] = (char)lo.grenades[1];
	s_loadout_prev_grenades[0] = lo.grenades[0];
	s_loadout_prev_grenades[1] = lo.grenades[1];
	s_loadout_prev_valid = 1;
	#if defined(HCU_ONLINE_WORLD_PROBE) && HCU_ONLINE_WORLD_PROBE
	{
		static unsigned n;
		if ((n++ % 4u) == 0u)
			printf("HALO_PS2_PROBE loadout ccur=%d cdes=%d serial=%u cur=%d gren=%u,%u s0=%08x:%d/%d s1=%08x:%d/%d\n", (int)unit->unit.current_weapon_index, (int)unit->unit.desired_weapon_index, lo.serial, (int)lo.current,
				(unsigned)lo.grenades[0], (unsigned)lo.grenades[1], (unsigned)lo.slot[0].definition,
				(int)lo.slot[0].loaded, (int)lo.slot[0].total, (unsigned)lo.slot[1].definition,
				(int)lo.slot[1].loaded, (int)lo.slot[1].total);
	}
	#endif
}


void hcu_online_publish_remotes(halo_ps2_frame_snapshot *snapshot)
{
	#if defined(HCU_ONLINE_WORLD_PROBE) && HCU_ONLINE_WORLD_PROBE
	{
		static unsigned calls;
		if ((++calls % 30u) == 0u) {
			printf("HALO_PS2_PROBE publish calls=%u\n", calls);
			{
				hcu_snapshot_bank_stats st;
				hcu_snapshot_bank_get_stats(&st);
				printf("HALO_PS2_PROBE bank commits=%u rejects=%u refusals=%u overflows=%u pins=%u\n", (unsigned)st.commits,
					(unsigned)st.commit_rejects, (unsigned)st.write_refusals, (unsigned)st.object_overflows, (unsigned)st.read_pins_active);
			}
			if (snapshot && snapshot->view_count)
				printf("HALO_PS2_PROBE snapcam views=%u pos=%.1f,%.1f,%.1f fwd=%.2f,%.2f,%.2f\n", (unsigned)snapshot->view_count,
					(double)snapshot->views[0].camera.position[0], (double)snapshot->views[0].camera.position[1],
					(double)snapshot->views[0].camera.position[2], (double)snapshot->views[0].camera.forward[0],
					(double)snapshot->views[0].camera.forward[1], (double)snapshot->views[0].camera.forward[2]);
		}
	}
	#endif
	const hcu_link_player_state *players;
	const hcu_link_world_object *world_objects;
	const halo_ps2_frame_object *template;
	uint32_t serial, object_serial;
	int listed = hcu_link_player_snapshot(&serial, &players);
	if (s_smoothed_count == listed) players = s_smoothed; /* the far copies at the render clock too */
	int world_count = hcu_link_world_snapshot(&object_serial, &world_objects);
	int i;
	unsigned accepted = 0;
	unsigned source;
	unsigned base_object_count;
	#if defined(HCU_ONLINE_WORLD_PROBE) && HCU_ONLINE_WORLD_PROBE
	if (listed > 0 && s_remote_probe_rows < 5u)
		printf("HALO_PS2_PROBE world-in listed=%d serial=%u online=%d views=%u objects=%u refs=%u failed=%d\n",
			listed, serial, hcu_chain_online, snapshot ? snapshot->view_count : 0u,
			snapshot ? snapshot->object_count : 0u,
			snapshot ? snapshot->view_ref_count : 0u, hcu_link_net_failed());
	#endif
	if (!hcu_chain_online || !snapshot ||
		snapshot->view_count != 1 || hcu_link_net_failed()) return;
	(void)serial;
	(void)object_serial;
	base_object_count = snapshot->object_count;
	source = snapshot->views[0].unit_object;
	#if defined(HCU_ONLINE_WORLD_PROBE) && HCU_ONLINE_WORLD_PROBE
	if (s_remote_probe_rows < 5u)
		printf("HALO_PS2_PROBE world-source slot=%u type=%d resource=%u resource-count=%u\n",
			source, source < snapshot->object_count ? snapshot->objects[source].type : -1,
			source < snapshot->object_count ? snapshot->objects[source].resource_slot : 0xffffu,
			snapshot->resource_count);
	#endif
	template = NULL;
	if (source < snapshot->object_count) {
		const halo_ps2_frame_object *candidate = &snapshot->objects[source];
		if (candidate->type == _object_type_biped &&
			candidate->resource_slot < snapshot->resource_count)
			template = candidate;
	}
	for (i = 0; template && i < listed; ++i) {
		const hcu_link_player_state *remote = &players[i];
		int slot = -1;
		halo_ps2_frame_object_id id;
		halo_ps2_frame_object *object;
		unsigned v;
		unsigned bone;
		uint16_t source_palette_first = template->palette_first;
		uint16_t source_palette_count = template->palette_count;
		float c, s;
		if (!remote->alive || remote->local || remote->unit_id == 0xffffffffu) continue;
		if (proxy_live(remote->unit_id)) continue; /* a stand-in biped of the engine's own draws this player */
		if (snapshot->object_count >= HALO_PS2_FRAME_MAX_OBJECTS ||
			snapshot->view_ref_count + snapshot->view_count > HALO_PS2_FRAME_MAX_VIEW_REFS)
			break;
		if (source_palette_count &&
			((unsigned)source_palette_first + source_palette_count > snapshot->palette_count ||
			 (unsigned)snapshot->palette_count + source_palette_count > HALO_PS2_FRAME_MAX_PALETTE))
			break;
		if (!isfinite(template->world.scale) || template->world.scale == 0.f)
			break;
		id.index = 0x80000000u | (remote->unit_id & 0xffffu);
		id.generation = remote->unit_id >> 16;
		if (hcu_snapshot_bank_intern_object(snapshot, id, &slot) != 0 || slot < 0) break;
		/* Never replace a local CE datum if a host identity hashes into the
		 * local index namespace. */
		if ((unsigned)slot < base_object_count) continue;
		object = &snapshot->objects[slot];
		/* The local map's live biped supplies a verified model and node pose.
		 * The authoritative unit identity and transform come from OpenCE. */
		*object = *template;
		object->id = id;
		/* the template is the console's own biped: its armour colour is the console player's, not this player's */
		object->armor_rgb565 = remote->armor_rgb565;
		object->flags &= (uint16_t)~HALO_PS2_FRAME_OBJECT_INVISIBLE;
		object->attachment_count = 0;
		object->attachment_first = 0;
		object->world.position[0] = remote->x;
		object->world.position[1] = remote->y;
		object->world.position[2] = remote->z;
		c = cosf(remote->yaw); s = sinf(remote->yaw);
		object->world.forward[0] = c; object->world.forward[1] = s;
		object->world.left[0] = -s; object->world.left[1] = c;
		object->world.forward[2] = 0.f; object->world.left[2] = 0.f;
		object->world.up[0] = 0.f; object->world.up[1] = 0.f;
		object->world.up[2] = 1.f;
		if (source_palette_count) {
			object->palette_first = snapshot->palette_count;
			for (bone = 0; bone < source_palette_count; ++bone)
				hcu_online_relocate_pose(&template->world, &object->world,
					&snapshot->palette[source_palette_first + bone],
					&snapshot->palette[object->palette_first + bone]);
			snapshot->palette_count = (uint16_t)(snapshot->palette_count + source_palette_count);
		}
		for (v = 0; v < snapshot->view_count; ++v) {
			snapshot->view_refs[snapshot->view_ref_count++] = (uint16_t)slot;
			snapshot->views[v].view_ref_count++;
		}
		accepted++;
	}
	/* Mirror the authoritative native object table into the normal C3 frame
	 * snapshot. Model tags are resolved locally from this map's object
	 * definitions; network identities never become resource IDs. */
	if (world_count > 0 && object_serial) {
		for (i = 0; i < world_count; ++i) {
			const hcu_link_world_object *remote = &world_objects[i];
			struct object_definition *definition;
			uint32_t model_id;
			uint16_t resource = HALO_PS2_FRAME_NONE_U16;
			int slot = -1, duplicate_player = 0;
			unsigned r, v;
			halo_ps2_frame_object *object;
			halo_ps2_frame_object_id id;
			float c, sn, scale = remote->scale;
			if (remote->type == _object_type_biped) {
				int p;
				for (p = 0; p < listed; ++p)
					if (players[p].unit_id == remote->id) { duplicate_player = 1; break; }
				if (duplicate_player) continue;
			}
			if (snapshot->object_count >= HALO_PS2_FRAME_MAX_OBJECTS ||
				snapshot->view_ref_count + snapshot->view_count > HALO_PS2_FRAME_MAX_VIEW_REFS)
				break;
			/* remote->definition is a hash of the host's tag name: the console's tag table is not in the host's order. */
			{
				long tag = object_tag_by_hash((unsigned long)remote->definition);
				#if defined(HCU_ONLINE_WORLD_PROBE) && HCU_ONLINE_WORLD_PROBE
				if (s_world_probe_rows < 40u) {
					s_world_probe_rows++;
					printf("HALO_PS2_PROBE world-obj i=%d id=%u type=%u hash=%08x tag=%ld pos=%.1f,%.1f,%.1f\n",
						i, remote->id, (unsigned)remote->type, (unsigned)remote->definition, tag,
						(double)remote->x, (double)remote->y, (double)remote->z);
				}
				#endif
				#if defined(HCU_ONLINE_WORLD_PROBE) && HCU_ONLINE_WORLD_PROBE
				if (remote->type == _object_type_projectile) {
					static unsigned seen;
					if (seen++ < 40u)
						printf("HALO_PS2_PROBE proj-in id=%u hash=%08x tag=%ld model=%ld\n", remote->id, (unsigned)remote->definition, tag,
							tag == NONE ? -2L : (long)object_definition_get(tag)->object.model.index);
				}
				#endif
				if (tag == NONE) continue;
				definition = object_definition_get(tag);
			}
			if (!definition || definition->object.model.index == NONE) continue;
			model_id = (uint32_t)definition->object.model.index;
			for (r = 0; r < snapshot->resource_count; ++r)
				if (snapshot->resources[r].id == model_id) { resource = (uint16_t)r; break; }
			if (resource == HALO_PS2_FRAME_NONE_U16) {
				if (snapshot->resource_count >= HALO_PS2_FRAME_MAX_RESOURCES) continue;
				resource = snapshot->resource_count++;
				snapshot->resources[resource].id = model_id;
				snapshot->resources[resource].generation = snapshot->map_generation;
			}
			id.index = 0x40000000u | (remote->id & 0x3fffffffu);
			id.generation = remote->generation;
			if (hcu_snapshot_bank_intern_object(snapshot, id, &slot) != 0 || slot < 0) continue;
			if ((unsigned)slot < base_object_count) continue;
			object = &snapshot->objects[slot];
			memset(object, 0, sizeof *object);
			object->id = id;
			object->definition_index = remote->definition;
			object->type = (int16_t)remote->type;
			object->flags = (uint16_t)remote->flags;
			object->resource_slot = resource;
			/* The host has no bounds field and this may be a larger model than
			 * the local biped. Zero disables sphere culling for unknown bounds. */
			object->render_radius = 0.f;
			c = cosf(remote->yaw); sn = sinf(remote->yaw);
			object->world.position[0] = remote->x;
			object->world.position[1] = remote->y;
			object->world.position[2] = remote->z;
			/* Unit axes and the scale in its own field (the bank rejects a zero scale, which dropped every frame once a
			 * world object was mirrored: the console's 3D view froze while the HUD ran). */
			object->world.scale = scale;
			object->world.forward[0] = c; object->world.forward[1] = sn;
			object->world.left[0] = -sn; object->world.left[1] = c;
			object->world.up[2] = 1.f;
			if (remote->health <= 0.f && remote->type == _object_type_biped)
				object->flags |= HALO_PS2_FRAME_OBJECT_INVISIBLE;
			for (v = 0; v < snapshot->view_count; ++v) {
				snapshot->view_refs[snapshot->view_ref_count++] = (uint16_t)slot;
				snapshot->views[v].view_ref_count++;
			}
			accepted++;
			#if defined(HCU_ONLINE_WORLD_PROBE) && HCU_ONLINE_WORLD_PROBE
			if (remote->type == _object_type_projectile && snapshot->view_count) {
				static unsigned shown;
				float dx = remote->x - snapshot->views[0].camera.position[0], dy = remote->y - snapshot->views[0].camera.position[1],
					dz = remote->z - snapshot->views[0].camera.position[2];
				if (shown++ < 400u)
					printf("HALO_PS2_PROBE projectile id=%u hash=%08x dist=%.1f res=%u\n", remote->id, (unsigned)remote->definition,
						(double)sqrtf(dx * dx + dy * dy + dz * dz), (unsigned)resource);
			}
			#endif
		}
	}
	s_remote_count = accepted;
	#if defined(HCU_ONLINE_WORLD_PROBE) && HCU_ONLINE_WORLD_PROBE
	if (s_remote_probe_rows++ < 5u)
		printf("HALO_PS2_PROBE world-out accepted=%u objects=%u refs=%u\n",
			accepted, snapshot->object_count, snapshot->view_ref_count);
	#endif
}

#if defined(HALO_PS2_TELEMETRY) && HALO_PS2_TELEMETRY
/* Step 1's check (telemetry builds): each frame, how far the local unit moved beyond what its own velocity explains
 * (position change minus the mean of the two frames' velocities times the ticks run). The link's correction is the
 * only thing that moves the unit from outside its physics; a jump with no correction that frame is unexplained by
 * the link. Logged every 300 frames: frames, frames over 50 mm, the largest, and how many of those had a correction. */
static void local_jump_check(void)
{
	static long last_unit = -1, last_time, frames, over, over_corrected, teleports;
	static float last_x, last_y, last_z, last_vx, last_vy, last_vz, max_mm;
	static uint32_t last_corrections;
	struct player_datum *player = player_try_and_get(local_player_get_player_index(0));
	struct object_datum *object;
	hcu_link_stats stats;
	uint32_t corrections;
	long now = game_time_get();
	hcu_link_stats_get(&stats, 0);
	corrections = stats.corrections;
	if (!player || player->unit_index == -1 || !(object = object_try_and_get(player->unit_index))) {
		last_unit = -1;
		return;
	}
	if (player->unit_index == last_unit && now > last_time) {
		float ticks = (float)(now - last_time);
		float ex = (last_vx + object->object.translational_velocity.i) * 0.5f * ticks;
		float ey = (last_vy + object->object.translational_velocity.j) * 0.5f * ticks;
		float ez = (last_vz + object->object.translational_velocity.k) * 0.5f * ticks;
		float dx = object->object.position.x - last_x - ex, dy = object->object.position.y - last_y - ey;
		float dz = object->object.position.z - last_z - ez;
		float mm = sqrtf(dx * dx + dy * dy + dz * dz) * 1000.f;
		frames++;
		if (mm > 2000.f) teleports++; /* a respawn or a teleporter */
		else {
			if (mm > max_mm) max_mm = mm;
			if (mm > 50.f) {
				over++;
				if (corrections != last_corrections) over_corrected++;
			}
		}
		if (frames % 300 == 0)
			printf("HALO_PS2_LOCAL local-jump frames=%ld over50mm=%ld with_correction=%ld max_mm=%.0f teleports=%ld\n",
				frames, over, over_corrected, (double)max_mm, teleports);
	}
	if (now != last_time || player->unit_index != last_unit) {
		last_unit = player->unit_index;
		last_time = now;
		last_x = object->object.position.x; last_y = object->object.position.y; last_z = object->object.position.z;
		last_vx = object->object.translational_velocity.i;
		last_vy = object->object.translational_velocity.j;
		last_vz = object->object.translational_velocity.k;
		last_corrections = corrections;
	}
}
#endif

void hcu_online_service_frame(void)
{
	if (!hcu_chain_online) return;
	{
		extern void (*halo_ps2_local_impulse_hook)(long definition_index, real_point3d const *position);
		halo_ps2_local_impulse_hook = hcu_online_note_local_impulse;
	}
	hcu_link_net_pump();
	if (!s_tick_hook) {
		const uint32_t t0 = online_cycles();
		apply_tick();
		hcu_link_stats_note_apply(online_cycles() - t0);
	}
	s_tick_hook = 0;
	lock_local_damage();
	hcu_link_net_pump();
#if defined(HALO_PS2_TELEMETRY) && HALO_PS2_TELEMETRY
	local_jump_check();
#endif
}
