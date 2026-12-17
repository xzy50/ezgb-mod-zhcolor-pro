/* ============================================================================
   wavplay_cas.c  -  Bank 41 Full-Bleed 6-Era Realistic Silkscreened Cassettes
     - 0: 1960s 初代期 (暖米灰通体百叶防滑横纹 + 极窄中央窥视缝 + 暗褐红小标)
     - 1: 1970s 黄金期 (炭黑机身嵌拉丝银铝中腰板 + 左右双圆孔舷窗 + 三爪轮)
     - 2: 1980s 初重金属期 (铆钉压铸银铝外框 + 深灰机械舱 + 巨型三叶金属开盘轮)
     - 3: 1980s 末发烧期 (大斜角深黑古铜防振壳 + 金边圆弧跑道窗 + 香槟金丝印)
     - 4: 1990s 极简全透期 (无框全透明烟灰壳 + 裸露磁带卷与四角尼龙走带导轮)
     - 5: 2000s 千禧现代期 (无螺丝哑光陶瓷白壳 + 横贯斜切黑晶视窗 + 极简圆盘轮)
     - Compact [WAV] Mini-Tag (`tx=1..3, ty=3..4` BGP5) + Direct 12px Silkscreen
       Track Filename (`tx=4..18, ty=3..4` BGP6), Progress-Linked Magnetic Tape
       Spool Radii, Spinning Era Hubs/Flanges & 60fps 7-Bar Center VFD Flux Meter
   ========================================================================== */

#include <gb/gb.h>
#include <string.h>

#pragma bank 54

#include "ezgb_hw.h"
#include "main.h"
#include "ezcfg.h"
#include "ui_zh.h"
#include "s4_assets.h"
#include "wavplay_viz.h"
#include "midplay.h"

#include "wavplay_cas_data.inc"

extern const UINT8 ASC_DATA[1536];
extern void wav_cas_unpack_hub12_b(UINT8 grp, UINT8 phase) __banked;
extern void wav_cas_unpack_or12_b(UINT8 side, UINT8 phase) __banked;
extern UINT8 zh_gbuf[24];
extern UINT8 th_bgp0_8[8];
extern UINT8 zh_punct_in(UINT8 c1, UINT8 c2);
extern UINT16 zh_glyph_in(UINT8 c1, UINT8 c2, UINT8 *page);

static UINT8 cas_rot_phase = 0U;
static UINT8 cas_rot_div   = 0U;
static UINT8 cas_last_tier = 0xFFU;

/* SRAM Bank 30 memory map in Cassette Mode:
   - 0xA000..0xA5FF (1,536 B): Active 16x6 (`tx=2..17, ty=5..10`) animation frame
   - 0xA800..0xAAFF (  768 B): Zero-stack RLE hub/openreel unpack scratch
   - 0xB200..0xB7FF (1,536 B): Cached 16x6 window WITH current `spool_tier` tape spools
   - 0xB800..0xBDFF (1,536 B): Cached 16x6 empty window BEFORE tape spools */

void wav_cas_fill_pal24_b(UINT8 *out24) __banked
{
	UINT8 era = (wav_cas_era < 6U) ? wav_cas_era : 0U;
	UINT8 is_dark = (UINT8)(cfg_theme == 1U);
	const UINT8 *m = &WAV_CAS_META[(UINT8)(era * 26U)];

	/* BGP5 (`out24[0..7]`): {body_bg, tag_let, tag_bg, sh_c2} */
	out24[0] = th_bgp0_8[0];
	out24[1] = th_bgp0_8[1];
	memcpy(&out24[2], m + 6U, 6U);

	/* BGP6 (`out24[8..15]`): {body_bg, sh_c1, sh_c2, sh_c3} */
	out24[8] = th_bgp0_8[0];
	out24[9] = th_bgp0_8[1];
	memcpy(&out24[10], m, 6U);

	/* OBP5 (`out24[16..23]`): {0x0000, WHITE, fill, outline} */
	out24[16] = 0x00U;
	out24[17] = 0x00U;
	memcpy(&out24[18], m + (is_dark ? 12U : 18U), 6U);
}

/* ============================================================================
   1. Fast 20-Col (`0xA000`, `320 B`/row) Cassette Shell Primitives
   ========================================================================== */

static const UINT16 cas_row_base[12] = {
	0xA000U, 0xA140U, 0xA280U, 0xA3C0U, 0xA500U, 0xA640U,
	0xA780U, 0xA8C0U, 0xAA00U, 0xAB40U, 0xAC80U, 0xADC0U
};

static void cas_px20(UINT8 x, UINT8 y, UINT8 col)
{
	UINT8 *p = (UINT8 *)(cas_row_base[(UINT8)((y >> 3) - 2U)] + ((UINT16)(x >> 3) << 4) + (UINT8)((y & 7U) << 1));
	UINT8 bit = (UINT8)(0x80U >> (x & 7U));
	if (col & 1U) p[0] |= bit; else p[0] &= (UINT8)~bit;
	if (col & 2U) p[1] |= bit; else p[1] &= (UINT8)~bit;
}

static void cas_hline20(UINT8 x0, UINT8 x1, UINT8 y, UINT8 col)
{
	UINT8 tx0 = (UINT8)(x0 >> 3);
	UINT8 tx1 = (UINT8)(x1 >> 3);
	UINT8 lm  = (UINT8)(0xFFU >> (x0 & 7U));
	UINT8 rm  = (UINT8)(0xFFU << (7U - (x1 & 7U)));
	UINT8 *row = (UINT8 *)(cas_row_base[(UINT8)((y >> 3) - 2U)] + (UINT8)((y & 7U) << 1));
	UINT8 m;

	if (x0 > x1) return;
	if (tx0 == tx1)
	{
		UINT8 *p = &row[(UINT16)tx0 << 4];
		m = (UINT8)(lm & rm);
		if (col & 1U) p[0] |= m; else p[0] &= (UINT8)~m;
		if (col & 2U) p[1] |= m; else p[1] &= (UINT8)~m;
		return;
	}
	{
		UINT8 *pm = &row[(UINT16)tx0 << 4];
		UINT8 *p1 = &row[(UINT16)tx1 << 4];
		UINT8 v0 = (col & 1U) ? 0xFFU : 0x00U;
		UINT8 v1 = (col & 2U) ? 0xFFU : 0x00U;
		UINT8 cnt = (UINT8)(tx1 - tx0 - 1U);
		if (col & 1U) pm[0] |= lm; else pm[0] &= (UINT8)~lm;
		if (col & 2U) pm[1] |= lm; else pm[1] &= (UINT8)~lm;
		pm += 16;
		while (cnt--)
		{
			pm[0] = v0; pm[1] = v1;
			pm += 16;
		}
		if (col & 1U) p1[0] |= rm; else p1[0] &= (UINT8)~rm;
		if (col & 2U) p1[1] |= rm; else p1[1] &= (UINT8)~rm;
	}
}

static void cas_rect20(UINT8 x0, UINT8 y0, UINT8 x1, UINT8 y1, UINT8 col)
{
	UINT8 tx0 = (UINT8)(x0 >> 3);
	UINT8 tx1 = (UINT8)(x1 >> 3);
	UINT8 lm  = (UINT8)(0xFFU >> (x0 & 7U));
	UINT8 rm  = (UINT8)(0xFFU << (7U - (x1 & 7U)));
	UINT8 y;
	if (x0 > x1 || y0 > y1) return;
	if (tx0 == tx1)
	{
		UINT8 m = (UINT8)(lm & rm);
		for (y = y0; y <= y1; y++)
		{
			UINT8 *p = (UINT8 *)(cas_row_base[(UINT8)((y >> 3) - 2U)] + ((UINT16)tx0 << 4) + (UINT8)((y & 7U) << 1));
			if (col & 1U) p[0] |= m; else p[0] &= (UINT8)~m;
			if (col & 2U) p[1] |= m; else p[1] &= (UINT8)~m;
		}
		return;
	}
	{
		UINT8 v0 = (col & 1U) ? 0xFFU : 0x00U;
		UINT8 v1 = (col & 2U) ? 0xFFU : 0x00U;
		UINT8 nmid = (UINT8)(tx1 - tx0 - 1U);
		UINT16 off0 = (UINT16)tx0 << 4;
		UINT8 *row = (UINT8 *)(cas_row_base[(UINT8)((y0 >> 3) - 2U)] + (UINT8)((y0 & 7U) << 1));
		for (y = y0; y <= y1; y++)
		{
			UINT8 *pm = row + off0;
			UINT8 cnt = nmid;
			if (col & 1U) pm[0] |= lm; else pm[0] &= (UINT8)~lm;
			if (col & 2U) pm[1] |= lm; else pm[1] &= (UINT8)~lm;
			pm += 16;
			while (cnt--)
			{
				pm[0] = v0; pm[1] = v1;
				pm += 16;
			}
			if (col & 1U) pm[0] |= rm; else pm[0] &= (UINT8)~rm;
			if (col & 2U) pm[1] |= rm; else pm[1] &= (UINT8)~rm;
			if ((y & 7U) == 7U) row += 306;
			else row += 2;
		}
	}
}

