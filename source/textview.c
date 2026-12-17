/* ============================================================================
   textview.c  -  EZ-Flash Junior v9.1 Pro High-Speed 10-Line E-Book Reader
   - Auto-detects UTF-8 (with/without BOM), UTF-16LE, and GBK/CP936 seamlessly
   - SRAM Bank 14 (S6_SCR_CACHE_BANK) Zero-Thrash Architecture:
     * 0xA000..0xA7FF (2,048 B): 4-Sector (2 KB) LRU Text Data Cache (SD_buffer never clobbered!)
     * 0xA800..0xAFFF (2,048 B): 512-Line Exact File-Offset Sliding History Window (O(1) UP & LEFT!)
     * 0xB000..0xB7CF (2,000 B): 10 x 200B Rasterized 1bpp Line Pixel Buffers (Lines 0..9)
     * 0xB800..0xB8C7 (  200 B): Cached Bottom Bar Pixel Buffer
   - Batched per-line cp_u2o_str + zero-bank-switch Unicode fast width scanner for unvisited
     pre-bookmark backward jumps + dirty-checked bottom bar + Game-List tight input polling!
   ========================================================================== */

#include <gb/gb.h>
#include <gb/drawing.h>
#include <string.h>

#include "ezgb_hw.h"
#include "main.h"
#include "ff.h"
#include "UI.h"
#include "Bank_fun.h"
#include "list12.h"
#include "font12.h"
#include "textview.h"
#include "ezcfg.h"

#ifdef LANG_ZH
#include "ui_zh.h"
#include "zh_str.h"
#include "s4_assets.h"
#pragma bank 42
#else
#include "modbank3.h"
#endif

extern UINT8 SD_buffer[0x200];
extern FIL gfil;
extern TCHAR currentpath[];
extern TCHAR currentpath_temp[];

static UINT8 up(UINT8 c)
{
	if ((c >= 'a') && (c <= 'z')) return (UINT8)(c - 0x20U);
	return c;
}

static UINT8 is_text(const char *nm)
{
	UINT8 n = (UINT8)strlen(nm);
	const char *e;

	if (n < 4U) return 0U;
	e = nm + n - 3U;
	if ((e[0] == '.') && (up((UINT8)e[1]) == 'M') && (up((UINT8)e[2]) == 'D')) return 1U;
	if (n < 5U) return 0U;
	e--;
	if (e[0] != '.') return 0U;
	if ((up((UINT8)e[1]) == 'T') && (up((UINT8)e[2]) == 'X') && (up((UINT8)e[3]) == 'T')) return 1U;
	if ((up((UINT8)e[1]) == 'I') && (up((UINT8)e[2]) == 'N') && (up((UINT8)e[3]) == 'I')) return 1U;
	if ((up((UINT8)e[1]) == 'C') && (up((UINT8)e[2]) == 'F') && (up((UINT8)e[3]) == 'G')) return 1U;
	return 0U;
}

#ifdef LANG_ZH

extern UINT8 cp_u2o_str(const WCHAR *wsrc, UINT8 *dst);
extern UINT8 zh_punct_in(UINT8 c1, UINT8 c2);
extern FRESULT f_mkdir_bank(const TCHAR *path);
extern UINT8 s4_page_buf[1808];
extern UINT8 zh_gbuf[24];

#define TV_LINES        10U
#define TV_LINE_W       150U     /* x=6..155 -> 15 full 10px CJK chars per line */
#define TV_NO_BMK       0xFFFFFFFFUL
#define TV_SEC_SLOTS    4U       /* 4 x 512B = 2,048B in SRAM Bank 14 0xA000..0xA7FF */
#define TV_HIST_CAP     512U     /* 512 x 4B = 2,048B in SRAM Bank 14 0xA800..0xAFFF */
#define TV_HIST_SHIFT   128U     /* Slide window by 128 lines when 512-entry cap reached */

#define TV_SRAM_SEC_BASE   0xA000U
#define TV_SRAM_HIST_PTR   ((UINT32 *)0xA800U)
#define TV_SRAM_LINES_BASE 0xB000U
#define TV_SRAM_BAR_BASE   0xB800U

/* Keep static WRAM <= 19 bytes (identical footprint to v9.1, preserving full SM83 stack headroom!)
   All larger state lives in `TvCtx` on `text_view()`'s stack frame + SRAM Bank 14! */
typedef struct {
	UINT32 sec_tags[TV_SEC_SLOTS];
	UINT8  sec_age[TV_SEC_SLOTS];
	UINT8  sec_tick;
	UINT16 hist_cnt;
	UINT16 cur_idx;
	UINT8  last_pct;
	UINT8  last_bmk;
	UINT8  line_gbk[60];
	UINT8  raw_win[104];
	WCHAR  w_batch[28];
	UINT8  u_adv[28];
	UINT8  gbk_batch[58];
} TvCtx;

static UINT32 tv_fsize;
static UINT32 tv_start_off;
static UINT32 tv_bmk_off;
static UINT8  tv_is_utf8;
static TvCtx *tv_ctx;

#define tv_bar200    (&SD_buffer[0])
#define tv_line9_buf (&SD_buffer[200])

static const UINT8 tv_mask_st[18] = {
	0x00,0x00, 0x00,0x00, 0x0E,0xE0, 0x08,0x40, 0x0E,0x40, 0x02,0x40, 0x0E,0x40, 0x00,0x00, 0x00,0x00
};
static const UINT8 tv_mask_lr[18] = {
	0x00,0x00, 0x00,0x00, 0x02,0x80, 0x06,0xC0, 0x0E,0xE0, 0x06,0xC0, 0x02,0x80, 0x00,0x00, 0x00,0x00
};

static void tv_put_spr1(UINT8 slot, UINT8 x, UINT8 y, UINT8 tile0, UINT8 obp_id)
{
	UINT8 prop = cgb_mode ? (UINT8)(S_BANK | (obp_id & 7U)) : 0U;
	shadow_OAM[slot].y    = (UINT8)(y + 16U);
	shadow_OAM[slot].x    = (UINT8)(x + 8U);
	shadow_OAM[slot].tile = tile0;
	shadow_OAM[slot].prop = prop;
}

static void tv_put_spr2(UINT8 slot, UINT8 x, UINT8 y, UINT8 tile0, UINT8 obp_id)
{
	UINT8 prop = cgb_mode ? (UINT8)(S_BANK | (obp_id & 7U)) : 0U;
	shadow_OAM[slot].y    = (UINT8)(y + 16U);
	shadow_OAM[slot].x    = (UINT8)(x + 8U);
	shadow_OAM[slot].tile = tile0;
	shadow_OAM[slot].prop = prop;

	shadow_OAM[(UINT8)(slot + 1U)].y    = (UINT8)(y + 16U);
	shadow_OAM[(UINT8)(slot + 1U)].x    = (UINT8)(x + 16U);
	shadow_OAM[(UINT8)(slot + 1U)].tile = (UINT8)(tile0 + 2U);
	shadow_OAM[(UINT8)(slot + 1U)].prop = prop;
}

static void tv_sram_put(UINT16 addr, const char *src, UINT8 maxn)
{
	char *d = (char *)addr;
	HW_BANK = FAV_sram_bank;
	hw_set_page(A000Address_SRAM);
	strncpy(d, src, maxn);
	d[maxn] = 0;
	HW_BANK = 0U;
	hw_set_page(A000Address_TF);
}

static void tv_sram_get(UINT16 addr, char *dst)
{
	const char *s = (const char *)addr;
	HW_BANK = FAV_sram_bank;
	hw_set_page(A000Address_SRAM);
	strcpy(dst, s);
	HW_BANK = 0U;
	hw_set_page(A000Address_TF);
}

/* ============================================================================
   4-Sector (2 KB) LRU Text Cache in SRAM Bank 14 (0xA000..0xA7FF)
   - Never invalidated by UI/line staging!
   - Burst-copies `want` bytes starting at `pos` directly into WRAM `dst`!
   ========================================================================== */
static void tv_sec_cache_reset(void)
{
	UINT8 i;
	for (i = 0U; i < TV_SEC_SLOTS; i++)
	{
		tv_ctx->sec_tags[i] = 0xFFFFFFFFUL;
		tv_ctx->sec_age[i]  = 0U;
	}
	tv_ctx->sec_tick = 0U;
}

