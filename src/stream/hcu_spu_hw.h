#ifndef HALO_STREAM_HCU_SPU_HW_H
#define HALO_STREAM_HCU_SPU_HW_H

#include <stdint.h>

#include "stream/hcu_spu_playback.h"

#ifdef __cplusplus
extern "C" {
#endif

/* The four SPU2 register operations the player needs. sdrdrv remote calls on
 * the EE; a recording fake in the host test. `entry` uses libsd encoding. */
typedef struct {
	void (*set_param)(uint16_t entry, uint16_t value);
	void (*set_addr)(uint16_t entry, uint32_t value);
	void (*set_switch)(uint16_t entry, uint32_t value);
	uint32_t (*get_switch)(uint16_t entry);
	/* Uploads one sample's VAG bytes to `spu_addr` (64-byte aligned, padded length reserved); NULL when the
	 * whole bank is resident. Returns 0 on success. */
	int (*upload)(const hcu_spu_sample *sample, uint32_t spu_addr);
	/* Optional: uploads `bytes` of the sample from `offset` (a multiple of HCU_SPU_UPLOAD_PART) to `spu_addr + offset`,
	 * so a large page-in is spread over game ticks instead of stalling one frame. NULL: `upload` is used whole. */
	int (*upload_part)(const hcu_spu_sample *sample, uint32_t spu_addr, uint32_t offset, uint32_t bytes);
	/* Optional, for the music stream: a voice's current address (NAX) and a raw upload of `bytes` (a multiple of 64,
	 * at most HCU_SPU_UPLOAD_PART) from `data` to `spu_addr`. */
	uint32_t (*get_addr)(uint16_t entry);
	int (*upload_raw)(const void *data, uint32_t bytes, uint32_t spu_addr);
	/* Optional: reads `bytes` (a multiple of 64) of SPU2 RAM at `spu_addr` into `out`, so the stream can check that an
	 * upload landed. NULL: uploads are trusted. 0 on success. */
	int (*read_raw)(uint32_t spu_addr, void *out, uint32_t bytes);
} hcu_spu_hw;

void hcu_spu_attach(const hcu_spu_hw *hw, const hcu_spu_sample *samples, uint32_t count);
void hcu_spu_note_uploaded(uint32_t bytes);

#ifdef __cplusplus
}
#endif

#endif
