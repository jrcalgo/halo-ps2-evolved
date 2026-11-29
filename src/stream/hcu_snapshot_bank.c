#include "stream/hcu_snapshot_bank.h"

#include <math.h>
#include <stddef.h>
#include <string.h>

#define BANK_NONE (-1)

typedef struct bank_slot_state {
	uint32_t readers;
} bank_slot_state;

static halo_ps2_frame_snapshot *s_slots[HCU_SNAPSHOT_BANK_SLOTS];
static bank_slot_state s_state[HCU_SNAPSHOT_BANK_SLOTS];
static void *s_storage;
static size_t s_storage_bytes;
static int s_published = BANK_NONE;
static int s_writing = BANK_NONE;
static uint32_t s_map_generation;
static uint32_t s_next_sequence = 1u;
static hcu_snapshot_bank_stats s_stats;
#if (defined(HALO_PS2_C3_LAG_TRACE) && HALO_PS2_C3_LAG_TRACE) || \
	(defined(HALO_PS2_C3_SESSION_TRACE) && HALO_PS2_C3_SESSION_TRACE)
hcu_snapshot_bank_rejection hcu_snapshot_bank_last_rejection;
void hcu_snapshot_bank_get_last_rejection(hcu_snapshot_bank_rejection *out)
{ if (out) *out = hcu_snapshot_bank_last_rejection; }
static uint32_t float_bits(float value)
{ uint32_t bits; memcpy(&bits, &value, sizeof bits); return bits; }
#define TRACE_REJECT(code, idx, k, a, b) do { \
	hcu_snapshot_bank_last_rejection.reason = (code); \
	hcu_snapshot_bank_last_rejection.index = (idx); \
	hcu_snapshot_bank_last_rejection.kind = (k); \
	hcu_snapshot_bank_last_rejection.value0_bits = (a); \
	hcu_snapshot_bank_last_rejection.value1_bits = (b); \
	hcu_snapshot_bank_last_rejection.map_generation = s->map_generation; \
	hcu_snapshot_bank_last_rejection.resource_id = (idx) < s->resource_count ? s->resources[(idx)].id : 0u; \
	hcu_snapshot_bank_last_rejection.has_fx_request = 0u; \
} while (0)
#define TRACE_FX_REJECT(code, idx, request) do { \
	TRACE_REJECT((code), (idx), (request)->kind, float_bits((request)->age_sec), \
		float_bits((request)->lifespan_sec)); \
	hcu_snapshot_bank_last_rejection.resource_id = (request)->resource_id; \
	hcu_snapshot_bank_last_rejection.has_fx_request = 1u; \
	hcu_snapshot_bank_last_rejection.fx_request = *(request); \
} while (0)
#else
#if defined(HALO_PS2_TC_DEFER_TRACE) && HALO_PS2_TC_DEFER_TRACE
/* diagnostic builds: the validator line and index of the last rejection, sent as telemetry EVENT 140 */
static uint32_t s_rej_line, s_rej_idx;
#define TRACE_REJECT(code, idx, k, a, b) (s_rej_line = (uint32_t)(code), s_rej_idx = (uint32_t)(idx))
#define TRACE_FX_REJECT(code, idx, request) TRACE_REJECT((code), (idx), 0, 0, 0)
extern void hcu_telemetry_event(uint32_t code, uint32_t a, uint32_t b) __attribute__((weak));
#else
#define TRACE_REJECT(code, idx, k, a, b) ((void)0)
#define TRACE_FX_REJECT(code, idx, request) ((void)0)
#endif
#endif

enum { REJECT_VERSION=1, REJECT_COUNTS=2, REJECT_TIME=3, REJECT_RESOURCE=4,
	REJECT_VIEW=5, REJECT_VIEW_REF=6, REJECT_PALETTE=7, REJECT_OBJECT=8,
	REJECT_ATTACHMENT=9, REJECT_FX_KIND=10, REJECT_FX_OWNER=11,
	REJECT_FX_VIEW_MASK=12, REJECT_DECAL=13, REJECT_FX_COMMON=14,
	REJECT_PARTICLE=15, REJECT_PARTICLE_AGE=16, REJECT_PARTICLE_FINITE=17,
	REJECT_CONTRAIL=18, REJECT_FX_GEOMETRY=19 };