static UINT8 tv_ensure_sector(UINT32 sec)
{
	UINT8 i, victim = 0U, best_diff = 0U;
	UINT16 got;
	TvCtx *c = tv_ctx;

	for (i = 0U; i < TV_SEC_SLOTS; i++)
	{
		if (c->sec_tags[i] == sec)
		{
			c->sec_age[i] = ++c->sec_tick;
			return i;
		}
	}

	for (i = 0U; i < TV_SEC_SLOTS; i++)
	{
		if (c->sec_tags[i] == 0xFFFFFFFFUL)
		{
			victim = i;
			break;
		}
		{
			UINT8 diff = (UINT8)(c->sec_tick - c->sec_age[i]);
			if (diff >= best_diff)
			{
				best_diff = diff;
				victim = i;
			}
		}
	}

	hw_set_page(A000Address_TF);
	f_lseek_bank(&gfil, sec);
	memset(SD_buffer, 0, 0x200U);
	f_read_bank(&gfil, SD_buffer, 0x200U, &got);

	HW_BANK = S6_SCR_CACHE_BANK;
	hw_set_page(A000Address_SRAM);
	memcpy((void *)(TV_SRAM_SEC_BASE + ((UINT16)victim << 9)), SD_buffer, 0x200U);
	HW_BANK = 0U;
	hw_set_page(A000Address_TF);

	c->sec_tags[victim] = sec;
	c->sec_age[victim]  = ++c->sec_tick;
	return victim;
}

/* Fast burst fetch of up to `max_len` bytes at `pos` into WRAM `dst` (handles sector seam!) */
static UINT8 tv_fetch_burst(UINT32 pos, UINT8 *dst, UINT8 max_len)
{
	UINT32 rem_file, sec;
	UINT16 off, chunk1;
	UINT8 slot, total;

	if (pos >= tv_fsize) return 0U;
	rem_file = tv_fsize - pos;
	total = (rem_file < (UINT32)max_len) ? (UINT8)rem_file : max_len;

	sec  = pos & 0xFFFFFE00UL;
	off  = (UINT16)pos & 0x1FFU;
	slot = tv_ensure_sector(sec);

	chunk1 = (UINT16)(0x200U - off);
	if (chunk1 >= (UINT16)total)
	{
		HW_BANK = S6_SCR_CACHE_BANK;
		hw_set_page(A000Address_SRAM);
		memcpy(dst, (const void *)(TV_SRAM_SEC_BASE + ((UINT16)slot << 9) + off), total);
		HW_BANK = 0U;
		hw_set_page(A000Address_TF);
		return total;
	}

	HW_BANK = S6_SCR_CACHE_BANK;
	hw_set_page(A000Address_SRAM);
	memcpy(dst, (const void *)(TV_SRAM_SEC_BASE + ((UINT16)slot << 9) + off), (UINT8)chunk1);
	HW_BANK = 0U;
	hw_set_page(A000Address_TF);

	slot = tv_ensure_sector(sec + 0x200UL);
	HW_BANK = S6_SCR_CACHE_BANK;
	hw_set_page(A000Address_SRAM);
	memcpy(dst + (UINT8)chunk1, (const void *)(TV_SRAM_SEC_BASE + ((UINT16)slot << 9)), (UINT8)(total - (UINT8)chunk1));
	HW_BANK = 0U;
	hw_set_page(A000Address_TF);
	return total;
}

/* ============================================================================
   512-Line Exact File-Offset Sliding History Window in SRAM Bank 14 (0xA800..0xAFFF)
   ========================================================================== */
static UINT32 tv_hist_at(UINT16 idx)
{
	UINT32 v;
	HW_BANK = S6_SCR_CACHE_BANK;
	hw_set_page(A000Address_SRAM);
	v = TV_SRAM_HIST_PTR[idx];
	HW_BANK = 0U;
	hw_set_page(A000Address_TF);
	return v;
}

static void tv_hist_put(UINT16 idx, UINT32 v)
{
	HW_BANK = S6_SCR_CACHE_BANK;
	hw_set_page(A000Address_SRAM);
	TV_SRAM_HIST_PTR[idx] = v;
	HW_BANK = 0U;
	hw_set_page(A000Address_TF);
}

static void tv_hist_init(UINT32 start_val)
{
	tv_ctx->cur_idx  = 0U;
	tv_ctx->hist_cnt = 1U;
	tv_hist_put(0U, start_val);
}

/* Record that line `idx` (`idx <= hist_cnt`) starts at `off`, sliding window cleanly if full */
static UINT16 tv_hist_record_next(UINT16 base_idx, UINT32 off)
{
	TvCtx *c = tv_ctx;
	UINT16 nxt = (UINT16)(base_idx + 1U);

	if (nxt < c->hist_cnt)
	{
		if (tv_hist_at(nxt) != off)
		{
			tv_hist_put(nxt, off);
			c->hist_cnt = (UINT16)(nxt + 1U);
		}
		return nxt;
	}

	if (nxt >= TV_HIST_CAP)
	{
		HW_BANK = S6_SCR_CACHE_BANK;
		hw_set_page(A000Address_SRAM);
		memmove((void *)0xA800U, (const void *)(0xA800U + (TV_HIST_SHIFT * 4U)), (TV_HIST_CAP - TV_HIST_SHIFT) * 4U);
		HW_BANK = 0U;
		hw_set_page(A000Address_TF);

		c->hist_cnt = (UINT16)(TV_HIST_CAP - TV_HIST_SHIFT);
		if (c->cur_idx >= TV_HIST_SHIFT) c->cur_idx = (UINT16)(c->cur_idx - TV_HIST_SHIFT);
		else c->cur_idx = 0U;
		nxt = c->hist_cnt;
	}

	tv_hist_put(nxt, off);
	c->hist_cnt = (UINT16)(nxt + 1U);
	return nxt;
}

/* Exact Unicode character pixel width matching `cp_u2o_str` + `zh_punct_in` WITHOUT any ROM bank switch! */
static UINT8 tv_uni_px_width(WCHAR u)
{
	if (u < 0x80U) return 6U;
	if (u >= 0xFF01U && u <= 0xFF5EU) return 6U; /* Fullwidth ASCII -> GBK 0xA3A1..0xA3FE */
	if (u == 0xFFE5U || u == 0x3000U || u == 0x2015U || u == 0x2225U) return 6U; /* ￥, 　, ―, ∥ */
	return 10U;
}

