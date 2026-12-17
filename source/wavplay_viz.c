/* ============================================================================
   wavplay_viz.c  -  Bank 2 6-Style Real-Time WAV Visualizer Engine (v7.7)
     - 6 Low-Saturation Menu-Harmonized RGB555 Palettes (Dark/Light/Piano + OBP5)
     - Style 0: 经典镜像柱状图 (16-Bar Beveled Spectrum + Water Reflection)
     - Style 1: 峰值浮标 LED 格栅 (Segmented Hi-Fi LED Grid + Gravity Peak-Hold)
     - Style 2: 复古双表盘 VU 指针 (Twin Stereo Analog VU Needle Meters)
     - Style 3: 点阵光立方涟漪 (21x9 Jewel-LED Matrix + 360-deg Bass Shockwaves)
     - Style 4: Dispatches to Bank 41 `wavplay_cas.c` (6 Chronological Era Cassettes)
     - Style 5: 律动钢琴音阶卷帘 (18-Key Ivory/Ebony Piano + SVBK Look-Ahead Notes)
     - Silicon-Strict VBlank 16-Tile Per-Row GDMA + Mode-0 HBlank Fallback (0 Violations)
   ========================================================================== */

#include <gb/gb.h>
#include <gb/cgb.h>
#include <string.h>

#pragma bank 53

#include "ezgb_hw.h"
#include "main.h"
#include "ezcfg.h"
#include "ui_zh.h"
#include "s4_assets.h"
#include "theme_wp.h"
#include "wavplay_viz.h"
#include "midplay.h"

#include "wavplay_viz_data.inc"

extern const UINT8 ASC_DATA[1536];
extern UINT8 cgb_mode;
extern UINT8 zh_gbuf[24];
extern UINT8 s4_page_buf[1808];
extern UINT8 th_bgp0_8[8];
extern UINT8 zh_punct_in(UINT8 c1, UINT8 c2);
extern UINT16 zh_glyph_in(UINT8 c1, UINT8 c2, UINT8 *page);
extern void wav_fmt_mmss_b(UINT16 sec, UINT8 *out6) __banked;

/* Persistent session state across tracks (< 40B WRAM total) */
UINT8  wav_viz_style = 0U;
UINT8  wav_viz_dv    = 1U;
UINT8  wav_viz_canvas_only = 0U;
UINT8  wav_viz_pal   = 0U;
UINT8  wav_cas_era   = 0U;
UINT8  wav_ui_paused = 0U;
UINT8  wav_ui_px     = 0U;
UINT16 wav_ui_sec    = 0U;
UINT8  wav_pal24[24];

/* Compact runtime animation state inside Bank 2 (16B peaks + 16B hold + 12B scalars = 44B) */
#define viz_peaks ((UINT8 *)0xBE00U)
#define viz_hold  ((UINT8 *)0xBE10U)
static UINT8 viz_vu_l, viz_vu_r, viz_pk_l, viz_pk_r, viz_hold_l, viz_hold_r, viz_tick;
static UINT8 s_vu_pl = 0xFFU, s_vu_pr = 0xFFU, s_vu_pkl = 0xFFU, s_vu_pkr = 0xFFU;
static UINT8 viz_rip_r[3], viz_rip_cd, viz_kick_env, viz_prev_bass;
static UINT8  pno_head;
static UINT32 s_pno_prev_w = 0xFFFFFFFFUL;
static UINT16 s_pno_prev_b = 0xFFFFU;
static UINT8  pno_last_note, pno_note_rem, pno_last_bass, pno_bass_rem;
static UINT16 viz_look_pkts = 256U;

/* Piano 32-row circular note roll stored in idle SRAM Bank 30 0xBA00..0xBAFF!
   - 0xBA00..0xBA7F: 32 x UINT32 white-key bitmasks (bits 0..17)
   - 0xBA80..0xBABF: 32 x UINT16 black-key bitmasks (bits 0..11) */
#define PNO_WMASK_PTR ((UINT32 *)0xBA00U)
#define PNO_BMASK_PTR ((UINT16 *)0xBA80U)

/* ============================================================================
   1. Mode-0 / VBlank Silicon-Strict 16-Col (`tx=2..17`) Frame Committer
   ========================================================================== */

/* Copy 256 bytes (16 tiles = 1 row) from `src` (DE) to VRAM `dst` (BC) in 64 x 4-byte
   Mode-0/1 bursts (< 56 dots in CGB 2x, < 112 dots in DMG 1x -> 0 Mode-3 violations!). */
static void wav_copy_256_m0_asm(const UINT8 *src, UINT16 dst) __naked
{
	(void)src;
	(void)dst;
	__asm
	ld	h, b
	ld	l, c
	ld	b, #64
00001$:
	di
	ldh	a, (0x44)
	cp	a, #144
	jr	C, 00002$
	cp	a, #153
	jr	C, 00004$
00002$:
00003$:
	ldh	a, (0x41)
	and	a, #0x03
	cp	a, #0x03
	jr	Z, 00005$
	ei
	nop
	di
	jr	00003$
00005$:
	ldh	a, (0x41)
	and	a, #0x03
	jr	NZ, 00005$
00004$:
	ld	a, (de)
	inc	de
	ld	(hl+), a
	ld	a, (de)
	inc	de
	ld	(hl+), a
	ld	a, (de)
	inc	de
	ld	(hl+), a
	ld	a, (de)
	inc	de
	ld	(hl+), a
	ei
	dec	b
	jr	NZ, 00001$
	ret
	__endasm;
}

/* Silicon-safe CGB-2x 32-byte-per-HBlank 2-Block Mode-0/1 GDMA copier (8 scanlines/row = 4x faster, 112 dots < 167 min Mode0+2 -> 0 Mode-3 violations!) */
static void wav_copy_256_m0_cgb2x_asm(const UINT8 *src, UINT16 dst) __naked
{
	(void)src;
	(void)dst;
	__asm
	ld	h, b
	ld	l, c
	ld	b, #8
00011$:
	di
	ldh	a, (0x44)
	cp	a, #144
	jr	C, 00013$
	cp	a, #153
	jr	C, 00014$
00013$:
	ldh	a, (0x41)
	and	a, #0x03
	cp	a, #0x03
	jr	Z, 00015$
	ei
	nop
	di
	jr	00013$
00015$:
	ldh	a, (0x41)
	and	a, #0x03
	jr	NZ, 00015$
00014$:
	ld	a, d
	ldh	(0x51), a
	ld	a, e
	ldh	(0x52), a
	ld	a, h
	and	a, #0x1F
	ldh	(0x53), a
	ld	a, l
	ldh	(0x54), a
	ld	a, #1
	ldh	(0x55), a
	ei
	ld	a, e
	add	a, #32
	ld	e, a
	jr	NC, 00016$
	inc	d
00016$:
	ld	a, l
	add	a, #32
	ld	l, a
	jr	NC, 00017$
	inc	h
00017$:
	dec	b
	jr	NZ, 00011$
	ret
	__endasm;
}

/* Zero-overhead ASM VBlank GDMA row blaster: A = nrows, DE = vdst (`0xA000` src_hi).
   Returns remaining rows (`0..nrows`) in A that didn't fit in LY=144..151! */
/* Copy ONLY line 0 (2 bytes x 16 tiles = 32B, `y=96`) of row 7 (`0xA700` -> `vdst`) in 4 Mode-0 bursts (~900 MC, 0 Mode-3 viol)! */
static void wav_copy_row7_line0_m0_asm(UINT16 vdst) __naked
{
	(void)vdst;
	__asm
	push	bc
	ld	h, #0xA7
	ld	l, #0x00
	ld	b, #4
00031$:
	di
	ldh	a, (0x44)
	cp	a, #144
	jr	C, 00032$
	cp	a, #153
	jr	C, 00034$
00032$:
00033$:
	ldh	a, (0x41)
	and	a, #0x03
	cp	a, #0x03
	jr	Z, 00035$
	ei
	nop
	di
	jr	00033$
00035$:
	ldh	a, (0x41)
	and	a, #0x03
	jr	NZ, 00035$
00034$:
	; Copy 4 tiles top scanline (4 x 2B = 8B = 46 MC < 87 dots Mode 0!)
	ld	a, (hl+)
	ld	(de), a
	inc	e
	ld	a, (hl)
	ld	(de), a
	ld	a, l
	add	a, #15
	ld	l, a
	ld	a, e
	add	a, #15
	ld	e, a
	jr	NC, 00036$
	inc	d
00036$:
	ld	a, (hl+)
	ld	(de), a
	inc	e
	ld	a, (hl)
	ld	(de), a
	ld	a, l
	add	a, #15
	ld	l, a
	ld	a, e
	add	a, #15
	ld	e, a
	jr	NC, 00037$
	inc	d
00037$:
	ld	a, (hl+)
	ld	(de), a
	inc	e
	ld	a, (hl)
	ld	(de), a
	ld	a, l
	add	a, #15
	ld	l, a
	ld	a, e
	add	a, #15
	ld	e, a
	jr	NC, 00038$
	inc	d
00038$:
	ld	a, (hl+)
	ld	(de), a
	inc	e
	ld	a, (hl)
	ld	(de), a
	ld	a, l
	add	a, #15
	ld	l, a
	ld	a, e
	add	a, #15
	ld	e, a
	jr	NC, 00039$
	inc	d
00039$:
	ei
	dec	b
	jr	NZ, 00031$
	pop	bc
	ret
	__endasm;
}

static UINT8 wav_gdma_src_hi;
static UINT8 wav_gdma_src_lo;
static UINT8 wav_gdma_blast_vbl_asm(UINT8 nrows, UINT16 vdst) __naked
{
	(void)nrows;
	(void)vdst;
	__asm
	push	bc
	ld	b, a
	ld	a, (_wav_gdma_src_hi)
	ld	c, a
	ld	h, d
	ld	l, e
	ld	de, #320
	ld	a, (_wav_gdma_src_lo)
	ldh	(0x52), a
00050$:
	di
	ldh	a, (0x44)
	cp	a, #144
	jr	C, 00055$
	cp	a, #152
	jr	NC, 00055$
	ld	a, c
	ldh	(0x51), a
	ld	a, h
	and	a, #0x1F
	ldh	(0x53), a
	ld	a, l
	ldh	(0x54), a
	ld	a, #15
	ldh	(0x55), a
	ei
	inc	c
	add	hl, de
	dec	b
	jr	NZ, 00050$
	xor	a, a
	pop	bc
	ret
00055$:
	ei
	ld	a, b
	pop	bc
	ret
	__endasm;
}

void wav_viz_commit_16col_b(UINT8 ty0, UINT8 nrows) __banked
{
	UINT16 vdst = (UINT16)(0x8120U + (UINT16)ty0 * 320U);
	UINT16 ssrc = 0xA000U;
	UINT8  r, rem;

	hw_set_page(A000Address_SRAM);
	HW_BANK = S6_UI_SRAM_BANK;

	if (cgb_mode)
	{
		UINT8 ly_in   = LY_REG;
		UINT8 safe_ly = (ty0 >= 5U) ? (UINT8)((ty0 << 3) - 10U) : 12U;
		/* Zero-Penalty Raster-Ahead & VBlank Hybrid Commit:
		   - If arriving in active display LY=(safe_ly+1)..143: sync cleanly to LY=144 VBlank for 1-line GDMA!
		   - If arriving at LY=144..153 or LY=0..safe_ly (10+ scanlines ahead of ty0*8 raster beam, advancing 1 row per 8 lines):
		     commit IMMEDIATELY with 0 tearing instead of spinning 115..145 empty scanlines for next VBlank! */
		if (ly_in <= safe_ly || ly_in >= 152U)
		{
			rem = nrows;
		}
		else
		{
			UINT8 saved_ie;
			if (ly_in < 143U)
			{
				while (LY_REG < 143U) {}
			}
			__asm__("di");
			saved_ie = IE_REG;
			IE_REG = (UINT8)(saved_ie & (UINT8)~VBL_IFLAG);
			__asm__("ei");
			{
				UINT8 *w1k = (UINT8 *)(((UINT16)s4_page_buf + 255U) & 0xFF00U);
				UINT8  v_n = (nrows > 4U) ? 4U : nrows;
				memcpy(w1k, (const void *)0xA000U, (UINT16)v_n << 8);
				wav_gdma_src_hi = (UINT8)((UINT16)w1k >> 8);
				wav_gdma_src_lo = (UINT8)((UINT16)w1k);
				if (LY_REG < 144U)
				{
					while (LY_REG < 144U && LY_REG >= 142U) {}
				}
				rem = (UINT8)((nrows - v_n) + wav_gdma_blast_vbl_asm(v_n, vdst));
			}
			__asm__("di");
			IE_REG = saved_ie;
			__asm__("ei");
		}
		if (rem != 0U)
		{
			UINT8 *w256 = (UINT8 *)(((UINT16)s4_page_buf + 255U) & 0xFF00U);
			UINT8 done = (UINT8)(nrows - rem);
			ssrc = (UINT16)(0xA000U + ((UINT16)done << 8));
			vdst = (UINT16)(vdst + (UINT16)done * 320U);
			for (r = 0U; r < rem; r++)
			{
				if (ssrc == 0xA700U && wav_viz_style == WAV_STYLE_CUBERIP)
					wav_copy_row7_line0_m0_asm(vdst);
				else if (KEY1_REG & 0x80U)
				{
					memcpy(w256, (const void *)ssrc, 256U);
					wav_copy_256_m0_cgb2x_asm(w256, vdst);
				}
				else
					wav_copy_256_m0_asm((const UINT8 *)ssrc, vdst);
				ssrc = (UINT16)(ssrc + 256U);
				vdst = (UINT16)(vdst + 320U);
			}
		}
	}
	else
	{
		for (r = 0U; r < nrows; r++)
		{
			wav_copy_256_m0_asm((const UINT8 *)ssrc, vdst);
			ssrc = (UINT16)(ssrc + 256U);
			vdst = (UINT16)(vdst + 320U);
		}
	}

	HW_BANK = 0U;
	hw_set_page(A000Address_TF);
}

/* ============================================================================
   2. Low-Saturation Palette Sync (`BGP5`, `BGP6`, `OBP5`) & Live VBlank Apply
   ========================================================================== */

