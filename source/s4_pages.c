/* ============================================================================
   s4_pages.c  -  EZ-Flash Junior v7.0 Settings Tab [设置], Consolidated 5-Row
                  [主题设置] Modal Dialog, 10px Clock Editor & System Info (Bank 4)
   - Zero-Slowdown Full-Page Off-Screen WRAM Staging for BOTH 标准 (8-row 12px)
     and 小 (9-row 10px) modes, matching File List's instant 1-frame scroll!
   - Consolidated [主题设置] popup dialog (5 rows visible at once, zero scroll)
     with 1-frame live theme switching & [ST] full-screen poster preview!
   ========================================================================== */

#include <gb/gb.h>
#include <gb/drawing.h>
#include <string.h>

#pragma bank 4

#include "ezgb_hw.h"
#include "main.h"
#include "RTC.h"
#include "ezcfg.h"
#include "plays.h"
#include "ui_zh.h"
#include "s4_assets.h"
#include "zh_str.h"
#include "s4_pages.h"
#include "theme_wp.h"
void v8_about_card_b(void) __banked;

extern TCHAR currentpath_temp[MAX_path_len];
extern UINT8 Save_new_SAVE_b(UINT32 filesize) __banked;

#define S4_SET_COUNT   17U

#define SET_R_CLOCK    0U
#define SET_R_RECFAV   1U
#define SET_R_FONTSIZE 2U
#define SET_R_THEME    3U
#define SET_R_HOMEDIR  4U
#define SET_R_TABORD   5U
#define SET_R_MUSICWP  6U
#define SET_R_AUTOSAVE 7U
#define SET_R_CLEAN    8U
#define SET_R_FLAUNCH  9U
#define SET_R_FGAME    10U
#define SET_R_PLAYS    11U
#define SET_R_DAILY    12U
#define SET_R_RTCSD    13U
#define SET_R_SKIP     14U
#define SET_R_SGB      15U
#define SET_R_ABOUT    16U

extern void  v9_format_tabord_preview_b(char *out26) __banked;
extern UINT8 v9_tab_order_popup_b(void) __banked;

#define UNBCD_B(x) ((UINT8)(((x) & 0x0FU) + (((x) >> 4) * 10U)))
#define TO_BCD(x)  ((UINT8)((((x) / 10U) << 4) + ((x) % 10U)))

static UINT8 wbuf[54];


static void s4p_put2(char *p, UINT8 v)
{
	p[0] = (char)('0' + (UINT8)(v / 10U));
	p[1] = (char)('0' + (UINT8)(v % 10U));
}

static char s4p_hex1(UINT8 v)
{
	return (char)((v < 10U) ? ('0' + v) : ('A' - 10U + v));
}



static void s4p_read_rtc(UINT8 *dt)
{
	hw_set_page(A000Address_RTC);
	dt[0] = UNBCD_B(*((volatile UINT8 *)(Base_RTCbuffer + 8))   & 0x7FU);
	dt[1] = UNBCD_B(*((volatile UINT8 *)(Base_RTCbuffer + 9))   & 0x7FU);
	dt[2] = UNBCD_B(*((volatile UINT8 *)(Base_RTCbuffer + 0xA)) & 0x3FU);
	dt[3] = UNBCD_B(*((volatile UINT8 *)(Base_RTCbuffer + 0xB)) & 0x3FU);
	dt[4] = *((volatile UINT8 *)(Base_RTCbuffer + 0xC)) & 0x07U;
	dt[5] = UNBCD_B(*((volatile UINT8 *)(Base_RTCbuffer + 0xD)) & 0x1FU);
	dt[6] = UNBCD_B(*((volatile UINT8 *)(Base_RTCbuffer + 0xE)));
	hw_set_page(A000Address_TF);

	if (dt[6] > 99U) dt[6] = 26U;
	if (dt[5] < 1U || dt[5] > 12U) dt[5] = 1U;
	if (dt[3] < 1U || dt[3] > 31U) dt[3] = 1U;
	if (dt[2] > 23U) dt[2] = 0U;
	if (dt[1] > 59U) dt[1] = 0U;
	if (dt[0] > 59U) dt[0] = 0U;
}

static UINT8 s4p_days_in_month(UINT8 yr, UINT8 mo)
{
	static const UINT8 dim[13] = { 0,31,28,31,30,31,30,31,31,30,31,30,31 };
	if (mo < 1U || mo > 12U) return 31U;
	if (mo == 2U && (yr & 3U) == 0U) return 29U;
	return dim[mo];
}

static UINT8 s4p_weekday(UINT8 yr, UINT8 mo, UINT8 d)
{
	static const UINT8 t[12] = { 0,3,2,5,0,3,5,1,4,6,2,4 };
	UINT16 y = (UINT16)(2000U + yr);
	UINT16 w;
	if (mo < 3U) y--;
	w = (UINT16)(y + y / 4U - y / 100U + y / 400U + t[mo - 1U] + d);
	return (UINT8)((w % 7U) + 1U);
}

static void s4p_write_rtc(const UINT8 *dt)
{
	UINT8 cfg_t[7];

	hw_set_page(A000Address_RTC);
	*((volatile UINT8 *)(Base_RTCbuffer + 8))   = TO_BCD(dt[0]);
	*((volatile UINT8 *)(Base_RTCbuffer + 9))   = TO_BCD(dt[1]);
	*((volatile UINT8 *)(Base_RTCbuffer + 0xA)) = TO_BCD(dt[2]);
	*((volatile UINT8 *)(Base_RTCbuffer + 0xB)) = TO_BCD(dt[3]);
	*((volatile UINT8 *)(Base_RTCbuffer + 0xC)) = s4p_weekday(dt[6], dt[5], dt[3]);
	*((volatile UINT8 *)(Base_RTCbuffer + 0xD)) = TO_BCD(dt[5]);
	*((volatile UINT8 *)(Base_RTCbuffer + 0xE)) = TO_BCD(dt[6]);
	HW_BEGIN();
	HW_RTC_PAGE = 1;
	HW_END();
	hw_set_page(A000Address_TF);

	cfg_t[0] = dt[0]; cfg_t[1] = dt[1]; cfg_t[2] = dt[2];
	cfg_t[3] = dt[3]; cfg_t[4] = 1U;    cfg_t[5] = dt[5]; cfg_t[6] = dt[6];
	cfg_timeset(cfg_t);
}

/* ============================================================================
   Centered 10px 2px-Rounded Modal Toast, Alert & Boot RTC/Save Cards (x=16..143)
   ========================================================================== */


static void s4p_stage_center_w10(UINT8 slot, const UINT8 *str, UINT8 col)
{
	UINT16 tw;
	UINT8 tx;
	if (!str) return;
	s4_wide_colors(slot, col, col);
	tw = s4_text10_width(str);
	tx = (tw < 120U) ? (UINT8)(80U - (UINT8)(tw >> 1)) : 20U;
	s4_wide_text10(slot, tx, str, 141U);
}

void s4_card_toast(const UINT8 *s1, const UINT8 *s2) __banked
{
	if (s2)
	{
		s4_wide_begin(2U);
		s4p_stage_center_w10(0U, s1, 3U);
		s4p_stage_center_w10(1U, s2, 2U);
		s6_card_ys[0] = 55U;
		s6_card_ys[1] = 71U;
		s6_overlay_card(48U, 92U, 0xFFU, 2U, 0U, 0U);
	}
	else
	{
		s4_wide_begin(1U);
		s4p_stage_center_w10(0U, s1, 3U);
		s6_card_ys[0] = 64U;
		s6_overlay_card(54U, 86U, 0xFFU, 1U, 0U, 0U);
	}
}

