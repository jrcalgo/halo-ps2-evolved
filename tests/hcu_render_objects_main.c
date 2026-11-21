/* Host tests for the C3.objects pure core: synthetic builder, selection, pin/unpin, parity. */
#include <math.h>
#include <stdio.h>
#include <string.h>
#include <stdint.h>

#include "stream/hcu_render_objects.h"
#include "stream/hcu_render_frame.h"

static int fail(const char *what, int line)
{
	printf("FAIL %s line %d\n", what, line);
	return 1;
}

#define CHECK(cond) do { if (!(cond)) return fail(#cond, __LINE__); } while (0)

static halo_ps2_snapshot_matrix4x3 mat_at(float x, float y, float z)
{
	halo_ps2_snapshot_matrix4x3 m;
	memset(&m, 0, sizeof m);
	m.scale = 1.0f;
	m.forward[0] = 1.0f;
	m.left[1] = 1.0f;
	m.up[2] = 1.0f;
	m.position[0] = x; m.position[1] = y; m.position[2] = z;
	return m;
}

static void models_table(hcu_render_objects_model *m)
{
	memset(m, 0, sizeof(hcu_render_objects_model) * 2u);
	m[0].resource_id = 100; m[0].loaded = 1; m[0].node_count = 3;
	m[1].resource_id = 200; m[1].loaded = 1; m[1].node_count = 2;
}

static const halo_ps2_snapshot_camera kcam = {
	.position = {0, 0, 0}, .forward = {1, 0, 0}, .up = {0, 0, 1},
	.vertical_field_of_view = 1.0f, .z_near = 0.1f, .z_far = 100.0f,
	.viewport_bounds = {0, 0, 640, 480},
};

static int test_actual_boulder_bound_frustum(void)
{
	hcu_render_objects_frustum f;
	float center[3] = { 0.0013619661f, 0.0002609193f, -0.194211185f };
	float position[3] = { 0.0f, 0.0f, 0.0f };
	float expanded = hcu_render_bounds_root_radius(1.4762f, 1.0f, center, 1.534398675f);
	memset(&f, 0, sizeof f);
	f.valid = 1;
	/* RMD 1124 visible-vertex witness: one parent plane is 1.60 units from
	 * the root, between CE's radius and the exact packed MODL sphere extent. */
	f.plane[0][0] = 1.0f;
	f.plane[0][3] = -1.60f;
	CHECK(!hcu_render_objects_bound_in_frustum(position, 1.4762f, &f));
	CHECK(hcu_render_objects_bound_in_frustum(position, expanded, &f));
	f.plane[0][3] = -2.0f;
	CHECK(!hcu_render_objects_bound_in_frustum(position, expanded, &f));
	return 0;
}

/* Two views; object 0 (skinned, 3 palette nodes) is shared, view 1 adds object 1 (static, resource 200). */
static int build_two_views(halo_ps2_frame_snapshot *s, halo_ps2_snapshot_matrix4x3 *pal)
{
	hcu_render_synthetic_object o;
	int i;
	for (i = 0; i < 3; i++) pal[i] = mat_at((float)i, 0.0f, 0.0f);
	CHECK(hcu_render_synthetic_begin(s, 7u, 42u, 2u) == 0);
	CHECK(hcu_render_synthetic_view(s, 0, &kcam) == 0);
	memset(&o, 0, sizeof o);
	o.resource_id = 100; o.definition_index = 5; o.type = HCU_OBJECTS_TYPE_BIPED;
	o.flags = HCU_OBJECTS_FLAG_SKINNED; o.palette_count = 3; o.world = mat_at(1, 2, 3); o.palette = pal;
	CHECK(hcu_render_synthetic_object_add(s, 0, 0, &o) == 0);
	CHECK(hcu_render_synthetic_view(s, 1, &kcam) == 0);
	CHECK(hcu_render_synthetic_object_add(s, 1, 0, &o) == 0);   /* shared: same index, same palette */
	memset(&o, 0, sizeof o);
	o.resource_id = 200; o.definition_index = 9; o.type = HCU_OBJECTS_TYPE_WEAPON; o.world = mat_at(4, 5, 6);
	CHECK(hcu_render_synthetic_object_add(s, 1, 1, &o) == 0);
	return 0;
}

static int test_builder(void)
{
	halo_ps2_frame_snapshot s;
	halo_ps2_snapshot_matrix4x3 pal[3];
	CHECK(build_two_views(&s, pal) == 0);
	CHECK(s.version == HALO_PS2_FRAME_SNAPSHOT_VERSION);
	CHECK(s.view_count == 2);
	CHECK(s.object_count == 2);            /* the shared object is interned once */
	CHECK(s.palette_count == 3);           /* one palette range for the shared object */
	CHECK(s.resource_count == 2);
	CHECK(s.view_ref_count == 3);          /* view 0: obj0; view 1: obj0, obj1 */
	CHECK(s.views[0].view_ref_first == 0 && s.views[0].view_ref_count == 1);
	CHECK(s.views[1].view_ref_first == 1 && s.views[1].view_ref_count == 2);
	/* Out-of-order views and index gaps are refused. */
	CHECK(hcu_render_synthetic_object_add(&s, 0, 0, &(hcu_render_synthetic_object){ .resource_id = 100 }) == HCU_RENDER_CONTENT_E_STATE);
	CHECK(hcu_render_synthetic_object_add(&s, 1, 5, &(hcu_render_synthetic_object){ .resource_id = 100 }) == HCU_RENDER_CONTENT_E_STATE);
	CHECK(hcu_render_synthetic_begin(&s, 1u, 0u, 5u) == HCU_RENDER_CONTENT_E_ARGUMENT);
	return 0;
}

static int test_select(void)
{
	halo_ps2_frame_snapshot s;
	halo_ps2_snapshot_matrix4x3 pal[3];
	hcu_render_objects_model models[HCU_OBJECTS_MAX_MODELS];
	hcu_render_object_draw draw[HCU_OBJECTS_MAX_DRAW];
	hcu_render_objects_counters c;
	uint32_t n = 0;
	CHECK(build_two_views(&s, pal) == 0);
	models_table(models);
	memset(&c, 0, sizeof c);
	CHECK(hcu_render_objects_select(&s, 0, models, 2, draw, HCU_OBJECTS_MAX_DRAW, &n, &c) == 0);
	CHECK(n == 1 && draw[0].resource_id == 100 && draw[0].slot == 0 && draw[0].definition_index == 5);
	CHECK(draw[0].palette_count == 3 && draw[0].type == HCU_OBJECTS_TYPE_BIPED);
	CHECK(hcu_render_objects_select(&s, 1, models, 2, draw, HCU_OBJECTS_MAX_DRAW, &n, &c) == 0);
	CHECK(n == 2 && draw[0].object_index == 0 && draw[1].object_index == 1 && draw[1].slot == 1);
	CHECK(draw[1].world.position[0] == 4.0f && draw[1].resource_id == 200);
	CHECK(draw[1].ground_weapon_lod == 1u); /* weapon with valid empty parent range is loose */
	/* A published parent link makes the same weapon attached; a malformed range
	 * is conservative and must not opt it into coarse LOD either. */
	s.attachment_count = 1u;
	s.objects[1].attachment_first = 0u;
	s.objects[1].attachment_count = 1u;
	s.attachments[0].kind = HALO_PS2_FRAME_ATTACHMENT_PARENT_LINK;
	s.attachments[0].parent_object = 0u;
	s.attachments[0].child_object = 1u;
	CHECK(hcu_render_objects_select(&s, 1, models, 2, draw, HCU_OBJECTS_MAX_DRAW, &n, &c) == 0);
	CHECK(n == 2u && draw[1].ground_weapon_lod == 0u);
	s.objects[1].attachment_first = (uint16_t)(s.attachment_count + 1u);
	CHECK(hcu_render_objects_select(&s, 1, models, 2, draw, HCU_OBJECTS_MAX_DRAW, &n, &c) == 0);
	CHECK(n == 2u && draw[1].ground_weapon_lod == 0u);
	s.objects[1].attachment_first = 0u;
	s.objects[1].attachment_count = 0u;
	CHECK(c.views_seen == 4 && c.model_hits == 7 && c.failures == 0);
	/* Refusals: view out of range, unknown resource, palette range past the table, bad refs. */
	CHECK(hcu_render_objects_select(&s, 2, models, 2, draw, HCU_OBJECTS_MAX_DRAW, &n, &c) == HCU_RENDER_CONTENT_E_ARGUMENT);
	s.resources[1].id = 999;                                  /* object 1 now unknown */
	CHECK(hcu_render_objects_select(&s, 1, models, 2, draw, HCU_OBJECTS_MAX_DRAW, &n, &c) == 0);
	CHECK(n == 1 && c.model_misses == 1);
	s.objects[0].palette_count = 9;                           /* range runs past the snapshot palette */
	memset(&c, 0, sizeof c);
	CHECK(hcu_render_objects_select(&s, 0, models, 2, draw, HCU_OBJECTS_MAX_DRAW, &n, &c) == 0);
	CHECK(n == 0 && c.failures == 1);
	s.objects[0].palette_count = 3;
	s.view_refs[0] = 200;                                     /* reference past object_count */
	memset(&c, 0, sizeof c);
	CHECK(hcu_render_objects_select(&s, 0, models, 2, draw, HCU_OBJECTS_MAX_DRAW, &n, &c) == 0);
	CHECK(n == 0 && c.failures == 1);
	s.view_refs[0] = 0;
	s.objects[0].flags = HCU_OBJECTS_FLAG_SKINNED;
	s.objects[0].palette_count = 0;                           /* skinned without a palette */
	memset(&c, 0, sizeof c);
	CHECK(hcu_render_objects_select(&s, 0, models, 2, draw, HCU_OBJECTS_MAX_DRAW, &n, &c) == 0);
	CHECK(n == 0 && c.failures == 1);
	s.objects[0].palette_count = 3;
	s.objects[0].flags = HCU_OBJECTS_FLAG_SKINNED;
	/* Same object twice in one view counts as deduplicated, drawn once. */
	s.view_ref_count = 2; s.view_refs[1] = 0;
	s.views[0].view_ref_count = 2;
	memset(&c, 0, sizeof c);
	CHECK(hcu_render_objects_select(&s, 0, models, 2, draw, HCU_OBJECTS_MAX_DRAW, &n, &c) == 0);
	CHECK(n == 1 && c.deduped == 1);
	/* Capacity: refused with a failure, nothing written past capacity. */
	s.views[0].view_ref_count = 1; s.view_ref_count = 2; s.view_refs[1] = 1;
	s.views[1].view_ref_first = 0;
	memset(&c, 0, sizeof c);
	CHECK(hcu_render_objects_select(&s, 0, models, 2, draw, 0, &n, &c) == 0);
	CHECK(n == 0 && c.failures == 1);
	return 0;
}

static int test_first_person_hides_only_own_unit(void)
{
	halo_ps2_frame_snapshot s;
	halo_ps2_snapshot_matrix4x3 pal[3];
	hcu_render_objects_model models[HCU_OBJECTS_MAX_MODELS];
	hcu_render_object_draw draw[HCU_OBJECTS_MAX_DRAW];
	hcu_render_objects_counters c;
	uint32_t n = 0;
	CHECK(build_two_views(&s, pal) == 0);
	models_table(models);
	/* Object 0 is view 0's own biped and is also visible to view 1. */
	s.views[0].unit_object = 0;
	/* Camera mode remains valid even when the FP model copy is unavailable. */
	s.views[0].flags |= HALO_PS2_FRAME_VIEW_FIRST_PERSON_CAMERA;
	s.views[1].unit_object = HALO_PS2_FRAME_NONE_U16;
	memset(&c, 0, sizeof c);
	CHECK(hcu_render_objects_select(&s, 0, models, 2, draw, HCU_OBJECTS_MAX_DRAW, &n, &c) == 0);
	CHECK(n == 0); /* first-person suppresses only this view's own body */
	CHECK(hcu_render_objects_select(&s, 1, models, 2, draw, HCU_OBJECTS_MAX_DRAW, &n, &c) == 0);
	CHECK(n == 2 && draw[0].object_index == 0 && draw[1].object_index == 1);
	/* Third-person keeps its own body in the ordinary world pass. */
	s.views[0].flags &= (uint8_t)~HALO_PS2_FRAME_VIEW_FIRST_PERSON_CAMERA;
	CHECK(hcu_render_objects_select(&s, 0, models, 2, draw, HCU_OBJECTS_MAX_DRAW, &n, &c) == 0);
	CHECK(n == 1 && draw[0].object_index == 0 && draw[0].type == HCU_OBJECTS_TYPE_BIPED);
	return 0;
}

