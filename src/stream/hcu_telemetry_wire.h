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

#define HCU_TW_VERSION 2u
#define HCU_TW_HEADER_BYTES 16u
#define HCU_TW_RECORD_HEAD_BYTES 6u
#define HCU_TW_RING_BYTES 32768u
#define HCU_TW_DATAGRAM_MAX 1400u

enum {
    HCU_TW_FRAME = 1, /* one per presented frame */
    HCU_TW_OWNER = 2, /* owner-memory snapshot: boot, map boundary, shutdown, periodic */
    HCU_TW_EVENT = 3,    /* rare state change: boot stage, map, network, fault, spike */
    HCU_TW_PROBE = 4,    /* the frame's hcu_c3_frame_probe (src/stream/hcu_c3_phase_probe.h) as u32 words */
    HCU_TW_COUNTERS = 5, /* per-frame work counts (HCU_TW_COUNTER_*) */
    HCU_TW_CONTEXT = 6,  /* what the player was doing (HCU_TW_CONTEXT_*) */
    HCU_TW_LINK = 7,     /* online link traffic, cost and corrections this frame (HCU_TW_LINK_*), online only */
    HCU_TW_STREAM = 8,   /* disc music stream state, once a second (HCU_TW_STREAM_*), not tied to a frame */
    HCU_TW_SIM = 9,      /* simulation sections' EE cycles this frame (HCU_TW_SIM_*) */
    HCU_TW_MEMORY = 10,  /* game-state groups and the EE heap, about once a second (HCU_TW_MEMORY_*) */
    HCU_TW_HUD = 11,     /* HUD requests drawn and deferred this frame, by reason (HCU_TW_HUD_*) */
    HCU_TW_OBJPASS = 12, /* where the object pass spent the frame (HCU_TW_OBJPASS_*) */
    HCU_TW_MEMPRESS = 13 /* memory pressure: cache and pool levels and this frame's misses, evictions, refusals */
};

/* OBJPASS payload, every gameplay frame: this frame's EE cycles in each part of the renderer's object pass
 * (hcu_render_objects_pass_stats, src/stream/hcu_render_objects.h), summed over views. WORLD contains WORLD_DRAW,
 * CAMO_DRAW and CAMO_COPY; FX_WORLD contains DECAL (DECAL also counts first-person decals); FP contains FP_DRAW,
 * which contains EE_CLIP. CAMO_TRIS is the frame's camouflage triangle spend. */
enum {
    HCU_TW_OBJPASS_FRAME,
    HCU_TW_OBJPASS_WARM,
    HCU_TW_OBJPASS_WORLD,
    HCU_TW_OBJPASS_WORLD_DRAW,
    HCU_TW_OBJPASS_CAMO_DRAW,
    HCU_TW_OBJPASS_CAMO_COPY,
    HCU_TW_OBJPASS_FLASHLIGHT,
    HCU_TW_OBJPASS_FX_WORLD,
    HCU_TW_OBJPASS_DECAL,
    HCU_TW_OBJPASS_FP,
    HCU_TW_OBJPASS_FP_DRAW,
    HCU_TW_OBJPASS_EE_CLIP,
    HCU_TW_OBJPASS_FX_FP,
    HCU_TW_OBJPASS_WORLD_TRIS,
    HCU_TW_OBJPASS_FP_TRIS,
    HCU_TW_OBJPASS_EE_CLIP_TRIS,
    HCU_TW_OBJPASS_CAMO_TRIS,
    HCU_TW_OBJPASS_FIELDS
};

/* MEMPRESS payload, every gameplay frame. The USED, CAP and HIGH fields are levels now (bytes unless noted); the event fields
 * (misses, evictions, refusals, failures, overflows) are this frame's counts. A frame that ran long with events here
 * points at the store that was full. */