void s4_card_alert_a(const UINT8 *s1, const UINT8 *s2) __banked
{
	UINT8 ok_buf[8], i;

	s4_wide_begin(3U);
	s4p_stage_center_w10(0U, s1, 3U);
	if (s2) s4p_stage_center_w10(1U, s2, 3U);
	for (i = 0U; ZHS_BTN_OK[i]; i++) ok_buf[i] = (UINT8)ZHS_BTN_OK[i];
	ok_buf[i] = 0U;
	s4p_stage_center_w10(2U, ok_buf, 3U);

	s6_card_ys[0] = 44U;
	s6_card_ys[1] = 60U;
	s6_card_ys[2] = 86U;
	s6_overlay_card_ex(34U, 107U, 80U, 3U, 0U, 0U, S4_BAR_ABOUT, 1U, 1U);

	pad_take();
	while (!(pad_take() & (J_A | J_B))) wait_vbl_done();
}

static void s4p_fmt_dt_pair(const UINT8 *t, UINT8 is_hex, char *d_out, char *t_out)
{
	UINT8 i, v;
	for (i = 0U; i < 3U; i++)
	{
		v = t[i];
		if (is_hex)
		{
			d_out[i * 3U]     = s4p_hex1((UINT8)(v >> 4));
			d_out[i * 3U + 1] = s4p_hex1((UINT8)(v & 0x0FU));
		}
		else
		{
			s4p_put2(&d_out[i * 3U], v);
		}
		d_out[i * 3U + 2] = '-';

		v = t[3U + i];
		if (is_hex)
		{
			t_out[i * 3U]     = s4p_hex1((UINT8)(v >> 4));
			t_out[i * 3U + 1] = s4p_hex1((UINT8)(v & 0x0FU));
		}
		else
		{
			s4p_put2(&t_out[i * 3U], v);
		}
		t_out[i * 3U + 2] = ':';
	}
	d_out[8] = 0;
	t_out[8] = 0;
}

static void s4p_stage_str10(UINT8 slot, UINT8 x, const char *s, UINT8 x_limit);
static void s4p_stage_header10(const char *s);

UINT8 s4_boot_rtc_prompt(const UINT8 *chip_raw, const UINT8 *sd_rtc) __banked
{
	char d_str[10], t_str[10], ln[20];
	UINT8 keys;

	s4_wide_begin(5U);
	s4p_stage_header10(ZHS_RTC_TITLE);

	s4p_fmt_dt_pair(chip_raw, 1U, d_str, t_str);
	strcpy(ln, d_str); strcat(ln, " "); strcat(ln, t_str);
	s4_wide_colors(1U, 2U, 2U);
	s4p_stage_str10(1U, 18U, ZHS_RTC_CHIP, 40U);
	s4p_stage_str10(1U, 40U, ln, 142U);

	s4p_fmt_dt_pair(sd_rtc, 0U, d_str, t_str);
	strcpy(ln, d_str); strcat(ln, " "); strcat(ln, t_str);
	s4_wide_colors(2U, 3U, 3U);
	s4p_stage_str10(2U, 18U, ZHS_RTC_SD, 40U);
	s4p_stage_str10(2U, 40U, ln, 142U);

	s4_wide_colors(4U, 3U, 2U);
	s4p_stage_str10(4U, 34U, ZHS_BTN_A_RES,  82U);
	s4p_stage_str10(4U, 94U, ZHS_BTN_B_SKIP, 138U);
	s4_sub_commit(4U, 0U, 0U, 0U, 0U, S4_BAR_ABOUT, 1U, 1U);

	while (joypad() & (J_A | J_B)) wait_vbl_done();
	pad_take();
	while (1)
	{
		wait_vbl_done();
		keys = pad_take();
		if (keys & (J_A | J_B)) break;
	}
	while (joypad() & (J_A | J_B)) wait_vbl_done();
	pad_take();
	s4_wide_begin(8U);
	s4_wide_commit_8rows(0U, S4_BAR_SD, 0xFFU, 0U, 0U);

	return (keys & J_A) ? 1U : 0U;
}

void s4_boot_save_dialog(UINT32 save_blocks, UINT8 autosave) __banked
{
	UINT8 gname[48];
	UINT8 keys, n, k, fail;
	UINT32 filesize = (save_blocks << 13);



	n = (UINT8)strlen(currentpath_temp);
	k = (n > 7U) ? 7U : 0U;
	for (n = 0U; n < 44U && currentpath_temp[k + n]; n++)
		gname[n] = (UINT8)currentpath_temp[k + n];
	if (n > 4U && gname[n - 4U] == '.') n = (UINT8)(n - 4U);
	gname[n] = 0U;

	if (autosave != 1U)
	{
		s4_wide_begin(5U);
		s4p_stage_header10(ZHS_SAV_ASK);
		s4p_stage_center_w10(2U, gname, 3U);
		s4_wide_colors(4U, 3U, 2U);
		s4p_stage_str10(4U, 34U, ZHS_BTN_A_SAVE, 82U);
		s4p_stage_str10(4U, 94U, ZHS_BTN_B_SKIP, 138U);
		s4_sub_commit(4U, 0U, 0U, 0U, 0U, S4_BAR_SAVE, 1U, 1U);

		while (joypad() & (J_A | J_B)) wait_vbl_done();
		pad_take();
		while (1)
		{
			wait_vbl_done();
			keys = pad_take();
			if (keys & J_A) break;
			if (keys & J_B)
			{
				while (joypad() & (J_A | J_B)) wait_vbl_done();
				pad_take();
				s4_wide_begin(8U);
				s4_wide_commit_8rows(0U, S4_BAR_SD, 0xFFU, 0U, 0U);
				return;
			}
		}
		while (joypad() & (J_A | J_B)) wait_vbl_done();
		pad_take();
	}

	s4_wide_begin(5U);
	s4p_stage_header10(ZHS_SAV_ASK);
	s4p_stage_center_w10(2U, gname, 3U);
	s4_wide_colors(4U, 2U, 2U);
	s4p_stage_str10(4U, 48U, ZHS_SAV_BUSY, 138U);
	if (autosave == 1U)
		s4_sub_commit(4U, 0U, 0U, 0U, 0U, S4_BAR_SAVE, 1U, 1U);
	else
		s4_card_blit_rows4_bar(0U, S4_BAR_SAVE, 1U, 1U);

	fail = Save_new_SAVE_b(filesize);
	s4_wide_begin(5U);
	s4p_stage_header10(ZHS_SAV_ASK);
	s4p_stage_center_w10(1U, gname, 3U);
	if (fail != 0U)
	{
		s4_wide_colors(3U, 3U, 3U);
		s4p_stage_str10(3U, 42U, ZHS_SAV_ERR1, 138U);
		s4_wide_colors(4U, 2U, 2U);
		s4p_stage_str10(4U, 54U, ZHS_SAV_ERR2, 138U);
		s4_card_blit_rows4_bar(0U, S4_BAR_SAVE, 1U, 1U);
		pad_take();
		while (!(pad_take() & J_B)) wait_vbl_done();
	}
	else
	{
		UINT8 wv;
		s4_wide_colors(3U, 3U, 3U);
		s4p_stage_str10(3U, 42U, ZHS_SAV_OK, 138U);
		s4_card_blit_rows4_bar(0U, S4_BAR_SAVE, 1U, 1U);
		for (wv = 0U; wv < 10U; wv++)
		{
			wait_vbl_done();
			if (joypad()) break;
		}
	}
	s4_wide_begin(8U);
	s4_wide_commit_8rows(0U, S4_BAR_SD, 0xFFU, 0U, 0U);
}

/* ============================================================================
   10px Inline RTC Clock Editor & 10px 5-Row System Info Card
   ========================================================================== */

typedef struct {
	UINT8 tc, y, keep, p0, p1;
} clk_rmw_t;

