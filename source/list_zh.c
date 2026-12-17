/* ============================================================================
   list_zh.c  -  EZ-Flash Junior v6.1 Dual-Mode 8-Row (12px) / 9-Row (10px) Lists
   - Supports Tab 0 [文件], Tab 1 [媒体], Independent Search Results View
     (VIEW_TOTAL + s6_real_idx), and Recently Played subpage (Tab 2 / Tab 3)!
   ========================================================================== */

#include <gb/gb.h>
#include <gb/drawing.h>
#include <string.h>

#pragma bank 5

#include "main.h"
#include "ezgb_hw.h"
#include "ff.h"
#include "ezcfg.h"
#include "plays.h"
#include "ui_zh.h"
#include "zh_str.h"

extern FM_FILE_FS *pFilename_buffer;
extern char *my_strrchr(const char *s, char c) __banked;
extern UINT16 game_folder_total;
extern UINT8 pad_new;
extern FATFS EZcardFs;
extern DIR dir;
extern TCHAR currentpath[];
extern TCHAR lfname_temp[];

static UINT32 nav_cdir_stack[8];
static UINT8  nav_depth;
static UINT8  nav_fast_ready;
char s4_wram_empty[2];
UINT8 nav_dir_already_open;

void browser_nav_reset_root(void) __banked
{
	nav_depth = 0U;
	EZcardFs.cdir = 0UL;
	nav_fast_ready = 0U;
}

void browser_nav_restore_cdir(UINT32 cdir) __banked
{
	nav_depth = 0U;
	EZcardFs.cdir = cdir;
	nav_fast_ready = 0U;
}

void browser_nav_enter(UINT32 sclust) __banked
{
	if (sclust != 0UL)
	{
		if (nav_depth < 8U) nav_cdir_stack[nav_depth] = EZcardFs.cdir;
		nav_depth++;
		EZcardFs.cdir = sclust;
		nav_fast_ready = 1U;
	}
	else
	{
		nav_fast_ready = 0U;
	}
}

void browser_nav_up(void) __banked
{
	if (currentpath[0] == '/' && currentpath[1] == 0)
	{
		browser_nav_reset_root();
	}
	else if (nav_depth > 0U)
	{
		nav_depth--;
		if (nav_depth < 8U)
		{
			EZcardFs.cdir = nav_cdir_stack[nav_depth];
			nav_fast_ready = 1U;
		}
		else
		{
			nav_fast_ready = 0U;
		}
	}
	else
	{
		nav_fast_ready = 0U;
	}
}

UINT8 browser_open_cur_dir(UINT8 *stage_out) __banked
{
	FRESULT res;
	UINT8 tr;

	s4_wram_empty[0] = 0;
	nav_dir_already_open = 0U;
	for (tr = 0U; tr < 2U; tr++)
	{
		HW_BANK = 0U;
		hw_set_page(A000Address_TF);
		if (currentpath[0] == '/' && currentpath[1] == 0)
		{
			nav_depth = 0U;
			EZcardFs.cdir = 0UL;
			nav_fast_ready = 0U;
			*stage_out = 2U;
			res = f_opendir(&dir, s4_wram_empty);
			if (res == FR_OK) { nav_dir_already_open = 1U; return (UINT8)FR_OK; }
		}
		else
		{
			if (nav_fast_ready)
			{
				nav_fast_ready = 0U;
				*stage_out = 2U;
				res = f_opendir(&dir, s4_wram_empty);
				if (res == FR_OK) { nav_dir_already_open = 1U; return (UINT8)FR_OK; }
			}
			*stage_out = 1U;
			res = f_chdir(currentpath);
			if (res == FR_OK)
			{
				*stage_out = 2U;
				res = f_opendir(&dir, s4_wram_empty);
				if (res == FR_OK) { nav_dir_already_open = 1U; return (UINT8)FR_OK; }
			}
		}
		hw_sd_control(0);
		delay(20);
		hw_set_page(A000Address_TF);
		(void)f_mount(&EZcardFs, s4_wram_empty, 1);
	}
	return (UINT8)res;
}

