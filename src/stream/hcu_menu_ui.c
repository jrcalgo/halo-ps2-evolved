#include "stream/hcu_menu_ui.h"

#include <stdlib.h>
#include <string.h>

/* ---------------------------------------------------------------------------------------------------------------- */
/* package reader (host-testable)                                                                                    */
/* ---------------------------------------------------------------------------------------------------------------- */

#define FE_HEADER_BYTES 128u
#define FE_MAGIC "HFE1"

_Static_assert(sizeof(hcu_fe_bitmap) == 8, "bitmap record");
_Static_assert(sizeof(hcu_fe_frame) == 32, "frame record");
_Static_assert(sizeof(hcu_fe_font) == 32, "font record");
_Static_assert(sizeof(hcu_fe_glyph) == 16, "glyph record");
_Static_assert(sizeof(hcu_fe_list) == 8, "list record");
_Static_assert(sizeof(hcu_fe_screen) == 24, "screen record");
_Static_assert(sizeof(hcu_fe_op) == 28, "op record");

static uint32_t fe_u32(const uint8_t *p)
{
	return (uint32_t)p[0] | (uint32_t)p[1] << 8 | (uint32_t)p[2] << 16 | (uint32_t)p[3] << 24;
}

static uint32_t fe_u16(const uint8_t *p)
{
	return (uint32_t)p[0] | (uint32_t)p[1] << 8;
}

static int fe_range(size_t size, uint64_t offset, uint64_t count, uint64_t record)
{
	return offset <= size && count * record <= size - offset;
}

void hcu_menu_ui_close(hcu_menu_ui *ui)
{
	if (!ui) return;
	free(ui->name_off);
	free(ui->string_first);
	free(ui->string_off);
	memset(ui, 0, sizeof(*ui));
}

int hcu_menu_ui_open(hcu_menu_ui *ui, const void *data, size_t size)
{
	const uint8_t *d = (const uint8_t *)data;
	uint32_t counts[7], offsets[8], total, i, string_total = 0;
	if (!ui || !d || size < FE_HEADER_BYTES || (uintptr_t)d % 4u) return -1;
	memset(ui, 0, sizeof(*ui));
	if (memcmp(d, FE_MAGIC, 4u) || fe_u32(d + 4) != 1u) return -1;
	for (i = 0; i < 7u; ++i) counts[i] = fe_u32(d + 8 + 4 * i);
	for (i = 0; i < 8u; ++i) offsets[i] = fe_u32(d + 36 + 4 * i);
	total = fe_u32(d + 68);
	if (total != size) return -1;
	ui->data = d; ui->size = size;
	ui->n_bitmaps = counts[0]; ui->n_frames = counts[1]; ui->n_fonts = counts[2]; ui->n_lists = counts[3];
	ui->n_screens = counts[4]; ui->n_ops = counts[5]; ui->n_names = counts[6];
	if (!fe_range(size, offsets[0], counts[0], 8) || !fe_range(size, offsets[1], counts[1], 32) ||
		!fe_range(size, offsets[2], counts[2], 32) || !fe_range(size, offsets[3], counts[3], 8) ||
		!fe_range(size, offsets[4], counts[4], 24) || !fe_range(size, offsets[5], counts[5], 28) ||
		offsets[6] > size || offsets[7] > size)
		return -1;
	if (offsets[0] % 4u || offsets[1] % 4u || offsets[2] % 4u || offsets[3] % 4u || offsets[4] % 4u ||
		offsets[5] % 4u)
		return -1;
	ui->bitmaps = (const hcu_fe_bitmap *)(d + offsets[0]);
	ui->frames = (const hcu_fe_frame *)(d + offsets[1]);
	ui->fonts = (const hcu_fe_font *)(d + offsets[2]);
	ui->lists = (const hcu_fe_list *)(d + offsets[3]);
	ui->screens = (const hcu_fe_screen *)(d + offsets[4]);
	ui->ops = (const hcu_fe_op *)(d + offsets[5]);
	ui->blob = d + offsets[7];
	ui->name_off = (uint32_t *)malloc(sizeof(uint32_t) * (ui->n_names + 1u));
	ui->string_first = (uint32_t *)malloc(sizeof(uint32_t) * (ui->n_lists + 1u));
	if (!ui->name_off || !ui->string_first) { hcu_menu_ui_close(ui); return -1; }
	{
		uint64_t at = offsets[6];
		for (i = 0; i < ui->n_names; ++i) {
			if (at + 2u > size) { hcu_menu_ui_close(ui); return -1; }
			ui->name_off[i] = (uint32_t)at;
			at += 2u + fe_u16(d + at);
			if (at > size) { hcu_menu_ui_close(ui); return -1; }
		}
	}
	for (i = 0; i < ui->n_lists; ++i) {
		ui->string_first[i] = string_total;
		string_total += ui->lists[i].count;
	}
	ui->string_off = (uint32_t *)malloc(sizeof(uint32_t) * (string_total + 1u));
	if (!ui->string_off) { hcu_menu_ui_close(ui); return -1; }
	{
		uint32_t n = 0;
		for (i = 0; i < ui->n_lists; ++i) {
			uint64_t at = (uint64_t)offsets[7] + ui->lists[i].first_string_off;
			unsigned k;
			for (k = 0; k < ui->lists[i].count; ++k) {
				if (at + 2u > size) { hcu_menu_ui_close(ui); return -1; }
				ui->string_off[n++] = (uint32_t)at;
				at += 2u + fe_u16(d + at);
				if (at > size) { hcu_menu_ui_close(ui); return -1; }
			}
		}
	}
	/* every frame, font and screen set must lie inside the blob */
	{
		uint64_t blob_bytes = size - offsets[7];
		for (i = 0; i < ui->n_frames; ++i) {
			const hcu_fe_frame *f = &ui->frames[i];
			if (f->flags & HCU_FE_FRAME_SOLID) {
				if ((uint64_t)f->clut_off + 4u > blob_bytes) { hcu_menu_ui_close(ui); return -1; }
			} else if (f->flags & HCU_FE_FRAME_GRADIENT) {
				if ((uint64_t)f->pix_off + 4u > blob_bytes) { hcu_menu_ui_close(ui); return -1; }
			} else if ((uint64_t)f->pix_off + (uint64_t)f->sw * f->sh > blob_bytes ||
				(uint64_t)f->clut_off + 1024u > blob_bytes) {
				hcu_menu_ui_close(ui); return -1;
			}
		}
		for (i = 0; i < ui->n_fonts; ++i) {
			const hcu_fe_font *f = &ui->fonts[i];
			if ((uint64_t)f->glyph_off + (uint64_t)f->glyph_count * 16u > blob_bytes ||
				(uint64_t)f->atlas_off + (uint64_t)f->atlas_w * f->atlas_h > blob_bytes) {
				hcu_menu_ui_close(ui); return -1;
			}
		}
		for (i = 0; i < ui->n_screens; ++i) {
			const hcu_fe_screen *s = &ui->screens[i];
			if ((uint64_t)s->first_op + s->op_count > ui->n_ops ||
				(uint64_t)s->set_off + (uint64_t)s->set_count * 2u > blob_bytes) {
				hcu_menu_ui_close(ui); return -1;
			}
		}
		for (i = 0; i < ui->n_ops; ++i) {
			const hcu_fe_op *op = &ui->ops[i];
			if (op->kind == HCU_FE_OP_TEXT) {
				if (op->font != HCU_FE_NONE && op->font >= ui->n_fonts) { hcu_menu_ui_close(ui); return -1; }
				if (op->a != HCU_FE_NONE && (op->a >= ui->n_lists ||
					(op->b != HCU_FE_NONE && op->b >= ui->lists[op->a].count))) { hcu_menu_ui_close(ui); return -1; }
			} else if (op->a >= ui->n_bitmaps ||
				op->b >= (ui->bitmaps[op->a].frame_count ? ui->bitmaps[op->a].frame_count : 1u)) {
				hcu_menu_ui_close(ui); return -1;
			}
		}
		for (i = 0; i < ui->n_bitmaps; ++i)
			if ((uint64_t)ui->bitmaps[i].first_frame + ui->bitmaps[i].frame_count > ui->n_frames) {
				hcu_menu_ui_close(ui); return -1;
			}
	}
	return 0;
}

