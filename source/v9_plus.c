/* ============================================================================
   v9_plus.c  -  EZ-Flash Junior v9.1 Pro New Modules (Dedicated Bank 55)
   1. Positional Right-Border + Logical Glyph Top-Tab Slice Compositor (Light & Dark)
   2. Interactive [顶栏标签排序] 4-Row Popup Sub-Window (Free 2-Slot Swap + Live Top Bar)
   3. Offloaded pure cross-bank UI wrappers freeing Bank 48 headroom
   ========================================================================== */

#include <gb/gb.h>
#include <string.h>

#pragma bank 55

#include "ezgb_hw.h"
#include "main.h"
#include "ezcfg.h"
#include "ui_zh.h"
#include "s4_pages.h"
#include "zh_str.h"
#include "theme_wp.h"

extern void s6_fetch_raw_tab_slice_b(UINT8 raw_slot, UINT8 *dst170) __banked;

/* ============================================================================
   1. Positional Top-Tab Frame + Logical Glyph Compositor (Light & Dark Themes)
   ========================================================================== */

void v9_compose_tab_slice_b(UINT8 vis_slot_act, UINT8 *dst170) __banked
{
	UINT8 vis    = (UINT8)((vis_slot_act >> 1) & 3U);
	UINT8 is_act = (UINT8)(vis_slot_act & 1U);
	UINT8 lt     = cfg_tab_ord[vis] & 3U;
	UINT8 dark   = (UINT8)(cgb_mode && cfg_theme == 1U && is_act);
	UINT8 y;

	if (dark)
		th_fetch_dark_act_slice(lt, dst170);
	else
		s6_fetch_raw_tab_slice_b((UINT8)((lt << 1) | is_act), dst170);

	if (!is_act)
		return;

	if (vis < 3U)
	{
		dst170[10U + 8U] = dark ? 0x03U : 0x00U;
		dst170[10U + 9U] = 0xF8U;
		dst170[20U + 8U] = dark ? 0x01U : 0x00U;
		dst170[20U + 9U] = 0x06U;
		for (y = 3U; y <= 14U; y++)
		{
			UINT8 *p = &dst170[(UINT8)(y * 10U + 8U)];
			p[0] = (UINT8)((p[0] & 0xF0U) | 0x01U);
			p[1] = (UINT8)((p[1] & 0xF0U) | 0x02U);
		}
		dst170[150U + 8U] = 0x00U;
		dst170[150U + 9U] = 0x03U;
	}
	else
	{
		dst170[10U + 8U] = dark ? 0x07U : 0x00U;
		dst170[10U + 9U] = 0xF0U;
		dst170[20U + 8U] = dark ? 0x03U : 0x00U;
		dst170[20U + 9U] = 0x0CU;
		for (y = 3U; y <= 14U; y++)
		{
			UINT8 *p = &dst170[(UINT8)(y * 10U + 8U)];
			p[0] = (UINT8)((p[0] & 0xF0U) | 0x02U);
			p[1] = (UINT8)((p[1] & 0xF0U) | 0x04U);
		}
		dst170[150U + 8U] = 0x00U;
		dst170[150U + 9U] = 0x07U;
	}
}

void v9_format_tabord_preview_b(char *out26) __banked
{
	strcpy(out26, ZHS_VAL_ADJUST_ARW);
}

/* ============================================================================
   2. Interactive [顶栏标签排序] 4-Row Free Two-Slot Swap Sub-Window
   ========================================================================== */

static void v9_stage_tabord_5slots(UINT8 picked)
{
	static const char * const slot_lbl[4] = {
		ZHS_SLOT_1, ZHS_SLOT_2, ZHS_SLOT_3, ZHS_SLOT_4
	};
	static const char * const tab_lbl[4] = {
		ZHS_TAB_FILE, ZHS_TAB_MEDIA, ZHS_TAB_FAV, ZHS_TAB_SET
	};
	UINT8 wb[36];
	UINT16 tw;
	UINT8 tx, r, i;

	s4_wide_begin(5U);
	for (i = 0U; ZHS_TABORD_TITLE[i]; i++) wb[i] = (UINT8)ZHS_TABORD_TITLE[i];
	wb[i] = 0U;
	tw = s4_text10_width(wb);
	tx = (tw < 120U) ? (UINT8)(80U - (UINT8)(tw >> 1)) : 20U;
	s4_wide_text10(0U, tx, wb, 141U);

	for (r = 0U; r < 4U; r++)
	{
		UINT8 slot = (UINT8)(1U + r);
		UINT8 lt   = cfg_tab_ord[r] & 3U;
		UINT8 is_p = (UINT8)(picked == r);
		char lbuf[24], rbuf[20];

		strcpy(lbuf, slot_lbl[r]);
		if (is_p) strcat(lbuf, ZHS_SLOT_PICKED);

		if (is_p)
		{
			strcpy(rbuf, "<");
			strcat(rbuf, tab_lbl[lt]);
			strcat(rbuf, ">");
		}
		else
		{
			strcpy(rbuf, tab_lbl[lt]);
		}

		s4_wide_colors(slot, 3U, is_p ? 3U : 2U);
		for (i = 0U; lbuf[i]; i++) wb[i] = (UINT8)lbuf[i];
		wb[i] = 0U;
		s4_wide_text10(slot, 34U, wb, 103U);

		for (i = 0U; rbuf[i]; i++) wb[i] = (UINT8)rbuf[i];
		wb[i] = 0U;
		tw = s4_text10_width(wb);
		tx = (tw <= 46U) ? (UINT8)(138U - (UINT8)tw) : 92U;
		s4_wide_text10(slot, tx, wb, 140U);
	}
}