enum {
    HCU_TW_MEMPRESS_FRAME,
    /* GS texture cache (VRAM pages) */
    HCU_TW_MEMPRESS_TEX_USED,
    HCU_TW_MEMPRESS_TEX_CAP,
    HCU_TW_MEMPRESS_TEX_MISSES,       /* textures uploaded because they were not resident */
    HCU_TW_MEMPRESS_TEX_EVICTIONS,
    HCU_TW_MEMPRESS_TEX_DEFERRED,     /* draws refused a texture because no page could be freed */
    HCU_TW_MEMPRESS_TEX_FAILED,
    HCU_TW_MEMPRESS_TEX_UPLOAD_BYTES, /* texture bytes sent this frame */
    /* DMA chains (EE RAM) */
    HCU_TW_MEMPRESS_GEOM_USED,        /* the geometry chain the last closed frame built */
    HCU_TW_MEMPRESS_GEOM_CAP,
    HCU_TW_MEMPRESS_GEOM_HIGH,
    HCU_TW_MEMPRESS_UPLOAD_USED,
    HCU_TW_MEMPRESS_UPLOAD_CAP,
    HCU_TW_MEMPRESS_CHAIN_FAILURES,   /* geometry and upload overflows and refused emits */
    /* object model pool (EE RAM) */
    HCU_TW_MEMPRESS_POOL_USED,
    HCU_TW_MEMPRESS_POOL_CAP,
    HCU_TW_MEMPRESS_POOL_LOADS,
    HCU_TW_MEMPRESS_POOL_EVICTIONS,
    HCU_TW_MEMPRESS_POOL_MISSES,      /* referenced models still not resident after the frame's loads */
    HCU_TW_MEMPRESS_POOL_REFUSALS,    /* loads refused: pool, entry, fence, pinned */
    HCU_TW_MEMPRESS_POOL_KEYS_REFUSED,/* texture cache keys refused */
    /* HUD chunk cache (EE RAM) */
    HCU_TW_MEMPRESS_HUDC_USED,
    HCU_TW_MEMPRESS_HUDC_CAP,
    HCU_TW_MEMPRESS_HUDC_STORES,      /* chunks stored this frame (each one a disc read) */
    /* FX source pool (EE RAM, bump ring) */
    HCU_TW_MEMPRESS_FXSRC_HEAD,
    HCU_TW_MEMPRESS_FXSRC_CAP,
    HCU_TW_MEMPRESS_FXSRC_STORES,
    /* snapshot bank */
    HCU_TW_MEMPRESS_SNAP_REJECTS,     /* commit rejects + write refusals */
    HCU_TW_MEMPRESS_SNAP_OVERFLOWS,   /* objects or particles that did not fit */
    /* SPU2 sample memory */
    HCU_TW_MEMPRESS_SPU_PAGE_INS,
    HCU_TW_MEMPRESS_SPU_EVICTIONS,
    HCU_TW_MEMPRESS_SPU_PAGE_FAILS,
    HCU_TW_MEMPRESS_FIELDS
};

/* LINK payload: per-frame deltas of hcu_link_stats (src/stream/hcu_link.h) except the *_MAX fields, which are the
 * largest value seen during the frame. SERVICE_CYCLES is hcu_online_service_frame (socket pump and the render-tick
 * online pass); APPLY_CYCLES is every online tick pass. */