/* The CE render tree omits a first-person unit and does not recurse into its
 * held weapon/attachment children. The flat snapshot must apply that decision
 * per view while retaining other players' and loose world weapons. */
static int test_first_person_filters_owned_descendants_per_view(void)
{
	halo_ps2_frame_snapshot s;
	hcu_render_objects_model models[HCU_OBJECTS_MAX_MODELS];
	hcu_render_object_draw draw[HCU_OBJECTS_MAX_DRAW];
	hcu_render_objects_counters counters;
	hcu_render_synthetic_object object;
	uint8_t found[13];
	uint32_t view, object_index, count;
	CHECK(hcu_render_synthetic_begin(&s, 3u, 17u, 4u) == 0);
	for (view = 0; view < 4u; ++view) {
		CHECK(hcu_render_synthetic_view(&s, view, &kcam) == 0);
		for (object_index = 0; object_index < 12u; ++object_index) {
			memset(&object, 0, sizeof object);
			if (object_index % 3u == 0u) {
				object.resource_id = 100;
				object.definition_index = 1000u + object_index;
				object.type = HCU_OBJECTS_TYPE_BIPED;
			} else {
				object.resource_id = 200;
				object.definition_index = 2000u + object_index;
				object.type = HCU_OBJECTS_TYPE_WEAPON;
			}
			object.world = mat_at((float)object_index, (float)view, 0.0f);
			CHECK(hcu_render_synthetic_object_add(&s, view, object_index, &object) == 0);
		}
		memset(&object, 0, sizeof object);
		object.resource_id = 200;
		object.definition_index = 2012u;
		object.type = HCU_OBJECTS_TYPE_WEAPON;
		object.world = mat_at(12.0f, (float)view, 0.0f);
		CHECK(hcu_render_synthetic_object_add(&s, view, 12u, &object) == 0);
		s.views[view].flags |= HALO_PS2_FRAME_VIEW_FIRST_PERSON |
			HALO_PS2_FRAME_VIEW_FIRST_PERSON_CAMERA;
		s.views[view].unit_object = (uint16_t)(3u * view);
	}
	/* One held weapon and one attached child per unit; these are the exact
	 * bounded parent-link rows emitted by the CE publisher. */
	for (view = 0; view < 4u; ++view) {
		uint16_t unit = (uint16_t)(3u * view);
		uint16_t weapon = (uint16_t)(unit + 1u);
		uint16_t child = (uint16_t)(unit + 2u);
		uint16_t first = (uint16_t)(2u * view);
		s.objects[weapon].attachment_first = first;
		s.objects[weapon].attachment_count = 1u;
		s.attachments[first].parent_object = unit;
		s.attachments[first].child_object = weapon;
		s.attachments[first].parent_node = 0u;
		s.attachments[first].kind = HALO_PS2_FRAME_ATTACHMENT_PARENT_LINK;
		s.objects[child].attachment_first = (uint16_t)(first + 1u);
		s.objects[child].attachment_count = 1u;
		s.attachments[first + 1u].parent_object = weapon;
		s.attachments[first + 1u].child_object = child;
		s.attachments[first + 1u].parent_node = 1u;
		s.attachments[first + 1u].kind = HALO_PS2_FRAME_ATTACHMENT_PARENT_LINK;
	}
	s.attachment_count = 8u;
	models_table(models);
	for (view = 0; view < 4u; ++view) {
		uint32_t unit = 3u * view;
		memset(&counters, 0, sizeof counters);
		memset(found, 0, sizeof found);
		CHECK(hcu_render_objects_select(&s, view, models, 2u, draw,
			HCU_OBJECTS_MAX_DRAW, &count, &counters) == 0);
		CHECK(count == 10u); /* 13 objects minus this view's body, gun and child. */
		for (object_index = 0; object_index < count; ++object_index)
			found[draw[object_index].object_index] = 1u;
		for (object_index = 0; object_index < 13u; ++object_index) {
			int own_subtree = object_index >= unit && object_index <= unit + 2u;
			CHECK(found[object_index] == (uint8_t)!own_subtree);
		}
	}
	/* Third-person keeps the selected player's body and all attached children. */
	s.views[0].flags &= (uint8_t)~(HALO_PS2_FRAME_VIEW_FIRST_PERSON |
		HALO_PS2_FRAME_VIEW_FIRST_PERSON_CAMERA);
	memset(&counters, 0, sizeof counters);
	CHECK(hcu_render_objects_select(&s, 0u, models, 2u, draw,
		HCU_OBJECTS_MAX_DRAW, &count, &counters) == 0);
	CHECK(count == 13u);
	s.attachment_count = HALO_PS2_FRAME_MAX_ATTACHMENTS + 1u;
	CHECK(hcu_render_objects_select(&s, 0u, models, 2u, draw,
		HCU_OBJECTS_MAX_DRAW, &count, &counters) == HCU_RENDER_CONTENT_E_ARGUMENT);
	return 0;
}

/* CE changes carried inventory visibility without requiring a parent link.
 * Preserve that state independently from camera-local FP model availability. */
static int test_first_person_camera_without_models_and_ce_invisibility(void)
{
	halo_ps2_frame_snapshot s;
	hcu_render_objects_model models[HCU_OBJECTS_MAX_MODELS];
	hcu_render_object_draw draw[HCU_OBJECTS_MAX_DRAW];
	hcu_render_objects_counters counters;
	hcu_render_synthetic_object object;
	uint8_t found[5];
	uint32_t view, oi, count;
	CHECK(hcu_render_synthetic_begin(&s, 3u, 17u, 2u) == 0);
	for (view = 0; view < 2u; ++view) {
		CHECK(hcu_render_synthetic_view(&s, view, &kcam) == 0);
		for (oi = 0; oi < 5u; ++oi) {
			memset(&object, 0, sizeof object);
			object.resource_id = (oi == 0u || oi == 3u) ? 100u : 200u;
			object.definition_index = 3000u + oi;
			object.type = (oi == 0u || oi == 3u) ?
				HCU_OBJECTS_TYPE_BIPED : HCU_OBJECTS_TYPE_WEAPON;
			object.world = mat_at((float)oi, (float)view, 0.0f);
			if (oi == 2u) object.flags |= HALO_PS2_FRAME_OBJECT_INVISIBLE;
			CHECK(hcu_render_synthetic_object_add(&s, view, oi, &object) == 0);
		}
	}
	/* Object 1 is the visible active gun attached to the local unit; object 2
	 * is an inactive carried gun hidden by CE but with no object parent link. */
	s.attachments[0].parent_object = 0u;
	s.attachments[0].child_object = 1u;
	s.attachments[0].parent_node = 0u;
	s.attachments[0].kind = HALO_PS2_FRAME_ATTACHMENT_PARENT_LINK;
	s.attachment_count = 1u;
	s.objects[1].attachment_first = 0u;
	s.objects[1].attachment_count = 1u;
	s.views[0].unit_object = 0u;
	s.views[0].flags |= HALO_PS2_FRAME_VIEW_FIRST_PERSON_CAMERA;
	s.views[1].unit_object = 3u; /* another player's visible biped */
	CHECK(!hcu_render_objects_object_visible_in_view(&s, &s.views[0], 0u));
	CHECK(!hcu_render_objects_object_visible_in_view(&s, &s.views[0], 1u));
	CHECK(!hcu_render_objects_object_visible_in_view(&s, &s.views[0], 2u));
	CHECK(hcu_render_objects_object_visible_in_view(&s, &s.views[0], 3u));
	CHECK(hcu_render_objects_object_visible_in_view(&s, &s.views[0], 4u));
	CHECK(hcu_render_objects_object_visible_in_view(&s, &s.views[1], 0u));
	CHECK(hcu_render_objects_object_visible_in_view(&s, &s.views[1], 3u));
	/* CE render spheres let residency and selection skip objects wholly outside
	 * the view. Unknown bounds remain visible so malformed/missing metadata can
	 * never hide world content. */
	s.objects[3].world.position[0] = 10.0f;
	s.objects[3].world.position[1] = 0.0f;
	s.objects[3].world.position[2] = 0.0f;
	s.objects[3].render_radius = 1.0f;
	s.objects[4].world.position[0] = -10.0f;
	s.objects[4].world.position[1] = 0.0f;
	s.objects[4].world.position[2] = 0.0f;
	s.objects[4].render_radius = 1.0f;
	CHECK(hcu_render_objects_object_visible_in_view(&s, &s.views[0], 3u));
	CHECK(!hcu_render_objects_object_visible_in_view(&s, &s.views[0], 4u));
	s.objects[4].world.position[0] = 200.0f;
	CHECK(!hcu_render_objects_object_visible_in_view(&s, &s.views[0], 4u));
	s.objects[4].render_radius = 0.0f;
	CHECK(hcu_render_objects_object_visible_in_view(&s, &s.views[0], 4u));
	s.objects[4].render_radius = 1.0f;
	/* Boundary spheres intersect the native frustum; fully outside side and
	 * near planes are rejected. The renderer ignores camera roll, and invalid
	 * viewport metadata leaves the object visible. */
	s.objects[4].world.position[0] = 10.0f;
	/* Windows keep the single-player horizontal angle (hcu_views_fov_aspect), so the side planes sit at
	 * tan(vfov/2) * 512/448 = 0.6243, not at the 640x480 window's own aspect. */
	s.objects[4].world.position[1] = 6.2f;
	s.objects[4].world.position[2] = 0.0f;
	s.objects[4].render_radius = 0.05f;
	CHECK(hcu_render_objects_object_visible_in_view(&s, &s.views[0], 4u));
	s.objects[4].world.position[1] = 6.8f;
	CHECK(!hcu_render_objects_object_visible_in_view(&s, &s.views[0], 4u));
	s.objects[4].world.position[1] = 0.0f;
	s.objects[4].world.position[0] = 0.01f;
	CHECK(!hcu_render_objects_object_visible_in_view(&s, &s.views[0], 4u));
	s.objects[4].world.position[0] = 0.08f;
	s.objects[4].render_radius = 0.05f;
	CHECK(hcu_render_objects_object_visible_in_view(&s, &s.views[0], 4u));
	/* Split windows keep the single-player horizontal angle, so a wide short window (the three-view top, about
	 * 2.3:1) sees less vertically than the single-view rectangle. Verify an admission frustum uses the chosen
	 * output layout: this point is 0.4 up per unit forward, inside the single view (vertical half-tangent 0.546)
	 * and outside the wide window's (0.268). */
	{
		hcu_render_layout layout;
		hcu_render_objects_frustum frustum;
		halo_ps2_frame_view layout_view = s.views[0];
		s.objects[4].world.position[0] = 10.0f;
		s.objects[4].world.position[1] = 0.0f;
		s.objects[4].world.position[2] = 4.0f;
		s.objects[4].render_radius = 0.05f;
		CHECK(hcu_render_layout_compute(1u, 512, 448, &layout) == 0);
		CHECK(hcu_render_objects_frustum_build_aspect(&layout_view,
			(float)layout.views[0].w / (float)layout.views[0].h, &frustum));
		CHECK(hcu_render_objects_object_visible_with_frustum(&s, &layout_view, 4u, &frustum));
		CHECK(hcu_render_layout_compute(3u, 512, 448, &layout) == 0);
		CHECK(hcu_render_objects_frustum_build_aspect(&layout_view,
			(float)layout.views[0].w / (float)layout.views[0].h, &frustum));
		CHECK(!hcu_render_objects_object_visible_with_frustum(&s, &layout_view, 4u, &frustum));
		/* Sideways the windows agree: 6.2 is inside 0.6243 * 10 everywhere, 6.8 outside everywhere. */
		s.objects[4].world.position[2] = 0.0f;
		s.objects[4].world.position[1] = 6.2f;
		CHECK(hcu_render_objects_object_visible_with_frustum(&s, &layout_view, 4u, &frustum));
		s.objects[4].world.position[1] = 6.8f;
		CHECK(!hcu_render_objects_object_visible_with_frustum(&s, &layout_view, 4u, &frustum));
		s.objects[4].world.position[1] = 0.0f;
		/* For every supported layout, test the actual rectangle aspect for each
		 * view. This guards the asymmetric three-view top/bottom geometry. */
		{
			uint32_t views, v;
			for (views = 1u; views <= 4u; ++views) {
				CHECK(hcu_render_layout_compute(views, 512, 448, &layout) == 0);
				for (v = 0; v < views; ++v) {
					float aspect = (float)layout.views[v].w / (float)layout.views[v].h;
					CHECK(aspect > 1.0f && aspect <= 2.4f);
				}
			}
		}
		/* A point comfortably inside the single-view frustum remains admitted. */
		s.objects[4].world.position[1] = 5.0f;
		s.objects[4].world.position[2] = 0.0f;
		CHECK(hcu_render_objects_frustum_build_aspect(&layout_view, 512.0f / 448.0f, &frustum));
		CHECK(hcu_render_objects_object_visible_with_frustum(&s, &layout_view, 4u, &frustum));
	}
	{
		halo_ps2_frame_view rolled = s.views[0];
		hcu_render_objects_frustum frustum;
		rolled.camera.up[0] = 0.0f; rolled.camera.up[1] = 1.0f; rolled.camera.up[2] = 0.0f;
		s.objects[4].world.position[0] = 10.0f;
		s.objects[4].world.position[2] = 8.0f;
		s.objects[4].render_radius = 0.1f;
		CHECK(hcu_render_objects_frustum_build(&rolled, &frustum));
		CHECK(!hcu_render_objects_object_visible_in_view(&s, &rolled, 4u));
		rolled.camera.viewport_bounds[2] = rolled.camera.viewport_bounds[0];
		CHECK(!hcu_render_objects_frustum_build(&rolled, &frustum));
		CHECK(hcu_render_objects_object_visible_in_view(&s, &rolled, 4u));
	}
	models_table(models);
	memset(&counters, 0, sizeof counters);
	memset(found, 0, sizeof found);
	CHECK(hcu_render_objects_select(&s, 0u, models, 2u, draw,
		HCU_OBJECTS_MAX_DRAW, &count, &counters) == 0);
	CHECK(count == 1u); /* visible opponents survive; the rear weapon is frustum culled */
	for (oi = 0; oi < count; ++oi) found[draw[oi].object_index] = 1u;
	CHECK(!found[0] && !found[1] && !found[2] && found[3] && !found[4]);
	/* Third-person keeps both biped subtrees, but CE-hidden inventory stays hidden. */
	memset(&counters, 0, sizeof counters);
	memset(found, 0, sizeof found);
	CHECK(hcu_render_objects_select(&s, 1u, models, 2u, draw,
		HCU_OBJECTS_MAX_DRAW, &count, &counters) == 0);
	CHECK(count == 3u);
	for (oi = 0; oi < count; ++oi) found[draw[oi].object_index] = 1u;
	CHECK(found[0] && found[1] && !found[2] && found[3] && !found[4]);
	return 0;
}