static size_t align16_size(size_t value)
{
	return (value + 15u) & ~(size_t)15u;
}

typedef struct snapshot_index_entry { uint32_t key; uint16_t slot, reserved; } snapshot_index_entry;
#if HALO_PS2_C3_SNAPSHOT_INDEX
static snapshot_index_entry *s_index;
static uint32_t index_hash(uint32_t key)
{ uint32_t h = key; h ^= h >> 16; h *= 0x7feb352du; return h ^ (h >> 15); }
#endif

size_t hcu_snapshot_bank_storage_required(void)
{
	return HCU_SNAPSHOT_BANK_STORAGE_BYTES;
}

int hcu_snapshot_bank_is_bound(void)
{
	return s_storage != NULL;
}

int hcu_snapshot_bank_bind(void *storage, size_t storage_bytes)
{
	size_t stride = align16_size(sizeof(halo_ps2_frame_snapshot));
	unsigned i;
	if (!storage || ((uintptr_t)storage & 15u) != 0u ||
		storage_bytes < hcu_snapshot_bank_storage_required())
		return -1;
	/* Binding over live readers or an existing bind would invalidate pins. */
	if (s_storage != NULL)
		return -1;
	s_storage = storage;
	s_storage_bytes = storage_bytes;
#if HALO_PS2_C3_SNAPSHOT_INDEX
	s_index = (snapshot_index_entry *)((uint8_t *)storage + HCU_SNAPSHOT_BANK_BYTES);
	memset(s_index, 0xff, HCU_SNAPSHOT_INDEX_BYTES);
#endif
	for (i = 0; i < HCU_SNAPSHOT_BANK_SLOTS; ++i) {
		s_slots[i] = (halo_ps2_frame_snapshot *)
			((uint8_t *)storage + i * stride);
		s_state[i].readers = 0u;
		memset(s_slots[i], 0, sizeof *s_slots[i]);
	}
	s_published = BANK_NONE;
	s_writing = BANK_NONE;
	s_next_sequence = 1u;
	memset(&s_stats, 0, sizeof s_stats);
	return 0;
}

int hcu_snapshot_bank_unbind(void)
{
	unsigned i;
	if (!s_storage)
		return 0;
	/* Refuse while any reader or writer holds a bank: the caller must end
	 * readers and drain the renderer before the frame arena is rewound. */
	if (s_writing != BANK_NONE)
		return -1;
	for (i = 0; i < HCU_SNAPSHOT_BANK_SLOTS; ++i)
		if (s_state[i].readers != 0u)
			return -1;
	for (i = 0; i < HCU_SNAPSHOT_BANK_SLOTS; ++i)
		s_slots[i] = NULL;
	s_storage = NULL;
	s_storage_bytes = 0u;
	s_published = BANK_NONE;
	return 0;
}

void hcu_snapshot_bank_set_map_generation(uint32_t generation)
{
	/* A new map unpublishes the previous map's bank. Its bytes stay until a slot is reused, and readers that
	 * already pinned it keep their pins, but begin_read returns NULL until this map publishes its first bank. */
	if (generation != s_map_generation)
		s_published = BANK_NONE;
	s_map_generation = generation;
}

/* Header-only reset. The object, palette and effect tails are rewritten by
 * the producer, and commit validates every count it publishes. */
halo_ps2_frame_snapshot *hcu_snapshot_bank_begin_write(void)
{
	unsigned i;
	int slot = BANK_NONE;
	if (!s_storage || s_writing != BANK_NONE)
		return NULL;
	for (i = 0; i < HCU_SNAPSHOT_BANK_SLOTS; ++i) {
		if ((int)i == s_published || s_state[i].readers != 0u)
			continue;
		slot = (int)i;
		break;
	}
	if (slot == BANK_NONE) {
		s_stats.write_refusals++;
		return NULL;
	}
	s_writing = slot;
#if HALO_PS2_C3_SNAPSHOT_INDEX
	memset(s_index, 0xff, HCU_SNAPSHOT_INDEX_BYTES);
#endif
	memset(s_slots[slot], 0, offsetof(halo_ps2_frame_snapshot, views));
	s_slots[slot]->version = HALO_PS2_FRAME_SNAPSHOT_VERSION;
	s_slots[slot]->map_generation = s_map_generation;
	return s_slots[slot];
}

