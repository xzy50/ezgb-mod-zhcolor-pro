/* ============================================================================
   ui_zh.c  -  EZ-Flash Junior v6.5 Core CGB/DMG 1-Frame Atomic UI Engine
   - Layout A: Top 4-Tab Bar (文件 | 媒体 | 收藏 | 设置) with 2px rounded active tab
     + 1px right shadow, 1px top/bottom divider shadows, 10px source font
   - Tile-Contiguous 8-Row (标准 12px) / 9-Row (小 10px) 1-Frame List Engine
   - SRAM-Bank-30 Packed 2bpp 1-Frame Popup Card, Settings & E-Book Engine
   - 0 Mode-3 VRAM Violations, 0 Mode-2/3 OAM Violations, 1-Frame Transitions
   ========================================================================== */

#include <gb/gb.h>
#include <gb/drawing.h>
#include <string.h>

#include "ezgb_hw.h"
#include "main.h"
#include "ui_zh.h"
#include "ui_text.h"
#include "ezcfg.h"
#include "s4_assets.h"
#include "zh_str.h"
#include "theme_wp.h"
#include "wavplay_viz.h"

#include "v8_hub_wp.h"

#pragma bank 48

extern const UINT8 ASC_DATA[1536];
extern const UINT16 zh_ytab2[144];
extern TCHAR currentpath[MAX_path_len];
extern UINT8 zh_punct_in(UINT8 c1, UINT8 c2);
extern UINT16 zh_glyph_in(UINT8 c1, UINT8 c2, UINT8 *page);

UINT8 zh_gbuf[24];
UINT8 zh_last_bg;
UINT8 zh_last_fg;
UINT8 s6_card_ys[8];
UINT8 s6_cheat6_mode = 0U;
UINT8 s6_cheat6_restore_pend = 0U;
UINT8 s6_wide_c10 = 0U;
UINT8 s6_book_fast20 = 0U;

/* Parameters shared with ui_zh_fast.s (same bank 48) */
UINT8  zh_fa_x, zh_fa_y;
UINT8  zh_fa_sh, zh_fa_row, zh_fa_hz, zh_fa_lc;
UINT16 zh_fa_off;
UINT8  zh_ff_y0, zh_ff_y1, zh_ff_p0, zh_ff_p1;

UINT16 s4_dst;
UINT16 s4_src;
UINT16 s4_icon_src;
UINT8  s4_keep, s4_p0, s4_p1, s4_cnt;

extern void zh_fast_ascii(void);
extern void zh_fast_hz(void);
extern void zh_fast_fill(void);
extern void s4_vram_rmw(void);
extern void s6_rmw_batch_asm(void);
extern void s4_vram_set2(void);
extern void s4_set_attr_span(void);
extern void s6_set_card_attrs_asm(void);
extern void s6_fill_body_attrs_asm(void);
extern void s6_hw_oam_sync_asm(UINT8 slot);
extern void s6_blast_tab5(void);
extern void s6_blast_icon_w9(void);
extern void s6_blast_dmg_icon12(void);
extern void s6_blast_text12_16(void);
extern void s6_blast_tilebuf14_fast(void);
extern void s6_blast_sram_stream(void);
extern void s6_copy_1row_hbl_asm(void);
extern void s6_blast_wide18(void);
extern void s6_blast_card16(void);
extern void s6_blast_raw16_12_asm(void);
extern void s6_blast_raw16_10_fast(void);
extern void s6_expand_5slots_raw16_b(UINT8 *hdr_out384) __banked;
extern UINT8 s6_is_paged_bar_b(UINT8 m) __banked;
extern void s6_build_full_bar_b(UINT8 bar_mode, UINT8 bar_key, UINT8 is_sub, UINT16 idx, UINT16 total, UINT8 *k_out, UINT8 *bar_out200) __banked;
extern void s6_raster_scroll_row_b(const UINT8 *s, UINT16 px_off) __banked;
extern void s6_blast_book20_10_asm(void);
extern void s6_blast_bar_cnt4_asm(void);
extern void s6_obp_vivid_vbl_asm(void);
extern void s6_obp_sync_end_asm(void);
extern UINT8 s6_stage_list_body20_sram30_b(const UINT8 *kinds9, const UINT8 *prev_kinds9, UINT8 nrows, UINT16 top_est, UINT16 total, UINT8 skip_col01, UINT8 *io_sb_y0, UINT8 *io_sb_y1) __banked;
extern void s6_apply_col1_pokes_home(void);
extern void s6_clear_cols19(void);
extern void s6_stage_tab_pair_b(UINT8 old_t, UINT8 new_t) __banked;

/* Shared off-screen staging buffer (1,792 bytes):
   - List 8-row / 9-row: 14 tile-rows (ty=2..15) x 16 cols (Cols 3..18) x 8B = 1,792B
   - Wide 8-row (12px):  8 x 216 = 1,728 bytes
   - Wide 9-row (10px):  9 x 180 = 1,620 bytes (s6_wide_c10 == 1) */
extern UINT8 SD_buffer[0x200];
UINT8 s4_page_buf[1808];
UINT8 s4_wide_lcol[10];
UINT8 s4_wide_rcol[10];
UINT8 s4_page_kinds[10];
static UINT8 s4_prev_kinds[10];

/* Deterministic Body Panel State Machine */
#define S4_PM_DIRTY  0U
#define S4_PM_BLANK  1U
#define S4_PM_LIST8  2U
#define S4_PM_WIDE8  3U
#define S4_PM_LIST9  5U
#define S4_PM_WIDE9  6U
#define S4_PM_BOOK   7U

static const UINT8 S6_ROW_YS_8[8]  = { 18U, 32U, 46U, 60U, 74U, 88U, 102U, 116U };
static const UINT8 S6_ROW_YS_9[10] = { 17U, 28U, 39U, 50U, 61U, 72U,  83U,  94U, 105U, 116U };

static UINT8  s4_ready = 0U;
static UINT8  s4_shell_tab = 0xFFU;
static UINT8  s4_panel_mode = S4_PM_DIRTY;
static UINT8  s4_obp4_book = 0xFFU;
static UINT8  s4_bar_frame_drawn = 0U;
static UINT8  s4_cur_bar_key = 0xFFU;
static UINT16 s4_cur_idx = 0xFFFFU;
static UINT16 s4_cur_tot = 0xFFFFU;
static UINT8  s4_sb_y0 = 0xFEU;
static UINT8  s4_sb_y1 = 0U;
UINT8 s6_spec_prev[16];

static UINT8  s4_defer_tab = 0xFFU;
static UINT8  s4_defer_cur = 0xFEU;
static UINT8  s4_defer_bar = 0xFFU;
static UINT16 s4_defer_idx = 0U;
static UINT16 s4_defer_tot = 0U;

static void s6_draw_all_tabs(UINT8 active_tab);
static void s6_apply_tab_oam_only(UINT8 ti, UINT8 is_act);
static void s6_apply_tab_attrs_only(UINT8 ti, UINT8 is_act);
static void s6_blast_tab_buf16(UINT8 ti, const UINT8 *buf);
static UINT8 s6_prep_bottom_bar_into(UINT8 bar_mode, UINT16 idx, UINT16 total, UINT8 *k_out, UINT8 *bar_out200);
static void  s6_flush_bottom_bar_buf(UINT8 action, const UINT8 *k_in, const UINT8 *bar200);
static void  s6_stage_keycaps_oam(const UINT8 *k_in);

static UINT8 s4_row_y_in(UINT8 row)
{
	if (cfg_font_small)
		return (row < 10U) ? S6_ROW_YS_9[row] : 17U;
	return (row < 8U) ? S6_ROW_YS_8[row] : 18U;
}

static UINT8 s6_row_oam_slot(UINT8 row)
{
	return (row < 8U) ? (UINT8)(9U + (row << 1)) : ((row == 8U) ? 34U : 37U);
}

/* ============================================================================
   1. Hardware Initialization, CGB Attributes & Zero-Violation OAM Sync
   ========================================================================== */

static void s4_reset_bar_cache(void)
{
	s4_cur_bar_key = 0xFFU;
	s4_cur_idx = 0xFFFFU;
	s4_cur_tot = 0xFFFFU;
}

static void s4_reset_icon_sb_cache(void)
{
	UINT8 i;
	for (i = 0U; i < 10U; i++) s4_prev_kinds[i] = 0xFEU;
	s4_sb_y0 = 0xFEU;
	s4_sb_y1 = 0U;
}

void s4_shell_invalidate(void) __banked
{
	s4_shell_tab = 0xFFU;
	s4_panel_mode = S4_PM_DIRTY;
	s6_in_book_mode = 0U;
	s4_bar_frame_drawn = 0U;
	s4_obp4_book = 0xFFU;
	s4_reset_bar_cache();
	s4_reset_icon_sb_cache();
}

void s4_body_invalidate_only(void) __banked
{
	s4_panel_mode = S4_PM_BLANK;
	s4_obp4_book = 0U;
	s4_reset_icon_sb_cache();
}