/* Zero-bank-switch fast line-end scanner (used ONLY when backing up past a mid-book bookmark!) */
static UINT32 tv_scan_line_end_fast(UINT32 pos)
{
	UINT8 *buf = tv_ctx->raw_win;
	UINT8 n = tv_fetch_burst(pos, buf, 96U);
	UINT8 i = 0U, px = 0U, out_b = 0U, cw;

	if (n == 0U) return pos;

	while (i < n)
	{
		if (tv_is_utf8 == 2U)
		{
			WCHAR u;
			UINT8 adv = 2U;
			if ((UINT8)(i + 1U) >= n) break;
			u = (WCHAR)buf[i] | ((WCHAR)buf[(UINT8)(i + 1U)] << 8);
			if (u == (WCHAR)'\r')
			{
				i = (UINT8)(i + 2U);
				if ((UINT8)(i + 1U) < n && buf[i] == '\n' && buf[(UINT8)(i + 1U)] == 0U) i = (UINT8)(i + 2U);
				break;
			}
			if (u == (WCHAR)'\n') { i = (UINT8)(i + 2U); break; }
			if (u < 0x20U && u != (WCHAR)'\t') { i = (UINT8)(i + 2U); continue; }
			if (u >= 0xD800U && u <= 0xDBFFU) adv = 4U;
			cw = tv_uni_px_width(u);
			if ((UINT8)(px + cw) > TV_LINE_W) break;
			px = (UINT8)(px + cw);
			out_b = (UINT8)(out_b + ((u < 0x80U) ? 1U : 2U));
			i = (UINT8)(i + adv);
			if (out_b >= 58U) break;
			continue;
		}

		{
			UINT8 b0 = buf[i];
			if (b0 == '\r')
			{
				i++;
				if (i < n && buf[i] == '\n') i++;
				break;
			}
			if (b0 == '\n') { i++; break; }
			if (b0 == '\t') b0 = ' ';
			if (b0 < 0x80U)
			{
				if (b0 < 0x20U) { i++; continue; }
				if ((UINT8)(px + 6U) > TV_LINE_W) break;
				px = (UINT8)(px + 6U);
				out_b++;
				i++;
				if (out_b >= 58U) break;
				continue;
			}
			if (tv_is_utf8)
			{
				WCHAR u = 0x25A1U;
				UINT8 adv = 1U;
				if ((b0 & 0xE0U) == 0xC0U && (UINT8)(i + 1U) < n)
				{
					u = (WCHAR)(((WCHAR)(b0 & 0x1FU) << 6) | (WCHAR)(buf[(UINT8)(i + 1U)] & 0x3FU));
					adv = 2U;
				}
				else if ((b0 & 0xF0U) == 0xE0U && (UINT8)(i + 2U) < n)
				{
					u = (WCHAR)(((WCHAR)(b0 & 0x0FU) << 12) | ((WCHAR)(buf[(UINT8)(i + 1U)] & 0x3FU) << 6) | (WCHAR)(buf[(UINT8)(i + 2U)] & 0x3FU));
					adv = 3U;
				}
				else if ((b0 & 0xF8U) == 0xF0U && (UINT8)(i + 3U) < n)
				{
					adv = 4U;
				}
				else if ((UINT8)(i + 3U) >= n && (pos + (UINT32)n) < tv_fsize)
				{
					n = tv_fetch_burst(pos + (UINT32)i, buf, 96U);
					pos += (UINT32)i;
					i = 0U;
					continue;
				}
				cw = tv_uni_px_width(u);
				if ((UINT8)(px + cw) > TV_LINE_W) break;
				px = (UINT8)(px + cw);
				out_b = (UINT8)(out_b + 2U);
				i = (UINT8)(i + adv);
			}
			else
			{
				UINT8 b1;
				if ((UINT8)(i + 1U) >= n)
				{
					if ((pos + (UINT32)n) < tv_fsize)
					{
						n = tv_fetch_burst(pos + (UINT32)i, buf, 96U);
						pos += (UINT32)i;
						i = 0U;
						continue;
					}
					i++;
					break;
				}
				b1 = buf[(UINT8)(i + 1U)];
				cw = (zh_punct_in(b0, b1) != 0U) ? 6U : 10U;
				if ((UINT8)(px + cw) > TV_LINE_W) break;
				px = (UINT8)(px + cw);
				out_b = (UINT8)(out_b + 2U);
				i = (UINT8)(i + 2U);
			}
			if (out_b >= 58U) break;
		}
	}
	return pos + (UINT32)i;
}

/* Backfill up to 64 exact line offsets before `cur_off` into `hist[]` with ZERO `cp_u2o_str` calls!
   Triggered ONLY if `cur_idx < need_back` (e.g. jumping backward from a mid-book bookmark). */
static void tv_backfill_before_cur(UINT8 need_back)
{
	TvCtx *c = tv_ctx;
	UINT32 cur_off, scan_start, p;
	UINT32 tmp_ring[64];
	UINT8  r_head = 0U, r_cnt = 0U, k, shift_n;

	while (c->cur_idx < (UINT16)need_back)
	{
		cur_off = tv_hist_at(0U);
		if (cur_off <= tv_start_off) break;

		/* Step back up to 2,048 bytes and align cleanly to the nearest preceding newline (or UTF-8 char boundary) */
		scan_start = (cur_off > (tv_start_off + 2048UL)) ? (cur_off - 2048UL) : tv_start_off;
		if (scan_start > tv_start_off)
		{
			/* Search backward from cur_off-1 for '\n' so we break lines identically from paragraph start! */
			UINT32 probe = cur_off - 1UL;
			UINT8 found_nl = 0U;
			/* Skip immediate trailing '\n' / '\r\n' of the line right above cur_off so we find the paragraph's start! */
			{
				UINT8 b_last;
				tv_fetch_burst(probe, &b_last, 1U);
				if (b_last == 0x0AU)
				{
					if (probe > tv_start_off)
					{
						probe--;
						tv_fetch_burst(probe, &b_last, 1U);
						if (b_last == 0x0DU && probe > tv_start_off) probe--;
					}
				}
				else if (b_last == 0x0DU && probe > tv_start_off)
				{
					probe--;
				}
			}

			/* Scan backward in 96-byte SRAM-cached chunks up to 2,048B to find paragraph start '\n' */
			while (probe > scan_start)
			{
				UINT32 blk_len = probe - scan_start;
				UINT8  chunk   = (blk_len > 96UL) ? 96U : (UINT8)blk_len;
				UINT32 blk_pos = probe - (UINT32)chunk + 1UL;
				UINT8  got     = tv_fetch_burst(blk_pos, c->raw_win, chunk);
				UINT8  idx     = got;
				while (idx > 0U)
				{
					UINT8 ch;
					idx--;
					ch = c->raw_win[idx];
					if (ch == 0x0AU || ch == 0x0DU)
					{
						scan_start = blk_pos + (UINT32)idx + 1UL;
						if (ch == 0x0DU && scan_start < cur_off)
						{
							UINT8 nx;
							if (tv_fetch_burst(scan_start, &nx, 1U) && nx == 0x0AU) scan_start++;
						}
						found_nl = 1U;
						break;
					}
				}
				if (found_nl || blk_pos <= scan_start) break;
				probe = blk_pos - 1UL;
			}

			if (!found_nl && scan_start > tv_start_off)
			{
				/* >2,048B unbroken paragraph: align cleanly to UTF-8 / GBK lead byte */
				UINT8 got = tv_fetch_burst(scan_start, c->raw_win, 8U);
				UINT8 s = 0U;
				if (tv_is_utf8 == 1U)
				{
					while (s < got && (c->raw_win[s] & 0xC0U) == 0x80U) s++;
				}
				else if (tv_is_utf8 == 2U)
				{
					if ((scan_start - tv_start_off) & 1UL) s = 1U;
				}
				scan_start += (UINT32)s;
			}
		}

		r_head = 0U;
		r_cnt  = 0U;
		p = scan_start;
		while (p < cur_off)
		{
			UINT32 nxt = tv_scan_line_end_fast(p);
			if (nxt <= p) break;
			tmp_ring[r_head] = p;
			r_head = (UINT8)((r_head + 1U) & 63U);
			if (r_cnt < 64U) r_cnt++;
			if (nxt >= cur_off) break;
			p = nxt;
		}

		if (r_cnt == 0U) break;

		shift_n = r_cnt;
		if ((UINT16)(c->hist_cnt + shift_n) > TV_HIST_CAP)
			c->hist_cnt = (UINT16)(TV_HIST_CAP - shift_n);

		HW_BANK = S6_SCR_CACHE_BANK;
		hw_set_page(A000Address_SRAM);
		memmove((void *)(0xA800U + ((UINT16)shift_n * 4U)), (const void *)0xA800U, c->hist_cnt * 4U);
		{
			UINT8 start_r = (r_cnt < 64U) ? 0U : r_head;
			for (k = 0U; k < shift_n; k++)
				TV_SRAM_HIST_PTR[k] = tmp_ring[(UINT8)((start_r + k) & 63U)];
		}
		HW_BANK = 0U;
		hw_set_page(A000Address_TF);

		c->hist_cnt = (UINT16)(c->hist_cnt + shift_n);
		c->cur_idx  = (UINT16)(c->cur_idx + shift_n);
	}
}