static void v9_redraw_tabord_card(UINT8 sel, UINT8 picked, UINT8 first_open)
{
	UINT8 bmode = (picked != 0xFFU) ? S4_BAR_TABORD_SWAP : S4_BAR_TABORD_PICK;
	UINT8 cy    = S6_MENU10_CUR_Y(sel);
	v9_stage_tabord_5slots(picked);
	if (first_open)
		s4_sub_commit(4U, 25U, cy, 0U, 0U, bmode, (UINT16)(sel + 1U), 4U);
	else
		s4_card_blit_rows4_bar(cy, bmode, (UINT16)(sel + 1U), 4U);
}

UINT8 v9_tab_order_popup_b(void) __banked
{
	UINT8 sel = 0U;
	UINT8 picked = 0xFFU;
	UINT8 dirty = 0U;
	UINT8 keys;

	v9_redraw_tabord_card(sel, picked, 1U);
	pad_take();

	while (1)
	{
		wait_vbl_done();
		keys = pad_menu();
		if (!keys) continue;

		if (keys & (J_UP | J_DOWN))
		{
			if (keys & J_UP)
				sel = sel ? (UINT8)(sel - 1U) : 3U;
			else
				sel = (sel < 3U) ? (UINT8)(sel + 1U) : 0U;
			while (LY_REG >= 120U) {}
			s4_set_cursor_xy(25U, S6_MENU10_CUR_Y(sel));
			s4_update_bottom_count((UINT16)(sel + 1U), 4U);
			continue;
		}

		if (keys & J_A)
		{
			if (picked == 0xFFU)
			{
				picked = sel;
				v9_redraw_tabord_card(sel, picked, 0U);
			}
			else if (picked == sel)
			{
				picked = 0xFFU;
				v9_redraw_tabord_card(sel, picked, 0U);
			}
			else
			{
				UINT8 ord4[4], t;
				ord4[0] = cfg_tab_ord[0]; ord4[1] = cfg_tab_ord[1];
				ord4[2] = cfg_tab_ord[2]; ord4[3] = cfg_tab_ord[3];
				t = ord4[picked];
				ord4[picked] = ord4[sel];
				ord4[sel] = t;
				cfg_set_tab_ord_b(ord4);
				picked = 0xFFU;
				dirty = 1U;
				s4_redraw_top_tabs_only(3U);
				v9_redraw_tabord_card(sel, picked, 0U);
			}
			continue;
		}

		if (keys & J_START)
		{
			static const UINT8 def4[4] = { 0U, 1U, 2U, 3U };
			UINT8 chg = (UINT8)(cfg_tab_ord[0] != 0U || cfg_tab_ord[1] != 1U ||
			                    cfg_tab_ord[2] != 2U || cfg_tab_ord[3] != 3U);
			picked = 0xFFU;
			if (chg)
			{
				cfg_set_tab_ord_b(def4);
				dirty = 1U;
				s4_redraw_top_tabs_only(3U);
			}
			v9_redraw_tabord_card(sel, picked, 0U);
			continue;
		}

		if (keys & (J_B | J_SELECT))
		{
			if ((keys & J_B) && picked != 0xFFU)
			{
				picked = 0xFFU;
				v9_redraw_tabord_card(sel, picked, 0U);
				continue;
			}
			if (dirty)
			{
				cfg_changed(CFG_OTHER);
				cfg_flush();
			}
			return dirty;
		}
	}
}

/* ============================================================================
   3. Offloaded pure __banked UI wrappers (ONLY calling __banked or WRAM, 0 Bank-48 direct refs!)
   ========================================================================== */
extern void s6_wide_commit_rows(UINT8 active_tab, UINT8 bar_mode, UINT8 cursor_row, UINT16 idx, UINT16 total, UINT8 nrows) __banked;
extern void s6_overlay_card_ex(UINT8 y0, UINT8 y1, UINT8 div_y, UINT8 nslots, UINT8 cur_x, UINT8 cur_y, UINT8 bar_mode, UINT16 idx, UINT16 total) __banked;

void s4_wide_commit_8rows(UINT8 active_tab, UINT8 bar_mode, UINT8 cursor_row, UINT16 idx, UINT16 total) __banked
{
	s6_wide_commit_rows(active_tab, bar_mode, cursor_row, idx, total, 8U);
}

void s6_overlay_card(UINT8 y0, UINT8 y1, UINT8 div_y, UINT8 nslots, UINT8 cur_x, UINT8 cur_y) __banked
{
	s6_overlay_card_ex(y0, y1, div_y, nslots, cur_x, cur_y, 0xFFU, 0U, 0U);
}

void s4_hide_cursor(void) __banked
{
	shadow_OAM[0].y = 0U;
}

void s4_hide_ab_footer(void) __banked {}