static void cas_line20(UINT8 x0, UINT8 y0, UINT8 x1, UINT8 y1, UINT8 col)
{
	INT8 dx = (x1 >= x0) ? (INT8)(x1 - x0) : (INT8)(x0 - x1);
	INT8 dy = (y1 >= y0) ? -(INT8)(y1 - y0) : -(INT8)(y0 - y1);
	INT8 sx = (x0 < x1) ? 1 : -1;
	INT8 sy = (y0 < y1) ? 1 : -1;
	INT16 err = (INT16)dx + (INT16)dy;
	INT16 e2;
	while (1)
	{
		cas_px20(x0, y0, col);
		if (x0 == x1 && y0 == y1) break;
		e2 = err << 1;
		if (e2 >= (INT16)dy) { err += (INT16)dy; x0 = (UINT8)((INT8)x0 + sx); }
		if (e2 <= (INT16)dx) { err += (INT16)dx; y0 = (UINT8)((INT8)y0 + sy); }
	}
}

static void cas_silk_glyph(UINT8 x, UINT8 y, UINT8 bpr, const UINT8 *g, UINT8 col)
{
	UINT8 tc  = (UINT8)(x >> 3);
	UINT8 sh  = (UINT8)(x & 7U);
	UINT8 inv = (UINT8)(8U - sh);
	UINT8 r, b0, b1, m0, m1, m2;

	for (r = 0U; r < 12U; r++)
	{
		UINT8 py = (UINT8)(y + r);
		UINT8 *tr;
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
		if (m0 && tc < 19U)
		{
			UINT8 *p = &tr[(UINT16)tc << 4];
			if (col & 1U) p[0] |= m0; else p[0] &= (UINT8)~m0;
			if (col & 2U) p[1] |= m0; else p[1] &= (UINT8)~m0;
		}
		if (m1 && (UINT8)(tc + 1U) < 19U)
		{
			UINT8 *p = &tr[(UINT16)(tc + 1U) << 4];
			if (col & 1U) p[0] |= m1; else p[0] &= (UINT8)~m1;
			if (col & 2U) p[1] |= m1; else p[1] &= (UINT8)~m1;
		}
		if (m2 && (UINT8)(tc + 2U) < 19U)
		{
			UINT8 *p = &tr[(UINT16)(tc + 2U) << 4];
			if (col & 1U) p[0] |= m2; else p[0] &= (UINT8)~m2;
			if (col & 2U) p[1] |= m2; else p[1] &= (UINT8)~m2;
		}
	}
}

static void cas_silk_text12(UINT8 x, UINT8 y, const UINT8 *s, UINT8 col, UINT8 x_limit)
{
	UINT8 *c_base = (UINT8 *)0xBE00U;
	UINT8 c1, c2, pa, page, gi, gcnt;
	UINT16 off;
	if (c_base[0] == 0x5CU && c_base[1] == 0xA3U && c_base[2] != 0U && c_base[2] <= 18U &&
	    strncmp((const char *)&c_base[3], (const char *)s, 20U) == 0)
	{
		const UINT8 *gp = &c_base[24];
		gcnt = c_base[2];
		for (gi = 0U; gi < gcnt; gi++)
		{
			cas_silk_glyph(gp[0], y, gp[1], &gp[2], col);
			gp += 26U;
		}
		return;
	}
	c_base[0] = 0x5CU;
	c_base[1] = 0xA3U;
	strncpy((char *)&c_base[3], (const char *)s, 20U);
	c_base[23] = 0U;
	gcnt = 0U;
	while (*s)
	{
		UINT8 *gp = &c_base[24U + (UINT16)gcnt * 26U];
		c1 = *s++;
		if (c1 < 0x80U)
		{
			if ((UINT8)(x + 6U) > x_limit) break;
			cas_silk_glyph(x, y, 1U, &ASC_DATA[(UINT16)c1 * 12U], col);
			if (gcnt < 11U) { gp[0] = x; gp[1] = 1U; memcpy(&gp[2], &ASC_DATA[(UINT16)c1 * 12U], 12U); gcnt++; }
			x = (UINT8)(x + 6U);
			continue;
		}
		if (*s == 0U) break;
		c2 = *s++;
		pa = zh_punct_in(c1, c2);
		if (pa != 0U)
		{
			if ((UINT8)(x + 6U) > x_limit) break;
			cas_silk_glyph(x, y, 1U, &ASC_DATA[(UINT16)pa * 12U], col);
			if (gcnt < 11U) { gp[0] = x; gp[1] = 1U; memcpy(&gp[2], &ASC_DATA[(UINT16)pa * 12U], 12U); gcnt++; }
			x = (UINT8)(x + 6U);
			continue;
		}
		if ((UINT8)(x + 12U) > x_limit) break;
		off = zh_glyph_in(c1, c2, &page);
		if (off != 0xFFFFU)
		{
			zh_fetch(page, off, zh_gbuf);
			cas_silk_glyph(x, y, 2U, zh_gbuf, col);
			if (gcnt < 11U) { gp[0] = x; gp[1] = 2U; memcpy(&gp[2], zh_gbuf, 24U); gcnt++; }
		}
		x = (UINT8)(x + 12U);
	}
	c_base[2] = gcnt;
}

/* ============================================================================
   2. Progress-Linked Magnetic Tape Spool Renderer (`0xB800` -> `0xB200`)
   ========================================================================== */

static UINT8 cas_hypot_q3(UINT8 ax, UINT8 ay)
{
	if (ax > 19U || ay > 19U) return 255U;
	return WAV_HYPOT_Q3[(UINT16)ay * 20U + ax];
}

static UINT8 cas_win_clip(UINT8 mid, UINT8 px, UINT8 py)
{
	UINT8 ax, ay;
	if (mid == 0U)
		return (UINT8)(px >= 42U && px <= 117U && py >= 55U && py <= 71U);
	if (mid == 1U)
	{
		UINT8 pcx = (px < 80U) ? 42U : 117U;
		ax = (px >= pcx) ? (UINT8)(px - pcx) : (UINT8)(pcx - px);
		ay = (py >= 63U) ? (UINT8)(py - 63U) : (UINT8)(63U - py);
		return (UINT8)(cas_hypot_q3(ax, ay) < 127U);
	}
	if (mid == 2U)
		return (UINT8)(px >= 16U && px <= 143U && py >= 44U && py <= 83U);
	if (mid == 3U)
	{
		UINT8 cx = (px < 36U) ? 36U : ((px > 123U) ? 123U : px);
		ax = (px >= cx) ? (UINT8)(px - cx) : (UINT8)(cx - px);
		ay = (py >= 63U) ? (UINT8)(py - 63U) : (UINT8)(63U - py);
		return (UINT8)(cas_hypot_q3(ax, ay) < 112U);
	}
	if (mid == 4U)
		return (UINT8)(px >= 16U && px <= 143U && py >= 43U && py <= 84U);
	/* mid == 5: 2000s ceramic black-glass visor */
	return (UINT8)(px >= 20U && px <= 139U && py >= 49U && py <= 76U);
}

static void cas_b2_span16(UINT8 r_hi, UINT8 r_lo, UINT8 lx, UINT8 rx, UINT8 col)
{
	static const UINT8 lm8[8] = { 0xFFU,0x7FU,0x3FU,0x1FU,0x0FU,0x07U,0x03U,0x01U };
	static const UINT8 rm8[8] = { 0x80U,0xC0U,0xE0U,0xF0U,0xF8U,0xFCU,0xFEU,0xFFU };
	UINT8 tc0, tc1, m;
	UINT8 *tp;
	if (lx > rx) return;
	tc0 = (UINT8)((lx >> 3) - 2U);
	tc1 = (UINT8)((rx >> 3) - 2U);
	tp = (UINT8 *)(((UINT16)r_hi << 8) | (UINT8)((tc0 << 4) | r_lo));
	if (tc0 == tc1)
	{
		m = (UINT8)(lm8[lx & 7U] & rm8[rx & 7U]);
		if (col & 1U) tp[0] |= m; else tp[0] &= (UINT8)~m;
		if (col & 2U) tp[1] |= m; else tp[1] &= (UINT8)~m;
		return;
	}
	m = lm8[lx & 7U];
	if (col & 1U) tp[0] |= m; else tp[0] &= (UINT8)~m;
	if (col & 2U) tp[1] |= m; else tp[1] &= (UINT8)~m;
	tp += 16U;
	tc0++;
	while (tc0 < tc1)
	{
		tp[0] = (col & 1U) ? 0xFFU : 0x00U;
		tp[1] = (col & 2U) ? 0xFFU : 0x00U;
		tp += 16U;
		tc0++;
	}
	m = rm8[rx & 7U];
	if (col & 1U) tp[0] |= m; else tp[0] &= (UINT8)~m;
	if (col & 2U) tp[1] |= m; else tp[1] &= (UINT8)~m;
}

