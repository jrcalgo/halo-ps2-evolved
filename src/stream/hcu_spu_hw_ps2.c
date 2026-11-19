/* PS2 glue for the SPU2 player: embedded libsd/sdrdrv IRX images, the sdrdrv
 * remote and the one-time bank upload. The player core is hcu_spu_playback.c. */
#include "stream/hcu_spu_hw.h"

#include <iopheap.h>
#include <kernel.h>
#include <libsdr.h>
#include <loadfile.h>
#include <ps2lib_err.h>
#include <sifrpc.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#include "stream/hcu_file_bridge.h"
#include "stream/hcu_spu_stream.h"
#include "stream/hcu_boot_diag.h"
#include "stream/hcu_irx_unpack.h"
#include "stream/sha256.h"

#define HCU_SPU_STAGE_BYTES 16384u
#define HCU_SPU_HEADER_BYTES (32u + 32u * HCU_SPU_MAX_SAMPLES)
#define HCU_SPU_SD_INIT_COLD 0
#define HCU_SPU_CORE1 1u
#define HCU_SPU_CORE0 0u

extern const unsigned char halo_libsd_irx_start[];
extern const uint32_t halo_libsd_irx_size;
extern const unsigned char halo_sdrdrv_irx_start[];
extern const uint32_t halo_sdrdrv_irx_size;

/* This PS2SDK's libsdr.a references g_libsdr_cb_data from sdr_cb.o without defining it anywhere, so the
 * static link fails even though only sceSdRemote/sceSdRemoteInit/sceSdTransToIOP are used. The callback
 * machinery (sceSdRemoteCallbackInit and the SdrSet* handlers) is never called; this opaque block only
 * satisfies the reference and is larger than struct libsdr_cb_data (about 4.4 KB). */
char g_libsdr_cb_data[6144] __attribute__((aligned(64)));

static uint8_t s_stage[HCU_SPU_STAGE_BYTES] __attribute__((aligned(64)));
static uint8_t s_header[HCU_SPU_HEADER_BYTES] __attribute__((aligned(16)));
static hcu_spu_sample s_parsed[HCU_SPU_MAX_SAMPLES];
static void *s_iop_stage;
static int s_hw_ready;
static int s_bank_token = -1; /* the verified bank stays open for on-demand sample reads */

static void hw_set_param(uint16_t entry, uint16_t value)
{
	(void)sceSdRemote(1, rSdSetParam, entry, value, 0, 0, 0, 0);
}

static void hw_set_addr(uint16_t entry, uint32_t value)
{
	(void)sceSdRemote(1, rSdSetAddr, entry, value, 0, 0, 0, 0);
}

static void hw_set_switch(uint16_t entry, uint32_t value)
{
	(void)sceSdRemote(1, rSdSetSwitch, entry, value, 0, 0, 0, 0);
}

static uint32_t hw_get_switch(uint16_t entry)
{
	return (uint32_t)sceSdRemote(1, rSdGetSwitch, entry, 0, 0, 0, 0, 0);
}

static int hw_upload(const hcu_spu_sample *sample, uint32_t spu_addr);
static int hw_upload_part(const hcu_spu_sample *sample, uint32_t spu_addr, uint32_t offset, uint32_t bytes);
static uint32_t hw_get_addr(uint16_t entry);
static int hw_upload_raw(const void *data, uint32_t bytes, uint32_t spu_addr);
static int hw_read_raw(uint32_t spu_addr, void *out, uint32_t bytes);
static const hcu_spu_hw s_hw = { hw_set_param, hw_set_addr, hw_set_switch, hw_get_switch, hw_upload, hw_upload_part,
	hw_get_addr, hw_upload_raw, hw_read_raw };
static uint32_t s_upload_retries; /* voice DMAs refused (busy) and sent again */
uint32_t hcu_spu_upload_retries(void) { return s_upload_retries; }

#if defined(HALO_PS2_BOOT_DIAG) && HALO_PS2_BOOT_DIAG
/* Same sequence as the linked SDK's SifExecModuleBuffer, with checkpoints
 * between its blocking operations. Keep the module image alive until loadfile
 * returns; the watchdog holds a stalled call rather than freeing its buffer. */