void hcu_snapshot_bank_abandon(halo_ps2_frame_snapshot *snapshot)
{
	if (s_writing != BANK_NONE && snapshot == s_slots[s_writing])
		s_writing = BANK_NONE;
}

int hcu_snapshot_bank_intern_object(halo_ps2_frame_snapshot *snapshot,
	halo_ps2_frame_object_id id, int *out_index)
{
	unsigned i;
	if (!snapshot || s_writing == BANK_NONE || snapshot != s_slots[s_writing] ||
		!out_index)
		return -1;
	#if HALO_PS2_C3_SNAPSHOT_INDEX
	{
		uint32_t probe = index_hash(id.index) & (HCU_SNAPSHOT_INDEX_CAPACITY - 1u);
		unsigned n;
		for (n = 0; n < HCU_SNAPSHOT_INDEX_CAPACITY; ++n) {
			snapshot_index_entry *e = &s_index[(probe + n) & (HCU_SNAPSHOT_INDEX_CAPACITY - 1u)];
			if (e->slot == UINT16_MAX) break;
			if (e->key == id.index && e->slot < snapshot->object_count &&
				snapshot->objects[e->slot].id.generation == id.generation) {
				s_stats.object_dedupe_hits++; *out_index = e->slot; return 0;
			}
		}
	}
	#else
	for (i = 0; i < snapshot->object_count; ++i) {
		const halo_ps2_frame_object_id *known = &snapshot->objects[i].id;
		if (known->index == id.index && known->generation == id.generation) {
			s_stats.object_dedupe_hits++;
			*out_index = (int)i;
			return 0;
		}
	}
	#endif
	if (snapshot->object_count >= HALO_PS2_FRAME_MAX_OBJECTS) {
		s_stats.object_overflows++;
		return -1;
	}
	i = snapshot->object_count++;
	memset(&snapshot->objects[i], 0, sizeof snapshot->objects[i]);
	snapshot->objects[i].id = id;
	snapshot->objects[i].resource_slot = HALO_PS2_FRAME_NONE_U16;
	#if HALO_PS2_C3_SNAPSHOT_INDEX
	{
		uint32_t probe = index_hash(id.index) & (HCU_SNAPSHOT_INDEX_CAPACITY - 1u);
		unsigned n;
		for (n = 0; n < HCU_SNAPSHOT_INDEX_CAPACITY; ++n) {
			snapshot_index_entry *e = &s_index[(probe + n) & (HCU_SNAPSHOT_INDEX_CAPACITY - 1u)];
			if (e->slot == UINT16_MAX) { e->key=id.index; e->slot=(uint16_t)i; break; }
		}
		if (n == HCU_SNAPSHOT_INDEX_CAPACITY) { snapshot->object_count--; s_stats.object_overflows++; return -1; }
	}
	#endif
	*out_index = (int)i;
	return 0;
}

int hcu_snapshot_bank_find_object(const halo_ps2_frame_snapshot *snapshot, uint32_t index, int *out_index)
{
#if !HALO_PS2_C3_SNAPSHOT_INDEX
	unsigned i;
#endif
	if (!snapshot || !out_index || s_writing == BANK_NONE ||
		snapshot != s_slots[s_writing]) return -1;
#if HALO_PS2_C3_SNAPSHOT_INDEX
	{
		uint32_t probe = index_hash(index) & (HCU_SNAPSHOT_INDEX_CAPACITY - 1u);
		unsigned n;
		for (n=0; n<HCU_SNAPSHOT_INDEX_CAPACITY; ++n) {
			 snapshot_index_entry *e=&s_index[(probe+n)&(HCU_SNAPSHOT_INDEX_CAPACITY-1u)];
			 if (e->slot==UINT16_MAX) return -1;
			 if (e->key==index && e->slot<snapshot->object_count) { *out_index=e->slot; return 0; }
		}
		return -1;
	}
#else
	for (i=0;i<snapshot->object_count;++i) if(snapshot->objects[i].id.index==index){*out_index=(int)i;return 0;}
	return -1;
#endif
}