static void s4_ensure_gfx(void)
{
	UINT8 i;
	if (s4_ready == 0x5AU) return;

	__asm
		.globl .mode
		xor	a
		ld	(.mode), a
	__endasm;
	plot_point(0U, 0U);
	s4_apply_palettes();

	for (i = 0U; i < 40U; i++)
	{
		shadow_OAM[i].y = 0U;
		shadow_OAM[i].x = 0U;
		shadow_OAM[i].tile = 0U;
		shadow_OAM[i].prop = 0U;
	}

	if (cgb_mode)
	{
		s6_load_vram_sprites();
		s4_obp4_book = 0U;
	}
	else
	{
		static const UINT8 dmg_arrow[32] = {
			0xC0,0x40,0xE0,0x20,0x70,0x10,0x38,0x08,0x14,0x0C,0x08,0x38,0x10,0x70,0x20,0xE0,
			0x40,0xC0,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00
		};
		set_sprite_data(0U, 2U, dmg_arrow);
	}

	s4_reset_icon_sb_cache();
	SPRITES_8x16;
	SHOW_SPRITES;
	s4_ready = 0x5AU;
}

/* Catch exact LY=143 -> 144 hardware VBlank rising edge under DI so commit starts at
   LY=144 dot ~12 (gaining +5.0 extra VBlank scanlines over GBDK wait_vbl_done ISR!),
   increment sys_time once, and clear stale VBlank IF flag before re-enabling interrupts! */
static void s6_wait_vbl_lead(void)
{
	while (LY_REG >= 143U) {}
	while (LY_REG < 143U) {}
	__asm__("di");
	while (LY_REG < 144U) {}
	LCDC_REG |= 0x10U;
	s6_obp_vivid_vbl_asm();
	LYC_REG   = 72U;
	IF_REG   &= (UINT8)~0x03U;
	sys_time++;
}

static void s6_end_vbl_lead(void)
{
	s6_obp_sync_end_asm();
}

static void s6_gdma_fire(UINT16 src16, UINT16 dst16, UINT8 blocks_m1)
{
	HDMA1_REG = (UINT8)(src16 >> 8);
	HDMA2_REG = (UINT8)src16;
	HDMA3_REG = (UINT8)((dst16 >> 8) & 0x1FU);
	HDMA4_REG = (UINT8)dst16;
	HDMA5_REG = blocks_m1;
}

static void s6_load_obp4_fast(UINT8 want_book)
{
	s6_load_obp4_home(want_book);
	s4_obp4_book = want_book;
}

/* Per-row CGB 2x-safe GDMA (17..20 blocks = 544..640 dots = 1.19..1.40 scanlines):
   Checks LY_REG <= 151 BEFORE EACH ROW so no GDMA ever reaches LY=153 dot>=230 or LY=0 Mode 3!
   Any row past LY=151 copies via _s6_copy_1row_hbl_asm ahead of the LY=16..39 beam (0 tearing). */
static void s6_gdma_top_rows(UINT16 vdst0, UINT8 ncols, UINT8 nr)
{
	UINT16 gsrc = (UINT16)(((UINT16)s4_page_buf + 15U) & 0xFFF0U);
	UINT16 bstep;
	UINT8  bm1 = (UINT8)(ncols - 1U);
	UINT8  ri, ly = LY_REG;
	if (ncols == 20U)
	{
		if (ly >= 144U && ly <= 148U)
		{
			s6_gdma_fire(gsrc, vdst0, 59U);
			return;
		}
		if (ly == 149U)
		{
			s6_gdma_fire(gsrc, vdst0, 49U);
			s4_src = (UINT16)(gsrc + 800U);
			s4_dst = (UINT16)(vdst0 + 800U);
			s4_cnt = 10U;
			s6_copy_1row_hbl_asm();
			return;
		}
		bstep = 320U;
	}
	else
	{
		bstep = (UINT16)ncols << 4;
		if (nr == 4U && ly >= 144U && ly <= 149U)
		{
			UINT16 s1 = (UINT16)(gsrc + bstep);
			UINT16 s2 = (UINT16)(s1 + bstep);
			UINT16 s3 = (UINT16)(s2 + bstep);
			UINT16 d1 = (UINT16)(vdst0 + 320U);
			UINT16 d2 = (UINT16)(vdst0 + 640U);
			UINT16 d3 = (UINT16)(vdst0 + 960U);
			HDMA1_REG = (UINT8)(gsrc >> 8); HDMA2_REG = (UINT8)gsrc;
			HDMA3_REG = (UINT8)((vdst0 >> 8) & 0x1FU); HDMA4_REG = (UINT8)vdst0; HDMA5_REG = bm1;
			HDMA1_REG = (UINT8)(s1 >> 8);   HDMA2_REG = (UINT8)s1;
			HDMA3_REG = (UINT8)((d1 >> 8) & 0x1FU);    HDMA4_REG = (UINT8)d1;    HDMA5_REG = bm1;
			ly = LY_REG;
			if (ly >= 144U && ly <= 151U)
			{
				HDMA1_REG = (UINT8)(s2 >> 8); HDMA2_REG = (UINT8)s2;
				HDMA3_REG = (UINT8)((d2 >> 8) & 0x1FU); HDMA4_REG = (UINT8)d2; HDMA5_REG = bm1;
			}
			else { s4_src = s2; s4_dst = d2; s4_cnt = ncols; s6_copy_1row_hbl_asm(); }
			ly = LY_REG;
			if (ly >= 144U && ly <= 151U)
			{
				HDMA1_REG = (UINT8)(s3 >> 8); HDMA2_REG = (UINT8)s3;
				HDMA3_REG = (UINT8)((d3 >> 8) & 0x1FU); HDMA4_REG = (UINT8)d3; HDMA5_REG = bm1;
			}
			else { s4_src = s3; s4_dst = d3; s4_cnt = ncols; s6_copy_1row_hbl_asm(); }
			return;
		}
		if (nr == 3U && ly >= 144U && ly <= 149U)
		{
			UINT16 s1 = (UINT16)(gsrc + bstep);
			UINT16 s2 = (UINT16)(s1 + bstep);
			UINT16 d1 = (UINT16)(vdst0 + 320U);
			UINT16 d2 = (UINT16)(vdst0 + 640U);
			HDMA1_REG = (UINT8)(gsrc >> 8); HDMA2_REG = (UINT8)gsrc;
			HDMA3_REG = (UINT8)((vdst0 >> 8) & 0x1FU); HDMA4_REG = (UINT8)vdst0; HDMA5_REG = bm1;
			HDMA1_REG = (UINT8)(s1 >> 8);   HDMA2_REG = (UINT8)s1;
			HDMA3_REG = (UINT8)((d1 >> 8) & 0x1FU);    HDMA4_REG = (UINT8)d1;    HDMA5_REG = bm1;
			ly = LY_REG;
			if (ly >= 144U && ly <= 151U)
			{
				HDMA1_REG = (UINT8)(s2 >> 8); HDMA2_REG = (UINT8)s2;
				HDMA3_REG = (UINT8)((d2 >> 8) & 0x1FU); HDMA4_REG = (UINT8)d2; HDMA5_REG = bm1;
				return;
			}
			if ((STAT_REG & 3U) == 1U)
			{
				UINT8 nb = (ly == 152U) ? 12U : 2U;
				UINT8 b8 = (UINT8)(nb << 4);
				HDMA1_REG = (UINT8)(s2 >> 8); HDMA2_REG = (UINT8)s2;
				HDMA3_REG = (UINT8)((d2 >> 8) & 0x1FU); HDMA4_REG = (UINT8)d2;
				if ((STAT_REG & 3U) == 1U)
				{
					HDMA5_REG = (UINT8)(nb - 1U);
					s2 = (UINT16)(s2 + b8);
					d2 = (UINT16)(d2 + b8);
					ncols = (UINT8)(ncols - nb);
				}
			}
			s4_src = s2;
			s4_dst = d2;
			s4_cnt = ncols;
			s6_copy_1row_hbl_asm();
			return;
		}
	}
	for (ri = 0U; ri < nr; ri++)
	{
		ly = LY_REG;
		if (ly >= 144U && ly <= 151U)
		{
			s6_gdma_fire(gsrc, vdst0, bm1);
		}
		else if (ly == 152U && ncols > 10U)
		{
			s6_gdma_fire(gsrc, vdst0, 9U);
			s4_src = (UINT16)(gsrc + 160U);
			s4_dst = (UINT16)(vdst0 + 160U);
			s4_cnt = (UINT8)(ncols - 10U);
			s6_copy_1row_hbl_asm();
		}
		else
		{
			s4_src = gsrc;
			s4_dst = vdst0;
			s4_cnt = ncols;
			s6_copy_1row_hbl_asm();
		}
		gsrc  = (UINT16)(gsrc + bstep);
		vdst0 = (UINT16)(vdst0 + 320U);
	}
}

static UINT8 *s6_body_attr_buf(void)
{
	return (UINT8 *)((((UINT16)s4_page_buf + 15U) & 0xFFF0U) + 960U);
}

static void s6_gdma_body_attrs(void)
{
	UINT16 asrc = (UINT16)((((UINT16)s4_page_buf + 15U) & 0xFFF0U) + 960U);
	if (LY_REG >= 144U && LY_REG <= 150U)
	{
		VBK_REG = 1U;
		s6_gdma_fire(asrc, 0x9840U, 27U);
		VBK_REG = 0U;
	}
	else
	{
		s4_p0 = ((const UINT8 *)asrc)[0];
		s6_fill_body_attrs_asm();
	}
}

static UINT8 *s6_tab_pair_buf(void)
{
	return (UINT8 *)((((UINT16)s4_page_buf + 15U) & 0xFFF0U) + 1408U);
}