const char *hcu_menu_ui_name(const hcu_menu_ui *ui, unsigned name, unsigned *length)
{
	if (!ui || name >= ui->n_names) return NULL;
	if (length) *length = fe_u16(ui->data + ui->name_off[name]);
	return (const char *)ui->data + ui->name_off[name] + 2u;
}

const char *hcu_menu_ui_string(const hcu_menu_ui *ui, unsigned list, unsigned index, unsigned *length)
{
	uint32_t at;
	if (!ui || list >= ui->n_lists || index >= ui->lists[list].count) return NULL;
	at = ui->string_off[ui->string_first[list] + index];
	if (length) *length = fe_u16(ui->data + at);
	return (const char *)ui->data + at + 2u;
}

int hcu_menu_ui_name_is(const hcu_menu_ui *ui, unsigned name, const char *text)
{
	unsigned length = 0;
	const char *n = hcu_menu_ui_name(ui, name, &length);
	return n && strlen(text) == length && !memcmp(n, text, length);
}

int hcu_menu_ui_find_name(const hcu_menu_ui *ui, const char *name)
{
	unsigned i;
	if (!ui || !name) return -1;
	for (i = 0; i < ui->n_names; ++i)
		if (hcu_menu_ui_name_is(ui, i, name)) return (int)i;
	return -1;
}

int hcu_menu_ui_find_list(const hcu_menu_ui *ui, const char *name)
{
	unsigned i;
	if (!ui || !name) return -1;
	for (i = 0; i < ui->n_lists; ++i)
		if (hcu_menu_ui_name_is(ui, ui->lists[i].name, name)) return (int)i;
	return -1;
}

int hcu_menu_ui_find_bitmap(const hcu_menu_ui *ui, const char *name)
{
	unsigned i;
	if (!ui || !name) return -1;
	for (i = 0; i < ui->n_bitmaps; ++i)
		if (hcu_menu_ui_name_is(ui, ui->bitmaps[i].name, name)) return (int)i;
	return -1;
}

const hcu_fe_screen *hcu_menu_ui_screen(const hcu_menu_ui *ui, unsigned screen)
{
	unsigned i;
	if (!ui) return NULL;
	if (screen < ui->n_screens && ui->screens[screen].id == screen) return &ui->screens[screen];
	for (i = 0; i < ui->n_screens; ++i)
		if (ui->screens[i].id == screen) return &ui->screens[i];
	return NULL;
}