static UINT8 s4p_prep_clk_field10(UINT8 x, UINT8 y, UINT16 val, UINT8 digits, UINT8 sel, clk_rmw_t *ops, UINT8 n)
{
	char b[5];
	UINT8 x0 = (UINT8)(x - 1U);
	UINT8 w_px = (UINT8)(digits * 6U + 2U);
	UINT8 tc0 = (UINT8)(x0 >> 3);
	UINT8 tc1 = (UINT8)((x0 + w_px - 1U) >> 3);
	UINT8 ncols = (UINT8)(tc1 - tc0 + 1U);
	UINT8 base_x = (UINT8)(tc0 << 3);
	UINT32 box_w = (0xFFFFFFFFUL << (UINT8)(32U - w_px)) >> (x0 & 7U);
	UINT8 r, d, c, bm, im;
	UINT32 txt_w, ink_w;

	if (digits == 4U)
	{
		s4p_put2(b, (UINT8)(val / 100U));
		s4p_put2(b + 2, (UINT8)(val % 100U));
	}
	else
	{
		s4p_put2(b, (UINT8)val);
	}

	for (r = 0U; r < 12U; r++)
	{
		txt_w = 0UL;
		if (r >= 1U && r <= 10U)
		{
			UINT8 gy = (UINT8)(r - 1U);
			for (d = 0U; d < digits; d++)
			{
				UINT8 gb = S4_ASC10[(UINT16)((UINT8)b[d] - 0x20U) * 10U + gy];
				if (gb)
				{
					UINT8 dx = (UINT8)((x - base_x) + d * 6U);
					txt_w |= ((UINT32)gb << 24) >> dx;
				}
			}
		}
		ink_w = sel ? (box_w & (~txt_w)) : (box_w & txt_w);
		for (c = 0U; c < ncols; c++)
		{
			UINT8 shift = (UINT8)(24U - (c << 3));
			bm = (UINT8)(box_w >> shift);
			im = (UINT8)(ink_w >> shift);
			ops[n].tc   = (UINT8)(tc0 + c);
			ops[n].y    = (UINT8)(y - 1U + r);
			ops[n].keep = (UINT8)(~bm);
			ops[n].p0   = cgb_mode ? bm : im;
			ops[n].p1   = im;
			n++;
		}
	}
	return n;
}

static UINT8 s4p_prep_clk_idx(UINT8 idx, const UINT8 *dt, UINT8 sel, clk_rmw_t *ops, UINT8 n)
{
	if      (idx == 0U) return s4p_prep_clk_field10(50U, 46U, (UINT16)(2000U + dt[6]), 4U, sel, ops, n);
	else if (idx == 1U) return s4p_prep_clk_field10(80U, 46U, dt[5], 2U, sel, ops, n);
	else if (idx == 2U) return s4p_prep_clk_field10(98U, 46U, dt[3], 2U, sel, ops, n);
	else if (idx == 3U) return s4p_prep_clk_field10(56U, 62U, dt[2], 2U, sel, ops, n);
	else if (idx == 4U) return s4p_prep_clk_field10(74U, 62U, dt[1], 2U, sel, ops, n);
	else                return s4p_prep_clk_field10(92U, 62U, dt[0], 2U, sel, ops, n);
}

static void s4p_flush_clk_ops(const clk_rmw_t *ops, UINT8 nop)
{
	s6_apply_rmw_batch_b((const UINT8 *)ops, nop);
}

static void s4p_stage_str10(UINT8 slot, UINT8 x, const char *s, UINT8 x_limit)
{
	UINT8 i;
	for (i = 0U; i < 50U && s[i]; i++) wbuf[i] = (UINT8)s[i];
	wbuf[i] = 0U;
	s4_wide_text10(slot, x, wbuf, x_limit);
}

static void s4p_stage_header10(const char *s)
{
	UINT8 i, tx;
	UINT16 tw;
	for (i = 0U; i < 48U && s[i]; i++) wbuf[i] = (UINT8)s[i];
	wbuf[i] = 0U;
	tw = s4_text10_width(wbuf);
	tx = (tw < 120U) ? (UINT8)(80U - (UINT8)(tw >> 1)) : 20U;
	s4_wide_text10(0U, tx, wbuf, 141U);
}

static void s4p_clock_editor(void)
{
	UINT8 dt[7];
	char line_d[12], line_t[10];
	UINT8 pos = 0U, prev_pos, keys, maxd;

	s4p_read_rtc(dt);
	s4p_put2(line_d, 20U);
	s4p_put2(line_d + 2, dt[6]);
	line_d[4] = '-';
	s4p_put2(line_d + 5, dt[5]);
	line_d[7] = '-';
	s4p_put2(line_d + 8, dt[3]);
	line_d[10] = 0;

	s4p_put2(line_t, dt[2]);
	line_t[2] = ':';
	s4p_put2(line_t + 3, dt[1]);
	line_t[5] = ':';
	s4p_put2(line_t + 6, dt[0]);
	line_t[8] = 0;

	s4_wide_begin(5U);
	s4p_stage_header10(ZHS_CLK_TITLE);
	s4p_stage_str10(1U, 50U, line_d, 140U);
	s4p_stage_str10(2U, 56U, line_t, 140U);
	s4_wide_colors(4U, 2U, 2U);
	s4p_stage_str10(4U, 37U, ZHS_CLK_HINT1, 141U);
	/* Pre-highlight initial Year field (x=49..74 -> cols 5..8 of Slot 1) off-screen for 1-frame open! */
	{
		UINT8 *s1 = &s4_page_buf[216];
		UINT8 ry;
		for (ry = 0U; ry < 12U; ry++)
		{
			s1[(UINT8)(ry * 18U + 5U)] ^= 0x7FU;
			s1[(UINT8)(ry * 18U + 6U)] ^= 0xFFU;
			s1[(UINT8)(ry * 18U + 7U)] ^= 0xFFU;
			s1[(UINT8)(ry * 18U + 8U)] ^= 0xE0U;
		}
	}
	s4_sub_commit(4U, 0U, 0U, 0U, 0U, S4_BAR_CLOCK, 1U, 1U);

	pad_take();

	while (1)
	{
		wait_vbl_done();
		keys = pad_menu();
		if (!keys) continue;

		if (keys & J_B) break;
		if (keys & J_A)
		{
			s4p_write_rtc(dt);
			break;
		}
		if (keys & (J_LEFT | J_RIGHT))
		{
			extern UINT8 s4_page_buf[1808];
			clk_rmw_t *ops = (clk_rmw_t *)s4_page_buf;
			UINT8 nop = 0U;
			prev_pos = pos;
			if (keys & J_LEFT) pos = pos ? (UINT8)(pos - 1U) : 5U;
			else               pos = (pos < 5U) ? (UINT8)(pos + 1U) : 0U;
			nop = s4p_prep_clk_idx(prev_pos, dt, 0U, ops, nop);
			nop = s4p_prep_clk_idx(pos,      dt, 1U, ops, nop);
			s4p_flush_clk_ops(ops, nop);
		}
		else if (keys & (J_UP | J_DOWN))
		{
			extern UINT8 s4_page_buf[1808];
			clk_rmw_t *ops = (clk_rmw_t *)s4_page_buf;
			UINT8 nop = 0U;
			UINT8 inc = (keys & J_UP) ? 1U : 0U;
			UINT8 old_day = dt[3];
			if (pos == 0U)
				dt[6] = inc ? ((dt[6] >= 99U) ? 0U : (UINT8)(dt[6] + 1U)) : (dt[6] ? (UINT8)(dt[6] - 1U) : 99U);
			else if (pos == 1U)
				dt[5] = inc ? ((dt[5] >= 12U) ? 1U : (UINT8)(dt[5] + 1U)) : ((dt[5] <= 1U) ? 12U : (UINT8)(dt[5] - 1U));
			else if (pos == 2U)
			{
				maxd = s4p_days_in_month(dt[6], dt[5]);
				dt[3] = inc ? ((dt[3] >= maxd) ? 1U : (UINT8)(dt[3] + 1U)) : ((dt[3] <= 1U) ? maxd : (UINT8)(dt[3] - 1U));
			}
			else if (pos == 3U)
				dt[2] = inc ? ((dt[2] >= 23U) ? 0U : (UINT8)(dt[2] + 1U)) : (dt[2] ? (UINT8)(dt[2] - 1U) : 23U);
			else if (pos == 4U)
				dt[1] = inc ? ((dt[1] >= 59U) ? 0U : (UINT8)(dt[1] + 1U)) : (dt[1] ? (UINT8)(dt[1] - 1U) : 59U);
			else
				dt[0] = inc ? ((dt[0] >= 59U) ? 0U : (UINT8)(dt[0] + 1U)) : (dt[0] ? (UINT8)(dt[0] - 1U) : 59U);

			maxd = s4p_days_in_month(dt[6], dt[5]);
			if (dt[3] > maxd) dt[3] = maxd;
			nop = s4p_prep_clk_idx(pos, dt, 1U, ops, nop);
			if (pos != 2U && dt[3] != old_day)
				nop = s4p_prep_clk_idx(2U, dt, 0U, ops, nop);
			s4p_flush_clk_ops(ops, nop);
		}
	}
}