extern void s6_commit_tab_attrs_home(UINT8 oo5, UINT8 on5);
static void s6_commit_tab_pair(UINT8 old_t, UINT8 new_t)
{
	static const UINT8 tab_off80[4] = { 0U, 80U, 160U, 240U };
	static const UINT8 tab_off5[4]  = { 0U,  5U,  10U,  15U };
	UINT16 tsrc = (UINT16)s6_tab_pair_buf();
	if (cgb_mode && LY_REG >= 144U && LY_REG <= 150U)
	{
		UINT8  oo = tab_off80[old_t];
		UINT8  on = tab_off80[new_t];
		UINT16 d0 = (UINT16)(0x8100U + oo);
		UINT16 d1 = (UINT16)(0x8240U + oo);
		UINT16 d2 = (UINT16)(0x8100U + on);
		UINT16 d3 = (UINT16)(0x8240U + on);
		UINT16 s1 = (UINT16)(tsrc + 80U);
		UINT16 s2 = (UINT16)(tsrc + 160U);
		UINT16 s3 = (UINT16)(tsrc + 240U);
		HDMA1_REG = (UINT8)(tsrc >> 8); HDMA2_REG = (UINT8)tsrc;
		HDMA3_REG = (UINT8)(d0 >> 8);   HDMA4_REG = (UINT8)d0;   HDMA5_REG = 4U;
		HDMA1_REG = (UINT8)(s1 >> 8);   HDMA2_REG = (UINT8)s1;
		HDMA3_REG = (UINT8)(d1 >> 8);   HDMA4_REG = (UINT8)d1;   HDMA5_REG = 4U;
		HDMA1_REG = (UINT8)(s2 >> 8);   HDMA2_REG = (UINT8)s2;
		HDMA3_REG = (UINT8)(d2 >> 8);   HDMA4_REG = (UINT8)d2;   HDMA5_REG = 4U;
		HDMA1_REG = (UINT8)(s3 >> 8);   HDMA2_REG = (UINT8)s3;
		HDMA3_REG = (UINT8)(d3 >> 8);   HDMA4_REG = (UINT8)d3;   HDMA5_REG = 4U;
		s6_commit_tab_attrs_home(tab_off5[old_t], tab_off5[new_t]);
	}
	else
	{
		s6_apply_tab_attrs_only(old_t, 0U);
		s6_apply_tab_attrs_only(new_t, 1U);
		s6_blast_tab_buf16(old_t, (const UINT8 *)tsrc);
		s6_blast_tab_buf16(new_t, (const UINT8 *)(tsrc + 160U));
	}
	s4_shell_tab = new_t;
}

static void s4_attr_rect_in(UINT8 tx0, UINT8 ty0, UINT8 tx1, UINT8 ty1, UINT8 pal_id)
{
	UINT8 ty, cnt;

	if (!cgb_mode) return;
	if (tx0 > tx1 || ty0 > ty1) return;
	if (tx1 > 19U) tx1 = 19U;
	if (ty1 > 17U) ty1 = 17U;

	cnt = (UINT8)(tx1 - tx0 + 1U);
	s4_p0 = (UINT8)(pal_id & 0x87U);
	for (ty = ty0; ty <= ty1; ty++)
	{
		s4_cnt = cnt;
		s4_dst = (UINT16)(0x9800U + ((UINT16)ty << 5) + tx0);
		s4_set_attr_span();
	}
}



static void s6_hw_oam_sync(UINT8 slot)
{
	s6_hw_oam_sync_asm(slot);
}

static void s6_sync_oam_range(UINT8 s0, UINT8 s1)
{
	UINT8 i;
	for (i = s0; i <= s1; i++)
		s6_hw_oam_sync_asm(i);
}



static void s6_place_spr1(UINT8 slot, UINT8 x, UINT8 y, UINT8 tile0, UINT8 obp_id)
{
	UINT8 prop = cgb_mode ? (UINT8)(S_BANK | (obp_id & 7U)) : 0U;
	shadow_OAM[slot].y = (UINT8)(y + 16U);
	shadow_OAM[slot].x = (UINT8)(x + 8U);
	shadow_OAM[slot].tile = tile0;
	shadow_OAM[slot].prop = prop;
}

static void s6_place_spr2(UINT8 slot, UINT8 x, UINT8 y, UINT8 tile0, UINT8 obp_id)
{
	UINT8 prop = cgb_mode ? (UINT8)(S_BANK | (obp_id & 7U)) : 0U;
	shadow_OAM[slot].y = (UINT8)(y + 16U);
	shadow_OAM[slot].x = (UINT8)(x + 8U);
	shadow_OAM[slot].tile = tile0;
	shadow_OAM[slot].prop = prop;

	shadow_OAM[(UINT8)(slot + 1U)].y = (UINT8)(y + 16U);
	shadow_OAM[(UINT8)(slot + 1U)].x = (UINT8)(x + 16U);
	shadow_OAM[(UINT8)(slot + 1U)].tile = (UINT8)(tile0 + 2U);
	shadow_OAM[(UINT8)(slot + 1U)].prop = prop;
}

static void s6_hide_row_sprites_in(void)
{
	UINT8 i;
	for (i = 9U; i <= 24U; i++)
		shadow_OAM[i].y = 0U;
	for (i = 32U; i <= 38U; i++)
		shadow_OAM[i].y = 0U;
}

void s6_hide_body_sprites(void) __banked
{
	shadow_OAM[0].y = 0U;
	s6_hide_row_sprites_in();
}

static void s4_rect_in(UINT8 x0, UINT8 y0, UINT8 x1, UINT8 y1, UINT8 col);

static void s6_restore_y16_divider(UINT8 tab_id)
{
	(void)tab_id;
	s4_rect_in(0U, 16U, 159U, 16U, 0U);
}

/* ============================================================================
   2. Fast Arbitrary-Color (0..3) Pixel, Rectangle, Box & Zero-Flicker Scrollbar
   ========================================================================== */

void s4_rmw_tile_xy(UINT8 tile_col, UINT8 y, UINT8 keep_mask, UINT8 p0, UINT8 p1) __banked
{
	s4_dst  = (UINT16)(zh_ytab2[y] + ((UINT16)tile_col << 4));
	s4_keep = keep_mask;
	s4_p0   = p0;
	s4_p1   = p1;
	s4_vram_rmw();
}

void s6_apply_rmw_batch_b(const UINT8 *ops5, UINT8 count) __banked
{
	if (!count) return;
	s4_ensure_gfx();
	s4_src = (UINT16)ops5;
	s4_cnt = count;
	s6_wait_vbl_lead();
	s6_rmw_batch_asm();
	s6_end_vbl_lead();
}

static void s4_rmw_byte(UINT16 dst, UINT8 mask, UINT8 col)
{
	if (mask == 0U) return;
	s4_dst = dst;
	s4_keep = (UINT8)(~mask);
	s4_p0 = (col & 1U) ? mask : 0U;
	s4_p1 = (col & 2U) ? mask : 0U;
	s4_vram_rmw();
}

static void s4_rect_in(UINT8 x0, UINT8 y0, UINT8 x1, UINT8 y1, UINT8 col)
{
	UINT8 tx0, tx1, lmask, rmask, m, y;
	UINT8 full_p0, full_p1, mid_cnt;
	UINT16 row_base;

	if (x0 > x1 || y0 > y1) return;
	if (x1 > 159U) x1 = 159U;
	if (y1 > 143U) y1 = 143U;

	if (x0 == 0U && x1 == 159U)
	{
		zh_ff_y0 = y0;
		zh_ff_y1 = y1;
		zh_ff_p0 = (col & 1U) ? 0xFFU : 0x00U;
		zh_ff_p1 = (col & 2U) ? 0xFFU : 0x00U;
		zh_fast_fill();
		return;
	}

	tx0 = (UINT8)(x0 >> 3);
	tx1 = (UINT8)(x1 >> 3);
	lmask = (UINT8)(0xFFU >> (x0 & 7U));
	rmask = (UINT8)(0xFFU << (7U - (x1 & 7U)));

	if (tx0 == tx1)
	{
		m = (UINT8)(lmask & rmask);
		for (y = y0; y <= y1; y++)
			s4_rmw_byte((UINT16)(zh_ytab2[y] + ((UINT16)tx0 << 4)), m, col);
		return;
	}

	full_p0 = (col & 1U) ? 0xFFU : 0x00U;
	full_p1 = (col & 2U) ? 0xFFU : 0x00U;
	mid_cnt = (UINT8)((tx1 - tx0) - 1U);

	for (y = y0; y <= y1; y++)
	{
		row_base = zh_ytab2[y];
		if (lmask == 0xFFU)
		{
			s4_dst = (UINT16)(row_base + ((UINT16)tx0 << 4));
			s4_p0 = full_p0;
			s4_p1 = full_p1;
			s4_cnt = (UINT8)(mid_cnt + 1U);
			s4_vram_set2();
		}
		else
		{
			s4_rmw_byte((UINT16)(row_base + ((UINT16)tx0 << 4)), lmask, col);
			if (mid_cnt != 0U)
			{
				s4_dst = (UINT16)(row_base + ((UINT16)(tx0 + 1U) << 4));
				s4_p0 = full_p0;
				s4_p1 = full_p1;
				s4_cnt = mid_cnt;
				s4_vram_set2();
			}
		}

		if (rmask == 0xFFU)
		{
			s4_dst = (UINT16)(row_base + ((UINT16)tx1 << 4));
			s4_p0 = full_p0;
			s4_p1 = full_p1;
			s4_cnt = 1U;
			s4_vram_set2();
		}
		else
		{
			s4_rmw_byte((UINT16)(row_base + ((UINT16)tx1 << 4)), rmask, col);
		}
	}
}