const hcu_fe_op *hcu_menu_ui_screen_ops(const hcu_menu_ui *ui, unsigned screen, unsigned *count)
{
	const hcu_fe_screen *s = hcu_menu_ui_screen(ui, screen);
	if (!s) return NULL;
	if (count) *count = s->op_count;
	return ui->ops + s->first_op;
}

const uint16_t *hcu_menu_ui_screen_set(const hcu_menu_ui *ui, unsigned screen, unsigned *count)
{
	const hcu_fe_screen *s = hcu_menu_ui_screen(ui, screen);
	if (!s) return NULL;
	if (count) *count = s->set_count;
	return (const uint16_t *)(ui->blob + s->set_off);
}

/* ---- VRAM plan ---- */

int hcu_menu_ui_plan_init(hcu_menu_ui_plan *plan, const hcu_menu_ui *ui, unsigned pool_pages, unsigned clut_slots)
{
	if (!plan || !ui) return -1;
	memset(plan, 0, sizeof(*plan));
	plan->page = (uint16_t *)malloc(sizeof(uint16_t) * (ui->n_frames + 1u));
	plan->clut = (uint16_t *)malloc(sizeof(uint16_t) * (ui->n_frames + 1u));
	if (!plan->page || !plan->clut) { hcu_menu_ui_plan_free(plan); return -1; }
	plan->pool_pages = pool_pages;
	plan->clut_slots = clut_slots;
	plan->screen = HCU_MENU_SCREEN_COUNT;
	return 0;
}

void hcu_menu_ui_plan_free(hcu_menu_ui_plan *plan)
{
	if (!plan) return;
	free(plan->page);
	free(plan->clut);
	memset(plan, 0, sizeof(*plan));
}

static int fe_frame_has_pixels(const hcu_fe_frame *f)
{
	return !(f->flags & (HCU_FE_FRAME_SOLID | HCU_FE_FRAME_GRADIENT));
}

int hcu_menu_ui_plan_screen(hcu_menu_ui_plan *plan, const hcu_menu_ui *ui, unsigned screen)
{
	unsigned count = 0, i, op_count = 0;
	const uint16_t *set = hcu_menu_ui_screen_set(ui, screen, &count);
	const hcu_fe_op *ops = hcu_menu_ui_screen_ops(ui, screen, &op_count);
	unsigned pages = 0, cluts = 0;
	if (!plan || !set || !ops) return -1;
	for (i = 0; i < ui->n_frames; ++i) plan->page[i] = plan->clut[i] = HCU_FE_NONE;
	plan->stream_count = 0;
	for (i = 0; i < count; ++i) {
		const hcu_fe_frame *f;
		if (set[i] >= ui->n_frames) return -1;
		f = &ui->frames[set[i]];
		if (!fe_frame_has_pixels(f) || plan->page[set[i]] != HCU_FE_NONE) continue;
		if (pages + f->pages > plan->pool_pages || cluts + 1u > plan->clut_slots) return -1;
		plan->page[set[i]] = (uint16_t)pages;
		plan->clut[set[i]] = (uint16_t)cluts;
		pages += f->pages; cluts += 1u;
	}
	for (i = 0; i < op_count; ++i) {
		unsigned b, k, max_pages = 0, s;
		if (ops[i].kind == HCU_FE_OP_TEXT || ops[i].a >= ui->n_bitmaps) continue;
		b = ops[i].a;
		if (!(ui->bitmaps[b].flags & HCU_FE_BITMAP_STREAMED) || ui->bitmaps[b].frame_count < 2u) continue;
		for (s = 0; s < plan->stream_count; ++s) if (plan->stream[s].bitmap == b) break;
		if (s < plan->stream_count) continue;
		if (plan->stream_count >= HCU_FE_MAX_STREAMED) return -1;
		for (k = 0; k < ui->bitmaps[b].frame_count; ++k) {
			const hcu_fe_frame *f = &ui->frames[ui->bitmaps[b].first_frame + k];
			if (fe_frame_has_pixels(f) && f->pages > max_pages) max_pages = f->pages;
		}
		if (!max_pages) continue;
		if (pages + max_pages * HCU_FE_STREAM_SLOTS > plan->pool_pages ||
			cluts + HCU_FE_STREAM_SLOTS > plan->clut_slots) return -1;
		plan->stream[s].bitmap = (uint16_t)b;
		plan->stream[s].pages = (uint16_t)max_pages;
		for (k = 0; k < HCU_FE_STREAM_SLOTS; ++k) {
			plan->stream[s].page[k] = (uint16_t)pages;
			plan->stream[s].clut[k] = (uint16_t)cluts;
			plan->stream[s].frame[k] = HCU_FE_NONE;
			plan->stream[s].age[k] = 0;
			pages += max_pages; cluts += 1u;
		}
		++plan->stream_count;
	}
	plan->pages_used = pages;
	plan->clut_used = cluts;
	plan->screen = screen;
	return 0;
}