static int diagnostic_exec_irx(const unsigned char *image, uint32_t size,
	int *start_result, int sound_driver)
{
	SifDmaTransfer_t dma;
	void *iop;
	unsigned qid;
	int result;
#if defined(HALO_PS2_SDR_START_TRACE)
	void *trace = NULL;
	char args[32];
	static unsigned zeros[16] __attribute__((aligned(64)));
	int arg_bytes = 0;
	if (sound_driver) {
		hcu_boot_diag_note("sdr trace alloc", 64, 0, 0);
		trace = SifAllocIopHeap(64);
		if (!trace) return -E_IOP_NO_MEMORY;
		dma.src = zeros; dma.dest = trace; dma.size = 64; dma.attr = 0;
		sceSifWriteBackDCache(zeros, 64);
		qid = sceSifSetDma(&dma, 1);
		if (!qid) { SifFreeIopHeap(trace); return -1; }
		while (sceSifDmaStat(qid) >= 0) {}
		arg_bytes = snprintf(args, sizeof(args), "hcu=%08x", (unsigned)(uintptr_t)trace) + 1;
		hcu_boot_diag_watch_iop((unsigned)(uintptr_t)trace);
	}
#endif
	size = (size + 15u) & ~15u;
	hcu_boot_diag_note(sound_driver ? "sdr heap" : "sd heap", size, 0, 0);
	iop = SifAllocIopHeap((int)size);
	if (!iop) return -E_IOP_NO_MEMORY;
	dma.src = (void *)image; dma.dest = iop; dma.size = size; dma.attr = 0;
	hcu_boot_diag_note(sound_driver ? "sdr cache" : "sd cache", size, (unsigned)(uintptr_t)iop, 0);
	sceSifWriteBackDCache((void *)image, size);
	hcu_boot_diag_note(sound_driver ? "sdr DMA send" : "sd DMA send", size, 0, 0);
	qid = sceSifSetDma(&dma, 1);
	if (!qid) {
		SifFreeIopHeap(iop);
		return -1;
	}
	hcu_boot_diag_note(sound_driver ? "sdr DMA wait" : "sd DMA wait", qid, size, 0);
	while (sceSifDmaStat(qid) >= 0) {}
	hcu_boot_diag_note(sound_driver ? "sdr load/start" : "sd load/start", (unsigned)(uintptr_t)iop, size, 0);
#if defined(HALO_PS2_SDR_START_TRACE)
	result = SifLoadStartModuleBuffer(iop, arg_bytes, sound_driver ? args : NULL, start_result);
	/* The driver retains the checkpoint pointer for its RPC thread. Keep the
	 * small allocation alive for this diagnostic's IOP lifetime. */
	hcu_boot_diag_watch_iop(0);
#else
	result = SifLoadStartModuleBuffer(iop, 0, NULL, start_result);
#endif
	hcu_boot_diag_note(sound_driver ? "sdr heap free" : "sd heap free", (unsigned)result, (unsigned)*start_result, 0);
	SifFreeIopHeap(iop);
	return result;
}
#endif

static int load_irx(const char *name, const unsigned char *image, uint32_t size)
{
	int start_result = 0;
	int sound_driver = image == halo_sdrdrv_irx_start;
#ifdef HALO_PS2_PACKED_IRX
	extern const uint32_t halo_libsd_irx_raw_size, halo_sdrdrv_irx_raw_size;
	uint32_t raw_size = image == halo_libsd_irx_start ? halo_libsd_irx_raw_size : halo_sdrdrv_irx_raw_size;
	image = hcu_irx_unpack(image, size, raw_size);
	if (!image) return -1;
	size = raw_size;
#endif
	hcu_boot_diag_note(name, size, 0, 0);
#if defined(HALO_PS2_BOOT_DIAG) && HALO_PS2_BOOT_DIAG
	int id = diagnostic_exec_irx(image, size, &start_result, sound_driver);
#else
	int id = SifExecModuleBuffer((void *)image, size, 0, NULL, &start_result);
#endif
	hcu_boot_diag_note("SPU IRX ret", (unsigned)id, (unsigned)start_result, size);
	printf("HALO_PS2_LOCAL spu-module name=%s id=%d start=%d\n", name, id, start_result);
	return id > 0 && start_result != 1 ? 0 : -1;
}