void s4_fill_rect(UINT8 x0, UINT8 y0, UINT8 x1, UINT8 y1, UINT8 col) __banked
{
	s4_ensure_gfx();
	if (y0 < 128U && y1 >= 16U && s4_panel_mode == S4_PM_BLANK) s4_panel_mode = S4_PM_WIDE8;
	s4_rect_in(x0, y0, x1, y1, col);
}

void s4_hline(UINT8 x0, UINT8 x1, UINT8 y, UINT8 col) __banked
{
	s4_ensure_gfx();
	if (y >= 16U && y < 128U && s4_panel_mode == S4_PM_BLANK) s4_panel_mode = S4_PM_WIDE8;
	s4_rect_in(x0, y, x1, y, col);
}



static void s4_px_in(UINT8 x, UINT8 y, UINT8 col)
{
	if (x >= 160U || y >= 144U) return;
	s4_rmw_byte((UINT16)(zh_ytab2[y] + ((UINT16)(x & 0xF8U) << 1)), (UINT8)(0x80U >> (x & 7U)), col);
}

void s4_put_px(UINT8 x, UINT8 y, UINT8 col) __banked
{
	s4_ensure_gfx();
	if (y >= 16U && y < 128U && s4_panel_mode == S4_PM_BLANK) s4_panel_mode = S4_PM_WIDE8;
	s4_px_in(x, y, col);
}


/* ============================================================================
   3. Source 10px & 12px Multi-Color Text Renderers
   ========================================================================== */

void s4_ensure_wide8_b(UINT8 y) __banked
{
	s4_ensure_gfx();
	if (y >= 16U && y < 128U && s4_panel_mode == S4_PM_BLANK) s4_panel_mode = S4_PM_WIDE8;
}

/* ============================================================================
   4. Off-Screen Tile-Contiguous 8-Row (12px) / 9-Row (10px) 1-Frame List Engine
   ========================================================================== */

void s4_page_begin(void) __banked
{
	UINT8 r;
	memset(s4_page_buf, 0, 1792U);
	for (r = 0U; r < 10U; r++) s4_page_kinds[r] = 0xFFU;
	s4_defer_tab = 0xFFU;
	s4_defer_bar = 0xFFU;
	s4_defer_cur = 0xFEU;
}

void s4_page_set_row(UINT8 row, UINT8 kind, const UINT8 *s) __banked
{
	UINT8 is_sm = cfg_font_small ? 1U : 0U;
	UINT8 max_r = is_sm ? 10U : 8U;
	if (row >= max_r) return;
	s4_page_kinds[row] = kind;
	s6_stage_list_row_home(row, s, is_sm);
}

/* Silky 1px pixel-accurate horizontal scroll across x=26..151 */
void s4_scroll_row12(UINT8 row, const UINT8 *s, UINT16 px_off) __banked
{
	UINT8 max_r = cfg_font_small ? 10U : 8U;
	if (row >= max_r || !s) return;
	s4_ensure_gfx();
	s6_raster_scroll_row_b(s, px_off);
	s4_src  = (UINT16)s4_page_buf;
	zh_fa_y = s4_row_y_in(row);
	s6_blast_text12_16();
}

static void s6_place_row_icon_oam(UINT8 row, UINT8 kind)
{
	static const UINT8 row_tiles[14] = {
		S4_TILE_ROW_DIR, S4_TILE_ROW_GB, S4_TILE_ROW_GBC,
		S4_TILE_ROW_VGM, S4_TILE_ROW_BOOK, S4_TILE_ROW_CLOCK,
		S4_TILE_ROW_IMAGE, S4_TILE_CAT_MUSIC, S4_TILE_CAT_READ,
		S4_TILE_CAT_IMAGE, S4_TILE_SD_ROOT,
		S4_TILE_CAT_HQMUSIC, S4_TILE_ROW_GBM, S4_TILE_ROW_MUSIC
	};
	static const UINT8 row_pals[14] = {
		0U, 4U, 5U, 1U, 5U, 1U, 2U, 1U, 5U, 2U, 0U,
		3U, 3U, 2U
	};
	UINT8 slot = s6_row_oam_slot(row);

	if (kind >= 14U)
	{
		shadow_OAM[slot].y = 0U;
		shadow_OAM[(UINT8)(slot + 1U)].y = 0U;
		return;
	}
	s6_place_spr2(slot, 14U, (UINT8)(s4_row_y_in(row) + 2U), row_tiles[kind], row_pals[kind]);
}

static void s6_apply_tab_oam_only(UINT8 ti, UINT8 is_act);
static void s6_vbl2_tab_commit(UINT8 old_t, UINT8 new_t)
{
	if (LY_REG >= 100U && LY_REG < 144U)
	{
		while (LY_REG >= 100U) {}
	}
	s6_apply_tab_oam_only(old_t, 0U);
	s6_apply_tab_oam_only(new_t, 1U);
	if (LY_REG < 144U || LY_REG > 148U)
		s6_wait_vbl_lead();
	else
		__asm__("di");
	refresh_OAM();
	s6_commit_tab_pair(old_t, new_t);
}

void s4_page_commit(void) __banked
{
	UINT8 nrows   = cfg_font_small ? 10U : 8U;
	UINT8 next_pm = cfg_font_small ? S4_PM_LIST9 : S4_PM_LIST8;
	UINT8 r;
	UINT8 want_book_pal = 0U;
	UINT8 need_attrs = (UINT8)(s4_panel_mode == S4_PM_DIRTY || s4_panel_mode == S4_PM_BOOK);
	UINT8 old_tab    = s4_shell_tab;
	UINT8 target_tab = (s4_defer_tab != 0xFFU) ? s4_defer_tab : s4_shell_tab;
	UINT8 tab_chg    = (UINT8)(target_tab < 4U && old_tab < 4U && target_tab != old_tab);
	UINT8 defer_tab2 = (UINT8)(need_attrs && tab_chg && cgb_mode && s4_panel_mode == S4_PM_DIRTY);
	UINT8 keys3[3];
	UINT8 bar200[200];
	UINT8 bar_act = 0U;
	UINT16 top_est = 0U;
	UINT16 bar_tot = (s4_cur_tot != 0xFFFFU) ? s4_cur_tot : 0U;

	s4_ensure_gfx();

	if (s4_defer_bar != 0xFFU)
	{
		bar_act = s6_prep_bottom_bar_into(s4_defer_bar, s4_defer_idx, s4_defer_tot, keys3, bar200);
		bar_tot = s4_defer_tot;
		if (s4_defer_idx > 0U && s4_defer_cur < nrows && s4_defer_idx > (UINT16)s4_defer_cur)
			top_est = (UINT16)((s4_defer_idx - 1U) - s4_defer_cur);
	}

	UINT8 skip01 = (UINT8)(cgb_mode && (s4_panel_mode == S4_PM_LIST8 || s4_panel_mode == S4_PM_LIST9));
	if (!(cgb_mode && s4_panel_mode == next_pm)) s4_reset_icon_sb_cache();
	skip01 = s6_stage_list_body20_sram30_b(s4_page_kinds, s4_prev_kinds, nrows, top_est, bar_tot, skip01, &s4_sb_y0, &s4_sb_y1);
	if (need_attrs && cgb_mode) memset(s6_body_attr_buf(), 0, 448U);
	if (tab_chg) s6_stage_tab_pair_b(old_tab, target_tab);

	{ UINT8 ly_lim = (need_attrs || tab_chg) ? 105U : 120U; while (LY_REG >= ly_lim) {} }
	if (tab_chg && !defer_tab2)
	{
		s6_apply_tab_oam_only(old_tab, 0U);
		s6_apply_tab_oam_only(target_tab, 1U);
	}
	shadow_OAM[32].y = 0U; shadow_OAM[33].y = 0U; shadow_OAM[36].y = 0U;
	if (nrows == 8U) { shadow_OAM[34].y = 0U; shadow_OAM[35].y = 0U; shadow_OAM[37].y = 0U; shadow_OAM[38].y = 0U; }

	for (r = 0U; r < nrows; r++)
		s6_place_row_icon_oam(r, s4_page_kinds[r]);

	if (s4_defer_cur != 0xFEU)
	{
		if (s4_defer_cur < nrows)
			s6_place_spr1(0U, 5U, (UINT8)(s4_row_y_in(s4_defer_cur) + 2U), S4_TILE_ARROW, 1U);
		else
			shadow_OAM[0].y = 0U;
	}
	HW_BANK = S6_UI_SRAM_BANK;
	hw_set_page(A000Address_SRAM);
	s6_wait_vbl_lead();
	SHOW_SPRITES;
	refresh_OAM();
	if (cgb_mode && s4_sb_y0 == 0xFFU) { *(volatile UINT8 *)0x8C30U = 0U; *(volatile UINT8 *)0x8C31U = 0U; }
	s6_apply_col1_pokes_home();
	if (tab_chg && !defer_tab2)
		s6_commit_tab_pair(old_tab, target_tab);
	if (need_attrs && cgb_mode)
	{
		if (tab_chg && s4_panel_mode == S4_PM_DIRTY)
		{
			s6_vbl_mask_dirty_col2_home();
		}
		else
		{
			s6_pal_nowait_home(S6_MASK_NOWAIT_UI);
			s6_gdma_body_attrs();
		}
	}
	if (cgb_mode)
	{
		if (skip01)
		{
			s6_gdma_top_rows(0x83A0U, 18U, 3U);
			s4_dst = 0x8760U;
			s4_src = 0x0020U;
		}
		else
		{
			s6_gdma_top_rows(0x8380U, 20U, 3U);
			s4_dst = 0x8740U;
			s4_src = 0x0000U;
		}
		if (s4_obp4_book != want_book_pal)
			s6_load_obp4_fast(want_book_pal);
	}
	else
	{
		s4_dst = 0x8380U;
		s4_src = 0x0000U;
	}
	s6_blast_sram_stream();
	if (defer_tab2)
		s6_vbl2_tab_commit(old_tab, target_tab);
	HW_BANK = 0U;
	hw_set_page(A000Address_TF);

	if (s4_defer_bar != 0xFFU)
	{
		s6_flush_bottom_bar_buf(bar_act, keys3, bar200);
		s4_defer_bar = 0xFFU;
	}

	s6_end_vbl_lead();
	if (need_attrs && tab_chg && cgb_mode && s4_panel_mode == S4_PM_DIRTY)
		s6_restore_bgp6_safe_home();
	memcpy(s4_prev_kinds, s4_page_kinds, 10U);
	s4_defer_tab = 0xFFU;
	s4_defer_cur = 0xFEU;
	s4_panel_mode = next_pm;
	s6_in_book_mode = 0U;
	s6_loading_toast_up = 0U;
}