/* Four views share one biped and one weapon. The bank keeps one object record and one palette range, every
 * view references both, and the unique identity set counts each source identity once across the views. */
static int test_four_view_dedup(void)
{
	halo_ps2_frame_snapshot s;
	halo_ps2_snapshot_matrix4x3 pal[3];
	hcu_render_objects_model models[HCU_OBJECTS_MAX_MODELS];
	hcu_render_object_draw draw[HCU_OBJECTS_MAX_DRAW];
	hcu_render_objects_counters c;
	hcu_render_drawn_identity_set ids;
	hcu_render_synthetic_object o;
	uint32_t n = 0, v;
	int i;
	for (i = 0; i < 3; i++) pal[i] = mat_at((float)i, 0.0f, 0.0f);
	CHECK(hcu_render_synthetic_begin(&s, 7u, 42u, 4u) == 0);
	for (v = 0; v < 4u; v++) {
		/* Views are appended in order; each view references the shared table. */
		CHECK(hcu_render_synthetic_view(&s, v, &kcam) == 0);
		memset(&o, 0, sizeof o);
		o.resource_id = 100; o.definition_index = 5; o.type = HCU_OBJECTS_TYPE_BIPED;
		o.flags = HCU_OBJECTS_FLAG_SKINNED; o.palette_count = 3; o.world = mat_at(1, 2, 3); o.palette = pal;
		CHECK(hcu_render_synthetic_object_add(&s, v, 0, &o) == 0);   /* first view creates, others dedupe */
		memset(&o, 0, sizeof o);
		o.resource_id = 200; o.definition_index = 9; o.type = HCU_OBJECTS_TYPE_WEAPON; o.world = mat_at(4, 5, 6);
		CHECK(hcu_render_synthetic_object_add(&s, v, 1, &o) == 0);
	}

	CHECK(s.view_count == 4 && s.object_count == 2);       /* one record per source identity */
	CHECK(s.palette_count == 3);                            /* the shared palette is stored once */
	CHECK(s.view_ref_count == 8);                           /* 4 views x 2 shared objects */
	for (v = 0; v < 4u; v++)
		CHECK(s.views[v].view_ref_count == 2 && s.views[v].view_ref_first == 2u * v);
	models_table(models);
	memset(&c, 0, sizeof c);
	memset(&ids, 0, sizeof ids);
	for (v = 0; v < 4u; v++) {
		CHECK(hcu_render_objects_select(&s, v, models, 2, draw, HCU_OBJECTS_MAX_DRAW, &n, &c) == 0);
		CHECK(n == 2 && draw[0].object_index == 0 && draw[1].object_index == 1);
		CHECK(draw[0].palette_first == 0 && draw[0].palette_count == 3);
		CHECK(hcu_render_objects_note_submission(&c, &ids, HCU_OBJECTS_TYPE_BIPED,
			draw[0].object_index, draw[0].generation) == 0);
		CHECK(hcu_render_objects_note_submission(&c, &ids, HCU_OBJECTS_TYPE_WEAPON,
			draw[1].object_index, draw[1].generation) == 0);
	}
	CHECK(c.views_seen == 4 && c.failures == 0 && c.deduped == 0);  /* deduped counts repeats inside one view only */
	CHECK(c.submitted_bipeds == 4u && c.submitted_weapons == 4u);   /* per-view submissions */
	CHECK(c.unique_bipeds == 1u && c.unique_weapons == 1u);         /* identities across the 4 views */
	CHECK(ids.count == 2u && ids.overflow == 0u);
	return 0;
}

static int test_submitted_category_counters(void)
{
	hcu_render_objects_counters c;
	hcu_render_drawn_identity_set ids;
	memset(&c, 0, sizeof c);
	memset(&ids, 0, sizeof ids);
	/* Calls model the post-obj_render_pass success site: repeat view submissions count, but the
	 * source identity remains unique across views/frames. Unknown types do not enter qualification. */
	CHECK(hcu_render_objects_note_submission(&c, &ids, HCU_OBJECTS_TYPE_BIPED, 4u, 2u) == 0);
	CHECK(hcu_render_objects_note_submission(&c, &ids, HCU_OBJECTS_TYPE_BIPED, 4u, 2u) == 0);
	CHECK(hcu_render_objects_note_submission(&c, &ids, HCU_OBJECTS_TYPE_VEHICLE, 5u, 1u) == 0);
	CHECK(hcu_render_objects_note_submission(&c, &ids, HCU_OBJECTS_TYPE_WEAPON, 6u, 3u) == 0);
	CHECK(c.submitted_bipeds == 2u && c.submitted_vehicles == 1u && c.submitted_weapons == 1u);
	CHECK(c.unique_bipeds == 1u && c.unique_vehicles == 1u && c.unique_weapons == 1u);
	CHECK(ids.count == 3u && ids.overflow == 0u);
	CHECK(hcu_render_objects_note_submission(&c, &ids, HCU_OBJECTS_TYPE_EFFECT, 7u, 1u) ==
		HCU_RENDER_CONTENT_E_ARGUMENT);
	CHECK(c.submitted_bipeds == 2u && c.submitted_vehicles == 1u && c.submitted_weapons == 1u);
	return 0;
}

static int test_first_person_select(void)
{
	halo_ps2_frame_snapshot s;
	halo_ps2_snapshot_matrix4x3 pal[3];
	hcu_render_objects_model models[HCU_OBJECTS_MAX_MODELS];
	hcu_render_first_person_draw draw[2];
	hcu_render_objects_counters c;
	uint32_t n;
	CHECK(build_two_views(&s, pal) == 0);
	models_table(models);
	/* CE selected model 200 as the gun and model 100 as the arms; these are
	 * distinct tag resources and use separate model-order pose ranges. */
	s.views[0].flags |= HALO_PS2_FRAME_VIEW_FIRST_PERSON;
	s.views[0].first_person_weapon_resource_slot = 1u;
	s.views[0].first_person_weapon_palette_first = 3u;
	s.views[0].first_person_weapon_palette_count = 2u;
	s.views[0].first_person_hands_resource_slot = 0u;
	s.views[0].first_person_hands_palette_first = 5u;
	s.views[0].first_person_hands_palette_count = 3u;
	s.palette_count = 8u;
	memset(&c, 0, sizeof c);
	CHECK(hcu_render_objects_select_first_person(&s, 0, models, 2, draw, &n, &c) == 0);
	CHECK(n == 2 && draw[0].kind == HCU_OBJECTS_FP_WEAPON &&
		draw[0].resource_id == 200u && draw[0].model_slot == 1u &&
		draw[0].palette_first == 3u && draw[0].palette_count == 2u);
	CHECK(draw[1].kind == HCU_OBJECTS_FP_HANDS && draw[1].resource_id == 100u &&
		draw[1].model_slot == 0u && draw[1].palette_first == 5u &&
		draw[1].palette_count == 3u);
	CHECK(c.first_person_model_hits == 2u && c.first_person_model_misses == 0u && c.failures == 0u);
	s.resources[1].generation++;
	memset(&c, 0, sizeof c);
	CHECK(hcu_render_objects_select_first_person(&s, 0, models, 2, draw, &n, &c) == 0);
	CHECK(n == 1 && draw[0].kind == HCU_OBJECTS_FP_HANDS &&
		c.first_person_stale_resources == 1u && c.failures == 1u);
	s.resources[1].generation--;

	/* A resource miss is explicit and cannot fall back to the world weapon. */
	s.resources[1].id = 999u;
	memset(&c, 0, sizeof c);
	CHECK(hcu_render_objects_select_first_person(&s, 0, models, 2, draw, &n, &c) == 0);
	CHECK(n == 1 && draw[0].kind == HCU_OBJECTS_FP_HANDS &&
		c.first_person_model_misses == 1u && c.first_person_model_hits == 1u &&
		c.failures == 1u);
	s.resources[1].id = 200u;
	s.views[0].first_person_weapon_palette_count = 1u;
	memset(&c, 0, sizeof c);
	CHECK(hcu_render_objects_select_first_person(&s, 0, models, 2, draw, &n, &c) == 0);
	CHECK(n == 1 && draw[0].kind == HCU_OBJECTS_FP_HANDS && c.failures == 1u);
	return 0;
}

static int test_parity(void)
{
	hcu_render_parity_record store[4];
	hcu_render_parity_log log;
	hcu_render_object_draw d[3];
	hcu_render_objects_counters c;
	memset(d, 0, sizeof d);
	memset(&c, 0, sizeof c);
	d[0].view = 0; d[0].definition_index = 5; d[0].resource_id = 100; d[0].type = HCU_OBJECTS_TYPE_BIPED;
	d[1].view = 0; d[1].definition_index = 9; d[1].resource_id = 200; d[1].type = HCU_OBJECTS_TYPE_WEAPON;
	d[2].view = 1; d[2].definition_index = 7; d[2].resource_id = 300; d[2].type = HCU_OBJECTS_TYPE_VEHICLE;
	CHECK(hcu_render_parity_log_init(&log, store, 4) == 0);
	CHECK(hcu_render_objects_parity(&log, 0, d, 3, &c) == 0);
	CHECK(log.count == 3 && c.parity_dropped == 0);
	CHECK(store[0].kind == HCU_RENDER_PARITY_OBJECT && store[0].surface_id == 5 && store[0].material_id == -1);
	CHECK(store[0].resource_id == 100 && store[1].kind == HCU_RENDER_PARITY_WEAPON);
	CHECK(store[2].kind == HCU_RENDER_PARITY_VEHICLE && store[2].view == 1 && store[2].resource_id == 300);
	CHECK(hcu_render_objects_parity(&log, 0, d, 3, &c) == 0);
	CHECK(log.count == 4 && log.dropped == 2 && c.parity_dropped == 2);
	return 0;
}