/* ============================================================================
   3. Full-Body `20x14` (`0xA000`) Initial Stager for All 6 Styles
   ========================================================================== */

/* Unpack split-plane RLE (`18` cols `tx=1..18`, starting at `ty=5`) into `20`-col `0xA000` */
static void viz_unpack_plane18_20(const UINT8 *rle, UINT8 plane_odd)
{
	UINT8 *dst = (UINT8 *)(0xA000U + 3U * 320U + 16U + plane_odd);
	UINT8 col_rem = 144U;
	UINT8 tag, cnt, val;

	while ((tag = *rle++) != 0U)
	{
		if (tag <= 0x7FU)
		{
			cnt = tag;
			while (cnt--)
			{
				*dst = *rle++;
				dst += 2;
				if (--col_rem == 0U) { dst += 32; col_rem = 144U; }
			}
		}
		else
		{
			cnt = (UINT8)((tag - 0x80U) + 2U);
			val = *rle++;
			while (cnt--)
			{
				*dst = val;
				dst += 2;
				if (--col_rem == 0U) { dst += 32; col_rem = 144U; }
			}
		}
	}
}

static void viz_sram20_px(UINT8 x, UINT8 y, UINT8 col)
{
	UINT8 *p = (UINT8 *)(0xA000U + (UINT16)((UINT8)(y >> 3) - 2U) * 320U + ((UINT16)(x >> 3) << 4) + (UINT8)((y & 7U) << 1));
	UINT8 bit = (UINT8)(0x80U >> (x & 7U));
	if (col & 1U) p[0] |= bit; else p[0] &= (UINT8)~bit;
	if (col & 2U) p[1] |= bit; else p[1] &= (UINT8)~bit;
}

static void viz_sram20_hline(UINT8 x0, UINT8 x1, UINT8 y, UINT8 col)
{
	UINT8 *tr = (UINT8 *)(0xA000U + (UINT16)((UINT8)(y >> 3) - 2U) * 320U + (UINT8)((y & 7U) << 1));
	UINT8 tc0 = (UINT8)(x0 >> 3), tc1 = (UINT8)(x1 >> 3), tc;
	UINT8 lm  = (UINT8)(0xFFU >> (x0 & 7U));
	UINT8 rm  = (UINT8)(0xFFU << (7U - (x1 & 7U)));
	for (tc = tc0; tc <= tc1; tc++)
	{
		UINT8 m = 0xFFU;
		UINT8 *p;
		if (tc == tc0) m &= lm;
		if (tc == tc1) m &= rm;
		p = &tr[(UINT16)tc << 4];
		if (col & 1U) p[0] |= m; else p[0] &= (UINT8)~m;
		if (col & 2U) p[1] |= m; else p[1] &= (UINT8)~m;
	}
}

static void viz_sram20_or_glyph(UINT8 x, UINT8 y, UINT8 gh, UINT8 bpr, const UINT8 *g, UINT8 col)
{
	UINT8 tc  = (UINT8)(x >> 3);
	UINT8 sh  = (UINT8)(x & 7U);
	UINT8 inv = (UINT8)(8U - sh);
	UINT8 r, b0, b1, m0, m1, m2;

	for (r = 0U; r < gh; r++)
	{
		UINT8 py = (UINT8)(y + r);
		UINT8 *tr;
		if (py < 16U || py >= 128U) continue;
		b0 = (bpr == 1U) ? g[r] : g[(UINT8)(r << 1)];
		b1 = (bpr == 1U) ? 0U   : g[(UINT8)((r << 1) + 1U)];
		if (!(b0 | b1)) continue;
		if (sh == 0U) { m0 = b0; m1 = b1; m2 = 0U; }
		else
		{
			m0 = (UINT8)(b0 >> sh);
			m1 = (UINT8)((UINT8)(b0 << inv) | (UINT8)(b1 >> sh));
			m2 = (UINT8)(b1 << inv);
		}
		tr = (UINT8 *)(0xA000U + (UINT16)((UINT8)(py >> 3) - 2U) * 320U + (UINT8)((py & 7U) << 1));
		if (m0 && tc < 20U) { if (col & 1U) tr[(UINT16)tc << 4] |= m0; if (col & 2U) tr[((UINT16)tc << 4) + 1U] |= m0; }
		if (m1 && (UINT8)(tc + 1U) < 20U) { if (col & 1U) tr[(UINT16)(tc + 1U) << 4] |= m1; if (col & 2U) tr[((UINT16)(tc + 1U) << 4) + 1U] |= m1; }
		if (m2 && (UINT8)(tc + 2U) < 20U) { if (col & 1U) tr[(UINT16)(tc + 2U) << 4] |= m2; if (col & 2U) tr[((UINT16)(tc + 2U) << 4) + 1U] |= m2; }
	}
}

static void viz_sram20_text10(UINT8 x, UINT8 y, const UINT8 *s, UINT8 col, UINT8 x_limit)
{
	UINT8 c1, c2, pa;
	while (*s)
	{
		c1 = *s++;
		if (c1 < 0x80U)
		{
			if ((UINT8)(x + 6U) > x_limit) break;
			if (c1 >= 0x20U && c1 <= 0x7EU)
				viz_sram20_or_glyph(x, y, 10U, 1U, &S4_ASC10[(UINT16)(c1 - 0x20U) * 10U], col);
			x = (UINT8)(x + 6U);
			continue;
		}
		if (*s == 0U) break;
		c2 = *s++;
		pa = zh_punct_in(c1, c2);
		if (pa != 0U)
		{
			if ((UINT8)(x + 6U) > x_limit) break;
			if (pa >= 0x20U && pa <= 0x7EU)
				viz_sram20_or_glyph(x, y, 10U, 1U, &S4_ASC10[(UINT16)(pa - 0x20U) * 10U], col);
			x = (UINT8)(x + 6U);
			continue;
		}
		if ((UINT8)(x + 10U) > x_limit) break;
		if (zh_fetch10(c1, c2, zh_gbuf))
			viz_sram20_or_glyph(x, y, 10U, 2U, zh_gbuf, col);
		x = (UINT8)(x + 10U);
	}
}

static void viz_sram20_text12(UINT8 x, UINT8 y, const UINT8 *s, UINT8 col, UINT8 x_limit)
{
	UINT8 c1, c2, pa, page;
	UINT16 off;
	while (*s)
	{
		c1 = *s++;
		if (c1 < 0x80U)
		{
			if ((UINT8)(x + 6U) > x_limit) break;
			viz_sram20_or_glyph(x, y, 12U, 1U, &ASC_DATA[(UINT16)c1 * 12U], col);
			x = (UINT8)(x + 6U);
			continue;
		}
		if (*s == 0U) break;
		c2 = *s++;
		pa = zh_punct_in(c1, c2);
		if (pa != 0U)
		{
			if ((UINT8)(x + 6U) > x_limit) break;
			viz_sram20_or_glyph(x, y, 12U, 1U, &ASC_DATA[(UINT16)pa * 12U], col);
			x = (UINT8)(x + 6U);
			continue;
		}
		if ((UINT8)(x + 12U) > x_limit) break;
		off = zh_glyph_in(c1, c2, &page);
		if (off != 0xFFFFU)
		{
			zh_fetch(page, off, zh_gbuf);
			viz_sram20_or_glyph(x, y, 12U, 2U, zh_gbuf, col);
		}
		x = (UINT8)(x + 12U);
	}
}

static void viz_stage_progress_sram20(UINT8 px)
{
	UINT8 is_dark = (UINT8)(cfg_theme == 1U);
	UINT8 sy;
	if (px > 133U) px = 133U;

	if (wav_viz_style == WAV_STYLE_PIANO)
	{
		UINT8 tr_in = is_dark ? 0U : 1U;
		for (sy = 105U; sy <= 108U; sy++)
			viz_sram20_hline(12U, 147U, sy, 2U);
		viz_sram20_hline(13U, 146U, 106U, tr_in);
		viz_sram20_hline(13U, 146U, 107U, tr_in);
		if (px > 0U)
		{
			UINT8 x1 = (UINT8)(12U + px);
			for (sy = 105U; sy <= 108U; sy++)
				viz_sram20_hline(12U, x1, sy, 2U);
			viz_sram20_hline(13U, x1, 106U, 1U);
		}
	}
	else if (wav_viz_style == WAV_STYLE_CASSETTE)
	{
		UINT8 dark_let = (UINT8)(wav_cas_era == 2U);
		UINT8 bf = dark_let ? 3U : 2U;
		UINT8 bh = dark_let ? 2U : 1U;
		UINT8 tr_in = is_dark ? 0U : bh;
		for (sy = 105U; sy <= 108U; sy++)
			viz_sram20_hline(12U, 147U, sy, bf);
		viz_sram20_hline(13U, 146U, 106U, tr_in);
		viz_sram20_hline(13U, 146U, 107U, tr_in);
		if (px > 0U)
		{
			UINT8 x1 = (UINT8)(12U + px);
			for (sy = 105U; sy <= 108U; sy++)
				viz_sram20_hline(12U, x1, sy, bf);
			viz_sram20_hline(13U, x1, 106U, bh);
		}
	}
	else
	{
		for (sy = 105U; sy <= 108U; sy++)
			viz_sram20_hline(12U, 147U, sy, 1U);
		if (px > 0U)
		{
			UINT8 x1 = (UINT8)(13U + px);
			viz_sram20_hline(13U, x1, 105U, 2U);
			for (sy = 106U; sy <= 108U; sy++)
				viz_sram20_hline(13U, x1, sy, 3U);
		}
	}
}

void wav_viz_reset_dyn_b(void) __banked
{
	UINT8 i;
	if (wav_viz_style != WAV_STYLE_CASSETTE)
	{
		HW_BANK = S6_UI_SRAM_BANK;
		hw_set_page(A000Address_SRAM);
		for (i = 0U; i < 16U; i++) { viz_peaks[i] = 1U; viz_hold[i] = 0U; }
		HW_BANK = 0U;
		hw_set_page(A000Address_TF);
	}
	viz_vu_l = 0U; viz_vu_r = 0U; viz_pk_l = 0U; viz_pk_r = 0U;
	viz_hold_l = 0U; viz_hold_r = 0U; viz_tick = 0U;
	s_vu_pl = 0xFFU; s_vu_pr = 0xFFU; s_vu_pkl = 0xFFU; s_vu_pkr = 0xFFU;
	viz_rip_r[0] = 0U; viz_rip_r[1] = 0U; viz_rip_r[2] = 0U;
	viz_rip_cd = 0U; viz_kick_env = 0U; viz_prev_bass = 1U;
	s_pno_prev_w = 0xFFFFFFFFUL;
	s_pno_prev_b = 0xFFFFU;
	pno_last_note = 0xFFU; pno_note_rem = 0U;
	pno_last_bass = 0xFFU; pno_bass_rem = 0U;
}