int hcu_menu_ui_plan_stream_slot(hcu_menu_ui_plan *plan, const hcu_menu_ui *ui, unsigned frame, unsigned *stream,
	unsigned *slot)
{
	unsigned s, k, bitmap = ui->n_bitmaps, oldest = 0;
	if (!plan || frame >= ui->n_frames) return -1;
	for (s = 0; s < ui->n_bitmaps; ++s)
		if (frame >= ui->bitmaps[s].first_frame && frame < ui->bitmaps[s].first_frame + ui->bitmaps[s].frame_count) {
			bitmap = s; break;
		}
	if (bitmap >= ui->n_bitmaps) return -1;
	for (s = 0; s < plan->stream_count; ++s) if (plan->stream[s].bitmap == bitmap) break;
	if (s >= plan->stream_count) return -1;
	if (ui->frames[frame].pages > plan->stream[s].pages) return -1;
	for (k = 0; k < HCU_FE_STREAM_SLOTS; ++k)
		if (plan->stream[s].frame[k] == frame) {
			plan->stream[s].age[k] = 0;
			if (stream) *stream = s;
			if (slot) *slot = k;
			for (k = 0; k < HCU_FE_STREAM_SLOTS; ++k) if (plan->stream[s].frame[k] != frame && plan->stream[s].age[k] < 255)
				++plan->stream[s].age[k];
			return 1;
		}
	for (k = 0; k < HCU_FE_STREAM_SLOTS; ++k) {
		if (plan->stream[s].frame[k] == HCU_FE_NONE) { oldest = k; break; }
		if (plan->stream[s].age[k] >= plan->stream[s].age[oldest]) oldest = k;
	}
	for (k = 0; k < HCU_FE_STREAM_SLOTS; ++k) if (plan->stream[s].age[k] < 255) ++plan->stream[s].age[k];
	plan->stream[s].frame[oldest] = (uint16_t)frame;
	plan->stream[s].age[oldest] = 0;
	if (stream) *stream = s;
	if (slot) *slot = oldest;
	return 0;
}

/* ---- text ---- */

const hcu_fe_glyph *hcu_menu_ui_glyph(const hcu_menu_ui *ui, unsigned font, unsigned code)
{
	const hcu_fe_glyph *g;
	unsigned lo = 0, hi;
	if (!ui || font >= ui->n_fonts) return NULL;
	g = (const hcu_fe_glyph *)(ui->blob + ui->fonts[font].glyph_off);
	hi = ui->fonts[font].glyph_count;
	while (lo < hi) {
		unsigned mid = (lo + hi) / 2u;
		if (g[mid].code == code) return &g[mid];
		if (g[mid].code < code) lo = mid + 1u; else hi = mid;
	}
	return NULL;
}

unsigned hcu_menu_ui_text_width(const hcu_menu_ui *ui, unsigned font, const char *text, unsigned length)
{
	unsigned i, width = 0;
	for (i = 0; i < length && text[i] != '\n'; ++i) {
		const hcu_fe_glyph *g;
		if (text[i] == '\r') continue;
		g = hcu_menu_ui_glyph(ui, font, (unsigned char)text[i]);
		if (g && g->advance > 0) width += (unsigned)g->advance;
	}
	return width;
}

/* ---------------------------------------------------------------------------------------------------------------- */
/* GS upload and drawing (EE)                                                                                        */
/* ---------------------------------------------------------------------------------------------------------------- */
#ifdef _EE

#include <dma.h>
#include <draw.h>
#include <gs_psm.h>
#include <kernel.h>
#include <tamtypes.h>

#include "render/chain.h"
#include "render/gs.h"
#include "render/upload.h"

#define UI_PAGE_WORDS 2048u
#define UI_PRIM_TRISTRIP 4
#define UI_X16(x) (((int)(x) * 64) / 5)      /* canvas -> 1/16 screen pixel: 512/640 * 16 */
#define UI_Y16(y) (((int)(y) * 224) / 15)    /* 448/480 * 16 */

static uint64_t ui_xy16(int x16, int y16)
{
	return (uint64_t)(uint32_t)((2048 - VIDEO_WIDTH / 2) * 16 + x16) |
		(uint64_t)(uint32_t)((2048 - VIDEO_HEIGHT / 2) * 16 + y16) << 32;
}

static void ui_flat_state(packet2_t *packet, const video_t *video)
{
	packet2_add_u64(packet, GIF_TAG(3, 0, 0, 0, GIFX_FLG_PACKED, 1)); packet2_add_u64(packet, GIF_REGS_AD);
	packet2_add_u64(packet, GS_ALPHA(0, 1, 0, 1, 0)); packet2_add_u64(packet, GS_A_ALPHA_1);
	packet2_add_u64(packet, GS_ZBUF(video->z.address / UI_PAGE_WORDS, GS_PSMZ24, 1)); packet2_add_u64(packet, GS_A_ZBUF_1);
	packet2_add_u64(packet, GS_TEST(0, 1, 0, 0, 0, 0, 1, 1)); packet2_add_u64(packet, GS_A_TEST_1);
}

static unsigned ui_log2(unsigned v)
{
	unsigned n = 0;
	while ((1u << n) < v) ++n;
	return n;
}

static unsigned ui_gs_alpha(unsigned a8) { return (a8 * 128u + 127u) / 255u; }
static unsigned ui_gs_color(unsigned c8) { return (c8 * 128u + 127u) / 255u; }