#define S6_VIEW_W       126U
#define S4_START_DWELL  32U
#define S4_END_DWELL    60U

static UINT16 zh_last_px  = 0U;
static UINT16 r_last_px   = 0U;
#define disp_buf ((UINT8 *)lfname_temp)

static UINT8 up_ch(UINT8 c)
{
	return (c >= 'a' && c <= 'z') ? (UINT8)(c - 0x20U) : c;
}

static UINT8 file_icon_kind(const UINT8 *fn, UINT8 fattrib)
{
	UINT8 n;

	if (fattrib == AM_DIR) return S6_KIND_DIR;
	n = (UINT8)strlen((const char *)fn);
	if (n > 5U && fn[n - 5U] == '.' &&
	    up_ch(fn[n - 4U]) == 'M' && up_ch(fn[n - 3U]) == 'I' &&
	    up_ch(fn[n - 2U]) == 'D' && up_ch(fn[n - 1U]) == 'I')
		return S6_KIND_MID;
	if (n > 4U && fn[n - 4U] == '.')
	{
		UINT8 c1 = up_ch(fn[n - 3U]);
		UINT8 c2 = up_ch(fn[n - 2U]);
		UINT8 c3 = up_ch(fn[n - 1U]);
		if (c1 == 'G' && c2 == 'B' && c3 == 'C') return S6_KIND_GBC;
		if (c1 == 'G' && c2 == 'B' && c3 == 'M') return S6_KIND_GBM;
		if (c1 == 'V' && c2 == 'G' && c3 == 'M') return S6_KIND_MUSIC;
		if (c1 == 'M' && c2 == 'I' && c3 == 'D') return S6_KIND_MID;
		if (c1 == 'E' && c2 == 'W' && c3 == 'P')
			return S6_KIND_IMAGE;
		if ((c1 == 'T' && c2 == 'X' && c3 == 'T') ||
		    (c1 == 'I' && c2 == 'N' && c3 == 'I') ||
		    (c1 == 'C' && c2 == 'F' && c3 == 'G'))
			return S6_KIND_BOOK;
	}
	if (n > 3U && fn[n - 3U] == '.' && up_ch(fn[n - 2U]) == 'M' && up_ch(fn[n - 1U]) == 'D')
		return S6_KIND_BOOK;
	return S6_KIND_GB;
}

static void build_clean_name(const UINT8 *src, UINT8 is_dir, UINT8 *dst)
{
	UINT8 i, cut = 0xFFU, out = 0U;

	if (tags_hide && !is_dir)
	{
		for (i = 0U; i < 248U && src[i]; i++)
		{
			if (i >= 2U && src[i - 1U] == ' ' && (src[i] == '(' || src[i] == '['))
			{
				cut = (UINT8)(i - 1U);
				break;
			}
			if (i >= 1U && src[i] == '.') cut = i;
		}
		while (cut != 0xFFU && cut > 1U && src[cut - 1U] == ' ') cut--;
	}

	for (i = 0U; i < 248U && src[i]; i++)
	{
		if (cut != 0xFFU && i >= cut) break;
		dst[out++] = src[i];
	}
	dst[out] = 0U;
}

static UINT16 calc_scroll_px(UINT32 shift, UINT16 max_px)
{
	UINT16 glide = (UINT16)(max_px << 1);
	UINT16 period = (UINT16)(S4_START_DWELL + glide + S4_END_DWELL);
	UINT16 t = (UINT16)(shift % period);

	if (t < S4_START_DWELL)
		return 0U;
	if (t < (UINT16)(S4_START_DWELL + glide))
	{
		UINT16 px = (UINT16)(((t - S4_START_DWELL) >> 1) + 1U);
		return (px > max_px) ? max_px : px;
	}
	return max_px;
}

