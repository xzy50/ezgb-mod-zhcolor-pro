/* ============================================================================
   theme_wp.c  -  EZ-Flash Junior v7.0 Pure Solid-Color 6-Theme Engine &
                  Full-Screen 32-Color .ewp Wallpaper + 5-Style OAM Clock Engine
   - Zero static WRAM footprint (reuses idle s4_page_buf & SRAM Bank 30)
   - Zero Mode-3 VRAM / Palette violations, Zero OAM lock violations
   - 1-Frame atomic theme switching in [设置] (unique_frame_states == 2)
   - 5 Hardware-Transparent CGB OAM Clock Styles + Pure Unobstructed Mode:
       1 = 锁屏大字 (Frameless stroked lockscreen hero digits + date)
       2 = 极简胶囊 (Compact rounded top-right capsule, no icon, no yellow)
       3 = 机械翻页 (Twin dark mechanical flip cards + stroked date)
       4 = 左下角标 (Bottom-left 2-tier pure-white short divider + date, no yellow)
       5 = 底线刻度 (Etched glass horizontal scale hairline + BL stroked HUD, no corners/dot)
       0 = 关闭     (100% pure unobstructed full-screen artwork)
   ========================================================================== */

#include <gb/gb.h>
#include <gb/cgb.h>
#include <string.h>

#pragma bank 51

#include "ezgb_hw.h"
#include "main.h"
#include "ff.h"
#include "ezcfg.h"
#include "ui_zh.h"
#include "s4_assets.h"
#include "s4_pages.h"
#include "zh_str.h"
#include "theme_wp.h"

#include "theme_wp_data.inc"

extern const UINT8 WP_BUILTIN_0[6192];
extern const UINT8 WP_BUILTIN_1[6192];
extern const UINT8 WP_BUILTIN_2[6192];
extern const UINT8 WP_BUILTIN_3[6192];

extern FIL gfil;
extern UINT8 SD_buffer[0x200];
extern FM_FILE_FS *pFilename_buffer;
extern UINT16 game_folder_total;
extern TCHAR currentpath[MAX_path_len];
extern UINT8 s4_page_buf[1808];

extern FRESULT f_open_bank(FIL *fp, const TCHAR *path, BYTE mode);
extern FRESULT f_read_bank(FIL *fp, void *buff, UINT btr, UINT *br);
extern FRESULT f_close_bank(FIL *fp);
extern void s6_fetch_tab_slice(UINT8 slot, UINT8 *dst170) __banked;
extern UINT8 wav_is_midi_mode;

UINT8 s6_loading_toast_up;

#define WP_SRAM_BANK   30U
#define EWP_HDR_OFF    0xA008U
#define EWP_PAL_OFF    0xA010U
#define EWP_TILES_OFF  0xA050U   /* Strictly 16-byte aligned (0xA050) for CGB GDMA! */
#define EWP_ATTRS_OFF  0xB6D0U
#define EWP_CARD_TILE  0xB840U   /* Strictly 16-byte aligned 512B scratch (0xB840..0xBA3F) */
#define EWP_OAM_BAK    0xBA40U   /* 60B APA Shell Sprite OAM Backup (0xBA40..0xBA7B) */
#define EWP_SHELL_BAK  0xBA80U   /* 1,400B APA Top/Bottom Shell Backup (0xBA80..0xBFF7) */

/* Zero-WRAM scratch layout inside idle s4_page_buf[1808] while in .ewp viewer:
   - [0..1279]    : packed 2-pixels/byte 80x32 staging grid (reused as 16B-aligned
                    320B ty15 etched BG buffer after sprites pack to EWP_CARD_TILE)
   - [1344..1423] : 16B-aligned 64B BG attribute staging for centered 10x2 toast
   - [1440..1599] : 160B off-screen 40-sprite OAM staging buffer (0 OAM lock!)
   - [1600..1759] : wp_full_path[160] active TF card .ewp path */
#define WP_GRID_STRIDE 40U
#define wp_oam_stage   ((OAM_item_t *)(&s4_page_buf[1440]))
#define wp_full_path   ((char *)(&s4_page_buf[1600]))
#define WP_FULLPATH_CAP 160U

static void wp_grid_set(UINT8 x, UINT8 y, UINT8 col)
{
	UINT8 *p = &s4_page_buf[(UINT16)y * WP_GRID_STRIDE + (UINT8)(x >> 1)];
	if (x & 1U)
		*p = (UINT8)((*p & 0xF0U) | (col & 3U));
	else
		*p = (UINT8)((*p & 0x0FU) | ((col & 3U) << 4));
}

static UINT8 wp_grid_get(UINT8 x, UINT8 y)
{
	UINT8 b = s4_page_buf[(UINT16)y * WP_GRID_STRIDE + (UINT8)(x >> 1)];
	return (x & 1U) ? (UINT8)(b & 3U) : (UINT8)((b >> 4) & 3U);
}

/* ============================================================================
   1. 6-Theme Shadow Palette Sync & 1-Frame Live [设置] Switcher
   ========================================================================== */

static UINT8 th_clamp_id(UINT8 tid)
{
	return (tid < ZH_THEME_COUNT) ? tid : 0U;
}

void th_sync_shadow(void) __banked
{
	UINT8 tid = th_clamp_id(cfg_theme);
	const UINT8 *p = &S6_THEME_PACKS[(UINT16)tid * 176U];

	memcpy(th_bgp0_8,     p,         8U);
	memcpy(th_bgp56_16,   p + 40U,  16U);
	memcpy(th_card8,      p + 128U, 8U);
	memcpy(th_book8,      p + 136U, 8U);
	memcpy(th_obp4_dmg8,  p + 144U, 8U);
	memcpy(th_obp4_bk8,   p + 152U, 8U);
	memcpy(th_obp5_gbc8,  p + 160U, 8U);
	memcpy(th_obp5_bmk8,  p + 168U, 8U);
	th_loaded_id = tid;
}

static UINT8 th_hw_applied_id = 0xFFU;

void th_invalidate_hw_pals(void) __banked
{
	th_hw_applied_id = 0xFFU;
}

void th_apply_all_pals_b(void) __banked
{
	UINT8 tid = th_clamp_id(cfg_theme);
	const UINT8 *p = &S6_THEME_PACKS[(UINT16)tid * 176U];
	UINT8 half, i;

	th_sync_shadow();
	if (!(LCDC_REG & 0x80U))
	{
		BCPS_REG = 0x80U;
		OCPS_REG = 0x80U;
		for (i = 0U; i < 64U; i++)
		{
			BCPD_REG = p[i];
			OCPD_REG = p[(UINT8)(64U + i)];
		}
		th_hw_applied_id = tid;
		return;
	}
	if (th_hw_applied_id == tid)
		return;

	for (half = 0U; half < 2U; half++)
	{
		UINT8 base = (UINT8)(half << 5);
		wait_vbl_done();
		BCPS_REG = (UINT8)(0x80U | base);
		OCPS_REG = (UINT8)(0x80U | base);
		for (i = 0U; i < 32U; i++)
		{
			while ((STAT_REG & 2U) != 0U) {}
			BCPD_REG = p[(UINT8)(base + i)];
			OCPD_REG = p[(UINT8)(64U + base + i)];
		}
	}
	th_hw_applied_id = tid;
}

void th_fetch_dark_act_slice(UINT8 ti, UINT8 *dst170) __banked
{
	if (ti >= 4U) ti = 0U;
	memcpy(dst170, &S6_DARK_ACT_TABS[(UINT16)ti * 170U], 170U);
}

static void th_prep_live_in(UINT8 in_card)
{
	UINT8 raw170[170];
	UINT8 *gdma_tb = (UINT8 *)((((UINT16)s4_page_buf + 15U) & 0xFFF0U) + 1408U);
	UINT8 y, c;

	th_sync_shadow();
	memcpy(&s4_page_buf[1200], &S6_THEME_PACKS[(UINT16)th_loaded_id * 176U], 128U);
	if (in_card)
		memcpy(&s4_page_buf[1248], th_card8, 8U);
	s6_fetch_tab_slice((UINT8)((cfg_tab_vis[3] << 1) | 1U), raw170);

	if (cgb_mode)
	{
		for (y = 0U; y < 8U; y++)
		{
			for (c = 0U; c < 5U; c++)
			{
				UINT8 *d0 = &gdma_tb[(UINT8)((c << 4) + (y << 1))];
				const UINT8 *s0 = &raw170[(UINT8)(y * 10U + (c << 1))];
				d0[0]  = s0[0];  d0[1]  = s0[1];
				d0[80] = s0[80]; d0[81] = s0[81];
			}
		}
		th_vbl_commit_req   = 1U;
		th_hw_applied_id    = th_loaded_id;
	}
}

void th_prepare_live_set_switch(void) __banked
{
	th_prep_live_in(0U);
}

void th_prepare_live_popup_switch(void) __banked
{
	th_prep_live_in(1U);
}

void th_copy_theme_name(UINT8 tid, char *dst) __banked
{
	static const char * const names[ZH_THEME_COUNT] = {
		ZHS_TH_0, ZHS_TH_1, ZHS_TH_2, ZHS_TH_3, ZHS_TH_4, ZHS_TH_5
	};
	strcpy(dst, names[th_clamp_id(tid)]);
}

void wp_copy_mode_name(UINT8 m, char *dst) __banked
{
	static const char * const names[WP_MODE_COUNT] = {
		ZHS_VAL_OFF, ZHS_WPM_1, ZHS_WPM_2, ZHS_WPM_3, ZHS_WPM_4, ZHS_WPM_5
	};
	strcpy(dst, names[(m < WP_MODE_COUNT) ? m : 0U]);
}

void wp_copy_time_name(UINT8 t, char *dst) __banked
{
	static const char * const names[WP_TIME_COUNT] = {
		ZHS_VAL_OFF, ZHS_WPT_5, ZHS_WPT_10, ZHS_WPT_15, ZHS_WPT_30, ZHS_WPT_60
	};
	strcpy(dst, names[(t < WP_TIME_COUNT) ? t : 0U]);
}

void wp_copy_clk_name(UINT8 c, char *dst) __banked
{
	static const char * const names[WP_CLK_COUNT] = {
		ZHS_VAL_OFF, ZHS_WPC_1, ZHS_WPC_2, ZHS_WPC_3, ZHS_WPC_4, ZHS_WPC_5
	};
	strcpy(dst, names[(c < WP_CLK_COUNT) ? c : 1U]);
}