int hcu_spu_init(void)
{
	uint32_t voice;
	if (s_hw_ready) return 0;
	hcu_boot_diag_note("SPU libsd", halo_libsd_irx_size, 0, 0);
	if (load_irx("libsd", halo_libsd_irx_start, halo_libsd_irx_size) != 0)
		return -1;
	hcu_boot_diag_note("SPU sdrdrv", halo_sdrdrv_irx_size, 0, 0);
	if (load_irx("sdrdrv", halo_sdrdrv_irx_start, halo_sdrdrv_irx_size) != 0)
		return -1;
	hcu_boot_diag_note("SPU RPC init", 0, 0, 0);
	if (sceSdRemoteInit() < 0) {
		printf("HALO_PS2_LOCAL spu-fail stage=remote-init\n");
		return -2;
	}
	hcu_boot_diag_note("SPU sd init", 0, 0, 0);
	(void)sceSdRemote(1, rSdInit, HCU_SPU_SD_INIT_COLD, 0, 0, 0, 0, 0);
	/* No reverb on either core, and core 1's effect work area ends below the music rings (the last 64 KB of SPU2 RAM),
	 * so a reverb buffer can never be written over them on the console. */
	(void)sceSdRemote(1, rSdSetCoreAttr, HCU_SPU_CORE0 | SD_CORE_EFFECT_ENABLE, 0, 0, 0, 0, 0);
	(void)sceSdRemote(1, rSdSetCoreAttr, HCU_SPU_CORE1 | SD_CORE_EFFECT_ENABLE, 0, 0, 0, 0, 0);
	hw_set_addr((uint16_t)(HCU_SPU_CORE1 | SD_ADDR_EEA), HCU_STREAM_RING_L - 1u);
	hcu_boot_diag_note("SPU mixer", 0, 0, 0);
	/* CORE1 carries the effect voices to the output; CORE0 is muted like audsrv does. */
	hw_set_param((uint16_t)(HCU_SPU_CORE0 | SD_PARAM_MVOLL), 0);
	hw_set_param((uint16_t)(HCU_SPU_CORE0 | SD_PARAM_MVOLR), 0);
	hw_set_param((uint16_t)(HCU_SPU_CORE1 | SD_PARAM_MVOLL), 0x3FFF);
	hw_set_param((uint16_t)(HCU_SPU_CORE1 | SD_PARAM_MVOLR), 0x3FFF);
	hw_set_switch((uint16_t)(HCU_SPU_CORE1 | SD_SWITCH_VMIXL), 0xFFFFFF);
	hw_set_switch((uint16_t)(HCU_SPU_CORE1 | SD_SWITCH_VMIXR), 0xFFFFFF);
	for (voice = 0; voice < HCU_SPU_VOICES; ++voice) {
		hcu_boot_diag_note("SPU voice", voice, 0, 0);
		hw_set_param((uint16_t)(HCU_SPU_CORE1 | (voice << 1) | SD_VPARAM_VOLL), 0);
		hw_set_param((uint16_t)(HCU_SPU_CORE1 | (voice << 1) | SD_VPARAM_VOLR), 0);
	}
	hcu_boot_diag_note("SPU keyoff", 0, 0, 0);
	hw_set_switch((uint16_t)(HCU_SPU_CORE1 | SD_SWITCH_KOFF), 0xFFFFFF);
	hcu_boot_diag_note("SPU heap init", 0, 0, 0);
	if (SifInitIopHeap() < 0) {
		printf("HALO_PS2_LOCAL spu-fail stage=iop-heap-init\n");
		return -3;
	}
	hcu_boot_diag_note("SPU heap alloc", HCU_SPU_STAGE_BYTES, 0, 0);
	s_iop_stage = SifAllocIopHeap((int)HCU_SPU_STAGE_BYTES);
	if (!s_iop_stage) {
		printf("HALO_PS2_LOCAL spu-fail stage=iop-heap-alloc\n");
		return -4;
	}
	s_hw_ready = 1;
	hcu_boot_diag_note("SPU ready", (unsigned)(uintptr_t)s_iop_stage, 0, 0);
	printf("HALO_PS2_LOCAL spu-ready iop-stage=%p\n", s_iop_stage);
	return 0;
}

/* One voice DMA from the IOP stage into SPU2 RAM, waited on. On the console a transfer can be refused while the DMA
 * channel is still busy (PCSX2 finishes every transfer at once, so it never is): the result is checked and a refused
 * transfer is waited out and sent again, rather than returning as if the bytes had landed. */
