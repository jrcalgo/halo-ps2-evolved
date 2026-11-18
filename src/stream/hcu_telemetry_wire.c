#include "stream/hcu_telemetry_wire.h"

#include <string.h>

static void put_u32(uint8_t *p, uint32_t v)
{
    p[0] = (uint8_t)v;
    p[1] = (uint8_t)(v >> 8);
    p[2] = (uint8_t)(v >> 16);
    p[3] = (uint8_t)(v >> 24);
}

static void ring_write(hcu_tw_ring_t *ring, const uint8_t *src, uint32_t n)
{
    uint32_t first = HCU_TW_RING_BYTES - ring->head;
    if (first > n) first = n;
    memcpy(ring->bytes + ring->head, src, first);
    if (n > first) memcpy(ring->bytes, src + first, n - first);
    ring->head = (ring->head + n) % HCU_TW_RING_BYTES;
}

static void ring_read(const hcu_tw_ring_t *ring, uint32_t at, uint8_t *dst, uint32_t n)
{
    uint32_t first = HCU_TW_RING_BYTES - at;
    if (first > n) first = n;
    memcpy(dst, ring->bytes + at, first);
    if (n > first) memcpy(dst + first, ring->bytes, n - first);
}

/* Length in bytes of the record at the ring tail. */
static uint32_t tail_record_bytes(const hcu_tw_ring_t *ring)
{
    uint8_t head[2];
    ring_read(ring, ring->tail, head, 2);
    return HCU_TW_RECORD_HEAD_BYTES + (uint32_t)head[1] * 4u;
}

static void drop_tail(hcu_tw_ring_t *ring, uint32_t bytes)
{
    ring->tail = (ring->tail + bytes) % HCU_TW_RING_BYTES;
    ring->used -= bytes;
    ring->records--;
}

void hcu_tw_ring_init(hcu_tw_ring_t *ring)
{
    if (ring) memset(ring, 0, sizeof(*ring));
}

int hcu_tw_push(hcu_tw_ring_t *ring, uint8_t type, uint32_t ee_count, const uint32_t *payload, uint8_t words)
{
    uint8_t buf[HCU_TW_RECORD_HEAD_BYTES + 255u * 4u];
    uint32_t bytes = HCU_TW_RECORD_HEAD_BYTES + (uint32_t)words * 4u;
    uint32_t i;
    if (!ring || (words && !payload) || bytes > HCU_TW_RING_BYTES) return 0;
    while (HCU_TW_RING_BYTES - ring->used < bytes) {
        drop_tail(ring, tail_record_bytes(ring));
        if (ring->dropped != UINT32_MAX) ring->dropped++;
    }
    buf[0] = type;
    buf[1] = words;
    put_u32(buf + 2, ee_count);
    for (i = 0; i < words; ++i) put_u32(buf + HCU_TW_RECORD_HEAD_BYTES + i * 4u, payload[i]);
    ring_write(ring, buf, bytes);
    ring->used += bytes;
    ring->records++;
    return 1;
}

int hcu_tw_push_frame(hcu_tw_ring_t *ring, uint32_t ee_count, const uint32_t fields[HCU_TW_FRAME_FIELDS])
{
    return hcu_tw_push(ring, HCU_TW_FRAME, ee_count, fields, (uint8_t)HCU_TW_FRAME_FIELDS);
}

int hcu_tw_push_owner(hcu_tw_ring_t *ring, uint32_t ee_count,
                      const uint32_t rows[HCU_TW_OWNER_SLOTS][HCU_TW_OWNER_FIELDS])
{
    uint32_t flat[HCU_TW_OWNER_SLOTS * HCU_TW_OWNER_FIELDS];
    if (!rows) return 0;
    memcpy(flat, rows, sizeof(flat));
    return hcu_tw_push(ring, HCU_TW_OWNER, ee_count, flat, (uint8_t)(HCU_TW_OWNER_SLOTS * HCU_TW_OWNER_FIELDS));
}

int hcu_tw_push_event(hcu_tw_ring_t *ring, uint32_t ee_count, uint32_t code, uint32_t a, uint32_t b)
{
    const uint32_t payload[HCU_TW_EVENT_FIELDS] = {code, a, b};
    return hcu_tw_push(ring, HCU_TW_EVENT, ee_count, payload, (uint8_t)HCU_TW_EVENT_FIELDS);
}

size_t hcu_tw_pack(hcu_tw_ring_t *ring, uint32_t session, uint32_t seq, uint8_t flags,
                   uint8_t *out, size_t cap)
{
    size_t length = HCU_TW_HEADER_BYTES;
    if (!ring || !out || !ring->records || cap < HCU_TW_HEADER_BYTES) return 0;
    while (ring->records) {
        uint32_t bytes = tail_record_bytes(ring);
        if (length + bytes > cap) break;
        ring_read(ring, ring->tail, out + length, bytes);
        length += bytes;
        drop_tail(ring, bytes);
    }
    if (length == HCU_TW_HEADER_BYTES) return 0;
    out[0] = 'T';
    out[1] = 'H';
    out[2] = (uint8_t)HCU_TW_VERSION;
    out[3] = flags;
    put_u32(out + 4, session);
    put_u32(out + 8, seq);
    put_u32(out + 12, ring->dropped);
    return length;
}
