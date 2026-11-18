/* Host checks for the binary telemetry ring and packer (src/stream/hcu_telemetry_wire.c).
 *
 *   hcu_telemetry_wire_test            run the checks
 *   hcu_telemetry_wire_test stream F   write a deterministic datagram stream to F for the receiver test:
 *                                      each datagram is prefixed by its length as u16 little-endian. */
#include "stream/hcu_telemetry_wire.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static int failures;
#define CHECK(c) do { if (!(c)) { fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #c); failures++; } } while (0)

static hcu_tw_ring_t ring;
static uint8_t datagram[HCU_TW_DATAGRAM_MAX];

static void frame_fields(uint32_t n, uint32_t out[HCU_TW_FRAME_FIELDS])
{
    uint32_t i;
    for (i = 0; i < HCU_TW_FRAME_FIELDS; ++i) out[i] = n * 100u + i;
}

static void test_round_trip(void)
{
    uint32_t fields[HCU_TW_FRAME_FIELDS], rows[HCU_TW_OWNER_SLOTS][HCU_TW_OWNER_FIELDS];
    uint32_t i, j;
    size_t length, at;
    hcu_tw_ring_init(&ring);
    frame_fields(7, fields);
    for (i = 0; i < HCU_TW_OWNER_SLOTS; ++i)
        for (j = 0; j < HCU_TW_OWNER_FIELDS; ++j) rows[i][j] = i * 16u + j;
    CHECK(hcu_tw_push_frame(&ring, 0x11223344u, fields));
    CHECK(hcu_tw_push_owner(&ring, 0x55667788u, rows));
    CHECK(hcu_tw_push_event(&ring, 0x99aabbccu, HCU_TW_EVENT_MAP, 1, 42));
    CHECK(ring.records == 3);
    length = hcu_tw_pack(&ring, 0xdeadbeefu, 5, 0, datagram, sizeof(datagram));
    CHECK(length == HCU_TW_HEADER_BYTES + (6 + 32) + (6 + 256) + (6 + 12));
    CHECK(datagram[0] == 'T' && datagram[1] == 'H' && datagram[2] == HCU_TW_VERSION);
    CHECK(hcu_tw_get_u32(datagram + 4) == 0xdeadbeefu);
    CHECK(hcu_tw_get_u32(datagram + 8) == 5);
    CHECK(hcu_tw_get_u32(datagram + 12) == 0);
    at = HCU_TW_HEADER_BYTES;
    CHECK(datagram[at] == HCU_TW_FRAME && datagram[at + 1] == HCU_TW_FRAME_FIELDS);
    CHECK(hcu_tw_get_u32(datagram + at + 2) == 0x11223344u);
    for (i = 0; i < HCU_TW_FRAME_FIELDS; ++i) CHECK(hcu_tw_get_u32(datagram + at + 6 + i * 4) == 700u + i);
    at += 6 + 32;
    CHECK(datagram[at] == HCU_TW_OWNER && datagram[at + 1] == 64);
    CHECK(hcu_tw_get_u32(datagram + at + 6 + (5 * 4 + 2) * 4) == 5u * 16u + 2u);
    at += 6 + 256;
    CHECK(datagram[at] == HCU_TW_EVENT && hcu_tw_get_u32(datagram + at + 6) == HCU_TW_EVENT_MAP);
    CHECK(hcu_tw_get_u32(datagram + at + 14) == 42);
    CHECK(ring.records == 0 && ring.used == 0);
    CHECK(hcu_tw_pack(&ring, 1, 6, 0, datagram, sizeof(datagram)) == 0);
}

static void test_overwrite_counts_drops_and_wraps(void)
{
    uint32_t fields[HCU_TW_FRAME_FIELDS], n, expect, held, got = 0;
    const uint32_t record = HCU_TW_RECORD_HEAD_BYTES + HCU_TW_FRAME_FIELDS * 4u;
    const uint32_t total = 5000; /* far more than the ring holds, and the offsets wrap */
    size_t length;
    hcu_tw_ring_init(&ring);
    for (n = 0; n < total; ++n) {
        frame_fields(n, fields);
        CHECK(hcu_tw_push_frame(&ring, n, fields));
    }
    held = HCU_TW_RING_BYTES / record;
    CHECK(ring.records == held);
    CHECK(ring.dropped == total - held);
    /* The survivors are the newest, in order, unchanged across the wrap. */
    expect = total - held;
    while ((length = hcu_tw_pack(&ring, 1, got, 0, datagram, sizeof(datagram))) != 0) {
        size_t at = HCU_TW_HEADER_BYTES;
        CHECK(hcu_tw_get_u32(datagram + 12) == total - held);
        CHECK(length <= HCU_TW_DATAGRAM_MAX);
        while (at < length) {
            CHECK(datagram[at] == HCU_TW_FRAME);
            CHECK(hcu_tw_get_u32(datagram + at + 2) == expect);
            CHECK(hcu_tw_get_u32(datagram + at + 6) == expect * 100u);
            CHECK(hcu_tw_get_u32(datagram + at + 6 + 7 * 4) == expect * 100u + 7u);
            at += record;
            expect++;
        }
        got++;
    }
    CHECK(expect == total);
    CHECK(ring.used == 0 && ring.records == 0);
}