static void s4p_about_card(void)
{
	v8_about_card_b();
}

/* ============================================================================
   Consolidated 5-Row Floating Modal Dialog: [主题设置] (Zero Scroll, 1-Frame!)
   - Row 0 (y=43): 主题配色 (6 pure solid-color themes, 1-VBlank live switch!)
   - Row 1 (y=57): 待机画报 (内置1..4 / TF卡自选 / 关闭)
   - Row 2 (y=71): 卡内画报 (<截断名> > / 未设置 >, enters /WALLPAPER picker)
   - Row 3 (y=85): 待机时间 (15秒 / 30秒 / 60秒 / 关闭)
   - Row 4 (y=99): 画报时钟 (锁屏大字 / 极简胶囊 / 机械翻页 / 左下角标 / 底线刻度 / 关闭)
   - Bottom Bar  : [A] 修改 / 选图 | [B] 返回 | [ST] 预览   1/5..5/5
   ========================================================================== */

extern UINT8 s4_wide_lcol[10];
extern UINT8 s4_wide_rcol[10];
static UINT8 s4p_get_autosave(void);
static void  s4p_stage_set_row(UINT8 slot, UINT8 item_idx, const UINT8 *rtc_dt, UINT8 asav_v, UINT8 plays_v, UINT8 sgb_v);
static void  s4p_draw_set_window(UINT8 top, UINT8 sel, const UINT8 *rtc_dt);

static void s4p_stage_thpop_row(UINT8 slot, UINT8 r)
{
	static const char * const th_labels[5] = {
		ZHS_SET_THEME,
		ZHS_SET_WPMODE,
		ZHS_SET_WPPICK,
		ZHS_SET_WPTIME,
		ZHS_SET_WPCLK
	};
	char vbuf[28];
	UINT8 vcol = 3U;
	UINT8 i, vx;
	UINT16 vw;

	s4p_stage_str10(slot, 34U, th_labels[r], 78U);

	if (r == 0U)
	{
		th_copy_theme_name(cfg_theme, vbuf);
		vcol = 3U;
	}
	else if (r == 1U)
	{
		wp_copy_mode_name(cfg_wp_mode, vbuf);
		vcol = cfg_wp_mode ? 3U : 2U;
	}
	else if (r == 2U)
	{
		if (!cfg_wppath_basename_home(vbuf))
		{
			strcpy(vbuf, ZHS_VAL_UNSET);
			strcat(vbuf, " >");
			vcol = 2U;
		}
		else
		{
			UINT8 p = 0U, uw = 0U;
			while (vbuf[p])
			{
				UINT8 c1 = (UINT8)vbuf[p];
				UINT8 cw = (c1 < 0x80U) ? 6U : 10U;
				UINT8 cl = (c1 < 0x80U) ? 1U : 2U;
				if (cl == 2U && !vbuf[p + 1U]) break;
				if ((UINT8)(uw + cw) > 46U) break;
				uw = (UINT8)(uw + cw);
				p  = (UINT8)(p + cl);
			}
			vbuf[p]      = ' ';
			vbuf[p + 1U] = '>';
			vbuf[p + 2U] = 0;
			vcol = 3U;
		}
	}
	else if (r == 3U)
	{
		wp_copy_time_name(cfg_wp_time, vbuf);
		vcol = cfg_wp_time ? 3U : 2U;
	}
	else
	{
		wp_copy_clk_name(cfg_wp_clk, vbuf);
		vcol = cfg_wp_clk ? 3U : 2U;
	}

	s4_wide_colors(slot, 3U, vcol);
	for (i = 0U; i < 26U && vbuf[i]; i++) wbuf[i] = (UINT8)vbuf[i];
	wbuf[i] = 0U;
	vw = s4_text10_width(wbuf);
	vx = (vw <= 58U) ? (UINT8)(138U - (UINT8)vw) : 80U;
	s4_wide_text10(slot, vx, wbuf, 139U);
}