static int finite3(const float *v)
{
	return isfinite(v[0]) && isfinite(v[1]) && isfinite(v[2]);
}

static int finite_matrix(const halo_ps2_snapshot_matrix4x3 *m)
{
	if (!isfinite(m->scale) || m->scale == 0.0f)
		return 0;
	return finite3(m->forward) && finite3(m->left) && finite3(m->up) &&
		finite3(m->position);
}

static int range_ok(unsigned first, unsigned count, unsigned limit)
{
	return first <= limit && count <= limit - first;
}

static int resource_slot_ok(uint16_t slot, unsigned resource_count)
{
	return slot == HALO_PS2_FRAME_NONE_U16 || slot < resource_count;
}

static int validate_camera(const halo_ps2_snapshot_camera *camera)
{
	if (!finite3(camera->position) || !finite3(camera->forward) ||
		!finite3(camera->up) || !isfinite(camera->vertical_field_of_view) ||
		!isfinite(camera->z_near) || !isfinite(camera->z_far))
		return 0;
	if (camera->vertical_field_of_view <= 0.0f ||
		camera->vertical_field_of_view >= 3.1415927f)
		return 0;
	return camera->z_near > 0.0f && camera->z_far > camera->z_near;
}

static int validate_snapshot(const halo_ps2_frame_snapshot *s)
{
	unsigned i = 0, j = 0;
	if (s->version != HALO_PS2_FRAME_SNAPSHOT_VERSION)
		{ TRACE_REJECT(__LINE__, i, 0u, 0u, 0u); return 0; }
	if (s->view_count > HALO_PS2_FRAME_MAX_VIEWS ||
		s->object_count > HALO_PS2_FRAME_MAX_OBJECTS ||
		s->view_ref_count > HALO_PS2_FRAME_MAX_VIEW_REFS ||
		s->palette_count > HALO_PS2_FRAME_MAX_PALETTE ||
		s->resource_count > HALO_PS2_FRAME_MAX_RESOURCES ||
		s->attachment_count > HALO_PS2_FRAME_MAX_ATTACHMENTS ||
		s->fx_request_count > HALO_PS2_FRAME_MAX_FX_REQUESTS ||
		s->effect_count + s->decal_count != s->fx_request_count)
		{ TRACE_REJECT(__LINE__, i, 0u, 0u, 0u); return 0; }
	if (!isfinite(s->time_delta_since_tick_sec) ||
		s->time_delta_since_tick_sec < 0.0f)
		{ TRACE_REJECT(__LINE__, i, 0u, 0u, 0u); return 0; }
	for (i = 0; i < s->resource_count; ++i)
		if (s->resources[i].generation != s->map_generation)
			{ TRACE_REJECT(__LINE__, i, 0u, 0u, 0u); return 0; }
	for (i = 0; i < s->view_count; ++i) {
		const halo_ps2_frame_view *v = &s->views[i];
		if (!(v->flags & HALO_PS2_FRAME_VIEW_ACTIVE))
			continue;
		if (!validate_camera(&v->camera) ||
			!range_ok(v->palette_first, v->palette_count, s->palette_count) ||
			!range_ok(v->view_ref_first, v->view_ref_count, s->view_ref_count) ||
			!range_ok(v->first_person_weapon_palette_first,
				v->first_person_weapon_palette_count, s->palette_count) ||
			!range_ok(v->first_person_hands_palette_first,
				v->first_person_hands_palette_count, s->palette_count))
			{ TRACE_REJECT(__LINE__, i, 0u, 0u, 0u); return 0; }
		if ((v->flags & HALO_PS2_FRAME_VIEW_FIRST_PERSON) &&
			((v->first_person_weapon_resource_slot == HALO_PS2_FRAME_NONE_U16 &&
			  v->first_person_hands_resource_slot == HALO_PS2_FRAME_NONE_U16) ||
			 !resource_slot_ok(v->first_person_weapon_resource_slot,
				s->resource_count) ||
			 !resource_slot_ok(v->first_person_hands_resource_slot,
				s->resource_count)))
			{ TRACE_REJECT(__LINE__, i, 0u, 0u, 0u); return 0; }
	}
	for (i = 0; i < s->view_ref_count; ++i)
		if (s->view_refs[i] >= s->object_count)
			{ TRACE_REJECT(__LINE__, i, 0u, 0u, 0u); return 0; }
	for (i = 0; i < s->palette_count; ++i)
		if (!finite_matrix(&s->palette[i]))
			{ TRACE_REJECT(__LINE__, i, 0u, 0u, 0u); return 0; }
	for (i = 0; i < s->object_count; ++i) {
		const halo_ps2_frame_object *o = &s->objects[i];
		unsigned j;
		/* One object appears once; views share it through view_refs. */
		for (j = 0; j < i; ++j)
			if (s->objects[j].id.index == o->id.index &&
				s->objects[j].id.generation == o->id.generation)
				{ TRACE_REJECT(__LINE__, i, 0u, 0u, 0u); return 0; }
		if (!range_ok(o->palette_first, o->palette_count, s->palette_count) ||
			!range_ok(o->attachment_first, o->attachment_count,
				s->attachment_count) ||
			!finite_matrix(&o->world) || !isfinite(o->render_radius) ||
			o->render_radius < 0.0f)
			{ TRACE_REJECT(__LINE__, i, 0u, 0u, 0u); return 0; }
		if (o->resource_slot != HALO_PS2_FRAME_NONE_U16 &&
			o->resource_slot >= s->resource_count)
			{ TRACE_REJECT(__LINE__, i, 0u, 0u, 0u); return 0; }
	}
	for (i = 0; i < s->attachment_count; ++i) {
		const halo_ps2_frame_attachment *a = &s->attachments[i];
		if (a->parent_object >= s->object_count ||
			a->child_object >= s->object_count)
			{ TRACE_REJECT(__LINE__, i, 0u, 0u, 0u); return 0; }
	}
	for (i = 0; i < s->fx_request_count; ++i) {
		const halo_ps2_frame_fx_request *r = &s->fx_requests[i];
		unsigned kind_ok = r->kind == HALO_PS2_FRAME_FX_EFFECT ||
			r->kind == HALO_PS2_FRAME_FX_PARTICLE_SYSTEM ||
			r->kind == HALO_PS2_FRAME_FX_CONTRAIL ||
			r->kind == HALO_PS2_FRAME_FX_LIGHT ||
			r->kind == HALO_PS2_FRAME_FX_DECAL ||
			r->kind == HALO_PS2_FRAME_FX_PARTICLE;
		if (!kind_ok)
			{ TRACE_FX_REJECT(__LINE__, i, r); return 0; }
		if (r->owner_object != HALO_PS2_FRAME_NONE_U16 &&
			r->owner_object >= s->object_count)
			{ TRACE_FX_REJECT(__LINE__, i, r); return 0; }
		if ((r->flags & HALO_PS2_FRAME_FX_PARTICLE_STATE_DRIVEN) &&
			r->kind != HALO_PS2_FRAME_FX_PARTICLE)
			{ TRACE_FX_REJECT(__LINE__, i, r); return 0; }
		if ((r->view_mask >> HALO_PS2_FRAME_MAX_VIEWS) != 0u)
			{ TRACE_FX_REJECT(__LINE__, i, r); return 0; }
		if (r->flags & HALO_PS2_FRAME_FX_NATIVE_GEOMETRY) {
			if (r->kind != HALO_PS2_FRAME_FX_DECAL || r->decal_geometry_vertex_count != 4u)
				{ TRACE_FX_REJECT(__LINE__, i, r); return 0; }
			if (!isfinite(r->decal_intensity) || r->decal_intensity < 0.0f || r->decal_intensity > 1.0f)
				{ TRACE_FX_REJECT(__LINE__, i, r); return 0; }
			for (j = 0; j < 4u; ++j)
				if (!isfinite(r->decal_color_argb[j]) || r->decal_color_argb[j] < 0.0f ||
					r->decal_color_argb[j] > 1.0f) { TRACE_FX_REJECT(__LINE__, i, r); return 0; }
		} else if (r->kind == HALO_PS2_FRAME_FX_DECAL &&
			r->decal_geometry_vertex_count != 0u) { TRACE_FX_REJECT(__LINE__, i, r); return 0; }
		if (!finite3(r->position) || !finite3(r->forward) ||
			!isfinite(r->scale) || r->scale < 0.0f ||
			!isfinite(r->age_sec) || r->age_sec < 0.0f)
			{ TRACE_FX_REJECT(__LINE__, i, r); return 0; }
		if (r->kind == HALO_PS2_FRAME_FX_PARTICLE) {
			unsigned j;
			int state_driven = (r->flags & HALO_PS2_FRAME_FX_PARTICLE_STATE_DRIVEN) != 0;
			if (!r->bitmap_width || !r->bitmap_height || r->sequence_index < 0 || r->frame_index < 0 ||
				r->sprite_orientation > 2u || !isfinite(r->rotation) ||
				!isfinite(r->lifespan_sec) ||
				!isfinite(r->fade_in_sec) || !isfinite(r->fade_out_sec) || !isfinite(r->minimum_pixels) ||
				r->framebuffer_blend_function > 7u || r->framebuffer_fade_mode > 2u ||
				!isfinite(r->lod_cutoff) || !isfinite(r->runtime_oo_width)) { TRACE_FX_REJECT(__LINE__, i, r); return 0; }
			if (state_driven) {
				if (r->age_sec != 0.0f || r->lifespan_sec != 0.0f ||
					r->fade_in_sec != 0.0f || r->fade_out_sec != 0.0f ||
					(r->flags & (uint16_t)~(HALO_PS2_FRAME_FX_PARTICLE_STATE_DRIVEN |
						HALO_PS2_FRAME_FX_PASS_TRANSITION |
						HALO_PS2_FRAME_FX_FIRST_PERSON)) != 0u) {
					TRACE_FX_REJECT(__LINE__, i, r); return 0;
				}
			} else if (!(r->lifespan_sec > 0.0f)) {
				TRACE_FX_REJECT(__LINE__, i, r); return 0;
			}
			if (!state_driven && r->age_sec >= r->lifespan_sec &&
				!(r->flags & HALO_PS2_FRAME_FX_PARTICLE_FINAL_SEQUENCE)) {
				s_stats.particle_lifetime_rejects++;
				{ TRACE_FX_REJECT(__LINE__, i, r); return 0; }
			}
			for (j = 0; j < 4; ++j)
				if (!isfinite(r->color_argb[j]) || !isfinite(r->sprite_uv[j])) { TRACE_FX_REJECT(__LINE__, i, r); return 0; }
			for (j = 0; j < 2; ++j)
				if (!isfinite(r->registration[j])) { TRACE_FX_REJECT(__LINE__, i, r); return 0; }
		}
		if (r->kind == HALO_PS2_FRAME_FX_CONTRAIL) {
			unsigned j;
			if (!r->bitmap_width || !r->bitmap_height ||
				r->sprite_orientation > 4u || r->framebuffer_blend_function > 7u ||
				r->framebuffer_fade_mode > 2u ||
				!isfinite(r->segment_end_width) || r->scale < 0.0f ||
				r->segment_end_width < 0.0f) { TRACE_FX_REJECT(__LINE__, i, r); return 0; }
			for (j = 0; j < 4; ++j)
				if (!isfinite(r->color_argb[j]) ||
					!isfinite(r->segment_end_color_argb[j]) || !isfinite(r->sprite_uv[j]))
					{ TRACE_FX_REJECT(__LINE__, i, r); return 0; }
		}
		if (r->flags & HALO_PS2_FRAME_FX_NATIVE_GEOMETRY) {
			unsigned v, j;
			for (v = 0; v < 4u; v++) {
				for (j = 0; j < 3u; j++)
					if (!isfinite(r->decal_geometry[v].position[j])) { TRACE_FX_REJECT(__LINE__, i, r); return 0; }
				for (j = 0; j < 2u; j++)
					if (!isfinite(r->decal_geometry[v].uv[j])) { TRACE_FX_REJECT(__LINE__, i, r); return 0; }
			}
		}
	}
	return 1;
}

