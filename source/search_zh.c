/* ============================================================================
   search_zh.c  -  EZ-Flash Junior v6.1 Long-Press A First-Letter Search (Bank 40)
   - Method 1 (Independent Filtered Search Results List):
     * Caches 14B uppercase Pinyin/ASCII initials for all entries in SRAM Bank 31
       (SRCH_CACHE_BASE 0xA000..0xB6BF) so live typing across 416 ROMs is instant!
     * Ranks exact prefix matches FIRST, followed by contiguous substring matches,
       storing all N matching real indices into SRCH_TEMP_MAP (0xBA40..0xBD7F).
     * Pressing START with >= 1 matches commits SRCH_TEMP_MAP -> SRCH_ACTIVE_MAP
       (0xB700..0xBA3F), sets s6_srch_active = 1, s6_srch_count = N, and switches
       the main list to an independent filtered results view!
   - Off-screen WRAM header slot blitting (s4_card_blit_slot) eliminates white
     blink when typing or backspacing letters!
   ========================================================================== */

#include <gb/gb.h>
#include <string.h>

#pragma bank 40

#include "ezgb_hw.h"
#include "main.h"
#include "ezcfg.h"
#include "ui_zh.h"
#include "s4_assets.h"
#include "zh_str.h"
#include "search_zh.h"

#include "pinyin_table.inc"

extern FM_FILE_FS *pFilename_buffer;
extern UINT16 game_folder_total;

#define SRCH_COLS      9U
#define SRCH_ROWS      4U
#define SRCH_MAX_LEN   6U
#define SRCH_INIT_MAX  13U  /* 1B len + 13B initials = 14B/entry * 416 = 5,824B */

static const char SRCH_GRID[37] = "ABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789";

static UINT8 srch_char_initial(UINT8 c1, UINT8 c2, UINT8 *consumed)
{
	if (c1 < 0x80U)
	{
		*consumed = 1U;
		if (c1 >= 'a' && c1 <= 'z') return (UINT8)(c1 - 0x20U);
		if ((c1 >= 'A' && c1 <= 'Z') || (c1 >= '0' && c1 <= '9')) return c1;
		return 0U;
	}
	if (c2 == 0U)
	{
		*consumed = 1U;
		return 0U;
	}
	*consumed = 2U;

	/* GBK fullwidth ASCII 0..9, A..Z, a..z */
	if (c1 == 0xA3U)
	{
		if (c2 >= 0xB0U && c2 <= 0xB9U) return (UINT8)('0' + (c2 - 0xB0U));
		if (c2 >= 0xC1U && c2 <= 0xDAU) return (UINT8)('A' + (c2 - 0xC1U));
		if (c2 >= 0xE1U && c2 <= 0xFAU) return (UINT8)('A' + (c2 - 0xE1U));
		return 0U;
	}

	/* Japanese Hiragana (0xA4A1..0xA4F3) & Katakana (0xA5A1..0xA5F6) -> Romaji initial! */
	if ((c1 == 0xA4U || c1 == 0xA5U) && c2 >= 0xA1U && c2 <= 0xF6U)
	{
		static const char KANA_ROMA[86] =
			"AAIIUUEEOOKGKGKGKGKGSZSZSZSZSZTDTDTTDTDTNNNNNHBPBPBPBPBPBMMMMMYYYYYYRRRRRWWWIEDNVKGK";
		return (UINT8)KANA_ROMA[(UINT8)(c2 - 0xA1U)];
	}

	if (c1 >= 0xB0U && c1 <= 0xF7U && c2 >= 0xA1U && c2 <= 0xFEU)
		return S6_PY_GB2312[(UINT16)(c1 - 0xB0U) * 94U + (UINT8)(c2 - 0xA1U)];

	return 0U;
}

static void srch_extract_rec14(const UINT8 *fn, UINT8 is_dir, UINT8 *rec14)
{
	UINT8 len = 0U, cut = 0xFFU, i, step, ch;

	if (!is_dir)
	{
		for (i = 0U; i < 248U && fn[i]; i++)
		{
			if (tags_hide && i >= 2U && fn[i - 1U] == ' ' && (fn[i] == '(' || fn[i] == '['))
			{
				cut = (UINT8)(i - 1U);
				break;
			}
			if (i >= 1U && fn[i] == '.') cut = i;
		}
	}

	i = 0U;
	while (i < 248U && fn[i] && (cut == 0xFFU || i < cut) && len < SRCH_INIT_MAX)
	{
		ch = srch_char_initial(fn[i], fn[(UINT8)(i + 1U)], &step);
		if (ch != 0U)
			rec14[(UINT8)(1U + len++)] = ch;
		i = (UINT8)(i + step);
	}
	rec14[0] = len;
}

