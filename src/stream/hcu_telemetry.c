/* Live binary telemetry sender. Linked only when tools/ee-world.mk has WORLD_HCU_TELEMETRY=1.
 * Nothing here blocks or allocates: records go to a fixed ring, and the frame hook sends with
 * MSG_DONTWAIT. A datagram the stack cannot take is dropped and its sequence number is still used, so
 * the receiver reports it as a gap. */
#include "stream/hcu_telemetry.h"

#include <string.h>

#include "stream/hcu_link.h"
#include "stream/hcu_telemetry_wire.h"

#if defined(__mips__)
#include <arpa/inet.h>
#include <errno.h>
#include <fcntl.h>
#include <ps2ip.h>
#include "platform/timer.h"
#define TELEMETRY_NOW() timer_cycles()
#else
#define TELEMETRY_NOW() 0u
#endif

_Static_assert(HCU_OWNER_COUNT == HCU_TW_OWNER_SLOTS, "owner record holds one row per owner");

/* The release gates (tools/build_hcu_opl_iso.py, the release builder) refuse any image containing this. */
__attribute__((used)) const char hcu_telemetry_marker[] = "HALO_PS2_TELEMETRY_V1";

#define SEND_EVERY_FRAMES 15u          /* 2 datagrams per second at 30 FPS */
#define DATAGRAMS_PER_SERVICE 2u
#define BUDGET_CYCLES (294912u / 3u)   /* 1 percent of a 33.3 ms frame */
#define MAX_SHIFT 2u                   /* FRAME every 1st, 2nd or 4th frame */
#define CARD_PATH "/HALOPS2/TELEM.BIN"
#define CARD_CAP (256 * 1024)
#define CARD_CHUNK 8192u

#if defined(__mips__)
int hcu_main_menu_card_append(const char *path, const void *data, int size, int cap);
#endif

static hcu_tw_ring_t s_ring;
static uint8_t s_datagram[HCU_TW_DATAGRAM_MAX] __attribute__((aligned(64)));
#if defined(__mips__)
static uint8_t s_card[CARD_CHUNK] __attribute__((aligned(64)));
#endif
static int s_ready;
static int s_fd = -1;
static int s_net_up;
static uint32_t s_session;
static uint32_t s_seq;
static uint32_t s_since_send;
static uint32_t s_sender_cycles;
static uint32_t s_shift;
static uint32_t s_calm_frames;
static uint32_t s_last_start;
static uint32_t s_period_max;
static uint32_t s_spu_cycles;
static uint32_t s_spu_max;

static void close_socket(void)
{
#if defined(__mips__)
	if (s_fd >= 0) lwip_close(s_fd);
#endif
	s_fd = -1;
	s_net_up = 0;
}

static int open_socket(void)
{
#if defined(__mips__)
	s_fd = lwip_socket(AF_INET, SOCK_DGRAM, 0);
	if (s_fd < 0) return -1;
	if (fcntl(s_fd, F_SETFL, O_NONBLOCK) != 0) {
		close_socket();
		return -1;
	}
	return 0;
#else
	return -1;
#endif
}

static int send_datagram(size_t length)
{
#if defined(__mips__)
	struct sockaddr_in to;
	memset(&to, 0, sizeof to);
	to.sin_family = AF_INET;
	to.sin_port = htons((unsigned short)HCU_TELEMETRY_PORT);
	to.sin_addr.s_addr = inet_addr(HCU_TELEMETRY_HOST);
	return lwip_sendto(s_fd, s_datagram, length, MSG_DONTWAIT, (struct sockaddr *)&to, sizeof to) == (int)length;
#else
	(void)length;
	return 0;
#endif
}

void hcu_telemetry_init(void)
{
	static uint32_t boots;
	if (s_ready) return;
	hcu_tw_ring_init(&s_ring);
	/* A new id per boot (Count at boot mixed with a counter), so the receiver starts a new log. */
	s_session = TELEMETRY_NOW() ^ (++boots * 0x9e3779b9u);
	s_seq = 0;
	s_ready = 1;
	hcu_link_net_on_stop(close_socket);
	{
		/* A real load keeps the marker through --gc-sections; a constant index would be folded away. */
		const char *volatile marker = hcu_telemetry_marker;
		hcu_tw_push_event(&s_ring, TELEMETRY_NOW(), HCU_TW_EVENT_BOOT, 1, (uint32_t)(uint8_t)marker[0]);
	}
}

void hcu_telemetry_spu(uint32_t cycles)
{
	s_spu_cycles += cycles;
	if (cycles > s_spu_max) s_spu_max = cycles;
}