static void viz_zero_a000_pages_asm(UINT8 pages) __naked;
void wav_viz_stage_body_b(const UINT8 *title, const UINT8 *tot_mmss, UINT8 *attr_buf448) __banked
{
	UINT8 *box_buf     = &s4_page_buf[480];
	UINT8 *title_local = &s4_page_buf[590];
	UINT8 *el_buf      = &s4_page_buf[654];
	UINT8 *tot_local   = &s4_page_buf[662];
	UINT8 i, r_i, sy, c;

	if (wav_viz_canvas_only != 1U)
	{
		strncpy((char *)title_local, (const char *)title, 62U);
		title_local[62] = 0U;
		if (wav_viz_canvas_only == 0U)
		{
			strncpy((char *)tot_local, (const char *)tot_mmss, 7U);
			tot_local[7] = 0U;
			wav_fmt_mmss_b(wav_ui_sec, el_buf);
		}
	}

	if (wav_viz_style >= WAV_STYLE_COUNT) wav_viz_style = 0U;
	wav_viz_sync_pal24_b();

	wav_viz_reset_dyn_b();

	/* Fill CGB 20x14 body attribute map (`ty=2..15` -> `r_i=0..13`) */
	if (cgb_mode && attr_buf448)
	{
		memset(attr_buf448, 0, 448U);
		if (wav_viz_style == WAV_STYLE_CASSETTE)
		{
			/* ty=2..12 (`r_i=0..10`) all BGP6, EXCEPT `ty=3..4, tx=1..3` (`r_i=1..2`) BGP5! */
			for (r_i = 0U; r_i <= 10U; r_i++)
				memset(&attr_buf448[(UINT16)r_i * 32U], 6U, 20U);
			memset(&attr_buf448[1U * 32U + 1U], 5U, 3U);
			memset(&attr_buf448[2U * 32U + 1U], 5U, 3U);
			/* ty=13 (`r_i=11`, progress bar): tx=1..18 BGP5 */
			memset(&attr_buf448[11U * 32U + 1U], 5U, 18U);
		}
		else
		{
			/* [WAV] badge ty=2..3 (`r_i=0..1`), tx=0..3 -> BGP6 */
			memset(&attr_buf448[0U],  6U, 4U);
			memset(&attr_buf448[32U], 6U, 4U);
			/* Visualizer canvas `ty=5..12` (`r_i=3..10`) + Progress `ty=13` (`r_i=11`), tx=1..18 -> BGP5 */
			for (r_i = 3U; r_i <= 11U; r_i++)
				memset(&attr_buf448[(UINT16)r_i * 32U + 1U], 5U, 18U);
		}
	}

	if (!wav_viz_canvas_only && wav_viz_style != WAV_STYLE_CASSETTE)
	{
		s6_fetch_wav_box(box_buf);
		if (wav_is_midi_mode)
		{
			/* Overlay crisp Color-3 [MID] inside frozen hollow pill border (y=3..7, x=11..24, preserving x=7 & x=28 Color-2 border!) */
			static const UINT8 mid_rows5[15] = {
				0x11U, 0x77U, 0x00U,
				0x1BU, 0x24U, 0x80U,
				0x15U, 0x24U, 0x80U,
				0x11U, 0x24U, 0x80U,
				0x11U, 0x77U, 0x00U
			};
			UINT8 mr;
			for (mr = 0U; mr < 5U; mr++)
			{
				UINT8 *br = &box_buf[(UINT8)((3U + mr) * 8U)];
				const UINT8 *ms = &mid_rows5[(UINT8)(mr * 3U)];
				br[2] = ms[0]; br[3] = ms[0];
				br[4] = ms[1]; br[5] = ms[1];
				br[6] = ms[2]; br[7] = (UINT8)(ms[2] | 0x08U); /* bit 3 (x=28) = Color 2 right border */
			}
		}
	}

	HW_BANK = S6_UI_SRAM_BANK;
	hw_set_page(A000Address_SRAM);
	if (wav_viz_canvas_only == 1U)
		memset((void *)0xA3C0U, 0, 2880U);
	else
		viz_zero_a000_pages_asm((wav_viz_canvas_only == 2U) ? 15U : 18U);

	if (wav_viz_style == WAV_STYLE_CASSETTE)
	{
		/* Bank 41 builds full 20x11 cassette shell + silkscreen title + initial reels & caches 0xB200 */
		HW_BANK = 0U;
		hw_set_page(A000Address_TF);
		wav_cas_stage_full_b(title_local, wav_ui_px);
		HW_BANK = S6_UI_SRAM_BANK;
		hw_set_page(A000Address_SRAM);
	}
	else
	{
		if (!wav_viz_canvas_only)
		{
			for (sy = 0U; sy < 11U; sy++)
			{
				UINT8 py = (UINT8)(21U + sy);
				UINT8 *tr = (UINT8 *)(0xA000U + (UINT16)((UINT8)(py >> 3) - 2U) * 320U + (UINT8)((py & 7U) << 1));
				const UINT8 *sr = &box_buf[(UINT8)(sy * 8U)];
				for (c = 0U; c < 4U; c++)
				{
					tr[(UINT16)c << 4]        = sr[(UINT8)(c << 1)];
					tr[((UINT16)c << 4) + 1U] = sr[(UINT8)((c << 1) + 1U)];
				}
			}
			viz_sram20_text12(33U, 21U, title_local, 3U, 155U);
		}

		/* 2. Style-Specific Static Template & Clean 16-Col Cache (`0xB200..0xB9FF`) */
		if (wav_viz_style == WAV_STYLE_MIRROR)
		{
			viz_sram20_hline(14U, 145U, 76U, 1U);
			for (i = 0U; i < 16U; i++)
			{
				UINT8 x0 = (UINT8)(17U + (UINT8)(i << 3));
				viz_sram20_hline(x0, (UINT8)(x0 + 5U), 75U, 3U);
				viz_sram20_hline(x0, (UINT8)(x0 + 5U), 77U, 2U);
			}
		}
		else if (wav_viz_style == WAV_STYLE_LEDGRID)
		{
			UINT8 seg;
			for (seg = 0U; seg < 14U; seg++)
			{
				UINT8 y_s = (UINT8)(88U - (UINT8)(seg * 3U));
				UINT8 col = (seg == 0U) ? 3U : 1U;
				viz_sram20_hline(17U, 22U, (UINT8)(y_s - 1U), col);
				viz_sram20_hline(17U, 22U, y_s, col);
			}
			viz_sram20_hline(17U, 22U, 91U, 1U);
			viz_sram20_hline(17U, 22U, 92U, 1U);
			for (r_i = 0U; r_i < 7U; r_i++)
			{
				UINT8 *row0 = (UINT8 *)(0xA000U + (UINT16)(3U + r_i) * 320U + 32U);
				for (i = 1U; i < 16U; i++)
					memcpy(&row0[(UINT16)i << 4], row0, 16U);
				memcpy((void *)(0xB200U + ((UINT16)r_i << 8)), row0, 256U);
			}
		}
		else if (wav_viz_style == WAV_STYLE_VUDIAL)
		{
			viz_unpack_plane18_20(WAV_VU_P0_RLE, 0U);
			viz_unpack_plane18_20(WAV_VU_P1_RLE, 1U);
			/* Cache clean 16-col x 6-row (`tx=2..17, ty=6..11`) dial interior into 0xB200! */
			for (r_i = 0U; r_i < 6U; r_i++)
				memcpy((void *)(0xB200U + ((UINT16)r_i << 8)),
				       (const void *)(0xA000U + (UINT16)(4U + r_i) * 320U + 32U), 256U);
			s_vu_pl = 0xFFU;
		}
		else if (wav_viz_style == WAV_STYLE_CUBERIP)
		{
			viz_unpack_plane18_20(WAV_LED_P0_RLE, 0U);
			viz_unpack_plane18_20(WAV_LED_P1_RLE, 1U);
			for (r_i = 0U; r_i < 9U; r_i++)
			{
				UINT8 py1 = (UINT8)(46U + (UINT8)(r_i * 6U));
				UINT8 *tr = (UINT8 *)(0xA000U + (UINT16)((UINT8)(py1 >> 3) - 2U) * 320U + (UINT8)((py1 & 7U) << 1));
				for (c = 0U; c < 21U; c++)
				{
					UINT8 px1 = (UINT8)(19U + (UINT8)(c * 6U));
					UINT8 *p  = &tr[(UINT16)(px1 >> 3) << 4];
					if ((px1 & 7U) != 7U)
					{
						UINT8 m = (UINT8)(0xC0U >> (px1 & 7U));
						p[0] |= m; p[1] &= (UINT8)~m;
						p[2] |= m; p[3] &= (UINT8)~m;
					}
					else
					{
						p[0]  |= 1U;    p[1]  &= 0xFEU; p[2]  |= 1U;    p[3]  &= 0xFEU;
						p[16] |= 0x80U; p[17] &= 0x7FU; p[18] |= 0x80U; p[19] &= 0x7FU;
					}
				}
			}
			/* Cache clean 16-col x 8-row (`tx=2..17, ty=5..12`) resting 189-cube matrix into 0xB200..0xB9FF! */
			for (r_i = 0U; r_i < 8U; r_i++)
				memcpy((void *)(0xB200U + ((UINT16)r_i << 8)),
				       (const void *)(0xA000U + (UINT16)(3U + r_i) * 320U + 32U), 256U);
		}
		else /* WAV_STYLE_PIANO */
		{
			static const UINT8 oct_xs[4] = { 17U, 65U, 114U, 142U };
			UINT8 gcol = (cfg_theme == 1U) ? 1U : 2U;
			viz_unpack_plane18_20(WAV_PNO_P0_RLE, 0U);
			viz_unpack_plane18_20(WAV_PNO_P1_RLE, 1U);
			for (i = 0U; i < 4U; i++)
			{
				for (sy = 43U; sy < 73U; sy = (UINT8)(sy + 4U))
					viz_sram20_px(oct_xs[i], sy, gcol);
			}
			/* Cache clean 16-col x 7-row (`tx=2..17, ty=5..11`) unpressed roll+keyboard into 0xB200! */
			for (r_i = 0U; r_i < 7U; r_i++)
				memcpy((void *)(0xB200U + ((UINT16)r_i << 8)),
				       (const void *)(0xA000U + (UINT16)(3U + r_i) * 320U + 32U), 256U);
			memset((void *)0xBA00U, 0, 192U);
			pno_head = 0U;
			s_pno_prev_w = 0xFFFFFFFFUL;
			s_pno_prev_b = 0xFFFFU;
			pno_last_note = 0xFFU; pno_note_rem = 0U;
			pno_last_bass = 0xFFU; pno_bass_rem = 0U;
		}
	}

	/* 3. Progress Bar (`y=105..108`) & High-Contrast `Color 3` Elapsed/Total Timestamps (`y=114`)! */
	viz_stage_progress_sram20(wav_ui_px);
	if (!wav_viz_canvas_only)
	{
		viz_sram20_text10(12U,  114U, el_buf,    3U, 46U);
		viz_sram20_text10(118U, 114U, tot_local, 3U, 154U);
	}

	HW_BANK = 0U;
	hw_set_page(A000Address_TF);
}

/* ============================================================================
   4. Fast Per-Frame `16`-Col (`tx=2..17`, stride `0x0100`) Dynamic Renderers
   ========================================================================== */

static void viz_zero_a000_pages_asm(UINT8 pages) __naked
{
	(void)pages;
	__asm
	ld	b, a
	ld	hl, #0xA000
	xor	a, a
00001$:
	ld	c, #16
00002$:
	ld	(hl+), a
	ld	(hl+), a
	ld	(hl+), a
	ld	(hl+), a
	ld	(hl+), a
	ld	(hl+), a
	ld	(hl+), a
	ld	(hl+), a
	ld	(hl+), a
	ld	(hl+), a
	ld	(hl+), a
	ld	(hl+), a
	ld	(hl+), a
	ld	(hl+), a
	ld	(hl+), a
	ld	(hl+), a
	dec	c
	jr	NZ, 00002$
	dec	b
	jr	NZ, 00001$
	ret
	__endasm;
}


/* Fast 8x-unrolled page-aligned SRAM copy: `pages * 256B` from `0xB200` -> `0xA000` (~352 MC/page, 10x faster than memcpy!) */
static void viz_copy_a000_from_b200_asm(UINT8 pages) __naked
{
	(void)pages;
	__asm
	push	bc
	ld	b, a
	ld	hl, #0xA000
	ld	de, #0xB200
00001$:
	ld	c, #16
00002$:
	ld	a, (de)
	inc	e
	ld	(hl+), a
	ld	a, (de)
	inc	e
	ld	(hl+), a
	ld	a, (de)
	inc	e
	ld	(hl+), a
	ld	a, (de)
	inc	e
	ld	(hl+), a
	ld	a, (de)
	inc	e
	ld	(hl+), a
	ld	a, (de)
	inc	e
	ld	(hl+), a
	ld	a, (de)
	inc	e
	ld	(hl+), a
	ld	a, (de)
	inc	e
	ld	(hl+), a
	ld	a, (de)
	inc	e
	ld	(hl+), a
	ld	a, (de)
	inc	e
	ld	(hl+), a
	ld	a, (de)
	inc	e
	ld	(hl+), a
	ld	a, (de)
	inc	e
	ld	(hl+), a
	ld	a, (de)
	inc	e
	ld	(hl+), a
	ld	a, (de)
	inc	e
	ld	(hl+), a
	ld	a, (de)
	inc	e
	ld	(hl+), a
	ld	a, (de)
	inc	e
	ld	(hl+), a
	dec	c
	jr	NZ, 00002$
	inc	d
	dec	b
	jr	NZ, 00001$
	pop	bc
	ret
	__endasm;
}

static void viz_mirror_bars_asm(const UINT8 *bars16) __naked
{
	(void)bars16;
	__asm
	push	de
	ld	hl, #0xA308
	ld	de, #16
	ld	a, #0xFF
	ld	b, #16
00001$:
	ld	(hl), a
	add	hl, de
	dec	b
	jr	NZ, 00001$
	pop	de

	ld	c, #0x00
00010$:
	ld	a, (de)
	inc	de
	or	a, a
	jr	NZ, 00011$
	ld	a, #1
00011$:
	cp	a, #28
	jr	C, 00012$
	ld	a, #27
00012$:
	push	de
	ld	e, a

	ld	h, #0xA3
	ld	a, c
	or	a, #0x06
	ld	l, a

	ld	a, e
	cp	a, #3
	jr	C, 00020$

	ld	b, e
	dec	b
00015$:
	ld	(hl), #0x3E
	inc	l
	ld	(hl), #0x7E
	dec	l
	ld	a, l
	and	a, #0x0E
	jr	Z, 00016$
	dec	l
	dec	l
	jr	00017$
00016$:
	dec	h
	ld	a, l
	or	a, #0x0E
	ld	l, a
00017$:
	dec	b
	jr	NZ, 00015$

	ld	(hl), #0x7E
	inc	l
	ld	(hl), #0x7E
	jr	00030$

00020$:
	ld	b, e
00021$:
	ld	(hl), #0x7E
	inc	l
	ld	(hl), #0x7E
	dec	l
	ld	a, l
	and	a, #0x0E
	jr	Z, 00022$
	dec	l
	dec	l
	jr	00023$
00022$:
	dec	h
	ld	a, l
	or	a, #0x0E
	ld	l, a
00023$:
	dec	b
	jr	NZ, 00021$

00030$:
	ld	a, e
	srl	a
	jr	NZ, 00031$
	ld	a, #1
00031$:
	ld	e, a
	ld	h, #0xA3
	ld	a, c
	or	a, #0x0A
	ld	l, a

	ld	a, e
	cp	a, #4
	jr	C, 00032$
	add	a, a
	add	a, a
	add	a, e
	srl	a
	srl	a
	srl	a
	ld	b, a
	ld	a, e
	sub	a, b
	ld	d, a
	jr	00033$
00032$:
	ld	b, e
	ld	d, #0

00033$:
00034$:
	inc	l
	ld	(hl), #0x7E
	dec	l
	ld	a, l
	and	a, #0x0E
	cp	a, #0x0E
	jr	Z, 00035$
	inc	l
	inc	l
	jr	00036$
00035$:
	inc	h
	ld	a, l
	and	a, #0xF0
	ld	l, a
00036$:
	dec	b
	jr	NZ, 00034$

	ld	a, d
	or	a, a
	jr	Z, 00040$
	ld	b, d
00037$:
	ld	(hl), #0x7E
	ld	a, l
	and	a, #0x0E
	cp	a, #0x0E
	jr	Z, 00038$
	inc	l
	inc	l
	jr	00039$
00038$:
	inc	h
	ld	a, l
	and	a, #0xF0
	ld	l, a
00039$:
	dec	b
	jr	NZ, 00037$

00040$:
	pop	de
	ld	a, c
	add	a, #0x10
	ld	c, a
	jp	NZ, 00010$
	ret
	__endasm;
}

/* Style 0: 经典镜像柱状图 (`tx=2..17, ty=6..11`, 6 rows = 1,536 B at 0xA000) */
static void viz_frame_mirror(const UINT8 *bars16)
{
	viz_zero_a000_pages_asm(6U);
	viz_mirror_bars_asm(bars16);
}