enum {
    HCU_TW_LINK_FRAME,
    HCU_TW_LINK_RX_BYTES,
    HCU_TW_LINK_PACKETS,
    HCU_TW_LINK_PLAYER_TABLES,
    HCU_TW_LINK_SELF_PACKETS,
    HCU_TW_LINK_WORLD_TABLES,
    HCU_TW_LINK_SOUND_PACKETS,
    HCU_TW_LINK_CONTROL_TABLES,
    HCU_TW_LINK_REJECTED,
    HCU_TW_LINK_SEQ_SKIPS,
    HCU_TW_LINK_SEQ_REORDERS,
    HCU_TW_LINK_SEND_BLOCKED,
    HCU_TW_LINK_TX_DROPPED,
    HCU_TW_LINK_TX_REPLACED,
    HCU_TW_LINK_TX_DEPTH_MAX,
    HCU_TW_LINK_SERVICE_CYCLES,
    HCU_TW_LINK_APPLY_CYCLES,
    HCU_TW_LINK_CORRECTIONS,
    HCU_TW_LINK_CORRECTION_MM_SUM,
    HCU_TW_LINK_CORRECTION_MM_MAX,
    HCU_TW_LINK_SNAPS,
    HCU_TW_LINK_ROW_WRITES,
    HCU_TW_LINK_ROW_WRITE_MM_MAX,
    HCU_TW_LINK_REMOTE_AHEAD,          /* remote-player ticks drawn past the newest place */
    HCU_TW_LINK_REMOTE_HELD,           /* remote-player ticks held still */
    HCU_TW_LINK_REMOTE_JERK_MM_MAX,    /* the watched remote's drawn place: largest second difference a tick */
    HCU_TW_LINK_REMOTE_RAW_JERK_MM_MAX, /* the same for the latest table's place */
    HCU_TW_LINK_FIELDS
};

/* STREAM payload: the menu's streamed music (src/stream/hcu_spu_stream.c). Stats are running totals; NAX_L/NAX_R are
 * the two voices' play addresses read now (NAX_L_AGAIN a second read right after, to show whether it moves), which
 * decide the refills: a NAX outside the ring means no half ever counts as played. */
enum {
    HCU_TW_STREAM_FRAME,        /* menu frame */
    HCU_TW_STREAM_MS,           /* menu clock */
    HCU_TW_STREAM_MODE,         /* bit 0 stream file open, bit 1 stream started, bits 4.. theme phase */
    HCU_TW_STREAM_OPEN_RESULT,  /* hcu_spu_stream_open_path result (signed) */
    HCU_TW_STREAM_TICKS,
    HCU_TW_STREAM_REFILLS,
    HCU_TW_STREAM_UNDERRUNS,
    HCU_TW_STREAM_READ_FAILS,
    HCU_TW_STREAM_PIECES,
    HCU_TW_STREAM_SILENT_HALVES,
    HCU_TW_STREAM_QUEUED,
    HCU_TW_STREAM_PLAYING,
    HCU_TW_STREAM_LAST_HALF,
    HCU_TW_STREAM_PENDING,      /* half awaiting refill, or 0xffffffff */
    HCU_TW_STREAM_NAX_L,
    HCU_TW_STREAM_NAX_L_AGAIN,
    HCU_TW_STREAM_NAX_R,
    /* appended: the ring checks (older receivers keep the fields above) */
    HCU_TW_STREAM_RESYNCS,      /* a voice played outside its own ring and both were restarted */
    HCU_TW_STREAM_VERIFY_FAILS, /* ring uploads whose read-back did not match */
    HCU_TW_STREAM_UPLOAD_FAILS, /* ring uploads the hardware refused */
    HCU_TW_STREAM_UPLOAD_RETRIES,/* voice DMAs refused while busy and sent again (all SPU2 uploads) */
    HCU_TW_STREAM_LSAX_L,       /* each voice's loop address now */
    HCU_TW_STREAM_LSAX_R,
    HCU_TW_STREAM_END_FLAG_L,   /* flags byte of each ring's last block read back from SPU2 RAM (3 = loop end, repeat) */
    HCU_TW_STREAM_END_FLAG_R,
    HCU_TW_STREAM_FIELDS
};

/* SIM payload: the frame, then the cycles each game_tick / game_frame section took this frame, in the engine's
 * hcu_simprof.h order (SP_TICK is the whole tick, the rest are parts of it except the last seven, which are
 * game_frame's), and the ticks run (slot SP_FRAME). */
