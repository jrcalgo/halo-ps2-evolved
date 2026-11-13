#ifndef HCU_ONLINE_POSE_H
#define HCU_ONLINE_POSE_H

#include "halo_ps2_render_snapshot.h"

/* CE's node matrices are in world space. Moving only the biped root leaves
 * skinned vertices at the source player, so move each node through the same
 * source-root to destination-root transform. */
static void hcu_online_relocate_pose(
	const halo_ps2_snapshot_matrix4x3 *source_root,
	const halo_ps2_snapshot_matrix4x3 *destination_root,
	const halo_ps2_snapshot_matrix4x3 *source,
	halo_ps2_snapshot_matrix4x3 *destination)
{
	const float *source_axes[3] = {
		source_root->forward, source_root->left, source_root->up
	};
	const float *destination_axes[3] = {
		destination_root->forward, destination_root->left, destination_root->up
	};
	const float *source_bones[3] = {source->forward, source->left, source->up};
	float *destination_bones[3] = {destination->forward, destination->left, destination->up};
	float delta[3], local[3];
	unsigned axis, component;

	*destination = *source;
	for (component = 0; component < 3; ++component)
		delta[component] = source->position[component] - source_root->position[component];
	for (axis = 0; axis < 3; ++axis) {
		local[axis] = 0.f;
		for (component = 0; component < 3; ++component)
			local[axis] += delta[component] * source_axes[axis][component];
		local[axis] /= source_root->scale;
	}
	for (component = 0; component < 3; ++component) {
		destination->position[component] = destination_root->position[component];
		for (axis = 0; axis < 3; ++axis)
			destination->position[component] +=
				local[axis] * destination_axes[axis][component] * destination_root->scale;
	}
	for (unsigned bone = 0; bone < 3; ++bone) {
		for (axis = 0; axis < 3; ++axis) {
			local[axis] = 0.f;
			for (component = 0; component < 3; ++component)
				local[axis] += source_bones[bone][component] * source_axes[axis][component];
		}
		for (component = 0; component < 3; ++component) {
			destination_bones[bone][component] = 0.f;
			for (axis = 0; axis < 3; ++axis)
				destination_bones[bone][component] +=
				local[axis] * destination_axes[axis][component];
		}
	}
}

#endif
