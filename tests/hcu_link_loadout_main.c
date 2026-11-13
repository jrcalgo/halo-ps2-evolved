#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include "stream/hcu_link.h"

static void put_u32(uint8_t *p, uint32_t v)
{ p[0]=v>>24; p[1]=v>>16; p[2]=v>>8; p[3]=v; }
static void put_u16(uint8_t *p, uint16_t v)
{ p[0]=v>>8; p[1]=v; }
static void put_f32(uint8_t *p, float f)
{ uint32_t u; memcpy(&u,&f,4); put_u32(p,u); }

int main(void)
{
	uint8_t p[55] = {0};
	hcu_link_loadout l;
	uint32_t seen = 0;
	hcu_link_reset();
	hcu_link_ingest(HCU_LINK_WELCOME, NULL, 0);
	assert(hcu_link_take_loadout(&seen, &l) == 0);
	put_u32(p, 3); p[4] = 1; p[5] = 2; p[6] = 1;
	put_u32(p + 7, 0x11223344u); put_u16(p + 11, 8); put_u16(p + 13, 60); put_f32(p + 15, .25f);
	put_u32(p + 19, 0x55667788u); put_u16(p + 23, 12); put_u16(p + 25, 24);
	assert(hcu_link_ingest(HCU_LINK_LOADOUT, p, sizeof p) == 0);
	assert(hcu_link_take_loadout(&seen, &l) == 1 && seen == 3);
	assert(l.current == 1 && l.grenades[0] == 2 && l.grenades[1] == 1);
	assert(l.slot[0].definition == 0x11223344u && l.slot[0].loaded == 8 && l.slot[0].total == 60 && l.slot[0].heat == .25f);
	assert(l.slot[1].definition == 0x55667788u && l.slot[1].loaded == 12 && l.slot[2].definition == 0);
	assert(hcu_link_take_loadout(&seen, &l) == 0);
	/* Short, out-of-range and stale packets change nothing. */
	assert(hcu_link_ingest(HCU_LINK_LOADOUT, p, sizeof p - 1) == 0);
	put_u32(p, 4); p[4] = 7;
	assert(hcu_link_ingest(HCU_LINK_LOADOUT, p, sizeof p) == 0);
	assert(hcu_link_take_loadout(&seen, &l) == 0);
	p[4] = 0xff; put_u32(p, 2);
	assert(hcu_link_ingest(HCU_LINK_LOADOUT, p, sizeof p) == 0);
	assert(hcu_link_take_loadout(&seen, &l) == 0);
	put_u32(p, 5);
	assert(hcu_link_ingest(HCU_LINK_LOADOUT, p, sizeof p) == 0);
	assert(hcu_link_take_loadout(&seen, &l) == 1 && l.current == -1);
	puts("link-loadout-ok");
	return 0;
}