static void ui_texture_state(packet2_t *packet, const video_t *video, unsigned page, unsigned sw, unsigned sh,
	unsigned clut_words)
{
	uint32_t base = video->tex_base + page * UI_PAGE_WORDS;
	uint32_t clut = video->tex_base + clut_words;
	packet2_add_u64(packet, GIF_TAG(6, 0, 0, 0, GIFX_FLG_PACKED, 1)); packet2_add_u64(packet, GIF_REGS_AD);
	packet2_add_u64(packet, GS_TEX0(base / 64u, sw / 64u, GS_PSMT8, ui_log2(sw), ui_log2(sh), 1, 0,
		clut / 64u, GS_PSMCT32, 0, 0, 1)); packet2_add_u64(packet, GS_A_TEX0_1);
	packet2_add_u64(packet, GS_TEX1(1, 0, 1, 1, 0, 0, 0)); packet2_add_u64(packet, GS_A_TEX1_1);
	packet2_add_u64(packet, GS_CLAMP(1, 1, 0, 0, 0, 0)); packet2_add_u64(packet, GS_A_CLAMP_1);
	packet2_add_u64(packet, GS_ALPHA(0, 1, 0, 1, 0)); packet2_add_u64(packet, GS_A_ALPHA_1);
	packet2_add_u64(packet, GS_TEST(0, 1, 0, 0, 0, 0, 1, 1)); packet2_add_u64(packet, GS_A_TEST_1);
	packet2_add_u64(packet, 0); packet2_add_u64(packet, GS_A_TEXFLUSH);
}

/* RGBAQ, UV, XYZ2 for one textured sprite corner. u16 and v16 are texel coordinates in 1/16. */
static void ui_tex_vertex(packet2_t *packet, int x16, int y16, int u16, int v16, unsigned r, unsigned g, unsigned b,
	unsigned a)
{
	packet2_add_u64(packet, (uint64_t)r | (uint64_t)g << 32); packet2_add_u64(packet, (uint64_t)b | (uint64_t)a << 32);
	packet2_add_u64(packet, (uint64_t)(uint32_t)u16 | (uint64_t)(uint32_t)v16 << 32); packet2_add_u64(packet, 0);
	packet2_add_u64(packet, ui_xy16(x16, y16)); packet2_add_u64(packet, 0x00ffffffu);
}

static void ui_flat_vertex(packet2_t *packet, int x16, int y16, unsigned r, unsigned g, unsigned b, unsigned a)
{
	packet2_add_u64(packet, (uint64_t)r | (uint64_t)g << 32); packet2_add_u64(packet, (uint64_t)b | (uint64_t)a << 32);
	packet2_add_u64(packet, ui_xy16(x16, y16)); packet2_add_u64(packet, 0x00ffffffu);
}

void hcu_menu_ui_draw_rect(packet2_t *packet, const video_t *video, int x0, int y0, int x1, int y1, uint32_t argb)
{
	unsigned a = ui_gs_alpha(argb >> 24);
	if (x1 <= x0 || y1 <= y0 || !a) return;
	ui_flat_state(packet, video);
	packet2_add_u64(packet, GIF_TAG(2, 0, 1, GS_PRIM(GSX_PRIM_SPRITE, 0, 0, 0, a < 0x80u, 0, 1, 0, 0),
		GIFX_FLG_PACKED, 2));
	packet2_add_u64(packet, 0x51);
	ui_flat_vertex(packet, UI_X16(x0), UI_Y16(y0), ui_gs_color((argb >> 16) & 255u), ui_gs_color((argb >> 8) & 255u),
		ui_gs_color(argb & 255u), a);
	ui_flat_vertex(packet, UI_X16(x1), UI_Y16(y1), ui_gs_color((argb >> 16) & 255u), ui_gs_color((argb >> 8) & 255u),
		ui_gs_color(argb & 255u), a);
}

/* ---- uploads ---- */

static uint32_t s_alpha_clut[256];

static void ui_build_alpha_clut(void)
{
	unsigned i;
	for (i = 0; i < 256u; ++i) {
		/* CSM1 swaps the second and third group of eight entries in every 32 (tools/build_hcu_menu_assets.py). */
		unsigned slot = (i & 0xE7u) | ((i & 0x08u) << 1) | ((i & 0x10u) >> 1);
		s_alpha_clut[slot] = 0x00808080u | (ui_gs_alpha(i) << 24);
	}
}

static int ui_run_chain(chain_t *chain, void *dma_storage)
{
	chain_end(chain, 0);
	SyncDCache(dma_storage, (uint8_t *)dma_storage + chain_qwords(chain) * 16u);
	dma_channel_send_chain(DMA_CHANNEL_GIF, dma_storage, 0, 0, 0);
	dma_wait_fast();
	return chain->overflow ? -1 : 0;
}

static uint32_t ui_chain_capacity(size_t dma_bytes)
{
	size_t qw = dma_bytes / 16u;
	return qw > 8192u ? 8192u : (uint32_t)qw;
}

int hcu_menu_ui_upload_fonts(const hcu_menu_ui *ui, const hcu_menu_ui_vram *vram, const video_t *video,
	void *dma_storage, size_t dma_bytes)
{
	chain_t chain;
	unsigned i, page = vram->font_page;
	ui_build_alpha_clut();
	SyncDCache(s_alpha_clut, (uint8_t *)s_alpha_clut + sizeof(s_alpha_clut));
	chain_init(&chain, dma_storage, ui_chain_capacity(dma_bytes));
	for (i = 0; i < ui->n_fonts; ++i) {
		const hcu_fe_font *f = &ui->fonts[i];
		unsigned pages = (f->atlas_w / 128u) * ((f->atlas_h + 63u) / 64u);
		const uint8_t *atlas = ui->blob + f->atlas_off;
		if (page + pages > vram->font_page + vram->font_pages) return -1;
		SyncDCache((void *)atlas, (uint8_t *)atlas + (size_t)f->atlas_w * f->atlas_h);
		if (gs_upload(&chain, atlas, (uint32_t)f->atlas_w * f->atlas_h,
			(video->tex_base + page * UI_PAGE_WORDS) / 64u, f->atlas_w / 64u, GS_PSMT8, f->atlas_w, f->atlas_h))
			return -1;
		page += pages;
	}
	if (gs_upload(&chain, s_alpha_clut, 1024u, (video->tex_base + vram->font_clut_page * UI_PAGE_WORDS) / 64u, 1u,
		GS_PSMCT32, 16u, 16u)) return -1;
	return ui_run_chain(&chain, dma_storage);
}