static void s4p_draw_set_with_thpop(UINT8 top, UINT8 sel, const UINT8 *rtc_dt, UINT8 psel)
{
	static const UINT8 c_ys[6] = { 25U, 43U, 57U, 71U, 85U, 99U };
	UINT8 vis     = LIST_ROWS;
	UINT8 asav_v  = s4p_get_autosave();
	UINT8 plays_v = plays_sort_on();
	UINT8 sgb_v   = sgb_auto ? 0U : sgb_record();
	UINT8 wp0     = cgb_mode ? 0xFFU : 0x00U;
	UINT8 r, y, s, hit, sy, c;
	UINT8 *rp;

	(void)sel;
	s6_wide_begin_ex(vis, cfg_font_small);
	for (r = 0U; r < vis; r++)
	{
		if ((UINT8)(top + r) < S4_SET_COUNT)
			s4p_stage_set_row(r, (UINT8)(top + r), rtc_dt, asav_v, plays_v, sgb_v);
	}
	s6_stage_wide_body20_sram30_b(vis, top, (UINT16)(S4_SET_COUNT | 0x8000U));
	s6_wide_c10 = 0U;

	s4_wide_begin(6U);
	s4p_stage_header10(ZHS_SET_THSET);
	for (r = 0U; r < 5U; r++)
		s4p_stage_thpop_row((UINT8)(1U + r), r);

	HW_BANK = S6_UI_SRAM_BANK;
	hw_set_page(A000Address_SRAM);

	for (y = 22U; y <= 115U; )
	{
		hit = 0xFFU;
		if (y > 23U && y < 114U)
		{
			for (s = 0U; s < 6U; s++)
				if (y == c_ys[s]) { hit = s; break; }
		}
		if (hit != 0xFFU)
		{
			UINT8 lcol = s4_wide_lcol[hit];
			UINT8 rcol = s4_wide_rcol[hit];
			for (sy = 0U; sy < 12U; sy++)
			{
				UINT8 ry = (UINT8)(y + sy);
				const UINT8 *sr = &s4_page_buf[(UINT16)hit * 216U + (UINT16)sy * 18U];
				rp = (UINT8 *)(0xA000U + (UINT16)((UINT8)(ry >> 3) - 2U) * 320U + 0x20U + (UINT8)((ry & 7U) << 1));
				for (c = 0U; c < 16U; c++)
				{
					UINT8 m = sr[(UINT8)(c + 1U)];
					UINT8 col = (c < 8U) ? lcol : rcol;
					UINT8 p1 = m;
					UINT8 p0 = cgb_mode ? ((col == 2U) ? (UINT8)(~m) : 0xFFU)
					                    : ((col == 2U) ? 0x00U : m);
					UINT8 *tp = &rp[(UINT16)c << 4];
					if (c == 0U)  { p0 |= 0x80U; p1 |= 0x80U; }
					if (c == 15U) { p0 |= 0x01U; p1 |= 0x01U; }
					tp[0] = p0; tp[1] = p1;
				}
				if (ry >= 25U)
				{
					UINT8 sm = (ry == 25U) ? 0x80U : 0xC0U;
					rp[0x100] &= (UINT8)(~sm);
					rp[0x101]  = (UINT8)((rp[0x101] & (UINT8)(~sm)) | sm);
				}
			}
			y = (UINT8)(y + 12U);
			continue;
		}
		rp = (UINT8 *)(0xA000U + (UINT16)((UINT8)(y >> 3) - 2U) * 320U + 0x20U + (UINT8)((y & 7U) << 1));
		if (y == 22U || y == 115U)
		{
			rp[0] = (UINT8)((rp[0] & 0xC0U) | 0x3FU); rp[1] = (UINT8)((rp[1] & 0xC0U) | 0x3FU);
			for (c = 1U; c <= 14U; c++) { UINT8 *tp = &rp[(UINT16)c << 4]; tp[0] = 0xFFU; tp[1] = 0xFFU; }
			rp[0xF0] = (UINT8)((rp[0xF0] & 0x03U) | 0xFCU); rp[0xF1] = (UINT8)((rp[0xF1] & 0x03U) | 0xFCU);
			if (y == 115U) { rp[0xF0] &= 0xFCU; rp[0xF1] |= 0x03U; rp[0x100] &= 0x3FU; rp[0x101] |= 0xC0U; }
			y++; continue;
		}
		if (y == 23U || y == 114U)
		{
			rp[0] = (UINT8)((rp[0] & 0x80U) | (cgb_mode ? 0x7FU : 0x40U)); rp[1] = (UINT8)((rp[1] & 0x80U) | 0x40U);
			for (c = 1U; c <= 14U; c++) { UINT8 *tp = &rp[(UINT16)c << 4]; tp[0] = wp0; tp[1] = 0x00U; }
			rp[0xF0] = (UINT8)((rp[0xF0] & 0x01U) | (cgb_mode ? 0xFEU : 0x02U)); rp[0xF1] = (UINT8)((rp[0xF1] & 0x01U) | 0x02U);
			if (y == 114U) { rp[0xF0] &= 0xFEU; rp[0xF1] |= 0x01U; rp[0x100] &= 0x3FU; rp[0x101] |= 0xC0U; }
			y++; continue;
		}
		rp[0] = (UINT8)(wp0 | 0x80U); rp[1] = 0x80U;
		if (y == 38U)
		{
			rp[0] &= (UINT8)~0x03U; rp[1] |= 0x03U;
			for (c = 1U; c <= 14U; c++) { UINT8 *tp = &rp[(UINT16)c << 4]; tp[0] = 0x00U; tp[1] = 0xFFU; }
			rp[0xF0] = (UINT8)((wp0 | 0x01U) & (UINT8)~0xC0U); rp[0xF1] = 0xC1U;
		}
		else
		{
			for (c = 1U; c <= 14U; c++) { UINT8 *tp = &rp[(UINT16)c << 4]; tp[0] = wp0; tp[1] = 0x00U; }
			rp[0xF0] = (UINT8)(wp0 | 0x01U); rp[0xF1] = 0x01U;
		}
		if (y >= 25U)
		{
			UINT8 sm = (y == 25U) ? 0x80U : 0xC0U;
			rp[0x100] &= (UINT8)(~sm); rp[0x101] = (UINT8)((rp[0x101] & (UINT8)(~sm)) | sm);
		}
		y++;
	}
	rp = (UINT8 *)(0xA000U + 12U * 320U + 0x20U + (4U << 1));
	rp[0] &= (UINT8)~0x1FU; rp[1] |= 0x1FU;
	for (c = 1U; c <= 15U; c++) { UINT8 *tp = &rp[(UINT16)c << 4]; tp[0] = 0x00U; tp[1] = 0xFFU; }
	rp[0x100] &= (UINT8)~0x80U; rp[0x101] |= 0x80U;
	rp = (UINT8 *)(0xA000U + 12U * 320U + 0x20U + (5U << 1));
	rp[0] &= (UINT8)~0x0FU; rp[1] |= 0x0FU;
	for (c = 1U; c <= 15U; c++) { UINT8 *tp = &rp[(UINT16)c << 4]; tp[0] = 0x00U; tp[1] = 0xFFU; }

	HW_BANK = 0U;
	hw_set_page(A000Address_TF);

	s6_pack_wide20_sram30_b();
	if (cgb_mode)
	{
		UINT8 *ab = (UINT8 *)((((UINT16)s4_page_buf + 15U) & 0xFFF0U) + 960U);
		memset(ab, 0, 448U);
		for (r = 0U; r <= 12U; r++)
		{
			ab[(UINT16)r * 32U + 2U] = 0x86U;
			memset(&ab[(UINT16)r * 32U + 3U], 0x06U, 16U);
		}
	}
	s6_wide_commit_rows(3U, (psel == 2U) ? S4_BAR_TH_PICK : S4_BAR_TH_MOD,
	                    (UINT8)(0x80U + 44U + (UINT8)(psel * 14U)),
	                    (UINT16)(psel + 1U), 5U, vis);
}

static void s4p_draw_theme_popup(UINT8 psel)
{
	UINT8 r;
	s4_wide_begin(6U);
	s4p_stage_header10(ZHS_SET_THSET);
	for (r = 0U; r < 5U; r++)
		s4p_stage_thpop_row((UINT8)(1U + r), r);
	s4_sub_commit(0x85U, 25U, (UINT8)(44U + (UINT8)(psel * 14U)),
	              0U, 0U,
	              (psel == 2U) ? S4_BAR_TH_PICK : S4_BAR_TH_MOD,
	              (UINT16)(psel + 1U), 5U);
}