UINT16 wp_idle_threshold_frames(void) __banked
{
	static const UINT16 ftab[WP_TIME_COUNT] = {
		0U, 300U, 600U, 900U, 1800U, 3600U
	};
	if (!cgb_mode || cfg_wp_mode == 0U || cfg_wp_time == 0U || cfg_wp_time >= WP_TIME_COUNT) return 0U;
	return ftab[cfg_wp_time];
}

/* ============================================================================
   2. .ewp File Helper, Built-in / TF-Card Loader & PCF8563 RTC Reader
   ========================================================================== */

static UINT8 wp_up(UINT8 c)
{
	return (c >= 'a' && c <= 'z') ? (UINT8)(c - 0x20U) : c;
}

UINT8 wp_is_ewp_name(const UINT8 *fn) __banked
{
	UINT8 n = (UINT8)strlen((const char *)fn);
	if (n > 4U && fn[n - 4U] == '.' &&
	    wp_up(fn[n - 3U]) == 'E' &&
	    wp_up(fn[n - 2U]) == 'W' &&
	    wp_up(fn[n - 1U]) == 'P')
		return 1U;
	return 0U;
}

static UINT8 wp_unbcd(UINT8 x)
{
	return (UINT8)(((x) & 0x0FU) + (((x) >> 4) * 10U));
}

static void wp_read_rtc(UINT8 *dt)
{
	UINT8 y, m, d;
	static const UINT8 t[12] = { 0,3,2,5,0,3,5,1,4,6,2,4 };
	UINT16 yy, w;

	hw_set_page(A000Address_RTC);
	dt[0] = wp_unbcd(*((volatile UINT8 *)(Base_RTCbuffer + 9))   & 0x7FU);
	dt[1] = wp_unbcd(*((volatile UINT8 *)(Base_RTCbuffer + 0xA)) & 0x3FU);
	dt[2] = wp_unbcd(*((volatile UINT8 *)(Base_RTCbuffer + 0xB)) & 0x3FU);
	dt[4] = wp_unbcd(*((volatile UINT8 *)(Base_RTCbuffer + 0xD)) & 0x1FU);
	dt[5] = wp_unbcd(*((volatile UINT8 *)(Base_RTCbuffer + 0xE)));
	hw_set_page(A000Address_TF);

	if (dt[5] > 99U) dt[5] = 26U;
	if (dt[4] < 1U || dt[4] > 12U) dt[4] = 12U;
	if (dt[2] < 1U || dt[2] > 31U) dt[2] = 9U;
	if (dt[1] > 23U) dt[1] = 9U;
	if (dt[0] > 59U) dt[0] = 0U;

	y = dt[5]; m = dt[4]; d = dt[2];
	yy = (UINT16)(2000U + y);
	if (m < 3U) yy--;
	w = (UINT16)(yy + yy / 4U - yy / 100U + yy / 400U + t[m - 1U] + d);
	dt[3] = (UINT8)(w % 7U);
}

static void wp_load_builtin_sram30(UINT8 idx)
{
	if      (idx == 0U) wp_copy_rom_to_sram30_home(49U, WP_BUILTIN_0, 6192U);
	else if (idx == 1U) wp_copy_rom_to_sram30_home(49U, WP_BUILTIN_1, 6192U);
	else if (idx == 2U) wp_copy_rom_to_sram30_home(50U, WP_BUILTIN_2, 6192U);
	else                wp_copy_rom_to_sram30_home(50U, WP_BUILTIN_3, 6192U);
}

static UINT8 wp_load_sd_sram30(const char *fullpath)
{
	UINT16 off = 0U, got;
	UINT8 ok = 0U;

	if (!fullpath || !fullpath[0]) return 0U;
	hw_set_page(A000Address_TF);
	if (f_open_bank(&gfil, fullpath, FA_READ) != FR_OK)
		return 0U;

	while (off < 6192U)
	{
		UINT16 chunk = (UINT16)(6192U - off);
		if (chunk > 512U) chunk = 512U;
		hw_set_page(A000Address_TF);
		if (f_read_bank(&gfil, SD_buffer, chunk, &got) != FR_OK || got != chunk)
			break;
		hw_set_page(A000Address_SRAM);
		HW_BANK = WP_SRAM_BANK;
		memcpy((void *)(EWP_HDR_OFF + off), SD_buffer, chunk);
		off = (UINT16)(off + chunk);
	}
	hw_set_page(A000Address_TF);
	f_close_bank(&gfil);

	if (off == 6192U)
	{
		const UINT8 *hdr = (const UINT8 *)EWP_HDR_OFF;
		hw_set_page(A000Address_SRAM);
		HW_BANK = WP_SRAM_BANK;
		if (hdr[0] == 'E' && hdr[1] == 'W' && hdr[2] == 'P' && hdr[3] == '1')
			ok = 1U;
	}
	HW_BANK = 0U;
	hw_set_page(A000Address_TF);
	return ok;
}

/* ============================================================================
   3. 5-Style CGB OAM Hardware-Transparent Clock Compositor & Centered Toast
   ========================================================================== */

static void wp_put_asc10_col(UINT8 x, UINT8 y, char ch, UINT8 max_w, UINT8 col)
{
	UINT8 idx = (UINT8)((UINT8)ch - 0x20U);
	UINT8 r, c, b;
	if (idx >= 95U) idx = 0U;
	for (r = 0U; r < 10U; r++)
	{
		b = (UINT8)(S4_ASC10[(UINT16)idx * 10U + r] >> 2);
		for (c = 0U; c < 6U; c++)
		{
			if (((b >> (5U - c)) & 1U) && (UINT8)(x + c) < max_w)
				wp_grid_set((UINT8)(x + c), (UINT8)(y + r), col);
		}
	}
}

static void wp_put_hz10_col(UINT8 x, UINT8 y, UINT8 c1, UINT8 c2, UINT8 max_w, UINT8 col)
{
	UINT8 g20[20];
	UINT8 r, c;
	UINT16 w;
	if (!zh_fetch10(c1, c2, g20)) return;
	for (r = 0U; r < 10U; r++)
	{
		w = (((UINT16)g20[r * 2U] << 8) | g20[r * 2U + 1U]) >> 6;
		for (c = 0U; c < 10U; c++)
		{
			if (((w >> (9U - c)) & 1U) && (UINT8)(x + c) < max_w)
				wp_grid_set((UINT8)(x + c), (UINT8)(y + r), col);
		}
	}
}

static void wp_draw_str10_col(UINT8 x, UINT8 y, const char *s, UINT8 max_w, UINT8 col)
{
	UINT8 i = 0U, cx = x;
	while (s[i])
	{
		UINT8 b = (UINT8)s[i];
		if (b < 0x80U)
		{
			if ((UINT8)(cx + 6U) > max_w) break;
			wp_put_asc10_col(cx, y, (char)b, max_w, col);
			cx = (UINT8)(cx + 6U);
			i++;
		}
		else
		{
			if (!s[i + 1U] || (UINT8)(cx + 10U) > max_w) break;
			wp_put_hz10_col(cx, y, b, (UINT8)s[i + 1U], max_w, col);
			cx = (UINT8)(cx + 10U);
			i = (UINT8)(i + 2U);
		}
	}
}

static void wp_fmt_date_str(const UINT8 *dt, char *dbuf)
{
	static const char * const wdays[7] = {
		ZHS_WD_SUN, ZHS_WD_MON, ZHS_WD_TUE, ZHS_WD_WED, ZHS_WD_THU, ZHS_WD_FRI, ZHS_WD_SAT
	};
	const char *wd = wdays[dt[3] % 7U];
	dbuf[0] = (char)('0' + (dt[4] / 10U));
	dbuf[1] = (char)('0' + (dt[4] % 10U));
	dbuf[2] = '-';
	dbuf[3] = (char)('0' + (dt[2] / 10U));
	dbuf[4] = (char)('0' + (dt[2] % 10U));
	dbuf[5] = ' ';
	dbuf[6] = wd[0]; dbuf[7] = wd[1]; dbuf[8] = wd[2]; dbuf[9] = wd[3];
	dbuf[10] = 0;
}

static void wp_blit_u8_glyph(UINT8 x0, UINT8 y0, const UINT8 *rows, UINT8 w, UINT8 h, UINT8 col)
{
	UINT8 r, c, b;
	for (r = 0U; r < h; r++)
	{
		b = rows[r];
		for (c = 0U; c < w; c++)
		{
			if ((b >> (w - 1U - c)) & 1U)
				wp_grid_set((UINT8)(x0 + c), (UINT8)(y0 + r), col);
		}
	}
}

static void wp_blit_lock_digit(UINT8 x0, UINT8 y0, UINT8 d, UINT8 col)
{
	const UINT16 *rows = &WP_LOCK_9X15[(UINT8)(d * 15U)];
	UINT8 r, c;
	UINT16 w;
	for (r = 0U; r < 15U; r++)
	{
		w = rows[r];
		for (c = 0U; c < 9U; c++)
		{
			if ((w >> (8U - c)) & 1U)
				wp_grid_set((UINT8)(x0 + c), (UINT8)(y0 + r), col);
		}
	}
}

static void wp_row_set0_to3(UINT8 *rp, UINT8 x)
{
	UINT8 *p = &rp[(UINT8)(x >> 1)];
	if (x & 1U)
	{
		if ((*p & 0x03U) == 0U) *p |= 0x03U;
	}
	else
	{
		if ((*p & 0x30U) == 0U) *p |= 0x30U;
	}
}