static int test_residency_policy(void)
{
	CHECK(hcu_render_objects_residency_priority(HCU_OBJECTS_TYPE_BIPED) == 0);
	CHECK(hcu_render_objects_residency_priority(HCU_OBJECTS_TYPE_WEAPON) == 0);
	CHECK(hcu_render_objects_residency_priority(HCU_OBJECTS_TYPE_VEHICLE) == 1);
	CHECK(hcu_render_objects_residency_priority(HCU_OBJECTS_TYPE_EFFECT) == 2);
	CHECK(hcu_render_objects_residency_priority(99) == 3);
	/* No resource can be evicted before its draw/upload chain fence is observed. */
	CHECK(!hcu_render_objects_residency_may_evict(1, 0, 0));
	CHECK(!hcu_render_objects_residency_may_evict(1, 0, -1));
	CHECK(!hcu_render_objects_residency_may_evict(1, 1, 1));
	CHECK(!hcu_render_objects_residency_may_evict(0, 0, 1));
	CHECK(hcu_render_objects_residency_may_evict(1, 0, 1));
	/* C3.3 pin check: a pinned entry that would otherwise be evictable is refused and counted. */
	{
		uint32_t refused = 0;
		CHECK(hcu_render_objects_residency_victim_ok(1, 0, 1, 0u, &refused) == 1 && refused == 0);
		CHECK(hcu_render_objects_residency_victim_ok(1, 0, 1, 1u, &refused) == 0 && refused == 1);
		CHECK(hcu_render_objects_residency_victim_ok(1, 0, 1, 2u, &refused) == 0 && refused == 2);
		/* Pins do not change the fence or reference rules, and do not count those refusals. */
		CHECK(hcu_render_objects_residency_victim_ok(1, 0, 0, 1u, &refused) == 0 && refused == 2);
		CHECK(hcu_render_objects_residency_victim_ok(1, 1, 1, 1u, &refused) == 0 && refused == 2);
		CHECK(hcu_render_objects_residency_victim_ok(0, 0, 1, 1u, &refused) == 0 && refused == 2);
	}
	/* C3.objects priority displacement: only a strictly less important (larger rank) loaded entry is a victim. */
	{
		uint32_t refused = 0;
		CHECK(HCU_OBJECTS_RANK_UNUSED > 3u);
		CHECK(hcu_render_objects_residency_rank_victim_ok(1, HCU_OBJECTS_RANK_UNUSED, 0u, 1, 0u, &refused) == 1);
		CHECK(hcu_render_objects_residency_rank_victim_ok(1, 2u, 1u, 1, 0u, &refused) == 1);   /* effect displaced by vehicle */
		CHECK(hcu_render_objects_residency_rank_victim_ok(1, 1u, 1u, 1, 0u, &refused) == 0);   /* equal rank keeps its entry */
		CHECK(hcu_render_objects_residency_rank_victim_ok(1, 0u, 1u, 1, 0u, &refused) == 0);   /* biped never displaced by vehicle */
		CHECK(refused == 0);
		CHECK(hcu_render_objects_residency_rank_victim_ok(1, 2u, 1u, 1, 1u, &refused) == 0 && refused == 1);  /* pinned */
		CHECK(hcu_render_objects_residency_rank_victim_ok(1, 2u, 1u, 0, 0u, &refused) == 0 && refused == 1);  /* fence */
		CHECK(hcu_render_objects_residency_rank_victim_ok(0, 2u, 1u, 1, 0u, &refused) == 0 && refused == 1);  /* not loaded */
	}
	/* No-churn victim tiers: nothing in view goes unless it is far and has a resident stand-in; a model out of
	 * view is held 60 frames after it was last drawn. */
	CHECK(hcu_render_objects_residency_victim_tier(1, 0u, 0.50f, 1, 0) == -1);       /* near, in view */
	CHECK(hcu_render_objects_residency_victim_tier(1, 0u, 0.05f, 0, 0) == -1);       /* far but no stand-in */
	CHECK(hcu_render_objects_residency_victim_tier(1, 0u, 0.05f, 1, 0) == 2);        /* far, stand-in resident */
	CHECK(hcu_render_objects_residency_victim_tier(1, 0u, HCU_OBJECTS_EVICT_FAR_APP, 1, 0) == -1);
	CHECK(hcu_render_objects_residency_victim_tier(0, 59u, 0.0f, 0, 0) == -1);       /* drawn under 2 s ago */
	CHECK(hcu_render_objects_residency_victim_tier(0, 60u, 0.0f, 0, 0) == 0);        /* behind camera, large */
	CHECK(hcu_render_objects_residency_victim_tier(0, 60u, 0.0f, 0, 1) == 1);        /* behind camera, small */
	CHECK(hcu_render_objects_residency_victim_tier(0, 0xFFFFFFFFu, 0.0f, 0, 0) == 0); /* never drawn */
	/* An individually oversized model is a real pool refusal, not an eviction attempt. */
	CHECK(hcu_render_objects_pool_request_fits(1024, 2048));
	CHECK(!hcu_render_objects_pool_request_fits(2049, 2048));
	CHECK(!hcu_render_objects_pool_request_fits(0, 2048));
	CHECK(hcu_render_objects_residency_pre_admit_allowed(0u, 0, 1, 10u, 3u));
	CHECK(!hcu_render_objects_residency_pre_admit_allowed(1u, 0, 1, 10u, 3u));
	CHECK(!hcu_render_objects_residency_pre_admit_allowed(0u, 1, 1, 10u, 3u));
	CHECK(!hcu_render_objects_residency_pre_admit_allowed(0u, 0, 0, 10u, 3u));
	CHECK(!hcu_render_objects_residency_pre_admit_allowed(0u, 0, 1, 0u, 3u));
	CHECK(!hcu_render_objects_residency_pre_admit_allowed(0u, 0, 1, 10u, 0u));
	CHECK(hcu_render_objects_residency_pre_admit_matches(10u, 3u, 10u, 3u));
	CHECK(!hcu_render_objects_residency_pre_admit_matches(10u, 3u, 11u, 3u));
	CHECK(!hcu_render_objects_residency_pre_admit_matches(10u, 3u, 10u, 4u));
	return 0;
}

/* Regression for a first-person asset switch while the previous view still owns
 * its snapshot read pin and GS chain. Admission must wait for both to retire;
 * once clear, the selected FP weapon outranks world/effect entries. Exercise
 * the production admission and victim predicates used by residency_frame(). */
static int test_fp_switch_cache_admission(void)
{
	uint32_t refused = 0;
	/* Full pool: old FP gun, hands, plus lower priority world/effect occupants. */
	CHECK(!hcu_render_objects_pool_request_fits(1u, 0u));
	CHECK(hcu_render_objects_residency_pre_admit_allowed(0u, 0, 1, 20u, 4u));
	/* Old reader/fence still active: must neither pre-admit nor evict. */
	CHECK(!hcu_render_objects_residency_pre_admit_allowed(1u, 0, 0, 20u, 4u));
	CHECK(!hcu_render_objects_residency_rank_victim_ok(1, 3u, 0u, 0, 0u, &refused));
	CHECK(!hcu_render_objects_residency_rank_victim_ok(1, 3u, 0u, 1, 1u, &refused));
	/* After prior readers and kick retire, sequence/generation match allows
	 * admission; lower priority occupants are legal victims, old FP/hands are not. */
	CHECK(hcu_render_objects_residency_pre_admit_allowed(0u, 0, 1, 21u, 4u));
	CHECK(hcu_render_objects_residency_pre_admit_matches(21u, 4u, 21u, 4u));
	CHECK(hcu_render_objects_residency_rank_victim_ok(1, 3u, 0u, 1, 0u, &refused));
	CHECK(!hcu_render_objects_residency_rank_victim_ok(1, 0u, 0u, 1, 0u, &refused));
	CHECK(!hcu_render_objects_residency_pre_admit_matches(21u, 4u, 22u, 4u));
	return 0;
}

static int test_pool_best_fit(void)
{
	static const hcu_render_objects_pool_segment segments[] = {
		{0u, 200u, 0u}, {200u, 150u, 0u}, {350u, 300u, 0u},
		{650u, 512u, 1u}, {1162u, 150u, 0u}
	};
	/* A first-fit choice would consume the 200-byte hole. Best-fit uses the
	 * 150-byte hole and leaves the larger contiguous run for a later request. */
	CHECK(hcu_render_objects_pool_best_fit_index(segments, 5u, 140u) == 1);
	CHECK(hcu_render_objects_pool_best_fit_index(segments, 5u, 250u) == 2);
	CHECK(hcu_render_objects_pool_best_fit_index(segments, 5u, 513u) == -1);
	CHECK(hcu_render_objects_pool_best_fit_index(segments, 5u, 0u) == -1);
	CHECK(hcu_render_objects_pool_best_fit_index(NULL, 5u, 1u) == -1);
	return 0;
}

static int test_pin(void)
{
	static unsigned char storage[1u << 20] __attribute__((aligned(16)));
	halo_ps2_frame_snapshot s;
	halo_ps2_snapshot_matrix4x3 pal[3];
	hcu_render_objects_pin_t pin;
	hcu_render_objects_counters c;
	const halo_ps2_frame_snapshot *p;
	uint32_t seq;
	memset(&c, 0, sizeof c);
	CHECK(hcu_snapshot_bank_storage_required() <= sizeof storage);
	CHECK(hcu_snapshot_bank_bind(storage, hcu_snapshot_bank_storage_required()) == 0);
	CHECK(hcu_render_objects_pin(&pin, &c) == NULL);          /* nothing published yet */
	CHECK(c.pin_refusals == 1);
	CHECK(build_two_views(&s, pal) == 0);
	hcu_snapshot_bank_set_map_generation(s.map_generation);
	{
		halo_ps2_frame_snapshot *slot = hcu_snapshot_bank_begin_write();
		CHECK(slot != NULL);
		memcpy(slot, &s, sizeof s);
		CHECK(hcu_snapshot_bank_commit(slot) == 0);
	}
	p = hcu_render_objects_pin(&pin, &c);
	CHECK(p != NULL && c.pins == 1);
	seq = p->sequence;
	for (int k = 0; k < 2; k++) {
		halo_ps2_frame_snapshot *slot = hcu_snapshot_bank_begin_write();
		CHECK(slot != NULL);             /* the pinned slot is never handed out */
		CHECK(slot != (halo_ps2_frame_snapshot *)p);
		memcpy(slot, &s, sizeof s);
		slot->frame_index = 1000u + (uint32_t)k;
		CHECK(hcu_snapshot_bank_commit(slot) == 0);
	}
	CHECK(p->sequence == seq && p->frame_index == 42u);       /* pinned data unchanged */
	CHECK(hcu_snapshot_bank_unbind() != 0);                   /* refused while pinned */
	hcu_render_objects_unpin(&pin, &c);
	CHECK(c.unpins == 1);
	hcu_render_objects_unpin(&pin, &c);                       /* second unpin is a no-op */
	CHECK(c.unpins == 1);
	CHECK(hcu_snapshot_bank_unbind() == 0);
	return 0;
}