/* Build SRAM Bank 31 initials cache once per directory scan */
static void srch_ensure_cache(void)
{
	UINT16 idx;
	UINT8 rec14[14];
	const FM_FILE_FS *e;

	if (s6_srch_cache_valid) return;

	hw_set_page(A000Address_SRAM);
	for (idx = 0U; idx < game_folder_total; idx++)
	{
		HW_BANK = (UINT8)(Folder_sram_bank + (UINT8)(idx >> 5));
		e = &pFilename_buffer[idx & 31U];
		srch_extract_rec14(e->filename, (UINT8)(e->fattrib == AM_DIR), rec14);

		HW_BANK = SRCH_SRAM_BANK;
		memcpy((UINT8 *)(SRCH_CACHE_BASE + idx * 14U), rec14, 14U);
	}
	s6_srch_cache_valid = 1U;
}

/* Evaluate query against cached initials in SRAM Bank 31:
   Writes all prefix matches FIRST, then contiguous substring matches into SRCH_TEMP_MAP! */
static UINT16 srch_eval_query(const UINT8 *q, UINT8 qlen)
{
	UINT16 idx, out_cnt = 0U;
	const UINT8 *rec;
	UINT16 *tmap = (UINT16 *)SRCH_TEMP_MAP;
	UINT8 ilen, k, m;

	if (qlen == 0U)
		return game_folder_total;

	hw_set_page(A000Address_SRAM);
	HW_BANK = SRCH_SRAM_BANK;

	/* Pass 1: Exact prefix matches (in sorted folder order) */
	rec = (const UINT8 *)SRCH_CACHE_BASE;
	for (idx = 0U; idx < game_folder_total; idx++, rec += 14U)
	{
		ilen = rec[0];
		if (ilen < qlen) continue;
		for (k = 0U; k < qlen; k++)
			if (rec[(UINT8)(1U + k)] != q[k]) break;
		if (k == qlen)
			tmap[out_cnt++] = idx;
	}

	/* Pass 2: Contiguous non-prefix substring matches (when qlen >= 3 or zero prefix hits) */
	if (qlen < 3U && out_cnt > 0U)
		return out_cnt;
	rec = (const UINT8 *)SRCH_CACHE_BASE;
	for (idx = 0U; idx < game_folder_total; idx++, rec += 14U)
	{
		ilen = rec[0];
		if (ilen <= qlen) continue;
		for (k = 0U; k < qlen; k++)
			if (rec[(UINT8)(1U + k)] != q[k]) break;
		if (k == qlen) continue;

		for (m = 1U; (UINT8)(m + qlen) <= ilen; m++)
		{
			for (k = 0U; k < qlen; k++)
				if (rec[(UINT8)(1U + m + k)] != q[k]) break;
			if (k == qlen)
			{
				tmap[out_cnt++] = idx;
				break;
			}
		}
	}

	return out_cnt;
}

static UINT8 srch_fmt_count(UINT16 cnt, UINT8 *dst)
{
	UINT8 p = 0U, st = 0U;
	if (cnt >= 10000U) { dst[p++] = (UINT8)('0' + (UINT8)(cnt / 10000U)); cnt %= 10000U; st = 1U; }
	if (st || cnt >= 1000U) { dst[p++] = (UINT8)('0' + (UINT8)(cnt / 1000U)); cnt %= 1000U; st = 1U; }
	if (st || cnt >= 100U)  { dst[p++] = (UINT8)('0' + (UINT8)(cnt / 100U));  cnt %= 100U;  st = 1U; }
	if (st || cnt >= 10U)   { dst[p++] = (UINT8)('0' + (UINT8)(cnt / 10U)); }
	dst[p++] = (UINT8)('0' + (UINT8)(cnt % 10U));
	dst[p++] = (UINT8)ZHS_SRCH_UNIT[0];
	dst[p++] = (UINT8)ZHS_SRCH_UNIT[1];
	dst[p]   = 0U;
	return (UINT8)((p - 2U) * 6U + 10U);
}

