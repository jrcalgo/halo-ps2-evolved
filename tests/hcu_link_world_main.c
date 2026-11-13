#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include "stream/hcu_link.h"

static void put_u32(uint8_t *p, uint32_t v)
{ p[0]=v>>24; p[1]=v>>16; p[2]=v>>8; p[3]=v; }
static void put_f32(uint8_t *p, float f)
{ uint32_t u; memcpy(&u,&f,4); put_u32(p,u); }

int main(void)
{
	uint8_t p[49] = {0};
	const hcu_link_world_object *objects = NULL;
	uint32_t serial = 0;
	int count;
	hcu_link_reset();
	hcu_link_ingest(HCU_LINK_WELCOME, NULL, 0);
	put_u32(p, 1); p[4] = 1;
	put_u32(p + 5, 17); put_u32(p + 9, 3); put_u32(p + 13, 99);
	p[17] = 0; p[18] = 3; /* vehicle */
	put_f32(p + 21, 1.f); put_f32(p + 25, 2.f); put_f32(p + 29, 3.f);
	put_f32(p + 33, .25f); put_f32(p + 37, 1.f);
	put_f32(p + 41, 1.f); put_f32(p + 45, 0.f);
	assert(hcu_link_ingest(HCU_LINK_WORLD_OBJECTS, p, sizeof p) == 0);
	count = hcu_link_world_snapshot(&serial, &objects);
	assert(count == 1 && serial == 1 && objects);
	assert(objects[0].id == 17 && objects[0].generation == 3 && objects[0].definition == 99);
	assert(objects[0].type == 3 && objects[0].x == 1.f && objects[0].yaw == .25f);
	/* Malformed input and stale serials leave the last whole table intact. */
	assert(hcu_link_ingest(HCU_LINK_WORLD_OBJECTS, p, sizeof p - 1) == 0);
	assert(hcu_link_world_snapshot(&serial, &objects) == 1 && serial == 1 && objects[0].id == 17);
	put_u32(p, 1);
	assert(hcu_link_ingest(HCU_LINK_WORLD_OBJECTS, p, sizeof p) == 0);
	assert(hcu_link_world_snapshot(&serial, &objects) == 1 && serial == 1 && objects[0].id == 17);
	puts("link-world-ok");
	return 0;
}