static void cas_draw_one_spool16(UINT8 mid, UINT8 rcx, UINT8 r_q3)
{
	static const UINT8 min_hub_q3[6] = { 72U, 72U, 40U, 72U, 72U, 78U };
	static const UINT8 win_y0[6]     = { 55U, 47U, 44U, 49U, 44U, 49U };
	static const UINT8 win_y1[6]     = { 71U, 79U, 82U, 77U, 82U, 76U };
	UINT8 h_q3 = min_hub_q3[mid];
	UINT8 wy0  = win_y0[mid], wy1 = win_y1[mid];
	UINT8 r_in = (UINT8)(r_q3 - 6U);
	UINT8 rim_col = (mid == 4U) ? 1U : ((mid == 2U || mid == 5U) ? 2U : 3U);
	UINT8 py;

	for (py = wy0; py <= wy1; py++)
	{
		UINT8 ay = (py >= 63U) ? (UINT8)(py - 63U) : (UINT8)(63U - py);
		const UINT8 *hyp_row;
		UINT8 r_hi, r_lo, xmin, xmax, ax_out, ax_hub, lx, rx;
		if ((UINT8)(ay << 3) > r_q3) continue;
		hyp_row = &WAV_HYPOT_Q3[(UINT16)ay * 20U];
		if (hyp_row[0] > r_q3) continue;
		r_hi = (UINT8)(0xB2U + (UINT8)((py >> 3) - 5U));
		r_lo = (UINT8)((py & 7U) << 1);
		if (mid == 0U) { xmin = 42U; xmax = 117U; }
		else if (mid == 5U) { xmin = 20U; xmax = 139U; }
		else if (mid == 3U)
		{
			UINT8 kw = 14U;
			if (hyp_row[0] >= 112U) continue;
			while (kw != 0U && hyp_row[kw] >= 112U) kw--;
			xmin = (UINT8)(36U - kw);
			xmax = (UINT8)(123U + kw);
		}
		else { xmin = 16U; xmax = 143U; }

		ax_out = 19U;
		while (ax_out != 0U && hyp_row[ax_out] > r_q3) ax_out--;
		ax_hub = 0U;
		while (ax_hub <= ax_out && hyp_row[ax_hub] <= h_q3) ax_hub++;
		if (ax_hub > ax_out) continue;

		lx = (rcx > ax_out) ? (UINT8)(rcx - ax_out) : xmin;
		if (lx < xmin) lx = xmin;
		if (ax_hub == 0U)
		{
			rx = (UINT8)(rcx + ax_out);
			if (rx > xmax) rx = xmax;
			cas_b2_span16(r_hi, r_lo, lx, rx, rim_col);
			if (rim_col != 3U && hyp_row[0] < r_in)
			{
				UINT8 ax_i = ax_out;
				while (ax_i != 0U && hyp_row[ax_i] >= r_in) ax_i--;
				{
					UINT8 ilx = (rcx > ax_i) ? (UINT8)(rcx - ax_i) : xmin;
					UINT8 irx = (UINT8)(rcx + ax_i);
					if (ilx < xmin) ilx = xmin;
					if (irx > xmax) irx = xmax;
					cas_b2_span16(r_hi, r_lo, ilx, irx, 3U);
				}
			}
		}
		else
		{
			rx = (UINT8)(rcx - ax_hub);
			if (rx > xmax) rx = xmax;
			if (rcx >= ax_hub) cas_b2_span16(r_hi, r_lo, lx, rx, rim_col);
			lx = (UINT8)(rcx + ax_hub);
			rx = (UINT8)(rcx + ax_out);
			if (lx < xmin) lx = xmin;
			if (rx > xmax) rx = xmax;
			cas_b2_span16(r_hi, r_lo, lx, rx, rim_col);
			if (rim_col != 3U && hyp_row[ax_hub] < r_in)
			{
				UINT8 ax_i = ax_out;
				while (ax_i > ax_hub && hyp_row[ax_i] >= r_in) ax_i--;
				{
					UINT8 ilx = (rcx > ax_i) ? (UINT8)(rcx - ax_i) : xmin;
					UINT8 irx = (UINT8)(rcx - ax_hub);
					if (ilx < xmin) ilx = xmin;
					if (irx > xmax) irx = xmax;
					if (rcx >= ax_hub) cas_b2_span16(r_hi, r_lo, ilx, irx, 3U);
					ilx = (UINT8)(rcx + ax_hub);
					irx = (UINT8)(rcx + ax_i);
					if (ilx < xmin) ilx = xmin;
					if (irx > xmax) irx = xmax;
					cas_b2_span16(r_hi, r_lo, ilx, irx, 3U);
				}
			}
		}
	}
}

static UINT8 cas_cached_phase = 0xFFU;