/* Pre-computed VBlank-atomic key highlight pill (10px wide x 12px tall, 1-frame!) */
typedef struct {
	UINT8 tc, y, keep, p0, p1;
} srch_rmw_op_t;

static UINT8 srch_prep_key_cell(UINT8 kidx, UINT8 sel, srch_rmw_op_t *ops, UINT8 n)
{
	UINT8 r = (UINT8)(kidx / SRCH_COLS);
	UINT8 c = (UINT8)(kidx % SRCH_COLS);
	UINT8 kx = (UINT8)(25U + (UINT8)(c * 13U));
	UINT8 ky = (UINT8)(44U + (UINT8)(r * 18U));
	UINT8 x0 = (UINT8)(kx - 2U);
	UINT8 w_px = 10U;
	UINT8 tc0 = (UINT8)(x0 >> 3);
	UINT8 tc1 = (UINT8)((x0 + w_px - 1U) >> 3);
	UINT8 ncols = (UINT8)(tc1 - tc0 + 1U);
	UINT8 base_x = (UINT8)(tc0 << 3);
	UINT32 box_w = (0xFFFFFFFFUL << (UINT8)(32U - w_px)) >> (x0 & 7U);
	const UINT8 *g = &S4_ASC10[(UINT16)((UINT8)SRCH_GRID[kidx] - 0x20U) * 10U];
	UINT8 ry, col_i, bm, im;
	UINT32 txt_w, ink_w;

	for (ry = 0U; ry < 12U; ry++)
	{
		txt_w = 0UL;
		if (ry >= 1U && ry <= 10U)
		{
			UINT8 gb = g[(UINT8)(ry - 1U)];
			if (gb)
				txt_w = ((UINT32)gb << 24) >> (UINT8)(kx - base_x);
		}
		ink_w = sel ? (box_w & (~txt_w)) : (box_w & txt_w);
		for (col_i = 0U; col_i < ncols; col_i++)
		{
			UINT8 sh = (UINT8)(24U - (col_i << 3));
			bm = (UINT8)(box_w >> sh);
			im = (UINT8)(ink_w >> sh);
			ops[n].tc   = (UINT8)(tc0 + col_i);
			ops[n].y    = (UINT8)(ky - 1U + ry);
			ops[n].keep = (UINT8)(~bm);
			ops[n].p0   = cgb_mode ? bm : im;
			ops[n].p1   = im;
			n++;
		}
	}
	return n;
}

extern UINT8 s4_page_buf[1808];
extern UINT8 zh_gbuf[24];
extern UINT8 zh_punct_in(UINT8 c1, UINT8 c2);

static void srch_raw16_paint_mask(UINT8 *dst384, UINT8 ry, UINT8 col16, UINT8 mask, UINT8 color)
{
	UINT8 *p;
	if (!mask || col16 >= 16U) return;
	p = &dst384[(UINT16)ry * 32U + (UINT8)(col16 << 1)];
	if (color & 1U) p[0] |= mask; else p[0] &= (UINT8)(~mask);
	if (color & 2U) p[1] |= mask; else p[1] &= (UINT8)(~mask);
}

static void srch_raw16_or_glyph10(UINT8 *dst384, UINT8 x, UINT8 bpr, const UINT8 *g, UINT8 color)
{
	UINT8 x_rel = (UINT8)(x - 16U);
	UINT8 col   = (UINT8)(x_rel >> 3);
	UINT8 sh    = (UINT8)(x_rel & 7U);
	UINT8 inv   = (UINT8)(8U - sh);
	UINT8 r, b0, b1;

	for (r = 0U; r < 10U; r++)
	{
		b0 = (bpr == 1U) ? g[r] : g[(UINT8)(r << 1)];
		b1 = (bpr == 1U) ? 0U   : g[(UINT8)((r << 1) + 1U)];
		if (!(b0 | b1)) continue;
		if (sh == 0U)
		{
			srch_raw16_paint_mask(dst384, (UINT8)(1U + r), col, b0, color);
			if (b1) srch_raw16_paint_mask(dst384, (UINT8)(1U + r), (UINT8)(col + 1U), b1, color);
		}
		else
		{
			srch_raw16_paint_mask(dst384, (UINT8)(1U + r), col, (UINT8)(b0 >> sh), color);
			srch_raw16_paint_mask(dst384, (UINT8)(1U + r), (UINT8)(col + 1U), (UINT8)((UINT8)(b0 << inv) | (UINT8)(b1 >> sh)), color);
			if (b1) srch_raw16_paint_mask(dst384, (UINT8)(1U + r), (UINT8)(col + 2U), (UINT8)(b1 << inv), color);
		}
	}
}