/* ============================================================================
   5. Wide Two-Color Engine & SRAM-Bank-30 1-Frame Popup Card / Book / WAV
   ========================================================================== */

void s4_wide_blast_single(UINT8 slot, UINT8 y) __banked
{
	UINT8 r, oam_s;
	UINT16 stride = s6_wide_c10 ? 180U : 216U;
	if (slot >= 10U) return;
	s4_ensure_gfx();
	s4_src  = (UINT16)&s4_page_buf[(UINT16)slot * stride];
	s4_p0   = s4_wide_lcol[slot];
	s4_p1   = s4_wide_rcol[slot];
	zh_fa_y = y;
	s6_wait_vbl_lead();
	if (th_vbl_commit_req)
		th_vbl_commit_set_home();
	s6_blast_wide18();
	s6_end_vbl_lead();
	s6_wide_c10 = 0U;

	for (r = 0U; r < 10U; r++)
	{
		if (s4_row_y_in(r) == y)
		{
			oam_s = s6_row_oam_slot(r);
			if (shadow_OAM[oam_s].y != 0U)
			{
				shadow_OAM[oam_s].y = 0U;
				shadow_OAM[(UINT8)(oam_s + 1U)].y = 0U;
				s6_hw_oam_sync(oam_s);
				s6_hw_oam_sync((UINT8)(oam_s + 1U));
			}
			s4_prev_kinds[r] = 0xFEU;
			break;
		}
	}
}

void s6_wide_commit_rows(UINT8 active_tab, UINT8 bar_mode, UINT8 cursor_row, UINT16 idx, UINT16 total, UINT8 nrows) __banked
{
	UINT8 has_card = (UINT8)(cursor_row >= 0x80U && cursor_row != 0xFFU);
	UINT8 next_pm = has_card ? S4_PM_DIRTY : ((nrows == 10U) ? S4_PM_WIDE9 : S4_PM_WIDE8);
	const UINT8 *ys = (nrows == 10U) ? S6_ROW_YS_9 : S6_ROW_YS_8;
	UINT8 need_attrs = (UINT8)(has_card || s4_panel_mode == S4_PM_DIRTY || s4_panel_mode == S4_PM_BOOK);
	UINT8 old_tab, tab_chg, bar_act;
	UINT16 top_est = 0U;
	UINT8 keys3[3];
	UINT8 bar200[200];

	s4_ensure_gfx();
	if (s4_shell_tab == 0xFFU)
		s4_draw_shell(active_tab, bar_mode, idx, total);
	if (active_tab < 4U) active_tab = cfg_tab_vis[active_tab];

	if (!has_card)
	{
		if (idx > 0U && cursor_row < nrows && idx > (UINT16)cursor_row)
			top_est = (UINT16)((idx - 1U) - cursor_row);
		s6_stage_wide_body20_sram30_b(nrows, top_est, total);
		s6_wide_c10 = 0U;
		if (need_attrs && cgb_mode) memset(s6_body_attr_buf(), 0, 448U);
	}

	old_tab = s4_shell_tab;
	tab_chg = (UINT8)(active_tab < 4U && old_tab < 4U && active_tab != old_tab);
	{
	UINT8 defer_tab2 = (UINT8)(need_attrs && tab_chg && cgb_mode);
	if (tab_chg)
		s6_stage_tab_pair_b(old_tab, active_tab);
	bar_act = s6_prep_bottom_bar_into(bar_mode, idx, total, keys3, bar200);

	while (LY_REG >= 115U) {}
	if (tab_chg && !defer_tab2)
	{
		s6_apply_tab_oam_only(old_tab, 0U);
		s6_apply_tab_oam_only(active_tab, 1U);
	}
	s6_hide_row_sprites_in();
	if (has_card)
		s6_place_spr1(0U, 25U, (UINT8)(cursor_row - 0x80U), S4_TILE_ARROW, 1U);
	else if (cursor_row < nrows)
		s6_place_spr1(0U, 5U, (UINT8)(ys[cursor_row] + 2U), S4_TILE_ARROW, 1U);
	else
		shadow_OAM[0].y = 0U;
	HW_BANK = S6_UI_SRAM_BANK;
	hw_set_page(A000Address_SRAM);
	s6_wait_vbl_lead();
	SHOW_SPRITES;
	refresh_OAM();
	if (tab_chg && !defer_tab2)
		s6_commit_tab_pair(old_tab, active_tab);
	if (need_attrs && cgb_mode)
	{
		s6_pal_nowait_home(S6_MASK_NOWAIT_UI);
		if (has_card) s6_pal_nowait_home(S6_MASK_NOWAIT_CARD);
		s6_gdma_body_attrs();
	}
	if (cgb_mode)
	{
		s6_gdma_top_rows(0x8380U, 20U, 3U);
		s4_dst = 0x8740U;
	}
	else
	{
		s4_dst = 0x8380U;
	}
	s4_src = 0x0000U;
	s6_blast_sram_stream();
	if (defer_tab2)
		s6_vbl2_tab_commit(old_tab, active_tab);
	}
	HW_BANK = 0U;
	hw_set_page(A000Address_TF);

	s6_flush_bottom_bar_buf(bar_act, keys3, bar200);
	if (cgb_mode && s4_obp4_book != 0U)
		s6_load_obp4_fast(0U);

	s6_end_vbl_lead();
	s4_reset_icon_sb_cache();
	s4_panel_mode = next_pm;
	s6_in_book_mode = 0U;
	s6_loading_toast_up = 0U;
}

void s6_open_book_atomic(const UINT8 *line9_200, UINT8 show_bmk, UINT16 page_no, UINT16 est_pages) __banked
{
	(void)page_no;
	(void)est_pages;
	s4_ensure_gfx();
	s6_stage_book_body20_sram30_b(line9_200, show_bmk);
	if (cgb_mode && s4_panel_mode != S4_PM_BOOK) memset(s6_body_attr_buf(), 6U, 448U);

	while (LY_REG >= 115U) {}
	s6_hide_body_sprites();
	if (show_bmk && cgb_mode)
		s6_place_spr1(36U, 79U, 133U, S4_TILE_BMK_GOLD, 5U);
	HW_BANK = S6_UI_SRAM_BANK;
	hw_set_page(A000Address_SRAM);
	s6_wait_vbl_lead();
	SHOW_SPRITES;
	refresh_OAM();

	if (cgb_mode && s4_panel_mode != S4_PM_BOOK)
	{
		s6_pal_nowait_home(S6_MASK_NOWAIT_BK);
		s6_gdma_body_attrs();
	}
	if (cgb_mode)
	{
		s6_gdma_top_rows(0x8380U, 20U, 3U);
		s4_dst = 0x8740U;
	}
	else
	{
		s4_dst = 0x8380U;
	}
	s4_src = 0x0000U;
	s6_blast_sram_stream();
	HW_BANK = 0U;
	hw_set_page(A000Address_TF);

	if (cgb_mode)
	{
		s4_attr_rect_in(0U,  16U, 1U,  17U, 4U);
		s4_attr_rect_in(2U,  16U, 4U,  17U, 3U);
		s4_attr_rect_in(5U,  16U, 6U,  17U, 4U);
		s4_attr_rect_in(7U,  16U, 19U, 17U, 3U);
	}
	s4_src  = (UINT16)SD_buffer;
	zh_fa_y = 132U;
	s6_blast_book20_10_asm();

	s6_end_vbl_lead();
	s4_reset_icon_sb_cache();
	s4_bar_frame_drawn = 0U;
	s4_reset_bar_cache();
	s4_panel_mode = S4_PM_BOOK;
	s6_in_book_mode = 1U;
}

