/* The real queue must publish a complete radar or no radar. No renderer stubs. */
#include "halo_ps2_bitmap_requests.h"
#include <stdio.h>
#include <string.h>

void *csmemset(void *buffer, long value, unsigned long size)
{
	unsigned long i;
	unsigned char *bytes = (unsigned char *)buffer;
	for (i = 0; i < size; ++i) bytes[i] = (unsigned char)value;
	return buffer;
}

static halo_ps2_bitmap_request_queue queue;

static void texture(int kind)
{
	halo_ps2_bitmap_request_motion_texture(19, 58, 158, 142, 242,
		7.772727f, -6.772727f, -6.772727f, 7.772727f,
		0.4588f, 0.7294f, 1.0f, 1.0f, kind, 100, 200, 42);
}

int main(void)
{
	unsigned first, i;
	halo_ps2_bitmap_requests_init(&queue);
	if (halo_ps2_bitmap_request_motion_begin(100, 200, 42)) return 1;
	if (halo_ps2_bitmap_requests_begin(&queue, 1, 2, 0, 0)) return 2;
	texture(3);
	if (queue.count || !halo_ps2_bitmap_request_motion_begin(100, 200, 42)) return 3;
	if (halo_ps2_bitmap_request_motion_begin(100, 200, 42)) return 4;
	if (halo_ps2_bitmap_requests_set_view(&queue, 1, 1) != HALO_PS2_BITMAP_REQUEST_BUSY) return 5;
	texture(3); texture(1); texture(2);
	halo_ps2_bitmap_request_motion_end();
	if (queue.count != 5 || queue.requests[0].motion_marker != 6 ||
		queue.requests[1].motion_marker != 5 || queue.requests[2].motion_marker != 3 ||
		queue.requests[3].motion_marker != 4 || queue.requests[4].motion_marker != 7) return 6;
	if (queue.requests[2].vertices[0].u != 7.772727f || queue.requests[2].vertices[0].v != -6.772727f ||
		queue.requests[2].vertices[2].u != -6.772727f || queue.requests[2].vertices[2].v != 7.772727f) return 7;
	if (queue.requests[0].generation != 2 || queue.requests[4].frame_index != 1 ||
		queue.requests[4].motion_disc_radius != 42) return 8;
	first = queue.count;
	if (halo_ps2_bitmap_requests_set_view(&queue, 1, 1) ||
		!halo_ps2_bitmap_request_motion_begin(100, 200, 32)) return 9;
	texture(1); texture(2);
	halo_ps2_bitmap_request_motion_end();
	if (queue.count != first + 4 || queue.requests[first].view_index != 1 ||
		queue.requests[first + 3].view_index != 1) return 10;
	first = queue.count;
	if (!halo_ps2_bitmap_request_motion_begin(100, 200, 32)) return 11;
	for (i = 0; i < HALO_PS2_BITMAP_REQUEST_CAPACITY; ++i) texture(3);
	texture(1); texture(2);
	halo_ps2_bitmap_request_motion_end();
	if (queue.count != first || !queue.full_count) return 12;
	/* A malformed interior request invalidates its whole radar, including prior blips. */
	if (!halo_ps2_bitmap_request_motion_begin(100, 200, 32)) return 18;
	texture(3);
	halo_ps2_bitmap_request_motion_texture(-1, 0, 0, 1, 1, 0, 0, 1, 1,
		1, 1, 1, 1, 1, 100, 200, 32);
	halo_ps2_bitmap_request_motion_end();
	if (queue.count != first) return 19;
	/* Sealing an interrupted composite discards its prefix before consumer access. */
	if (!halo_ps2_bitmap_request_motion_begin(100, 200, 32)) return 13;
	texture(3);
	if (halo_ps2_bitmap_requests_end(&queue) || queue.count != first) return 14;
	if (halo_ps2_bitmap_requests_begin(&queue, 2, 2, 0, 0)) return 15;
	queue.count = HALO_PS2_BITMAP_REQUEST_CAPACITY - 3;
	if (halo_ps2_bitmap_request_motion_begin(100, 200, 42) ||
		queue.count != HALO_PS2_BITMAP_REQUEST_CAPACITY - 3) return 16;
	if (halo_ps2_bitmap_requests_end(&queue)) return 17;
	puts("radar capture: boundaries, UVs, view attribution and rollback passed");
	return 0;
}