static unsigned ui_font_page(const hcu_menu_ui *ui, const hcu_menu_ui_vram *vram, unsigned font)
{
	unsigned i, page = vram->font_page;
	for (i = 0; i < font && i < ui->n_fonts; ++i)
		page += (ui->fonts[i].atlas_w / 128u) * ((ui->fonts[i].atlas_h + 63u) / 64u);
	return page;
}

static int ui_upload_frame(const hcu_menu_ui *ui, chain_t *chain, const video_t *video, const hcu_menu_ui_vram *vram,
	unsigned frame, unsigned pool_page, unsigned clut_slot)
{
	const hcu_fe_frame *f = &ui->frames[frame];
	const uint8_t *pixels = ui->blob + f->pix_off, *palette = ui->blob + f->clut_off;
	uint32_t clut_words = (vram->clut_page * UI_PAGE_WORDS) + clut_slot * 256u;
	SyncDCache((void *)pixels, (uint8_t *)pixels + (size_t)f->sw * f->sh);
	SyncDCache((void *)palette, (uint8_t *)palette + 1024u);
	if (gs_upload(chain, pixels, (uint32_t)f->sw * f->sh,
		(video->tex_base + (vram->pool_page + pool_page) * UI_PAGE_WORDS) / 64u, f->sw / 64u, GS_PSMT8, f->sw, f->sh))
		return -1;
	return gs_upload(chain, palette, 1024u, (video->tex_base + clut_words) / 64u, 1u, GS_PSMCT32, 16u, 16u);
}

int hcu_menu_ui_enter(const hcu_menu_ui *ui, hcu_menu_ui_plan *plan, const hcu_menu_ui_vram *vram,
	const video_t *video, void *dma_storage, size_t dma_bytes, unsigned screen)
{
	chain_t chain;
	unsigned i;
	if (hcu_menu_ui_plan_screen(plan, ui, screen)) return -1;
	chain_init(&chain, dma_storage, ui_chain_capacity(dma_bytes));
	for (i = 0; i < ui->n_frames; ++i) {
		if (plan->page[i] == HCU_FE_NONE) continue;
		/* each frame is two uploads of a few tags; flush the chain before it can fill */
		if (!chain_has_space(&chain, 128u)) {
			if (ui_run_chain(&chain, dma_storage)) return -1;
			chain_init(&chain, dma_storage, ui_chain_capacity(dma_bytes));
		}
		if (ui_upload_frame(ui, &chain, video, vram, i, plan->page[i], plan->clut[i])) return -1;
	}
	return ui_run_chain(&chain, dma_storage);
}

int hcu_menu_ui_prefetch(const hcu_menu_ui *ui, hcu_menu_ui_plan *plan, const hcu_menu_ui_vram *vram,
	const video_t *video, void *dma_storage, size_t dma_bytes, unsigned frame)
{
	chain_t chain;
	unsigned stream, slot;
	int r;
	if (frame >= ui->n_frames) return -1;
	if (plan->page[frame] != HCU_FE_NONE) return 0;
	r = hcu_menu_ui_plan_stream_slot(plan, ui, frame, &stream, &slot);
	if (r < 0) return -1;
	if (r > 0) return 0;
	chain_init(&chain, dma_storage, ui_chain_capacity(dma_bytes));
	if (ui_upload_frame(ui, &chain, video, vram, frame, plan->stream[stream].page[slot], plan->stream[stream].clut[slot]))
		return -1;
	return ui_run_chain(&chain, dma_storage);
}

/* ---- drawing ---- */

static int ui_frame_location(const hcu_menu_ui_plan *plan, unsigned frame, unsigned *page, unsigned *clut)
{
	unsigned s, k;
	if (plan->page[frame] != HCU_FE_NONE) {
		*page = plan->page[frame]; *clut = plan->clut[frame];
		return 1;
	}
	for (s = 0; s < plan->stream_count; ++s)
		for (k = 0; k < HCU_FE_STREAM_SLOTS; ++k)
			if (plan->stream[s].frame[k] == frame) {
				*page = plan->stream[s].page[k]; *clut = plan->stream[s].clut[k];
				return 1;
			}
	return 0;
}