/* Zero-multiply pointer-walk 8-connected 1px outliner (< 1 frame on SM83!) */
static void wp_outline_band(UINT8 x_min, UINT8 x_max, UINT8 y_min, UINT8 y_max,
                            UINT8 drop_shad, UINT8 bevel)
{
	UINT8 x, y;
	UINT8 bx_min = (UINT8)(x_min >> 1);
	UINT8 bx_max = (UINT8)((x_max + 1U) >> 1);
	UINT8 *rp = &s4_page_buf[(UINT16)y_min * WP_GRID_STRIDE];

	for (y = y_min; y < y_max; y++, rp += WP_GRID_STRIDE)
	{
		UINT8 has_up = (UINT8)(y > y_min);
		UINT8 has_dn = (UINT8)((UINT8)(y + 1U) < y_max);
		UINT8 *ru = rp - WP_GRID_STRIDE;
		UINT8 *rd = rp + WP_GRID_STRIDE;
		UINT8 bx;

		for (bx = bx_min; bx < bx_max; bx++)
		{
			UINT8 byte_v = rp[bx];
			UINT8 sub;
			if (byte_v == 0U) continue;
			for (sub = 0U; sub < 2U; sub++)
			{
				UINT8 v = sub ? (UINT8)(byte_v & 3U) : (UINT8)((byte_v >> 4) & 3U);
				if (v != 1U && v != 2U) continue;
				x = (UINT8)((bx << 1) + sub);
				if (x < x_min || x >= x_max) continue;

				if (x > x_min)
				{
					wp_row_set0_to3(rp, (UINT8)(x - 1U));
					if (has_up) wp_row_set0_to3(ru, (UINT8)(x - 1U));
					if (has_dn) wp_row_set0_to3(rd, (UINT8)(x - 1U));
				}
				if (has_up) wp_row_set0_to3(ru, x);
				if (has_dn) wp_row_set0_to3(rd, x);
				if ((UINT8)(x + 1U) < x_max)
				{
					wp_row_set0_to3(rp, (UINT8)(x + 1U));
					if (has_up) wp_row_set0_to3(ru, (UINT8)(x + 1U));
					if (has_dn) wp_row_set0_to3(rd, (UINT8)(x + 1U));
				}
				if (drop_shad)
				{
					if ((UINT8)(x + 1U) < x_max && (UINT8)(y + 2U) < y_max)
						wp_row_set0_to3(rd + WP_GRID_STRIDE, (UINT8)(x + 1U));
					if ((UINT8)(x + 2U) < x_max && has_dn)
						wp_row_set0_to3(rd, (UINT8)(x + 2U));
				}
			}
		}
	}
	if (bevel)
	{
		rp = &s4_page_buf[(UINT16)(y_min + 2U) * WP_GRID_STRIDE];
		for (y = (UINT8)(y_min + 2U); y < y_max; y++, rp += WP_GRID_STRIDE)
		{
			UINT8 bx;
			for (bx = bx_min; bx < bx_max; bx++)
			{
				if (rp[bx] == 0U) continue;
				for (x = (UINT8)(bx << 1); x < (UINT8)((bx << 1) + 2U); x++)
				{
					if (x < x_min || x >= x_max) continue;
					if (wp_grid_get(x, y) == 1U)
					{
						UINT8 below = ((UINT8)(y + 1U) < y_max) ? wp_grid_get(x, (UINT8)(y + 1U)) : 0U;
						if (below != 1U && below != 2U &&
						    wp_grid_get(x, (UINT8)(y - 1U)) == 1U &&
						    wp_grid_get(x, (UINT8)(y - 2U)) == 1U)
						{
							wp_grid_set(x, y, 2U);
						}
					}
				}
			}
		}
	}
}

static void wp_draw_rounded_pill(UINT8 x0, UINT8 y0, UINT8 w, UINT8 h, UINT8 fill_c, UINT8 border_c)
{
	UINT8 dx, dy;
	for (dy = 0U; dy < h; dy++)
	{
		for (dx = 0U; dx < w; dx++)
		{
			UINT8 is_b;
			if ((dx == 0U || dx == (UINT8)(w - 1U)) && (dy <= 1U || dy >= (UINT8)(h - 2U)))
				continue;
			if ((dy == 0U || dy == (UINT8)(h - 1U)) && (dx <= 1U || dx >= (UINT8)(w - 2U)))
				continue;
			is_b = (UINT8)(
				dx == 0U || dx == (UINT8)(w - 1U) || dy == 0U || dy == (UINT8)(h - 1U) ||
				(dx == 1U && (dy == 1U || dy == (UINT8)(h - 2U))) ||
				(dx == (UINT8)(w - 2U) && (dy == 1U || dy == (UINT8)(h - 2U)))
			);
			wp_grid_set((UINT8)(x0 + dx), (UINT8)(y0 + dy), is_b ? border_c : fill_c);
		}
	}
}

/* Pack one 8x16 sprite at grid origin (gx0, gy0) into dst32 and register in wp_oam_stage[slot] */
static void wp_emit_spr8x16(UINT8 slot, UINT8 gx0, UINT8 gy0, UINT8 scr_x, UINT8 scr_y, UINT8 obp_id)
{
	UINT8 *dst;
	const UINT8 *rp = &s4_page_buf[(UINT16)gy0 * WP_GRID_STRIDE + (UINT8)(gx0 >> 1)];
	UINT8 py, j, lo, hi, bv;

	hw_set_page(A000Address_SRAM);
	HW_BANK = WP_SRAM_BANK;
	dst = (UINT8 *)(EWP_CARD_TILE + ((UINT16)slot << 5));

	for (py = 0U; py < 16U; py++, rp += WP_GRID_STRIDE)
	{
		lo = 0U; hi = 0U;
		for (j = 0U; j < 4U; j++)
		{
			bv = rp[j];
			lo = (UINT8)((lo << 2) | ((bv & 0x10U) ? 2U : 0U) | (bv & 1U));
			hi = (UINT8)((hi << 2) | ((bv & 0x20U) ? 2U : 0U) | ((bv & 2U) ? 1U : 0U));
		}
		*dst++ = lo;
		*dst++ = hi;
	}

	wp_oam_stage[slot].y    = (UINT8)(scr_y + 16U);
	wp_oam_stage[slot].x    = (UINT8)(scr_x + 8U);
	wp_oam_stage[slot].tile = (UINT8)(0x60U + (slot << 1));
	wp_oam_stage[slot].prop = (UINT8)(S_BANK | (obp_id & 7U));
}

/* Build off-screen OAM + SRAM30 8x16 sprite tiles for active clock style (0..5); returns sprite count */
static UINT8 wp_stage_clock_sprites(UINT8 style, const UINT8 *dt)
{
	UINT8 h0 = (UINT8)(dt[1] / 10U), h1 = (UINT8)(dt[1] % 10U);
	UINT8 m0 = (UINT8)(dt[0] / 10U), m1 = (UINT8)(dt[0] % 10U);
	char dbuf[14];
	UINT8 slot = 0U, c, b;

	memset(wp_oam_stage, 0, 160U);
	if (!cgb_mode || style == 0U || style >= WP_CLK_COUNT)
		return 0U;

	memset(s4_page_buf, 0, 32U * WP_GRID_STRIDE);
	wp_fmt_date_str(dt, dbuf);

	if (style == 1U)
	{
		/* Style 1: 无框描边锁屏大字 (Centered top x0=48, y0=9, 8x2 = 16 sprites) */
		wp_blit_lock_digit(9U,  1U, h0, 1U);
		wp_blit_lock_digit(20U, 1U, h1, 1U);
		wp_grid_set(31U, 4U, 1U);  wp_grid_set(32U, 4U, 1U);
		wp_grid_set(31U, 5U, 1U);  wp_grid_set(32U, 5U, 1U);
		wp_grid_set(31U, 10U, 1U); wp_grid_set(32U, 10U, 1U);
		wp_grid_set(31U, 11U, 1U); wp_grid_set(32U, 11U, 1U);
		wp_blit_lock_digit(35U, 1U, m0, 1U);
		wp_blit_lock_digit(46U, 1U, m1, 1U);
		wp_outline_band(0U, 64U, 0U, 19U, 1U, 1U);

		wp_draw_str10_col(4U, 20U, dbuf, 62U, 1U);
		wp_outline_band(0U, 64U, 19U, 32U, 0U, 0U);

		for (b = 0U; b < 2U; b++)
			for (c = 0U; c < 8U; c++)
				wp_emit_spr8x16(slot++, (UINT8)(c << 3), (UINT8)(b << 4),
				                (UINT8)(48U + (c << 3)), (UINT8)(9U + (b << 4)), 0U);
	}
	else if (style == 2U)
	{
		/* Style 2: 极简胶囊角标 (No icon, no yellow! 60x14 rounded pill at x0=92..151, y0=6..19) */
		char tbuf[8];
		wp_draw_rounded_pill(2U, 0U, 60U, 14U, 1U, 3U);
		wp_draw_str10_col(6U, 2U, dbuf + 6, 30U, 2U); /* "周X" in pure white */
		tbuf[0] = (char)('0' + h0);
		tbuf[1] = (char)('0' + h1);
		tbuf[2] = ':';
		tbuf[3] = (char)('0' + m0);
		tbuf[4] = (char)('0' + m1);
		tbuf[5] = 0;
		wp_draw_str10_col(30U, 2U, tbuf, 60U, 2U);    /* "HH:MM" in pure white */

		for (c = 0U; c < 8U; c++)
			wp_emit_spr8x16(slot++, (UINT8)(c << 3), 0U, (UINT8)(90U + (c << 3)), 6U, 0U);
	}
	else if (style == 3U)
	{
		/* Style 3: 复古双叶机械翻页钟 (Top-right twin flip cards + stroked date, 8x2 = 16 sprites) */
		UINT8 hx;
		wp_draw_rounded_pill(11U, 0U, 21U, 17U, 1U, 3U);
		wp_blit_u8_glyph(14U, 3U, &WP_FLIP_7X11[(UINT8)(h0 * 11U)], 7U, 11U, 2U);
		wp_blit_u8_glyph(22U, 3U, &WP_FLIP_7X11[(UINT8)(h1 * 11U)], 7U, 11U, 2U);
		for (hx = 12U; hx <= 30U; hx++)
			if (wp_grid_get(hx, 8U) == 1U || hx == 12U || hx == 30U)
				wp_grid_set(hx, 8U, 3U);

		wp_draw_rounded_pill(38U, 0U, 21U, 17U, 1U, 3U);
		wp_blit_u8_glyph(41U, 3U, &WP_FLIP_7X11[(UINT8)(m0 * 11U)], 7U, 11U, 2U);
		wp_blit_u8_glyph(49U, 3U, &WP_FLIP_7X11[(UINT8)(m1 * 11U)], 7U, 11U, 2U);
		for (hx = 39U; hx <= 57U; hx++)
			if (wp_grid_get(hx, 8U) == 1U || hx == 39U || hx == 57U)
				wp_grid_set(hx, 8U, 3U);

		/* Outlined colon dots between cards (x=34..35, y=5..6 & 11..12) */
		for (hx = 0U; hx < 2U; hx++)
		{
			UINT8 cy = hx ? 11U : 5U;
			wp_grid_set(34U, (UINT8)(cy - 1U), 3U); wp_grid_set(35U, (UINT8)(cy - 1U), 3U);
			wp_grid_set(34U, (UINT8)(cy + 2U), 3U); wp_grid_set(35U, (UINT8)(cy + 2U), 3U);
			wp_grid_set(33U, cy, 3U); wp_grid_set(36U, cy, 3U);
			wp_grid_set(33U, (UINT8)(cy + 1U), 3U); wp_grid_set(36U, (UINT8)(cy + 1U), 3U);
			wp_grid_set(34U, cy, 2U); wp_grid_set(35U, cy, 2U);
			wp_grid_set(34U, (UINT8)(cy + 1U), 2U); wp_grid_set(35U, (UINT8)(cy + 1U), 2U);
		}

		wp_draw_str10_col(3U, 19U, dbuf, 61U, 2U);
		wp_outline_band(0U, 64U, 18U, 32U, 0U, 0U);

		for (b = 0U; b < 2U; b++)
			for (c = 0U; c < 8U; c++)
				wp_emit_spr8x16(slot++, (UINT8)(c << 3), (UINT8)(b << 4),
				                (UINT8)(93U + (c << 3)), (UINT8)(7U + (b << 4)), 0U);
	}
	else if (style == 4U)
	{
		/* Style 4: 左下双层纯白短分割线角标 (No yellow! x0=5, y0=108, 8x2 = 16 sprites) */
		UINT8 lx;
		wp_blit_u8_glyph(2U,  1U, &WP_MED_8X12[(UINT8)(h0 * 12U)], 8U, 12U, 1U);
		wp_blit_u8_glyph(11U, 1U, &WP_MED_8X12[(UINT8)(h1 * 12U)], 8U, 12U, 1U);
		wp_grid_set(21U, 3U, 1U); wp_grid_set(22U, 3U, 1U);
		wp_grid_set(21U, 4U, 1U); wp_grid_set(22U, 4U, 1U);
		wp_grid_set(21U, 8U, 1U); wp_grid_set(22U, 8U, 1U);
		wp_grid_set(21U, 9U, 1U); wp_grid_set(22U, 9U, 1U);
		wp_blit_u8_glyph(24U, 1U, &WP_MED_8X12[(UINT8)(m0 * 12U)], 8U, 12U, 1U);
		wp_blit_u8_glyph(33U, 1U, &WP_MED_8X12[(UINT8)(m1 * 12U)], 8U, 12U, 1U);

		/* Pure crisp white 58px short divider line (yellow completely removed!) */
		for (lx = 1U; lx <= 58U; lx++)
			wp_grid_set(lx, 17U, 1U);

		wp_draw_str10_col(2U, 21U, dbuf, 60U, 1U);
		wp_outline_band(0U, 64U, 0U, 32U, 0U, 0U);

		for (b = 0U; b < 2U; b++)
			for (c = 0U; c < 8U; c++)
				wp_emit_spr8x16(slot++, (UINT8)(c << 3), (UINT8)(b << 4),
				                (UINT8)(5U + (c << 3)), (UINT8)(108U + (b << 4)), 0U);
	}
	else if (style == 5U)
	{
		/* Style 5: 底线刻度 + 左下透明时间 (10 BL sprites + etched ty=15 BG hairline, 0 corners/dot) */
		UINT8 k;
		wp_blit_u8_glyph(1U,  2U, &WP_BOLD_6X10[(UINT8)(h0 * 10U)], 6U, 10U, 1U);
		wp_blit_u8_glyph(8U,  2U, &WP_BOLD_6X10[(UINT8)(h1 * 10U)], 6U, 10U, 1U);
		wp_grid_set(15U, 4U, 1U); wp_grid_set(16U, 4U, 1U);
		wp_grid_set(15U, 5U, 1U); wp_grid_set(16U, 5U, 1U);
		wp_grid_set(15U, 8U, 1U); wp_grid_set(16U, 8U, 1U);
		wp_grid_set(15U, 9U, 1U); wp_grid_set(16U, 9U, 1U);
		wp_blit_u8_glyph(18U, 2U, &WP_BOLD_6X10[(UINT8)(m0 * 10U)], 6U, 10U, 1U);
		wp_blit_u8_glyph(25U, 2U, &WP_BOLD_6X10[(UINT8)(m1 * 10U)], 6U, 10U, 1U);

		for (k = 0U; k < 5U; k++)
			wp_put_asc10_col((UINT8)(34U + k * 5U), 2U, dbuf[k], 60U, 2U);
		wp_put_hz10_col(59U, 2U, (UINT8)dbuf[6], (UINT8)dbuf[7], 79U, 1U);
		wp_put_hz10_col(69U, 2U, (UINT8)dbuf[8], (UINT8)dbuf[9], 79U, 1U);
		wp_outline_band(0U, 80U, 0U, 16U, 0U, 0U);

		for (c = 0U; c < 10U; c++)
			wp_emit_spr8x16(slot++, (UINT8)(c << 3), 0U, (UINT8)(5U + (c << 3)), 128U, 0U);
	}

	HW_BANK = 0U;
	hw_set_page(A000Address_TF);
	return slot;
}