static void tv_detect_encoding(void)
{
	UINT8 *buf = tv_ctx->raw_win;
	UINT8 lim = tv_fetch_burst(0UL, buf, 96U);
	UINT8 p = 0U, b0, saw_high = 0U, valid_u8 = 1U;

	tv_start_off = 0UL;
	if (lim >= 2U && buf[0] == 0xFFU && buf[1] == 0xFEU)
	{
		tv_is_utf8 = 2U;
		tv_start_off = 2UL;
		return;
	}
	if (lim >= 3U && buf[0] == 0xEFU && buf[1] == 0xBBU && buf[2] == 0xBFU)
	{
		tv_is_utf8 = 1U;
		tv_start_off = 3UL;
		return;
	}

	while (p < lim)
	{
		b0 = buf[p];
		if (b0 < 0x80U) { p++; continue; }
		saw_high = 1U;
		if ((b0 & 0xE0U) == 0xC0U)
		{
			if ((UINT8)(p + 1U) >= lim) break;
			if ((buf[(UINT8)(p + 1U)] & 0xC0U) != 0x80U) { valid_u8 = 0U; break; }
			p = (UINT8)(p + 2U);
		}
		else if ((b0 & 0xF0U) == 0xE0U)
		{
			if ((UINT8)(p + 2U) >= lim) break;
			if (((buf[(UINT8)(p + 1U)] & 0xC0U) != 0x80U) ||
			    ((buf[(UINT8)(p + 2U)] & 0xC0U) != 0x80U)) { valid_u8 = 0U; break; }
			p = (UINT8)(p + 3U);
		}
		else if ((b0 & 0xF8U) == 0xF0U)
		{
			if ((UINT8)(p + 3U) >= lim) break;
			if (((buf[(UINT8)(p + 1U)] & 0xC0U) != 0x80U) ||
			    ((buf[(UINT8)(p + 2U)] & 0xC0U) != 0x80U) ||
			    ((buf[(UINT8)(p + 3U)] & 0xC0U) != 0x80U)) { valid_u8 = 0U; break; }
			p = (UINT8)(p + 4U);
		}
		else
		{
			valid_u8 = 0U;
			break;
		}
	}
	tv_is_utf8 = (saw_high && valid_u8) ? 1U : 0U;
}

/* ============================================================================
   High-Speed Batched Line Reader:
   - Fetches 96-byte burst from 4-sector SRAM cache (0 32-bit tv_byte calls!)
   - Measures exact pixel widths up to 150px first, then converts ALL Unicode
     characters on the line in ONE SINGLE `cp_u2o_str` call!
   ========================================================================== */
static UINT32 tv_read_line(UINT32 pos, UINT8 *out_gbk)
{
	TvCtx *c = tv_ctx;
	UINT8 *buf = c->raw_win;
	UINT8 n = tv_fetch_burst(pos, buf, 96U);
	UINT8 i = 0U, px = 0U, out_len = 0U, cw;

	if (n == 0U)
	{
		out_gbk[0] = 0U;
		return pos;
	}

	if (tv_is_utf8 != 0U)
	{
		WCHAR *wb = c->w_batch;
		UINT8 w_cnt = 0U, trail_skip = 0U, gp;

		while (i < n && w_cnt < 26U)
		{
			WCHAR uni = 0x25A1U;
			UINT8 adv = 1U;

			if (tv_is_utf8 == 2U)
			{
				if ((UINT8)(i + 1U) >= n) break;
				uni = (WCHAR)buf[i] | ((WCHAR)buf[(UINT8)(i + 1U)] << 8);
				if (uni == (WCHAR)'\r')
				{
					trail_skip = 2U;
					if ((UINT8)(i + 3U) < n && buf[(UINT8)(i + 2U)] == '\n' && buf[(UINT8)(i + 3U)] == 0U)
						trail_skip = 4U;
					break;
				}
				if (uni == (WCHAR)'\n') { trail_skip = 2U; break; }
				if (uni == (WCHAR)'\t') uni = (WCHAR)' ';
				if (uni < 0x20U) { i = (UINT8)(i + 2U); continue; }
				adv = (uni >= 0xD800U && uni <= 0xDBFFU) ? 4U : 2U;
				if (adv == 4U) uni = 0x25A1U;
			}
			else
			{
				UINT8 b0 = buf[i];
				if (b0 == '\r')
				{
					trail_skip = 1U;
					if ((UINT8)(i + 1U) < n && buf[(UINT8)(i + 1U)] == '\n') trail_skip = 2U;
					break;
				}
				if (b0 == '\n') { trail_skip = 1U; break; }
				if (b0 == '\t') b0 = ' ';
				if (b0 < 0x80U)
				{
					if (b0 < 0x20U) { i++; continue; }
					uni = (WCHAR)b0;
					adv = 1U;
				}
				else if ((b0 & 0xE0U) == 0xC0U && (UINT8)(i + 1U) < n)
				{
					uni = (WCHAR)(((WCHAR)(b0 & 0x1FU) << 6) | (WCHAR)(buf[(UINT8)(i + 1U)] & 0x3FU));
					adv = 2U;
				}
				else if ((b0 & 0xF0U) == 0xE0U && (UINT8)(i + 2U) < n)
				{
					uni = (WCHAR)(((WCHAR)(b0 & 0x0FU) << 12) |
					              ((WCHAR)(buf[(UINT8)(i + 1U)] & 0x3FU) << 6) |
					              (WCHAR)(buf[(UINT8)(i + 2U)] & 0x3FU));
					adv = 3U;
				}
				else if ((b0 & 0xF8U) == 0xF0U && (UINT8)(i + 3U) < n)
				{
					uni = 0x25A1U;
					adv = 4U;
				}
				else
				{
					uni = 0x25A1U;
					adv = 1U;
				}
			}

			cw = tv_uni_px_width(uni);
			if ((UINT8)(px + cw) > TV_LINE_W) break;
			wb[w_cnt++] = uni;
			px = (UINT8)(px + cw);
			i  = (UINT8)(i + adv);
		}

		wb[w_cnt] = 0U;
		if (w_cnt == 0U)
		{
			out_gbk[0] = 0U;
			return pos + (UINT32)(i + trail_skip);
		}

		/* ONE single batched cp_u2o_str call for the entire line! */
		gp = cp_u2o_str(wb, out_gbk);
		out_gbk[gp] = 0U;
		return pos + (UINT32)(i + trail_skip);
	}

	/* Native GBK / CP936 fast path */
	while (i < n)
	{
		UINT8 b0 = buf[i], b1;
		if (b0 == '\r')
		{
			i++;
			if (i < n && buf[i] == '\n') i++;
			break;
		}
		if (b0 == '\n') { i++; break; }
		if (b0 == '\t') b0 = ' ';
		if (b0 < 0x80U)
		{
			if (b0 < 0x20U) { i++; continue; }
			if ((UINT8)(px + 6U) > TV_LINE_W) break;
			out_gbk[out_len++] = b0;
			px = (UINT8)(px + 6U);
			i++;
			if (out_len >= 58U) break;
			continue;
		}
		if ((UINT8)(i + 1U) >= n) { i++; break; }
		b1 = buf[(UINT8)(i + 1U)];
		if (b0 < 0xA1U || b0 > 0xF7U || b1 < 0xA1U)
		{
			extern WCHAR cp_raw_o2u(WCHAR chr);
			extern WCHAR cp_fold_to_oem_b(WCHAR chr) __banked;
			WCHAR u = cp_raw_o2u(((WCHAR)b0 << 8) | b1);
			WCHAR fo = u ? cp_fold_to_oem_b(u) : 0xA1F5U;
			if (fo >= 0x100U) { b0 = (UINT8)(fo >> 8); b1 = (UINT8)fo; }
			else { b0 = 0xA1U; b1 = 0xF5U; }
		}
		cw = (zh_punct_in(b0, b1) != 0U) ? 6U : 10U;
		if ((UINT8)(px + cw) > TV_LINE_W) break;
		out_gbk[out_len++] = b0;
		out_gbk[out_len++] = b1;
		px = (UINT8)(px + cw);
		i = (UINT8)(i + 2U);
		if (out_len >= 58U) break;
	}
	out_gbk[out_len] = 0U;
	return pos + (UINT32)i;
}

static UINT8 tv_bl_sh;
static UINT8 tv_bl_c2ok;