/* One view's bad camera must not reject the frame: in split screen that froze every view (a dead player's camera
 * came with a zero FOV until respawn). Range values get defaults; a view whose position or basis is not finite is
 * switched off when another view stays active. A lone view that cannot be drawn still rejects the frame. */
static void repair_view_cameras(halo_ps2_frame_snapshot *s)
{
	unsigned i, active = 0u, bad = 0u;
	if (s->view_count > HALO_PS2_FRAME_MAX_VIEWS) return;
	for (i = 0; i < s->view_count; ++i) {
		halo_ps2_snapshot_camera *c = &s->views[i].camera;
		int fixed = 0;
		if (!(s->views[i].flags & HALO_PS2_FRAME_VIEW_ACTIVE)) continue;
		if (!(c->vertical_field_of_view > 0.0f && c->vertical_field_of_view < 3.1415927f))
			{ c->vertical_field_of_view = 1.2217305f; fixed = 1; }
		if (!(c->z_near > 0.0f && isfinite(c->z_near))) { c->z_near = 0.05f; fixed = 1; }
		if (!(c->z_far > c->z_near && isfinite(c->z_far))) { c->z_far = 2000.0f; fixed = 1; }
		if (fixed) s_stats.camera_repairs++;
		active++;
		if (!finite3(c->position) || !finite3(c->forward) || !finite3(c->up)) bad++;
	}
	if (!bad || bad == active) return;
	for (i = 0; i < s->view_count; ++i) {
		halo_ps2_snapshot_camera *c = &s->views[i].camera;
		if ((s->views[i].flags & HALO_PS2_FRAME_VIEW_ACTIVE) &&
			(!finite3(c->position) || !finite3(c->forward) || !finite3(c->up))) {
			s->views[i].flags = 0u;
			s_stats.views_dropped++;
		}
	}
}

