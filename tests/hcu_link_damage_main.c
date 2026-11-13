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
	uint8_t p[29] = {0};
	hcu_link_damage d;
	uint32_t seen = 0;
	hcu_link_reset();
	hcu_link_ingest(HCU_LINK_WELCOME, NULL, 0);
	assert(hcu_link_take_damage(&seen, &d) == 0);
	put_u32(p, 5); put_u32(p + 4, 0xabcdef01u);
	put_f32(p + 8, .5f); put_f32(p + 12, 25.f);
	put_f32(p + 16, 1.f); put_f32(p + 20, 0.f); put_f32(p + 24, -.5f);
	p[28] = 0x1a; /* the high bits are not indicators */
	assert(hcu_link_ingest(HCU_LINK_DAMAGE, p, sizeof p) == 0);
	assert(hcu_link_take_damage(&seen, &d) == 1 && seen == 5);
	assert(d.serial == 5 && d.definition == 0xabcdef01u && d.scale == .5f && d.total_damage == 25.f);
	assert(d.dx == 1.f && d.dz == -.5f && d.indicators == 0x0a);
	assert(hcu_link_take_damage(&seen, &d) == 0); /* taken once */
	/* Short, non-finite and stale packets change nothing. */
	assert(hcu_link_ingest(HCU_LINK_DAMAGE, p, sizeof p - 1) == 0);
	put_u32(p + 8, 0x7fc00000u);
	put_u32(p, 6);
	assert(hcu_link_ingest(HCU_LINK_DAMAGE, p, sizeof p) == 0);
	assert(hcu_link_take_damage(&seen, &d) == 0);
	put_f32(p + 8, 1.f); put_u32(p, 4);
	assert(hcu_link_ingest(HCU_LINK_DAMAGE, p, sizeof p) == 0);
	assert(hcu_link_take_damage(&seen, &d) == 0);
	put_u32(p, 7);
	assert(hcu_link_ingest(HCU_LINK_DAMAGE, p, sizeof p) == 0);
	assert(hcu_link_take_damage(&seen, &d) == 1 && d.serial == 7);
	puts("link-damage-ok");
	return 0;
}