/* C3.6: pose hash, pose tracking, effect requests and the parity summary identity. */
static int test_c3_6(void)
{
	halo_ps2_frame_snapshot s;
	halo_ps2_snapshot_matrix4x3 pal[3];
	hcu_render_synthetic_object o;
	hcu_render_objects_counters c;
	hcu_render_effect_draw fx[4];
	hcu_render_pose_tracker tr;
	hcu_render_parity_record recs[3];
	hcu_render_parity_log log;
	hcu_render_parity_summary sum, sum2;
	uint32_t h0, h1, count = 0;
	int i;

	for (i = 0; i < 3; i++) pal[i] = mat_at((float)i, 1.0f, 0.0f);
	CHECK(hcu_render_synthetic_begin(&s, 7u, 3u, 1u) == 0);
	CHECK(hcu_render_synthetic_view(&s, 0, &kcam) == 0);
	memset(&o, 0, sizeof o);
	o.resource_id = 100; o.definition_index = 5; o.type = HCU_OBJECTS_TYPE_VEHICLE;
	o.flags = HCU_OBJECTS_FLAG_SKINNED; o.palette_count = 3; o.palette = pal; o.world = mat_at(0, 0, 0);
	CHECK(hcu_render_synthetic_object_add(&s, 0, 0, &o) == 0);

	/* pose hash: deterministic, sensitive to one matrix, zero for an empty palette */
	h0 = hcu_render_objects_pose_hash(pal, 3, 0, 3);
	CHECK(h0 != 0u && h0 == hcu_render_objects_pose_hash(pal, 3, 0, 3));
	CHECK(hcu_render_objects_pose_hash(pal, 3, 0, 0) == 0u);
	CHECK(hcu_render_objects_pose_hash(pal, 3, 2, 2) == 0u);   /* range past the palette: refused */
	pal[2].position[1] += 0.25f;
	h1 = hcu_render_objects_pose_hash(pal, 3, 0, 3);
	CHECK(h1 != h0);

	/* pose tracker: first sight is silent, a changed palette counts as a change, equal counts as static */
	memset(&tr, 0, sizeof tr);
	memset(&c, 0, sizeof c);
	CHECK(hcu_render_pose_track(&tr, 0, 1u, h0, &c) == 0);
	CHECK(hcu_render_pose_track(&tr, 0, 1u, h1, &c) == 1);
	CHECK(hcu_render_pose_track(&tr, 0, 1u, h1, &c) == 0);
	CHECK(c.pose_changes == 1 && c.pose_static == 1);
	CHECK(hcu_render_pose_track(&tr, 0, 2u, h0, &c) == 0);   /* new generation: not a change */
	CHECK(hcu_render_pose_track(&tr, HCU_OBJECTS_POSE_TRACK, 1u, h0, &c) == HCU_RENDER_CONTENT_E_ARGUMENT);
	CHECK(hcu_render_objects_track_poses(&s, &tr, &c) == 0);
	CHECK(c.pose_changes == 1);                              /* generation 1 object 0 now has h1 -> h0 change */

	/* FX table: owner in view 0 and visible to view 0 is selected; a request whose view_mask
	 * excludes view 0, an owner outside the view, or a NaN position is not */
	s.fx_request_count = 5;
	s.fx_requests[0].kind = HALO_PS2_FRAME_FX_PARTICLE_SYSTEM; s.fx_requests[0].owner_object = 0;
	s.fx_requests[0].view_mask = 0x1; s.fx_requests[0].permutation = 4; s.fx_requests[0].scale = 2.0f;
	s.fx_requests[0].flags = HALO_PS2_FRAME_FX_NATIVE_GEOMETRY;
	s.fx_requests[0].decal_geometry_vertex_count = 4u;
	s.fx_requests[0].position[0] = 1.0f; s.fx_requests[0].position[1] = 2.0f; s.fx_requests[0].position[2] = 3.0f;
	s.fx_requests[1].kind = HALO_PS2_FRAME_FX_DECAL; s.fx_requests[1].owner_object = 0;
	s.fx_requests[1].view_mask = 0x2; s.fx_requests[1].position[0] = 1.0f;
	s.fx_requests[2].kind = HALO_PS2_FRAME_FX_DECAL; s.fx_requests[2].owner_object = 0;
	s.fx_requests[2].view_mask = 0x1; s.fx_requests[2].position[0] = 1.0f;
	s.fx_requests[2].flags = HALO_PS2_FRAME_FX_NATIVE_GEOMETRY;
	s.fx_requests[2].decal_geometry_vertex_count = 4u;
	s.fx_requests[2].decal_surface_id = 0x341u;
	s.fx_requests[2].decal_intensity = 0.75f;
	s.fx_requests[2].decal_color_argb[0] = 0.8f; s.fx_requests[2].decal_color_argb[1] = 0.4f;
	s.fx_requests[2].decal_color_argb[2] = 0.2f; s.fx_requests[2].decal_color_argb[3] = 1.0f;
	HALO_PS2_FRAME_FX_DECAL_SET_SHADER(s.fx_requests[2].flags, 2u, 1u);
	for (unsigned vertex = 0; vertex < 4u; ++vertex) {
		s.fx_requests[2].decal_geometry[vertex].position[0] = (float)vertex;
		s.fx_requests[2].decal_geometry[vertex].position[1] = 2.0f;
		s.fx_requests[2].decal_geometry[vertex].position[2] = 3.0f;
		s.fx_requests[2].decal_geometry[vertex].uv[0] = (float)vertex / 4.0f;
		s.fx_requests[2].decal_geometry[vertex].uv[1] = 0.5f;
	}
	s.fx_requests[3].kind = HALO_PS2_FRAME_FX_PARTICLE; s.fx_requests[3].owner_object = HALO_PS2_FRAME_NONE_U16;
	s.fx_requests[3].view_mask = 0x1; s.fx_requests[3].resource_id = 77; s.fx_requests[3].permutation = 3;
	s.fx_requests[3].particle_flags = HALO_PS2_FRAME_PARTICLE_ATTACHED_TO_LOCAL_PLAYER;
	s.fx_requests[3].flags |= HALO_PS2_FRAME_FX_FIRST_PERSON;
	s.fx_requests[3].lifespan_sec = 1.0f;
	s.fx_requests[3].sequence_index = 2; s.fx_requests[3].frame_index = 5;
	s.fx_requests[3].bitmap_width = 256; s.fx_requests[3].bitmap_height = 128; s.fx_requests[3].sprite_uv[0] = 0.25f;
	s.fx_requests[3].sprite_uv[1] = 0.75f; s.fx_requests[3].sprite_uv[2] = 0.125f;
	s.fx_requests[3].sprite_uv[3] = 0.875f; s.fx_requests[3].color_argb[0] = 0.5f;
	s.fx_requests[4].kind = HALO_PS2_FRAME_FX_CONTRAIL;
	s.fx_requests[4].owner_object = HALO_PS2_FRAME_NONE_U16; s.fx_requests[4].view_mask = 0x1;
	s.fx_requests[4].scale = 0.4f; s.fx_requests[4].segment_end_width = 0.2f;
	s.fx_requests[4].segment_end_color_argb[0] = 0.75f;
	memset(&c, 0, sizeof c);
	CHECK(hcu_render_effects_select(&s, 0, fx, 4, &count, &c) == 0);
	CHECK(count == 4 && fx[0].kind == HALO_PS2_FRAME_FX_PARTICLE_SYSTEM && fx[0].permutation == 4);
	CHECK(fx[0].owner_object == 0 && fx[0].scale == 2.0f);
	CHECK(fx[0].native_geometry == s.fx_requests[0].decal_geometry &&
		(fx[0].flags & HALO_PS2_FRAME_FX_NATIVE_GEOMETRY));
	CHECK(fx[1].kind == HALO_PS2_FRAME_FX_DECAL && fx[1].native_surface_id == s.fx_requests[2].decal_surface_id);
	CHECK(fx[1].native_geometry == s.fx_requests[2].decal_geometry && fx[1].decal_intensity == 0.75f);
	CHECK(fx[1].color_argb[0] == 0.8f && fx[1].color_argb[2] == 0.2f &&
		fx[1].framebuffer_blend_function == 2u && fx[1].framebuffer_fade_mode == 1u);
	CHECK(fx[2].kind == HALO_PS2_FRAME_FX_PARTICLE && fx[2].resource_id == 77 && fx[2].permutation == 3);
	CHECK(fx[2].particle_flags == HALO_PS2_FRAME_PARTICLE_ATTACHED_TO_LOCAL_PLAYER &&
		(fx[2].flags & HALO_PS2_FRAME_FX_FIRST_PERSON) && fx[2].sequence_index == 2 &&
		fx[2].frame_index == 5 && fx[2].bitmap_width == 256 && fx[2].bitmap_height == 128);
	CHECK(fx[2].sprite_uv[0] == 0.25f && fx[2].sprite_uv[3] == 0.875f && fx[2].color_argb[0] == 0.5f);
	CHECK(fx[3].kind == HALO_PS2_FRAME_FX_CONTRAIL && fx[3].segment_end_width == 0.2f &&
		fx[3].segment_end_color_argb[0] == 0.75f);
	CHECK(c.effects_selected == 4 && c.effects_refused == 0);
	CHECK(hcu_render_effects_select(&s, 0, fx, 0, &count, &c) == 0 && count == 0);
	CHECK(c.effects_refused == 0 && c.fx_budget_deferred == 4); /* valid requests defer when output capacity is zero */

	/* parity summary: per-kind counts, known materials, and a hash that moves with the identity */
	memset(recs, 0, sizeof recs);
	recs[0].kind = HCU_RENDER_PARITY_OBJECT; recs[0].surface_id = 4; recs[0].material_id = 11; recs[0].resource_id = 100;
	recs[1].kind = HCU_RENDER_PARITY_WEAPON; recs[1].surface_id = 1; recs[1].material_id = -1; recs[1].resource_id = 200;
	recs[2].kind = HCU_RENDER_PARITY_OBJECT; recs[2].surface_id = 4; recs[2].material_id = 12; recs[2].resource_id = 100;
	CHECK(hcu_render_parity_log_init(&log, recs, 3) == HCU_RENDER_CONTENT_OK);
	log.count = 3;
	CHECK(hcu_render_parity_summarize(&log, &sum) == HCU_RENDER_CONTENT_OK);
	CHECK(sum.records == 3 && sum.per_kind[HCU_RENDER_PARITY_OBJECT] == 2 && sum.per_kind[HCU_RENDER_PARITY_WEAPON] == 1);
	CHECK(sum.materials_known == 2 && sum.dropped == 0);
	recs[2].material_id = 13;
	CHECK(hcu_render_parity_summarize(&log, &sum2) == HCU_RENDER_CONTENT_OK);
	CHECK(sum2.hash != sum.hash);
	recs[2].material_id = 12;
	CHECK(hcu_render_parity_summarize(&log, &sum2) == HCU_RENDER_CONTENT_OK);
	CHECK(sum2.hash == sum.hash);
	return 0;
}

static float dist3(const float a[3], const float b[3])
{
	float d[3] = { a[0] - b[0], a[1] - b[1], a[2] - b[2] };
	return sqrtf(d[0] * d[0] + d[1] * d[1] + d[2] * d[2]);
}

/* C3.6(c): quad generation (billboard and decal orientation, flat colours), the view-mask filter and the
 * per-view cap. The EE clip and packet path is checked by the EE syntax build, not here. */