/* ============================================================================
   Tab 0 [文件] & Tab 1 [媒体] (+ Independent Filtered Search Results View!)
   ========================================================================== */

static void s4_stage_file_row(UINT16 view_idx, UINT8 row)
{
	UINT16 real_idx;
	UINT8 slot, kind, fattrib;
	const UINT8 *fn;

	if (view_idx >= VIEW_TOTAL)
	{
		s4_page_set_row(row, S6_KIND_NONE, 0);
		return;
	}

	real_idx = s6_real_idx(view_idx);
	hw_set_page(A000Address_SRAM);
	HW_BANK = (UINT8)(Folder_sram_bank + (UINT8)(real_idx >> 5));
	slot = (UINT8)(real_idx & 31U);

	fn = pFilename_buffer[slot].filename;
	fattrib = pFilename_buffer[slot].fattrib;
	kind = file_icon_kind(fn, fattrib);
	build_clean_name(fn, (UINT8)(fattrib == AM_DIR), disp_buf);
	s4_page_set_row(row, kind, disp_buf);
}

static void s4_restore_scrolled_file_row(UINT16 view_idx, UINT8 row)
{
	UINT16 real_idx;
	UINT8 slot, fattrib;
	const UINT8 *fn;

	if (view_idx >= VIEW_TOTAL) return;

	real_idx = s6_real_idx(view_idx);
	hw_set_page(A000Address_SRAM);
	HW_BANK = (UINT8)(Folder_sram_bank + (UINT8)(real_idx >> 5));
	slot = (UINT8)(real_idx & 31U);

	fn = pFilename_buffer[slot].filename;
	fattrib = pFilename_buffer[slot].fattrib;
	build_clean_name(fn, (UINT8)(fattrib == AM_DIR), disp_buf);
	s4_scroll_row12(row, disp_buf, 0U);
}

UINT8 list_zh_show_interruptible(UINT16 show_offset, UINT16 file_select, UINT8 allow_abort) __banked
{
	UINT8 row;
	UINT8 vis    = LIST_ROWS;
	UINT8 tab_id = s6_scan_media ? 1U : 0U;
	UINT8 bar_id = pick_rom ? S4_BAR_PICK
	             : (s6_srch_active ? (s6_scan_media ? S4_BAR_SRCH_MEDIA : S4_BAR_SRCH_SD)
	                               : (s6_scan_media ? S4_BAR_MEDIA      : S4_BAR_SD));
	UINT16 vtot  = VIEW_TOTAL;
	UINT16 cur_idx;

	zh_last_px = 0U;
	cur_idx = vtot ? (UINT16)(show_offset + file_select + 1U) : 0U;

	if (vtot == 0U)
	{
		s4_wide_begin(8U);
		strcpy((char *)disp_buf, s6_scan_media ? ZHS_EMPTY_MEDIA : ZHS_EMPTY_DIR);
		s4_wide_colors(3U, 2U, 2U);
		if (cfg_font_small)
			s4_wide_text10(3U, s6_scan_media ? 35U : 50U, disp_buf, 150U);
		else
			s4_wide_text12(3U, s6_scan_media ? 26U : 44U, disp_buf, 150U);
		s4_wide_commit_8rows(tab_id, bar_id, 0xFFU, 0U, 0U);
		return 0U;
	}

	if (allow_abort && s6_list_try_shift1_b(tab_id, show_offset, vtot, &row))
	{
		s4_stage_file_row((UINT16)(show_offset + row), row);
	}
	else
	{
		s6_list_cache_inv_b();
		s4_page_begin();
		for (row = 0U; row < vis; row++)
		{
			if (allow_abort && (pad_new & (J_LEFT | J_RIGHT)))
				return 1U;
			s4_stage_file_row((UINT16)(show_offset + row), row);
		}
	}

	s6_list_cache_save_b(tab_id, show_offset, vtot);
	s4_prepare_list_shell(tab_id, bar_id, cur_idx, vtot);
	s4_defer_cursor((file_select < vis) ? (UINT8)file_select : 0xFFU);
	s4_page_commit();
	return 0U;
}