int hcu_snapshot_bank_commit(halo_ps2_frame_snapshot *snapshot)
{
	if (snapshot && s_writing != BANK_NONE && snapshot == s_slots[s_writing])
		repair_view_cameras(snapshot);
	if (snapshot && s_writing != BANK_NONE && snapshot == s_slots[s_writing])
		snapshot->map_generation = s_map_generation;
	/* Publication never replaces a bank that still has readers. begin_write
	 * already excludes such slots; this is the same refusal at publish time. */
	if (!snapshot || s_writing == BANK_NONE || snapshot != s_slots[s_writing] ||
		s_state[s_writing].readers != 0u || !validate_snapshot(snapshot)) {
		s_stats.commit_rejects++;
#if defined(HALO_PS2_TC_DEFER_TRACE) && HALO_PS2_TC_DEFER_TRACE && \
	!((defined(HALO_PS2_C3_LAG_TRACE) && HALO_PS2_C3_LAG_TRACE) || \
	  (defined(HALO_PS2_C3_SESSION_TRACE) && HALO_PS2_C3_SESSION_TRACE))
		if (hcu_telemetry_event && (s_stats.commit_rejects <= 5u || s_stats.commit_rejects % 30u == 0u))
		{
			hcu_telemetry_event(140u, s_rej_line, s_rej_idx | (snapshot ? (uint32_t)snapshot->view_count << 16 : 0u));
			if (snapshot && s_rej_idx < HALO_PS2_FRAME_MAX_VIEWS) {
				const halo_ps2_frame_view *rv = &snapshot->views[s_rej_idx];
				uint32_t w[8]; unsigned q;
				const float f[8] = { rv->camera.vertical_field_of_view, rv->camera.z_near, rv->camera.z_far,
					rv->camera.position[0], rv->camera.forward[0], rv->camera.forward[2], rv->camera.up[2],
					(float)rv->palette_count };
				for (q = 0; q < 8u; q++) memcpy(&w[q], &f[q], 4);
				hcu_telemetry_event(141u, w[0], w[1]);
				hcu_telemetry_event(142u, w[2], w[3]);
				hcu_telemetry_event(143u, w[4], w[5]);
				hcu_telemetry_event(144u, w[6], ((uint32_t)rv->flags << 16) | rv->unit_object);
				hcu_telemetry_event(145u, ((uint32_t)rv->palette_first << 16) | rv->palette_count,
					((uint32_t)rv->view_ref_first << 16) | rv->view_ref_count);
				hcu_telemetry_event(146u, ((uint32_t)rv->first_person_weapon_palette_first << 16) | rv->first_person_weapon_palette_count,
					((uint32_t)rv->first_person_hands_palette_first << 16) | rv->first_person_hands_palette_count);
				hcu_telemetry_event(147u, snapshot->palette_count, snapshot->view_ref_count);
			}
		}
#endif
		if (s_writing != BANK_NONE && snapshot == s_slots[s_writing])
			s_writing = BANK_NONE;
		return -1;
	}
	snapshot->sequence = s_next_sequence++;
	if (s_next_sequence == 0u)
		s_next_sequence = 1u;
	/* The previous publication is not freed here. It stays unavailable for
	 * writing only while readers hold it, which begin_write checks. */
	s_published = s_writing;
	s_writing = BANK_NONE;
	s_stats.commits++;
	return 0;
}

