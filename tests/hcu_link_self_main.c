#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#include "stream/hcu_link.h"

static void put_u32(uint8_t *dst, uint32_t value)
{
	dst[0] = (uint8_t)(value >> 24);
	dst[1] = (uint8_t)(value >> 16);
	dst[2] = (uint8_t)(value >> 8);
	dst[3] = (uint8_t)value;
}

static void put_f32(uint8_t *dst, float value)
{
	uint32_t bits;
	memcpy(&bits, &value, 4);
	put_u32(dst, bits);
}

int main(void)
{
	uint8_t payload[45] = {0};
	hcu_link_self self;
	hcu_link_reset();
	hcu_link_ingest(HCU_LINK_WELCOME, NULL, 0);
	put_u32(payload, 123);
	payload[4] = 1;
	put_f32(payload + 5, 10.f);
	put_f32(payload + 9, 20.f);
	put_f32(payload + 13, 30.f);
	put_f32(payload + 37, 0.5f);
	put_f32(payload + 41, 0.75f);
	hcu_link_ingest(HCU_LINK_SELF, payload, sizeof payload);
	assert(hcu_link_latest_self(&self));
	assert(self.applied_tick == 123 && self.alive && self.x == 10.f);
	assert(self.y == 20.f && self.z == 30.f);
	assert(self.health == 0.5f && self.shields == 0.75f);
	payload[4] = 0x80;
	hcu_link_ingest(HCU_LINK_SELF, payload, sizeof payload);
	assert(hcu_link_latest_self(&self) && self.alive && self.applied_tick == 123);
	payload[4] = 0;
	put_f32(payload + 37, 0.f);
	put_f32(payload + 41, 0.f);
	hcu_link_ingest(HCU_LINK_SELF, payload, sizeof payload);
	assert(hcu_link_latest_self(&self) && !self.alive && self.health == 0.f);
	payload[4] = 1;
	put_f32(payload + 37, 1.f);
	hcu_link_ingest(HCU_LINK_SELF, payload, sizeof payload);
	assert(hcu_link_latest_self(&self) && self.alive && self.health == 1.f);
	puts("link-self-ok");
	return 0;
}
