#include <assert.h>
#include <math.h>
#include <stdio.h>

#include "stream/hcu_online_pose.h"

static int near(float actual, float expected)
{
	return fabsf(actual - expected) < 0.0001f;
}

int main(void)
{
	halo_ps2_snapshot_matrix4x3 root = {
		.scale = 1.f, .forward = {1.f, 0.f, 0.f},
		.left = {0.f, 1.f, 0.f}, .up = {0.f, 0.f, 1.f},
		.position = {1.f, 2.f, 3.f}
	};
	halo_ps2_snapshot_matrix4x3 remote = {
		.scale = 1.f, .forward = {0.f, 1.f, 0.f},
		.left = {-1.f, 0.f, 0.f}, .up = {0.f, 0.f, 1.f},
		.position = {10.f, 20.f, 30.f}
	};
	halo_ps2_snapshot_matrix4x3 bone = root, moved;
	bone.position[0] = 2.f;
	bone.position[1] = 3.f;
	bone.position[2] = 5.f;
	hcu_online_relocate_pose(&root, &remote, &bone, &moved);
	assert(near(moved.position[0], 9.f));
	assert(near(moved.position[1], 21.f));
	assert(near(moved.position[2], 32.f));
	assert(near(moved.forward[0], 0.f) && near(moved.forward[1], 1.f));
	assert(near(moved.left[0], -1.f) && near(moved.left[1], 0.f));
	assert(near(bone.position[0], 2.f) && near(bone.position[1], 3.f));
	puts("online-pose-ok");
	return 0;
}