/* SM83 assembly 10-row 1-byte ASCII/narrow-punct glyph OR-shifter (`DE = dst_col`, `BC = g10`) */
static void tv_blit_asc10_asm(UINT8 *dst_col, const UINT8 *g10) __naked
{
	(void)dst_col; (void)g10;
	__asm
	push	bc
	ld	h, d
	ld	l, e
	pop	de
	push	bc
	ld	a, (_tv_bl_sh)
	or	a, a
	jr	NZ, tvasc_210

	ld	b, #10
tvasc_201:
	ld	a, (de)
	inc	de
	or	a, (hl)
	ld	(hl), a
	ld	a, l
	add	a, #20
	ld	l, a
	jr	NC, tvasc_202
	inc	h
tvasc_202:
	dec	b
	jr	NZ, tvasc_201
	pop	bc
	ret

tvasc_210:
	ld	b, #10
tvasc_211:
	push	bc
	ld	a, (de)
	inc	de
	or	a, a
	jr	Z, tvasc_218
	ld	b, a
	ld	a, (_tv_bl_sh)
	ld	c, a
	xor	a, a
tvasc_212:
	srl	b
	rra
	dec	c
	jr	NZ, tvasc_212
	ld	c, a
	ld	a, (hl)
	or	a, b
	ld	(hl+), a
	ld	a, (_tv_bl_c2ok)
	or	a, a
	jr	Z, tvasc_216
	ld	a, (hl)
	or	a, c
	ld	(hl), a
tvasc_216:
	ld	a, l
	add	a, #19
	ld	l, a
	jr	NC, tvasc_219
	inc	h
	jr	tvasc_219
tvasc_218:
	ld	a, l
	add	a, #20
	ld	l, a
	jr	NC, tvasc_219
	inc	h
tvasc_219:
	pop	bc
	dec	b
	jr	NZ, tvasc_211
	pop	bc
	ret
	__endasm;
}

/* SM83 assembly 10-row 2-byte 10x10 CJK glyph OR-shifter (`DE = dst_col`, reads `_zh_gbuf`) */
static void tv_blit_hz10_asm(UINT8 *dst_col) __naked
{
	(void)dst_col;
	__asm
	push	bc
	ld	h, d
	ld	l, e
	ld	de, #_zh_gbuf
	ld	a, (_tv_bl_sh)
	or	a, a
	jr	NZ, tvhz_110

	ld	b, #10
tvhz_101:
	ld	a, (de)
	inc	de
	or	a, (hl)
	ld	(hl+), a
	ld	a, (de)
	inc	de
	or	a, (hl)
	ld	(hl), a
	ld	a, l
	add	a, #19
	ld	l, a
	jr	NC, tvhz_102
	inc	h
tvhz_102:
	dec	b
	jr	NZ, tvhz_101
	pop	bc
	ret

tvhz_110:
	cp	a, #5
	jr	NC, tvhz_130

	; sh == 1..4: right-shift (B, C, 0) by sh
	ld	b, #10
tvhz_111:
	push	bc
	ld	a, (de)
	inc	de
	ld	b, a
	ld	a, (de)
	inc	de
	ld	c, a
	or	a, b
	jr	Z, tvhz_118
	push	de
	ld	a, (_tv_bl_sh)
	ld	d, a
	xor	a, a
tvhz_112:
	srl	b
	rr	c
	rra
	dec	d
	jr	NZ, tvhz_112
	ld	e, a
	ld	a, (hl)
	or	a, b
	ld	(hl+), a
	ld	a, (hl)
	or	a, c
	ld	(hl+), a
	ld	a, e
	or	a, a
	jr	Z, tvhz_116
	ld	a, (_tv_bl_c2ok)
	or	a, a
	jr	Z, tvhz_116
	ld	a, (hl)
	or	a, e
	ld	(hl), a
tvhz_116:
	pop	de
	ld	a, l
	add	a, #18
	ld	l, a
	jr	NC, tvhz_119
	inc	h
	jr	tvhz_119
tvhz_118:
	ld	a, l
	add	a, #20
	ld	l, a
	jr	NC, tvhz_119
	inc	h
tvhz_119:
	pop	bc
	dec	b
	jr	NZ, tvhz_111
	pop	bc
	ret

tvhz_130:
	; sh == 5..7: left-shift (0, B, C) by inv = 8 - sh (1..3)
	cpl
	add	a, #9
	ld	(_tv_bl_sh), a
	ld	b, #10
tvhz_131:
	push	bc
	ld	a, (de)
	inc	de
	ld	b, a
	ld	a, (de)
	inc	de
	ld	c, a
	or	a, b
	jr	Z, tvhz_138
	push	de
	ld	a, (_tv_bl_sh)
	ld	d, a
	xor	a, a
tvhz_132:
	sla	c
	rl	b
	rla
	dec	d
	jr	NZ, tvhz_132
	or	a, (hl)
	ld	(hl+), a
	ld	a, (hl)
	or	a, b
	ld	(hl+), a
	ld	a, c
	or	a, a
	jr	Z, tvhz_136
	ld	a, (_tv_bl_c2ok)
	or	a, a
	jr	Z, tvhz_136
	ld	a, (hl)
	or	a, c
	ld	(hl), a
tvhz_136:
	pop	de
	ld	a, l
	add	a, #18
	ld	l, a
	jr	NC, tvhz_139
	inc	h
	jr	tvhz_139
tvhz_138:
	ld	a, l
	add	a, #20
	ld	l, a
	jr	NC, tvhz_139
	inc	h
tvhz_139:
	pop	bc
	dec	b
	jr	NZ, tvhz_131
	pop	bc
	ret
	__endasm;
}

static void tv_or_str20_10(UINT8 *buf200, UINT8 x, const UINT8 *s, UINT8 x_lim)
{
	UINT8 c1, c2, pa, col;

	while (*s && x < x_lim)
	{
		c1 = *s++;
		if (c1 < 0x80U)
		{
			if ((UINT8)(x + 6U) > x_lim) break;
			if (c1 >= 0x20U && c1 <= 0x7EU)
			{
				col = (UINT8)(x >> 3);
				tv_bl_sh   = (UINT8)(x & 7U);
				tv_bl_c2ok = (UINT8)((col + 1U) < 20U);
				tv_blit_asc10_asm(&buf200[col], &S4_ASC10[(UINT16)(c1 - 0x20U) * 10U]);
			}
			x = (UINT8)(x + 6U);
			continue;
		}
		if (*s == 0U) break;
		c2 = *s++;

		pa = zh_punct_in(c1, c2);
		if (pa != 0U)
		{
			if ((UINT8)(x + 6U) > x_lim) break;
			if (pa >= 0x20U && pa <= 0x7EU)
			{
				col = (UINT8)(x >> 3);
				tv_bl_sh   = (UINT8)(x & 7U);
				tv_bl_c2ok = (UINT8)((col + 1U) < 20U);
				tv_blit_asc10_asm(&buf200[col], &S4_ASC10[(UINT16)(pa - 0x20U) * 10U]);
			}
			x = (UINT8)(x + 6U);
			continue;
		}

		if ((UINT8)(x + 10U) > x_lim) break;
		if (zh_fetch10(c1, c2, zh_gbuf))
		{
			col = (UINT8)(x >> 3);
			tv_bl_sh   = (UINT8)(x & 7U);
			tv_bl_c2ok = (UINT8)((col + 2U) < 20U);
			tv_blit_hz10_asm(&buf200[col]);
		}
		x = (UINT8)(x + 10U);
	}
}

static UINT8 *tv_line_ptr(UINT8 r)
{
	return (r < 9U) ? &s4_page_buf[(UINT16)r * 200U] : tv_line9_buf;
}

static void tv_stage_line20_10(UINT8 *buf200, const UINT8 *s)
{
	memset(buf200, 0, 200U);
	tv_or_str20_10(buf200, 6U, s, 157U);
}

static void tv_make_bmk_path(const char *name)
{
	UINT8 n = (UINT8)strlen(name);
	UINT8 dot = n, i;

	for (i = 0U; i < n; i++)
		if (name[i] == '.') dot = i;
	if (dot > 72U) dot = 72U;

	strcpy(currentpath_temp, "/SAVER/");
	memcpy(&currentpath_temp[7], name, dot);
	strcpy(&currentpath_temp[7U + dot], ".bmk");
	tv_sram_put(0xBDA0U, currentpath_temp, 94U);
}

static UINT32 tv_load_bookmark(void)
{
	UINT32 off = TV_NO_BMK;
	UINT16 got = 0U;

	tv_sram_get(0xBDA0U, currentpath_temp);
	hw_set_page(A000Address_TF);
	if (f_open_bank(&gfil, currentpath_temp, FA_READ) == FR_OK)
	{
		f_read_bank(&gfil, &off, 4U, &got);
		f_close_bank(&gfil);
		if (got != 4U) off = TV_NO_BMK;
	}
	return off;
}