static int test_fx_quads(void)
{
	halo_ps2_frame_snapshot s;
	hcu_render_synthetic_object o;
	hcu_render_effect_draw e;
	hcu_render_effect_draw out[HCU_FX_MAX_PER_VIEW];
	hcu_render_objects_counters c;
	hcu_render_fx_quad q;
	halo_ps2_snapshot_camera cam_bad;
	float right[3], up[3], centre[3] = { 5.0f, 1.0f, 2.0f };
	uint8_t rgba_a[4], rgba_b[4];
	uint32_t count = 0, k, i;

	/* camera basis from kcam (forward +x, up +z): right = -y, up = +z */
	CHECK(hcu_render_fx_camera_basis(&kcam, right, up) == 0);
	CHECK(fabsf(right[0]) < 1e-6f && fabsf(right[1] + 1.0f) < 1e-6f && fabsf(right[2]) < 1e-6f);
	CHECK(fabsf(up[0]) < 1e-6f && fabsf(up[1]) < 1e-6f && fabsf(up[2] - 1.0f) < 1e-6f);
	cam_bad = kcam;
	cam_bad.forward[0] = 0.0f; cam_bad.forward[2] = 1.0f;   /* forward parallel to up */
	CHECK(hcu_render_fx_camera_basis(&cam_bad, right, up) == HCU_RENDER_CONTENT_E_ARGUMENT);

	/* billboard: every corner lies in the plane through the centre perpendicular to the forward axis, and
	 * sits at scale * sqrt(2) from the centre; v[0] is (-right, -up) and v[2] is (+right, +up) */
	memset(&e, 0, sizeof e);
	e.kind = HALO_PS2_FRAME_FX_EFFECT; e.position[0] = 5.0f; e.position[1] = 1.0f; e.position[2] = 2.0f;
	e.scale = 0.5f;
	CHECK(hcu_render_fx_build_quad(&e, right, up, &q) == 0);
	for (k = 0; k < 4; k++) {
		CHECK(fabsf(q.v[k][0] - 5.0f) < 1e-5f);                       /* dot(forward, corner - centre) = 0 */
		CHECK(fabsf(dist3(q.v[k], centre) - 0.5f * sqrtf(2.0f)) < 1e-5f);
	}
	CHECK(fabsf(q.v[0][1] - 1.5f) < 1e-5f && fabsf(q.v[0][2] - 1.5f) < 1e-5f);   /* -right -up */
	CHECK(fabsf(q.v[2][1] - 0.5f) < 1e-5f && fabsf(q.v[2][2] - 2.5f) < 1e-5f);   /* +right +up */
	CHECK(q.kind == HALO_PS2_FRAME_FX_EFFECT);

	/* the billboard follows the camera: a camera rolled 90 degrees about its forward axis turns the corners */
	{
		float r2[3], u2[3];
		halo_ps2_snapshot_camera rolled = kcam;
		rolled.up[0] = 0.0f; rolled.up[1] = 1.0f; rolled.up[2] = 0.0f;   /* up = +y: right = +z */
		CHECK(hcu_render_fx_camera_basis(&rolled, r2, u2) == 0);
		CHECK(fabsf(r2[2] - 1.0f) < 1e-6f && fabsf(u2[1] - 1.0f) < 1e-6f);
		CHECK(hcu_render_fx_build_quad(&e, r2, u2, &q) == 0);
		CHECK(fabsf(q.v[2][2] - 2.5f) < 1e-5f && fabsf(q.v[2][1] - 1.0f - 0.5f) < 1e-5f);
	}

	/* decal: the normal is forward. A +z normal keeps every corner at the decal's height; a -z normal
	 * (almost-vertical, so the fallback tangent is used) does too; a +x normal keeps the corners at its x */
	memset(&e, 0, sizeof e);
	e.kind = HALO_PS2_FRAME_FX_DECAL; e.position[0] = 1.0f; e.position[1] = 2.0f; e.position[2] = 3.0f;
	e.scale = 1.0f; e.forward[2] = 1.0f;
	CHECK(hcu_render_fx_build_quad(&e, right, up, &q) == 0);
	for (k = 0; k < 4; k++) {
		CHECK(fabsf(q.v[k][2] - 3.0f) < 1e-5f);
		CHECK(fabsf(dist3(q.v[k], e.position) - sqrtf(2.0f)) < 1e-5f);
	}
	e.forward[2] = -2.0f;
	CHECK(hcu_render_fx_build_quad(&e, right, up, &q) == 0);
	for (k = 0; k < 4; k++) CHECK(fabsf(q.v[k][2] - 3.0f) < 1e-5f);
	e.forward[0] = 1.0f; e.forward[2] = 0.0f;
	CHECK(hcu_render_fx_build_quad(&e, right, up, &q) == 0);
	for (k = 0; k < 4; k++) CHECK(fabsf(q.v[k][0] - 1.0f) < 1e-5f);
	/* zero forward: a decal falls back to a billboard facing the camera (all corners at x = centre x) */
	e.forward[0] = 0.0f;
	CHECK(hcu_render_fx_build_quad(&e, right, up, &q) == 0);
	for (k = 0; k < 4; k++) CHECK(fabsf(q.v[k][0] - 1.0f) < 1e-5f);

	/* refusals: LIGHT has no quad; scale must be finite and positive */
	e.kind = HALO_PS2_FRAME_FX_LIGHT; e.scale = 1.0f;
	CHECK(hcu_render_fx_build_quad(&e, right, up, &q) == HCU_RENDER_CONTENT_E_ARGUMENT);
	e.kind = HALO_PS2_FRAME_FX_EFFECT; e.scale = 0.0f;
	CHECK(hcu_render_fx_build_quad(&e, right, up, &q) == HCU_RENDER_CONTENT_E_ARGUMENT);
	e.scale = 0.0f / 0.0f;
	CHECK(hcu_render_fx_build_quad(&e, right, up, &q) == HCU_RENDER_CONTENT_E_ARGUMENT);

	/* Live particle sprite uses the selected atlas subrect, registration point, and CE size thresholds. */
	memset(&e, 0, sizeof e);
	e.kind = HALO_PS2_FRAME_FX_PARTICLE; e.position[0] = 10.0f; e.scale = 0.5f;
	e.runtime_oo_width = 0.01f; e.bitmap_width = 256; e.bitmap_height = 128; e.lifespan_sec = 1.0f;
	e.sprite_uv[0] = 0.25f; e.sprite_uv[1] = 0.75f; e.sprite_uv[2] = 0.25f; e.sprite_uv[3] = 0.75f;
	e.registration[0] = 0.25f; e.registration[1] = 0.25f;
	CHECK(hcu_render_fx_particle_build_quad(&e, &kcam, 448, &q) == 0);
	CHECK(fabsf(q.v[0][0] - 10.0f) < 1e-4f && fabsf(q.v[0][1] - 0.64f) < 1e-4f &&
		fabsf(q.v[0][2] + 0.64f) < 1e-4f);
	CHECK(fabsf(q.v[2][1] + 0.64f) < 1e-4f && fabsf(q.v[2][2] - 0.64f) < 1e-4f);
	/* CE applies bitmap width to both normalized UV offsets, even for this
	 * 256x128 selected sprite bitmap. */
	CHECK(fabsf((q.v[2][1] - q.v[0][1]) + 1.28f) < 1e-4f);
	e.sprite_orientation = 2u;
	e.forward[0] = 0.0f; e.forward[1] = 1.0f; e.forward[2] = 0.0f;
	CHECK(hcu_render_fx_particle_build_quad(&e, &kcam, 448, &q) == 0);
	{
		float ux = q.v[1][0] - q.v[0][0], uy = q.v[1][1] - q.v[0][1], uz = q.v[1][2] - q.v[0][2];
		float vx = q.v[3][0] - q.v[0][0], vy = q.v[3][1] - q.v[0][1], vz = q.v[3][2] - q.v[0][2];
		float cx = uy * vz - uz * vy, cy = uz * vx - ux * vz, cz = ux * vy - uy * vx;
		CHECK(sqrtf(cx * cx + cy * cy + cz * cz) > 1e-3f);
		CHECK(fabsf(ux * e.forward[0] + uy * e.forward[1] + uz * e.forward[2]) < 1e-4f);
		CHECK(fabsf(vx * e.forward[0] + vy * e.forward[1] + vz * e.forward[2]) < 1e-4f);
	}
	e.forward[0] = 0.0f; e.forward[1] = 0.0f; e.forward[2] = 1.0f;
	CHECK(hcu_render_fx_particle_build_quad(&e, &kcam, 448, &q) == 0); /* CE global-left fallback */
	e.sprite_orientation = 0u;
	e.forward[0] = e.forward[1] = e.forward[2] = 0.0f;
	{
		float particle_base = dist3(q.v[0], e.position);
		/* A viewer-facing CE contrail segment is a bounded strip between its two
		 * published endpoints, with independent start/end widths. */
	{
		hcu_render_effect_draw contrail;
		memset(&contrail, 0, sizeof contrail);
		contrail.kind = HALO_PS2_FRAME_FX_CONTRAIL;
		contrail.position[0] = 1.0f; contrail.position[2] = 1.0f;
		contrail.forward[0] = 2.0f; contrail.forward[2] = 1.0f;
		contrail.scale = 0.4f; contrail.segment_end_width = 0.2f;
		contrail.sprite_orientation = 4u;
		CHECK(hcu_render_fx_contrail_build_quad(&contrail, &kcam, &q) == 0);
			CHECK(fabsf((q.v[0][0] + q.v[1][0]) * 0.5f - 1.0f) < 1e-4f &&
				fabsf((q.v[2][0] + q.v[3][0]) * 0.5f - 2.0f) < 1e-4f);
			CHECK(fabsf(dist3(q.v[0], q.v[1]) - 0.4f) < 1e-4f &&
				fabsf(dist3(q.v[2], q.v[3]) - 0.2f) < 1e-4f);
		contrail.sprite_orientation = 3u;
		CHECK(hcu_render_fx_contrail_build_quad(&contrail, &kcam, &q) == 1); /* ground path is not a camera strip */
	}
		e.minimum_pixels = 100.0f;
		CHECK(hcu_render_fx_particle_build_quad(&e, &kcam, 448, &q) == 0);
		CHECK(dist3(q.v[0], e.position) > particle_base);
		e.age_sec = 1.0f;
		CHECK(hcu_render_fx_particle_build_quad(&e, &kcam, 448, &q) == 1);
		e.flags = HALO_PS2_FRAME_FX_PARTICLE_FINAL_SEQUENCE;
		e.age_sec = 1.2f;
		CHECK(hcu_render_fx_particle_build_quad(&e, &kcam, 448, &q) == 0);
	}

	/* flat colour per kind: the four drawn kinds differ, LIGHT is refused */
	CHECK(hcu_render_fx_flat_colour(HALO_PS2_FRAME_FX_EFFECT, rgba_a) == 0);
	CHECK(hcu_render_fx_flat_colour(HALO_PS2_FRAME_FX_PARTICLE_SYSTEM, rgba_b) == 0);
	CHECK(memcmp(rgba_a, rgba_b, 4) != 0);
	CHECK(hcu_render_fx_flat_colour(HALO_PS2_FRAME_FX_CONTRAIL, rgba_a) == 0);
	CHECK(hcu_render_fx_flat_colour(HALO_PS2_FRAME_FX_DECAL, rgba_b) == 0);
	CHECK(memcmp(rgba_a, rgba_b, 4) != 0);
	CHECK(hcu_render_fx_flat_colour(HALO_PS2_FRAME_FX_LIGHT, rgba_a) == HCU_RENDER_CONTENT_E_ARGUMENT);

	/* view mask and cap: 64 requests owned by object 0 (in both views), even ones visible to view 0 only,
	 * odd ones to view 1 only */
	CHECK(hcu_render_synthetic_begin(&s, 11u, 0u, 2u) == 0);
	CHECK(hcu_render_synthetic_view(&s, 0, &kcam) == 0);
	memset(&o, 0, sizeof o);
	o.resource_id = 100; o.definition_index = 5; o.type = HCU_OBJECTS_TYPE_BIPED; o.world = mat_at(0, 0, 0);
	CHECK(hcu_render_synthetic_object_add(&s, 0, 0, &o) == 0);
	CHECK(hcu_render_synthetic_view(&s, 1, &kcam) == 0);
	CHECK(hcu_render_synthetic_object_add(&s, 1, 0, &o) == 0);
	s.fx_request_count = HALO_PS2_FRAME_MAX_FX_REQUESTS;
	for (i = 0; i < s.fx_request_count; i++) {
		s.fx_requests[i].kind = HALO_PS2_FRAME_FX_PARTICLE_SYSTEM;
		s.fx_requests[i].owner_object = 0;
		s.fx_requests[i].view_mask = (i & 1u) ? 0x2u : 0x1u;
		s.fx_requests[i].scale = 1.0f;
		s.fx_requests[i].position[0] = (float)i;
	}
	memset(&c, 0, sizeof c);
	CHECK(hcu_render_effects_select(&s, 0, out, HCU_FX_MAX_PER_VIEW, &count, &c) == 0);
	CHECK(count == 32 && c.effects_selected == 32 && c.effects_refused == 0);
	for (i = 0; i < count; i++) CHECK((out[i].position[0] - (float)(2 * i)) == 0.0f);   /* even ones only */
	CHECK(hcu_render_effects_select(&s, 1, out, HCU_FX_MAX_PER_VIEW, &count, &c) == 0);
	CHECK(count == 32 && out[0].position[0] == 1.0f);
	/* all visible to view 0: the fixed cap holds even when the caller offers more room */
	for (i = 0; i < s.fx_request_count; i++) s.fx_requests[i].view_mask = 0x1u;
	memset(&c, 0, sizeof c);
	CHECK(hcu_render_effects_select(&s, 0, out, 1000u, &count, &c) == 0);
	CHECK(count == HCU_FX_MAX_PER_VIEW / 2u && c.effects_selected == HCU_FX_MAX_PER_VIEW / 2u &&
		c.effects_refused == 0 && c.fx_budget_deferred == 32u);
	CHECK(hcu_render_effects_select(&s, 0, out, 10u, &count, &c) == 0);
	CHECK(count == 10 && c.effects_selected == HCU_FX_MAX_PER_VIEW / 2u + 10u &&
		c.effects_refused == 0 && c.fx_budget_deferred == 86u);
	return 0;
}