enum {
    HCU_TW_SIM_FRAME,
    HCU_TW_SIM_TICK, HCU_TW_SIM_UNITS, HCU_TW_SIM_AI, HCU_TW_SIM_PLAYERS_BEFORE, HCU_TW_SIM_EFFECTS,
    HCU_TW_SIM_FIRST_PERSON, HCU_TW_SIM_ENGINE, HCU_TW_SIM_SCRIPTS, HCU_TW_SIM_OBJECTS, HCU_TW_SIM_PLAYERS_AFTER,
    HCU_TW_SIM_HUD, HCU_TW_SIM_PLAYER_EFFECTS,
    HCU_TW_SIM_PARTICLES, HCU_TW_SIM_CONTRAILS, HCU_TW_SIM_PARTICLE_SYSTEMS, HCU_TW_SIM_WIDGETS, HCU_TW_SIM_SOUND,
    HCU_TW_SIM_SCENARIO, HCU_TW_SIM_RASTER,
    HCU_TW_SIM_TICKS,
    HCU_TW_SIM_FIELDS
};
#define HCU_TW_SIM_SECTIONS 20u /* engine slots SP_TICK..SP_FRAME */

/* MEMORY payload: a header, then rows of three words (game_state.c game_state_telemetry_rows): the name's FNV-1a
 * hash; in use (live datums, or a pool's bytes); capacity (element size << 15 | maximum count, or 1 << 31 | pool
 * bytes). Long tables go out as several records, FIRST_ROW saying where each starts. */
enum {
    HCU_TW_MEMORY_FRAME,
    HCU_TW_MEMORY_FIRST_ROW,
    HCU_TW_MEMORY_TOTAL_ROWS,
    HCU_TW_MEMORY_HEAP_USED,   /* EE malloc arena bytes in use (mallinfo uordblks) */
    HCU_TW_MEMORY_HEAP_FREE,   /* free inside the arena (fordblks) */
    HCU_TW_MEMORY_HEAP_ARENA,  /* arena bytes taken from the system (arena) */
    HCU_TW_MEMORY_HEADER
};
#define HCU_TW_MEMORY_ROWS_PER_RECORD 60u

/* Every per-frame record carries the frame number it describes as its ee_count's companion: FRAME's first word,
 * and the first payload word of PROBE (sequence/frame are its first fields), COUNTERS and CONTEXT. A frame's
 * records are sent together, after the next frame has started, so FRAME_PERIOD is the frame's own duration. */
enum {
    HCU_TW_COUNTER_FRAME,
    HCU_TW_COUNTER_OBJECTS_DRAWN,
    HCU_TW_COUNTER_TRIANGLES,
    HCU_TW_COUNTER_FX_DRAWN,
    HCU_TW_COUNTER_EFFECTS_SELECTED,
    HCU_TW_COUNTER_MODEL_MISSES,
    HCU_TW_COUNTER_TEXTURE_MISSES,
    HCU_TW_COUNTER_VOICES_ACTIVE,
    HCU_TW_COUNTER_VOICES_REFUSED,   /* stolen + dropped while every voice was busy */
    HCU_TW_COUNTER_DISC_BYTES,
    HCU_TW_COUNTER_DISC_CYCLES,
    HCU_TW_COUNTER_SNAP_OBJECTS,
    HCU_TW_COUNTER_SNAP_EFFECTS,
    HCU_TW_COUNTER_SNAP_DECALS,
    HCU_TW_COUNTER_SNAP_FX_REQUESTS,
    HCU_TW_COUNTER_SNAP_PARTICLE_ROOTS,
    HCU_TW_COUNTER_SNAP_FX_DROPPED,
    HCU_TW_COUNTER_FAR_STANDINS,   /* full models drawn as their stand-in (far, small, frames running long) */
    HCU_TW_COUNTER_WORLD_LOD_LEVEL,/* frame-time governor level (0 full detail .. 4) */
    HCU_TW_COUNTER_FIELDS
};

/* CONTEXT payload. FLAGS bits: 0 fire button held (player 1's pad), 1-3 the unit's zoom level + 1
 * (0: not zoomed), 4 in a vehicle, 5 alive, 6 the unit's trigger state, 7 zoom button pressed, 8-11 view count, 12 grenade button held, 16-23 players in the game, 24-31 local players. VITALS bytes: body, shield (0..255),
 * rounds in the held weapon's first magazine (loaded plus reserve, capped at 255), unused. MAP: FNV-1a of the partition name. */