/* Fast 16x-unrolled 6-page (1,536 B) page-aligned SRAM copy: `src_hi` (E) -> `dst_hi` (A) in 2,112 MC! */
static void cas_copy6_pages_asm(UINT8 dst_hi, UINT8 src_hi) __naked
{
	(void)dst_hi;
	(void)src_hi;
	__asm
	push	bc
	ld	h, a
	ld	l, #0x00
	ld	d, e
	ld	e, #0x00
	ld	b, #6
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

static void cas_rebuild_spool_cache(UINT8 mid, UINT8 tier)
{
	static const UINT8 rcxL_tbl[6] = { 43U, 42U, 41U, 43U, 43U, 44U };
	static const UINT8 rcxR_tbl[6] = { 116U, 117U, 118U, 116U, 116U, 115U };
	UINT8 rL, rR;

	if (tier > 8U) tier = 8U;
	cas_last_tier = tier;
	cas_cached_phase = 0xFFU;
	cas_copy6_pages_asm(0xB2U, 0xB8U);
	if (mid == 2U || mid == 4U) return;

	rL = (UINT8)(139U - (UINT8)(tier * 5U));
	rR = (UINT8)(99U  + (UINT8)(tier * 5U));
	if (mid == 4U) { rL = (UINT8)(rL + 8U); rR = (UINT8)(rR + 8U); }
	else if (mid == 1U) { if (rL > 125U) rL = 125U; if (rR > 125U) rR = 125U; }
	else if (mid == 3U) { if (rL > 110U) rL = 110U; if (rR > 110U) rR = 110U; }
	else if (mid == 5U) { if (rL > 108U) rL = 108U; if (rR > 108U) rR = 108U; }

	cas_draw_one_spool16(mid, rcxL_tbl[mid], rL);
	cas_draw_one_spool16(mid, rcxR_tbl[mid], rR);
}

/* ============================================================================
   3. Fast Hub / 3-Blade Open-Reel Unpacker & 7-Bar VFD Flux Stamper (`0xA000`)
   ========================================================================== */

static void cas_rle_unpack_to_a800(const UINT8 *rle) __naked
{
	(void)rle;
	__asm
	push	bc
	ld	h, #0xA8
	ld	l, #0x00
00600$:
	ld	a, (de)
	inc	de
	or	a, a
	jr	Z, 00620$
	bit	7, a
	jr	NZ, 00610$
	ld	b, a
00602$:
	ld	a, (de)
	inc	de
	ld	(hl+), a
	dec	b
	jr	NZ, 00602$
	jr	00600$
00610$:
	sub	a, #0x7E
	ld	b, a
	ld	a, (de)
	inc	de
00612$:
	ld	(hl+), a
	dec	b
	jr	NZ, 00612$
	jr	00600$
00620$:
	pop	bc
	ret
	__endasm;
}

static UINT8 s_cas_bhi = 0xA0U;

static void cas_blit_hub21_fast_asm(UINT8 r_lo_init) __naked
{
	(void)r_lo_init;
	__asm
	push	bc
	ld	l, a
	ld	a, (#_s_cas_bhi)
	inc	a
	ld	h, a
	ld	de, #0xA800
	ld	b, #21
00001$:
	; Col 0 (`+0`)
	ld	a, (de)
	or	a, a
	jr	Z, 00002$
	push	bc
	ld	c, a
	cpl
	and	a, (hl)
	ld	b, a
	ld	a, e
	add	a, #63
	ld	e, a
	ld	a, (de)
	and	a, c
	or	a, b
	ld	(hl+), a
	ld	a, c
	cpl
	and	a, (hl)
	ld	b, a
	ld	a, e
	add	a, #63
	ld	e, a
	ld	a, (de)
	and	a, c
	or	a, b
	ld	(hl-), a
	ld	a, e
	sub	a, #126
	ld	e, a
	pop	bc
00002$:
	inc	e
	; Col 1 (`+16`)
	ld	a, (de)
	or	a, a
	jr	Z, 00003$
	push	bc
	ld	c, a
	ld	a, l
	add	a, #16
	ld	l, a
	ld	a, c
	cpl
	and	a, (hl)
	ld	b, a
	ld	a, e
	add	a, #63
	ld	e, a
	ld	a, (de)
	and	a, c
	or	a, b
	ld	(hl+), a
	ld	a, c
	cpl
	and	a, (hl)
	ld	b, a
	ld	a, e
	add	a, #63
	ld	e, a
	ld	a, (de)
	and	a, c
	or	a, b
	ld	(hl), a
	ld	a, l
	sub	a, #17
	ld	l, a
	ld	a, e
	sub	a, #126
	ld	e, a
	pop	bc
00003$:
	inc	e
	; Col 2 (`+32`)
	ld	a, (de)
	or	a, a
	jr	Z, 00004$
	push	bc
	ld	c, a
	ld	a, l
	add	a, #32
	ld	l, a
	ld	a, c
	cpl
	and	a, (hl)
	ld	b, a
	ld	a, e
	add	a, #63
	ld	e, a
	ld	a, (de)
	and	a, c
	or	a, b
	ld	(hl+), a
	ld	a, c
	cpl
	and	a, (hl)
	ld	b, a
	ld	a, e
	add	a, #63
	ld	e, a
	ld	a, (de)
	and	a, c
	or	a, b
	ld	(hl), a
	ld	a, l
	sub	a, #33
	ld	l, a
	ld	a, e
	sub	a, #126
	ld	e, a
	pop	bc
00004$:
	inc	e
	ld	a, l
	and	a, #0x0E
	cp	a, #0x0E
	jr	Z, 00005$
	inc	l
	inc	l
	jr	00006$
00005$:
	inc	h
	ld	a, l
	and	a, #0xF0
	ld	l, a
00006$:
	dec	b
	jp	NZ, 00001$
	pop	bc
	ret
	__endasm;
}

static void cas_stamp_hub_frame16(UINT8 mid, UINT8 phase, UINT8 tier)
{
	static const UINT8 hub_grp[6] = { 2U, 0U, 0xFFU, 2U, 2U, 4U };
	UINT8 side, ry, c;
	(void)tier;

	if (phase >= 12U) phase = 0U;
	if (mid == 2U)
	{
		for (side = 0U; side < 2U; side++)
		{
			UINT8 tc16 = side ? 0xA0U : 0x00U;
			const UINT8 *fm = (const UINT8 *)0xA800U;
			const UINT8 *cm = (const UINT8 *)(0xA800U + 234U);
			UINT8 r_hi = s_cas_bhi, r_lo = (UINT8)(tc16 | 8U); /* py = 44 -> tr=0, yr=4 (8) */
			wav_cas_unpack_or12_b(side, phase);
			for (ry = 0U; ry < 39U; ry++)
			{
				UINT8 *p = (UINT8 *)(((UINT16)r_hi << 8) | r_lo);
				for (c = 0U; c < 6U; c++, fm++, cm++, p += 16U)
				{
					UINT8 m = *fm;
					if (m)
					{
						p[0] |= m;
						p[1] = (UINT8)((p[1] & (UINT8)~m) | *cm);
					}
				}
				if ((r_lo & 0x0EU) == 0x0EU) { r_hi++; r_lo &= 0xF0U; }
				else r_lo = (UINT8)(r_lo + 2U);
			}
		}
		return;
	}

	/* Standard rotating inner hubs (`21` rows `py=53..73`, `3` cols) via direct pointer walk! */
	for (side = 0U; side < 2U; side++)
	{
		UINT8 grp = (UINT8)(hub_grp[mid] + side);
		UINT8 tc16 = side ? 0xB0U : 0x20U;
		UINT8 r_lo = (UINT8)(tc16 | 10U); /* py = 53 -> tr=1 (0xA1), yr=5 (10) */

		wav_cas_unpack_hub12_b(grp, phase);
		if (mid == 0U)
		{
			UINT8 *wm8 = (UINT8 *)0xA800U;
			wm8[0] = 0U; wm8[1] = 0U; wm8[2] = 0U; wm8[3] = 0U; wm8[4] = 0U; wm8[5] = 0U;
			wm8[57] = 0U; wm8[58] = 0U; wm8[59] = 0U; wm8[60] = 0U; wm8[61] = 0U; wm8[62] = 0U;
			for (ry = 6U; ry < 57U; ry = (UINT8)(ry + 3U))
			{
				if (!side) { wm8[ry] = 0U; wm8[(UINT8)(ry + 1U)] &= 0x3FU; }
				else       { wm8[(UINT8)(ry + 1U)] &= 0xFCU; wm8[(UINT8)(ry + 2U)] = 0U; }
			}
		}
		cas_blit_hub21_fast_asm(r_lo);

		/* v8.0: Removed stray 1px orbiting specular dot around hub teeth! */
	}
}

static void cas_fill_vfd_bg16(UINT8 mid)
{
	UINT8 y_top = (mid == 0U) ? 55U : ((mid == 5U) ? 52U : ((mid == 3U) ? 51U : 49U));
	UINT8 y_bot = (mid == 0U) ? 71U : ((mid == 5U) ? 74U : ((mid == 3U) ? 75U : 77U));
	UINT8 py;
	for (py = y_top; py <= y_bot; py++)
	{
		UINT8 r_hi = (UINT8)(s_cas_bhi + (UINT8)((py >> 3) - 5U));
		UINT8 *p6 = (UINT8 *)(((UINT16)r_hi << 8) | (UINT8)(0x60U | ((py & 7U) << 1)));
		p6[0]  |= 0x7FU; p6[1]  |= 0x7FU;
		p6[16]  = 0xFFU; p6[17]  = 0xFFU;
		p6[32]  = 0xFFU; p6[33]  = 0xFFU;
		p6[48] |= 0xFEU; p6[49] |= 0xFEU;
	}
}

static const UINT8 CAS_VFD_TC16[7]  = { 0x60U, 0x60U, 0x70U, 0x70U, 0x80U, 0x80U, 0x90U };
static const UINT8 CAS_VFD_M0_W3[7] = { 0x38U, 0x03U, 0x38U, 0x03U, 0x38U, 0x03U, 0x38U };
static const UINT8 CAS_VFD_M0_W2[7] = { 0x18U, 0x01U, 0x18U, 0x01U, 0x18U, 0x01U, 0x18U };
static const UINT8 CAS_VFD_M1[7]    = { 0x00U, 0x80U, 0x00U, 0x80U, 0x00U, 0x80U, 0x00U };
/* py = 54..72 (`63-9 .. 63+9`) precomputed Y-(hi, lo) */
static const UINT8 CAS_VFD_YHI[19] = {
	0xA1,0xA1, 0xA2,0xA2,0xA2,0xA2,0xA2,0xA2,0xA2,0xA2, 0xA3,0xA3,0xA3,0xA3,0xA3,0xA3,0xA3,0xA3, 0xA4
};
static const UINT8 CAS_VFD_YLO[19] = {
	12,14, 0,2,4,6,8,10,12,14, 0,2,4,6,8,10,12,14, 0
};

static UINT8 s_vfd_m0, s_vfd_m1, s_vfd_cnt;

static void cas_vfd_col_asm(UINT16 p_start) __naked
{
	(void)p_start;
	__asm
	push	bc
	ld	h, d
	ld	l, e
	ld	a, (#_s_vfd_m0)
	ld	c, a
	cpl
	ld	d, a
	ld	a, (#_s_vfd_m1)
	ld	e, a
	ld	a, (#_s_vfd_cnt)
	ld	b, a
00001$:
	ld	a, (hl)
	or	a, c
	ld	(hl+), a
	ld	a, (hl)
	and	a, d
	ld	(hl), a
	bit	7, e
	jr	Z, 00003$
	ld	a, l
	add	a, #15
	ld	l, a
	ld	a, (hl)
	or	a, #0x80
	ld	(hl+), a
	ld	a, (hl)
	and	a, #0x7F
	ld	(hl), a
	ld	a, l
	sub	a, #17
	ld	l, a
	jr	00004$
00003$:
	dec	l
00004$:
	ld	a, l
	and	a, #0x0E
	cp	a, #0x0E
	jr	Z, 00005$
	inc	l
	inc	l
	jr	00006$
00005$:
	inc	h
	ld	a, l
	and	a, #0xF0
	ld	l, a
00006$:
	dec	b
	jr	NZ, 00001$
	pop	bc
	ret
	__endasm;
}

static void cas_stamp_vfd_flux16(UINT8 mid, const UINT8 *bars16, UINT8 paused)
{
	UINT8 max_h = (mid == 0U) ? 6U : 9U;
	const UINT8 *m0_tbl = (mid == 0U) ? CAS_VFD_M0_W3 : CAS_VFD_M0_W2;
	UINT8 i;

	for (i = 0U; i < 7U; i++)
	{
		UINT8 fh = 1U;
		UINT8 y0;
		if (!paused && bars16)
		{
			UINT8 bi = (UINT8)(i << 1);
			UINT8 av = (UINT8)(((UINT16)bars16[bi] + bars16[(UINT8)(bi + 1U)] + 2U) >> 2);
			if (av < 1U) av = 1U;
			if (av > max_h) av = max_h;
			fh = av;
		}
		y0 = (UINT8)(9U - fh);
		s_vfd_m0  = m0_tbl[i];
		s_vfd_m1  = CAS_VFD_M1[i];
		s_vfd_cnt = (UINT8)((fh << 1) + 1U);
		cas_vfd_col_asm(((UINT16)(UINT8)(CAS_VFD_YHI[y0] - 0xA0U + s_cas_bhi) << 8) | (UINT8)(CAS_VFD_TC16[i] | CAS_VFD_YLO[y0]));
	}
}

static void cas_copy_row256_asm(UINT8 *dst, const UINT8 *src) __naked
{
	(void)dst;
	(void)src;
	__asm
	ld	h, b
	ld	l, c
	ld	b, #16
00001$:
	ld	a, (hl+)
	ld	(de), a
	inc	de
	ld	a, (hl+)
	ld	(de), a
	inc	de
	ld	a, (hl+)
	ld	(de), a
	inc	de
	ld	a, (hl+)
	ld	(de), a
	inc	de
	ld	a, (hl+)
	ld	(de), a
	inc	de
	ld	a, (hl+)
	ld	(de), a
	inc	de
	ld	a, (hl+)
	ld	(de), a
	inc	de
	ld	a, (hl+)
	ld	(de), a
	inc	de
	ld	a, (hl+)
	ld	(de), a
	inc	de
	ld	a, (hl+)
	ld	(de), a
	inc	de
	ld	a, (hl+)
	ld	(de), a
	inc	de
	ld	a, (hl+)
	ld	(de), a
	inc	de
	ld	a, (hl+)
	ld	(de), a
	inc	de
	ld	a, (hl+)
	ld	(de), a
	inc	de
	ld	a, (hl+)
	ld	(de), a
	inc	de
	ld	a, (hl+)
	ld	(de), a
	inc	de
	dec	b
	jr	NZ, 00001$
	ret
	__endasm;
}

void wav_cas_stage_full_b(const UINT8 *title, UINT8 prog_px) __banked
{
	static const UINT8 hole_x[4] = { 47U, 112U, 60U, 99U };
	static const UINT8 hole_y[4] = { 93U,  93U, 95U, 95U };
	static const UINT8 hole_r[4] = {  2U,   2U,  1U,  1U };
	UINT8 mid = (wav_cas_era < 6U) ? wav_cas_era : 0U;
	UINT8 silk_col = WAV_CAS_META[(UINT8)(mid * 26U + 24U)];
	UINT8 tier = (UINT8)((prog_px > 133U ? 133U : prog_px) >> 4);
	UINT8 py, px, i;

	HW_BANK = S6_UI_SRAM_BANK;
	hw_set_page(A000Address_SRAM);

	{
		UINT8 py_top = (mid == 3U) ? 23U : 20U;
		UINT8 py_bot = (mid == 3U) ? 94U : 97U;
		UINT8 bgc    = (mid == 2U) ? 1U : 2U;
		UINT8 rc     = (mid == 2U) ? 2U : 3U;
		cas_rect20(4U, py_top, 155U, py_bot, bgc);
		for (py = 17U; py <= 100U; py++)
		{
			if (py >= py_top && py <= py_bot)
			{
				UINT8 *row = (UINT8 *)(cas_row_base[(UINT8)((py >> 3) - 2U)] + (UINT8)((py & 7U) << 1));
				row[0] = (UINT8)((row[0] & 0x0FU) | 0x30U);
				row[1] = (UINT8)((row[1] & 0x0FU) | 0x20U);
				row[304] = (UINT8)((row[304] & 0xF0U) | (rc & 1U ? 0x08U : 0U) | 0x04U);
				row[305] = (UINT8)((row[305] & 0xF0U) | (rc & 2U ? 0x08U : 0U) | 0x04U);
				continue;
			}
			{
				UINT8 d1 = (UINT8)(py - 17U);
				UINT8 d2 = (UINT8)(100U - py);
				UINT8 de = (d1 < d2) ? d1 : d2;
				UINT8 ins, lx, rx;
				if (mid == 3U)      ins = (de < 6U) ? (UINT8)(6U - de) : 0U;
				else if (mid == 0U) ins = (de == 0U) ? 2U : ((de == 1U) ? 1U : 0U);
				else                ins = (de < 3U) ? (UINT8)(3U - de) : 0U;
				lx = (UINT8)(2U + ins);
				rx = (UINT8)(157U - ins);
				if (py == 17U || py == 100U)
				{
					cas_hline20(lx, rx, py, 3U);
				}
				else if (py == 18U)
				{
					cas_hline20(lx, rx, py, 1U);
					cas_px20(lx, py, 3U);
					cas_px20(rx, py, 3U);
				}
				else
				{
					cas_hline20(lx, rx, py, bgc);
					cas_px20(lx, py, 3U);
					cas_px20(rx, py, 3U);
					cas_px20((UINT8)(lx + 1U), py, 1U);
					cas_px20((UINT8)(rx - 1U), py, rc);
				}
			}
		}
	}

	if (mid == 2U)
	{
		cas_rect20(8U, 24U, 151U, 39U, 2U);
		cas_hline20(32U, 150U, 24U, 3U);
		cas_hline20(32U, 150U, 39U, 1U);
	}
	if (mid != 5U)
	{
		for (py = 74U; py <= 84U; py++)
		{
			cas_px20(2U, py, 0U); cas_px20(3U, py, 3U); cas_px20(4U, py, 1U);
			cas_px20(157U, py, 0U); cas_px20(156U, py, 3U);
		}
		{
			static const UINT8 sc_xy[12] = { 6U,19U, 150U,19U, 6U,95U, 150U,95U, 6U,56U, 150U,56U };
			UINT8 nsc = (mid == 2U) ? 6U : 4U;
			for (i = 0U; i < nsc; i++)
			{
				UINT8 sx = sc_xy[(UINT8)(i << 1)], sy = sc_xy[(UINT8)((i << 1) + 1U)];
				cas_rect20(sx, sy, (UINT8)(sx + 2U), (UINT8)(sy + 2U), 3U);
				cas_px20((UINT8)(sx + 1U), (UINT8)(sy + 1U), (mid == 2U) ? 2U : 1U);
			}
			if (mid == 0U)
			{
				cas_rect20(79U, 86U, 81U, 88U, 3U);
				cas_px20(80U, 87U, 1U);
			}
		}
	}

	if (mid == 0U)
	{
		cas_hline20(30U, 129U, 20U, 3U);
		cas_hline20(30U, 129U, 21U, 1U);
	}
	else if (mid == 2U || mid == 5U)
	{
		cas_hline20(48U, 111U, 20U, (mid == 2U) ? 2U : 1U);
	}
	else
	{
		for (px = 54U; px < 106U; px = (UINT8)(px + 4U))
		{
			cas_px20(px, 19U, 1U); cas_px20((UINT8)(px + 1U), 19U, 1U);
			cas_px20(px, 20U, 3U); cas_px20((UINT8)(px + 1U), 20U, 3U);
			cas_px20(px, 21U, 3U); cas_px20((UINT8)(px + 1U), 21U, 3U);
		}
		cas_px20(16U, 19U, 1U);
		cas_hline20(15U, 17U, 20U, 1U);
		cas_hline20(14U, 18U, 21U, 1U);
	}

	cas_rect20(8U,  24U, 31U, 39U, 3U);
	cas_rect20(10U, 26U, 27U, 34U, 2U);
	cas_px20(10U, 26U, 3U); cas_px20(27U, 26U, 3U);
	cas_px20(10U, 34U, 3U); cas_px20(27U, 34U, 3U);
	for (i = 0U; i < 5U; i++)
	{
		static const UINT8 MID_STAMP_TX123[15] = {
			0x11U, 0x77U, 0x00U,
			0x1BU, 0x24U, 0x80U,
			0x15U, 0x24U, 0x80U,
			0x11U, 0x24U, 0x80U,
			0x11U, 0x77U, 0x00U
		};
		UINT8 yw = (UINT8)(28U + i);
		UINT8 *tr = (UINT8 *)(0xA000U + (UINT16)((UINT8)(yw >> 3) - 2U) * 320U + (UINT8)((yw & 7U) << 1));
		const UINT8 *sm = wav_is_midi_mode ? &MID_STAMP_TX123[(UINT8)(i * 3U)] : &WAV_STAMP_TX123[(UINT8)(i * 3U)];
		tr[16] |= sm[0]; tr[17] &= (UINT8)~sm[0];
		tr[32] |= sm[1]; tr[33] &= (UINT8)~sm[1];
		tr[48] |= sm[2]; tr[49] &= (UINT8)~sm[2];
	}

	cas_silk_text12(32U, 25U, title, silk_col, 150U);
	if (mid < 4U)
		cas_hline20(32U, 149U, 38U, (mid == 3U) ? 1U : 3U);

	if (mid == 0U)
	{
		for (py = 43U; py < 84U; py = (UINT8)(py + 3U))
		{
			cas_hline20(8U, 151U, py, 3U);
			cas_hline20(8U, 151U, (UINT8)(py + 1U), 1U);
		}
		cas_rect20(39U, 52U, 120U, 74U, 1U);
		cas_rect20(40U, 53U, 119U, 73U, 3U);
		cas_rect20(42U, 55U, 117U, 71U, 2U);
	}
	else if (mid == 1U)
	{
		cas_rect20(7U, 43U, 152U, 83U, 3U);
		cas_rect20(8U, 44U, 151U, 82U, 1U);
		for (py = 47U; py < 81U; py = (UINT8)(py + 4U))
		{
			cas_hline20(10U,  20U,  py, 2U);
			cas_hline20(139U, 149U, py, 2U);
		}
		{
			static const UINT8 mid1_c20[360] = {
				0xC0U,0x7FU,0x00U,0xFFU,0x00U,0xFFU,0x00U,0xFFU,0x1FU,0xF0U,0xF8U,0x0FU,0x00U,0xFFU,0x00U,0xFFU,0x00U,0xFFU,0x03U,0xFEU,
				0xC0U,0x7FU,0x00U,0xFFU,0x00U,0xFFU,0x00U,0xFFU,0x1FU,0xF0U,0xF8U,0x0FU,0x00U,0xFFU,0x00U,0xFFU,0x00U,0xFFU,0x03U,0xFEU,
				0xC0U,0x7FU,0x00U,0xFFU,0x00U,0xFFU,0x00U,0xFFU,0x1FU,0xF0U,0xF8U,0x0FU,0x00U,0xFFU,0x00U,0xFFU,0x00U,0xFFU,0x03U,0xFEU,
				0xE0U,0x7FU,0x00U,0xFFU,0x00U,0xFFU,0x00U,0xFFU,0x3FU,0xF0U,0xFCU,0x0FU,0x00U,0xFFU,0x00U,0xFFU,0x00U,0xFFU,0x07U,0xFEU,
				0xE0U,0x7FU,0x00U,0xFFU,0x00U,0xFFU,0x00U,0xFFU,0x3FU,0xF0U,0xFCU,0x0FU,0x00U,0xFFU,0x00U,0xFFU,0x00U,0xFFU,0x07U,0xFEU,
				0xE0U,0x7FU,0x00U,0xFFU,0x00U,0xFFU,0x00U,0xFFU,0x3FU,0xF0U,0xFCU,0x0FU,0x00U,0xFFU,0x00U,0xFFU,0x00U,0xFFU,0x07U,0xFEU,
				0xE0U,0x3FU,0x00U,0xFFU,0x00U,0xFFU,0x00U,0xFFU,0x3FU,0xE0U,0xFCU,0x07U,0x00U,0xFFU,0x00U,0xFFU,0x00U,0xFFU,0x07U,0xFCU,
				0xF0U,0x3FU,0x00U,0xFFU,0x00U,0xFFU,0x00U,0xFFU,0x7FU,0xE0U,0xFEU,0x07U,0x00U,0xFFU,0x00U,0xFFU,0x00U,0xFFU,0x0FU,0xFCU,
				0xF0U,0x1FU,0x00U,0xFFU,0x00U,0xFFU,0x00U,0xFFU,0x7FU,0xC0U,0xFEU,0x03U,0x00U,0xFFU,0x00U,0xFFU,0x00U,0xFFU,0x0FU,0xF8U,
				0xF8U,0x1FU,0x00U,0xFFU,0x00U,0xFFU,0x00U,0xFFU,0xFFU,0xC0U,0xFFU,0x03U,0x00U,0xFFU,0x00U,0xFFU,0x00U,0xFFU,0x1FU,0xF8U,
				0xFCU,0x0FU,0x00U,0xFFU,0x00U,0xFFU,0x01U,0xFFU,0xFFU,0x80U,0xFFU,0x01U,0x80U,0xFFU,0x00U,0xFFU,0x00U,0xFFU,0x3FU,0xF0U,
				0xFEU,0x0FU,0x00U,0xFFU,0x00U,0xFFU,0x03U,0xFFU,0xFFU,0x80U,0xFFU,0x01U,0xC0U,0xFFU,0x00U,0xFFU,0x00U,0xFFU,0x7FU,0xF0U,
				0xFFU,0x07U,0x00U,0xFFU,0x00U,0xFFU,0x07U,0xFFU,0xFFU,0x00U,0xFFU,0x00U,0xE0U,0xFFU,0x00U,0xFFU,0x00U,0xFFU,0xFFU,0xE0U,
				0xFFU,0x03U,0x80U,0xFFU,0x00U,0xFFU,0x0FU,0xFEU,0xFFU,0x00U,0xFFU,0x00U,0xF0U,0x7FU,0x00U,0xFFU,0x01U,0xFFU,0xFFU,0xC0U,
				0xFFU,0x01U,0xC0U,0xFFU,0x00U,0xFFU,0x1FU,0xFCU,0xFFU,0x00U,0xFFU,0x00U,0xF8U,0x3FU,0x00U,0xFFU,0x03U,0xFFU,0xFFU,0x80U,
				0xFFU,0x00U,0xF0U,0x7FU,0x00U,0xFFU,0x7FU,0xF0U,0xFFU,0x00U,0xFFU,0x00U,0xFEU,0x0FU,0x00U,0xFFU,0x0FU,0xFEU,0xFFU,0x00U,
				0xFFU,0x00U,0xFFU,0x1FU,0x07U,0xFFU,0xFFU,0xC0U,0xFFU,0x00U,0xFFU,0x00U,0xFFU,0x03U,0xE0U,0xFFU,0xFFU,0xF8U,0xFFU,0x00U,
				0xFFU,0x00U,0xFFU,0x07U,0xFFU,0xFFU,0xFFU,0x00U,0xFFU,0x00U,0xFFU,0x00U,0xFFU,0x00U,0xFFU,0xFFU,0xFFU,0xE0U,0xFFU,0x00U
			};
			for (py = 46U; py <= 80U; py++)
			{
				UINT8 ay = (py >= 63U) ? (UINT8)(py - 63U) : (UINT8)(63U - py);
				const UINT8 *sp = &mid1_c20[(UINT16)ay * 20U];
				UINT8 *rp = (UINT8 *)(cas_row_base[(UINT8)((py >> 3) - 2U)] + (UINT8)((py & 7U) << 1));
				rp[48] = sp[0]; rp[49] = sp[1]; rp[64] = sp[2]; rp[65] = sp[3]; rp[80] = sp[4]; rp[81] = sp[5]; rp[96] = sp[6]; rp[97] = sp[7]; rp[112] = sp[8]; rp[113] = sp[9];
				rp[192] = sp[10]; rp[193] = sp[11]; rp[208] = sp[12]; rp[209] = sp[13]; rp[224] = sp[14]; rp[225] = sp[15]; rp[240] = sp[16]; rp[241] = sp[17]; rp[256] = sp[18]; rp[257] = sp[19];
			}
		}
		cas_rect20(65U, 48U, 94U, 78U, 3U);
	}
	else if (mid == 2U)
	{
		cas_rect20(11U, 42U, 148U, 84U, 3U);
		cas_rect20(12U, 43U, 147U, 83U, 2U);
		cas_rect20(38U, 42U, 44U,  44U, 1U);
		cas_rect20(38U, 82U, 44U,  84U, 1U);
		cas_rect20(115U,42U, 121U, 44U, 1U);
		cas_rect20(115U,82U, 121U, 84U, 1U);
		cas_rect20(66U, 48U, 93U,  78U, 3U);
		cas_hline20(66U, 93U, 47U, 1U);
		cas_hline20(66U, 93U, 79U, 1U);
	}
	else if (mid == 3U)
	{
		for (py = 49U; py < 79U; py = (UINT8)(py + 5U))
		{
			cas_rect20(8U,   py, 15U,  (UINT8)(py + 1U), 3U);
			cas_rect20(144U, py, 151U, (UINT8)(py + 1U), 3U);
		}
		for (py = 46U; py <= 80U; py++)
		{
			UINT8 ay = (py >= 63U) ? (UINT8)(py - 63U) : (UINT8)(63U - py);
			const UINT8 *hr = &WAV_HYPOT_Q3[(UINT16)ay * 20U];
			UINT8 k = 17U;
			if (hr[0] > 132U) continue;
			while (k != 0U && hr[k] > 132U) k--;
			cas_hline20((UINT8)(36U - k), (UINT8)(123U + k), py, 1U);
			if (hr[0] < 122U)
			{
				while (k != 0U && hr[k] >= 122U) k--;
				cas_hline20((UINT8)(36U - k), (UINT8)(123U + k), py, 3U);
				if (hr[0] < 112U)
				{
					while (k != 0U && hr[k] >= 112U) k--;
					cas_hline20((UINT8)(36U - k), (UINT8)(123U + k), py, 2U);
				}
			}
		}
	}
	else if (mid == 4U)
	{
		cas_hline20(12U, 147U, 42U, 1U);
		cas_hline20(22U, 137U, 83U, 3U);
		for (i = 0U; i < 2U; i++)
		{
			UINT8 rgx = i ? 144U : 15U;
			for (py = 74U; py <= 82U; py++)
			{
				UINT8 ay = (py >= 78U) ? (UINT8)(py - 78U) : (UINT8)(78U - py);
				for (px = (UINT8)(rgx - 4U); px <= (UINT8)(rgx + 4U); px++)
				{
					UINT8 ax = (px >= rgx) ? (UINT8)(px - rgx) : (UINT8)(rgx - px);
					UINT8 d8 = cas_hypot_q3(ax, ay);
					if (d8 >= 18U && d8 <= 30U) cas_px20(px, py, 1U);
					else if (d8 < 18U)          cas_px20(px, py, 3U);
				}
			}
		}
		cas_line20(28U,  72U, 13U,  78U, 3U);
		cas_line20(13U,  80U, 44U,  89U, 3U);
		cas_line20(131U, 72U, 146U, 78U, 3U);
		cas_line20(146U, 80U, 115U, 89U, 3U);
		cas_rect20(66U, 48U, 93U, 78U, 3U);
		cas_hline20(66U, 93U, 47U, 1U);
		cas_hline20(66U, 93U, 79U, 1U);
	}
	else
	{
		for (py = 48U; py <= 77U; py++)
		{
			UINT8 wi = (UINT8)((py - 48U) / 3U);
			cas_hline20((UINT8)(7U + wi), (UINT8)(152U - wi), py, 3U);
		}
		cas_hline20(7U,  152U, 47U, 1U);
		cas_hline20(17U, 142U, 78U, 1U);
	}

	if (mid == 2U)
	{
		static const UINT8 dx15[15] = { 0U,0U,0U,1U,1U,1U,2U,2U,2U,3U,3U,3U,4U,4U,5U };
		cas_rect20(38U, 87U, 121U, 99U, 2U);
		for (i = 1U; i <= 13U; i++)
		{
			UINT8 d = dx15[i];
			UINT8 lx = (UINT8)(38U - d), rx = (UINT8)(121U + d), yy = (UINT8)(86U + i);
			if (d > 1U) { cas_hline20((UINT8)(lx + 1U), 37U, yy, 2U); cas_hline20(122U, (UINT8)(rx - 1U), yy, 2U); }
			cas_px20(lx, yy, 3U);
			cas_px20(rx, yy, 3U);
		}
		cas_hline20(38U, 121U, 86U,  3U);
		cas_hline20(33U, 126U, 100U, 3U);
	}
	else
	{
		UINT8 top_c = (mid == 0U || mid == 5U) ? 3U : 1U;
		cas_hline20(38U, 121U, 86U, top_c);
		cas_hline20(38U, 121U, 87U, 3U);
		for (i = 1U; i <= 13U; i++)
		{
			UINT8 lx = (UINT8)(38U - (UINT8)((i * 5U) / 13U));
			UINT8 rx = (UINT8)(121U + (UINT8)((i * 5U) / 13U));
			cas_px20(lx, (UINT8)(86U + i), top_c);
			cas_px20((UINT8)(lx + 1U), (UINT8)(86U + i), 3U);
			cas_px20(rx, (UINT8)(86U + i), 3U);
		}
	}
	for (i = 0U; i < 4U; i++)
	{
		UINT8 hx = hole_x[i], hy = hole_y[i], hr = hole_r[i];
		cas_rect20((UINT8)(hx - hr), (UINT8)(hy - hr), (UINT8)(hx + hr), (UINT8)(hy + hr), 3U);
		if (hr == 2U)
			cas_hline20((UINT8)(hx - 1U), (UINT8)(hx + 1U), (UINT8)(hy + 2U), 1U);
	}
	cas_rect20(71U, 90U, 88U, 97U, 3U);
	cas_rect20(75U, 92U, 84U, 95U, 2U);
	cas_rect20(77U, 93U, 82U, 94U, 1U);

	for (i = 0U; i < 6U; i++)
		cas_copy_row256_asm((UINT8 *)(0xB800U + ((UINT16)i << 8)),
		                    (const UINT8 *)(0xA000U + (UINT16)(3U + i) * 320U + 32U));

	{
		static UINT8 s_lr128[128];
		memcpy(&s_lr128[0],  (const void *)0xA780U, 32U);
		memcpy(&s_lr128[32], (const void *)0xA8A0U, 64U);
		memcpy(&s_lr128[96], (const void *)0xA9E0U, 32U);

		cas_rebuild_spool_cache(mid, tier);
		s_cas_bhi = 0xB2U;
		cas_stamp_hub_frame16(mid, cas_rot_phase, tier);
		cas_fill_vfd_bg16(mid);
		cas_stamp_vfd_flux16(mid, NULL, 1U);
		s_cas_bhi = 0xA0U;

		memcpy((void *)0xA780U, &s_lr128[0],  32U);
		memcpy((void *)0xA8A0U, &s_lr128[32], 64U);
		memcpy((void *)0xA9E0U, &s_lr128[96], 32U);

		for (i = 0U; i < 6U; i++)
			cas_copy_row256_asm((UINT8 *)(0xA000U + (UINT16)(3U + i) * 320U + 32U),
			                    (const UINT8 *)(0xB200U + ((UINT16)i << 8)));
		cas_rebuild_spool_cache(mid, tier);
	}

	HW_BANK = 0U;
	hw_set_page(A000Address_TF);
}

void wav_cas_prepare_frame_b(UINT8 paused, UINT8 prog_px, const UINT8 *bars16) __banked
{
	UINT8 mid = (wav_cas_era < 6U) ? wav_cas_era : 0U;
	UINT8 tier = (UINT8)((prog_px > 133U ? 133U : prog_px) >> 4);
	if (tier > 8U) tier = 8U;

	HW_BANK = S6_UI_SRAM_BANK;
	hw_set_page(A000Address_SRAM);

	if (tier != cas_last_tier)
		cas_rebuild_spool_cache(mid, tier);

	if (!paused)
	{
		UINT8 dv = wav_viz_dv ? wav_viz_dv : 1U;
		cas_rot_div = (UINT8)(cas_rot_div + dv);
		while (cas_rot_div >= 6U) /* Locked 72 hardware VBlanks/rev = exact 50.0 RPM on both MID & WAV! */
		{
			cas_rot_div = (UINT8)(cas_rot_div - 6U);
			cas_rot_phase++;
			if (cas_rot_phase >= 12U) cas_rot_phase = 0U;
		}
	}

	/* SRAM Bank 30 `0xA000..0xA5FF` persists intact across frames! On 2/3 phase-hold frames,
	   only clear the 4-tile VFD box + stamp 7 VFD bars (~1,200 MC instead of 20,000 MC!) */
	if (cas_rot_phase != cas_cached_phase)
	{
		if (mid == 2U || cas_cached_phase == 0xFFU)
		{
			cas_copy6_pages_asm(0xA0U, 0xB2U);
		}
		else
		{
			UINT8 pr;
			for (pr = 1U; pr <= 4U; pr++)
			{
				UINT16 drow = (UINT16)(0xA000U + ((UINT16)pr << 8));
				UINT16 srow = (UINT16)(0xB200U + ((UINT16)pr << 8));
				memcpy((void *)(drow + 0x20U), (const void *)(srow + 0x20U), 48U);
				memcpy((void *)(drow + 0xB0U), (const void *)(srow + 0xB0U), 48U);
			}
		}
		cas_stamp_hub_frame16(mid, cas_rot_phase, tier);
		cas_cached_phase = cas_rot_phase;
	}
	cas_fill_vfd_bg16(mid);
	cas_stamp_vfd_flux16(mid, bars16, paused);

	HW_BANK = 0U;
	hw_set_page(A000Address_TF);
}

void wav_cas_invalidate_phase_b(void) __banked
{
	cas_cached_phase = 0xFFU;
}

#include <gb/cgb.h>
extern UINT8 cgb_mode;
static const UINT8 WAV_MUTED_PALS[252] = {
	0xE5U, 0x28U, 0xEAU, 0x51U, 0xF2U, 0x6EU, 0x58U, 0x73U, 0x90U, 0x62U, 0xC9U, 0x51U, 0xBDU, 0x7BU, 0xEAU, 0x55U,
	0x42U, 0x0CU, 0xFFU, 0x7FU, 0xEAU, 0x51U, 0xF2U, 0x6EU, 0xFFU, 0x7FU, 0x90U, 0x62U, 0xC9U, 0x51U, 0xFFU, 0x7FU,
	0xEAU, 0x55U, 0xBDU, 0x7BU, 0xFFU, 0x7FU, 0xBDU, 0x7BU, 0xEAU, 0x55U, 0x05U, 0x19U, 0x0AU, 0x32U, 0x12U, 0x4FU,
	0x78U, 0x67U, 0xB0U, 0x46U, 0x09U, 0x2EU, 0xDDU, 0x77U, 0x0AU, 0x32U, 0x42U, 0x0CU, 0xFFU, 0x7FU, 0x0AU, 0x32U,
	0x12U, 0x4FU, 0xFFU, 0x7FU, 0xB0U, 0x46U, 0x09U, 0x2EU, 0xFFU, 0x7FU, 0x0AU, 0x32U, 0xDDU, 0x77U, 0xFFU, 0x7FU,
	0xDDU, 0x77U, 0x0AU, 0x32U, 0xE9U, 0x14U, 0xD1U, 0x25U, 0xB9U, 0x3AU, 0x5CU, 0x5FU, 0x56U, 0x36U, 0x90U, 0x19U,
	0xBEU, 0x6FU, 0xD2U, 0x21U, 0x42U, 0x0CU, 0xFFU, 0x7FU, 0xD1U, 0x25U, 0xB9U, 0x3AU, 0xFFU, 0x7FU, 0x56U, 0x36U,
	0x90U, 0x19U, 0xFFU, 0x7FU, 0xD2U, 0x21U, 0xBEU, 0x6FU, 0xFFU, 0x7FU, 0xBEU, 0x6FU, 0xD2U, 0x21U, 0xA9U, 0x14U,
	0x51U, 0x29U, 0x18U, 0x3EU, 0x3CU, 0x63U, 0xF6U, 0x39U, 0x31U, 0x21U, 0xBEU, 0x73U, 0x52U, 0x29U, 0x42U, 0x0CU,
	0xFFU, 0x7FU, 0x51U, 0x29U, 0x18U, 0x3EU, 0xFFU, 0x7FU, 0xF6U, 0x39U, 0x31U, 0x21U, 0xFFU, 0x7FU, 0x52U, 0x29U,
	0xBEU, 0x73U, 0xFFU, 0x7FU, 0xBEU, 0x73U, 0x52U, 0x29U, 0xC7U, 0x28U, 0x8EU, 0x4DU, 0x75U, 0x6AU, 0x3AU, 0x73U,
	0x13U, 0x5AU, 0x4DU, 0x49U, 0xBDU, 0x7BU, 0x6EU, 0x4DU, 0x42U, 0x0CU, 0xFFU, 0x7FU, 0x8EU, 0x4DU, 0x75U, 0x6AU,
	0xFFU, 0x7FU, 0x13U, 0x5AU, 0x4DU, 0x49U, 0xFFU, 0x7FU, 0x6EU, 0x4DU, 0xBDU, 0x7BU, 0xFFU, 0x7FU, 0xBDU, 0x7BU,
	0x6EU, 0x4DU, 0x05U, 0x25U, 0x0AU, 0x46U, 0x12U, 0x67U, 0x78U, 0x6FU, 0x8FU, 0x56U, 0xC8U, 0x41U, 0xDDU, 0x7BU,
	0xE9U, 0x45U, 0x42U, 0x0CU, 0xFFU, 0x7FU, 0x0AU, 0x46U, 0x12U, 0x67U, 0xFFU, 0x7FU, 0x8FU, 0x56U, 0xC8U, 0x41U,
	0xFFU, 0x7FU, 0xE9U, 0x45U, 0xDDU, 0x7BU, 0xFFU, 0x7FU, 0xDDU, 0x7BU, 0xE9U, 0x45U,
};


void wav_viz_sync_pal24_b(void) __banked
{
	UINT8 is_dark = (UINT8)(cfg_theme == 1U);
	const UINT8 *mp;
	const UINT8 *sub;
	const UINT8 *obp;

	if (wav_viz_style == WAV_STYLE_CASSETTE)
	{
		wav_cas_fill_pal24_b(wav_pal24);
		return;
	}

	if (wav_viz_pal >= 6U) wav_viz_pal = 0U;
	mp = &WAV_MUTED_PALS[(UINT8)(wav_viz_pal * 42U)];

	if (wav_viz_style == WAV_STYLE_PIANO)
	{
		sub = mp + 12U;                         /* piano: ivory, vivid, ebony */
		obp = mp + (is_dark ? 30U : 36U);       /* piano dark / light OBP5 */
	}
	else
	{
		sub = mp + (is_dark ? 0U : 6U);         /* dark / light c1..c3 */
		obp = mp + (is_dark ? 18U : 24U);
	}

	/* BGP5: {body_bg, c1, c2, c3} */
	wav_pal24[0] = th_bgp0_8[0];
	wav_pal24[1] = th_bgp0_8[1];
	memcpy(&wav_pal24[2], sub, 6U);

	/* BGP6 ([WAV] top-left hollow badge): {body_bg, c1, accent_mid, accent_hi} */
	wav_pal24[8]  = th_bgp0_8[0];
	wav_pal24[9]  = th_bgp0_8[1];
	if (wav_viz_style == WAV_STYLE_PIANO)
	{
		/* On Piano mode, c3 is ebony; tint [WAV] badge with vivid (sub[2..3])! */
		wav_pal24[10] = th_bgp0_8[0];
		wav_pal24[11] = th_bgp0_8[1];
		wav_pal24[12] = sub[2]; wav_pal24[13] = sub[3];
		wav_pal24[14] = sub[2]; wav_pal24[15] = sub[3];
	}
	else
	{
		wav_pal24[10] = sub[0]; wav_pal24[11] = sub[1];
		wav_pal24[12] = sub[2]; wav_pal24[13] = sub[3];
		wav_pal24[14] = sub[4]; wav_pal24[15] = sub[5];
	}

	/* OBP5 (Play/Pause OAM[32] & Knob OAM[33]): {0x0000, hi, fill, outline} */
	wav_pal24[16] = 0x00U;
	wav_pal24[17] = 0x00U;
	memcpy(&wav_pal24[18], obp, 6U);
}

void wav_viz_apply_pal_vbl_b(void) __banked
{
	UINT8 i;
	wav_viz_sync_pal24_b();
	if (!cgb_mode) return;

	while (LY_REG >= 143U) {}
	while (LY_REG < 144U) {}
	__asm__("di");
	if (LY_REG >= 144U && LY_REG <= 151U)
	{
		BCPS_REG = (UINT8)(0x80U | (5U << 3));
		for (i = 0U; i < 16U; i++) BCPD_REG = wav_pal24[i];
		OCPS_REG = (UINT8)(0x80U | (5U << 3));
		for (i = 16U; i < 24U; i++) OCPD_REG = wav_pal24[i];
	}
	__asm__("ei");
}