/* C3.6(c): textured quad ST per corner, normalized, in the order of hcu_render_fx_quad.v. */
static int test_fx_corner_st(void)
{
	float st[2];
	hcu_render_fx_corner_st(0, st); CHECK(st[0] == 0.0f && st[1] == 1.0f);   /* (-,-) bottom-left */
	hcu_render_fx_corner_st(1, st); CHECK(st[0] == 1.0f && st[1] == 1.0f);   /* (+,-) bottom-right */
	hcu_render_fx_corner_st(2, st); CHECK(st[0] == 1.0f && st[1] == 0.0f);   /* (+,+) top-right */
	hcu_render_fx_corner_st(3, st); CHECK(st[0] == 0.0f && st[1] == 0.0f);   /* (-,+) top-left */
	hcu_render_fx_corner_st(6, st); CHECK(st[0] == 1.0f && st[1] == 0.0f);   /* corners wrap mod 4 */
	return 0;
}

/* C3.6 review fixes: world decals (owner NONE) are drawn by every view their mask names, owned effects still need a
 * view reference; the per-frame identity accumulator agrees with the summary hash over the same records. */
static int test_c3_6_unowned_fx_and_frame_identity(void)
{
	halo_ps2_frame_snapshot s;
	halo_ps2_snapshot_matrix4x3 pal[3];
	hcu_render_effect_draw out[HCU_FX_MAX_PER_VIEW];
	hcu_render_objects_counters c;
	hcu_render_parity_frame pf;
	hcu_render_parity_record store[4], rec;
	hcu_render_parity_log log;
	hcu_render_parity_summary sum;
	uint32_t count = 0, i;
	CHECK(build_two_views(&s, pal) == 0);
	s.fx_request_count = 3;
	s.fx_requests[0].kind = HALO_PS2_FRAME_FX_DECAL; s.fx_requests[0].owner_object = HALO_PS2_FRAME_NONE_U16;
	s.fx_requests[0].view_mask = 0x1; s.fx_requests[0].position[0] = 1.0f;
	s.fx_requests[1].kind = HALO_PS2_FRAME_FX_DECAL; s.fx_requests[1].owner_object = HALO_PS2_FRAME_NONE_U16;
	s.fx_requests[1].view_mask = 0x2; s.fx_requests[1].position[0] = 2.0f;
	s.fx_requests[2].kind = HALO_PS2_FRAME_FX_PARTICLE_SYSTEM; s.fx_requests[2].owner_object = 0;
	s.fx_requests[2].view_mask = 0x1; s.fx_requests[2].position[0] = 3.0f;
	memset(&c, 0, sizeof c);
	CHECK(hcu_render_effects_select(&s, 0, out, HCU_FX_MAX_PER_VIEW, &count, &c) == 0);
	CHECK(count == 2 && c.effects_selected == 2 && c.effects_refused == 0);   /* unowned decal + owned effect */
	CHECK(out[0].kind == HALO_PS2_FRAME_FX_DECAL && out[0].position[0] == 1.0f);
	CHECK(out[1].position[0] == 3.0f);
	CHECK(hcu_render_effects_select(&s, 1, out, HCU_FX_MAX_PER_VIEW, &count, &c) == 0);
	CHECK(count == 1 && out[0].position[0] == 2.0f);                           /* view 1 sees only its decal */

	/* per-frame accumulator: same words as the summary, so the hashes agree record for record */
	hcu_render_parity_frame_reset(&pf);
	CHECK(pf.records == 0 && pf.hash == 2166136261u);
	CHECK(hcu_render_parity_log_init(&log, store, 4) == 0);
	for (i = 0; i < 3; i++) {
		memset(&rec, 0, sizeof rec);
		rec.kind = i == 1 ? HCU_RENDER_PARITY_SKY : HCU_RENDER_PARITY_OBJECT;
		rec.surface_id = (int32_t)(5 + i); rec.material_id = -1; rec.resource_id = 100u + i;
		CHECK(hcu_render_parity_frame_add(&pf, &rec) == HCU_RENDER_CONTENT_OK);
		CHECK(hcu_render_parity_log_append(&log, &rec) == HCU_RENDER_CONTENT_OK);
	}
	CHECK(pf.records == 3 && pf.per_kind[HCU_RENDER_PARITY_OBJECT] == 2 && pf.per_kind[HCU_RENDER_PARITY_SKY] == 1);
	CHECK(hcu_render_parity_summarize(&log, &sum) == HCU_RENDER_CONTENT_OK);
	CHECK(sum.hash == pf.hash && sum.records == pf.records);
	memset(&rec, 0, sizeof rec);
	rec.kind = 0;
	CHECK(hcu_render_parity_frame_add(&pf, &rec) == HCU_RENDER_CONTENT_E_ARGUMENT);   /* invalid kind refused */
	CHECK(pf.records == 3);
	return 0;
}

/* ---- shared texture pages: refcount and fence rules ----------------------------------------------- */
static uint32_t s_fence_seen;
static int tex_fence(uint32_t kick) { return kick <= s_fence_seen; }

static void tex_id(uint8_t id[HCU_OBJECTS_TEX_PAGE_ID_BYTES], uint32_t n)
{
	uint32_t i;
	for (i = 0; i < HCU_OBJECTS_TEX_PAGE_ID_BYTES; i++) id[i] = (uint8_t)(n * 37u + i * 11u + (n >> 3));
	id[4] = (uint8_t)n; id[5] = (uint8_t)(n >> 8);
}

static int test_tex_pages(void)
{
	hcu_render_tex_pages t;
	uint8_t a[HCU_OBJECTS_TEX_PAGE_ID_BYTES], b[HCU_OBJECTS_TEX_PAGE_ID_BYTES];
	uint32_t ia, ib, off = 0, bytes = 0, n;
	int is_new = 0;
	tex_id(a, 1); tex_id(b, 2);
	CHECK(hcu_render_tex_pages_init(&t) == 0);
	CHECK(hcu_render_tex_pages_init(NULL) == -1);

	/* two owners of page A, one of B: A is created once, then shared */
	ia = hcu_render_tex_page_acquire(&t, a, 4096u, &is_new);
	CHECK(ia != HCU_TEX_PAGE_NONE && is_new == 1 && t.new_pages == 1);
	t.page[ia].pool_off = 0x1000u;
	ia = hcu_render_tex_page_acquire(&t, a, 4096u, &is_new);       /* second owner */
	CHECK(ia != HCU_TEX_PAGE_NONE && is_new == 0 && t.page[ia].refs == 2u && t.new_pages == 1);
	ib = hcu_render_tex_page_acquire(&t, b, 512u, &is_new);
	CHECK(ib != HCU_TEX_PAGE_NONE && is_new == 1 && t.live == 2u);
	t.page[ib].pool_off = 0x2000u;
	CHECK(hcu_render_tex_page_acquire(&t, a, 2048u, &is_new) == HCU_TEX_PAGE_NONE && t.conflicts == 1u);

	/* eviction of one owner: refs drop to 1, the page stays live and is never reclaimed */
	s_fence_seen = 100u;
	CHECK(hcu_render_tex_page_release(&t, ia, 5u) == 0);
	CHECK(t.page[ia].refs == 1u && t.page[ia].state == HCU_TEX_PAGE_LIVE);
	CHECK(hcu_render_tex_page_reclaim_next(&t, tex_fence, &off, &bytes) == 0);

	/* last owner releases at kick 7: retired, not reclaimable until kick 7 is observed complete */
	CHECK(hcu_render_tex_page_release(&t, ia, 7u) == 0);
	CHECK(t.page[ia].state == HCU_TEX_PAGE_RETIRED && t.page[ia].kick == 7u && t.retired == 1u);
	s_fence_seen = 6u;
	CHECK(hcu_render_tex_page_reclaim_next(&t, tex_fence, &off, &bytes) == 0);   /* fence still pending */
	CHECK(t.page[ia].state == HCU_TEX_PAGE_RETIRED && t.reclaims == 0u);
	s_fence_seen = 7u;
	n = hcu_render_tex_page_reclaim_next(&t, tex_fence, &off, &bytes);
	CHECK(n == 1 && off == 0x1000u && bytes == 4096u && t.reclaims == 1u && t.retired == 0u);
	CHECK(hcu_render_tex_page_reclaim_next(&t, tex_fence, &off, &bytes) == 0);

	/* a freed identity is a fresh page again; a released page with no kick reclaims at once */
	ia = hcu_render_tex_page_acquire(&t, a, 4096u, &is_new);
	CHECK(ia != HCU_TEX_PAGE_NONE && is_new == 1);
	CHECK(hcu_render_tex_page_release(&t, ia, 0u) == 0);
	CHECK(hcu_render_tex_page_reclaim_next(&t, tex_fence, &off, &bytes) == 1 && off == 0u);

	/* revive: a retired page re-acquired before its fence is reclaimed keeps its pool region */
	CHECK(hcu_render_tex_page_release(&t, ib, 9u) == 0);                       /* refs 1 -> 0: retired at kick 9 */
	CHECK(t.page[ib].state == HCU_TEX_PAGE_RETIRED);
	s_fence_seen = 8u;
	CHECK(hcu_render_tex_page_reclaim_next(&t, tex_fence, &off, &bytes) == 0); /* kick 9 not complete */
	ia = hcu_render_tex_page_acquire(&t, b, 512u, &is_new);
	CHECK(ia == ib && is_new == 0 && t.page[ib].pool_off == 0x2000u);
	CHECK(ia == ib && t.page[ib].state == HCU_TEX_PAGE_LIVE && t.page[ib].refs == 1u);
	CHECK(hcu_render_tex_page_reclaim_next(&t, tex_fence, &off, &bytes) == 0);   /* live: never reclaimed */
	CHECK(hcu_render_tex_page_release(&t, ib, 0u) == 0);
	CHECK(hcu_render_tex_page_release(&t, ib, 0u) == -1);                       /* not live any more */
	CHECK(hcu_render_tex_page_release(&t, HCU_OBJECTS_TEX_PAGE_MAX, 0u) == -1);

	/* full table: 64 distinct live pages fill it; the 65th is refused, not evicting anything */
	CHECK(hcu_render_tex_pages_init(&t) == 0);
	for (n = 0; n < HCU_OBJECTS_TEX_PAGE_MAX; n++) {
		tex_id(a, 100u + n);
		CHECK(hcu_render_tex_page_acquire(&t, a, 64u, &is_new) != HCU_TEX_PAGE_NONE);
	}
	CHECK(t.live == HCU_OBJECTS_TEX_PAGE_MAX && t.probe_max <= HCU_OBJECTS_TEX_PAGE_MAX);
	tex_id(a, 999u);
	CHECK(hcu_render_tex_page_acquire(&t, a, 64u, &is_new) == HCU_TEX_PAGE_NONE && t.full_refusals == 1u);
	return 0;
}

/* C3.5/C3.6 first-person transform: a camera-local palette (CE's inverse(camera) * node) maps through the view
 * camera to world. The identity camera leaves the palette unchanged; a yawed camera (forward +y, up +z, left -x)
 * puts the gun 0.15 m forward and 0.05 m to the camera's left at the eye, with its basis rotated the same way. */