void hcu_telemetry_frame(uint32_t frame, uint32_t start, uint32_t present_begin, uint32_t present_cycles)
{
	uint32_t fields[HCU_TW_FRAME_FIELDS];
	uint32_t period = s_last_start ? start - s_last_start : 0u;
	if (!s_ready) return;
	s_last_start = start;
	if (period > s_period_max) s_period_max = period;
	/* When decimated, the record still carries the worst period of the frames it stands for. */
	if (s_shift && (frame & ((1u << s_shift) - 1u)) != 0u) return;
	fields[HCU_TW_FRAME_NUMBER] = frame;
	fields[HCU_TW_FRAME_PERIOD] = s_period_max;
	fields[HCU_TW_FRAME_WORK] = present_begin - start;
	fields[HCU_TW_FRAME_PRESENT] = present_cycles;
	fields[HCU_TW_FRAME_SPU] = s_spu_cycles;
	fields[HCU_TW_FRAME_SPU_MAX] = s_spu_max;
	fields[HCU_TW_FRAME_SENDER] = s_sender_cycles;
	fields[HCU_TW_FRAME_FLAGS] = s_shift | (s_net_up ? 0x100u : 0u);
	hcu_tw_push_frame(&s_ring, start, fields);
	s_period_max = 0;
	s_spu_cycles = 0;
	s_spu_max = 0;
}

void hcu_telemetry_owner(const hcu_owner_report_t *report)
{
	uint32_t rows[HCU_TW_OWNER_SLOTS][HCU_TW_OWNER_FIELDS];
	unsigned i;
	if (!s_ready || !report) return;
	for (i = 0; i < HCU_TW_OWNER_SLOTS; ++i) {
		const hcu_owner_sample_t *sample = &report->rows[i].sample;
		rows[i][0] = (uint32_t)sample->used;
		rows[i][1] = (uint32_t)sample->high;
		rows[i][2] = sample->failures;
		rows[i][3] = sample->resets;
	}
	hcu_tw_push_owner(&s_ring, TELEMETRY_NOW(), rows);
}

void hcu_telemetry_event(uint32_t code, uint32_t a, uint32_t b)
{
	if (s_ready) hcu_tw_push_event(&s_ring, TELEMETRY_NOW(), code, a, b);
}

/* Network down: drain the ring to the memory card in the receiver's --file framing (u16 length, datagram).
 * Only at loading screens and the hand-off, never per frame: the card waits up to 2 s per step. */
static void card_dump(void)
{
#if defined(__mips__)
	size_t used = 0, length;
	int result = 0;
	while ((length = hcu_tw_pack(&s_ring, s_session, s_seq, 0, s_datagram, sizeof s_datagram)) != 0) {
		if (used + 2u + length > sizeof s_card) {
			result = hcu_main_menu_card_append(CARD_PATH, s_card, (int)used, CARD_CAP);
			used = 0;
			if (result < 0) break;
		}
		s_card[used] = (uint8_t)length;
		s_card[used + 1u] = (uint8_t)(length >> 8);
		memcpy(s_card + used + 2u, s_datagram, length);
		used += 2u + length;
		s_seq++;
	}
	if (used && result >= 0) result = hcu_main_menu_card_append(CARD_PATH, s_card, (int)used, CARD_CAP);
	if (result < 0) hcu_tw_push_event(&s_ring, TELEMETRY_NOW(), HCU_TW_EVENT_FAULT, 0x4d43u /* 'MC' */, (uint32_t)result);
#endif
}

void hcu_telemetry_phase(const char *phase, uint32_t cycle)
{
	uint32_t hash = 2166136261u;
	if (!s_ready) return;
	while (phase && *phase) hash = (hash ^ (uint8_t)*phase++) * 16777619u;
	hcu_tw_push_event(&s_ring, TELEMETRY_NOW(), HCU_TW_EVENT_MAP, hash, cycle);
	if (!s_net_up) card_dump();
}

static void send_some(uint32_t limit)
{
	uint32_t sent;
	for (sent = 0; sent < limit; ++sent) {
		size_t length = hcu_tw_pack(&s_ring, s_session, s_seq, 0, s_datagram, sizeof s_datagram);
		if (!length) break;
		(void)send_datagram(length);
		s_seq++;
	}
}

void hcu_telemetry_service(void)
{
	uint32_t t0, cost;
	if (!s_ready) return;
	t0 = TELEMETRY_NOW();
	if (!s_net_up) {
		if (!hcu_link_net_up()) hcu_link_net_pump_until_address();
		if (hcu_link_net_up() && (s_fd >= 0 || open_socket() == 0)) {
			s_net_up = 1;
			hcu_tw_push_event(&s_ring, t0, HCU_TW_EVENT_NET, 1, 0);
		}
	}
	if (s_net_up && ++s_since_send >= SEND_EVERY_FRAMES) {
		s_since_send = 0;
		send_some(DATAGRAMS_PER_SERVICE);
	}
	cost = TELEMETRY_NOW() - t0;
	s_sender_cycles = cost;
	/* Over budget: halve the FRAME rate; well under it for two seconds: double it again. */
	if (cost > BUDGET_CYCLES) {
		if (s_shift < MAX_SHIFT) {
			s_shift++;
			hcu_tw_push_event(&s_ring, t0, HCU_TW_EVENT_COST, cost, s_shift);
		}
		s_calm_frames = 0;
	} else if (s_shift && cost < BUDGET_CYCLES / 4u && ++s_calm_frames >= 60u) {
		s_shift--;
		s_calm_frames = 0;
	}
}

void hcu_telemetry_flush(void)
{
	if (!s_ready) return;
	hcu_tw_push_event(&s_ring, TELEMETRY_NOW(), HCU_TW_EVENT_SHUTDOWN, 0, 0);
	if (s_net_up) send_some(8u);
	else card_dump();
	close_socket();
}