void list_zh_show(UINT16 show_offset, UINT16 file_select) __banked
{
	list_zh_show_interruptible(show_offset, file_select, 0U);
}

void list_zh_refresh(UINT16 show_offset, UINT16 file_select, UINT8 updown) __banked
{
	UINT8 vis = LIST_ROWS;
	UINT8 old_row;

	old_row = (updown == 2U) ? (UINT8)(file_select - 1U) : (UINT8)(file_select + 1U);
	if (zh_last_px != 0U && old_row < vis)
		s4_restore_scrolled_file_row((UINT16)(show_offset + old_row), old_row);
	zh_last_px = 0U;

	if (file_select < vis)
		s4_set_cursor((UINT8)file_select);

	s4_update_bottom_count((UINT16)(show_offset + file_select + 1U), VIEW_TOTAL);
}

void list_zh_loop(UINT32 shift, UINT16 show_offset, UINT16 file_select) __banked
{
	UINT8 vis = LIST_ROWS;
	UINT8 row = (UINT8)file_select;
	UINT16 real_idx, full_w, px;
	UINT8 slot, fattrib;
	const UINT8 *fn;

	if (row >= vis || (UINT16)(show_offset + row) >= VIEW_TOTAL) return;

	real_idx = s6_real_idx((UINT16)(show_offset + row));
	hw_set_page(A000Address_SRAM);
	HW_BANK = (UINT8)(Folder_sram_bank + (UINT8)(real_idx >> 5));
	slot = (UINT8)(real_idx & 31U);

	fn = pFilename_buffer[slot].filename;
	fattrib = pFilename_buffer[slot].fattrib;
	build_clean_name(fn, (UINT8)(fattrib == AM_DIR), disp_buf);

	full_w = s4_list_text_width(disp_buf);
	if (full_w <= S6_VIEW_W) return;

	px = calc_scroll_px(shift, (UINT16)(full_w - S6_VIEW_W));
	if (px == zh_last_px) return;
	zh_last_px = px;
	s4_scroll_row12(row, disp_buf, px);
}

/* ============================================================================
   Recently Played Subpage (8 or 9 Rows, Bank 16 Isolated, Tab 2 or Tab 3!)
   ========================================================================== */

static void s4_stage_recent_row(UINT8 idx, UINT8 row)
{
	const UINT8 *p, *base;
	UINT8 kind;

	HW_BANK = RECENT_sram_bank;
	hw_set_page(A000Address_SRAM);

	p = pFilename_buffer[idx].filename;
	base = (const UINT8 *)my_strrchr((const char *)p, '/');
	base = (base == NULL) ? p : (base + 1U);

	strcpy((char *)disp_buf, (const char *)base);
	kind = file_icon_kind(disp_buf, 0x20U);

	HW_BANK = RECENT_sram_bank;
	hw_set_page(A000Address_SRAM);
	p = pFilename_buffer[idx].filename;
	base = (const UINT8 *)my_strrchr((const char *)p, '/');
	base = (base == NULL) ? p : (base + 1U);
	build_clean_name(base, 0U, disp_buf);
	s4_page_set_row(row, kind, disp_buf);
}

void list_zh_recent_window_tab(UINT8 tab_id, UINT8 count, UINT8 top, UINT8 sel) __banked
{
	UINT8 vis = LIST_ROWS;
	UINT8 row, idx;

	r_last_px = 0U;
	if (s6_list_try_shift1_b(3U, top, count, &row))
	{
		idx = (UINT8)(top + row);
		if (idx < count)
			s4_stage_recent_row(idx, row);
	}
	else
	{
		s4_page_begin();
		for (row = 0U; row < vis; row++)
		{
			idx = (UINT8)(top + row);
			if (idx < count)
				s4_stage_recent_row(idx, row);
		}
	}
	s6_list_cache_save_b(3U, top, count);
	s4_prepare_list_shell(tab_id, S4_BAR_RECENT, count ? (UINT16)(sel + 1U) : 0U, count);
	s4_defer_cursor((sel >= top && (UINT8)(sel - top) < vis) ? (UINT8)(sel - top) : 0xFFU);
	s4_page_commit();
}