static UINT8 s4p_theme_popup(UINT8 init_psel, UINT8 already_drawn, UINT8 set_top, UINT8 set_sel, UINT8 *rtc_dt, UINT8 *last_min)
{
	static const UINT8 pop_ys[5] = { 43U, 57U, 71U, 85U, 99U };
	UINT8 psel = (init_psel < 5U) ? init_psel : 0U;
	UINT8 dirty_cfg = 0U, idle_f = 0U;
	UINT8 keys;

	if (!already_drawn)
		s4p_draw_theme_popup(psel);
	pad_take();

	while (1)
	{
		wait_vbl_done();
		keys = pad_menu();
		if (!keys)
		{
			if (dirty_cfg)
			{
				idle_f++;
				if (idle_f >= 20U)
				{
					cfg_flush();
					dirty_cfg = 0U;
				}
			}
			continue;
		}
		idle_f = 0U;

		if (keys & (J_B | J_SELECT))
		{
			if (dirty_cfg) cfg_flush();
			return 0U;
		}

		if (keys & J_START)
		{
			UINT8 prev_clk = cfg_wp_clk;
			if (dirty_cfg) { cfg_flush(); dirty_cfg = 0U; }
			(void)set_top; (void)set_sel;
			wp_preview_active();
			s4p_read_rtc(rtc_dt);
			*last_min = rtc_dt[1];
			if (cfg_wp_clk != prev_clk)
			{
				dirty_cfg = 1U;
				s4_wide_begin(1U);
				s4p_stage_thpop_row(0U, 4U);
				s4_card_blit_slot(0U, pop_ys[4]);
			}
			pad_take();
			continue;
		}

		if (keys & (J_UP | J_DOWN))
		{
			UINT8 old_bar = (psel == 2U) ? S4_BAR_TH_PICK : S4_BAR_TH_MOD;
			UINT8 new_bar, cur_y;
			if (keys & J_UP)
				psel = psel ? (UINT8)(psel - 1U) : 4U;
			else
				psel = (psel < 4U) ? (UINT8)(psel + 1U) : 0U;

			new_bar = (psel == 2U) ? S4_BAR_TH_PICK : S4_BAR_TH_MOD;
			cur_y   = (UINT8)(44U + (UINT8)(psel * 14U));
			if (new_bar != old_bar)
			{
				s6_blast_cheat_frame_b((const UINT8 *)0, (const UINT8 *)0, 0U,
				                       25U, cur_y, new_bar, (UINT16)(psel + 1U), 5U);
			}
			else
			{
				while (LY_REG >= 120U) {}
				s4_set_cursor_xy(25U, cur_y);
				s4_update_bottom_count((UINT16)(psel + 1U), 5U);
			}
			continue;
		}

		if (keys & (J_A | J_LEFT | J_RIGHT))
		{
			UINT8 back = (UINT8)((keys & J_LEFT) != 0U && !(keys & (J_A | J_RIGHT)));
			if (psel == 0U)
			{
				if (back)
					cfg_theme = cfg_theme ? (UINT8)(cfg_theme - 1U) : (UINT8)(ZH_THEME_COUNT - 1U);
				else
					cfg_theme = (UINT8)((cfg_theme + 1U) % ZH_THEME_COUNT);
				cfg_changed(CFG_OTHER); dirty_cfg = 1U;
				s4_wide_begin(1U);
				s4p_stage_thpop_row(0U, 0U);
				th_prepare_live_popup_switch();
				s4_card_blit_slot(0U, pop_ys[0]);
				cfg_mark_zh_theme();
			}
			else if (psel == 1U)
			{
				if (back)
					cfg_wp_mode = cfg_wp_mode ? (UINT8)(cfg_wp_mode - 1U) : (UINT8)(WP_MODE_COUNT - 1U);
				else
					cfg_wp_mode = (UINT8)((cfg_wp_mode + 1U) % WP_MODE_COUNT);
				cfg_changed(CFG_OTHER); dirty_cfg = 1U;
				s4_wide_begin(1U);
				s4p_stage_thpop_row(0U, 1U);
				s4_card_blit_slot(0U, pop_ys[1]);
			}
			else if (psel == 2U)
			{
				if (keys & J_A)
				{
					pick_rom = 2U;
					cfg_flush();
					return 2U;
				}
			}
			else if (psel == 3U)
			{
				if (back)
					cfg_wp_time = cfg_wp_time ? (UINT8)(cfg_wp_time - 1U) : (UINT8)(WP_TIME_COUNT - 1U);
				else
					cfg_wp_time = (UINT8)((cfg_wp_time + 1U) % WP_TIME_COUNT);
				cfg_changed(CFG_OTHER); dirty_cfg = 1U;
				s4_wide_begin(1U);
				s4p_stage_thpop_row(0U, 3U);
				s4_card_blit_slot(0U, pop_ys[3]);
			}
			else
			{
				if (back)
					cfg_wp_clk = (cfg_wp_clk > 1U && cfg_wp_clk <= 5U) ? (UINT8)(cfg_wp_clk - 1U) : ((cfg_wp_clk == 1U) ? 0U : 5U);
				else
					cfg_wp_clk = (cfg_wp_clk >= 1U && cfg_wp_clk < 5U) ? (UINT8)(cfg_wp_clk + 1U) : ((cfg_wp_clk == 5U) ? 0U : 1U);
				cfg_changed(CFG_OTHER); dirty_cfg = 1U;
				s4_wide_begin(1U);
				s4p_stage_thpop_row(0U, 4U);
				s4_card_blit_slot(0U, pop_ys[4]);
			}
		}
	}
}

/* ============================================================================
   Tab 3 [设置]: Dual-Mode 8-Row (12px 标准) / 9-Row (10px 小) Settings List (14 Items)
   ========================================================================== */

static UINT8 s4p_get_autosave(void)
{
	UINT8 v;
	HW_BANK = SAVE_info_sram_bank;
	hw_set_page(A000Address_SRAM);
	v = *((volatile UINT8 *)(FlashBase_SRAM + 0x200));
	HW_BANK = 0;
	hw_set_page(A000Address_TF);
	return (v == 1U) ? 1U : 0U;
}

static void s4p_set_autosave(UINT8 v)
{
	HW_BANK = SAVE_info_sram_bank;
	hw_set_page(A000Address_SRAM);
	*((volatile UINT8 *)(FlashBase_SRAM + 0x200)) = v;
	HW_BANK = 0;
	hw_set_page(A000Address_TF);
	cfg_autosave_set(v);
}

static void s4p_stage_set_row(UINT8 slot, UINT8 item_idx, const UINT8 *rtc_dt, UINT8 asav_v, UINT8 plays_v, UINT8 sgb_v)
{
	static const char * const labels[S4_SET_COUNT] = {
		ZHS_SET_CLOCK,
		ZHS_RECENT_FAV,
		ZHS_SET_FONTSIZE,
		ZHS_SET_THSET,
		ZHS_SET_HOMEDIR,
		ZHS_SET_TABORD,
		ZHS_SET_MUSICWP,
		ZHS_SET_AUTOSAVE,
		ZHS_SET_CLEAN,
		ZHS_SET_FLAUNCH,
		ZHS_SET_FGAME,
		ZHS_SET_PLAYS,
		ZHS_SET_DAILY,
		ZHS_SET_RTCSD,
		ZHS_SET_SKIPBOOT,
		ZHS_SET_SGB,
		ZHS_SET_ABOUT,
	};

	UINT8 vcol = 2U;
	char vbuf[26];
	const char *vptr = vbuf;
	UINT8 i, n;
	UINT16 vw;
	UINT8 vx;

	for (i = 0U; i < 48U && labels[item_idx][i]; i++) wbuf[i] = (UINT8)labels[item_idx][i];
	wbuf[i] = 0U;
	if (cfg_font_small)
		s4_wide_text10(slot, 15U, wbuf, 86U);
	else
		s4_wide_text12(slot, 15U, wbuf, 86U);

	if (item_idx == SET_R_CLOCK)
	{
		s4p_put2(vbuf, rtc_dt[5]);
		vbuf[2] = '-';
		s4p_put2(vbuf + 3, rtc_dt[3]);
		vbuf[5] = ' ';
		s4p_put2(vbuf + 6, rtc_dt[2]);
		vbuf[8] = ':';
		s4p_put2(vbuf + 9, rtc_dt[1]);
		vbuf[11] = 0;
		s4_wide_colors(slot, 3U, 3U);
		for (i = 0U; vbuf[i]; i++) wbuf[i] = (UINT8)vbuf[i];
		wbuf[i] = 0U;
		s4_wide_text10(slot, 84U, wbuf, 151U);
		return;
	}
	else if (item_idx == SET_R_RECFAV)
	{
		vptr = cfg_recent_fav ? ZHS_VAL_ON : ZHS_VAL_OFF;
		vcol = cfg_recent_fav ? 3U : 2U;
	}
	else if (item_idx == SET_R_FONTSIZE)
	{
		vptr = cfg_font_small ? ZHS_VAL_SMALL : ZHS_VAL_STD;
		vcol = 3U;
	}
	else if (item_idx == SET_R_THEME)
	{
		th_copy_theme_name(cfg_theme, vbuf);
		strcat(vbuf, " >");
		vcol = 3U;
	}
	else if (item_idx == SET_R_HOMEDIR)
	{
		cfg_homedir_label_b(vbuf);
		vcol = 3U;
	}
	else if (item_idx == SET_R_TABORD)
	{
		v9_format_tabord_preview_b(vbuf);
		vcol = 3U;
	}
	else if (item_idx == SET_R_MUSICWP)
	{
		vptr = cfg_music_wp ? ZHS_VAL_ON : ZHS_VAL_OFF;
		vcol = cfg_music_wp ? 3U : 2U;
	}
	else if (item_idx == SET_R_AUTOSAVE)
	{
		vptr = asav_v ? ZHS_VAL_ON : ZHS_VAL_OFF;
		vcol = asav_v ? 3U : 2U;
	}
	else if (item_idx == SET_R_CLEAN)
	{
		vptr = tags_hide ? ZHS_VAL_ON : ZHS_VAL_OFF;
		vcol = tags_hide ? 3U : 2U;
	}
	else if (item_idx == SET_R_FLAUNCH)
	{
		i = (cfg_flaunch[0] != '#') ? 1U : 0U;
		vptr = i ? ZHS_VAL_ON : ZHS_VAL_OFF;
		vcol = i ? 3U : 2U;
	}
	else if (item_idx == SET_R_FGAME)
	{
		const char *g = cfg_flaunch;
		n = (UINT8)strlen(g);
		for (i = 0U; i < n; i++)
			if (cfg_flaunch[i] == '/') g = cfg_flaunch + i + 1U;
		if (*g == '#') g++;
		if (!*g)
		{
			vptr = (cfg_flaunch[0] == '#') ? ZHS_VAL_UNSET : ZHS_VAL_AUTO_ROM;
			vcol = 2U;
		}
		else
		{
			for (i = 0U; i < 22U && g[i] && g[i] != '.'; i++) vbuf[i] = g[i];
			vbuf[i] = 0;
			vcol = 3U;
		}
	}
	else if (item_idx == SET_R_PLAYS)
	{
		vptr = plays_v ? ZHS_VAL_ON : ZHS_VAL_OFF;
		vcol = plays_v ? 3U : 2U;
	}
	else if (item_idx == SET_R_DAILY)
	{
		vptr = cfg_daily ? ZHS_VAL_ON : ZHS_VAL_OFF;
		vcol = cfg_daily ? 3U : 2U;
	}
	else if (item_idx == SET_R_RTCSD)
	{
		vptr = cfg_rtcsd ? ZHS_VAL_ON : ZHS_VAL_OFF;
		vcol = cfg_rtcsd ? 3U : 2U;
	}
	else if (item_idx == SET_R_SKIP)
	{
		if (!cfg_skip_ok())
		{
			vptr = ZHS_VAL_LOCKED;
			vcol = 2U;
		}
		else
		{
			i = cfg_bootrom ? 0U : 1U;
			vptr = i ? ZHS_VAL_ON : ZHS_VAL_OFF;
			vcol = i ? 3U : 2U;
		}
	}
	else if (item_idx == SET_R_SGB)
	{
		if (sgb_auto)
		{
			vptr = ZHS_VAL_AUTO;
			vcol = 3U;
		}
		else
		{
			vptr = sgb_v ? ZHS_VAL_ON : ZHS_VAL_OFF;
			vcol = sgb_v ? 3U : 2U;
		}
	}
	else
	{
		memcpy(vbuf, "v1.06c", 7U);
		vcol = 2U;
	}

	s4_wide_colors(slot, 3U, vcol);
	for (i = 0U; i < 48U && vptr[i]; i++) wbuf[i] = (UINT8)vptr[i];
	wbuf[i] = 0U;
	vw = s4_list_text_width(wbuf);
	vx = (vw <= 62U) ? (UINT8)(150U - (UINT8)vw) : 88U;
	if (cfg_font_small)
		s4_wide_text10(slot, vx, wbuf, 151U);
	else
		s4_wide_text12(slot, vx, wbuf, 151U);
}