/* Build 16B-aligned 320B etched glass scale hairline for BG row ty=15 (Style 5) into s4_page_buf */
static UINT8 *wp_stage_ty15_etched_wram(void)
{
	UINT8 *buf320 = (UINT8 *)(((UINT16)s4_page_buf + 15U) & 0xFFF0U);
	const UINT8 *pals = (const UINT8 *)EWP_PAL_OFF;
	const UINT8 *atts = (const UINT8 *)EWP_ATTRS_OFF;
	UINT8 tx, c, x;

	hw_set_page(A000Address_SRAM);
	HW_BANK = WP_SRAM_BANK;
	memcpy(buf320, (const void *)(EWP_TILES_OFF + 4800U), 320U);

	for (tx = 0U; tx < 20U; tx++)
	{
		UINT8 pid = (UINT8)(atts[300U + tx] & 7U);
		UINT8 c_hi = 0U, c_lo = 0U;
		UINT8 best_hi = 0U, best_lo = 255U;
		UINT8 *tile = &buf320[(UINT16)tx << 4];

		for (c = 0U; c < 4U; c++)
		{
			UINT8 poff = (UINT8)((pid << 3) + (c << 1));
			UINT16 rgb = ((UINT16)pals[poff + 1U] << 8) | pals[poff];
			UINT8 r5 = (UINT8)(rgb & 31U);
			UINT8 g5 = (UINT8)((rgb >> 5) & 31U);
			UINT8 b5 = (UINT8)((rgb >> 10) & 31U);
			UINT8 lum = (UINT8)((r5 << 1) + (g5 << 2) + g5 + b5);
			if (lum >= best_hi) { best_hi = lum; c_hi = c; }
			if (lum <= best_lo) { best_lo = lum; c_lo = c; }
		}

		for (c = 0U; c < 8U; c++)
		{
			UINT8 mask;
			x = (UINT8)((tx << 3) + c);
			if (x < 6U || x > 153U) continue;
			mask = (UINT8)(0x80U >> c);
			/* py=6 (y=126): c_hi */
			if (c_hi & 1U) tile[12] |= mask; else tile[12] &= (UINT8)~mask;
			if (c_hi & 2U) tile[13] |= mask; else tile[13] &= (UINT8)~mask;
			/* py=7 (y=127): c_lo shadow */
			if (c_lo & 1U) tile[14] |= mask; else tile[14] &= (UINT8)~mask;
			if (c_lo & 2U) tile[15] |= mask; else tile[15] &= (UINT8)~mask;
			/* Pure clean continuous divider line (y=126..127), ticks completely removed! */
		}
	}
	HW_BANK = 0U;
	hw_set_page(A000Address_TF);
	return buf320;
}

/* Centered 10x2 BG Toast ("已设为待机画报") at tx=5..14, ty=8..9 (y=64..79, disjoint from all clocks!) */
static void wp_stage_toast_sram30(const char *msg10, UINT8 is_dark)
{
	UINT8 i = 0U, w = 0U, x0, ty, tx, py, b, lo, hi, v;
	UINT8 bcol = is_dark ? 2U : 3U;
	UINT8 *dst;

	memset(s4_page_buf, 0x11, 16U * WP_GRID_STRIDE);
	wp_draw_rounded_pill(0U, 0U, 80U, 16U, 0U, bcol);
	while (msg10[i])
	{
		if ((UINT8)msg10[i] < 0x80U) { w = (UINT8)(w + 6U); i++; }
		else { w = (UINT8)(w + 10U); i = (UINT8)(i + 2U); }
	}
	x0 = (w < 76U) ? (UINT8)((80U - w) >> 1) : 2U;
	wp_draw_str10_col(x0, 3U, msg10, 78U, 3U);

	hw_set_page(A000Address_SRAM);
	HW_BANK = WP_SRAM_BANK;
	dst = (UINT8 *)EWP_CARD_TILE;
	for (ty = 0U; ty < 2U; ty++)
	{
		for (tx = 0U; tx < 10U; tx++)
		{
			for (py = 0U; py < 8U; py++)
			{
				lo = 0U; hi = 0U;
				for (b = 0U; b < 8U; b++)
				{
					v = wp_grid_get((UINT8)((tx << 3) + b), (UINT8)((ty << 3) + py));
					if (v & 1U) lo |= (UINT8)(0x80U >> b);
					if (v & 2U) hi |= (UINT8)(0x80U >> b);
				}
				*dst++ = lo;
				*dst++ = hi;
			}
		}
	}
	HW_BANK = 0U;
	hw_set_page(A000Address_TF);
}

/* ============================================================================
   4. VBlank-Safe 1-Frame Atomic Committers (0 Mode-3 VRAM/Pal/OAM Violations!)
   ========================================================================== */

static void wp_wait_vbl_di(void)
{
	while (LY_REG >= 143U) {}
	while (LY_REG < 143U) {}
	__asm__("di");
	while (LY_REG < 144U) {}
}