static void tv_save_bookmark(UINT32 off)
{
	UINT16 put = 0U;
	char sdir[8];

	hw_set_page(A000Address_TF);
	f_close_bank(&gfil);
	strcpy(sdir, "/SAVER");
	f_mkdir_bank(sdir);

	tv_sram_get(0xBDA0U, currentpath_temp);
	if (f_open_bank(&gfil, currentpath_temp, FA_WRITE | FA_CREATE_ALWAYS) == FR_OK)
	{
		f_write_bank(&gfil, &off, 4U, &put);
		f_close_bank(&gfil);
	}

	tv_sram_get(0xBD00U, currentpath_temp);
	f_open_bank(&gfil, currentpath_temp, FA_READ);
}

static void tv_delete_bookmark(void)
{
	hw_set_page(A000Address_TF);
	f_close_bank(&gfil);

	tv_sram_get(0xBDA0U, currentpath_temp);
	f_unlink(currentpath_temp);

	tv_sram_get(0xBD00U, currentpath_temp);
	f_open_bank(&gfil, currentpath_temp, FA_READ);
}

static UINT8 tv_page_has_bmk(UINT32 page_off, UINT32 next_off)
{
	if (tv_bmk_off == TV_NO_BMK) return 0U;
	if (tv_bmk_off == page_off)  return 1U;
	if (tv_bmk_off > page_off && tv_bmk_off < next_off) return 1U;
	return 0U;
}

static UINT8 tv_calc_pct(UINT32 next_off)
{
	UINT8 pct = (tv_fsize == 0UL || next_off >= tv_fsize)
	          ? 100U
	          : (UINT8)(((next_off >> 4) * 100UL) / ((tv_fsize >> 4) ? (tv_fsize >> 4) : 1UL));
	return (pct > 100U) ? 100U : pct;
}

/* Stage Layout-A bottom bar (`[<>]翻页 [ST]书签` + Bookmark + Filename + `XX%`) into `tv_bar200` + SRAM `0xB800` */
static UINT8 tv_stage_book_bar_offscreen(const char *name, UINT32 page_off, UINT32 next_off)
{
	UINT8 cut, r, pct, p, pw, show_bmk;
	UINT8 pct_s[6];
	UINT8 *title_buf = tv_ctx->line_gbk;

	show_bmk = tv_page_has_bmk(page_off, next_off);
	pct      = tv_calc_pct(next_off);

	p = 0U;
	if (pct == 100U) { pct_s[p++] = '1'; pct_s[p++] = '0'; pct_s[p++] = '0'; }
	else
	{
		if (pct >= 10U) pct_s[p++] = (UINT8)('0' + (UINT8)(pct / 10U));
		pct_s[p++] = (UINT8)('0' + (UINT8)(pct % 10U));
	}
	pct_s[p++] = '%';
	pct_s[p]   = 0U;
	pw = (UINT8)(p * 6U);

	(void)name;
	tv_sram_get(0xBC90U, (char *)title_buf);
	cut = (UINT8)strlen((const char *)title_buf);
	for (r = 0U; title_buf[r]; r++)
		if (title_buf[r] == '.') cut = r;
	title_buf[cut] = 0U;

	memset(tv_bar200, 0, 200U);

	if (cgb_mode)
	{
		for (r = 1U; r < 10U; r++)
		{
			UINT8 *d = &tv_bar200[(UINT8)(r * 20U)];
			UINT8 mi = (UINT8)((r - 1U) << 1);
			d[0] = tv_mask_lr[mi]; d[1] = tv_mask_lr[(UINT8)(mi + 1U)];
			d[5] = tv_mask_st[mi]; d[6] = tv_mask_st[(UINT8)(mi + 1U)];
		}
		tv_or_str20_10(tv_bar200, 16U, (const UINT8 *)ZHS_KEY_PAGE, 38U);
		tv_or_str20_10(tv_bar200, 56U, (const UINT8 *)ZHS_KEY_BMK,  78U);
		tv_or_str20_10(tv_bar200, show_bmk ? 88U : 80U, title_buf, (UINT8)(154U - pw));
		tv_or_str20_10(tv_bar200, (UINT8)(156U - pw), pct_s, 158U);

		tv_put_spr2(25U, 1U,  133U, S4_TILE_KEY_LR, 7U);
		tv_put_spr2(27U, 41U, 133U, S4_TILE_KEY_ST, 0U);
		shadow_OAM[29].y = 0U;
		shadow_OAM[30].y = 0U;
		if (show_bmk)
			tv_put_spr1(36U, 79U, 133U, S4_TILE_BMK_GOLD, 5U);
		else
			shadow_OAM[36].y = 0U;
	}
	else
	{
		tv_or_str20_10(tv_bar200,  2U, (const UINT8 *)"<>", 15U);
		tv_or_str20_10(tv_bar200, 16U, (const UINT8 *)ZHS_KEY_PAGE, 38U);
		tv_or_str20_10(tv_bar200, 42U, (const UINT8 *)"ST", 55U);
		tv_or_str20_10(tv_bar200, 56U, (const UINT8 *)ZHS_KEY_BMK,  78U);
		if (show_bmk)
			tv_or_str20_10(tv_bar200, 80U, (const UINT8 *)"*", 87U);
		tv_or_str20_10(tv_bar200, show_bmk ? 87U : 80U, title_buf, (UINT8)(154U - pw));
		tv_or_str20_10(tv_bar200, (UINT8)(156U - pw), pct_s, 158U);

		for (r = 25U; r <= 30U; r++)
			shadow_OAM[r].y = 0U;
		shadow_OAM[36].y = 0U;
	}

	HW_BANK = S6_SCR_CACHE_BANK;
	hw_set_page(A000Address_SRAM);
	memcpy((void *)TV_SRAM_BAR_BASE, tv_bar200, 200U);
	HW_BANK = 0U;
	hw_set_page(A000Address_TF);

	tv_ctx->last_pct = pct;
	tv_ctx->last_bmk = show_bmk;
	return show_bmk;
}

static void tv_cache_save_10lines(void)
{
	HW_BANK = S6_SCR_CACHE_BANK;
	hw_set_page(A000Address_SRAM);
	memcpy((void *)TV_SRAM_LINES_BASE, &s4_page_buf[0], 1800U);
	memcpy((void *)(TV_SRAM_LINES_BASE + 1800U), tv_line9_buf, 200U);
	HW_BANK = 0U;
	hw_set_page(A000Address_TF);
}

/* Fast blast of 10 text lines + dirty-checked bottom bar (skips redundant bar blast when % & bmk unchanged!) */
static void tv_fast_blast_book(const char *name, UINT32 page_off, UINT32 next_off)
{
	static const UINT8 line_ys[TV_LINES] = { 18U, 29U, 40U, 51U, 62U, 73U, 84U, 95U, 106U, 117U };
	UINT8 r, pct, bmk, bar_dirty;

	/* Restore line9 from SRAM cache first in case a rare sector-cache miss used SD_buffer! */
	HW_BANK = S6_SCR_CACHE_BANK;
	hw_set_page(A000Address_SRAM);
	memcpy(tv_line9_buf, (const void *)(TV_SRAM_LINES_BASE + 1800U), 200U);
	HW_BANK = 0U;
	hw_set_page(A000Address_TF);

	pct = tv_calc_pct(next_off);
	bmk = tv_page_has_bmk(page_off, next_off);
	bar_dirty = (UINT8)(pct != tv_ctx->last_pct || bmk != tv_ctx->last_bmk);
	if (bar_dirty)
		tv_stage_book_bar_offscreen(name, page_off, next_off);

	s6_book_fast20 = 1U;
	wait_vbl_done();
	if (bar_dirty)
	{
		__critical { refresh_OAM(); }
	}
	for (r = 0U; r < TV_LINES; r++)
		s6_blast_book20_10(tv_line_ptr(r), line_ys[r]);
	s6_book_fast20 = 0U;
	if (bar_dirty)
		s6_blast_book20_10(tv_bar200, 132U);
}