static void s4p_draw_set_row(UINT8 item_idx, UINT8 screen_row, const UINT8 *rtc_dt)
{
	s6_wide_cache_inv_b();
	s6_wide_begin_ex(1U, cfg_font_small);
	s4p_stage_set_row(0U, item_idx, rtc_dt, s4p_get_autosave(), plays_sort_on(), sgb_auto ? 0U : sgb_record());
	s4_wide_blast_single(0U, s4_row_y(screen_row));
}

/* 100% Off-Screen Full-Page / 1-Row-Shifted WRAM Staging -> Single-Frame Atomic Commit! */
static void s4p_draw_set_window(UINT8 top, UINT8 sel, const UINT8 *rtc_dt)
{
	UINT8 vis     = LIST_ROWS;
	UINT8 asav_v  = s4p_get_autosave();
	UINT8 plays_v = plays_sort_on();
	UINT8 sgb_v   = sgb_auto ? 0U : sgb_record();
	UINT8 r;

	if (s6_wide_try_shift1_b(top, vis, cfg_font_small, &r))
	{
		if ((UINT8)(top + r) < S4_SET_COUNT)
			s4p_stage_set_row(r, (UINT8)(top + r), rtc_dt, asav_v, plays_v, sgb_v);
	}
	else
	{
		s6_wide_begin_ex(vis, cfg_font_small);
		for (r = 0U; r < vis; r++)
		{
			if ((UINT8)(top + r) < S4_SET_COUNT)
				s4p_stage_set_row(r, (UINT8)(top + r), rtc_dt, asav_v, plays_v, sgb_v);
		}
	}
	s6_wide_cache_save_b(top, vis, cfg_font_small);
	s6_wide_commit_rows(3U, S4_BAR_SET, (UINT8)(sel - top), (UINT16)(sel + 1U), S4_SET_COUNT, vis);
}