/* 1-Frame Atomic VBlank Switch/Update for ALL 6 Clock Modes (Styles 1..5 & 0=Hidden) */
static void wp_commit_clk_vbl(UINT8 new_style, UINT8 old_style, UINT8 spr_cnt)
{
	UINT8 *ty15_wram = (UINT8 *)0;
	const UINT8 *obp_p = &WP_CLK_OBP[(UINT16)new_style << 4];
	UINT8 i;

	if (cgb_mode && new_style == 5U)
		ty15_wram = wp_stage_ty15_etched_wram();

	hw_set_page(A000Address_SRAM);
	HW_BANK = WP_SRAM_BANK;

	{
		UINT8 *wspr  = (UINT8 *)((((UINT16)s4_page_buf + 15U) & 0xFFF0U) + 384U);
		UINT8 *wty15 = wspr + 640U;
		UINT16 bsrc  = (UINT16)ty15_wram;
		if (cgb_mode)
		{
			if (new_style != 0U && spr_cnt > 0U)
				memcpy(wspr, (const void *)EWP_CARD_TILE, (UINT16)spr_cnt << 5);
			if (old_style == 5U && new_style != 5U)
			{
				memcpy(wty15, (const void *)(EWP_TILES_OFF + 4800U), 320U);
				bsrc = (UINT16)wty15;
			}
		}
		while (LY_REG >= 120U) {}
		memcpy(shadow_OAM, wp_oam_stage, 160U);
		wp_wait_vbl_di();
		refresh_OAM();

		if (cgb_mode)
		{
			if (new_style != 0U && spr_cnt > 0U)
			{
				OCPS_REG = 0x80U;
				for (i = 0U; i < 16U; i++)
					OCPD_REG = obp_p[i];
				VBK_REG   = 1U;
				HDMA1_REG = (UINT8)((UINT16)wspr >> 8);
				HDMA2_REG = (UINT8)((UINT16)wspr);
				HDMA3_REG = 0x06U;
				HDMA4_REG = 0x00U;
				HDMA5_REG = (UINT8)((spr_cnt << 1) - 1U);
			}
			if (new_style == 5U || old_style == 5U)
			{
				VBK_REG   = 1U;
				HDMA1_REG = (UINT8)(bsrc >> 8);
				HDMA2_REG = (UINT8)(bsrc & 0xFFU);
				HDMA3_REG = 0x0BU;
				HDMA4_REG = 0xC0U;
				HDMA5_REG = 19U;
			}
			VBK_REG = 0U;
		}
	}

	IF_REG &= (UINT8)~0x03U;
	__asm__("ei");

	HW_BANK = 0U;
	hw_set_page(A000Address_TF);
}

/* 1-Frame VBlank Blit/Restore for Centered 10x2 BG Toast at tx=5..14, ty=8..9 (VRAM0) */
static void wp_vbl_blit_toast_center(UINT8 show_toast)
{
	UINT8 *abuf = (UINT8 *)((((UINT16)s4_page_buf + 15U) & 0xFFF0U) + 1344U);
	UINT16 gsrc0, gsrc1;
	UINT16 vdst0 = (UINT16)(0x8000U + (165U << 4));
	UINT16 vdst1 = (UINT16)(0x8000U + (185U << 4));
	UINT8 r, c;

	hw_set_page(A000Address_SRAM);
	HW_BANK = WP_SRAM_BANK;

	memset(abuf, 0, 64U);
	for (r = 0U; r < 2U; r++)
	{
		UINT16 row_ti = (UINT16)(8U + r) * 20U;
		for (c = 0U; c < 20U; c++)
		{
			UINT8 pal = (((const UINT8 *)EWP_ATTRS_OFF)[row_ti + c] & 7U);
			if (show_toast && c >= 5U && c < 15U)
				pal = 7U;
			abuf[((UINT16)r << 5) + c] = pal;
		}
	}
	gsrc0 = show_toast ? EWP_CARD_TILE          : (UINT16)(EWP_TILES_OFF + (165U << 4));
	gsrc1 = show_toast ? (EWP_CARD_TILE + 160U) : (UINT16)(EWP_TILES_OFF + (185U << 4));
	{
		UINT8 *wt0 = (UINT8 *)((((UINT16)s4_page_buf + 15U) & 0xFFF0U) + 640U);
		memcpy(wt0, (const void *)gsrc0, 160U);
		memcpy(wt0 + 160U, (const void *)gsrc1, 160U);
		gsrc0 = (UINT16)wt0;
		gsrc1 = (UINT16)(wt0 + 160U);
	}

	wp_wait_vbl_di();
	VBK_REG   = 0U;
	HDMA1_REG = (UINT8)(gsrc0 >> 8); HDMA2_REG = (UINT8)gsrc0;
	HDMA3_REG = (UINT8)((vdst0 >> 8) & 0x1FU); HDMA4_REG = (UINT8)vdst0; HDMA5_REG = 9U;
	HDMA1_REG = (UINT8)(gsrc1 >> 8); HDMA2_REG = (UINT8)gsrc1;
	HDMA3_REG = (UINT8)((vdst1 >> 8) & 0x1FU); HDMA4_REG = (UINT8)vdst1; HDMA5_REG = 9U;
	if (cgb_mode)
	{
		VBK_REG   = 1U;
		HDMA1_REG = (UINT8)((UINT16)abuf >> 8); HDMA2_REG = (UINT8)((UINT16)abuf);
		HDMA3_REG = 0x19U; HDMA4_REG = 0x00U; HDMA5_REG = 3U; /* 0x9900..0x993F */
		VBK_REG   = 0U;
	}
	IF_REG &= (UINT8)~0x03U;
	__asm__("ei");

	HW_BANK = 0U;
	hw_set_page(A000Address_TF);
}

/* ============================================================================
   v8.1 Hardware RGB555 Smooth Black-Fade & LCDC.7=1 Zero-Violation VBlank Engine
   - Never clears LCDC.7 on CGB -> 0 white-flash frames on GBC/GBA/FPGA!
   - All VRAM reads/writes, palette commits, and OAM DMAs strictly in LY=144..151
   - Full 360-tile APA + 576B Attrs + 160B OAM snapshotted in SRAM Bank 14
     (preserves SRAM Bank 31 search filter & fades full populated list back in!)
   ========================================================================== */

#define WP_BAK_BANK      S6_SCR_CACHE_BANK /* SRAM Bank 14 (0xA000..0xB95F) */
#define WP_BAK_TILES     0xA000U           /* 5,760 B (0xA000..0xB67F) */
#define WP_BAK_ATTRS     0xB680U           /*   576 B (0xB680..0xB8BF) */
#define WP_BAK_OAM       0xB8C0U           /*   160 B (0xB8C0..0xB95F) */

static void wp_scale_rgb555_buf(const UINT8 *src, UINT8 *dst, UINT8 nbytes, UINT8 lvl)
{
	UINT8 i;
	if (lvl == 0U)
	{
		memset(dst, 0, nbytes);
		return;
	}
	if (lvl >= 8U)
	{
		memcpy(dst, src, nbytes);
		return;
	}
	for (i = 0U; i < nbytes; i = (UINT8)(i + 2U))
	{
		UINT16 w = (UINT16)src[i] | ((UINT16)src[(UINT8)(i + 1U)] << 8);
		UINT8 r5 = (UINT8)(((UINT8)((UINT8)(w & 31U) * lvl)) >> 3);
		UINT8 g5 = (UINT8)(((UINT8)((UINT8)((w >> 5) & 31U) * lvl)) >> 3);
		UINT8 b5 = (UINT8)(((UINT8)((UINT8)((w >> 10) & 31U) * lvl)) >> 3);
		UINT16 sw = (UINT16)r5 | ((UINT16)g5 << 5) | ((UINT16)b5 << 10);
		dst[i]              = (UINT8)sw;
		dst[(UINT8)(i + 1U)] = (UINT8)(sw >> 8);
	}
}

