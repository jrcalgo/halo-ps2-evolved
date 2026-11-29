#ifndef HCU_BITMAP_RADAR_H
#define HCU_BITMAP_RADAR_H

#include "render/gs.h"
#include "render/chain.h"
#include "stream/hcu_bitmap_quad.h"

/* Retail accumulates radar RGB in a clear 64-square target whose alpha stays
 * zero. These packets use the already reserved HUD effect pages. */
#define HCU_RADAR_SIZE 64u
#define HCU_RADAR_PAGES 2u

/* UV registers are unsigned. Split where the padded texture's constant border
 * begins, rather than wrapping a negative UV or stretching its interior. */
static unsigned hcu_radar_axis(float start, float end, float cuts[4])
{
	unsigned n = 1u, i, j;
	cuts[0] = 0.0f;
	if (end != start) {
		for (i = 0; i < 2u; ++i) {
			float t = ((float)i - start) / (end - start);
			if (t > 0.0f && t < 1.0f) cuts[n++] = t;
		}
	}
	cuts[n++] = 1.0f;
	for (i = 1; i < n; ++i) for (j = i; j && cuts[j] < cuts[j - 1u]; --j) {
		float t = cuts[j]; cuts[j] = cuts[j - 1u]; cuts[j - 1u] = t;
	}
	return n;
}

static float hcu_radar_clamp_uv(float value)
{
	return value < 0.0f ? 0.0f : value > 1.0f ? 1.0f : value;
}

static hcu_bitmap_quad_status hcu_radar_sweep_emit(chain_t *chain, const tex_info *image,
	const hcu_bitmap_quad_state_t *state, const hcu_bitmap_vertex_t v[4])
{
	float xs[4], ys[4];
	unsigned nx = hcu_radar_axis(v[0].u, v[1].u, xs);
	unsigned ny = hcu_radar_axis(v[0].v, v[3].v, ys), x, y, i;
	for (y = 0; y + 1u < ny; ++y) for (x = 0; x + 1u < nx; ++x) {
		hcu_bitmap_vertex_t cell[4];
		for (i = 0; i < 4u; ++i) {
			float tx = xs[x + ((i == 1u || i == 2u) ? 1u : 0u)];
			float ty = ys[y + (i >= 2u ? 1u : 0u)];
			cell[i] = v[i];
			cell[i].x = v[0].x + tx * (v[1].x - v[0].x);
			cell[i].y = v[0].y + ty * (v[3].y - v[0].y);
			cell[i].u = hcu_radar_clamp_uv(v[0].u + tx * (v[1].u - v[0].u));
			cell[i].v = hcu_radar_clamp_uv(v[0].v + ty * (v[3].v - v[0].v));
		}
		{
			hcu_bitmap_quad_status status = hcu_bitmap_quad_emit_validated(chain, image, state, cell);
			if (status != HCU_BITMAP_QUAD_OK) return status;
		}
	}
	return HCU_BITMAP_QUAD_OK;
}

static int hcu_radar_registers(chain_t *chain, const gs_ad *registers, unsigned count)
{
	uint32_t *words;
	uint64_t *q;
	unsigned i;
	if (!chain_has_space(chain, 3u + count)) return 0;
	words = (uint32_t *)chain_cnt(chain, 2u + count, 0);
	if (!words) return 0;
	words[0] = words[1] = VIF_CODE(VIF_NOP, 0, 0);
	words[2] = VIF_CODE(VIF_FLUSHA, 0, 0);
	words[3] = VIF_CODE(VIF_DIRECT, 0, 1u + count);
	q = (uint64_t *)(words + 4);
	q[0] = GIF_TAG(count, 1, 0, 0, GIFX_FLG_PACKED, 1); q[1] = GIF_REGS_AD;
	for (i = 0; i < count; ++i) { q[2u + i * 2u] = registers[i].data; q[3u + i * 2u] = registers[i].addr; }
	return 1;
}

static uint64_t hcu_radar_xyoffset(unsigned width, unsigned height)
{
	return (uint64_t)((2048u * 16u - width * 8u) & 65535u) |
		(uint64_t)((2048u * 16u - height * 8u) & 65535u) << 32;
}

static int hcu_radar_target_begin(chain_t *chain, uint32_t framebuffer_page)
{
	gs_ad ad[11];
	uint32_t origin = 2048u * 16u - 32u * 16u;
	ad[0] = (gs_ad){ GS_FRAME(framebuffer_page, 1, GS_PSMCT32, 0), GS_A_FRAME_1 };
	ad[1] = (gs_ad){ GS_ZBUF(0, GS_PSMZ24, 1), GS_A_ZBUF_1 };
	ad[2] = (gs_ad){ GS_TEST(0, 1, 0, 0, 0, 0, 1, 1), GS_A_TEST_1 };
	ad[3] = (gs_ad){ hcu_radar_xyoffset(64, 64), 0x18u };
	ad[4] = (gs_ad){ (uint64_t)63u << 16 | (uint64_t)63u << 48, 0x40u };
	ad[5] = (gs_ad){ 0, 0x4Au }; /* FBA off, including the clear's alpha. */
	ad[6] = (gs_ad){ GS_PRIM(GSX_PRIM_SPRITE, 0, 0, 0, 0, 0, 1, 0, 0), GS_A_PRIM };
	ad[7] = (gs_ad){ 0, 0x01u }; /* RGBAQ: clear RGB/alpha is zero. */
	ad[8] = (gs_ad){ origin | (uint64_t)origin << 16, 0x05u };
	ad[9] = (gs_ad){ (origin + 64u * 16u) | (uint64_t)(origin + 64u * 16u) << 16, 0x05u };
	ad[10] = (gs_ad){ GS_FRAME(framebuffer_page, 1, GS_PSMCT32, 0xFF000000u), GS_A_FRAME_1 };
	return hcu_radar_registers(chain, ad, 11);
}

static int hcu_radar_target_restore(chain_t *chain, uint64_t frame, uint64_t zbuf,
	unsigned width, unsigned height)
{
	gs_ad ad[12];
	ad[0] = (gs_ad){ 0, GS_A_TEXFLUSH };
	ad[1] = (gs_ad){ frame, GS_A_FRAME_1 };
	ad[2] = (gs_ad){ zbuf, GS_A_ZBUF_1 };
	ad[3] = (gs_ad){ hcu_radar_xyoffset(width, height), 0x18u };
	ad[4] = (gs_ad){ (uint64_t)(width - 1u) << 16 | (uint64_t)(height - 1u) << 48, 0x40u };
	ad[5] = (gs_ad){ GS_TEST(0, 1, 0, 0, 0, 0, 1, 1), GS_A_TEST_1 };
	ad[6] = (gs_ad){ GS_ALPHA(0, 1, 0, 1, 0), GS_A_ALPHA_1 };
	ad[7] = (gs_ad){ 1, 0x4Au }; /* Parent draw target's normal FBA. */
	ad[8] = (gs_ad){ 0x80ull | 0x80ull << 32, GS_A_TEXA };
	ad[9] = (gs_ad){ GS_CLAMP(1, 1, 0, 0, 0, 0), GS_A_CLAMP_1 };
	ad[10] = (gs_ad){ 0, GS_A_TEX0_1 };
	ad[11] = (gs_ad){ GS_TEX1(1, 0, 0, 0, 0, 0, 0), GS_A_TEX1_1 };
	return hcu_radar_registers(chain, ad, 12);
}

#endif