/* Render 10 lines starting at `tv_ctx->cur_idx` (`page_off == hist[cur_idx]`) and record `hist[cur_idx+1..cur_idx+10]` */
static UINT32 tv_render_page(const char *name, UINT8 first_open)
{
	TvCtx *c = tv_ctx;
	UINT8 r, show_bmk;
	UINT16 idx = c->cur_idx;
	UINT32 page_off = tv_hist_at(idx);
	UINT32 cur = page_off;

	for (r = 0U; r < 9U; r++)
	{
		if (cur < tv_fsize)
		{
			cur = tv_read_line(cur, c->line_gbk);
			tv_stage_line20_10(&s4_page_buf[(UINT16)r * 200U], c->line_gbk);
		}
		else
		{
			memset(&s4_page_buf[(UINT16)r * 200U], 0, 200U);
		}
		idx = tv_hist_record_next(idx, cur);
	}

	if (cur < tv_fsize)
	{
		cur = tv_read_line(cur, c->line_gbk);
		tv_stage_line20_10(tv_line9_buf, c->line_gbk);
	}
	else
	{
		memset(tv_line9_buf, 0, 200U);
	}
	tv_cache_save_10lines();
	(void)tv_hist_record_next(idx, cur);

	if (first_open)
	{
		/* Restore line9 right after bar staging (both live in SD_buffer[0..399] without overlapping!) */
		show_bmk = tv_stage_book_bar_offscreen(name, page_off, cur);
		HW_BANK = S6_SCR_CACHE_BANK;
		hw_set_page(A000Address_SRAM);
		memcpy(tv_line9_buf, (const void *)(TV_SRAM_LINES_BASE + 1800U), 200U);
		HW_BANK = 0U;
		hw_set_page(A000Address_TF);
		s6_open_book_atomic(tv_line9_buf, show_bmk, 1U, 1U);
	}
	else
	{
		tv_fast_blast_book(name, page_off, cur);
	}
	return cur;
}

/* O(1) 1-Line Smooth Scroll (UP & DOWN both decode ONLY 1 line and shift 9 cached lines in SRAM!) */
static UINT32 tv_scroll_1line(const char *name, UINT8 is_down, UINT32 *io_cur_off)
{
	TvCtx *c = tv_ctx;
	UINT32 cur;

	if (is_down)
	{
		UINT16 bot_idx;
		UINT32 line9_start;

		c->cur_idx++;
		*io_cur_off = tv_hist_at(c->cur_idx);
		bot_idx     = (UINT16)(c->cur_idx + 9U);
		line9_start = tv_hist_at(bot_idx);

		if (line9_start < tv_fsize)
		{
			cur = tv_read_line(line9_start, c->line_gbk);
			/* Read lines 1..9 -> s4_page_buf[0..1799] BEFORE staging new line9! */
			HW_BANK = S6_SCR_CACHE_BANK;
			hw_set_page(A000Address_SRAM);
			memcpy(&s4_page_buf[0], (const void *)(TV_SRAM_LINES_BASE + 200U), 1800U);
			HW_BANK = 0U;
			hw_set_page(A000Address_TF);

			tv_stage_line20_10(tv_line9_buf, c->line_gbk);
		}
		else
		{
			cur = tv_fsize;
			HW_BANK = S6_SCR_CACHE_BANK;
			hw_set_page(A000Address_SRAM);
			memcpy(&s4_page_buf[0], (const void *)(TV_SRAM_LINES_BASE + 200U), 1800U);
			HW_BANK = 0U;
			hw_set_page(A000Address_TF);
			memset(tv_line9_buf, 0, 200U);
		}
		tv_cache_save_10lines();
		/* Note: tv_hist_record_next may slide cur_idx if 512-entry cap reached */
		{
			UINT16 prev_cnt = c->hist_cnt;
			(void)tv_hist_record_next(bot_idx, cur);
			if (c->hist_cnt < prev_cnt)
				*io_cur_off = tv_hist_at(c->cur_idx);
		}
	}
	else
	{
		UINT32 p0;
		if (c->cur_idx == 0U)
		{
			tv_backfill_before_cur(1U);
			if (c->cur_idx == 0U) return tv_hist_at((UINT16)(c->cur_idx + TV_LINES));
		}
		c->cur_idx--;
		p0 = tv_hist_at(c->cur_idx);
		*io_cur_off = p0;

		(void)tv_read_line(p0, c->line_gbk);

		HW_BANK = S6_SCR_CACHE_BANK;
		hw_set_page(A000Address_SRAM);
		memcpy(&s4_page_buf[200], (const void *)TV_SRAM_LINES_BASE, 1600U);
		memcpy(tv_line9_buf, (const void *)(TV_SRAM_LINES_BASE + 1600U), 200U);
		HW_BANK = 0U;
		hw_set_page(A000Address_TF);

		tv_stage_line20_10(&s4_page_buf[0], c->line_gbk);
		tv_cache_save_10lines();
		cur = tv_hist_at((UINT16)(c->cur_idx + TV_LINES));
	}

	tv_fast_blast_book(name, *io_cur_off, cur);
	return cur;
}

UINT8 text_view(const char *name) __banked
{
	TvCtx ctx_local;
	UINT16 n;
	UINT32 cur_off, next_off;
	UINT8 keys, cur_bmk_state;

	if (!is_text(name)) return 0U;
	tv_ctx = &ctx_local;
	ctx_local.last_pct = 0xFFU;
	ctx_local.last_bmk = 0xFFU;

	tv_sram_put(0xBC90U, name, 46U);
	tv_sram_get(0xBC90U, (char *)ctx_local.line_gbk);
	n = (UINT16)strlen(currentpath) + (UINT16)strlen((const char *)ctx_local.line_gbk) + 2U;
	if (n > 158U) return 0U;

	strcpy(currentpath_temp, currentpath);
	if (currentpath[1]) strcat(currentpath_temp, "/");
	strcat(currentpath_temp, (const char *)ctx_local.line_gbk);
	tv_sram_put(0xBD00U, currentpath_temp, 158U);

	tv_make_bmk_path((const char *)ctx_local.line_gbk);
	tv_bmk_off = tv_load_bookmark();

	tv_sram_get(0xBD00U, currentpath_temp);
	hw_set_page(A000Address_TF);
	if (f_open_bank(&gfil, currentpath_temp, FA_READ) != FR_OK)
		return 0U;

	tv_fsize = f_size(&gfil);
	tv_sec_cache_reset();
	tv_detect_encoding();

	cur_off = tv_start_off;
	tv_hist_init(cur_off);

	/* Fast zero-cp_u2o_str seek to saved bookmark while populating exact 512-line history window! */
	if (tv_bmk_off != TV_NO_BMK && tv_bmk_off > tv_start_off && tv_bmk_off < tv_fsize)
	{
		if (tv_bmk_off <= (tv_start_off + 16384UL))
		{
			while (cur_off < tv_bmk_off)
			{
				UINT8 r;
				UINT32 step = cur_off;
				UINT16 idx  = ctx_local.cur_idx;
				for (r = 0U; r < TV_LINES && step < tv_fsize; r++)
				{
					UINT32 nxt = tv_scan_line_end_fast(step);
					if (nxt <= step) break;
					idx  = tv_hist_record_next(idx, nxt);
					step = nxt;
				}
				if (step <= cur_off || step > tv_bmk_off) break;
				ctx_local.cur_idx = idx;
				cur_off = step;
			}
			if (cur_off < tv_bmk_off)
			{
				while (cur_off < tv_bmk_off)
				{
					UINT32 nxt = tv_scan_line_end_fast(cur_off);
					if (nxt <= cur_off || nxt > tv_bmk_off) break;
					ctx_local.cur_idx = tv_hist_record_next(ctx_local.cur_idx, nxt);
					cur_off = nxt;
				}
			}
		}
		else
		{
			cur_off = tv_bmk_off;
			tv_hist_init(cur_off);
		}
	}

	next_off = tv_render_page(name, 1U);
	cur_bmk_state = tv_page_has_bmk(cur_off, next_off);
	pad_take();

	while (1)
	{
		wait_vbl_done();
poll_book_input:
		keys = pad_menu();
		if (!keys) continue;

		if (keys & J_B)
			break;

		if (keys & J_START)
		{
			UINT8 sb;
			if (cur_bmk_state)
			{
				tv_delete_bookmark();
				tv_bmk_off = TV_NO_BMK;
			}
			else
			{
				tv_save_bookmark(cur_off);
				tv_bmk_off = cur_off;
			}
			sb = tv_stage_book_bar_offscreen(name, cur_off, next_off);
			wait_vbl_done();
			__critical { refresh_OAM(); }
			s6_blast_book20_10(tv_bar200, 132U);
			cur_bmk_state = sb;
			pad_take();
			continue;
		}

		if (keys & J_DOWN)
		{
			if ((ctx_local.cur_idx + 1U) < ctx_local.hist_cnt &&
			    tv_hist_at((UINT16)(ctx_local.cur_idx + 1U)) < tv_fsize &&
			    next_off < tv_fsize)
			{
				next_off = tv_scroll_1line(name, 1U, &cur_off);
				cur_bmk_state = tv_page_has_bmk(cur_off, next_off);
				goto poll_book_input;
			}
		}
		else if (keys & J_UP)
		{
			if (cur_off > tv_start_off)
			{
				next_off = tv_scroll_1line(name, 0U, &cur_off);
				cur_bmk_state = tv_page_has_bmk(cur_off, next_off);
				goto poll_book_input;
			}
		}
		else if (keys & (J_RIGHT | J_A))
		{
			if (next_off < tv_fsize)
			{
				ctx_local.cur_idx = (UINT16)(ctx_local.cur_idx + TV_LINES);
				cur_off  = tv_hist_at(ctx_local.cur_idx);
				next_off = tv_render_page(name, 0U);
				cur_bmk_state = tv_page_has_bmk(cur_off, next_off);
				goto poll_book_input;
			}
		}
		else if (keys & J_LEFT)
		{
			if (cur_off > tv_start_off)
			{
				if (ctx_local.cur_idx < TV_LINES)
					tv_backfill_before_cur(TV_LINES);
				if (ctx_local.cur_idx >= TV_LINES)
					ctx_local.cur_idx = (UINT16)(ctx_local.cur_idx - TV_LINES);
				else if (tv_hist_at(0U) > tv_start_off)
					tv_hist_init(tv_start_off);
				else
					ctx_local.cur_idx = 0U;

				cur_off  = tv_hist_at(ctx_local.cur_idx);
				next_off = tv_render_page(name, 0U);
				cur_bmk_state = tv_page_has_bmk(cur_off, next_off);
				goto poll_book_input;
			}
		}
	}

	hw_set_page(A000Address_TF);
	f_close_bank(&gfil);
	return 1U;
}

