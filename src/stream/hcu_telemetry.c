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

#define SEND_EVERY_FRAMES 5u           /* up to 24 datagrams per second at 30 FPS: ~13 KB/s of records */
#define DATAGRAMS_PER_SERVICE 4u
#define PROBE_BYTES_MAX 512u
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
static uint32_t s_period_max;
static uint32_t s_spu_cycles;
static uint32_t s_spu_max;
static uint32_t s_disc_bytes;
static uint32_t s_disc_cycles;
/* Sound and disc totals of the frame that just ended, closed by hcu_telemetry_frame_begin. */
static uint32_t s_closed_spu, s_closed_spu_max, s_closed_disc_bytes, s_closed_disc_cycles;
/* Running baselines (1/16 weight) of the three coarse phases, for spike attribution. */
static uint32_t s_ema_work, s_ema_present, s_ema_outside;

/* The frame being recorded. It is sent when the next frame starts, once its duration is known. */
static struct {
	int valid, probe_valid, counters_valid, context_valid, link_valid;
	uint32_t frame, start, work, present, sender;
	uint32_t probe[PROBE_BYTES_MAX / 4u];
	uint32_t probe_words;
	uint32_t counters[HCU_TW_COUNTER_FIELDS];
	uint32_t context[HCU_TW_CONTEXT_FIELDS];
	uint32_t link[HCU_TW_LINK_FIELDS];
} s_pending;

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

void hcu_telemetry_frame_begin(void)
{
	s_closed_spu = s_spu_cycles;
	s_closed_spu_max = s_spu_max;
	s_closed_disc_bytes = s_disc_bytes;
	s_closed_disc_cycles = s_disc_cycles;
	s_spu_cycles = 0;
	s_spu_max = 0;
	s_disc_bytes = 0;
	s_disc_cycles = 0;
}

void hcu_telemetry_disc(uint32_t bytes, uint32_t cycles)
{
	s_disc_bytes += bytes;
	s_disc_cycles += cycles;
}

static uint32_t ema(uint32_t average, uint32_t sample)
{
	return average ? average - (average >> 4) + (sample >> 4) : sample;
}

/* Sends the pending frame if it is kept: every 2^shift-th frame, and always when it ran over 36 ms. */
static void finish_pending(uint32_t period)
{
	uint32_t fields[HCU_TW_FRAME_FIELDS];
	uint32_t outside;
	int spike = period > HCU_TW_SPIKE_CYCLES;
	if (period > s_period_max) s_period_max = period;
	if (!spike && s_shift && (s_pending.frame & ((1u << s_shift) - 1u)) != 0u) return;
	/* When decimated, the record still carries the worst period of the frames it stands for. */
	fields[HCU_TW_FRAME_NUMBER] = s_pending.frame;
	fields[HCU_TW_FRAME_PERIOD] = spike ? period : s_period_max;
	fields[HCU_TW_FRAME_WORK] = s_pending.work;
	fields[HCU_TW_FRAME_PRESENT] = s_pending.present;
	fields[HCU_TW_FRAME_SPU] = s_closed_spu;
	fields[HCU_TW_FRAME_SPU_MAX] = s_closed_spu_max;
	fields[HCU_TW_FRAME_SENDER] = s_pending.sender;
	fields[HCU_TW_FRAME_FLAGS] = s_shift | (s_net_up ? 0x100u : 0u) | (spike ? 0x200u : 0u);
	hcu_tw_push_frame(&s_ring, s_pending.start, fields);
	if (s_pending.probe_valid)
		hcu_tw_push(&s_ring, HCU_TW_PROBE, s_pending.start, s_pending.probe, (uint8_t)s_pending.probe_words);
	if (s_pending.counters_valid) {
		s_pending.counters[HCU_TW_COUNTER_FRAME] = s_pending.frame;
		s_pending.counters[HCU_TW_COUNTER_DISC_BYTES] = s_closed_disc_bytes;
		s_pending.counters[HCU_TW_COUNTER_DISC_CYCLES] = s_closed_disc_cycles;
		hcu_tw_push(&s_ring, HCU_TW_COUNTERS, s_pending.start, s_pending.counters, (uint8_t)HCU_TW_COUNTER_FIELDS);
	}
	if (s_pending.context_valid) {
		s_pending.context[HCU_TW_CONTEXT_FRAME] = s_pending.frame;
		hcu_tw_push(&s_ring, HCU_TW_CONTEXT, s_pending.start, s_pending.context, (uint8_t)HCU_TW_CONTEXT_FIELDS);
	}
	if (s_pending.link_valid) {
		s_pending.link[HCU_TW_LINK_FRAME] = s_pending.frame;
		hcu_tw_push(&s_ring, HCU_TW_LINK, s_pending.start, s_pending.link, (uint8_t)HCU_TW_LINK_FIELDS);
	}
	outside = period > s_pending.work + s_pending.present ? period - s_pending.work - s_pending.present : 0u;
	if (spike) {
		/* Which coarse phase grew most over its running baseline: render work, the present wait, or the time
		 * outside the render tick (simulation and publication). The receiver ranks the finer probe phases. */
		uint32_t excess[4] = {0u,
			s_pending.work > s_ema_work ? s_pending.work - s_ema_work : 0u,
			s_pending.present > s_ema_present ? s_pending.present - s_ema_present : 0u,
			outside > s_ema_outside ? outside - s_ema_outside : 0u};
		uint32_t worst = HCU_TW_SPIKE_WORK, ms16;
		if (excess[HCU_TW_SPIKE_PRESENT] > excess[worst]) worst = HCU_TW_SPIKE_PRESENT;
		if (excess[HCU_TW_SPIKE_OUTSIDE] > excess[worst]) worst = HCU_TW_SPIKE_OUTSIDE;
		ms16 = excess[worst] / (294912u / 16u);
		if (ms16 > 0xFFFFFFu) ms16 = 0xFFFFFFu;
		hcu_tw_push_event(&s_ring, s_pending.start, HCU_TW_EVENT_SPIKE, s_pending.frame, (worst << 24) | ms16);
	} else {
		/* Spikes stay out of the baseline, so a run of slow frames is still measured against normal play. */
		s_ema_work = ema(s_ema_work, s_pending.work);
		s_ema_present = ema(s_ema_present, s_pending.present);
		s_ema_outside = ema(s_ema_outside, outside);
	}
	s_period_max = 0;
}

