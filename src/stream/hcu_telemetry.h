#ifndef HCU_TELEMETRY_H
#define HCU_TELEMETRY_H
/* Live binary telemetry over the guest's own network stack (WORLD_HCU_TELEMETRY=1 builds only).
 *
 * Records go into the ring of hcu_telemetry_wire.c; hcu_telemetry_service, once per gameplay or menu
 * frame, sends at most two UDP datagrams with MSG_DONTWAIT to HCU_TELEMETRY_HOST:HCU_TELEMETRY_PORT and
 * never waits. Receiver: tools/ps2_telemetry_rx.py. Design: docs/ps2-hardware-telemetry-research-2026-11-18.md.
 *
 * Without HALO_PS2_TELEMETRY every call below compiles to nothing, so a release image carries no sender. */
#include <stdint.h>

#include "stream/hcu_owner_telemetry.h"

#if defined(HALO_PS2_TELEMETRY) && HALO_PS2_TELEMETRY

#ifndef HCU_TELEMETRY_HOST
#define HCU_TELEMETRY_HOST "192.168.1.2"
#endif
#ifndef HCU_TELEMETRY_PORT
#define HCU_TELEMETRY_PORT 18195
#endif

void hcu_telemetry_init(void);
/* One gameplay frame: its start stamp, the stamp when video_present began, and the present sleep. */
void hcu_telemetry_frame(uint32_t frame, uint32_t start, uint32_t present_begin, uint32_t present_cycles);
/* At the start of each gameplay frame: closes the sound and disc totals of the frame that just ended. */
void hcu_telemetry_frame_begin(void);
/* Cycles spent feeding one sound request (summed into the frame it happens in). */
void hcu_telemetry_spu(uint32_t cycles);
/* One disc read: bytes and cycles (summed into the frame's COUNTERS record). */
void hcu_telemetry_disc(uint32_t bytes, uint32_t cycles);
/* The current frame's details, recorded after hcu_telemetry_frame and sent with that frame. */
void hcu_telemetry_probe(const void *probe, uint32_t bytes);
void hcu_telemetry_counters(const uint32_t *counters, uint32_t count);
void hcu_telemetry_context(const uint32_t *context, uint32_t count);
void hcu_telemetry_link(const uint32_t *link, uint32_t count);
/* A STREAM record (HCU_TW_STREAM_FIELDS words), queued at once: the menu has no frame records. */
void hcu_telemetry_stream(const uint32_t *stream, uint32_t count);
/* Any record queued at once (`type` an HCU_TW_* record, at most 255 words). */
void hcu_telemetry_record(uint8_t type, const uint32_t *payload, uint32_t count);
void hcu_telemetry_owner(const hcu_owner_report_t *report);
void hcu_telemetry_event(uint32_t code, uint32_t a, uint32_t b);
/* Map-boundary event: `phase` is hashed (FNV-1a) so the record stays fixed-size. */
void hcu_telemetry_phase(const char *phase, uint32_t cycle);
void hcu_telemetry_service(void);
/* Before LoadExec: send what the ring holds, then close the socket. */
void hcu_telemetry_flush(void);

#else

#define hcu_telemetry_init() ((void)0)
#define hcu_telemetry_frame(frame, start, present_begin, present_cycles) ((void)0)
#define hcu_telemetry_frame_begin() ((void)0)
#define hcu_telemetry_spu(cycles) ((void)0)
#define hcu_telemetry_disc(bytes, cycles) ((void)0)
#define hcu_telemetry_probe(probe, bytes) ((void)0)
#define hcu_telemetry_counters(counters, count) ((void)0)
#define hcu_telemetry_context(context, count) ((void)0)
#define hcu_telemetry_link(link, count) ((void)0)
#define hcu_telemetry_stream(stream, count) ((void)0)
#define hcu_telemetry_record(type, payload, count) ((void)0)
#define hcu_telemetry_owner(report) ((void)0)
#define hcu_telemetry_event(code, a, b) ((void)0)
#define hcu_telemetry_phase(phase, cycle) ((void)0)
#define hcu_telemetry_service() ((void)0)
#define hcu_telemetry_flush() ((void)0)

#endif
#endif