enum {
    HCU_TW_CONTEXT_FRAME,
    HCU_TW_CONTEXT_FLAGS,
    HCU_TW_CONTEXT_VITALS,
    HCU_TW_CONTEXT_MAP,
    /* appended: view 0's camera (signed values in u32) */
    HCU_TW_CONTEXT_YAW_MDEG,    /* heading, millidegrees, atan2(forward y, forward x) */
    HCU_TW_CONTEXT_PITCH_MDEG,  /* millidegrees, up positive */
    HCU_TW_CONTEXT_X_CM,        /* world position, cm */
    HCU_TW_CONTEXT_Y_CM,
    HCU_TW_CONTEXT_FIELDS
};

/* HUD payload, every gameplay frame. DRAWN/DEFERRED and the reason counts are this frame's (reasons in the order of
 * HCU_HUD_DEFER_* in src/stream/hcu_bitmap_dispatch.h: radar capacity, radar other, radar unbracketed, quad space,
 * leases, text busy, text capacity, texture cache). The keys and chunks are the latest seen, not this frame's. */
enum {
    HCU_TW_HUD_FRAME,
    HCU_TW_HUD_DRAWN,
    HCU_TW_HUD_DEFERRED,
    HCU_TW_HUD_REASON_FIRST,
    HCU_TW_HUD_LAST_DEFERRED_KEY = HCU_TW_HUD_REASON_FIRST + 8,
    HCU_TW_HUD_GS_MISS_CHUNK,
    HCU_TW_HUD_DISC_MISS_CHUNK,
    HCU_TW_HUD_DISC_MISS_BYTES,
    HCU_TW_HUD_FIELDS
};

/* FRAME payload, u32 each (cycles of the EE Count, 294,912 per ms). Only stamps every gameplay frame
 * takes anyway, so a telemetry build times the same code as a release build. */
enum {
    HCU_TW_FRAME_NUMBER,   /* renderer frame number */
    HCU_TW_FRAME_PERIOD,   /* this frame's duration: next frame start minus this frame start (what FPS is) */
    HCU_TW_FRAME_WORK,     /* frame start to video_present: simulation feed, views, GPU waits */
    HCU_TW_FRAME_PRESENT,  /* video_present: the vertical-sync sleep */
    HCU_TW_FRAME_SPU,      /* sound requests fed during the frame (frame start to next frame start) */
    HCU_TW_FRAME_SPU_MAX,  /* longest single sound request */
    HCU_TW_FRAME_SENDER,   /* telemetry's own cost in the previous frame */
    HCU_TW_FRAME_FLAGS,    /* bit 0..7: decimation shift; bit 8: network up; bit 9: kept as a spike */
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
    HCU_TW_EVENT_COST = 6,     /* a = sender cycles for the last datagram, b = decimation */
    HCU_TW_EVENT_SPIKE = 7,    /* a = frame number, b = phase that grew most (HCU_TW_SPIKE_*) << 24 | excess ms x 16 */
    HCU_TW_EVENT_PAD = 8       /* a = kind (HCU_TW_PAD_*) << 24 | polls, b = libpad state at the last failed poll */
};
/* HCU_TW_EVENT_PAD kinds: a connected pad's read failed (bridged), it read again after `polls` failed polls, or the
 * outage outlasted the grace and was reported to the game as an unplug (platform/pad.c PAD_GRACE_POLLS). */
enum { HCU_TW_PAD_OUTAGE = 1, HCU_TW_PAD_RECOVERED = 2, HCU_TW_PAD_REMOVED = 3 };
#define HCU_TW_EVENT_FIELDS 3u
enum { HCU_TW_SPIKE_WORK = 1, HCU_TW_SPIKE_PRESENT = 2, HCU_TW_SPIKE_OUTSIDE = 3 };
#define HCU_TW_SPIKE_CYCLES (294912u * 36u) /* frames longer than 36 ms are always sent */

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
