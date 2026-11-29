#include "stream/hcu_bitmap_dispatch.h"
#include "render/gs.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static uint8_t package[128 * 1024], source[256 * 1024], staging[64 * 1024];
static uint64_t geometry_memory[8192], upload_memory[8192];
static hcu_bitmap_source_slot slots[32];
static hcu_bitmap_lease leases[32];
static uint16_t readers[TC_MAX_KEYS];
static hcu_bitmap_dispatch_context ctx;
static hcu_asset_profile_view profile;
static hcu_bitmap_binding bindings[2];
static tc_t cache;
static tc_journal_t journal;
static chain_t geometry, upload;
static halo_ps2_bitmap_request_queue queue;
static int completed;

uint32_t bsp_render_kick_seq(void) { return 40; }
int32_t bsp_render_fence_observed(uint32_t seq) { return seq == 41 && completed; }
int32_t bsp_render_source_release(uint32_t kind, uint32_t seq) { return kind == 2 && bsp_render_fence_observed(seq); }
int32_t bsp_render_hud_effect_texture_base_words(uint32_t *base) { *base = 0x10000; return 0; }
int32_t bsp_render_hud_effect_texture_page_count(uint32_t *pages) { *pages = 64; return 0; }

static void group(unsigned first)
{
	unsigned i, v;
	for (i = first; i < first + 4; ++i) {
		halo_ps2_bitmap_request *r = &queue.requests[i];
		memset(r, 0, sizeof(*r)); r->generation = 9001; r->frame_index = 1;
		r->motion_disc_x = 80; r->motion_disc_y = 350; r->motion_disc_radius = 42;
		r->motion_marker = i == first ? 6 : i == first + 1 ? 3 : i == first + 2 ? 4 : 7;
		r->bitmap_tag_index = i == first + 1 ? 1 : 2;
		for (v = 0; v < 4; ++v) {
			r->vertices[v].x = v == 1 || v == 2 ? 122 : 38;
			r->vertices[v].y = v >= 2 ? 392 : 308;
			r->vertices[v].u = v == 1 || v == 2 ? -1.0f : 2.0f;
			r->vertices[v].v = v >= 2 ? 2.0f : -1.0f;
			r->vertices[v].color = 0xFF75BAFF;
		}
	}
}

int main(int argc, char **argv)
{
	FILE *f;
	size_t bytes;
	unsigned i, scratch_count = 0, mode;
	halo_ps2_bitmap_request_reader reader;
	if (argc != 4 || !(f = fopen(argv[1], "rb"))) return 2;
	bytes = fread(package, 1, sizeof(package), f); fclose(f);
	if (hcu_asset_profile_preflight(package, (uint32_t)bytes, 1, &profile) != HCU_ASSET_PROFILE_OK) return 3;
	for (i = 0; i < 2; ++i) {
		hcu_asset_chunk_view chunk;
		bindings[i].bitmap_output_datum = bindings[i].expected_source_datum = i + 1;
		bindings[i].expected_profile_id = 1; bindings[i].cache_key = (uint16_t)(i + 1);
		bindings[i].chunk_id = i + 1;
		if (hcu_asset_profile_lookup(&profile, HCU_ASSET_CHUNK_MEDIA, i + 1, &chunk) != HCU_ASSET_PROFILE_OK) return 4;
		memcpy(bindings[i].expected_chunk_sha256, chunk.sha256, 32);
	}
	tc_init(&cache, 64, 64, TC_MAX_KEYS, 1024 * 1024); tc_begin_frame(&cache, 1);
	chain_init(&geometry, geometry_memory, 4096); chain_init(&upload, upload_memory, 4096);
	ctx.bindings = bindings; ctx.binding_count = 2; ctx.profile = &profile; ctx.expected_generation = 9001;
	ctx.cache = &cache; ctx.journal = &journal; ctx.cache_readers = readers; ctx.cache_reader_count = TC_MAX_KEYS;
	ctx.slots = slots; ctx.slot_count = 32; ctx.source_storage = source; ctx.source_storage_bytes = sizeof(source);
	ctx.staging_buffer = staging; ctx.staging_buffer_bytes = ctx.slot_stride = sizeof(staging);
	ctx.upload_chain = &upload; ctx.geometry_chain = &geometry; ctx.texture_page_base_words = 4096;
	ctx.clut_base_words = 8192; ctx.screen_w = 640; ctx.screen_h = 448;
	ctx.leases = leases; ctx.lease_capacity = 32;
	ctx.flash_frame_base = GS_FRAME(0, 10, GS_PSMCT16S, 0);
	ctx.radar_zbuf_base = GS_ZBUF(140, GS_PSMZ24, 1);
	queue.generation = 9001; queue.frame_index = 1; queue.closed = 1; queue.readers = 1; queue.count = 4;
	group(0);
	mode = (unsigned)strtoul(argv[2], NULL, 0);
	if (mode == 1) queue.requests[2].bitmap_tag_index = 999; /* Failure after a valid upload. */
	if (mode == 2) geometry.cap_qw = 100;
	if (mode == 3) queue.requests[2].motion_marker = 5; /* Missing closing mask. */
	if (mode == 4) { group(4); queue.count = 8; }
	if (mode == 5) { queue.requests[0].motion_marker = 3; queue.count = 1; }
	if (mode == 6) for (i = 0; i < 4; ++i) {
		queue.requests[1].vertices[i].u = i == 1 || i == 2 ? -6.772727f : 7.772727f;
		queue.requests[1].vertices[i].v = i >= 2 ? 7.772727f : -6.772727f;
	}
	if (mode == 7) {
		ctx.lease_capacity = 3;
		queue.requests[4] = queue.requests[1]; queue.requests[4].motion_marker = 0; queue.count = 5;
	}
	memset(&reader, 0, sizeof(reader)); reader.held = 1; reader.queue = &queue;
	reader.requests = queue.requests; reader.count = queue.count; reader.generation = 9001;
	if (hcu_bitmap_dispatch_reader(&reader, &ctx) != HCU_BITMAP_DISPATCH_OK) return 5;
	for (i = 0; i < 32; ++i)
		if (slots[i].valid && slots[i].cache_key == UINT16_MAX) {
			if (slots[i].gs_page_count != 2) return 6;
			scratch_count++;
		}
	if (mode == 0 || mode == 4 || mode == 6 || mode == 7) {
		unsigned expected = mode == 4 ? 2 : 1;
		if (ctx.lease_count != expected * 3 || scratch_count != expected ||
			readers[1] != expected || readers[2] != expected || !geometry.qw || !upload.qw) return 7;
		if (mode == 4 && slots[16].gs_page_first == slots[17].gs_page_first) return 8;
	} else if (geometry.qw || scratch_count || (!ctx.counters.deferred && mode != 5)) return 9;
	if (mode == 1 && (ctx.lease_count != 1 || !readers[1] || !upload.qw)) return 10;
	if (mode == 2 && (upload.qw || ctx.lease_count)) return 11;
	if (hcu_bitmap_dispatch_complete(&ctx) != (ctx.lease_count ? HCU_BITMAP_DISPATCH_E_BUSY : HCU_BITMAP_DISPATCH_OK)) return 12;
	if (!(f = fopen(argv[3], "wb"))) return 13;
	fwrite(geometry_memory, 16, geometry.qw, f); fclose(f);
	completed = 1;
	if (hcu_bitmap_dispatch_complete(&ctx) != HCU_BITMAP_DISPATCH_OK || ctx.lease_count || readers[1] || readers[2]) return 14;
	for (i = 0; i < 32; ++i) if (slots[i].valid) return 15;
	return 0;
}