void s6_open_wav_atomic(UINT8 tab_id, UINT16 pl_idx, UINT16 pl_tot, const UINT8 *title, const UINT8 *tot_mmss) __banked
{
	UINT8 old_tab, tab_chg, bar_act, bmode, kx;
	UINT8 keys3[3];
	UINT8 bar200[200];

	bmode = WAV_CUR_BAR_MODE(wav_ui_paused);
	s4_ensure_gfx();
	if (s4_shell_tab == 0xFFU)
		s4_draw_shell(tab_id, bmode, pl_idx, pl_tot);
	if (tab_id < 4U) tab_id = cfg_tab_vis[tab_id];

	s6_stage_wav_body20_sram30_b(title, tot_mmss);

	old_tab = s4_shell_tab;
	tab_chg = (UINT8)(tab_id < 4U && old_tab < 4U && tab_id != old_tab);
	if (tab_chg)
		s6_stage_tab_pair_b(old_tab, tab_id);
	bar_act = s6_prep_bottom_bar_into(bmode, pl_idx, pl_tot, keys3, bar200);

	kx = (UINT8)(12U + (wav_ui_px > 132U ? 132U : wav_ui_px));
	while (LY_REG >= 115U) {}
	if (tab_chg)
	{
		s6_apply_tab_oam_only(old_tab, 0U);
		s6_apply_tab_oam_only(tab_id, 1U);
	}
	s6_hide_body_sprites();
	if (wav_ui_paused)
		s6_place_spr1(32U, 76U, 115U, S4_TILE_PAUSE7, 5U);
	else
		s6_place_spr1(32U, 77U, 115U, S4_TILE_PLAY6, 5U);
	s6_place_spr1(33U, kx, 103U, S4_TILE_KNOB4, 5U);
	HW_BANK = S6_UI_SRAM_BANK;
	hw_set_page(A000Address_SRAM);
	s6_wait_vbl_lead();
	SHOW_SPRITES;
	refresh_OAM();
	if (tab_chg)
		s6_commit_tab_pair(old_tab, tab_id);
	if (cgb_mode)
	{
		s6_pal_nowait_home(S6_MASK_NOWAIT_WAV);
		s6_gdma_body_attrs();
		s6_gdma_top_rows(0x8380U, 20U, 3U);
	}
	if (cgb_mode)
	{
		s4_dst = 0x8740U;
	}
	else
	{
		s4_dst = 0x8380U;
	}
	s4_src = 0x0000U;
	s6_blast_sram_stream();
	HW_BANK = 0U;
	hw_set_page(A000Address_TF);

	s6_flush_bottom_bar_buf(bar_act, keys3, bar200);

	s6_end_vbl_lead();
	if (wav_viz_style == WAV_STYLE_CASSETTE)
		wav_cas_invalidate_phase_b();
	s4_reset_icon_sb_cache();
	s4_panel_mode = S4_PM_DIRTY;
	s6_in_book_mode = 0U;
	if (cgb_mode)
		v8_music_wp_snapshot_player_b();
}

void s6_blast_raw16_12(const UINT8 *buf384, UINT8 y) __banked
{
	s4_ensure_gfx();
	s4_src  = (UINT16)buf384;
	zh_fa_y = y;
	s6_blast_raw16_12_asm();
}

void s6_blast_cheat_frame_b(const UINT8 *hdr384, const UINT8 *rows_buf, UINT8 single_y, UINT8 cur_x, UINT8 cur_y, UINT8 bar_mode, UINT16 idx, UINT16 total) __banked
{
	static const UINT8 r_ys[4]  = { 45U, 61U, 77U, 93U };
	static const UINT8 r_ys6[6] = { 34U, 49U, 64U, 79U, 94U, 109U };
	UINT8 keys3[3];
	UINT8 bar200[200];
	UINT8 bar_act, r;

	s4_ensure_gfx();
	bar_act = s6_prep_bottom_bar_into(bar_mode, idx, total, keys3, bar200);

	while (LY_REG >= 115U) {}
	if (cur_x != 0xFFU)
	{
		if (cur_x != 0U)
			s6_place_spr1(0U, cur_x, cur_y, S4_TILE_ARROW, 1U);
		else
			shadow_OAM[0].y = 0U;
	}
	s6_wait_vbl_lead();
	if (cur_x != 0xFFU)
	{
		SHOW_SPRITES;
		refresh_OAM();
	}

	/* Fire CGB 4x256B GDMA (ty=4..7, rows 0..1) FIRST in deep Mode-1 VBlank (LY=145..149.5)
	   so GDMA NEVER runs after HBlank-synced s6_blast_raw16_10_fast() enters active display! */
	if (rows_buf && single_y == 0U && s6_cheat6_mode && cgb_mode && (((UINT16)rows_buf & 15U) == 0U))
	{
		VBK_REG = 0U;
		for (r = 0U; r < 4U; r++)
		{
			UINT16 gs = (UINT16)rows_buf + ((UINT16)r << 8);
			UINT16 gd = (UINT16)(0x8620U + (UINT16)r * 320U);
			HDMA1_REG = (UINT8)(gs >> 8); HDMA2_REG = (UINT8)gs;
			HDMA3_REG = (UINT8)((gd >> 8) & 0x1FU); HDMA4_REG = (UINT8)gd;
			HDMA5_REG = 15U;
		}
	}
	if (hdr384)
	{
		UINT8 in_sram = (UINT8)(((UINT8)((UINT16)hdr384 >> 8) & 0xE0U) == 0xA0U);
		if (in_sram)
		{
			HW_BANK = S6_UI_SRAM_BANK;
			hw_set_page(A000Address_SRAM);
		}
		s4_src  = (UINT16)hdr384;
		zh_fa_y = s6_cheat6_mode ? 20U : 27U;
		s6_blast_raw16_10_fast();
		if (in_sram)
		{
			HW_BANK = 0U;
			hw_set_page(A000Address_TF);
		}
	}
	if (rows_buf)
	{
		if (single_y != 0U)
		{
			s4_src  = (UINT16)rows_buf;
			zh_fa_y = single_y;
			s6_blast_raw16_10_fast();
		}
		else if (s6_cheat6_mode)
		{
			UINT8 r0 = (cgb_mode && single_y == 0U && (((UINT16)rows_buf & 15U) == 0U)) ? 2U : 0U;
			HW_BANK = S6_UI_SRAM_BANK;
			hw_set_page(A000Address_SRAM);
			for (r = r0; r < 6U; r++)
			{
				s4_src  = (UINT16)(0xA000U + (UINT16)r * 384U);
				zh_fa_y = r_ys6[r];
				s6_blast_raw16_10_fast();
			}
			HW_BANK = 0U;
			hw_set_page(A000Address_TF);
		}
		else
		{
			for (r = 0U; r < 4U; r++)
			{
				s4_src  = (UINT16)(rows_buf + ((UINT16)r * 384U));
				zh_fa_y = r_ys[r];
				s6_blast_raw16_10_fast();
			}
		}
	}
	s6_flush_bottom_bar_buf(bar_act, keys3, bar200);
	s6_end_vbl_lead();
}

extern UINT16 s6_expand_card_slot384_b(UINT8 slot) __banked;
void s4_card_blit_slot(UINT8 slot, UINT8 y) __banked
{
	UINT16 raw_ptr;
	s4_ensure_gfx();
	raw_ptr = s6_expand_card_slot384_b(slot);
	s6_wait_vbl_lead();
	if (th_vbl_commit_req)
		th_vbl_commit_set_home();
	s4_src  = raw_ptr;
	zh_fa_y = y;
	s6_blast_raw16_12_asm();
	s6_end_vbl_lead();
}