/* Style 1: 峰值浮标 LED 格栅 (`tx=2..17, ty=5..11`, 7 rows = 1,792 B at 0xA000, 0 divisions!) */
static const UINT8 LED_PSEG28[28] = {
	 0U, 0U, 1U, 1U, 2U, 2U, 3U, 3U, 4U, 4U, 5U, 5U, 6U, 6U,
	 7U, 7U, 8U, 8U, 9U, 9U,10U,10U,11U,11U,12U,12U,13U,14U
};
static const UINT8 LED_SEG_HL60[60] = {
	0xA5,0x0E,0xA6,0x00,  0xA5,0x08,0xA5,0x0A,  0xA5,0x02,0xA5,0x04,
	0xA4,0x0C,0xA4,0x0E,  0xA4,0x06,0xA4,0x08,  0xA4,0x00,0xA4,0x02,
	0xA3,0x0A,0xA3,0x0C,  0xA3,0x04,0xA3,0x06,  0xA2,0x0E,0xA3,0x00,
	0xA2,0x08,0xA2,0x0A,  0xA2,0x02,0xA2,0x04,  0xA1,0x0C,0xA1,0x0E,
	0xA1,0x06,0xA1,0x08,  0xA1,0x00,0xA1,0x02,  0xA0,0x0A,0xA0,0x0C
};
static UINT8 s_led_tc, s_led_ns, s_led_pk;

/* Ultra-fast 100% bit-exact SM83 ASM LED column renderer on top of 0xB200 resting 16x14 grid!
   `0xB200` already has seg=0 as Color 3 and seg=1..13 as Color 1 (p0=0x7E, p1=0x00):
   - Loop seg=1..nsegs-1: seg<9 sets p1=0x7E (Color 3, 2 writes!); seg>=9 sets p0=0, p1=0x7E (Color 2)!
   - Stamp p_seg (1..14) directly at `_LED_SEG_HL60 + (p_seg << 2)` as Color 3 (p0=0x7E, p1=0x7E) & return! */