static void ui_draw_gradient(const hcu_menu_ui *ui, const hcu_fe_frame *f, packet2_t *packet, const video_t *video,
	int x0, int y0, int x1, int y1)
{
	const uint8_t *p = ui->blob + f->pix_off;
	unsigned count = fe_u16(p), i;
	if (count < 2u) return;
	ui_flat_state(packet, video);
	for (i = 0; i + 1u < count; ++i) {
		const uint8_t *ka = p + 4u + 8u * i, *kb = ka + 8u;
		int ya = y0 + (int)fe_u16(ka), yb = y0 + (int)fe_u16(kb);
		if (yb <= ya || ya >= y1) continue;
		if (yb > y1) yb = y1;
		packet2_add_u64(packet, GIF_TAG(4, 0, 1, GS_PRIM(UI_PRIM_TRISTRIP, 1, 0, 0, 1, 0, 1, 0, 0), GIFX_FLG_PACKED, 2));
		packet2_add_u64(packet, 0x51);
		ui_flat_vertex(packet, UI_X16(x0), UI_Y16(ya), ui_gs_color(ka[4]), ui_gs_color(ka[5]), ui_gs_color(ka[6]), ui_gs_alpha(ka[7]));
		ui_flat_vertex(packet, UI_X16(x1), UI_Y16(ya), ui_gs_color(ka[4]), ui_gs_color(ka[5]), ui_gs_color(ka[6]), ui_gs_alpha(ka[7]));
		ui_flat_vertex(packet, UI_X16(x0), UI_Y16(yb), ui_gs_color(kb[4]), ui_gs_color(kb[5]), ui_gs_color(kb[6]), ui_gs_alpha(kb[7]));
		ui_flat_vertex(packet, UI_X16(x1), UI_Y16(yb), ui_gs_color(kb[4]), ui_gs_color(kb[5]), ui_gs_color(kb[6]), ui_gs_alpha(kb[7]));
	}
}

/* Draws `frame` tiled (period w x h) over the rectangle; each tile shows the stored crop stretched over cw x ch. */
static void ui_draw_frame_tiled(const hcu_menu_ui *ui, const hcu_menu_ui_plan *plan, const hcu_menu_ui_vram *vram,
	packet2_t *packet, const video_t *video, unsigned frame, int x0, int y0, int x1, int y1, int tile_w, int tile_h,
	unsigned tint)
{
	const hcu_fe_frame *f = &ui->frames[frame];
	unsigned page, clut;
	int tx, ty, tiles = 0;
	if (x1 <= x0 || y1 <= y0 || tile_w <= 0 || tile_h <= 0) return;
	if (f->flags & HCU_FE_FRAME_GRADIENT) { ui_draw_gradient(ui, f, packet, video, x0, y0, x1, y1); return; }
	if (f->flags & HCU_FE_FRAME_SOLID) {
		const uint8_t *c = ui->blob + f->clut_off;
		hcu_menu_ui_draw_rect(packet, video, x0, y0, x1, y1, (uint32_t)c[3] << 24 | (uint32_t)c[0] << 16 | (uint32_t)c[1] << 8 | c[2]);
		return;
	}
	if (!f->cw || !f->ch || !f->tw || !f->th) return;
	if (!ui_frame_location(plan, frame, &page, &clut)) return;
	ui_texture_state(packet, video, vram->pool_page + page, f->sw, f->sh, vram->clut_page * UI_PAGE_WORDS + clut * 256u);
	for (ty = y0; ty < y1 && tiles < 64; ty += tile_h) {
		for (tx = x0; tx < x1 && tiles < 64; tx += tile_w, ++tiles) {
			/* the visible part of the tile: the stored crop, clipped to the tile and the rectangle */
			int sx0 = tx + f->cx, sy0 = ty + f->cy, sx1 = sx0 + f->cw, sy1 = sy0 + f->ch;
			int cx0 = sx0, cy0 = sy0, cx1 = sx1, cy1 = sy1;
			int u0, v0, u1, v1;
			int clip_x1 = tx + tile_w < x1 ? tx + tile_w : x1, clip_y1 = ty + tile_h < y1 ? ty + tile_h : y1;
			if (cx1 > clip_x1) cx1 = clip_x1;
			if (cy1 > clip_y1) cy1 = clip_y1;
			if (cx0 < tx) cx0 = tx;
			if (cy0 < ty) cy0 = ty;
			if (cx1 <= cx0 || cy1 <= cy0) continue;
			u0 = ((cx0 - sx0) * (int)f->tw * 16) / (int)f->cw;
			v0 = ((cy0 - sy0) * (int)f->th * 16) / (int)f->ch;
			u1 = ((cx1 - sx0) * (int)f->tw * 16) / (int)f->cw;
			v1 = ((cy1 - sy0) * (int)f->th * 16) / (int)f->ch;
			packet2_add_u64(packet, GIF_TAG(2, 0, 1, GS_PRIM(GSX_PRIM_SPRITE, 0, 1, 0, 1, 0, 1, 0, 0), GIFX_FLG_PACKED, 3));
			packet2_add_u64(packet, 0x531);
			ui_tex_vertex(packet, UI_X16(cx0), UI_Y16(cy0), u0, v0, tint, tint, tint, 0x80);
			ui_tex_vertex(packet, UI_X16(cx1), UI_Y16(cy1), u1, v1, tint, tint, tint, 0x80);
		}
	}
}

void hcu_menu_ui_draw_frame(const hcu_menu_ui *ui, const hcu_menu_ui_plan *plan, const hcu_menu_ui_vram *vram,
	packet2_t *packet, const video_t *video, unsigned frame, int x0, int y0, int x1, int y1)
{
	if (frame >= ui->n_frames) return;
	ui_draw_frame_tiled(ui, plan, vram, packet, video, frame, x0, y0, x1, y1, x1 - x0, y1 - y0, 0x80);
}