void s6_overlay_card_ex(UINT8 y0, UINT8 y1, UINT8 div_y, UINT8 nslots, UINT8 cur_x, UINT8 cur_y, UINT8 bar_mode, UINT16 idx, UINT16 total) __banked
{
	UINT8 ty0 = (UINT8)(y0 >> 3);
	UINT8 ty1 = (UINT8)(y1 >> 3);
	UINT8 ty_shad = (UINT8)((y1 + 2U) >> 3);
	UINT8 mid_attr = (cur_x != 0U) ? 0x06U : 0x86U;
	UINT8 keys3[3];
	UINT8 bar200[200];
	UINT8 bar_act;

	extern void s6_set_cheat6_attrs_b(UINT8 ty0, UINT8 ty_shad, UINT8 mid_attr) __banked;
	UINT8 c6 = (UINT8)(s6_cheat6_mode != 0U && !s6_cheat6_restore_pend);
	s4_ensure_gfx();
	if (s4_shell_tab == 0xFFU)
		s4_draw_shell(0U, (bar_mode == 0xFFU) ? S4_BAR_SD : bar_mode, idx, total);
	if (!c6 && cur_x != 0U && cur_x < 24U) cur_x = 25U;

	s4_p0 = mid_attr;
	s6_build_popup_sram30_b(y0, y1, div_y, nslots);
	bar_act = s6_prep_bottom_bar_into(bar_mode, idx, total, keys3, bar200);

	while (LY_REG >= 115U) {}
	if (s6_cheat6_restore_pend) cht_b41_bg_save_restore(5U);
	if (cur_x != 0U)
		s6_place_spr1(0U, cur_x, cur_y, S4_TILE_ARROW, 1U);
	else
		shadow_OAM[0].y = 0U;

	s6_hide_occluded_row_icons_b(y0, y1);

	HW_BANK = S6_UI_SRAM_BANK;
	hw_set_page(A000Address_SRAM);
	s6_wait_vbl_lead();
	SHOW_SPRITES;
	refresh_OAM();

	{
		UINT8 do_bot_restore = 0U;
		UINT16 vbase = (UINT16)(0x8100U + (UINT16)ty0 * 320U + (c6 ? 0x10U : 0x20U));
		if (cgb_mode)
		{
			if (c6 || s6_cheat6_restore_pend)
			{
				s6_cheat6_restore_pend = 0U;
				s6_set_cheat6_attrs_b(ty0, ty_shad, mid_attr);
				s4_dst = vbase;
			}
			else
			{
				UINT8 span_ty = (UINT8)(ty_shad - ty0 + 1U);
				s4_dst = vbase;
				s6_pal_nowait_home(S6_MASK_NOWAIT_CARD);
				if (span_ty > 3U)
				{
					UINT8 nr = (span_ty >= 10U) ? 4U : 3U;
					s6_gdma_top_rows(vbase, 17U, nr);
					s4_dst = (UINT16)(vbase + ((nr == 4U) ? 1280U : 960U));
				}
				zh_fa_y   = ty0;
				zh_fa_row = (UINT8)(ty1 - ty0 + 1U);
				s4_p0     = mid_attr;
				s4_p1     = (UINT8)(ty_shad > ty1);
				s6_set_card_attrs_asm();
			}
		}
		else
		{
			if (s6_cheat6_restore_pend)
			{
				s6_cheat6_restore_pend = 0U;
				do_bot_restore = 1U;
				cht_b41_bg_save_restore(3U);
			}
			s4_dst = vbase;
		}
		s4_src = c6 ? 0x0010U : 0x0030U;
		s6_blast_sram_stream();
		HW_BANK = 0U;
		hw_set_page(A000Address_TF);
		if (do_bot_restore)
		{
			cht_b41_bg_save_restore(8U);
		}
	}

	s6_flush_bottom_bar_buf(bar_act, keys3, bar200);
	s6_end_vbl_lead();

	s4_reset_icon_sb_cache();
	s4_panel_mode = S4_PM_DIRTY;
	s6_in_book_mode = 0U;
	s6_loading_toast_up = 0U;
}



/* ============================================================================
   6. Top 4-Tab Bar, Bottom Keycap Bar, Book Bookmark & Music Style 3
   ========================================================================== */

UINT8 s4_row_y(UINT8 row) __banked
{
	return s4_row_y_in(row);
}

void s4_set_cursor_xy(UINT8 x, UINT8 y) __banked
{
	s4_ensure_gfx();
	if (x == 22U) x = 25U;
	s6_place_spr1(0U, x, y, S4_TILE_ARROW, 1U);
	SHOW_SPRITES;
	s6_hw_oam_sync(0U);
}

void s4_set_cursor(UINT8 row) __banked
{
	UINT8 max_r = cfg_font_small ? 10U : 8U;
	if (row >= max_r)
	{
		shadow_OAM[0].y = 0U;
		s6_hw_oam_sync(0U);
		return;
	}
	s4_set_cursor_xy(5U, (UINT8)(s4_row_y_in(row) + 2U));
}

void s4_defer_cursor(UINT8 row) __banked
{
	s4_defer_cur = row;
}




static void s6_apply_tab_oam_only(UINT8 ti, UINT8 is_act)
{
	static const UINT8 tab_tiles[4] = {
		S4_TILE_TAB_FILE, S4_TILE_TAB_MEDIA, S4_TILE_TAB_FAV, S4_TILE_TAB_SET
	};
	UINT8 lt = cfg_tab_ord[ti & 3U];
	UINT8 ix = (UINT8)(ti * 40U + 4U);
	if (!cgb_mode) return;
	s6_place_spr2((UINT8)(1U + (ti << 1)), ix, 3U, tab_tiles[lt], lt);
	if (is_act)
	{
		if (cfg_theme == 1U)
			shadow_OAM[39].y = 0U;
		else
			s6_place_spr1(39U, (UINT8)(ti * 40U + 32U), 0U,
			              (ti == 3U) ? S4_TILE_TCORN_T3 : S4_TILE_TCORN_STD, 4U);
	}
}

static void s6_apply_tab_attrs_only(UINT8 ti, UINT8 is_act)
{
	UINT8 tx0 = (UINT8)(ti * 5U);
	if (!cgb_mode) return;
	if (is_act)
	{
		s4_attr_rect_in(tx0, 0U, (UINT8)(tx0 + 3U), 1U, 2U);
		s4_attr_rect_in((UINT8)(tx0 + 4U), 0U, (UINT8)(tx0 + 4U), 1U, 7U);
	}
	else
	{
		s4_attr_rect_in(tx0, 0U, (UINT8)(tx0 + 4U), 1U, 1U);
	}
}

static void s6_blast_tab_buf16(UINT8 ti, const UINT8 *buf)
{
	zh_fa_y   = 0U;
	zh_fa_row = 16U;
	s4_cnt    = (UINT8)(ti * 5U);
	s4_p0     = 5U;
	s4_src    = (UINT16)buf;
	s6_blast_tab5();
}

static void s6_draw_all_tabs(UINT8 active_tab)
{
	UINT8 tab_buf[170];
	UINT8 ti;
	for (ti = 0U; ti < 4U; ti++)
		s6_apply_tab_oam_only(ti, (UINT8)(ti == active_tab));

	wait_vbl_done();
	__critical { refresh_OAM(); }
	for (ti = 0U; ti < 4U; ti++)
	{
		UINT8 is_act = (UINT8)(ti == active_tab);
		if (ti == 2U) wait_vbl_done();
		s6_fetch_tab_slice((UINT8)((ti << 1) | (is_act ? 1U : 0U)), tab_buf);
		s6_apply_tab_attrs_only(ti, is_act);
		s6_blast_tab_buf16(ti, tab_buf);
	}
}

static void s6_switch_top_tab(UINT8 new_tab)
{
	UINT8 old_tab = s4_shell_tab;
	if (old_tab >= 4U)
	{
		s6_draw_all_tabs(new_tab);
		s4_shell_tab = new_tab;
		return;
	}
	if (old_tab == new_tab) return;
	s6_stage_tab_pair_b(old_tab, new_tab);
	while (LY_REG >= 115U) {}
	s6_apply_tab_oam_only(old_tab, 0U);
	s6_apply_tab_oam_only(new_tab, 1U);
	s6_wait_vbl_lead();
	refresh_OAM();
	s6_commit_tab_pair(old_tab, new_tab);
	s6_end_vbl_lead();
}

static void s6_stage_keycaps_oam(const UINT8 *k_in)
{
	static const UINT8 slot_base[3] = { 0U, 40U, 80U };
	static const UINT8 key_tile[5]  = {
		S4_TILE_KEY_A, S4_TILE_KEY_B, S4_TILE_KEY_SE, S4_TILE_KEY_ST, S4_TILE_KEY_LR
	};
	static const UINT8 key_obp[5]   = { 6U, 1U, 7U, 0U, 7U };
	UINT8 s, kid, oam_slot;

	for (s = 0U; s < 3U; s++)
	{
		kid = k_in[s];
		oam_slot = (UINT8)(25U + (s << 1));
		if (kid >= 5U)
		{
			shadow_OAM[oam_slot].y = 0U;
			shadow_OAM[(UINT8)(oam_slot + 1U)].y = 0U;
		}
		else
		{
			UINT8 obp = (kid == 4U && k_in[2] == 2U) ? 1U : key_obp[kid];
			UINT8 dx  = (kid >= 2U) ? 1U : 4U;
			s6_place_spr2(oam_slot, (UINT8)(slot_base[s] + dx), 133U, key_tile[kid], obp);
		}
	}
}

static void s6_place_keycap_dmg(UINT8 key_slot, UINT8 key_id)
{
	static const UINT8 slot_tx[3] = { 0U, 5U, 10U };
	UINT8 oam_slot = (UINT8)(25U + (key_slot << 1));
	UINT8 tx = slot_tx[key_slot];
	UINT8 r;
	UINT16 row_base;

	shadow_OAM[oam_slot].y = 0U;
	shadow_OAM[(UINT8)(oam_slot + 1U)].y = 0U;
	for (r = 0U; r < 9U; r++)
	{
		row_base = zh_ytab2[(UINT8)(133U + r)];
		s4_dst = (UINT16)(row_base + ((UINT16)tx << 4));
		s4_p0 = (key_id < 5U) ? 0xFFU : 0x00U;
		s4_p1 = 0x00U;
		s4_cnt = 1U;
		s4_vram_set2();
		s4_dst = (UINT16)(row_base + ((UINT16)(tx + 1U) << 4));
		s4_p0 = 0x00U;
		s4_cnt = 1U;
		s4_vram_set2();
	}
}

static void s6_blast_bar_cols(const UINT8 *src, UINT8 ncols, UINT8 start_tx)
{
	UINT8 r, c, b;
	UINT16 row_base;

	for (r = 0U; r < 10U; r++)
	{
		row_base = zh_ytab2[(UINT8)(132U + r)];
		for (c = 0U; c < ncols; c++)
		{
			b = src[(UINT8)(r * ncols + c)];
			s4_dst = (UINT16)(row_base + ((UINT16)(start_tx + c) << 4));
			s4_p0  = b;
			s4_p1  = b;
			s4_cnt = 1U;
			s4_vram_set2();
		}
	}
}