void hcu_telemetry_frame(uint32_t frame, uint32_t start, uint32_t present_begin, uint32_t present_cycles)
{
	if (!s_ready) return;
	if (s_pending.valid) finish_pending(start - s_pending.start);
	s_pending.valid = 1;
	s_pending.probe_valid = 0;
	s_pending.counters_valid = 0;
	s_pending.context_valid = 0;
	s_pending.link_valid = 0;
	s_pending.frame = frame;
	s_pending.start = start;
	s_pending.work = present_begin - start;
	s_pending.present = present_cycles;
	s_pending.sender = s_sender_cycles;
}

void hcu_telemetry_probe(const void *probe, uint32_t bytes)
{
	if (!s_ready || !s_pending.valid || !probe || bytes > PROBE_BYTES_MAX) return;
	memcpy(s_pending.probe, probe, bytes);
	s_pending.probe_words = bytes / 4u;
	s_pending.probe_valid = 1;
}

void hcu_telemetry_counters(const uint32_t *counters, uint32_t count)
{
	if (!s_ready || !s_pending.valid || !counters || count != HCU_TW_COUNTER_FIELDS) return;
	memcpy(s_pending.counters, counters, sizeof s_pending.counters);
	s_pending.counters_valid = 1;
}

void hcu_telemetry_link(const uint32_t *link, uint32_t count)
{
	if (!s_ready || !s_pending.valid || !link || count != HCU_TW_LINK_FIELDS) return;
	memcpy(s_pending.link, link, sizeof s_pending.link);
	s_pending.link_valid = 1;
}

void hcu_telemetry_record(uint8_t type, const uint32_t *payload, uint32_t count)
{
	if (s_ready && payload && count && count <= 255u)
		hcu_tw_push(&s_ring, type, TELEMETRY_NOW(), payload, (uint8_t)count);
}

void hcu_telemetry_stream(const uint32_t *stream, uint32_t count)
{
	if (s_ready && stream && count == HCU_TW_STREAM_FIELDS)
		hcu_tw_push(&s_ring, HCU_TW_STREAM, TELEMETRY_NOW(), stream, (uint8_t)HCU_TW_STREAM_FIELDS);
}

void hcu_telemetry_context(const uint32_t *context, uint32_t count)
{
	if (!s_ready || !s_pending.valid || !context || count != HCU_TW_CONTEXT_FIELDS) return;
	memcpy(s_pending.context, context, sizeof s_pending.context);
	s_pending.context_valid = 1;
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