static const UINT8 *s_wp_pptr;
static void wp_blast_bcpd64_asm(void) __naked
{
	__asm
	ld	a, (_s_wp_pptr)
	ld	l, a
	ld	a, (_s_wp_pptr + 1)
	ld	h, a
	ld	a, #0x80
	ldh	(#0x68), a
	ld	b, #16
00001$:
	ld	a, (hl+)
	ldh	(#0x69), a
	ld	a, (hl+)
	ldh	(#0x69), a
	ld	a, (hl+)
	ldh	(#0x69), a
	ld	a, (hl+)
	ldh	(#0x69), a
	dec	b
	jr	NZ, 00001$
	ret
	__endasm;
}

static void wp_blast_ocpd64_asm(void) __naked
{
	__asm
	ld	a, (_s_wp_pptr)
	ld	l, a
	ld	a, (_s_wp_pptr + 1)
	ld	h, a
	ld	a, #0x80
	ldh	(#0x6A), a
	ld	b, #16
00002$:
	ld	a, (hl+)
	ldh	(#0x6B), a
	ld	a, (hl+)
	ldh	(#0x6B), a
	ld	a, (hl+)
	ldh	(#0x6B), a
	ld	a, (hl+)
	ldh	(#0x6B), a
	dec	b
	jr	NZ, 00002$
	ret
	__endasm;
}

static void wp_commit_pal128_vbl(const UINT8 *bgp64, const UINT8 *obp64)
{
	s_wp_pptr = bgp64;
	wp_wait_vbl_di();
	if (IE_REG & LCD_IFLAG)
	{
		LCDC_REG |= 0x10U;
		LYC_REG   = 72U;
	}
	wp_blast_bcpd64_asm();
	s_wp_pptr = obp64;
	wp_blast_ocpd64_asm();
	IF_REG &= (UINT8)~0x03U;
	sys_time++;
	__asm__("ei");
}

static void wp_fade_pal128(const UINT8 *target_bgp64, const UINT8 *target_obp64,
                           UINT8 dir_in, UINT8 fast_4step, UINT8 abort_on_key, UINT8 *aborted_out)
{
	static const UINT8 dmg_lut[5] = { 0xFFU, 0xFEU, 0xF9U, 0xE4U, 0xE4U };
	UINT8 s_bgp[64], s_obp[64];
	UINT8 step, nsteps = fast_4step ? 4U : 8U;

	if (aborted_out) *aborted_out = 0U;
	if (!cgb_mode)
	{
		for (step = 1U; step <= 4U; step++)
		{
			UINT8 idx = dir_in ? step : (UINT8)(4U - step);
			UINT8 pv  = dmg_lut[idx];
			wait_vbl_done();
			BGP_REG  = pv;
			OBP0_REG = pv;
			OBP1_REG = pv;
		}
		return;
	}

	s6_bot_pal_mute = 1U;
	for (step = 1U; step <= nsteps; step++)
	{
		UINT8 lvl;
		if (dir_in)
			lvl = fast_4step ? (UINT8)(step << 1) : step;
		else
			lvl = fast_4step ? (UINT8)((4U - step) << 1) : (UINT8)(8U - step);

		if (abort_on_key && !dir_in && joypad() != 0U)
		{
			s6_bot_pal_mute = 0U;
			wp_commit_pal128_vbl(target_bgp64, target_obp64);
			if (aborted_out) *aborted_out = 1U;
			return;
		}
		wp_scale_rgb555_buf(target_bgp64, s_bgp, 64U, lvl);
		wp_scale_rgb555_buf(target_obp64, s_obp, 64U, lvl);
		if (dir_in && step == nsteps)
			s6_bot_pal_mute = 0U;
		wp_commit_pal128_vbl(s_bgp, s_obp);
		if (!fast_4step)
		{
			wait_vbl_done();
			if (abort_on_key && !dir_in && joypad() != 0U)
			{
				s6_bot_pal_mute = 0U;
				wp_commit_pal128_vbl(target_bgp64, target_obp64);
				if (aborted_out) *aborted_out = 1U;
				return;
			}
		}
	}
	if (dir_in)
		s6_bot_pal_mute = 0U;
}

static void wp_build_ui_pal128(UINT8 has_card, UINT8 *bgp64, UINT8 *obp64)
{
	const UINT8 *tp = &S6_THEME_PACKS[(UINT16)th_clamp_id(cfg_theme) * 176U];
	th_sync_shadow();
	memcpy(bgp64, tp, 64U);
	memcpy(obp64, tp + 64U, 64U);
	if (s6_in_book_mode && !has_card)
	{
		memcpy(&bgp64[48], th_book8, 8U);
		memcpy(&bgp64[26], th_book8, 2U);
		memcpy(&bgp64[34], th_book8, 2U);
		memcpy(&obp64[40], th_obp5_bmk8, 8U);
	}
	else if (has_card)
	{
		memcpy(&bgp64[48], th_card8, 8U);
	}
}

static void wp_build_ewp_pal128(UINT8 clk_style, UINT8 *bgp64, UINT8 *obp64)
{
	UINT8 prev_b = HW_BANK;
	hw_set_page(A000Address_SRAM);
	HW_BANK = WP_SRAM_BANK;
	memcpy(bgp64, (const void *)EWP_PAL_OFF, 64U);
	HW_BANK = prev_b;
	memset(obp64, 0, 64U);
	memcpy(obp64, &WP_CLK_OBP[(UINT16)((clk_style < WP_CLK_COUNT) ? clk_style : 0U) << 4], 16U);
}

static UINT16 s_wp_rv_src;
static UINT16 s_wp_rv_dst;
static UINT16 s_wp_rv_chunks16;

/* Fast HBlank-edge (2B/line) + VBlank (16B/burst) SM83 ASM VRAM reader (~0.20s for 6.3KB, 0 mode3_vram!) */
static void wp_vram_read_asm(void) __naked
{
	__asm
	ld	a, (_s_wp_rv_src)
	ld	l, a
	ld	a, (_s_wp_rv_src + 1)
	ld	h, a
	ld	a, (_s_wp_rv_dst)
	ld	e, a
	ld	a, (_s_wp_rv_dst + 1)
	ld	d, a
00010$:
	ld	a, (_s_wp_rv_chunks16)
	ld	c, a
	ld	a, (_s_wp_rv_chunks16 + 1)
	or	a, c
	ret	Z

	; Fast VBlank path: when LY in 144..151, copy 16 bytes in 85 M-cycles (<0.8 scanline)!
	ldh	a, (#0x44)
	sub	a, #144
	cp	a, #8
	jr	NC, 00020$
	di
	ldh	a, (#0x44)
	sub	a, #144
	cp	a, #8
	jr	NC, 00019$
	ld	b, #8
00015$:
	ld	a, (hl+)
	ld	(de), a
	inc	de
	ld	a, (hl+)
	ld	(de), a
	inc	de
	dec	b
	jr	NZ, 00015$
	ei
	jr	00030$
00019$:
	ei

00020$:
	; HBlank falling-edge path: copy 8 x 2B across 8 Mode-3 -> Mode-0 transitions (11 MC <= 21 MC min HBlank!)
	ld	b, #8
00021$:
	ldh	a, (#0x44)
	sub	a, #144
	cp	a, #8
	jr	C, 00022$
	; Wait for Mode 3 first
00023$:
	ldh	a, (#0x41)
	and	a, #0x03
	cp	a, #0x03
	jr	NZ, 00021$
	di
00024$:
	ldh	a, (#0x41)
	and	a, #0x03
	jr	NZ, 00024$
	ld	a, (hl+)
	ld	(de), a
	inc	de
	ld	a, (hl+)
	ld	(de), a
	inc	de
	ei
	dec	b
	jr	NZ, 00021$
	jr	00030$

00022$:
	; Reached VBlank mid-chunk: finish remaining (b * 2) bytes safely in early VBlank!
	di
00025$:
	ld	a, (hl+)
	ld	(de), a
	inc	de
	ld	a, (hl+)
	ld	(de), a
	inc	de
	dec	b
	jr	NZ, 00025$
	ei

00030$:
	ld	a, (_s_wp_rv_chunks16)
	sub	a, #1
	ld	(_s_wp_rv_chunks16), a
	ld	a, (_s_wp_rv_chunks16 + 1)
	sbc	a, #0
	ld	(_s_wp_rv_chunks16 + 1), a
	jr	00010$
	__endasm;
}

static void wp_vram_read_vbl_safe(UINT16 vsrc, UINT8 *dst, UINT16 len, UINT8 vbk)
{
	s_wp_rv_src      = vsrc;
	s_wp_rv_dst      = (UINT16)dst;
	s_wp_rv_chunks16 = (UINT16)(len >> 4);
	VBK_REG          = vbk;
	wp_vram_read_asm();
	VBK_REG          = 0U;
}

/* Stream `n_blocks * 16B` to VRAM (`vbk=0/1`) via <=72-block (1,152B = 5.05-scanline @ 1x) VBlank GDMA! */
static void wp_gdma_stream_vbl(UINT16 src, UINT16 dst, UINT16 n_blocks, UINT8 vbk)
{
	UINT8 *aw = (UINT8 *)((((UINT16)s4_page_buf + 15U) & 0xFFF0U) + 1408U);
	UINT8 in_sram = (UINT8)(src >= 0xA000U && src < 0xC000U);
	while (n_blocks != 0U)
	{
		UINT8 max_c = in_sram ? 16U : 72U;
		UINT8 chunk = (n_blocks > (UINT16)max_c) ? max_c : (UINT8)n_blocks;
		UINT16 gsrc = src;
		if (in_sram)
		{
			memcpy(aw, (const void *)src, (UINT16)chunk << 4);
			gsrc = (UINT16)aw;
		}
		wp_wait_vbl_di();
		VBK_REG   = vbk;
		HDMA1_REG = (UINT8)(gsrc >> 8);
		HDMA2_REG = (UINT8)gsrc;
		HDMA3_REG = (UINT8)((dst >> 8) & 0x1FU);
		HDMA4_REG = (UINT8)dst;
		HDMA5_REG = (UINT8)(chunk - 1U);
		VBK_REG   = 0U;
		IF_REG   &= (UINT8)~0x03U;
		sys_time++;
		__asm__("ei");
		src      = (UINT16)(src + ((UINT16)chunk << 4));
		dst      = (UINT16)(dst + ((UINT16)chunk << 4));
		n_blocks = (UINT16)(n_blocks - chunk);
	}
}

/* Load full 360-tile .ewp + active OAM clock style under pitch-black LCDC.7=1 fade! */
static UINT8 wp_present_sram30_full(UINT8 clk_style, const UINT8 *rtc_dt, UINT8 save_shell)
{
	UINT8 ui_bgp[64], ui_obp[64], ewp_bgp[64], ewp_obp[64];
	UINT8 spr_cnt, ty, tx, aborted = 0U;
	UINT8 *ty15_wram = (UINT8 *)0;

	/* 1. Smooth RGB555 Fade-Out of current UI screen to #000000 (when save_shell != 0;
	      for save_shell == 0 <-/-> poster flip, caller already faded old poster to #000000!) */
	if (save_shell != 0U)
	{
		wp_build_ui_pal128((UINT8)(save_shell == 2U), ui_bgp, ui_obp);
		wp_fade_pal128(ui_bgp, ui_obp, 0U, 0U, (UINT8)(save_shell == 1U), &aborted);
		if (aborted)
		{
			HW_BANK = 0U;
			hw_set_page(A000Address_TF);
			return 0U;
		}
	}

	spr_cnt = wp_stage_clock_sprites(clk_style, rtc_dt);
	if (cgb_mode && clk_style == 5U)
		ty15_wram = wp_stage_ty15_etched_wram();

	if (!cgb_mode)
	{
		/* Monochrome DMG/GBP fallback */
		hw_set_page(A000Address_SRAM);
		wp_wait_vbl_di();
		LCDC_REG &= (UINT8)~0x80U;
		IE_REG   &= (UINT8)~LCD_IFLAG;
		if (save_shell != 0U)
		{
			HW_BANK = WP_BAK_BANK;
			VBK_REG = 0U;
			memcpy((void *)WP_BAK_TILES, (const void *)0x8100U, 5760U);
			memcpy((void *)WP_BAK_OAM, shadow_OAM, 160U);
		}
		HW_BANK = WP_SRAM_BANK;
		memcpy((void *)0x8000U, (const void *)EWP_TILES_OFF, 3840U);
		for (ty = 0U; ty < 18U; ty++)
		{
			for (tx = 0U; tx < 20U; tx++)
			{
				UINT16 ti = (UINT16)ty * 20U + tx;
				*((volatile UINT8 *)(0x9800U + ((UINT16)ty << 5) + tx)) =
					(ty < 12U) ? (UINT8)ti : (UINT8)(0x80U + (ti - 240U));
			}
		}
		memcpy(shadow_OAM, wp_oam_stage, 160U);
		memcpy((void *)0xFE00U, shadow_OAM, 160U);
		SCX_REG  = 0U;
		SCY_REG  = 0U;
		BGP_REG  = 0xFFU;
		OBP0_REG = 0xFFU;
		LCDC_REG = 0x91U;
		IF_REG   = 0U;
		__asm__("ei");
		wp_fade_pal128((const UINT8 *)0, (const UINT8 *)0, 1U, (UINT8)(save_shell == 0U), 0U, (UINT8 *)0);
		HW_BANK = 0U;
		hw_set_page(A000Address_TF);
		return 1U;
	}

	/* 2. CGB Pitch-Black Swap (LCDC.7 stays 1 throughout -> 0 white flash, 0 Mode-3 violations!) */
	wp_wait_vbl_di();
	IE_REG  &= (UINT8)~LCD_IFLAG;
	LCDC_REG = 0x95U; /* LCDC.7=1, BG=$8000, sprites hidden while swapping */
	IF_REG  &= (UINT8)~0x03U;
	sys_time++;
	__asm__("ei");

	if (save_shell != 0U)
	{
		hw_set_page(A000Address_SRAM);
		HW_BANK = WP_BAK_BANK;
		wp_vram_read_vbl_safe(0x8100U, (UINT8 *)WP_BAK_TILES, 5760U, 0U);
		wp_vram_read_vbl_safe(0x9800U, (UINT8 *)WP_BAK_ATTRS,  576U, 1U);
		memcpy((void *)WP_BAK_OAM, shadow_OAM, 160U);
	}
	memcpy(shadow_OAM, wp_oam_stage, 160U);

	hw_set_page(A000Address_SRAM);
	HW_BANK = WP_SRAM_BANK;
	wp_gdma_stream_vbl(EWP_TILES_OFF,         0x8000U, 240U, 0U);
	wp_gdma_stream_vbl(EWP_TILES_OFF + 3840U, 0x8800U, 120U, 1U);
	if (clk_style == 5U && ty15_wram)
		wp_gdma_stream_vbl((UINT16)ty15_wram, 0x8BC0U, 20U, 1U);
	if (spr_cnt > 0U)
		wp_gdma_stream_vbl(EWP_CARD_TILE, 0x8600U, (UINT16)(spr_cnt << 1), 1U);

	/* Stage 32x18 tilemap & CGB attributes in 16B-aligned WRAM & blast via VBlank GDMA (0 mode3_vram!) */
	{
		UINT8 *mb0 = (UINT8 *)(((UINT16)s4_page_buf + 15U) & 0xFFF0U);
		UINT8 *mb1 = mb0 + 576U;
		memset(mb0, 0, 1152U);
		for (ty = 0U; ty < 18U; ty++)
		{
			UINT16 ti  = (UINT16)ty * 20U;
			UINT16 ro  = (UINT16)ty << 5;
			UINT8  vb  = (ty >= 12U) ? 0x08U : 0x00U;
			for (tx = 0U; tx < 20U; tx++, ti++)
			{
				mb0[ro + tx] = (ty < 12U) ? (UINT8)ti : (UINT8)(0x80U + (ti - 240U));
				mb1[ro + tx] = (UINT8)((((const UINT8 *)EWP_ATTRS_OFF)[ti] & 7U) | vb);
			}
		}
		wp_gdma_stream_vbl((UINT16)mb0, 0x9800U, 36U, 0U);
		wp_gdma_stream_vbl((UINT16)mb1, 0x9800U, 36U, 1U);
	}

	wp_wait_vbl_di();
	SCX_REG  = 0U;
	SCY_REG  = 0U;
	refresh_OAM();
	LCDC_REG = 0x97U;
	IF_REG  &= (UINT8)~0x03U;
	sys_time++;
	__asm__("ei");

	/* 3. Smooth RGB555 Fade-In from #000000 to full 32-color .ewp + clock OBP! */
	wp_build_ewp_pal128(clk_style, ewp_bgp, ewp_obp);
	wp_fade_pal128(ewp_bgp, ewp_obp, 1U, (UINT8)(save_shell == 0U), 0U, (UINT8 *)0);

	HW_BANK = 0U;
	hw_set_page(A000Address_TF);
	return 1U;
}

static void wp_restore_full_apa_sram14(UINT8 mode_kind, UINT8 clk_style)
{
	UINT8 ewp_bgp[64], ewp_obp[64], ui_bgp[64], ui_obp[64];
	UINT8 *z256 = (UINT8 *)(((UINT16)s4_page_buf + 15U) & 0xFFF0U);
	UINT8 ty, tx;

	/* 1. Crisp 4-step Fast Wake RGB555 Fade-Out from poster to #000000 (~0.07s) */
	wp_build_ewp_pal128(clk_style, ewp_bgp, ewp_obp);
	wp_fade_pal128(ewp_bgp, ewp_obp, 0U, 1U, 0U, (UINT8 *)0);

	th_sync_shadow();
	if (!cgb_mode)
	{
		hw_set_page(A000Address_SRAM);
		HW_BANK = WP_BAK_BANK;
		wp_wait_vbl_di();
		LCDC_REG &= (UINT8)~0x80U;
		VBK_REG = 0U;
		for (ty = 0U; ty < 18U; ty++)
		{
			UINT8 t0 = (UINT8)(16U + (UINT8)((UINT16)ty * 20U));
			for (tx = 0U; tx < 20U; tx++)
				*((volatile UINT8 *)(0x9800U + ((UINT16)ty << 5) + tx)) = (UINT8)(t0 + tx);
		}
		memset((void *)0x8000U, 0, 256U);
		memcpy((void *)0x8100U, (const void *)WP_BAK_TILES, 5760U);
		memcpy(shadow_OAM, (const void *)WP_BAK_OAM, 160U);
		memcpy((void *)0xFE00U, shadow_OAM, 160U);
		BGP_REG  = 0xFFU;
		OBP0_REG = 0xFFU;
		OBP1_REG = 0xFFU;
		LYC_REG   = 72U;
		STAT_REG |= 0x40U;
		LCDC_REG  = 0x97U;
		IF_REG    = 0U;
		IE_REG   |= (UINT8)(VBL_IFLAG | LCD_IFLAG);
		__asm__("ei");
		wp_fade_pal128((const UINT8 *)0, (const UINT8 *)0, 1U, 1U, 0U, (UINT8 *)0);
		HW_BANK = 0U;
		hw_set_page(A000Address_TF);
		if (mode_kind != 2U)
		{
			s6_list_cache_inv_b();
			s6_wide_cache_inv_b();
		}
		return;
	}

	/* 2. CGB Pitch-Black Full APA Screen Restore (LCDC.7 stays 1 throughout!) */
	wp_wait_vbl_di();
	LCDC_REG = 0x95U;
	IF_REG  &= (UINT8)~0x03U;
	sys_time++;
	__asm__("ei");

	memset(z256, 0, 576U);
	for (ty = 0U; ty < 18U; ty++)
	{
		UINT16 ro = (UINT16)ty << 5;
		UINT8  t0 = (UINT8)(16U + (UINT8)((UINT16)ty * 20U));
		for (tx = 0U; tx < 20U; tx++)
			z256[ro + tx] = (UINT8)(t0 + tx);
	}
	wp_gdma_stream_vbl((UINT16)z256, 0x9800U, 36U, 0U);

	memset(z256, 0, 256U);
	wp_gdma_stream_vbl((UINT16)z256, 0x8000U, 16U, 0U);

	hw_set_page(A000Address_SRAM);
	HW_BANK = WP_BAK_BANK;
	wp_gdma_stream_vbl(WP_BAK_TILES, 0x8100U, 360U, 0U);
	wp_gdma_stream_vbl(WP_BAK_ATTRS, 0x9800U,  36U, 1U);
	memcpy(shadow_OAM, (const void *)WP_BAK_OAM, 160U);
	HW_BANK = 0U;
	hw_set_page(A000Address_TF);
	s6_load_vram_sprites();

	wp_wait_vbl_di();
	LYC_REG   = 72U;
	STAT_REG |= 0x40U;
	LCDC_REG  = 0x97U;
	refresh_OAM();
	IF_REG    = 0U;
	IE_REG   |= (UINT8)(VBL_IFLAG | LCD_IFLAG);
	sys_time++;
	__asm__("ei");

	/* 3. Crisp 4-step Fast Wake RGB555 Fade-In of full populated APA screen (~0.07s) */
	wp_build_ui_pal128((UINT8)(mode_kind == 2U), ui_bgp, ui_obp);
	wp_fade_pal128(ui_bgp, ui_obp, 1U, 1U, 0U, (UINT8 *)0);

	HW_BANK = 0U;
	hw_set_page(A000Address_TF);
	if (mode_kind != 2U)
	{
		s6_list_cache_inv_b();
		s6_wide_cache_inv_b();
	}
}

/* ============================================================================
   5. Interactive Full-Screen Viewer Loop (Preview Mode & Standby Screensaver)
   ========================================================================== */

static void wp_build_entry_fullpath(UINT16 idx, char *out, UINT8 max_len)
{
	const char *nm;
	UINT16 clen, nlen;

	extern void s6_resolve_open_name_b(UINT16 entry_idx, char *out_name) __banked;
	char resolved_nm[252];
	s6_resolve_open_name_b(idx, resolved_nm);
	nm = resolved_nm;

	clen = (UINT16)strlen(currentpath);
	nlen = (UINT16)strlen(nm);
	if (clen == 1U && currentpath[0] == '/')
	{
		if ((UINT16)(1U + nlen) >= max_len) { out[0] = 0; }
		else { out[0] = '/'; strcpy(out + 1, nm); }
	}
	else
	{
		if ((UINT16)(clen + 1U + nlen) >= max_len) { out[0] = 0; }
		else { strcpy(out, currentpath); out[clen] = '/'; strcpy(out + clen + 1U, nm); }
	}
	HW_BANK = 0U;
	hw_set_page(A000Address_TF);
}

static UINT16 wp_step_ewp_in_folder(UINT16 cur_idx, INT8 dir_step)
{
	UINT16 step, cand = cur_idx;
	if (game_folder_total <= 1U) return cur_idx;

	for (step = 0U; step < game_folder_total; step++)
	{
		if (dir_step > 0)
			cand = ((UINT16)(cand + 1U) < game_folder_total) ? (UINT16)(cand + 1U) : 0U;
		else
			cand = (cand > 0U) ? (UINT16)(cand - 1U) : (UINT16)(game_folder_total - 1U);

		hw_set_page(A000Address_SRAM);
		HW_BANK = (UINT8)(Folder_sram_bank + (UINT8)(cand / Num_perBank));
		if (pFilename_buffer[cand % Num_perBank].fattrib != AM_DIR &&
		    wp_is_ewp_name(pFilename_buffer[cand % Num_perBank].filename))
		{
			HW_BANK = 0U;
			hw_set_page(A000Address_TF);
			return cand;
		}
	}
	HW_BANK = 0U;
	hw_set_page(A000Address_TF);
	return cur_idx;
}

static void wp_run_loop(UINT8 mode_kind, UINT16 cur_idx)
{
	UINT8 is_sd_browser = (UINT8)(mode_kind == 1U);
	UINT8 rtc_dt[6];
	UINT8 last_min, is_dark, clk_style, keys, spr_cnt;
	UINT8 toast_timer = 0U;

	wp_read_rtc(rtc_dt);
	last_min = rtc_dt[0];

	hw_set_page(A000Address_SRAM);
	HW_BANK = WP_SRAM_BANK;
	is_dark = (((const UINT8 *)EWP_HDR_OFF)[4] & 1U) ? 1U : 0U;
	HW_BANK = 0U;
	hw_set_page(A000Address_TF);

	clk_style = (cfg_wp_clk < WP_CLK_COUNT) ? cfg_wp_clk : 1U;
	if (!wp_present_sram30_full(clk_style, rtc_dt, (mode_kind == 2U) ? 2U : 1U))
	{
		pad_take();
		return;
	}
	pad_take();

	while (1)
	{
		wait_vbl_done();

		if (toast_timer > 0U)
		{
			toast_timer--;
			if (toast_timer == 0U)
				wp_vbl_blit_toast_center(0U);
		}

		/* Live minute tick check every 32 frames */
		if (((UINT8)sys_time & 0x1FU) == 0U && clk_style != 0U)
		{
			wp_read_rtc(rtc_dt);
			if (rtc_dt[0] != last_min)
			{
				last_min = rtc_dt[0];
				spr_cnt = wp_stage_clock_sprites(clk_style, rtc_dt);
				wp_commit_clk_vbl(clk_style, clk_style, spr_cnt);
			}
		}

		keys = pad_menu();
		if (!keys) continue;

		/* SELECT: 1-Frame atomic cycle across 1(锁屏大字)->2(极简胶囊)->3(机械翻页)->4(左下角标)->5(底线刻度)->0(关闭)->1 */
		if (keys & J_SELECT)
		{
			UINT8 old_st = clk_style;
			clk_style = (clk_style >= 1U && clk_style < 5U) ? (UINT8)(clk_style + 1U) : ((clk_style == 5U) ? 0U : 1U);
			cfg_wp_clk = clk_style;
			cfg_changed(CFG_OTHER);

			if (clk_style != 0U)
			{
				wp_read_rtc(rtc_dt);
				last_min = rtc_dt[0];
			}
			spr_cnt = wp_stage_clock_sprites(clk_style, rtc_dt);
			wp_commit_clk_vbl(clk_style, old_st, spr_cnt);
			continue;
		}

		if (is_sd_browser)
		{
			if (keys & J_B)
				break;

			/* START (or A): Set current TF card .ewp as active Standby Wallpaper & persist to /EZGB.CFG! */
			if (keys & (J_START | J_A))
			{
				if (wp_full_path[0] && strlen(wp_full_path) <= WPPATH_MAX)
				{
					cfg_wppath_set_home(wp_full_path);
					cfg_wp_mode = 5U;
					cfg_changed(CFG_OTHER);
					cfg_flush();

					wp_stage_toast_sram30(ZHS_WP_SET_OK, is_dark);
					wp_vbl_blit_toast_center(1U);
					toast_timer = 75U;
				}
				continue;
			}

			/* LEFT / RIGHT: Flip directly to previous / next .ewp wallpaper with smooth 4-step black fade! */
			if (keys & (J_LEFT | J_RIGHT))
			{
				UINT16 next_i = wp_step_ewp_in_folder(cur_idx, (keys & J_RIGHT) ? 1 : -1);
				if (next_i != cur_idx)
				{
					UINT8 old_bgp[64], old_obp[64];
					wp_build_ewp_pal128(clk_style, old_bgp, old_obp);
					wp_fade_pal128(old_bgp, old_obp, 0U, 1U, 0U, (UINT8 *)0);
					wp_build_entry_fullpath(next_i, wp_full_path, WP_FULLPATH_CAP);
					if (wp_load_sd_sram30(wp_full_path))
					{
						cur_idx = next_i;
						toast_timer = 0U;
						wp_read_rtc(rtc_dt);
						last_min = rtc_dt[0];
						hw_set_page(A000Address_SRAM);
						HW_BANK = WP_SRAM_BANK;
						is_dark = (((const UINT8 *)EWP_HDR_OFF)[4] & 1U) ? 1U : 0U;
						HW_BANK = 0U;
						hw_set_page(A000Address_TF);
						(void)wp_present_sram30_full(clk_style, rtc_dt, 0U);
						pad_take();
					}
					else
					{
						wp_build_entry_fullpath(cur_idx, wp_full_path, WP_FULLPATH_CAP);
						(void)wp_load_sd_sram30(wp_full_path);
						wp_fade_pal128(old_bgp, old_obp, 1U, 1U, 0U, (UINT8 *)0);
						pad_take();
					}
				}
				continue;
			}
		}
		else
		{
			/* Standby / Settings Preview Mode: ANY non-SELECT key wakes immediately back to list/settings! */
			break;
		}
	}

	wp_restore_full_apa_sram14(mode_kind, clk_style);
	th_hw_applied_id = th_loaded_id;
	pad_take();
}

UINT8 wp_view_sd_idx(UINT16 real_idx) __banked
{
	UINT8 is_ewp;
	hw_set_page(A000Address_SRAM);
	HW_BANK = (UINT8)(Folder_sram_bank + (UINT8)(real_idx / Num_perBank));
	is_ewp = wp_is_ewp_name(pFilename_buffer[real_idx % Num_perBank].filename);
	HW_BANK = 0U;
	hw_set_page(A000Address_TF);

	if (!is_ewp) return 0U;
	if (!cgb_mode) return 1U;

	wp_build_entry_fullpath(real_idx, wp_full_path, WP_FULLPATH_CAP);
	if (!wp_load_sd_sram30(wp_full_path))
	{
		UINT8 bad_msg[20];
		strcpy((char *)bad_msg, ZHS_WP_BAD);
		s4_card_toast(bad_msg, (const UINT8 *)0);
		delay(500);
		s4_shell_invalidate();
		return 1U;
	}

	wp_run_loop(1U, real_idx);
	return 1U;
}

static void wp_load_active_poster(void)
{
	if (cfg_wp_mode == 5U && cfg_wppath_has_home())
	{
		cfg_wppath_get_home(wp_full_path);
		if (wp_full_path[0] && wp_load_sd_sram30(wp_full_path))
			return;
	}
	if (cfg_wp_mode >= 1U && cfg_wp_mode <= 4U)
		wp_load_builtin_sram30((UINT8)(cfg_wp_mode - 1U));
	else
		wp_load_builtin_sram30(0U);
}

void wp_read_rtc_b(UINT8 *dt6) __banked
{
	wp_read_rtc(dt6);
}

void wp_load_active_sram30_b(void) __banked
{
	wp_load_active_poster();
}

void th_fetch_theme_pack128_b(UINT8 *dst128) __banked
{
	memcpy(dst128, &S6_THEME_PACKS[(UINT16)th_clamp_id(cfg_theme) * 176U], 128U);
}

void wp_vram_read_sram_b(UINT8 sram_bank, UINT16 vsrc, UINT16 dst, UINT16 len, UINT8 vbk) __banked
{
	hw_set_page(A000Address_SRAM);
	HW_BANK = sram_bank;
	wp_vram_read_vbl_safe(vsrc, (UINT8 *)dst, len, vbk);
	HW_BANK = 0U;
	hw_set_page(A000Address_TF);
}

UINT8 wp_stage_music_clock_sram14_b(UINT8 style, const UINT8 *dt6, UINT8 build_ty15) __banked
{
	UINT8 spr_cnt;
	/* Preserve s4_page_buf[1088..1599] AND SRAM30 0xB840..0xBA3F (16-col viz cache + piano roll) in SRAM Bank 12! */
	hw_set_page(A000Address_SRAM);
	HW_BANK = WP_SRAM_BANK;
	memcpy(s4_page_buf, (const void *)EWP_CARD_TILE, 512U);
	HW_BANK = 12U;
	memcpy((void *)0xBA00U, s4_page_buf, 512U);
	memcpy((void *)0xBC00U, &s4_page_buf[1088], 512U);
	HW_BANK = 0U;
	hw_set_page(A000Address_TF);

	if (build_ty15 && cgb_mode && style == 5U)
	{
		UINT8 *ty15 = wp_stage_ty15_etched_wram();
		hw_set_page(A000Address_SRAM);
		HW_BANK = S6_SCR_CACHE_BANK;
		memcpy((void *)0xBAE0U, ty15, 320U);
		HW_BANK = 0U;
		hw_set_page(A000Address_TF);
	}

	spr_cnt = wp_stage_clock_sprites(style, dt6);
	hw_set_page(A000Address_SRAM);
	HW_BANK = WP_SRAM_BANK;
	if (spr_cnt > 0U)
		memcpy(s4_page_buf, (const void *)EWP_CARD_TILE, (UINT16)spr_cnt << 5);
	HW_BANK = S6_SCR_CACHE_BANK;
	if (spr_cnt > 0U)
		memcpy((void *)0xB840U, s4_page_buf, (UINT16)spr_cnt << 5);
	memcpy((void *)0xBA40U, wp_oam_stage, 160U);
	memcpy((void *)0xB830U, &WP_CLK_OBP[(UINT16)((style < WP_CLK_COUNT) ? style : 0U) << 4], 16U);
	HW_BANK = 12U;
	memcpy(s4_page_buf, (const void *)0xBA00U, 512U);
	memcpy(&s4_page_buf[1088], (const void *)0xBC00U, 512U);
	HW_BANK = WP_SRAM_BANK;
	memcpy((void *)EWP_CARD_TILE, s4_page_buf, 512U);
	HW_BANK = 0U;
	hw_set_page(A000Address_TF);
	((void)0);
	return spr_cnt;
}

void wp_preview_active(void) __banked
{
	if (!cgb_mode) return;
	wp_load_active_poster();
	wp_run_loop(2U, 0U);
}

void wp_enter_standby(void) __banked
{
	UINT8 w;
	if (!cgb_mode || cfg_wp_mode == 0U) return;
	wp_load_active_poster();
	wp_run_loop(0U, 0U);
	for (w = 0U; w < 24U && joypad(); w++)
		wait_vbl_done();
	pad_take();
}

extern UINT8 s4_wide_lcol[10];
extern UINT8 s4_wide_rcol[10];
UINT16 s6_expand_card_slot384_b(UINT8 slot) __banked
{
	const UINT8 *sr;
	UINT8 *dst;
	UINT8 lcol, rcol, sy, c;
	if (s4_wide_rcol[slot] == 0xFEU)
		return (UINT16)&s4_page_buf[1088];
	sr   = &s4_page_buf[(UINT16)slot * 216U];
	dst  = &s4_page_buf[768];
	lcol = s4_wide_lcol[slot];
	rcol = s4_wide_rcol[slot];
	for (sy = 0U; sy < 12U; sy++, sr += 18U)
	{
		for (c = 0U; c < 16U; c++)
		{
			UINT8 m = sr[(UINT8)(c + 1U)];
			UINT8 col = (c < 8U) ? lcol : rcol;
			UINT8 p1 = m;
			UINT8 p0 = cgb_mode ? ((col == 2U) ? (UINT8)(~m) : 0xFFU)
			                    : ((col == 2U) ? 0x00U : m);
			if (c == 0U)  { p0 |= 0x80U; p1 |= 0x80U; }
			if (c == 15U) { p0 |= 0x01U; p1 |= 0x01U; }
			*dst++ = p0;
			*dst++ = p1;
		}
	}
	return (UINT16)&s4_page_buf[768];
}