static void srch_raw16_text10(UINT8 *dst384, UINT8 x, const UINT8 *s, UINT8 color, UINT8 x_limit)
{
	UINT8 c1, c2, pa;
	while (*s)
	{
		c1 = *s++;
		if (c1 < 0x80U)
		{
			if ((UINT8)(x + 6U) > x_limit) break;
			if (c1 >= 0x20U && c1 <= 0x7EU)
				srch_raw16_or_glyph10(dst384, x, 1U, &S4_ASC10[(UINT16)(c1 - 0x20U) * 10U], color);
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
				srch_raw16_or_glyph10(dst384, x, 1U, &S4_ASC10[(UINT16)(pa - 0x20U) * 10U], color);
			x = (UINT8)(x + 6U);
			continue;
		}
		if ((UINT8)(x + 10U) > x_limit) break;
		if (zh_fetch10(c1, c2, zh_gbuf))
			srch_raw16_or_glyph10(dst384, x, 2U, zh_gbuf, color);
		x = (UINT8)(x + 10U);
	}
}

/* Compose entire 12-scanline x 16-tile header (prefix + query + underline + gray count + card borders) off-screen! */
static void srch_stage_header_raw16(UINT8 *dst384, const UINT8 *q, UINT8 qlen, UINT16 match_cnt)
{
	UINT8 wb[16], qdisp[10], cdisp[10];
	UINT8 ry, c, cw, i;
	UINT8 wp0 = cgb_mode ? 0xFFU : 0x00U;

	for (ry = 0U; ry < 12U; ry++)
	{
		UINT8 *row = &dst384[(UINT16)ry * 32U];
		for (c = 0U; c < 16U; c++)
		{
			row[(UINT8)(c << 1)]       = wp0;
			row[(UINT8)((c << 1) + 1)] = 0x00U;
		}
		/* Exact x=16 left border and x=143 right border (Color 3) */
		row[0]  |= 0x80U; row[1]  |= 0x80U;
		row[30] |= 0x01U; row[31] |= 0x01U;
	}

	/* Exact underline s4_hline(60, 102, 35, 2) -> ry=11, x_rel = 44..86 (cols 5..10) */
	srch_raw16_paint_mask(dst384, 11U, 5U,  0x0FU, 2U);
	for (c = 6U; c <= 9U; c++)
		srch_raw16_paint_mask(dst384, 11U, c, 0xFFU, 2U);
	srch_raw16_paint_mask(dst384, 11U, 10U, 0xFEU, 2U);

	for (i = 0U; ZHS_SRCH_PREFIX[i]; i++) wb[i] = (UINT8)ZHS_SRCH_PREFIX[i];
	wb[i] = 0U;
	srch_raw16_text10(dst384, 21U, wb, 3U, 62U);

	for (i = 0U; i < qlen; i++) qdisp[i] = q[i];
	qdisp[qlen] = '_';
	qdisp[(UINT8)(qlen + 1U)] = 0U;
	srch_raw16_text10(dst384, 62U, qdisp, 3U, 105U);

	cw = srch_fmt_count(match_cnt, cdisp);
	srch_raw16_text10(dst384, (UINT8)(138U - cw), cdisp, 2U, 140U);
}

/* Zero-blink single-VBlank off-screen WRAM header refresh on letter type / backspace */
static void srch_refresh_header(const UINT8 *q, UINT8 qlen, UINT16 match_cnt)
{
	srch_stage_header_raw16(s4_page_buf, q, qlen, match_cnt);
	wait_vbl_done();
	s6_blast_raw16_12(s4_page_buf, 24U);
	s4_update_bottom_count(match_cnt, game_folder_total);
}