const halo_ps2_frame_snapshot *hcu_snapshot_bank_begin_read(
	hcu_snapshot_reader *reader)
{
	if (!reader)
		return NULL;
	/* A reader that still holds a pin keeps it. Re-begin would overwrite the
	 * slot record and leak the pin count, so the slot could never be reused. */
	if (reader->snapshot != NULL)
		return NULL;
	reader->slot = BANK_NONE;
	reader->snapshot = NULL;
	if (s_published == BANK_NONE)
		return NULL;
	s_state[s_published].readers++;
	s_stats.read_pins_active++;
	s_stats.read_pins_taken++;
	reader->slot = s_published;
	reader->snapshot = s_slots[s_published];
	return reader->snapshot;
}

void hcu_snapshot_bank_end_read(hcu_snapshot_reader *reader)
{
	if (!reader || reader->slot == BANK_NONE)
		return;
	if (s_state[reader->slot].readers > 0u) {
		s_state[reader->slot].readers--;
		s_stats.read_pins_active--;
	}
	reader->slot = BANK_NONE;
	reader->snapshot = NULL;
}

const halo_ps2_frame_snapshot *hcu_snapshot_bank_latest(void)
{
	return s_published == BANK_NONE ? NULL : s_slots[s_published];
}

int hcu_snapshot_bank_published_slot(void)
{
	return s_published;
}

void hcu_snapshot_bank_get_stats(hcu_snapshot_bank_stats *out)
{
	if (out)
		*out = s_stats;
}

/* CE weak hooks. The publisher calls begin, fills, then commits or abandons. */
halo_ps2_frame_snapshot *halo_ps2_frame_snapshot_begin(void)
{
	return hcu_snapshot_bank_begin_write();
}

int halo_ps2_frame_snapshot_intern_object(halo_ps2_frame_snapshot *snapshot,
	halo_ps2_frame_object_id id, int *out_index)
{
	return hcu_snapshot_bank_intern_object(snapshot, id, out_index);
}

int halo_ps2_frame_snapshot_find_object(const halo_ps2_frame_snapshot *snapshot,
	uint32_t index, int *out_index)
{
	return hcu_snapshot_bank_find_object(snapshot, index, out_index);
}

int halo_ps2_frame_snapshot_commit(halo_ps2_frame_snapshot *snapshot)
{
	extern void hcu_online_publish_remotes(halo_ps2_frame_snapshot *snapshot)
		__attribute__((weak));
	if (hcu_online_publish_remotes)
		hcu_online_publish_remotes(snapshot);
	return hcu_snapshot_bank_commit(snapshot);
}
