#include <stdlib.h>
#include <string.h>
/* cseries and the game headers declare strnlen and random with the Xbox
 * signatures. newlib already declared them above; hide the Xbox names. */
#define strnlen halo_online_hide_strnlen
#define random halo_online_hide_random
#include "cseries.h"
#include "game/game.h"
#include "game/players.h"
#include "objects/objects.h"
#undef strnlen
#undef random

#include "stream/hcu_link.h"
#include "stream/hcu_online_predict.h"
#include "stream/hcu_snapshot_bank.h"

#include <string.h>

static hcu_online_body s_body;
static int s_body_ready;
static int s_tick_hook;
static int s_paused;
static hcu_link_control s_action;
static uint32_t s_frames;

void hcu_online_set_paused(int paused)
{
	s_paused = paused ? 1 : 0;
}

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
	hcu_link_queue_control(&s_action);
}

static struct object_datum *local_object(void)
{
	long player_index = local_player_get_player_index(0);
	struct player_datum *player = player_try_and_get(player_index);
	if (!player || player->unit_index == -1) return NULL;
	return object_try_and_get(player->unit_index);
}

static void lock_local_damage(void)
{
	struct object_datum *object;
	if (!hcu_chain_online || hcu_link_score_count() <= 0) return;
	object = local_object();
	if (object)
		object->object.damage_flags |= (1u << _object_cannot_take_damage_bit);
}

static void apply_tick(void)
{
	struct object_datum *object;
	hcu_link_self self;
	if (!hcu_chain_online || !hcu_link_latest_self(&self)) return;
	object = local_object();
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
	hcu_online_body_record(&s_body, (uint32_t)game_time_get());
	if (!self.alive) {
		s_body.alive = 0;
		return;
	}
	hcu_online_body_correct(&s_body, &self);
	if (!object) return;
	object->object.position.x = s_body.x;
	object->object.position.y = s_body.y;
	object->object.position.z = s_body.z;
	object->object.translational_velocity.i = s_body.vx;
	object->object.translational_velocity.j = s_body.vy;
	object->object.translational_velocity.k = s_body.vz;
	object->object.body_vitality = s_body.health;
	object->object.shield_vitality = s_body.shields;
	object->object.damage_flags |= (1u << _object_cannot_take_damage_bit);
}

void hcu_online_after_objects(void)
{
	if (!hcu_chain_online) return;
	s_tick_hook = 1;
	apply_tick();
}

static unsigned s_remote_count;

void hcu_online_note_remote_count(unsigned count)
{
	s_remote_count = count;
}

void hcu_online_publish_remotes(halo_ps2_frame_snapshot *snapshot)
{
	int listed = hcu_link_score_count();
	int i;
	unsigned accepted = 0;
	if (!hcu_chain_online || !snapshot || listed <= 0) return;
	for (i = 0; i < listed && accepted < HCU_ONLINE_DRAW_CAP; ++i) {
		char name[32];
		int score = 0, local = 0, slot = -1;
		float x = 0.f, y = 0.f, z = 0.f;
		halo_ps2_frame_object_id id;
		halo_ps2_frame_object *object;
		if (!hcu_link_score_at(i, name, (int)sizeof name, &score, &local) || local)
			continue;
		if (!hcu_online_remote_accepted(accepted)) break;
		if (!hcu_link_score_pose(i, &x, &y, &z)) continue;
		(void)name;
		(void)score;
		id.index = 0x4000u + accepted;
		id.generation = 1;
		if (hcu_snapshot_bank_intern_object(snapshot, id, &slot) != 0) return;
		if (slot < 0 || (unsigned)slot >= HALO_PS2_FRAME_MAX_OBJECTS) continue;
		object = &snapshot->objects[slot];
		object->id = id;
		object->type = 0;
		object->resource_slot = 0xffffu;
		object->world.scale = 1.f;
		object->world.forward[0] = 1.f;
		object->world.up[2] = 1.f;
		object->world.left[1] = 1.f;
		object->world.position[0] = x;
		object->world.position[1] = y;
		object->world.position[2] = z;
		object->render_radius = 0.6f;
		accepted++;
	}
	s_remote_count = accepted;
}

void hcu_online_service_frame(void)
{
	if (!hcu_chain_online) return;
	hcu_link_net_pump();
	if (!s_tick_hook) apply_tick();
	s_tick_hook = 0;
	if (!s_paused) hcu_link_queue_input(++s_frames);
	lock_local_damage();
	hcu_link_net_pump();
}