UINT8 search_zh_open(void) __banked
{
	UINT8 query[SRCH_MAX_LEN + 1U];
	UINT8 qlen = 0U;
	UINT8 ksel = 0U, prev_k;
	UINT16 match_cnt;
	UINT8 r, c, ry, keys;
	UINT8 ch_buf[2];
	UINT8 *slot1;

	srch_ensure_cache();

	query[0] = 0U;
	match_cnt = game_folder_total;

	s4_wide_begin(5U);
	/* Mark Slot 0 as pre-rendered 2bpp raw16 header stored at s4_page_buf[1088..1471]! */
	s4_wide_colors(0U, 3U, 0xFEU);
	srch_stage_header_raw16(&s4_page_buf[1088], query, 0U, match_cnt);

	ch_buf[1] = 0U;
	for (r = 0U; r < SRCH_ROWS; r++)
	{
		for (c = 0U; c < SRCH_COLS; c++)
		{
			ch_buf[0] = (UINT8)SRCH_GRID[(UINT8)(r * SRCH_COLS + c)];
			s4_wide_text10((UINT8)(1U + r), (UINT8)(25U + (UINT8)(c * 13U)), ch_buf, 140U);
		}
	}

	/* Pre-invert initial key 0 ('A', x=23..32, y=43..54) directly inside Slot 1 off-screen! */
	slot1 = &s4_page_buf[216];
	for (ry = 0U; ry < 12U; ry++)
	{
		slot1[(UINT8)(ry * 18U + 1U)] ^= 0x01U;
		slot1[(UINT8)(ry * 18U + 2U)] ^= 0xFFU;
		slot1[(UINT8)(ry * 18U + 3U)] ^= 0x80U;
	}

	s6_card_ys[0] = 24U;
	s6_card_ys[1] = 43U;
	s6_card_ys[2] = 61U;
	s6_card_ys[3] = 79U;
	s6_card_ys[4] = 97U;
	s6_overlay_card_ex(21U, 117U, 38U, 5U, 0U, 0U, S4_BAR_SEARCH, match_cnt, game_folder_total);

	pad_take();

	while (1)
	{
		wait_vbl_done();
		keys = pad_menu();
		if (!keys) continue;

		if (keys & (J_LEFT | J_RIGHT | J_UP | J_DOWN))
		{
			prev_k = ksel;
			r = (UINT8)(ksel / SRCH_COLS);
			c = (UINT8)(ksel % SRCH_COLS);
			if (keys & J_LEFT)       c = c ? (UINT8)(c - 1U) : (UINT8)(SRCH_COLS - 1U);
			else if (keys & J_RIGHT) c = (c + 1U < SRCH_COLS) ? (UINT8)(c + 1U) : 0U;
			else if (keys & J_UP)    r = r ? (UINT8)(r - 1U) : (UINT8)(SRCH_ROWS - 1U);
			else                     r = (r + 1U < SRCH_ROWS) ? (UINT8)(r + 1U) : 0U;
			ksel = (UINT8)(r * SRCH_COLS + c);
			if (ksel != prev_k)
			{
				extern UINT8 s4_page_buf[1808];
				srch_rmw_op_t *ops = (srch_rmw_op_t *)s4_page_buf;
				UINT8 nop = 0U;
				nop = srch_prep_key_cell(prev_k, 0U, ops, nop);
				nop = srch_prep_key_cell(ksel,   1U, ops, nop);
				s6_apply_rmw_batch_b((const UINT8 *)ops, nop);
			}
		}
		else if (keys & J_A)
		{
			if (qlen < SRCH_MAX_LEN)
			{
				query[qlen++] = (UINT8)SRCH_GRID[ksel];
				query[qlen] = 0U;
				match_cnt = srch_eval_query(query, qlen);
				srch_refresh_header(query, qlen, match_cnt);
			}
		}
		else if (keys & J_B)
		{
			if (qlen > 0U)
			{
				qlen--;
				query[qlen] = 0U;
				match_cnt = srch_eval_query(query, qlen);
				srch_refresh_header(query, qlen, match_cnt);
			}
			else
			{
				return 0U;
			}
		}
		else if (keys & J_START)
		{
			if (qlen == 0U)
				return 0U;
			if (match_cnt > 0U)
			{
				hw_set_page(A000Address_SRAM);
				HW_BANK = SRCH_SRAM_BANK;
				memcpy((void *)SRCH_ACTIVE_MAP, (const void *)SRCH_TEMP_MAP, (UINT16)(match_cnt << 1));
				s6_srch_count  = match_cnt;
				s6_srch_active = 1U;
				return 1U;
			}
		}
		else if (keys & J_SELECT)
		{
			return 0U;
		}
	}
}