static void test_arguments_and_small_capacity(void)
{
    uint32_t fields[HCU_TW_FRAME_FIELDS] = {0};
    hcu_tw_ring_init(&ring);
    CHECK(!hcu_tw_push(NULL, HCU_TW_FRAME, 0, fields, 1));
    CHECK(!hcu_tw_push(&ring, HCU_TW_FRAME, 0, NULL, 1));
    CHECK(hcu_tw_push(&ring, HCU_TW_EVENT, 0, NULL, 0));
    CHECK(hcu_tw_push_frame(&ring, 1, fields));
    /* Room for the header and the empty event only: the frame stays for the next datagram. */
    CHECK(hcu_tw_pack(&ring, 1, 0, 0, datagram, HCU_TW_HEADER_BYTES + 6) == HCU_TW_HEADER_BYTES + 6);
    CHECK(ring.records == 1);
    CHECK(hcu_tw_pack(&ring, 1, 1, 0, datagram, HCU_TW_HEADER_BYTES + 6) == 0);
    CHECK(ring.records == 1);
    CHECK(hcu_tw_pack(&ring, 1, 1, 0, datagram, sizeof(datagram)) == HCU_TW_HEADER_BYTES + 38);
}

/* Two sessions, frames every tick, an owner snapshot every 30 ticks, an event every 100; one datagram
 * every 15 ticks. EE Count advances by one 30 Hz frame (9,830,400 cycles) so it wraps every ~437 frames. */
static int write_stream(const char *path)
{
    FILE *f = fopen(path, "wb");
    uint32_t session, tick, seq;
    if (!f) return 1;
    for (session = 0; session < 2; ++session) {
        uint32_t count = 0xfff00000u + session * 12345u;
        uint32_t id = 0x5e550000u + session;
        hcu_tw_ring_init(&ring);
        seq = 0;
        for (tick = 1; tick <= 900; ++tick) {
            uint32_t fields[HCU_TW_FRAME_FIELDS];
            frame_fields(tick, fields);
            fields[HCU_TW_FRAME_NUMBER] = tick;
            fields[HCU_TW_FRAME_PERIOD] = 9830400u;
            count += 9830400u;
            hcu_tw_push_frame(&ring, count, fields);
            if (tick % 30 == 0) {
                uint32_t rows[HCU_TW_OWNER_SLOTS][HCU_TW_OWNER_FIELDS];
                uint32_t i, j;
                for (i = 0; i < HCU_TW_OWNER_SLOTS; ++i)
                    for (j = 0; j < HCU_TW_OWNER_FIELDS; ++j) rows[i][j] = tick + i * 4u + j;
                hcu_tw_push_owner(&ring, count, rows);
            }
            if (tick % 100 == 0) hcu_tw_push_event(&ring, count, HCU_TW_EVENT_MAP, tick, session);
            if (tick % 15 == 0) {
                size_t length;
                while ((length = hcu_tw_pack(&ring, id, seq, 0, datagram, sizeof(datagram))) != 0) {
                    uint8_t prefix[2] = {(uint8_t)length, (uint8_t)(length >> 8)};
                    fwrite(prefix, 1, 2, f);
                    fwrite(datagram, 1, length, f);
                    seq++;
                }
            }
        }
    }
    return fclose(f) != 0;
}

int main(int argc, char **argv)
{
    if (argc == 3 && strcmp(argv[1], "stream") == 0) return write_stream(argv[2]);
    test_round_trip();
    test_overwrite_counts_drops_and_wraps();
    test_arguments_and_small_capacity();
    if (failures) fprintf(stderr, "hcu-telemetry-wire failures=%d\n", failures);
    return failures != 0;
}