static void viz_ledgrid_col_asm(void) __naked
{
	__asm
	push	bc
	ld	a, (#_s_led_tc)
	ld	b, a
	ld	a, (#_s_led_ns)
	cp	a, #2
	jr	C, 00120$
	ld	c, #1
	ld	hl, #(_LED_SEG_HL60 + 4)
00100$:
	ld	a, c
	cp	a, #9
	jr	NC, 00110$
	; seg 1..8 (< nsegs): p0 is already 0x7E, only set p1 = 0x7E!
	ld	d, (hl)
	inc	hl
	ld	a, (hl+)
	or	a, b
	inc	a
	ld	e, a
	ld	a, #0x7E
	ld	(de), a
	ld	d, (hl)
	inc	hl
	ld	a, (hl+)
	or	a, b
	inc	a
	ld	e, a
	ld	a, #0x7E
	ld	(de), a
	jr	00115$
00110$:
	; seg 9..13 (< nsegs): clear p0 = 0x00, set p1 = 0x7E (Color 2)!
	ld	d, (hl)
	inc	hl
	ld	a, (hl+)
	or	a, b
	ld	e, a
	xor	a, a
	ld	(de), a
	inc	e
	ld	a, #0x7E
	ld	(de), a
	ld	d, (hl)
	inc	hl
	ld	a, (hl+)
	or	a, b
	ld	e, a
	xor	a, a
	ld	(de), a
	inc	e
	ld	a, #0x7E
	ld	(de), a
00115$:
	inc	c
	ld	a, (#_s_led_ns)
	cp	a, c
	jr	NZ, 00100$
00120$:
	; Stamp p_seg (`0..14`) as Color 3 (if p_seg == 0, already Color 3!)
	ld	a, (#_s_led_pk)
	or	a, a
	jr	Z, 00130$
	add	a, a
	add	a, a
	ld	e, a
	ld	d, #0
	ld	hl, #_LED_SEG_HL60
	add	hl, de
	ld	d, (hl)
	inc	hl
	ld	a, (hl+)
	or	a, b
	ld	e, a
	ld	a, #0x7E
	ld	(de), a
	inc	e
	ld	(de), a
	ld	d, (hl)
	inc	hl
	ld	a, (hl)
	or	a, b
	ld	e, a
	ld	a, #0x7E
	ld	(de), a
	inc	e
	ld	(de), a
00130$:
	pop	bc
	ret
	__endasm;
}

static void viz_frame_ledgrid(const UINT8 *bars16, UINT8 paused)
{
	UINT8 *pk_p = viz_peaks;
	UINT8 *hd_p = viz_hold;
	UINT8 *pb   = (UINT8 *)0xA606U;
	UINT8 tc_off = 0U, i;

	viz_copy_a000_from_b200_asm(7U);
	for (i = 0U; i < 16U; i++, bars16++, pk_p++, hd_p++, pb += 16U, tc_off = (UINT8)(tc_off + 16U))
	{
		UINT8 h = *bars16;
		UINT8 pk = *pk_p;
		UINT8 nsegs, p_seg;
		if (h == 0U) h = 1U;
		else if (h > 27U) h = 27U;

		if (paused)
		{
			h = 1U; pk = 1U; *hd_p = 0U;
		}
		else if (h >= pk) { pk = h; *hd_p = 14U; }
		else
		{
			UINT8 dv = wav_viz_dv ? wav_viz_dv : 1U;
			if (*hd_p >= dv)
			{
				*hd_p = (UINT8)(*hd_p - dv);
			}
			else
			{
				UINT8 drop = (UINT8)(dv - *hd_p);
				*hd_p = 0U;
				pk = (pk > (UINT8)(h + drop)) ? (UINT8)(pk - drop) : h;
			}
		}
		*pk_p = pk;

		nsegs = (UINT8)(h >> 1);
		if (nsegs == 0U) nsegs = 1U;
		p_seg = LED_PSEG28[pk];
		if (p_seg < nsegs) p_seg = nsegs;
		if (p_seg > 14U) p_seg = 14U;

		s_led_tc = tc_off;
		s_led_ns = nsegs;
		s_led_pk = p_seg;
		viz_ledgrid_col_asm();
		if (h > 10U) { pb[0] = 0x00U; pb[1] = 0x7EU; pb[2] = 0x00U; pb[3] = 0x7EU; }
	}
}

/* Style 2: 复古双表盘 VU 指针 (`tx=2..17, ty=6..11`, 6 rows = 1,536 B restored via fast ASM!) */
static const UINT8 VIZ_BIT8[8] = { 0x80U,0x40U,0x20U,0x10U,0x08U,0x04U,0x02U,0x01U };

/* Pure SM83 ASM VU pixel plotter: A = x, E = y | (col==2 ? 0x80 : 0) (2 reg args, 0 stack cleanup!) */
static UINT8 s_vu_x0, s_vu_y0, s_vu_adx, s_vu_ady, s_vu_sx, s_vu_sy, s_vu_cfl, s_vu_xmax, s_vu_tb, s_vu_tc;

static void viz_vu_run_major_y_asm(void) __naked
{
	__asm
	push	bc
	ld	a, (#_s_vu_x0)
	ld	d, a
	ld	a, (#_s_vu_y0)
	ld	h, a
	ld	a, (#_s_vu_cfl)
	or	a, h
	ld	e, a
	ld	a, (#_s_vu_ady)
	ld	c, a
	srl	a
	ld	b, a
	inc	c
00210$:
	; Inline plot pixel at (x=D, yf=E) with 0 call/push/pop overhead!
	ld	a, b
	ld	(#_s_vu_tb), a
	ld	a, c
	ld	(#_s_vu_tc), a
	ld	b, d
	ld	c, e
	ld	a, e
	and	a, #0x7F
	ld	l, a
	ld	a, b
	and	a, #0x07
	ld	h, #>_VIZ_BIT8
	add	a, #<_VIZ_BIT8
	ld	e, a
	adc	a, h
	sub	a, e
	ld	d, a
	ld	a, (de)
	ld	d, a
	ld	e, l
	ld	a, e
	sub	a, #48
	rrca
	rrca
	rrca
	and	a, #0x1F
	add	a, #0xA0
	ld	h, a
	ld	a, b
	sub	a, #16
	and	a, #0xF8
	add	a, a
	ld	l, a
	ld	a, e
	and	a, #0x07
	add	a, a
	or	a, l
	ld	l, a
	ld	a, (#_s_vu_xmax)
	or	a, a
	jr	Z, 00280$
	cp	a, b
	jr	C, 00280$
	jr	Z, 00280$
	bit	0, d
	jr	NZ, 00285$
	ld	a, d
	srl	a
	or	a, d
	ld	d, a
00280$:
	bit	7, c
	jr	Z, 00281$
	ld	a, d
	cpl
	and	a, (hl)
	ld	(hl+), a
	ld	a, (hl)
	or	a, d
	ld	(hl), a
	jr	00289$
00281$:
	ld	a, (hl)
	or	a, d
	ld	(hl+), a
	ld	a, (hl)
	or	a, d
	ld	(hl), a
	jr	00289$
00285$:
	ld	a, (hl)
	or	a, #0x01
	ld	(hl+), a
	ld	a, (hl)
	or	a, #0x01
	ld	(hl), a
	ld	a, l
	add	a, #15
	ld	l, a
	ld	a, (hl)
	or	a, #0x80
	ld	(hl+), a
	ld	a, (hl)
	or	a, #0x80
	ld	(hl), a
00289$:
	ld	d, b
	ld	e, c
	ld	a, (#_s_vu_tb)
	ld	b, a
	ld	a, (#_s_vu_tc)
	ld	c, a
	ld	a, e
	and	a, #0x80
	ld	h, a
	ld	a, e
	and	a, #0x7F
	ld	l, a
	ld	a, (#_s_vu_sy)
	add	a, l
	or	a, h
	ld	e, a
	ld	a, (#_s_vu_adx)
	add	a, b
	ld	b, a
	ld	a, (#_s_vu_ady)
	cp	a, b
	jr	Z, 00213$
	jr	NC, 00214$
00213$:
	ld	l, a
	ld	a, b
	sub	a, l
	ld	b, a
	ld	a, (#_s_vu_sx)
	add	a, d
	ld	d, a
00214$:
	dec	c
	jp	NZ, 00210$
	pop	bc
	ret
	__endasm;
}

static void viz_vu_run_major_x_asm(void) __naked
{
	__asm
	push	bc
	ld	a, (#_s_vu_x0)
	ld	d, a
	ld	a, (#_s_vu_y0)
	ld	h, a
	ld	a, (#_s_vu_cfl)
	or	a, h
	ld	e, a
	ld	a, (#_s_vu_adx)
	ld	c, a
	srl	a
	ld	b, a
	inc	c
00220$:
	; Inline plot pixel at (x=D, yf=E) with 0 call/push/pop overhead!
	ld	a, b
	ld	(#_s_vu_tb), a
	ld	a, c
	ld	(#_s_vu_tc), a
	ld	b, d
	ld	c, e
	ld	a, e
	and	a, #0x7F
	ld	l, a
	ld	a, b
	and	a, #0x07
	ld	h, #>_VIZ_BIT8
	add	a, #<_VIZ_BIT8
	ld	e, a
	adc	a, h
	sub	a, e
	ld	d, a
	ld	a, (de)
	ld	d, a
	ld	e, l
	ld	a, e
	sub	a, #48
	rrca
	rrca
	rrca
	and	a, #0x1F
	add	a, #0xA0
	ld	h, a
	ld	a, b
	sub	a, #16
	and	a, #0xF8
	add	a, a
	ld	l, a
	ld	a, e
	and	a, #0x07
	add	a, a
	or	a, l
	ld	l, a
	ld	a, (#_s_vu_xmax)
	or	a, a
	jr	Z, 00290$
	cp	a, b
	jr	C, 00290$
	jr	Z, 00290$
	bit	0, d
	jr	NZ, 00295$
	ld	a, d
	srl	a
	or	a, d
	ld	d, a
00290$:
	bit	7, c
	jr	Z, 00291$
	ld	a, d
	cpl
	and	a, (hl)
	ld	(hl+), a
	ld	a, (hl)
	or	a, d
	ld	(hl), a
	jr	00299$
00291$:
	ld	a, (hl)
	or	a, d
	ld	(hl+), a
	ld	a, (hl)
	or	a, d
	ld	(hl), a
	jr	00299$
00295$:
	ld	a, (hl)
	or	a, #0x01
	ld	(hl+), a
	ld	a, (hl)
	or	a, #0x01
	ld	(hl), a
	ld	a, l
	add	a, #15
	ld	l, a
	ld	a, (hl)
	or	a, #0x80
	ld	(hl+), a
	ld	a, (hl)
	or	a, #0x80
	ld	(hl), a
00299$:
	ld	d, b
	ld	e, c
	ld	a, (#_s_vu_tb)
	ld	b, a
	ld	a, (#_s_vu_tc)
	ld	c, a
	ld	a, (#_s_vu_sx)
	add	a, d
	ld	d, a
	ld	a, (#_s_vu_ady)
	add	a, b
	ld	b, a
	ld	a, (#_s_vu_adx)
	cp	a, b
	jr	Z, 00223$
	jr	NC, 00224$
00223$:
	ld	l, a
	ld	a, b
	sub	a, l
	ld	b, a
	ld	a, e
	and	a, #0x80
	ld	h, a
	ld	a, e
	and	a, #0x7F
	ld	l, a
	ld	a, (#_s_vu_sy)
	add	a, l
	or	a, h
	ld	e, a
00224$:
	dec	c
	jp	NZ, 00220$
	pop	bc
	ret
	__endasm;
}

static void viz_vu_line(UINT8 x0, UINT8 y0, UINT8 x1, UINT8 y1, UINT8 col, UINT8 thick, UINT8 xmax)
{
	s_vu_x0   = x0;
	s_vu_y0   = y0;
	s_vu_adx  = (x1 >= x0) ? (UINT8)(x1 - x0) : (UINT8)(x0 - x1);
	s_vu_ady  = (y1 >= y0) ? (UINT8)(y1 - y0) : (UINT8)(y0 - y1);
	s_vu_sx   = (x0 < x1) ? 1U : 0xFFU;
	s_vu_sy   = (y0 < y1) ? 1U : 0xFFU;
	s_vu_cfl  = (col == 2U) ? 0x80U : 0x00U;
	s_vu_xmax = (thick > 1U) ? xmax : 0U;
	if (s_vu_ady >= s_vu_adx) viz_vu_run_major_y_asm();
	else                      viz_vu_run_major_x_asm();
}

static void viz_frame_vudial(const UINT8 *bars16, UINT8 paused)
{
	UINT16 sumL, sumR;
	UINT8 tgtL, tgtR, y;
	const INT8 *ep;

	if (paused)
	{
		tgtL = 0U; tgtR = 0U;
		viz_vu_l = 0U; viz_vu_r = 0U;
		viz_pk_l = 0U; viz_pk_r = 0U;
		viz_hold_l = 0U; viz_hold_r = 0U;
	}
	else
	{
		sumL = (UINT16)bars16[0] + bars16[2] + bars16[4] + bars16[6] + bars16[9]  + bars16[12];
		sumR = (UINT16)bars16[1] + bars16[3] + bars16[5] + bars16[7] + bars16[10] + bars16[14];
		tgtL = (sumL <= 6U) ? 0U : (UINT8)(((UINT16)(sumL - 6U) * 57U) >> 8);
		tgtR = (sumR <= 6U) ? 0U : (UINT8)(((UINT16)(sumR - 6U) * 57U) >> 8);
		if (tgtL > 24U) tgtL = 24U;
		if (tgtR > 24U) tgtR = 24U;
	}
	{
		UINT8 dv = wav_viz_dv ? wav_viz_dv : 1U, s_i;
		for (s_i = 0U; s_i < dv; s_i++)
		{
			viz_tick++;
			if (tgtL > viz_vu_l) { UINT8 d = (UINT8)(tgtL - viz_vu_l); viz_vu_l = (UINT8)(viz_vu_l + ((d > 3U) ? 3U : d)); }
			else if (viz_vu_l > tgtL && (paused || (viz_tick & 1U) == 0U)) viz_vu_l--;

			if (tgtR > viz_vu_r) { UINT8 d = (UINT8)(tgtR - viz_vu_r); viz_vu_r = (UINT8)(viz_vu_r + ((d > 3U) ? 3U : d)); }
			else if (viz_vu_r > tgtR && (paused || (viz_tick & 1U) == 0U)) viz_vu_r--;

			if (viz_vu_l >= viz_pk_l) { viz_pk_l = viz_vu_l; viz_hold_l = 22U; }
			else if (paused || viz_hold_l == 0U) { if (viz_pk_l > viz_vu_l && (viz_tick & 1U)) viz_pk_l--; }
			else viz_hold_l--;

			if (viz_vu_r >= viz_pk_r) { viz_pk_r = viz_vu_r; viz_hold_r = 22U; }
			else if (paused || viz_hold_r == 0U) { if (viz_pk_r > viz_vu_r && (viz_tick & 1U)) viz_pk_r--; }
			else viz_hold_r--;
		}
	}

	if (viz_vu_l == s_vu_pl && viz_vu_r == s_vu_pr && viz_pk_l == s_vu_pkl && viz_pk_r == s_vu_pkr)
		return;
	s_vu_pl = viz_vu_l; s_vu_pr = viz_vu_r; s_vu_pkl = viz_pk_l; s_vu_pkr = viz_pk_r;
	viz_copy_a000_from_b200_asm(6U);

	ep = &WAV_VU_ENDPTS[(UINT8)(viz_pk_l << 3)];
	viz_vu_line((UINT8)(46 + ep[0]), (UINT8)(89 + ep[1]), (UINT8)(46 + ep[2]), (UINT8)(89 + ep[3]), 2U, 1U, 75U);
	ep = &WAV_VU_ENDPTS[(UINT8)(viz_vu_l << 3)];
	viz_vu_line((UINT8)(46 + ep[4]), (UINT8)(89 + ep[5]), (UINT8)(46 + ep[6]), (UINT8)(89 + ep[7]), 3U, 2U, 75U);
	if (viz_vu_l >= 18U)
	{
		for (y = 50U; y <= 52U; y++)
		{
			UINT8 *p = (UINT8 *)(0xA060U | (UINT8)((y & 7U) << 1));
			p[0] |= 0x03U; p[1] |= 0x03U;
			p[16] |= 0x80U; p[17] |= 0x80U;
		}
	}

	ep = &WAV_VU_ENDPTS[(UINT8)(viz_pk_r << 3)];
	viz_vu_line((UINT8)(114 + ep[0]), (UINT8)(89 + ep[1]), (UINT8)(114 + ep[2]), (UINT8)(89 + ep[3]), 2U, 1U, 143U);
	ep = &WAV_VU_ENDPTS[(UINT8)(viz_vu_r << 3)];
	viz_vu_line((UINT8)(114 + ep[4]), (UINT8)(89 + ep[5]), (UINT8)(114 + ep[6]), (UINT8)(89 + ep[7]), 3U, 2U, 143U);
	if (viz_vu_r >= 18U)
	{
		for (y = 50U; y <= 52U; y++)
		{
			UINT8 *p = (UINT8 *)(0xA0F0U | (UINT8)((y & 7U) << 1));
			p[0] |= 0x1CU; p[1] |= 0x1CU;
		}
	}
}

/* Style 3: 点阵光立方涟漪 (`tx=2..17, ty=5..12`, 8 rows = 2,048 B restored from 0xB200 resting cache!) */
static const UINT8 CUBE_RHI[9][4] = {
	{0xA0,0xA0,0xA0,0xA1}, {0xA0,0xA0,0xA0,0xA1}, {0xA1,0xA1,0xA1,0xA2},
	{0xA1,0xA2,0xA2,0xA2}, {0xA2,0xA2,0xA2,0xA3}, {0xA3,0xA3,0xA3,0xA3},
	{0xA3,0xA4,0xA4,0xA4}, {0xA4,0xA4,0xA4,0xA5}, {0xA5,0xA5,0xA5,0xA6}
};
/* Exact `((45 + r*6 + k) >> 3) - 5` + `0xA0` and `((45 + r*6 + k) & 7) << 1` precomputed! */
static const UINT8 CUBE_YHI[36] = {
	0xA0,0xA0,0xA0,0xA1,  0xA1,0xA1,0xA1,0xA1,  0xA2,0xA2,0xA2,0xA2,
	0xA2,0xA3,0xA3,0xA3,  0xA3,0xA3,0xA3,0xA4,  0xA4,0xA4,0xA4,0xA4,
	0xA5,0xA5,0xA5,0xA5,  0xA5,0xA6,0xA6,0xA6,  0xA6,0xA6,0xA6,0xA7
};
static const UINT8 CUBE_YLO[36] = {
	10,12,14, 0,   6, 8,10,12,   2, 4, 6, 8,
	14, 0, 2, 4,  10,12,14, 0,   6, 8,10,12,
	 2, 4, 6, 8,  14, 0, 2, 4,  10,12,14, 0
};

static UINT8 s_cr_h0, s_cr_l0, s_cr_h1, s_cr_l1, s_cr_h2, s_cr_l2, s_cr_h3, s_cr_l3;
static UINT8 s_cr_tc, s_cr_f0, s_cr_f1, s_cr_i0, s_cr_i1, s_cr_c5, s_cr_c6, s_cr_c7, s_cr_c8, s_cr_lvl;

/* Bit-exact pure-SM83 ASM 21-cube isometric row renderer: DE = &WAV_CUBE_DIST_Q4[r * 21] (~7,200 MC for 189 cubes!) */
static void viz_copy_row7_line0_b200_asm(void) __naked
{
	__asm
	ld	hl, #0xB900
	ld	de, #0xA700
	ld	c, #16
00001$:
	ld	a, (hl+)
	ld	(de), a
	inc	e
	ld	a, (hl)
	ld	(de), a
	ld	a, l
	add	a, #15
	ld	l, a
	ld	a, e
	add	a, #15
	ld	e, a
	dec	c
	jr	NZ, 00001$
	ret
	__endasm;
}

static UINT8 s_cr_same;

static UINT8 s_cr_rem;

static void viz_cube_row21_asm(const UINT8 *dist_row) __naked
{
	(void)dist_row;
	__asm
	push	bc
	ld	b, d
	ld	c, e
	ld	d, #0xA8
	ld	hl, #_WAV_CUBE_COL_LUT
	ld	a, #21
	ld	(#_s_cr_rem), a
00700$:
	ld	a, (bc)
	inc	bc
	ld	e, a
	ld	a, (de)
	or	a, a
	jr	NZ, 00705$
	ld	a, l
	add	a, #9
	ld	l, a
	jr	NC, 00702$
	inc	h
00702$:
	ld	a, (#_s_cr_rem)
	dec	a
	ld	(#_s_cr_rem), a
	jr	NZ, 00700$
	pop	bc
	ret

00705$:
	push	bc
	ld	b, a
	ld	a, (hl+)
	swap	a
	and	a, #0xF0
	ld	c, a
	ld	a, b
	cp	a, #1
	jp	Z, 00760$
	cp	a, #2
	jp	Z, 00730$

	; === lvl == 3 ===
	ld	b, (hl)
	inc	hl
	ld	e, (hl)
	ld	a, l
	add	a, #5
	ld	l, a
	jr	NC, 00708$
	inc	h
00708$:
	ld	d, (hl)
	inc	hl
	ld	a, (hl+)
	ld	(#_s_cr_c8), a
	push	hl

	ld	a, (#_s_cr_same)
	or	a, a
	jp	Z, 00712$
	; Fast same-tile-row path (7/9 rows: 3x `inc l` instead of 33 MC reloads!)
	ld	a, (#_s_cr_h0)
	ld	h, a
	ld	a, (#_s_cr_l0)
	or	a, c
	ld	l, a
	ld	a, (hl)
	or	a, b
	ld	(hl+), a
	ld	a, (hl)
	or	a, b
	ld	(hl+), a
	ld	a, (hl)
	or	a, b
	ld	(hl+), a
	ld	a, (hl)
	or	a, b
	ld	(hl+), a
	ld	a, (hl)
	or	a, b
	ld	(hl+), a
	ld	a, (hl)
	or	a, b
	ld	(hl+), a
	ld	a, d
	xor	a, b
	or	a, (hl)
	ld	(hl+), a
	ld	a, (hl)
	or	a, b
	ld	(hl), a
	ld	a, e
	or	a, a
	jp	Z, 00790$
	ld	b, a
	ld	a, c
	add	a, #16
	ld	c, a
	ld	a, (#_s_cr_l0)
	or	a, c
	ld	l, a
	ld	a, (hl)
	or	a, b
	ld	(hl+), a
	ld	a, (hl)
	or	a, b
	ld	(hl+), a
	ld	a, (hl)
	or	a, b
	ld	(hl+), a
	ld	a, (hl)
	or	a, b
	ld	(hl+), a
	ld	a, (hl)
	or	a, b
	ld	(hl+), a
	ld	a, (hl)
	or	a, b
	ld	(hl+), a
	ld	a, (#_s_cr_c8)
	xor	a, b
	or	a, (hl)
	ld	(hl+), a
	ld	a, (hl)
	or	a, b
	ld	(hl), a
	jp	00790$

00712$:
	ld	a, (#_s_cr_h0)
	ld	h, a
	ld	a, (#_s_cr_l0)
	or	a, c
	ld	l, a
	ld	a, (hl)
	or	a, b
	ld	(hl+), a
	ld	a, (hl)
	or	a, b
	ld	(hl), a
	ld	a, (#_s_cr_h1)
	ld	h, a
	ld	a, (#_s_cr_l1)
	or	a, c
	ld	l, a
	ld	a, (hl)
	or	a, b
	ld	(hl+), a
	ld	a, (hl)
	or	a, b
	ld	(hl), a
	ld	a, (#_s_cr_h2)
	ld	h, a
	ld	a, (#_s_cr_l2)
	or	a, c
	ld	l, a
	ld	a, (hl)
	or	a, b
	ld	(hl+), a
	ld	a, (hl)
	or	a, b
	ld	(hl), a
	ld	a, (#_s_cr_h3)
	ld	h, a
	ld	a, (#_s_cr_l3)
	or	a, c
	ld	l, a
	ld	a, d
	xor	a, b
	or	a, (hl)
	ld	(hl+), a
	ld	a, (hl)
	or	a, b
	ld	(hl), a
	ld	a, e
	or	a, a
	jp	Z, 00790$
	ld	b, a
	ld	a, c
	add	a, #16
	ld	c, a
	ld	a, (#_s_cr_h0)
	ld	h, a
	ld	a, (#_s_cr_l0)
	or	a, c
	ld	l, a
	ld	a, (hl)
	or	a, b
	ld	(hl+), a
	ld	a, (hl)
	or	a, b
	ld	(hl), a
	ld	a, (#_s_cr_h1)
	ld	h, a
	ld	a, (#_s_cr_l1)
	or	a, c
	ld	l, a
	ld	a, (hl)
	or	a, b
	ld	(hl+), a
	ld	a, (hl)
	or	a, b
	ld	(hl), a
	ld	a, (#_s_cr_h2)
	ld	h, a
	ld	a, (#_s_cr_l2)
	or	a, c
	ld	l, a
	ld	a, (hl)
	or	a, b
	ld	(hl+), a
	ld	a, (hl)
	or	a, b
	ld	(hl), a
	ld	a, (#_s_cr_h3)
	ld	h, a
	ld	a, (#_s_cr_l3)
	or	a, c
	ld	l, a
	ld	a, (#_s_cr_c8)
	xor	a, b
	or	a, (hl)
	ld	(hl+), a
	ld	a, (hl)
	or	a, b
	ld	(hl), a
	jp	00790$

00730$:
	; === lvl == 2 ===
	ld	b, (hl)
	inc	hl
	ld	a, (hl+)
	ld	(#_s_cr_f1), a
	ld	e, (hl)
	inc	hl
	ld	a, (hl+)
	ld	(#_s_cr_i1), a
	ld	a, (hl+)
	ld	(#_s_cr_c5), a
	ld	a, (hl+)
	ld	(#_s_cr_c6), a
	inc	hl
	inc	hl
	push	hl
	ld	a, e
	xor	a, b
	ld	d, a

	ld	a, (#_s_cr_same)
	or	a, a
	jp	Z, 00735$
	ld	a, (#_s_cr_h0)
	ld	h, a
	ld	a, (#_s_cr_l0)
	or	a, c
	ld	l, a
	ld	a, (hl)
	or	a, d
	ld	(hl+), a
	ld	a, (hl)
	or	a, e
	ld	(hl+), a
	ld	a, b
	cpl
	and	a, (hl)
	ld	(#_s_cr_c7), a
	ld	a, (#_s_cr_c5)
	or	a, (hl)
	; exact: `(p & ~b) | c5`
	ld	a, (#_s_cr_c7)
	ld	(hl), a
	ld	a, (#_s_cr_c5)
	or	a, (hl)
	ld	(hl+), a
	ld	a, (hl)
	or	a, b
	ld	(hl+), a
	ld	a, b
	cpl
	and	a, (hl)
	ld	(hl+), a
	ld	a, (hl)
	or	a, b
	ld	(hl+), a
	ld	a, (hl)
	or	a, d
	ld	(hl+), a
	ld	a, (hl)
	or	a, e
	ld	(hl), a
	ld	a, (#_s_cr_f1)
	or	a, a
	jp	Z, 00790$
	ld	b, a
	ld	a, (#_s_cr_i1)
	ld	e, a
	xor	a, b
	ld	d, a
	ld	a, c
	add	a, #16
	ld	c, a
	ld	a, (#_s_cr_l0)
	or	a, c
	ld	l, a
	ld	a, (hl)
	or	a, d
	ld	(hl+), a
	ld	a, (hl)
	or	a, e
	ld	(hl+), a
	ld	a, b
	cpl
	and	a, (hl)
	ld	(hl), a
	ld	a, (#_s_cr_c6)
	or	a, (hl)
	ld	(hl+), a
	ld	a, (hl)
	or	a, b
	ld	(hl+), a
	ld	a, b
	cpl
	and	a, (hl)
	ld	(hl+), a
	ld	a, (hl)
	or	a, b
	ld	(hl+), a
	ld	a, (hl)
	or	a, d
	ld	(hl+), a
	ld	a, (hl)
	or	a, e
	ld	(hl), a
	jp	00790$

00735$:
	ld	a, (#_s_cr_h0)
	ld	h, a
	ld	a, (#_s_cr_l0)
	or	a, c
	ld	l, a
	ld	a, (hl)
	or	a, d
	ld	(hl+), a
	ld	a, (hl)
	or	a, e
	ld	(hl), a
	ld	a, (#_s_cr_h3)
	ld	h, a
	ld	a, (#_s_cr_l3)
	or	a, c
	ld	l, a
	ld	a, (hl)
	or	a, d
	ld	(hl+), a
	ld	a, (hl)
	or	a, e
	ld	(hl), a
	ld	a, (#_s_cr_h1)
	ld	h, a
	ld	a, (#_s_cr_l1)
	or	a, c
	ld	l, a
	ld	a, b
	cpl
	and	a, (hl)
	ld	d, a
	ld	a, (#_s_cr_c5)
	or	a, d
	ld	(hl+), a
	ld	a, (hl)
	or	a, b
	ld	(hl), a
	ld	a, (#_s_cr_h2)
	ld	h, a
	ld	a, (#_s_cr_l2)
	or	a, c
	ld	l, a
	ld	a, b
	cpl
	and	a, (hl)
	ld	(hl+), a
	ld	a, (hl)
	or	a, b
	ld	(hl), a
	ld	a, (#_s_cr_f1)
	or	a, a
	jp	Z, 00790$
	ld	b, a
	ld	a, (#_s_cr_i1)
	ld	e, a
	xor	a, b
	ld	d, a
	ld	a, c
	add	a, #16
	ld	c, a
	ld	a, (#_s_cr_h0)
	ld	h, a
	ld	a, (#_s_cr_l0)
	or	a, c
	ld	l, a
	ld	a, (hl)
	or	a, d
	ld	(hl+), a
	ld	a, (hl)
	or	a, e
	ld	(hl), a
	ld	a, (#_s_cr_h3)
	ld	h, a
	ld	a, (#_s_cr_l3)
	or	a, c
	ld	l, a
	ld	a, (hl)
	or	a, d
	ld	(hl+), a
	ld	a, (hl)
	or	a, e
	ld	(hl), a
	ld	a, (#_s_cr_h1)
	ld	h, a
	ld	a, (#_s_cr_l1)
	or	a, c
	ld	l, a
	ld	a, b
	cpl
	and	a, (hl)
	ld	d, a
	ld	a, (#_s_cr_c6)
	or	a, d
	ld	(hl+), a
	ld	a, (hl)
	or	a, b
	ld	(hl), a
	ld	a, (#_s_cr_h2)
	ld	h, a
	ld	a, (#_s_cr_l2)
	or	a, c
	ld	l, a
	ld	a, b
	cpl
	and	a, (hl)
	ld	(hl+), a
	ld	a, (hl)
	or	a, b
	ld	(hl), a
	jp	00790$

00760$:
	; === lvl == 1 ===
	ld	b, (hl)
	inc	hl
	ld	a, (hl+)
	ld	(#_s_cr_f1), a
	ld	e, (hl)
	inc	hl
	ld	a, (hl+)
	ld	(#_s_cr_i1), a
	ld	a, l
	add	a, #4
	ld	l, a
	jr	NC, 00762$
	inc	h
00762$:
	push	hl
	ld	a, e
	xor	a, b
	ld	d, a

	ld	a, (#_s_cr_same)
	or	a, a
	jp	Z, 00765$
	ld	a, (#_s_cr_h0)
	ld	h, a
	ld	a, (#_s_cr_l0)
	or	a, c
	ld	l, a
	ld	a, (hl)
	or	a, e
	ld	(hl+), a
	inc	l
	ld	a, b
	cpl
	and	a, (hl)
	or	a, d
	ld	(hl+), a
	ld	a, (hl)
	or	a, e
	ld	(hl+), a
	ld	a, b
	cpl
	and	a, (hl)
	or	a, d
	ld	(hl+), a
	ld	a, (hl)
	or	a, e
	ld	(hl+), a
	ld	a, (hl)
	or	a, e
	ld	(hl), a
	ld	a, (#_s_cr_f1)
	or	a, a
	jp	Z, 00790$
	ld	b, a
	ld	a, (#_s_cr_i1)
	ld	e, a
	xor	a, b
	ld	d, a
	ld	a, c
	add	a, #16
	ld	c, a
	ld	a, (#_s_cr_l0)
	or	a, c
	ld	l, a
	ld	a, (hl)
	or	a, e
	ld	(hl+), a
	inc	l
	ld	a, b
	cpl
	and	a, (hl)
	or	a, d
	ld	(hl+), a
	ld	a, (hl)
	or	a, e
	ld	(hl+), a
	ld	a, b
	cpl
	and	a, (hl)
	or	a, d
	ld	(hl+), a
	ld	a, (hl)
	or	a, e
	ld	(hl+), a
	ld	a, (hl)
	or	a, e
	ld	(hl), a
	jp	00790$

00765$:
	ld	a, (#_s_cr_h0)
	ld	h, a
	ld	a, (#_s_cr_l0)
	or	a, c
	ld	l, a
	ld	a, (hl)
	or	a, e
	ld	(hl), a
	ld	a, (#_s_cr_h3)
	ld	h, a
	ld	a, (#_s_cr_l3)
	or	a, c
	ld	l, a
	ld	a, (hl)
	or	a, e
	ld	(hl), a
	ld	a, (#_s_cr_h1)
	ld	h, a
	ld	a, (#_s_cr_l1)
	or	a, c
	ld	l, a
	ld	a, b
	cpl
	and	a, (hl)
	or	a, d
	ld	(hl+), a
	ld	a, (hl)
	or	a, e
	ld	(hl), a
	ld	a, (#_s_cr_h2)
	ld	h, a
	ld	a, (#_s_cr_l2)
	or	a, c
	ld	l, a
	ld	a, b
	cpl
	and	a, (hl)
	or	a, d
	ld	(hl+), a
	ld	a, (hl)
	or	a, e
	ld	(hl), a
	ld	a, (#_s_cr_f1)
	or	a, a
	jp	Z, 00790$
	ld	b, a
	ld	a, (#_s_cr_i1)
	ld	e, a
	xor	a, b
	ld	d, a
	ld	a, c
	add	a, #16
	ld	c, a
	ld	a, (#_s_cr_h0)
	ld	h, a
	ld	a, (#_s_cr_l0)
	or	a, c
	ld	l, a
	ld	a, (hl)
	or	a, e
	ld	(hl), a
	ld	a, (#_s_cr_h3)
	ld	h, a
	ld	a, (#_s_cr_l3)
	or	a, c
	ld	l, a
	ld	a, (hl)
	or	a, e
	ld	(hl), a
	ld	a, (#_s_cr_h1)
	ld	h, a
	ld	a, (#_s_cr_l1)
	or	a, c
	ld	l, a
	ld	a, b
	cpl
	and	a, (hl)
	or	a, d
	ld	(hl+), a
	ld	a, (hl)
	or	a, e
	ld	(hl), a
	ld	a, (#_s_cr_h2)
	ld	h, a
	ld	a, (#_s_cr_l2)
	or	a, c
	ld	l, a
	ld	a, b
	cpl
	and	a, (hl)
	or	a, d
	ld	(hl+), a
	ld	a, (hl)
	or	a, e
	ld	(hl), a

00790$:
	pop	hl
	pop	bc
	ld	d, #0xA8
	ld	a, (#_s_cr_rem)
	dec	a
	ld	(#_s_cr_rem), a
	jp	NZ, 00700$
	pop	bc
	ret
	__endasm;
}

static void viz_frame_cuberip(const UINT8 *bars16, UINT8 paused)
{
	UINT8 bass  = (UINT8)(((UINT16)bars16[0] + bars16[1] + bars16[2] + bars16[3]) >> 2);
	UINT8 mid_e = (UINT8)(((UINT16)bars16[4] + bars16[5] + bars16[6] + bars16[7]) >> 2);
	UINT8 step, active = 0U, w, r;
	const UINT8 *d_ptr;

	(void)CUBE_RHI;
	if (paused)
	{
		viz_rip_r[0] = 0U; viz_rip_r[1] = 0U; viz_rip_r[2] = 0U;
		viz_rip_cd = 0U; viz_kick_env = 0U; viz_prev_bass = 1U;
		viz_copy_a000_from_b200_asm(7U);
		viz_copy_row7_line0_b200_asm();
		return;
	}
	if ((UINT8)(mid_e >> 1) > bass) bass = (UINT8)(mid_e >> 1);
	{
		UINT8 dv = wav_viz_dv ? wav_viz_dv : 1U;
		step = (UINT8)(((!paused && bass >= 13U) ? 4U : 3U) * dv);
		for (w = 0U; w < 3U; w++)
		{
			if (viz_rip_r[w] != 0U)
			{
				UINT16 nr = (UINT16)viz_rip_r[w] + (UINT16)step;
				if (nr > 192U)
					viz_rip_r[w] = 0U;
				else
				{
					viz_rip_r[w] = (UINT8)nr;
					active = 1U;
				}
			}
		}
		viz_rip_cd   = (viz_rip_cd > dv) ? (UINT8)(viz_rip_cd - dv) : 0U;
		viz_kick_env = (viz_kick_env > dv) ? (UINT8)(viz_kick_env - dv) : 0U;
	}

	/* 2. Spawn new center wave ONLY when real musical beat/fluctuation occurs! */
	if (!paused && bass >= 5U &&
	    ((bass > (UINT8)(viz_prev_bass + 2U) && viz_rip_cd <= 10U) ||
	     (bass >= 10U && viz_rip_cd == 0U)))
	{
		for (w = 0U; w < 3U; w++)
		{
			if (viz_rip_r[w] == 0U)
			{
				viz_rip_r[w] = 10U;
				viz_rip_cd   = 18U;
				viz_kick_env = 12U;
				active       = 1U;
				break;
			}
		}
	}
	if (viz_kick_env != 0U) active = 1U;
	viz_prev_bass = bass;

	viz_copy_a000_from_b200_asm(7U);
	viz_copy_row7_line0_b200_asm();
	if (!active) return;

	{
		UINT8 *dlut = (UINT8 *)0xA800U;
		UINT8 lo, hi;
		memset(dlut, 0, 167U);

		/* Pass A: Outer lvl=1 leading & trailing wake */
		for (w = 0U; w < 3U; w++)
		{
			UINT8 rw = viz_rip_r[w];
			if (rw == 0U) continue;
			if (rw <= 148U)
			{
				lo = (UINT8)(rw + 18U);
				hi = (rw <= 141U) ? (UINT8)(rw + 25U) : 166U;
				memset(dlut + lo, 1U, (UINT8)(hi - lo + 1U));
			}
			if (rw > 25U)
			{
				lo = (UINT8)(rw - 25U);
				hi = (UINT8)(rw - 18U);
				if (lo <= 166U)
				{
					if (hi > 166U) hi = 166U;
					memset(dlut + lo, 1U, (UINT8)(hi - lo + 1U));
				}
			}
		}
		/* Pass B: Mid lvl=2 body (fades outer waves >= 140 smoothly to lvl=2 crest!) */
		for (w = 0U; w < 3U; w++)
		{
			UINT8 rw = viz_rip_r[w];
			if (rw == 0U) continue;
			if (rw < 140U)
			{
				lo = (rw > 17U) ? (UINT8)(rw - 17U) : 0U;
				hi = (rw <= 149U) ? (UINT8)(rw + 17U) : 166U;
			}
			else if (rw <= 175U)
			{
				lo = (UINT8)(rw - 9U);
				hi = (rw <= 157U) ? (UINT8)(rw + 9U) : 166U;
			}
			else continue;
			memset(dlut + lo, 2U, (UINT8)(hi - lo + 1U));
		}
		if (viz_kick_env > 6U)
			memset(dlut + 11U, 2U, 10U);
		if (viz_kick_env > 0U && viz_kick_env <= 4U)
			memset(dlut, 2U, 11U);

		/* Pass C: Inner lvl=3 peak crest */
		for (w = 0U; w < 3U; w++)
		{
			UINT8 rw = viz_rip_r[w];
			if (rw == 0U || rw >= 140U) continue;
			lo = (rw > 9U) ? (UINT8)(rw - 9U) : 0U;
			hi = (rw <= 157U) ? (UINT8)(rw + 9U) : 166U;
			memset(dlut + lo, 3U, (UINT8)(hi - lo + 1U));
		}
		if (viz_kick_env > 4U)
			memset(dlut, 3U, 11U);
	}

	d_ptr = WAV_CUBE_DIST_Q4;
	for (r = 0U; r < 9U; r++, d_ptr += 21U)
	{
		UINT8 r4 = (UINT8)(r << 2);
		s_cr_h0 = CUBE_YHI[r4];     s_cr_l0 = CUBE_YLO[r4];
		s_cr_h1 = CUBE_YHI[r4 + 1]; s_cr_l1 = CUBE_YLO[r4 + 1];
		s_cr_h2 = CUBE_YHI[r4 + 2]; s_cr_l2 = CUBE_YLO[r4 + 2];
		s_cr_h3 = CUBE_YHI[r4 + 3]; s_cr_l3 = CUBE_YLO[r4 + 3];
		s_cr_same = (UINT8)(s_cr_h0 == s_cr_h3);
		viz_cube_row21_asm(d_ptr);
	}
}

/* Style 5: 律动钢琴音阶卷帘 (30-Key Chromatic Look-Ahead Note Detector + 18-Key Ivory/Ebony Roll) */
void wav_viz_set_look_pkts_b(UINT16 look_pkts) __banked
{
	if (look_pkts < 24U)  look_pkts = 24U;
	if (look_pkts > 360U) look_pkts = 360U;
	viz_look_pkts = look_pkts;
}

void wav_viz_clear_piano_b(void) __banked
{
	HW_BANK = S6_UI_SRAM_BANK;
	hw_set_page(A000Address_SRAM);
	memset((void *)0xBA00U, 0, 192U);
	pno_head = 0U;
	s_pno_prev_w = 0xFFFFFFFFUL;
	s_pno_prev_b = 0xFFFFU;
	pno_last_note = 0xFFU; pno_note_rem = 0U;
	pno_last_bass = 0xFFU; pno_bass_rem = 0U;
	HW_BANK = 0U;
	hw_set_page(A000Address_TF);
}

void wav_viz_push_piano_mask_b(UINT32 wm, UINT16 bm) __banked
{
	HW_BANK = S6_UI_SRAM_BANK;
	hw_set_page(A000Address_SRAM);
	pno_head = (UINT8)((pno_head - 1U) & 31U);
	PNO_WMASK_PTR[pno_head] = wm;
	PNO_BMASK_PTR[pno_head] = bm;
	HW_BANK = 0U;
	hw_set_page(A000Address_TF);
}

void wav_viz_init_piano_lookahead_b(UINT16 pkt_rd, UINT16 pkt_wr, UINT16 pkt_mask) __banked
{
	(void)pkt_rd; (void)pkt_wr; (void)pkt_mask;
	wav_viz_clear_piano_b();
}

static UINT8 s_pno_rhi, s_pno_rlo, s_pno_glow, s_pno_pb;

static void viz_pno_stamp_wbyte_asm(UINT8 wb, const UINT8 *wl) __naked
{
	(void)wb;
	(void)wl;
	__asm
	push	bc
	ld	b, a
	ld	a, (#_s_pno_pb)
	ld	c, a
	ld	h, d
	ld	l, e
	ld	a, b
	and	a, #0x0F
	jr	NZ, 00401$
	swap	b
	ld	a, b
	and	a, #0x0F
	ld	b, a
	ld	a, c
	swap	a
	and	a, #0x0F
	ld	c, a
	ld	de, #36
	add	hl, de
00401$:
	ld	a, b
	and	a, #0x03
	jr	NZ, 00402$
	srl	b
	srl	b
	srl	c
	srl	c
	ld	de, #18
	add	hl, de
00402$:
	srl	b
	jr	NC, 00420$
	push	bc
	push	hl
	ld	a, (hl)
	swap	a
	and	a, #0xF0
	ld	d, a
	ld	a, (#_s_pno_rlo)
	or	a, d
	ld	e, a
	ld	a, (#_s_pno_rhi)
	ld	d, a
	bit	0, c
	jr	NZ, 00405$
	; top_e == 1: m0 = wl[7], m1 = wl[8]
	ld	bc, #7
	add	hl, bc
	ld	b, (hl)
	inc	hl
	ld	c, (hl)
	ld	h, d
	ld	l, e
	ld	a, b
	cpl
	and	a, (hl)
	ld	(hl+), a
	ld	a, (hl)
	or	a, b
	ld	(hl), a
	ld	a, c
	or	a, a
	jr	Z, 00419$
	ld	a, e
	add	a, #16
	ld	l, a
	ld	a, c
	cpl
	and	a, (hl)
	ld	(hl+), a
	ld	a, (hl)
	or	a, c
	ld	(hl), a
	jr	00419$
00405$:
	; top_e == 0: m0 = wl[5], m1 = wl[6]
	ld	bc, #5
	add	hl, bc
	ld	b, (hl)
	inc	hl
	ld	c, (hl)
	inc	hl
	push	hl
	ld	h, d
	ld	l, e
	ld	a, b
	cpl
	and	a, (hl)
	ld	(hl+), a
	ld	a, (hl)
	or	a, b
	ld	(hl), a
	ld	a, c
	or	a, a
	jr	Z, 00408$
	ld	a, e
	add	a, #16
	ld	l, a
	ld	a, c
	cpl
	and	a, (hl)
	ld	(hl+), a
	ld	a, (hl)
	or	a, c
	ld	(hl), a
00408$:
	pop	hl
	ld	a, (#_s_pno_glow)
	or	a, a
	jr	Z, 00419$
	ld	b, (hl)
	inc	hl
	ld	c, (hl)
	ld	h, d
	ld	l, e
	ld	a, (hl)
	or	a, b
	ld	(hl+), a
	ld	a, b
	cpl
	and	a, (hl)
	ld	(hl), a
	ld	a, c
	or	a, a
	jr	Z, 00419$
	ld	a, e
	add	a, #16
	ld	l, a
	ld	a, (hl)
	or	a, c
	ld	(hl+), a
	ld	a, c
	cpl
	and	a, (hl)
	ld	(hl), a
00419$:
	pop	hl
	pop	bc
00420$:
	ld	a, b
	or	a, a
	jr	Z, 00430$
	srl	c
	ld	de, #9
	add	hl, de
	jp	00401$
00430$:
	pop	bc
	ret
	__endasm;
}

static void viz_pno_stamp_bbyte_asm(UINT8 bb, const UINT8 *bl) __naked
{
	(void)bb;
	(void)bl;
	__asm
	push	bc
	ld	b, a
	ld	a, (#_s_pno_pb)
	ld	c, a
	ld	h, d
	ld	l, e
	ld	a, b
	and	a, #0x0F
	jr	NZ, 00451$
	swap	b
	ld	a, b
	and	a, #0x0F
	ld	b, a
	ld	a, c
	swap	a
	and	a, #0x0F
	ld	c, a
	ld	de, #20
	add	hl, de
00451$:
	srl	b
	jr	NC, 00470$
	push	bc
	push	hl
	ld	a, c
	and	a, #0x01
	ld	c, a
	ld	a, (#_s_pno_glow)
	and	a, c
	push	af
	ld	a, (hl+)
	swap	a
	and	a, #0xF0
	ld	d, a
	ld	a, (#_s_pno_rlo)
	or	a, d
	ld	e, a
	ld	a, (#_s_pno_rhi)
	ld	d, a
	ld	b, (hl)
	inc	hl
	ld	c, (hl)
	inc	hl
	push	hl
	ld	h, d
	ld	l, e
	ld	a, b
	cpl
	and	a, (hl)
	ld	(hl+), a
	ld	a, (hl)
	or	a, b
	ld	(hl), a
	ld	a, c
	or	a, a
	jr	Z, 00456$
	ld	a, e
	add	a, #16
	ld	l, a
	ld	a, c
	cpl
	and	a, (hl)
	ld	(hl+), a
	ld	a, (hl)
	or	a, c
	ld	(hl), a
00456$:
	pop	hl
	pop	af
	jr	Z, 00469$
	ld	b, (hl)
	inc	hl
	ld	c, (hl)
	ld	h, d
	ld	l, e
	ld	a, (hl)
	or	a, b
	ld	(hl+), a
	ld	a, b
	cpl
	and	a, (hl)
	ld	(hl), a
	ld	a, c
	or	a, a
	jr	Z, 00469$
	ld	a, e
	add	a, #16
	ld	l, a
	ld	a, (hl)
	or	a, c
	ld	(hl+), a
	ld	a, c
	cpl
	and	a, (hl)
	ld	(hl), a
00469$:
	pop	hl
	pop	bc
00470$:
	ld	a, b
	or	a, a
	jr	Z, 00480$
	srl	c
	ld	de, #5
	add	hl, de
	jp	00451$
00480$:
	pop	bc
	ret
	__endasm;
}

static UINT8 s_pk_m0, s_pk_m1;

/* Fill `cnt` vertical scanlines starting at `HL = p` (`A = cnt`, `s_pk_m0/m1` = mask, mode E:
   E=0 white key body (`p[0]&=~m, p[1]|=m`), E=1 black key solid (`p[0]|=m, p[1]|=m`),
   E=2 black key pressed top (`p[0]=(p[0]|bb)&~bi, p[1]|=bb`) -> here use 2 fast 15-line loops!): */
static void viz_pno_wk_fill19_asm(UINT16 p_start) __naked
{
	(void)p_start;
	__asm
	push	bc
	ld	h, d
	ld	l, e
	ld	a, (#_s_pk_m0)
	ld	c, a
	cpl
	ld	d, a
	ld	b, #17
00501$:
	ld	a, (hl)
	and	a, d
	ld	(hl+), a
	ld	a, (hl)
	or	a, c
	ld	(hl), a
	ld	a, (#_s_pk_m1)
	or	a, a
	jr	Z, 00503$
	ld	e, a
	ld	a, l
	add	a, #15
	ld	l, a
	ld	a, e
	cpl
	and	a, (hl)
	ld	(hl+), a
	ld	a, (hl)
	or	a, e
	ld	(hl), a
	ld	a, l
	sub	a, #17
	ld	l, a
	jr	00504$
00503$:
	dec	l
00504$:
	ld	a, l
	and	a, #0x0E
	cp	a, #0x0E
	jr	Z, 00505$
	inc	l
	inc	l
	jr	00506$
00505$:
	inc	h
	ld	a, l
	and	a, #0xF0
	ld	l, a
00506$:
	dec	b
	jr	NZ, 00501$
	pop	bc
	ret
	__endasm;
}

static void viz_pno_bk_fill12_asm(UINT16 p_start) __naked
{
	(void)p_start;
	__asm
	push	bc
	ld	h, d
	ld	l, e
	ld	a, (#_s_pk_m0)
	ld	c, a
	ld	a, (#_s_pk_m1)
	ld	d, a
	ld	b, #12
00511$:
	ld	a, (hl)
	or	a, c
	ld	(hl+), a
	ld	a, (hl)
	or	a, c
	ld	(hl), a
	ld	a, d
	or	a, a
	jr	Z, 00513$
	ld	a, l
	add	a, #15
	ld	l, a
	ld	a, (hl)
	or	a, d
	ld	(hl+), a
	ld	a, (hl)
	or	a, d
	ld	(hl), a
	ld	a, l
	sub	a, #17
	ld	l, a
	jr	00514$
00513$:
	dec	l
00514$:
	ld	a, l
	and	a, #0x0E
	cp	a, #0x0E
	jr	Z, 00515$
	inc	l
	inc	l
	jr	00516$
00515$:
	inc	h
	ld	a, l
	and	a, #0xF0
	ld	l, a
00516$:
	dec	b
	jr	NZ, 00511$
	pop	bc
	ret
	__endasm;
}

/* Restore top 2 scanlines (`py=72..73`, 4 bytes x 16 tiles = 64B) of row 4 (`0xB600 -> 0xA400`) in ~380 MC! */
static void viz_copy_row4_lines01_b200_asm(void) __naked
{
	__asm
	ld	hl, #0xB600
	ld	de, #0xA400
	ld	c, #16
00001$:
	ld	a, (hl+)
	ld	(de), a
	inc	e
	ld	a, (hl+)
	ld	(de), a
	inc	e
	ld	a, (hl+)
	ld	(de), a
	inc	e
	ld	a, (hl)
	ld	(de), a
	ld	a, l
	add	a, #13
	ld	l, a
	ld	a, e
	add	a, #13
	ld	e, a
	dec	c
	jr	NZ, 00001$
	ret
	__endasm;
}

static UINT8 s_pr_pw0, s_pr_pw1, s_pr_pw2, s_pr_pb0, s_pr_pb1;

/* Pure SM83 ASM 31-row Piano Note-Bar Dispatcher (`py = 43..73`): ~2,200 MC instead of 11,000 MC C loop! */
static void viz_pno_roll31_asm(UINT8 head_idx) __naked
{
	(void)head_idx;
	__asm
	push	bc
	and	a, #0x1F
	ld	c, a
	add	a, a
	ld	e, a
	add	a, a
	ld	l, a
	ld	h, #0xBA
	ld	a, e
	or	a, #0x80
	ld	e, a
	ld	d, #0xBA
	xor	a, a
	ld	(#_s_pr_pw0), a
	ld	(#_s_pr_pw1), a
	ld	(#_s_pr_pw2), a
	ld	(#_s_pr_pb0), a
	ld	(#_s_pr_pb1), a
	ld	(#_s_pno_glow), a
	ld	a, #0xA0
	ld	(#_s_pno_rhi), a
	ld	a, #6
	ld	(#_s_pno_rlo), a
	ld	b, #31
00600$:
	ld	a, b
	cp	a, #2
	jr	NZ, 00601$
	ld	a, #1
	ld	(#_s_pno_glow), a
00601$:
	; Check if w0 | w1 | (w2&3) | b0 | (b1&15) != 0 in 18 M-cycles!
	ld	a, (hl+)
	ld	c, a
	or	a, (hl)
	inc	l
	ld	(#_s_vu_tb), a
	ld	a, (hl)
	and	a, #0x03
	ld	(#_s_vu_tc), a
	ld	a, (de)
	inc	e
	or	a, c
	ld	c, a
	ld	a, (de)
	and	a, #0x0F
	or	a, c
	ld	c, a
	ld	a, (#_s_vu_tb)
	or	a, c
	ld	c, a
	ld	a, (#_s_vu_tc)
	or	a, c
	jr	NZ, 00610$
	; Empty row! Zero pw0..pb1 and advance pointers!
	xor	a, a
	ld	(#_s_pr_pw0), a
	ld	(#_s_pr_pw1), a
	ld	(#_s_pr_pw2), a
	ld	(#_s_pr_pb0), a
	ld	(#_s_pr_pb1), a
	inc	l
	inc	l
	inc	e
	jp	00640$

00610$:
	dec	l
	dec	l
	dec	e
	push	bc
	; w0
	ld	a, (hl+)
	ld	c, a
	ld	a, (#_s_pr_pw0)
	ld	(#_s_pno_pb), a
	ld	a, c
	ld	(#_s_pr_pw0), a
	or	a, a
	jr	Z, 00612$
	push	hl
	push	de
	ld	de, #_WAV_PNO_WK_LUT
	call	_viz_pno_stamp_wbyte_asm
	pop	de
	pop	hl
00612$:
	; w1
	ld	a, (hl+)
	ld	c, a
	ld	a, (#_s_pr_pw1)
	ld	(#_s_pno_pb), a
	ld	a, c
	ld	(#_s_pr_pw1), a
	or	a, a
	jr	Z, 00614$
	push	hl
	push	de
	ld	de, #(_WAV_PNO_WK_LUT + 72)
	call	_viz_pno_stamp_wbyte_asm
	pop	de
	pop	hl
00614$:
	; w2
	ld	a, (hl+)
	and	a, #0x03
	ld	c, a
	ld	a, (#_s_pr_pw2)
	ld	(#_s_pno_pb), a
	ld	a, c
	ld	(#_s_pr_pw2), a
	or	a, a
	jr	Z, 00616$
	push	hl
	push	de
	ld	de, #(_WAV_PNO_WK_LUT + 144)
	call	_viz_pno_stamp_wbyte_asm
	pop	de
	pop	hl
00616$:
	inc	l
	; b0
	ld	a, (de)
	inc	e
	ld	c, a
	ld	a, (#_s_pr_pb0)
	ld	(#_s_pno_pb), a
	ld	a, c
	ld	(#_s_pr_pb0), a
	or	a, a
	jr	Z, 00618$
	push	hl
	push	de
	ld	de, #_WAV_PNO_BK_LUT
	call	_viz_pno_stamp_bbyte_asm
	pop	de
	pop	hl
00618$:
	; b1
	ld	a, (de)
	inc	e
	and	a, #0x0F
	ld	c, a
	ld	a, (#_s_pr_pb1)
	ld	(#_s_pno_pb), a
	ld	a, c
	ld	(#_s_pr_pb1), a
	or	a, a
	jr	Z, 00620$
	push	hl
	push	de
	ld	de, #(_WAV_PNO_BK_LUT + 40)
	call	_viz_pno_stamp_bbyte_asm
	pop	de
	pop	hl
00620$:
	pop	bc

00640$:
	; Wrap circular pointers (`L` at `0x80 -> 0x00`, `E` at `0xC0 -> 0x80`)
	ld	a, l
	cp	a, #0x80
	jr	NZ, 00642$
	ld	l, #0x00
	ld	e, #0x80
00642$:
	; Advance `(s_pno_rhi, s_pno_rlo)` by 1 scanline (+2 bytes)!
	ld	a, (#_s_pno_rlo)
	cp	a, #14
	jr	Z, 00644$
	add	a, #2
	ld	(#_s_pno_rlo), a
	jr	00646$
00644$:
	xor	a, a
	ld	(#_s_pno_rlo), a
	ld	a, (#_s_pno_rhi)
	inc	a
	ld	(#_s_pno_rhi), a
00646$:
	dec	b
	jp	NZ, 00600$
	pop	bc
	ret
	__endasm;
}

static void viz_pno_wk_lwall17_asm(UINT16 p_start) __naked
{
	(void)p_start;
	__asm
	push	bc
	ld	h, d
	ld	l, e
	ld	a, (#_s_pk_m0)
	ld	c, a
	ld	b, #17
00521$:
	ld	a, (hl)
	or	a, c
	ld	(hl), a
	ld	a, l
	and	a, #0x0E
	cp	a, #0x0E
	jr	Z, 00525$
	inc	l
	inc	l
	jr	00526$
00525$:
	inc	h
	ld	a, l
	and	a, #0xF0
	ld	l, a
00526$:
	dec	b
	jr	NZ, 00521$
	pop	bc
	ret
	__endasm;
}

static void viz_pno_bk_face8_asm(UINT16 p_start) __naked
{
	(void)p_start;
	__asm
	push	bc
	ld	h, d
	ld	l, e
	ld	a, (#_s_pk_m0)
	ld	c, a
	ld	a, (#_s_pk_m1)
	ld	d, a
	ld	b, #8
00531$:
	ld	a, (hl)
	and	a, c
	ld	(hl), a
	ld	a, d
	cp	a, #0xFF
	jr	Z, 00534$
	ld	a, l
	add	a, #16
	ld	l, a
	ld	a, (hl)
	and	a, d
	ld	(hl), a
	ld	a, l
	sub	a, #16
	ld	l, a
00534$:
	ld	a, l
	and	a, #0x0E
	cp	a, #0x0E
	jr	Z, 00535$
	inc	l
	inc	l
	jr	00536$
00535$:
	inc	h
	ld	a, l
	and	a, #0xF0
	ld	l, a
00536$:
	dec	b
	jr	NZ, 00531$
	pop	bc
	ret
	__endasm;
}

static UINT8 viz_frame_piano(UINT8 paused, UINT16 pkt_rd, UINT16 pkt_wr, UINT16 pkt_mask)
{
	UINT32 act_w;
	UINT16 act_b;
	UINT8  wk, bi, keys_changed;
	(void)pkt_rd; (void)pkt_wr; (void)pkt_mask;

	if (paused)
	{
		if (pno_note_rem != 0xFEU)
		{
			memset((void *)0xBA00U, 0, 192U);
			pno_head     = 0U;
			pno_note_rem = 0xFEU;
			s_pno_prev_w = 0xFFFFFFFFUL;
		}
		act_w = 0UL;
		act_b = 0U;
	}
	else
	{
		if (pno_note_rem == 0xFEU) pno_note_rem = 0U;
		{
			UINT8 i0 = (UINT8)((pno_head + 30U) & 31U);
			UINT8 i1 = (UINT8)((pno_head + 29U) & 31U);
			act_w = PNO_WMASK_PTR[i0] | PNO_WMASK_PTR[i1];
			act_b = PNO_BMASK_PTR[i0] | PNO_BMASK_PTR[i1];
		}
	}

	keys_changed = (UINT8)(act_w != s_pno_prev_w || act_b != s_pno_prev_b);
	if (keys_changed)
	{
		s_pno_prev_w = act_w;
		s_pno_prev_b = act_b;
		viz_copy_a000_from_b200_asm(7U);
	}
	else
	{
		/* Active piano keys unchanged: keep `0xA404..0xA6FF` keyboard intact, only restore `py=40..73`! */
		viz_copy_a000_from_b200_asm(4U);
		viz_copy_row4_lines01_b200_asm();
	}

	viz_pno_roll31_asm(pno_head);

	if (!keys_changed)
		return 5U; /* Only rows 5..9 (`0xA000..0xA4FF`) changed! */

	{
		const UINT8 *awb = (const UINT8 *)&act_w;
		UINT8 wpressed[19];

		if (act_w)
		{
			const UINT8 *wl = WAV_PNO_WK_LUT;
			memset(wpressed, 0, 19U);
			for (wk = 0U; wk < 18U; wk++, wl += 9U)
			{
				UINT8 ab = awb[wk >> 3];
				if (ab == 0U) { UINT8 sk = (UINT8)(7U - (wk & 7U)); wk = (UINT8)(wk + sk); wl += (UINT8)(sk * 9U); continue; }
				if (ab & VIZ_BIT8[7U - (wk & 7U)])
				{
					UINT8 tc0 = (UINT8)(wl[0] << 4);
					UINT8 kb0 = wl[1], kb1 = wl[2], ki0 = wl[3], ki1 = wl[4];
					wpressed[wk] = 1U;
					/* v8.0 2px Physical Key-Depression:
					   - y=75: c1 contact glow; y=76..77: 2px c3 dark recessed top shadow
					   - y=78..94 (17 lines): c2 lit sunken key body + 1px c3 left neighbor wall shadow
					   - y=95: c1 bright front lip shifted down 2px into bottom trough! */
					{
						UINT8 *p = (UINT8 *)(0xA406U | tc0);
						p[0] |= ki0; p[1] &= (UINT8)~ki0;
						if (ki1) { p[16] |= ki1; p[17] &= (UINT8)~ki1; }
						p[2] |= kb0; p[3] |= kb0;
						p[4] |= kb0; p[5] |= kb0;
						if (kb1) { p[18] |= kb1; p[19] |= kb1; p[20] |= kb1; p[21] |= kb1; }
					}
					s_pk_m0 = kb0; s_pk_m1 = kb1;
					viz_pno_wk_fill19_asm((UINT16)(0xA40CU | tc0));
					if (wk > 0U && !wpressed[(UINT8)(wk - 1U)])
					{
						s_pk_m0 = (UINT8)(kb0 & (UINT8)~(kb0 >> 1));
						viz_pno_wk_lwall17_asm((UINT16)(0xA40CU | tc0));
					}
					{
						UINT8 *p95 = (UINT8 *)(0xA60EU | tc0);
						p95[0] |= kb0; p95[1] &= (UINT8)~kb0;
						if (kb1) { p95[16] |= kb1; p95[17] &= (UINT8)~kb1; }
					}
				}
			}

			{
				const UINT8 *bl = WAV_PNO_BK_LUT;
				UINT16 bmask = 1U;
				for (bi = 0U; bi < 12U; bi++, bl += 5U, bmask <<= 1)
				{
					UINT8 w_adj = WAV_PNO_BK_WK[bi];
					if ((wpressed[w_adj] || wpressed[(UINT8)(w_adj + 1U)]) && !(act_b & bmask))
					{
						UINT8 tc0 = (UINT8)(bl[0] << 4);
						UINT8 bb0 = bl[1], bb1 = bl[2], nbi0 = (UINT8)~bl[3], nbi1 = (UINT8)~bl[4];
						s_pk_m0 = bb0; s_pk_m1 = bb1;
						viz_pno_bk_fill12_asm((UINT16)(0xA408U | tc0));
						{
							/* Unpressed black key bevel sits at y=84..85 (0xA508, 0xA50A) */
							UINT8 *p84 = (UINT8 *)(0xA508U | tc0);
							p84[0] &= nbi0; p84[2] &= nbi0;
							if (bl[4]) { p84[16] &= nbi1; p84[18] &= nbi1; }
						}
					}
				}
			}
		}

		if (act_b)
		{
			const UINT8 *bl = WAV_PNO_BK_LUT;
			UINT16 btmp = act_b;
			for (bi = 0U; bi < 12U && btmp != 0U; bi++, bl += 5U, btmp >>= 1)
			{
				if ((UINT8)btmp & 1U)
				{
					UINT8 tc0 = (UINT8)(bl[0] << 4);
					UINT8 bb0 = bl[1], bb1 = bl[2], nbi0 = (UINT8)~bl[3], nbi1 = (UINT8)~bl[4];
					s_pk_m0 = bb0; s_pk_m1 = bb1;
					viz_pno_bk_fill12_asm((UINT16)(0xA408U | tc0));
					/* Pressed black key sinks +1px: y=76..77 recessed c3, y=78..85 c2 face, y=86 c1 lip! */
					s_pk_m0 = nbi0; s_pk_m1 = nbi1;
					viz_pno_bk_face8_asm((UINT16)(0xA40CU | tc0));
					{
						UINT8 *p86 = (UINT8 *)(0xA50CU | tc0);
						p86[0] |= bl[3]; p86[1] &= nbi0;
						if (bl[4]) { p86[16] |= bl[4]; p86[17] &= nbi1; }
					}
				}
			}
		}
	}
	return 7U;
}

UINT8 wav_viz_prepare_frame_b(const UINT8 *bars16, UINT8 paused, UINT8 prog_px,
                              UINT16 pkt_rd, UINT16 pkt_wr, UINT16 pkt_mask) __banked
{
	UINT8 ty0, nrows;

	if (wav_viz_style == WAV_STYLE_CASSETTE)
	{
		wav_cas_prepare_frame_b(paused, prog_px, bars16);
		return (UINT8)((5U << 4) | 6U);
	}

	HW_BANK = S6_UI_SRAM_BANK;
	hw_set_page(A000Address_SRAM);

	if (wav_viz_style == WAV_STYLE_MIRROR)
	{
		viz_frame_mirror(bars16);
		ty0 = 6U; nrows = 6U;
	}
	else if (wav_viz_style == WAV_STYLE_LEDGRID)
	{
		viz_frame_ledgrid(bars16, paused);
		ty0 = 5U; nrows = 7U;
	}
	else if (wav_viz_style == WAV_STYLE_VUDIAL)
	{
		viz_frame_vudial(bars16, paused);
		ty0 = 6U; nrows = 6U;
	}
	else if (wav_viz_style == WAV_STYLE_CUBERIP)
	{
		viz_frame_cuberip(bars16, paused);
		ty0 = 5U; nrows = 8U;
	}
	else
	{
		nrows = viz_frame_piano(paused, pkt_rd, pkt_wr, pkt_mask);
		ty0 = 5U;
	}

	HW_BANK = 0U;
	hw_set_page(A000Address_TF);
	return (UINT8)((ty0 << 4) | nrows);
}