static int upload_chunk(const uint8_t *data, uint32_t bytes, uint32_t spu_addr)
{
	uint32_t padded = (bytes + 63u) & ~63u;
	int attempt;
	if (padded > bytes) memset(s_stage + bytes, 0, padded - bytes);
	hcu_boot_diag_note("SPU to IOP", padded, spu_addr, 0);
	if (sceSdTransToIOP(s_stage, s_iop_stage, padded, 1) < 0) return -1;
	for (attempt = 0; attempt < 4; ++attempt) {
		int sent;
		hcu_boot_diag_note("SPU DMA call", padded, spu_addr, (unsigned)attempt);
		sent = sceSdRemote(1, rSdVoiceTrans, 0, SD_TRANS_WRITE | SD_TRANS_MODE_DMA,
			(u8 *)s_iop_stage, spu_addr, padded, 0);
		hcu_boot_diag_note("SPU DMA wait", padded, spu_addr, 0);
		(void)sceSdRemote(1, rSdVoiceTransStatus, 0, 1, 0, 0, 0, 0);
		if (sent >= 0) { (void)data; return 0; }
		s_upload_retries++;
	}
	return -2;
}

/* Reads SPU2 RAM back (voice DMA into the IOP stage, then IOP to EE) so the music stream can check an upload landed. */
static int hw_read_raw(uint32_t spu_addr, void *out, uint32_t bytes)
{
	SifRpcReceiveData_t rd;
	if (!s_hw_ready || !bytes || bytes > HCU_SPU_STAGE_BYTES || (bytes & 63u) || ((uintptr_t)out & 63u)) return -1;
	if (sceSdRemote(1, rSdVoiceTrans, 0, SD_TRANS_READ | SD_TRANS_MODE_DMA, (u8 *)s_iop_stage, spu_addr, bytes, 0) < 0)
		return -2;
	(void)sceSdRemote(1, rSdVoiceTransStatus, 0, 1, 0, 0, 0, 0);
	sceSifWriteBackDCache(out, (int)bytes); /* no dirty line may land on top of the DMA'd bytes */
	if (sceSifGetOtherData(&rd, s_iop_stage, out, (int)bytes, 0) < 0) return -3;
	return 0;
}

static uint32_t hw_get_addr(uint16_t entry)
{
	return (uint32_t)sceSdRemote(1, rSdGetAddr, entry, 0, 0, 0, 0, 0);
}

static int hw_upload_raw(const void *data, uint32_t bytes, uint32_t spu_addr)
{
	if (bytes > HCU_SPU_STAGE_BYTES || (bytes & 63u)) return -1;
	memcpy(s_stage, data, bytes);
	return upload_chunk(s_stage, bytes, spu_addr);
}

static int read_exact(int token, void *dst, uint32_t bytes);

/* One slice of a sample: the slices are read and uploaded on separate game ticks. */
static int hw_upload_part(const hcu_spu_sample *sample, uint32_t spu_addr, uint32_t offset, uint32_t bytes)
{
	uint32_t at = sample->bank_offset + offset;
	if (s_bank_token < 0 || bytes > HCU_SPU_STAGE_BYTES) return -1;
	if (hcu_file_bridge_seek(s_bank_token, (long)at, 0) != (long)at) return -2;
	if (!read_exact(s_bank_token, s_stage, bytes)) return -3;
	return upload_chunk(s_stage, bytes, spu_addr + offset);
}

static int read_exact(int token, void *dst, uint32_t bytes)
{
	unsigned long got = 0;
	return hcu_file_bridge_read(token, dst, bytes, &got) && got == bytes;
}

/* Reads one sample from the verified bank file and uploads it to SPU2 RAM. */
static int hw_upload(const hcu_spu_sample *sample, uint32_t spu_addr)
{
	uint32_t done = 0;
	if (s_bank_token < 0) return -1;
	if (hcu_file_bridge_seek(s_bank_token, (long)sample->bank_offset, 0) != (long)sample->bank_offset) return -2;
	while (done < sample->bytes) {
		uint32_t n = sample->bytes - done < HCU_SPU_STAGE_BYTES ? sample->bytes - done : HCU_SPU_STAGE_BYTES;
		if (!read_exact(s_bank_token, s_stage, n)) return -3;
		if (upload_chunk(s_stage, n, spu_addr + done) != 0) return -4;
		done += n;
	}
	return 0;
}