UINT8 s4_settings_tab(UINT8 start_row) __banked
{
	UINT8 auto_pop = (UINT8)((start_row & 0x80U) != 0U);
	UINT8 vis = LIST_ROWS;
	UINT8 sel, top;
	UINT8 rtc_dt[7];
	UINT8 last_min, keys, n;
	UINT8 orig_tags  = tags_hide;
	UINT8 orig_plays = plays_sort_on();
	UINT8 hd_changed = 0U;

	start_row &= 0x7FU;
	sel = (start_row < S4_SET_COUNT) ? start_row : 0U;
	top = (sel >= vis) ? (UINT8)(sel - (vis - 1U)) : 0U;

	s6_wide_cache_inv_b();
	s4p_read_rtc(rtc_dt);
	last_min = rtc_dt[1];

	if (auto_pop)
	{
		s4p_draw_set_with_thpop(top, sel, rtc_dt, 2U);
		if (s4p_theme_popup(2U, 1U, top, sel, rtc_dt, &last_min) == 2U)
			return 2U;
		s4p_read_rtc(rtc_dt);
		last_min = rtc_dt[1];
	}
	s4p_draw_set_window(top, sel, rtc_dt);
	pad_take();

	while (1)
	{
		wait_vbl_done();
		vis = LIST_ROWS;

		if (((UINT8)sys_time & 0x1FU) == 0U && top == 0U)
		{
			s4p_read_rtc(rtc_dt);
			if (rtc_dt[1] != last_min)
			{
				last_min = rtc_dt[1];
				s4p_draw_set_row(0U, 0U, rtc_dt);
			}
		}

		keys = pad_menu();
		if (!keys) continue;

		if (keys & (J_SELECT | J_B))
		{
			UINT8 chg = (hd_changed || tags_hide != orig_tags || plays_sort_on() != orig_plays) ? 1U : 0U;
			cfg_flush();
			return (keys & J_SELECT) ? (UINT8)(4U | chg) : chg;
		}

		if ((keys & (J_A | J_LEFT | J_RIGHT)) && sel == SET_R_MUSICWP)
		{
			cfg_music_wp ^= 1U;
			cfg_changed(CFG_OTHER);
			cfg_flush();
			s4p_draw_set_row(sel, (UINT8)(sel - top), rtc_dt);
			continue;
		}
		if (keys & J_A)
			goto handle_set_a;
		if (keys & J_UP)
		{
			sel = sel ? (UINT8)(sel - 1U) : (UINT8)(S4_SET_COUNT - 1U);
			if (sel < top)
			{
				top = sel;
				s4p_draw_set_window(top, sel, rtc_dt);
			}
			else if ((UINT8)(sel - top) >= vis)
			{
				top = (UINT8)(S4_SET_COUNT - vis);
				s4p_draw_set_window(top, sel, rtc_dt);
			}
			else
			{
				s4_set_cursor((UINT8)(sel - top));
				s4_update_bottom_count((UINT16)(sel + 1U), S4_SET_COUNT);
			}
		}
		else if (keys & J_DOWN)
		{
			sel = ((UINT8)(sel + 1U) < S4_SET_COUNT) ? (UINT8)(sel + 1U) : 0U;
			if (sel < top)
			{
				top = 0U;
				s4p_draw_set_window(top, sel, rtc_dt);
			}
			else if ((UINT8)(sel - top) >= vis)
			{
				top = (UINT8)(sel - (vis - 1U));
				s4p_draw_set_window(top, sel, rtc_dt);
			}
			else
			{
				s4_set_cursor((UINT8)(sel - top));
				s4_update_bottom_count((UINT16)(sel + 1U), S4_SET_COUNT);
			}
		}
		else if (keys & J_LEFT)
		{
			if (sel > 0U)
			{
				UINT8 old_top = top;
				sel = (sel >= vis) ? (UINT8)(sel - vis) : 0U;
				if (sel < top) top = sel;
				if (top != old_top)
					s4p_draw_set_window(top, sel, rtc_dt);
				else
				{
					s4_set_cursor((UINT8)(sel - top));
					s4_update_bottom_count((UINT16)(sel + 1U), S4_SET_COUNT);
				}
			}
		}
		else if (keys & J_RIGHT)
		{
			if ((UINT8)(sel + 1U) < S4_SET_COUNT)
			{
				UINT8 old_top = top;
				sel = ((UINT8)(sel + vis) < S4_SET_COUNT) ? (UINT8)(sel + vis) : (UINT8)(S4_SET_COUNT - 1U);
				if ((UINT8)(sel - top) >= vis) top = (UINT8)(sel - (vis - 1U));
				if (top != old_top)
					s4p_draw_set_window(top, sel, rtc_dt);
				else
				{
					s4_set_cursor((UINT8)(sel - top));
					s4_update_bottom_count((UINT16)(sel + 1U), S4_SET_COUNT);
				}
			}
		}
		else if (keys & J_A)
		{
		handle_set_a:
			if (sel == SET_R_CLOCK)
			{
				s6_wide_cache_inv_b();
				s4p_clock_editor();
				s4p_read_rtc(rtc_dt);
				last_min = rtc_dt[1];
				s4p_draw_set_window(top, sel, rtc_dt);
				pad_take();
			}
			else if (sel == SET_R_RECFAV)
			{
				cfg_recent_fav ^= 1U;
				cfg_changed(CFG_OTHER);
				s4p_draw_set_row(sel, (UINT8)(sel - top), rtc_dt);
			}
			else if (sel == SET_R_FONTSIZE)
			{
				cfg_font_small ^= 1U;
				cfg_changed(CFG_OTHER);
				vis = LIST_ROWS;
				if ((UINT8)(top + vis) > S4_SET_COUNT)
					top = (UINT8)(S4_SET_COUNT - vis);
				if (sel < top) top = sel;
				if ((UINT8)(sel - top) >= vis) top = (UINT8)(sel - (vis - 1U));
				s4p_draw_set_window(top, sel, rtc_dt);
			}
			else if (sel == SET_R_THEME)
			{
				s6_wide_cache_inv_b();
				if (s4p_theme_popup(0U, 0U, top, sel, rtc_dt, &last_min) == 2U)
					return 2U;
				s4p_read_rtc(rtc_dt);
				last_min = rtc_dt[1];
				s4p_draw_set_window(top, sel, rtc_dt);
				pad_take();
			}
			else if (sel == SET_R_HOMEDIR)
			{
				s6_wide_cache_inv_b();
				if (v8_homedir_picker_b())
					hd_changed = 1U;
				s6_wide_cache_inv_b();
				s4p_read_rtc(rtc_dt);
				last_min = rtc_dt[1];
				s4p_draw_set_window(top, sel, rtc_dt);
				pad_take();
			}
			else if (sel == SET_R_TABORD)
			{
				s6_wide_cache_inv_b();
				(void)v9_tab_order_popup_b();
				s6_wide_cache_inv_b();
				s4p_read_rtc(rtc_dt);
				last_min = rtc_dt[1];
				s4p_draw_set_window(top, sel, rtc_dt);
				pad_take();
			}
			else if (sel == SET_R_MUSICWP)
			{
				cfg_music_wp ^= 1U;
				cfg_changed(CFG_OTHER);
				cfg_flush();
				s4p_draw_set_row(sel, (UINT8)(sel - top), rtc_dt);
			}
			else if (sel == SET_R_AUTOSAVE)
			{
				s4p_set_autosave(s4p_get_autosave() ^ 1U);
				s4p_draw_set_row(sel, (UINT8)(sel - top), rtc_dt);
			}
			else if (sel == SET_R_CLEAN)
			{
				tags_hide ^= 1U;
				cfg_changed(CFG_OTHER);
				s4p_draw_set_row(sel, (UINT8)(sel - top), rtc_dt);
			}
			else if (sel == SET_R_FLAUNCH)
			{
				n = (UINT8)strlen(cfg_flaunch);
				if (cfg_flaunch[0] == '#')
				{
					memmove(cfg_flaunch, cfg_flaunch + 1, n);
					cfg_changed(CFG_OTHER);
					{
						UINT8 s1[20], s2[20], i;
						for (i = 0U; ZHS_FLAUNCH_TIP1[i]; i++) s1[i] = (UINT8)ZHS_FLAUNCH_TIP1[i];
						s1[i] = 0U;
						for (i = 0U; ZHS_FLAUNCH_TIP2[i]; i++) s2[i] = (UINT8)ZHS_FLAUNCH_TIP2[i];
						s2[i] = 0U;
						s4_card_alert_a(s1, s2);
					}
					s6_wide_cache_inv_b();
					s4p_draw_set_window(top, sel, rtc_dt);
					pad_take();
				}
				else if (n < FLAUNCH_MAX)
				{
					memmove(cfg_flaunch + 1, cfg_flaunch, (UINT16)(n + 1U));
					cfg_flaunch[0] = '#';
					cfg_changed(CFG_OTHER);
					s4p_draw_set_row(SET_R_FLAUNCH, (UINT8)(SET_R_FLAUNCH - top), rtc_dt);
					if (SET_R_FGAME >= top && (UINT8)(SET_R_FGAME - top) < vis)
						s4p_draw_set_row(SET_R_FGAME, (UINT8)(SET_R_FGAME - top), rtc_dt);
				}
			}
			else if (sel == SET_R_FGAME)
			{
				pick_rom = 1U;
				cfg_flush();
				return 2U;
			}
			else if (sel == SET_R_PLAYS)
			{
				plays_sort_set(plays_sort_on() ? 0U : 1U);
				s4p_draw_set_row(sel, (UINT8)(sel - top), rtc_dt);
			}
			else if (sel == SET_R_DAILY)
			{
				cfg_daily ^= 1U;
				cfg_changed(CFG_OTHER);
				s4p_draw_set_row(sel, (UINT8)(sel - top), rtc_dt);
			}
			else if (sel == SET_R_RTCSD)
			{
				cfg_rtcsd ^= 1U;
				cfg_changed(CFG_OTHER);
				s4p_draw_set_row(sel, (UINT8)(sel - top), rtc_dt);
			}
			else if (sel == SET_R_SKIP)
			{
				if (cfg_skip_ok())
				{
					cfg_bootrom ^= 1U;
					cfg_changed(CFG_BOOTROM);
					s4p_draw_set_row(sel, (UINT8)(sel - top), rtc_dt);
				}
			}
			else if (sel == SET_R_SGB)
			{
				if (!sgb_auto)
				{
					cfg_changed(CFG_SGB);
					s4p_draw_set_row(sel, (UINT8)(sel - top), rtc_dt);
				}
			}
			else if (sel == SET_R_ABOUT)
			{
				s6_wide_cache_inv_b();
				s4p_about_card();
				s4p_draw_set_window(top, sel, rtc_dt);
				pad_take();
			}
		}
	}
}
