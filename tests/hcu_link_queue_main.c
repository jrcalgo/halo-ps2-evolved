#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#include "stream/hcu_link.h"

int main(void)
{
	hcu_link_control control;
	uint8_t packet[HCU_LINK_PACKET_MAX];
	int i, n;
	hcu_link_reset();
	hcu_link_queue_hello("ps2");
	memset(&control, 0, sizeof control);
	for (i = 1; i <= 20; ++i) {
		control.tick = (uint32_t)i;
		hcu_link_queue_control(&control);
	}
	n = hcu_link_take_outbound(packet, sizeof packet);
	assert(n > 0 && packet[3] == HCU_LINK_HELLO);
	n = hcu_link_take_outbound(packet, sizeof packet);
	assert(n == HCU_LINK_HEADER_SIZE + 32 && packet[3] == HCU_LINK_CONTROL);
	assert(packet[8] == 0 && packet[9] == 0 && packet[10] == 0 && packet[11] == 20);
	assert(hcu_link_take_outbound(packet, sizeof packet) == 0);
	puts("link-control-queue-ok");
	return 0;
}