#else

/* English build unchanged */
#define SIZE_MAX_TV	65024U
#define MARKS_MAX	255U
#define COLS_MAX	42U
static UINT16 size;
static UINT16 loaded;
static UINT16 marks[MARKS_MAX + 1U];
static UINT8 marked;

static UINT8 raw_byte(UINT16 pos)
{
	UINT16 base = pos & 0xFE00U;
	UINT16 got;
	if(base != loaded)
	{
		hw_set_page(A000Address_TF);
		f_lseek_bank(&gfil, (DWORD)base);
		memset(SD_buffer, 0, 0x200U);
		f_read_bank(&gfil, SD_buffer, 0x200U, &got);
		loaded = base;
	}
	return SD_buffer[pos & 0x1FFU];
}

static UINT8 at(UINT16 pos)
{
	UINT8 c = raw_byte(pos);
	if(c == '\r') return 0U;
	if(c == '\t') return ' ';
	if(c == '\n') return c;
	if((c < 0x20U) || (c > 0x7EU)) return '?';
	return c;
}

static UINT16 row(UINT16 pos, UINT8 *s)
{
	UINT8 n = 0U, fits, cut, c;
	UINT16 p = pos, after = 0U, ends[COLS_MAX + 1U];
	while((p < size) && (n < COLS_MAX))
	{
		c = at(p); p++;
		if(c == '\n') { after = p; break; }
		if(c == 0U) continue;
		s[n] = c; ends[n] = p; n++;
	}
	s[n] = 0U;
	if(n == 0U) return p;
	fits = ui_font ? font12_fit(s, 0U) : ((n > 20U) ? 20U : n);
	if(fits >= n) return after ? after : p;
	if(fits == 0U) fits = 1U;
	cut = fits;
	while((cut > 1U) && (s[cut] != ' ') && (s[cut - 1U] != ' ')) cut--;
	if(cut <= 1U) cut = fits;
	s[cut] = 0U;
	p = ends[cut - 1U];
	while((p < size) && (at(p) == ' ')) p++;
	return p;
}

static UINT16 row_pos(UINT16 n)
{
	UINT8 s[COLS_MAX + 1U], m = (UINT8)(n >> 3), i;
	UINT16 pos;
	while(marked < m)
	{
		pos = marks[marked];
		for(i = 0U; i < 8U; i++) pos = row(pos, s);
		marked++;
		marks[marked] = pos;
	}
	pos = marks[m];
	for(i = (UINT8)(n & 7U); i; i--) pos = row(pos, s);
	return pos;
}

static UINT8 rows_now(void) { return ui_font ? 9U : 15U; }

static UINT16 draw_row(UINT8 r, UINT16 pos)
{
	UINT8 s[COLS_MAX + 1U], n;
	s[0] = 0U;
	if(pos < size) pos = row(pos, s);
	color(BLACK, WHITE, SOLID);
	if(ui_font) { font12_draw(s, 0U, (UINT8)(16U + r * 12U), F12_NORMAL); return pos; }
	n = (UINT8)strlen((char *)s);
	if(n > 20U) n = 20U;
	memset(s + n, ' ', (UINT8)(20U - n));
	s[20] = 0U;
	Draw_Text(s, 20U, 0U, (UINT8)(2U + r));
	return pos;
}

static UINT16 page(UINT16 pos)
{
	UINT8 r, rows = rows_now();
	color(BLACK, WHITE, SOLID);
	DrawGB(3);
	for(r = 0U; (r < rows) && (pos < size); r++) pos = draw_row(r, pos);
	return pos;
}

void vram_copy_line(UINT8 *dst, UINT8 *src);
static UINT8 *line_at(UINT8 y) { return (UINT8 *)(UINT16)(0x8100U + (UINT16)(y >> 3) * 0x140U + (UINT16)((y & 7U) << 1)); }
static void rows_move(UINT8 up_dir)
{
	UINT8 h = ui_font ? 12U : 8U, y0 = 16U, y, end = (UINT8)(y0 + rows_now() * h);
	if(up_dir) { for(y = y0; y < (UINT8)(end - h); y++) vram_copy_line(line_at(y), line_at((UINT8)(y + h))); }
	else       { for(y = (UINT8)(end - 1U); y >= (UINT8)(y0 + h); y--) vram_copy_line(line_at(y), line_at((UINT8)(y - h))); }
}

UINT8 text_view(const char *name) __banked
{
	UINT16 top = 0U, was = 0xFFFFU, next, n;
	UINT8 rows = rows_now(), keys, font = ui_font;
	if(!is_text(name)) return 0U;
	n = (UINT16)strlen(currentpath) + (UINT16)strlen(name) + 2U;
	if(n > MAX_path_len) return 0U;
	strcpy(currentpath_temp, currentpath);
	if(currentpath[1]) strcat(currentpath_temp, "/");
	strcat(currentpath_temp, name);
	hw_set_page(A000Address_TF);
	if(f_open_bank(&gfil, currentpath_temp, FA_READ) != FR_OK) return 0U;
	size = (f_size(&gfil) > (DWORD)SIZE_MAX_TV) ? SIZE_MAX_TV : (UINT16)f_size(&gfil);
	loaded = 0xFFFFU;
	marks[0] = 0U;
	marked = 0U;
	DrawGB(0);
	while(joypad()) wait_vbl_done();
	pad_take();
	while(1)
	{
		if(ui_font != font) { font = ui_font; rows = rows_now(); top = 0U; marked = 0U; was = 0xFFFFU; }
		if(top != was) { next = page(row_pos(top)); was = top; }
		wait_vbl_done();
		keys = pad_menu();
		if(keys & J_B) break;
		if(keys & J_SELECT) { ui_font ^= 1U; }
		else if((keys & J_DOWN) && (next < size)) { rows_move(1U); next = draw_row((UINT8)(rows - 1U), next); top++; was = top; }
		else if((keys & J_UP) && top) { top--; rows_move(0U); draw_row(0U, row_pos(top)); next = row_pos(top + rows); was = top; }
		else if((keys & J_RIGHT) && (next < size)) top += rows;
		else if((keys & J_LEFT) && top) top = (top > rows) ? (UINT16)(top - rows) : 0U;
	}
	while(joypad()) wait_vbl_done();
	hw_set_page(A000Address_TF);
	f_close_bank(&gfil);
	return 1U;
}
#endif