static int test_first_person_world(void)
{
	halo_ps2_snapshot_camera yawed = {
		.position = { 105.0f, -162.0f, 0.6f }, .forward = { 0.0f, 1.0f, 0.0f }, .up = { 0.0f, 0.0f, 1.0f },
		.vertical_field_of_view = 1.0f, .z_near = 0.1f, .z_far = 100.0f,
	};
	halo_ps2_snapshot_matrix4x3 local, world, ident_world;
	unsigned k;

	memset(&local, 0, sizeof local);
	local.scale = 1.0f;
	local.forward[0] = 1.0f; local.left[1] = 1.0f; local.up[2] = 1.0f;
	local.position[0] = 0.15f; local.position[1] = -0.05f; local.position[2] = -0.03f;

	CHECK(hcu_render_first_person_world(&yawed, &local, &world) == 0);
	CHECK(fabsf(world.position[0] - 105.05f) < 1e-4f);     /* -0.05 along left (-x) */
	CHECK(fabsf(world.position[1] - -161.85f) < 1e-4f);    /* 0.15 along forward (+y) */
	CHECK(fabsf(world.position[2] - 0.57f) < 1e-4f);       /* -0.03 along up */
	CHECK(fabsf(world.forward[1] - 1.0f) < 1e-6f && fabsf(world.forward[0]) < 1e-6f);
	CHECK(fabsf(world.left[0] + 1.0f) < 1e-6f && fabsf(world.up[2] - 1.0f) < 1e-6f);
	CHECK(world.scale == 1.0f);

	/* the origin of the camera frame is the eye itself */
	memset(&local, 0, sizeof local);
	local.scale = 2.0f; local.forward[0] = 1.0f; local.left[1] = 1.0f; local.up[2] = 1.0f;
	CHECK(hcu_render_first_person_world(&yawed, &local, &world) == 0);
	CHECK(fabsf(world.position[0] - 105.0f) < 1e-6f && fabsf(world.position[1] + 162.0f) < 1e-6f);
	CHECK(world.scale == 2.0f);

	/* the identity camera maps the camera-local palette onto itself (left = up x forward = +y) */
	{
		halo_ps2_snapshot_matrix4x3 p;
		memset(&p, 0, sizeof p);
		p.scale = 1.0f; p.forward[0] = 1.0f; p.left[1] = 1.0f; p.up[2] = 1.0f;
		p.position[0] = 0.3f; p.position[1] = 0.2f; p.position[2] = 0.1f;
		CHECK(hcu_render_first_person_world(&kcam, &p, &ident_world) == 0);
		for (k = 0; k < 3; k++) {
			CHECK(fabsf(ident_world.position[k] - p.position[k]) < 1e-6f);
			CHECK(fabsf(ident_world.forward[k] - p.forward[k]) < 1e-6f);
			CHECK(fabsf(ident_world.left[k] - p.left[k]) < 1e-6f);
			CHECK(fabsf(ident_world.up[k] - p.up[k]) < 1e-6f);
		}
	}

	/* a non-finite camera or palette is refused, never mapped */
	{
		halo_ps2_snapshot_camera bad = yawed;
		bad.up[0] = 1.0f / 0.0f * 0.0f;
		CHECK(hcu_render_first_person_world(&bad, &local, &world) == HCU_RENDER_CONTENT_E_ARGUMENT);
		CHECK(hcu_render_first_person_world(NULL, &local, &world) == HCU_RENDER_CONTENT_E_ARGUMENT);
		local.position[1] = 0.0f / 0.0f;
		CHECK(hcu_render_first_person_world(&yawed, &local, &world) == HCU_RENDER_CONTENT_E_ARGUMENT);
	}
	return 0;
}

/* Per-view first-person level: a view of at most a quarter of the frame draws the far level, larger views LOD0. */
static int test_fp_lod_per_view(void)
{
	/* 1 view: full screen; 2 views: halves; 3 views: top half and bottom quarters; 4 views: quarters. */
	CHECK(hcu_render_objects_fp_lod(640, 480, 640, 480) == HCU_OBJECTS_FP_LOD_NEAR);
	CHECK(hcu_render_objects_fp_lod(640, 240, 640, 480) == HCU_OBJECTS_FP_LOD_NEAR);   /* half */
	CHECK(hcu_render_objects_fp_lod(640, 240, 640, 480) == HCU_OBJECTS_FP_LOD_NEAR);   /* top half of 3 views */
	CHECK(hcu_render_objects_fp_lod(320, 240, 640, 480) == HCU_OBJECTS_FP_LOD_FAR);    /* exactly a quarter */
	CHECK(hcu_render_objects_fp_lod(320, 239, 640, 480) == HCU_OBJECTS_FP_LOD_FAR);    /* smaller */
	CHECK(hcu_render_objects_fp_lod(321, 240, 640, 480) == HCU_OBJECTS_FP_LOD_NEAR);   /* just over a quarter */
	/* degenerate or non-positive rectangles keep LOD0 */
	CHECK(hcu_render_objects_fp_lod(0, 240, 640, 480) == HCU_OBJECTS_FP_LOD_NEAR);
	CHECK(hcu_render_objects_fp_lod(320, 240, 0, 480) == HCU_OBJECTS_FP_LOD_NEAR);
	CHECK(hcu_render_objects_fp_lod(-320, 240, 640, 480) == HCU_OBJECTS_FP_LOD_NEAR);
	/* no 32-bit overflow on large rectangles */
	CHECK(hcu_render_objects_fp_lod(65536, 65536, 65536, 65536) == HCU_OBJECTS_FP_LOD_NEAR);
	CHECK(hcu_render_objects_fp_lod(16384, 16384, 65536, 65536) == HCU_OBJECTS_FP_LOD_FAR);
	return 0;
}

/* A model's low-detail stand-in shares its resource id: the full model wins when both are resident, the stand-in
 * answers while the full one is not loaded, and nothing answers when neither is. */
static int test_find_model_prefers_full_over_proxy(void)
{
	hcu_render_objects_model m[3];
	memset(m, 0, sizeof m);
	m[0].resource_id = 100; m[0].loaded = 0;                 /* full, not resident */
	m[1].resource_id = 100; m[1].loaded = 1; m[1].proxy = 1; /* its stand-in */
	m[2].resource_id = 200; m[2].loaded = 1;
	CHECK(hcu_render_objects_find_model(m, 3u, 100u) == 1);  /* stand-in while the full model is absent */
	m[0].loaded = 1;
	CHECK(hcu_render_objects_find_model(m, 3u, 100u) == 0);  /* the full model once it is resident */
	m[0].loaded = 0; m[1].loaded = 0;
	CHECK(hcu_render_objects_find_model(m, 3u, 100u) == -1);
	CHECK(hcu_render_objects_find_model(m, 3u, 200u) == 2);
	return 0;
}

/* A view whose draw capacity is exhausted by earlier-indexed scenery/weapons must still emit every biped:
 * other players' bodies are spawned after the map objects, so snapshot order would drop them first. */
static int test_bipeds_survive_full_draw_list(void)
{
	halo_ps2_frame_snapshot s;
	hcu_render_objects_model models[HCU_OBJECTS_MAX_MODELS];
	hcu_render_object_draw draw[HCU_OBJECTS_MAX_DRAW];
	hcu_render_objects_counters c;
	hcu_render_synthetic_object object;
	uint32_t n = 0, oi, bipeds = 0, k;
	const uint32_t total = HCU_OBJECTS_MAX_DRAW + 8u;
	models_table(models);
	CHECK(hcu_render_synthetic_begin(&s, 1u, 0u, 1u) == 0);
	CHECK(hcu_render_synthetic_view(&s, 0u, &kcam) == 0);
	for (oi = 0; oi < total; ++oi) {
		int is_biped = (oi == total - 1u || oi == total - 5u);
		memset(&object, 0, sizeof object);
		object.resource_id = is_biped ? 100u : 200u;
		object.definition_index = 3000u + oi;
		object.type = is_biped ? HCU_OBJECTS_TYPE_BIPED : HCU_OBJECTS_TYPE_WEAPON;
		object.world = mat_at((float)(1u + (oi % 20u)), 0.0f, 0.0f);
		CHECK(hcu_render_synthetic_object_add(&s, 0u, oi, &object) == 0);
	}
	memset(&c, 0, sizeof c);
	CHECK(hcu_render_objects_select(&s, 0u, models, 2, draw, HCU_OBJECTS_MAX_DRAW, &n, &c) == 0);
	CHECK(n == HCU_OBJECTS_MAX_DRAW);
	for (k = 0; k < n; ++k)
		if (draw[k].type == HCU_OBJECTS_TYPE_BIPED) ++bipeds;
	CHECK(bipeds == 2u);
	CHECK(draw[0].type == HCU_OBJECTS_TYPE_BIPED && draw[1].type == HCU_OBJECTS_TYPE_BIPED);
	CHECK(c.failures == total - HCU_OBJECTS_MAX_DRAW); /* only the surplus non-biped objects are dropped */
	return 0;
}


/* Far stand-ins: with a threshold set, a small far non-biped draws its resident stand-in, a near one and every biped keep
 * the full model; the default (0) never swaps. Synthetic objects have no render radius (1 unit is assumed): at a vertical
 * field of view of 1 radian an object 80 units out covers 0.023 of half the screen, one 10 units out 0.18. */
static int test_far_standins(void)
{
	halo_ps2_frame_snapshot s;
	hcu_render_objects_model m[4];
	hcu_render_object_draw draw[HCU_OBJECTS_MAX_DRAW];
	hcu_render_objects_counters c;
	hcu_render_synthetic_object object;
	const float x[3] = { 10.0f, 80.0f, 80.0f };
	uint32_t i, n = 0;
	int slot_of[3];
	CHECK(hcu_render_synthetic_begin(&s, 3u, 3u, 1u) == 0);
	CHECK(hcu_render_synthetic_view(&s, 0, &kcam) == 0);
	for (i = 0; i < 3u; ++i) {
		memset(&object, 0, sizeof object);
		object.resource_id = i == 2u ? 100u : 200u;
		object.definition_index = 3000u + i;
		object.type = i == 2u ? HCU_OBJECTS_TYPE_VEHICLE : HCU_OBJECTS_TYPE_SCENERY;
		object.world = mat_at(x[i], 0.0f, 0.0f);
		CHECK(hcu_render_synthetic_object_add(&s, 0, i, &object) == 0);
	}
	memset(m, 0, sizeof m);
	m[0].resource_id = 200; m[0].loaded = 1;
	m[1].resource_id = 100; m[1].loaded = 1;
	m[2].resource_id = 200; m[2].loaded = 1; m[2].proxy = 1;
	m[3].resource_id = 100; m[3].loaded = 0; m[3].proxy = 1;   /* the vehicle's stand-in is not resident */
	hcu_render_objects_set_far_standin(0.0f);
	memset(&c, 0, sizeof c);
	CHECK(hcu_render_objects_select(&s, 0, m, 4u, draw, HCU_OBJECTS_MAX_DRAW, &n, &c) == 0);
	CHECK(n == 3u && c.far_standins == 0u);
	for (i = 0; i < n; ++i) CHECK(!m[draw[i].slot].proxy);
	hcu_render_objects_set_far_standin(0.04f);
	memset(&c, 0, sizeof c);
	CHECK(hcu_render_objects_select(&s, 0, m, 4u, draw, HCU_OBJECTS_MAX_DRAW, &n, &c) == 0);
	CHECK(n == 3u);
	for (i = 0; i < 3u; ++i) slot_of[i] = -1;
	for (i = 0; i < n; ++i) slot_of[draw[i].object_index] = draw[i].slot;
	CHECK(slot_of[0] == 0 && slot_of[1] == 2 && slot_of[2] == 1);   /* near full, far stand-in, no stand-in: full */
	CHECK(c.far_standins == 1u);
	CHECK(draw[0].resource_id == 200u || draw[0].resource_id == 100u);
	hcu_render_objects_set_far_standin(0.0f);
	return 0;
}

int main(void)
{
#if defined(HCU_RENDER_OBJECTS_EE) && ((defined(HALO_PS2_C3_LAG_TRACE) && HALO_PS2_C3_LAG_TRACE) || (defined(HALO_PS2_C3_PERF_PROBE) && HALO_PS2_C3_PERF_PROBE))
	if (!hcu_render_objects_timing_probe_get() || hcu_render_objects_timing_probe_get()->version != 0u) return 18;
#else
	if (hcu_render_objects_timing_probe_get() != NULL) return 18;
#endif
	if (test_builder()) return 1;
	if (test_select()) return 2;
	if (test_first_person_hides_only_own_unit()) return 15;
	if (test_first_person_filters_owned_descendants_per_view()) return 16;
	if (test_first_person_camera_without_models_and_ce_invisibility()) return 17;
	if (test_submitted_category_counters()) return 9;
	if (test_four_view_dedup()) return 10;
	if (test_first_person_select()) return 3;
	if (test_parity()) return 4;
	if (test_residency_policy()) return 5;
	if (test_fp_switch_cache_admission()) return 5;
	if (test_pool_best_fit()) return 5;
	if (test_pin()) return 6;
	if (test_c3_6()) return 7;
	if (test_fx_quads()) return 8;
	if (test_fx_corner_st()) return 9;
	if (test_c3_6_unowned_fx_and_frame_identity()) return 11;
	if (test_tex_pages()) return 12;
	if (test_first_person_world()) return 13;
	if (test_fp_lod_per_view()) return 14;
	if (test_actual_boulder_bound_frustum()) return 19;
	if (test_find_model_prefers_full_over_proxy()) return 20;
	if (test_bipeds_survive_full_draw_list()) return 21;
	if (test_far_standins()) return 22;
	printf("hcu_render_objects tests passed\n");
	return 0;
}