void s4_update_bottom_count(UINT16 idx, UINT16 total) __banked
{
	UINT8 buf40[40];
	UINT8 m = (UINT8)(s4_cur_bar_key & 0x7FU);

	s4_ensure_gfx();
	if (s4_bar_frame_drawn && idx == s4_cur_idx && total == s4_cur_tot)
		return;

	s6_stage_bar_cnt_b(idx, total, s6_is_paged_bar_b(m), buf40);
	s4_src = (UINT16)buf40;
	s6_blast_bar_cnt4_asm();
	s4_cur_idx = idx;
	s4_cur_tot = total;
}

static void s6_ensure_bar_frame(void)
{
	if (s4_bar_frame_drawn) return;
	if (cgb_mode)
	{
		s4_attr_rect_in(0U,  16U, 19U, 17U, 3U);
		s4_attr_rect_in(0U,  16U, 1U,  17U, 4U);
		s4_attr_rect_in(5U,  16U, 6U,  17U, 4U);
		s4_attr_rect_in(10U, 16U, 11U, 17U, 4U);
	}
	s4_rect_in(0U, 128U, 159U, 129U, cgb_mode ? 1U : 0U);
	s4_rect_in(0U, 130U, 159U, 130U, 2U);
	s4_rect_in(0U, 131U, 159U, 143U, 0U);
	s4_bar_frame_drawn = 1U;
	s4_reset_bar_cache();
}

static UINT8 s6_prep_bottom_bar_into(UINT8 bar_mode, UINT16 idx, UINT16 total, UINT8 *k_out, UINT8 *bar_out200)
{
	UINT8 is_sub = 0U;
	UINT8 bar_key;

	if (bar_mode == 0xFFU) return 0U;
	if (!s4_bar_frame_drawn)
		s6_ensure_bar_frame();

	if (bar_mode == S4_BAR_MEDIA)
	{
		is_sub = 0x80U;
	}
	else if (bar_mode == S4_BAR_SD && !v8_at_file_root_b())
	{
		is_sub = 0x80U;
	}
	bar_key = (UINT8)(bar_mode | is_sub);

	if (bar_key == s4_cur_bar_key)
	{
		if (idx == s4_cur_idx && total == s4_cur_tot)
			return 0U;
		s6_stage_bar_cnt_b(idx, total, s6_is_paged_bar_b((UINT8)(s4_cur_bar_key & 0x7FU)), bar_out200);
		s4_cur_idx = idx;
		s4_cur_tot = total;
		return 1U;
	}

	s6_build_full_bar_b(bar_mode, bar_key, is_sub, idx, total, k_out, bar_out200);
	s4_cur_bar_key = bar_key;
	s4_cur_idx = idx;
	s4_cur_tot = total;
	return 2U;
}

static void s6_flush_bottom_bar_buf(UINT8 action, const UINT8 *k_in, const UINT8 *bar200)
{
	if (action == 0U) return;
	if (action == 1U)
	{
		s4_src = (UINT16)bar200;
		s6_blast_bar_cnt4_asm();
		return;
	}
	if (cgb_mode)
	{
		if (LY_REG >= 104U && LY_REG < 143U)
		{
			while (LY_REG < 143U) {}
		}
		s6_stage_keycaps_oam(k_in);
		s6_sync_oam_range(25U, 30U);
		s4_src  = (UINT16)bar200;
		zh_fa_y = 132U;
		s6_blast_book20_10_asm();
		return;
	}
	{ UINT8 ki; for (ki = 0U; ki < 3U; ki++) s6_place_keycap_dmg(ki, k_in[ki]); }
	s6_sync_oam_range(25U, 30U);
	s6_blast_bar_cols(&bar200[0],   3U, 2U);
	s6_blast_bar_cols(&bar200[30],  3U, 7U);
	s6_blast_bar_cols(&bar200[60],  4U, 12U);
	s6_blast_bar_cols(&bar200[100], 4U, 16U);
}

UINT8 s6_prep_wav_bar_live_b(UINT8 bar_mode, UINT16 idx, UINT16 total, UINT8 *bar_out200) __banked
{
	UINT8 keys3[3];
	UINT8 act;
	s4_ensure_gfx();
	act = s6_prep_bottom_bar_into(bar_mode, idx, total, keys3, bar_out200);
	if (act == 2U && cgb_mode)
		s6_stage_keycaps_oam(keys3);
	return act;
}

void s4_update_bottom_bar(UINT8 bar_mode, UINT16 idx, UINT16 total) __banked
{
	UINT8 keys3[3];
	UINT8 bar200[200];
	UINT8 act;

	s4_ensure_gfx();
	act = s6_prep_bottom_bar_into(bar_mode, idx, total, keys3, bar200);
	if (act == 0U) return;
	if (act == 2U && !cgb_mode) wait_vbl_done();
	s6_flush_bottom_bar_buf(act, keys3, bar200);
}

/* Book Reader Bookmark Ribbon B (7x9 Warm-Gold Swallowtail Ribbon at x=7, y=19 in OAM[36]) */
void s6_place_book_bmk(UINT8 show) __banked
{
	s4_ensure_gfx();
	if (show)
	{
		if (cgb_mode)
		{
			s4_rect_in(9U, 21U, 11U, 21U, 1U);
			s6_place_spr1(36U, 7U, 19U, S4_TILE_BMK_GOLD, 5U);
			SHOW_SPRITES;
			s6_hw_oam_sync(36U);
		}
		else
		{
			s4_rect_in(7U, 19U, 13U, 27U, 3U);
			s4_rect_in(9U, 21U, 11U, 21U, 0U);
		}
	}
	else
	{
		shadow_OAM[36].y = 0U;
		s6_hw_oam_sync(36U);
	}
}

/* Fast ASM 20-tile x 10-scanline book/header blaster (x=0..159, 1-frame page turn!) */
void s6_blast_book20_10(const UINT8 *buf200, UINT8 y) __banked
{
	s4_ensure_gfx();
	s4_src  = (UINT16)buf200;
	zh_fa_y = y;
	s6_blast_book20_10_asm();
}

void s6_place_music_sprites(UINT8 paused, UINT8 knob_x) __banked
{
	s4_ensure_gfx();
	if (paused)
		s6_place_spr1(32U, 76U, 115U, S4_TILE_PAUSE7, 5U);
	else
		s6_place_spr1(32U, 77U, 115U, S4_TILE_PLAY6, 5U);

	s6_place_spr1(33U, knob_x, 103U, S4_TILE_KNOB4, 5U);
	SHOW_SPRITES;
	s6_hw_oam_sync(32U);
	s6_hw_oam_sync(33U);
}

void s4_vram_bar_span_b(UINT8 y0, UINT8 y1, UINT16 t_off, UINT8 p0, UINT8 p1) __banked
{
	UINT8 y;
	s4_p0  = p0;
	s4_p1  = p1;
	s4_cnt = 1U;
	for (y = y0; y < y1; y++)
	{
		s4_dst = (UINT16)(zh_ytab2[y] + t_off);
		s4_vram_set2();
	}
}

void s4_clear_left_panel(void) __banked
{
	s4_ensure_gfx();
	s6_hide_row_sprites_in();
	s4_reset_icon_sb_cache();
	s4_attr_rect_in(0U, 2U, 19U, 15U, 0U);
	if (s4_panel_mode != S4_PM_BLANK)
	{
		s6_restore_y16_divider(s4_shell_tab);
		s4_rect_in(0U, 16U, 159U, 127U, 0U);
		s4_panel_mode = S4_PM_BLANK;
	}
}

void s4_redraw_top_tabs_only(UINT8 active_tab) __banked
{
	UINT8 vis = (active_tab < 4U) ? cfg_tab_vis[active_tab] : 0U;
	s4_ensure_gfx();
	s6_draw_all_tabs(vis);
	s4_shell_tab = vis;
}

void s4_draw_shell(UINT8 active_tab, UINT8 bar_mode, UINT16 idx, UINT16 total) __banked
{
	if (active_tab < 4U) active_tab = cfg_tab_vis[active_tab];
	s4_ensure_gfx();
	SHOW_SPRITES;

	if (s4_shell_tab == 0xFFU)
	{
		s4_bar_frame_drawn = 0U;
		s4_reset_icon_sb_cache();
		s6_hide_body_sprites();
		s4_attr_rect_in(0U, 2U, 19U, 15U, 0U);
		s4_rect_in(0U, 17U, 159U, 127U, 0U);

		s6_draw_all_tabs(active_tab);
		s4_update_bottom_bar(bar_mode, idx, total);
		s4_shell_tab = active_tab;
		s4_panel_mode = S4_PM_BLANK;
		return;
	}

	if (s4_shell_tab != active_tab)
		s6_switch_top_tab(active_tab);
	s4_update_bottom_bar(bar_mode, idx, total);
	s4_panel_mode = S4_PM_DIRTY;
}

void s4_prepare_list_shell(UINT8 active_tab, UINT8 bar_mode, UINT16 idx, UINT16 total) __banked
{
	if (s4_shell_tab == 0xFFU)
	{
		s4_draw_shell(active_tab, bar_mode, idx, total);
		return;
	}
	s4_defer_tab = (active_tab < 4U) ? cfg_tab_vis[active_tab] : active_tab;
	s4_defer_bar = bar_mode;
	s4_defer_idx = idx;
	s4_defer_tot = total;
}