void list_zh_recent_window(UINT8 count, UINT8 top, UINT8 sel) __banked
{
	list_zh_recent_window_tab(3U, count, top, sel);
}

void list_zh_recent_tab(UINT8 tab_id, UINT8 count, UINT8 sel) __banked
{
	UINT8 vis = LIST_ROWS;
	UINT8 row;
	r_last_px = 0U;

	if (count == 0U)
	{
		s4_wide_begin(8U);
		strcpy((char *)disp_buf, ZHS_EMPTY_RECENT);
		s4_wide_colors(3U, 2U, 2U);
		if (cfg_font_small)
			s4_wide_text10(3U, 50U, disp_buf, 150U);
		else
			s4_wide_text12(3U, 44U, disp_buf, 150U);
		s4_wide_commit_8rows(tab_id, S4_BAR_RECENT, 0xFFU, 0U, 0U);
		return;
	}

	s4_page_begin();
	for (row = 0U; row < vis; row++)
	{
		if (row < count)
			s4_stage_recent_row(row, row);
	}
	s6_list_cache_save_b(3U, 0U, count);
	s4_prepare_list_shell(tab_id, S4_BAR_RECENT, (UINT16)(sel + 1U), count);
	s4_defer_cursor((sel < vis) ? sel : 0xFFU);
	s4_page_commit();
}

void list_zh_recent(UINT8 count, UINT8 sel) __banked
{
	list_zh_recent_tab(3U, count, sel);
}

void list_zh_recent_refresh(UINT8 top, UINT8 old_sel, UINT8 new_sel, UINT8 total) __banked
{
	UINT8 vis = LIST_ROWS;
	const UINT8 *p, *base;
	UINT8 old_row;

	if (r_last_px != 0U && old_sel >= top && (UINT8)(old_sel - top) < vis)
	{
		old_row = (UINT8)(old_sel - top);
		HW_BANK = RECENT_sram_bank;
		hw_set_page(A000Address_SRAM);
		p = pFilename_buffer[old_sel].filename;
		base = (const UINT8 *)my_strrchr((const char *)p, '/');
		base = (base == NULL) ? p : (base + 1U);
		build_clean_name(base, 0U, disp_buf);
		s4_scroll_row12(old_row, disp_buf, 0U);
	}
	r_last_px = 0U;

	if (new_sel >= top && (UINT8)(new_sel - top) < vis)
		s4_set_cursor((UINT8)(new_sel - top));

	s4_update_bottom_count((UINT16)(new_sel + 1U), total);
}

void list_zh_recent_loop(UINT16 shift, UINT8 top, UINT8 sel, UINT8 count) __banked
{
	UINT8 vis = LIST_ROWS;
	const UINT8 *p, *base;
	UINT8 row;
	UINT16 full_w, px;

	if (sel >= count || sel < top) return;
	row = (UINT8)(sel - top);
	if (row >= vis) return;

	HW_BANK = RECENT_sram_bank;
	hw_set_page(A000Address_SRAM);

	p = pFilename_buffer[sel].filename;
	base = (const UINT8 *)my_strrchr((const char *)p, '/');
	base = (base == NULL) ? p : (base + 1U);
	build_clean_name(base, 0U, disp_buf);

	full_w = s4_list_text_width(disp_buf);
	if (full_w <= S6_VIEW_W) return;

	px = calc_scroll_px((UINT32)shift, (UINT16)(full_w - S6_VIEW_W));
	if (px == r_last_px) return;
	r_last_px = px;
	s4_scroll_row12(row, disp_buf, px);
}