void hcu_menu_ui_draw_text(const hcu_menu_ui *ui, const hcu_menu_ui_vram *vram, packet2_t *packet,
	const video_t *video, unsigned font, const char *text, unsigned length, int x0, int y0, int x1, int y1,
	unsigned just, uint32_t argb)
{
	const hcu_fe_font *fn;
	unsigned a = ui_gs_alpha(argb >> 24), r = ui_gs_color((argb >> 16) & 255u), g = ui_gs_color((argb >> 8) & 255u),
		b = ui_gs_color(argb & 255u);
	unsigned pass, line, i, glyphs = 0;
	int pitch;
	(void)y1;
	if (!ui || font >= ui->n_fonts || !text || !a) return;
	fn = &ui->fonts[font];
	pitch = (int)fn->ascent + (int)fn->descent + (int)fn->leading;
	for (pass = 0; pass < 2u; ++pass) {
		int cursor_y = y0 + (int)fn->ascent;
		i = 0; line = 0;
		while (i < length) {
			unsigned end = i, width;
			int cursor;
			while (end < length && text[end] != '\n') ++end;
			width = hcu_menu_ui_text_width(ui, font, text + i, end - i);
			cursor = x0;
			if (just == HCU_FE_JUST_RIGHT) cursor = x1 - (int)width;
			else if (just == HCU_FE_JUST_CENTER) cursor = x0 + ((x1 - x0) - (int)width) / 2;
			for (; i < end; ++i) {
				const hcu_fe_glyph *gl;
				if (text[i] == '\r') continue;
				gl = hcu_menu_ui_glyph(ui, font, (unsigned char)text[i]);
				if (!gl) continue;
				if (gl->w && gl->h) {
					if (pass == 0) ++glyphs;
					else {
						int gx = cursor - gl->origin_x, gy = cursor_y - gl->origin_y;
						ui_tex_vertex(packet, UI_X16(gx), UI_Y16(gy), gl->x * 16, gl->y * 16, r, g, b, a);
						ui_tex_vertex(packet, UI_X16(gx + gl->w), UI_Y16(gy + gl->h), (gl->x + gl->w) * 16,
							(gl->y + gl->h) * 16, r, g, b, a);
					}
				}
				cursor += gl->advance > 0 ? gl->advance : 0;
			}
			i = end < length ? end + 1u : end;
			cursor_y += pitch; ++line;
		}
		if (pass == 0) {
			if (!glyphs) return;
			ui_texture_state(packet, video, ui_font_page(ui, vram, font), fn->atlas_w, fn->atlas_h,
				vram->font_clut_page * UI_PAGE_WORDS);
			packet2_add_u64(packet, GIF_TAG(glyphs * 2u, 0, 1, GS_PRIM(GSX_PRIM_SPRITE, 0, 1, 0, 1, 0, 1, 0, 0),
				GIFX_FLG_PACKED, 3));
			packet2_add_u64(packet, 0x531);
		}
	}
}

void hcu_menu_ui_draw(const hcu_menu_ui *ui, const hcu_menu_ui_plan *plan, const hcu_menu_ui_vram *vram,
	packet2_t *packet, const video_t *video, const hcu_menu_ui_view *view)
{
	unsigned count = 0, i;
	const hcu_fe_op *ops = hcu_menu_ui_screen_ops(ui, plan->screen, &count);
	if (!ops) return;
	for (i = 0; i < count; ++i) {
		const hcu_fe_op *op = &ops[i];
		hcu_menu_ui_override o;
		int x0 = op->x0, y0 = op->y0, x1 = op->x1, y1 = op->y1;
		int focused = view && op->item >= 0 && op->item == view->focus;
		memset(&o, 0, sizeof(o));
		o.frame = -1;
		if (view && view->hook && view->hook(view->user, op, &o)) {
			if (o.hide) continue;
			if (o.has_bounds) { x0 = o.x0; y0 = o.y0; x1 = o.x1; y1 = o.y1; }
			x0 += o.dx; x1 += o.dx; y0 += o.dy; y1 += o.dy;
		}
		if (op->kind == HCU_FE_OP_SOLID) {
			hcu_menu_ui_draw_rect(packet, video, x0, y0, x1, y1, o.has_color ? o.argb : op->argb);
		} else if (op->kind == HCU_FE_OP_BITMAP) {
			const hcu_fe_bitmap *bm = &ui->bitmaps[op->a];
			unsigned pick = op->b;
			const hcu_fe_frame *first;
			if (!bm->frame_count) continue;
			if (o.frame >= 0) pick = (unsigned)o.frame;
			else if ((op->flags & HCU_FE_OPF_FOCUS_FRAME) && focused && bm->frame_count > 1u) pick = 1u;
			if (pick >= bm->frame_count) pick = bm->frame_count - 1u;
			first = &ui->frames[bm->first_frame + pick];
			ui_draw_frame_tiled(ui, plan, vram, packet, video, bm->first_frame + pick, x0, y0, x1, y1, first->w, first->h, 0x80);
		} else {
			const char *text = NULL;
			unsigned length = 0;
			uint32_t argb = op->argb;
			unsigned just = op->just;
			if (o.has_text) {
				text = o.text;
				length = o.text_length ? o.text_length : (o.text ? (unsigned)strlen(o.text) : 0u);
			} else if (op->a != HCU_FE_NONE && op->b != HCU_FE_NONE) {
				text = hcu_menu_ui_string(ui, op->a, op->b, &length);
			}
			if (!text || !length || op->font == HCU_FE_NONE) continue;
			if (o.has_color) argb = o.argb;
			else if ((op->flags & HCU_FE_OPF_FOCUS_WHITE) && focused) argb = 0xFFFFFFFFu;
			if (o.has_just) just = (unsigned)o.just;
			if (!(argb >> 24)) continue;
			hcu_menu_ui_draw_text(ui, vram, packet, video, op->font, text, length, x0, y0, x1, y1, just, argb);
		}
	}
}

#endif /* _EE */