int hcu_spu_load_bank(const char *path)
{
	unsigned long size = 0;
	int token;
	uint32_t count = 0, data_off = 0, data_end = 0, header_bytes, remaining, spu_addr, uploaded = 0, limit_end;
	sha256_context sha;
	uint8_t digest[32], trailer[32];
	if (!s_hw_ready) return -1;
	hcu_boot_diag_note("SPU bank open", 0, 0, 0);
	token = hcu_file_bridge_open(path, &size);
	if (token < 0) {
		printf("HALO_PS2_LOCAL spu-fail stage=bank-open path=%s\n", path);
		return -2;
	}
	hcu_boot_diag_note("SPU bank head", (unsigned)size, (unsigned)token, 0);
	header_bytes = size < HCU_SPU_HEADER_BYTES ? (uint32_t)size : HCU_SPU_HEADER_BYTES;
	if (!read_exact(token, s_header, header_bytes)) goto fail_read;
	if (hcu_spu_bank_parse(s_header, (uint32_t)size, s_parsed, HCU_SPU_MAX_SAMPLES, &count, &data_off, &data_end) != 0 ||
		data_off > header_bytes) {
		printf("HALO_PS2_LOCAL spu-fail stage=bank-parse size=%lu\n", size);
		hcu_file_bridge_close(token);
		return -3;
	}
	limit_end = HCU_SPU_RAM_BASE + hcu_spu_bank_resident_limit(s_header);
	sha256_init(&sha);
	sha256_update(&sha, s_header, data_off);
	if (hcu_file_bridge_seek(token, (long)data_off, 0) != (long)data_off) goto fail_read;
	remaining = data_end - data_off;
	spu_addr = HCU_SPU_RAM_BASE;
	while (remaining) {
		uint32_t n = remaining < HCU_SPU_STAGE_BYTES ? remaining : HCU_SPU_STAGE_BYTES;
		hcu_boot_diag_note("SPU bank read", data_end - remaining, n, remaining);
		if (!read_exact(token, s_stage, n)) goto fail_read;
		sha256_update(&sha, s_stage, n);
		/* The whole file is read to verify it; only the leading part that fits SPU2 RAM is uploaded now. */
		if (spu_addr < limit_end) {
			uint32_t up = n < limit_end - spu_addr ? n : limit_end - spu_addr;
			if (upload_chunk(s_stage, up, spu_addr) != 0) goto fail_read;
			uploaded += up;
		}
		spu_addr += n;
		remaining -= n;
	}
	hcu_boot_diag_note("SPU bank hash", uploaded, data_end, 0);
	sha256_final(&sha, digest);
	if (!read_exact(token, trailer, 32) || memcmp(digest, trailer, 32) != 0) {
		/* SPU2 RAM holds unverified bytes; never attach, never key on. */
		printf("HALO_PS2_LOCAL spu-fail stage=bank-digest uploaded=%u\n", (unsigned)uploaded);
		hcu_file_bridge_close(token);
		return -4;
	}
	if (s_bank_token >= 0) hcu_file_bridge_close(s_bank_token);
	s_bank_token = token;
	hcu_spu_attach(&s_hw, s_parsed, count);
	hcu_spu_note_uploaded(uploaded);
	printf("HALO_PS2_LOCAL spu-bank-ready samples=%u uploaded=%u spu-end=0x%x\n",
		(unsigned)count, (unsigned)uploaded, (unsigned)spu_addr);
	return 0;
fail_read:
	printf("HALO_PS2_LOCAL spu-fail stage=bank-read\n");
	hcu_file_bridge_close(token);
	return -5;
}

/* The music stream file stays open for the life of the menu: every refill seeks into it. */
static int s_stream_token = -1;

static int stream_read(void *context, uint32_t offset, void *destination, uint32_t bytes)
{
	(void)context;
	if (s_stream_token < 0) return -1;
	if (hcu_file_bridge_seek(s_stream_token, (long)offset, 0) != (long)offset) return -2;
	return read_exact(s_stream_token, destination, bytes) ? 0 : -3;
}

int hcu_spu_stream_open_path(const char *path)
{
	unsigned long size = 0;
	hcu_spu_stream_source source;
	int token, result;
	if (!s_hw_ready) return -1;
	token = hcu_file_bridge_open(path, &size);
	if (token < 0) {
		printf("HALO_PS2_LOCAL spu-stream fail stage=open path=%s\n", path);
		return -2;
	}
	source.read = stream_read; source.context = 0; source.size = (uint32_t)size;
	if (s_stream_token >= 0) hcu_file_bridge_close(s_stream_token);
	s_stream_token = token;
	result = hcu_spu_stream_open(&s_hw, &source);
	if (result != 0) {
		printf("HALO_PS2_LOCAL spu-stream fail stage=parse result=%d size=%lu\n", result, size);
		hcu_file_bridge_close(token);
		s_stream_token = -1;
		return -3;
	}
	hcu_spu_reserve_voices(HCU_STREAM_VOICE_MASK);
	printf("HALO_PS2_LOCAL spu-stream ready pieces=%u size=%lu\n", (unsigned)hcu_spu_stream_piece_count(), size);
	return 0;
}
