#ifndef HCU_TELEMETRY_WIRE_H
#define HCU_TELEMETRY_WIRE_H
/* Binary runtime telemetry: record ring and datagram packer.
 *
 * Plain C11 with no PS2 headers, shared by the guest sender (hcu_telemetry.c) and the host tests,
 * so the encoder the console runs is the one the tests check. Design and rationale:
 * docs/ps2-hardware-telemetry-research-2026-11-18.md section 3.2.
 *
 * Datagram (all fields little-endian):
 *   header, 16 bytes: 'T' 'H', version u8, flags u8, session u32, seq u32, ring_dropped u32
 *   then whole records, never split across datagrams:
 *     type u8, words u8 (payload length in 4-byte words), ee_count u32, payload (words * 4 bytes)
 *
 * The ring holds encoded records. It never blocks and never allocates: when a new record does not
 * fit, the oldest records are discarded and counted in `dropped`, which every datagram carries. */
#include <stddef.h>
#include <stdint.h>

#define HCU_TW_VERSION 1u
#define HCU_TW_HEADER_BYTES 16u
#define HCU_TW_RECORD_HEAD_BYTES 6u
#define HCU_TW_RING_BYTES 32768u
#define HCU_TW_DATAGRAM_MAX 1400u

enum {
    HCU_TW_FRAME = 1, /* one per presented frame */
    HCU_TW_OWNER = 2, /* owner-memory snapshot: boot, map boundary, shutdown, periodic */
    HCU_TW_EVENT = 3  /* rare state change: boot stage, map, network, fault */
};

/* FRAME payload, u32 each (cycles of the EE Count, 294,912 per ms). Only stamps every gameplay frame
 * takes anyway, so a telemetry build times the same code as a release build. */
enum {
    HCU_TW_FRAME_NUMBER,   /* renderer frame number */
    HCU_TW_FRAME_PERIOD,   /* start of this frame minus start of the previous one (what FPS is) */
    HCU_TW_FRAME_WORK,     /* frame start to video_present: simulation feed, views, GPU waits */
    HCU_TW_FRAME_PRESENT,  /* video_present: the vertical-sync sleep */
    HCU_TW_FRAME_SPU,      /* sound requests fed during the frame */
    HCU_TW_FRAME_SPU_MAX,  /* longest single sound request */
    HCU_TW_FRAME_SENDER,   /* telemetry's own cost in the previous frame */
    HCU_TW_FRAME_FLAGS,    /* bit 0..7: decimation shift; bit 8: network up */
    HCU_TW_FRAME_FIELDS
};

/* OWNER payload: HCU_TW_OWNER_SLOTS rows of (used, high, failures, resets), u32 each. */
#define HCU_TW_OWNER_SLOTS 16u
#define HCU_TW_OWNER_FIELDS 4u

/* EVENT payload: code, a, b (u32 each). */
enum {
    HCU_TW_EVENT_BOOT = 1,     /* a = stage */
    HCU_TW_EVENT_MAP = 2,      /* a = phase (0 enter, 1 leave), b = map id */
    HCU_TW_EVENT_NET = 3,      /* a = 1 up / 0 down, b = IPv4 address */
    HCU_TW_EVENT_FAULT = 4,    /* a, b = fault-specific */
    HCU_TW_EVENT_SHUTDOWN = 5,
    HCU_TW_EVENT_COST = 6      /* a = sender cycles for the last datagram, b = decimation */
};
#define HCU_TW_EVENT_FIELDS 3u

typedef struct {
    uint8_t bytes[HCU_TW_RING_BYTES];
    uint32_t head;      /* next write offset */
    uint32_t tail;      /* oldest record offset */
    uint32_t used;      /* bytes held */
    uint32_t dropped;   /* records discarded to make room (saturating) */
    uint32_t records;   /* records held */
} hcu_tw_ring_t;

void hcu_tw_ring_init(hcu_tw_ring_t *ring);
/* Each returns 1 when stored, 0 for a bad argument or a record larger than the ring. */
int hcu_tw_push(hcu_tw_ring_t *ring, uint8_t type, uint32_t ee_count, const uint32_t *payload, uint8_t words);
int hcu_tw_push_frame(hcu_tw_ring_t *ring, uint32_t ee_count, const uint32_t fields[HCU_TW_FRAME_FIELDS]);
int hcu_tw_push_owner(hcu_tw_ring_t *ring, uint32_t ee_count,
                      const uint32_t rows[HCU_TW_OWNER_SLOTS][HCU_TW_OWNER_FIELDS]);
int hcu_tw_push_event(hcu_tw_ring_t *ring, uint32_t ee_count, uint32_t code, uint32_t a, uint32_t b);

/* Moves as many whole records as fit into `out` (capacity `cap`, at most HCU_TW_DATAGRAM_MAX is
 * sensible) after the header. Returns the datagram length, or 0 when the ring is empty or `cap`
 * cannot hold the header plus the oldest record. Records packed are removed from the ring. */
size_t hcu_tw_pack(hcu_tw_ring_t *ring, uint32_t session, uint32_t seq, uint8_t flags,
                   uint8_t *out, size_t cap);

static inline uint32_t hcu_tw_get_u32(const uint8_t *p)
{
    return (uint32_t)p[0] | ((uint32_t)p[1] << 8) | ((uint32_t)p[2] << 16) | ((uint32_t)p[3] << 24);
}
#endif
