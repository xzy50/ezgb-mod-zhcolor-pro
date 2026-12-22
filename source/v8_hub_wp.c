/* ============================================================================
   v8_hub_wp.c  -  EZ-Flash Junior v8.0 Bank 58 Feature Engine:
     1. SRAM Bank 17 Persistent Paths: HOMEDIR (0xA500), WPPATH (0xA580), Tab0/1
     2. [媒体] 1-Frame 3-Category Hub: 音乐 (/music), 阅读 (/book), 图片 (/image)
     3. [设置] Row 4 首页设置 Dedicated Folder Picker (SD卡 / Subfolder lock)
     4. [START] Non-Muting 3-Mode Loop Toast (列表循环 / 单曲循环 / 播完即停)
     5. [设置] Row 5 音乐画报 Zero-Glitch LCDC.7=1 16B-Micro-Burst Engine
   ========================================================================== */

#include <gb/gb.h>
#include <gb/cgb.h>
#include <string.h>

#pragma bank 58

#include "ezgb_hw.h"
#include "main.h"
#include "ff.h"
#include "Bank_fun.h"
#include "ezcfg.h"
#include "ui_zh.h"
#include "s4_assets.h"
#include "zh_str.h"
#include "theme_wp.h"
#include "wavplay_viz.h"
#include "v8_hub_wp.h"

extern FATFS EZcardFs;
extern FM_FILE_FS *pFilename_buffer;
extern UINT16 game_folder_total;
extern UINT8  readdir_fail;
extern TCHAR  currentpath[MAX_path_len];
extern TCHAR  currentpath_temp[MAX_path_len];
extern TCHAR  lfname_temp[MAX_path_len];
extern UINT8  s4_page_buf[1808];
extern UINT8  zh_gbuf[24];
extern UINT8  s6_scan_media;

extern UINT8  browser_open_cur_dir(UINT8 *stage_out) __banked;
extern void   browser_nav_reset_root(void) __banked;
extern void   browser_nav_enter(UINT32 sclust) __banked;
extern void   browser_nav_up(void) __banked;
extern void   browser_cache_inv(UINT8 mask) __banked;
extern void   Read_all_DIR(void) __banked;

/* Exposed in Bank 51 theme_wp.c */
extern void   wp_read_rtc_b(UINT8 *dt6) __banked;
extern void   wp_load_active_sram30_b(void) __banked;
extern UINT8  wp_stage_music_clock_sram14_b(UINT8 style, const UINT8 *dt6, UINT8 build_ty15) __banked;
extern void   th_fetch_theme_pack128_b(UINT8 *dst128) __banked;
extern UINT8  wav_is_midi_mode;
extern void   wav_fmt_mmss_b(UINT16 sec, UINT8 *out6) __banked;

UINT8  cfg_music_wp  = 1U;
UINT8  wav_loop_mode = 0U;
UINT8  v8_mwp_active = 0U;
UINT16 v8_mwp_idle_frames = 0U;
UINT8  v8_mwp_staged_px;
UINT16 v8_mwp_staged_sec;

static UINT8 s_media_hub_sel = 0U;

/* ============================================================================
   1. SRAM Bank 17 (SAVE_info_sram_bank) Path Storage (0xA500..0xA7FF)
      - 0xA500..0xA57F: 'H','D', homedir[0..96]
      - 0xA580..0xA5FF: 'W','P', wppath[0..96]
      - 0xA600..0xA6FF: Tab 0 [文件] active path
      - 0xA700..0xA7FF: Tab 1 [媒体] active path
   ========================================================================== */

#define SR17_HOMEDIR_PTR  ((UINT8 *)0xA500U)
#define SR17_WPPATH_PTR   ((UINT8 *)0xA580U)
#define SR17_TAB0_PTR     ((char  *)0xA600U)
#define SR17_TAB1_PTR     ((char  *)0xA700U)

static UINT8 v8_up_ch(UINT8 c)
{
	return (c >= 'a' && c <= 'z') ? (UINT8)(c - 0x20U) : c;
}

static UINT8 v8_same_path_ci(const char *a, const char *b)
{
	while (*a && *b)
	{
		if (v8_up_ch((UINT8)*a) != v8_up_ch((UINT8)*b))
			return 0U;
		a++;
		b++;
	}
	return (*a == 0 && *b == 0) ? 1U : 0U;
}

void s6_save_tab_path_b(UINT8 media_slot, const char *src) __banked
{
	char *dst = media_slot ? SR17_TAB1_PTR : SR17_TAB0_PTR;
	UINT8 i = 0U;
	HW_BANK = SAVE_info_sram_bank;
	hw_set_page(A000Address_SRAM);
	if (src)
	{
		for (; i < 250U && src[i]; i++)
			dst[i] = src[i];
	}
	dst[i] = 0;
	HW_BANK = 0U;
	hw_set_page(A000Address_TF);
}

void s6_load_tab_path_b(UINT8 media_slot, char *dst) __banked
{
	const char *src = media_slot ? SR17_TAB1_PTR : SR17_TAB0_PTR;
	UINT8 i = 0U;
	HW_BANK = SAVE_info_sram_bank;
	hw_set_page(A000Address_SRAM);
	if (src[0] == '/' && (UINT8)src[0] != 0xFFU)
	{
		for (; i < (MAX_path_len - 1U) && src[i] && (UINT8)src[i] != 0xFFU; i++)
			dst[i] = src[i];
	}
	dst[i] = 0;
	if (dst[0] != '/') { dst[0] = '/'; dst[1] = 0; }
	HW_BANK = 0U;
	hw_set_page(A000Address_TF);
}

void cfg_wppath_get_b(char *dst) __banked
{
	const UINT8 *p = SR17_WPPATH_PTR;
	UINT8 i = 0U;
	HW_BANK = SAVE_info_sram_bank;
	hw_set_page(A000Address_SRAM);
	if (p[0] == 'W' && p[1] == 'P' && p[2] == '/')
	{
		for (; i < WPPATH_MAX && p[2U + i] && p[2U + i] != 0xFFU; i++)
			dst[i] = (char)p[2U + i];
	}
	dst[i] = 0;
	HW_BANK = 0U;
	hw_set_page(A000Address_TF);
}

void cfg_wppath_set_b(const char *src) __banked
{
	UINT8 *p = SR17_WPPATH_PTR;
	UINT8 i = 0U;
	HW_BANK = SAVE_info_sram_bank;
	hw_set_page(A000Address_SRAM);
	p[0] = 'W';
	p[1] = 'P';
	if (src && src[0] == '/')
	{
		for (; i < WPPATH_MAX && src[i]; i++)
			p[2U + i] = (UINT8)src[i];
	}
	p[2U + i] = 0U;
	HW_BANK = 0U;
	hw_set_page(A000Address_TF);
}

UINT8 cfg_wppath_has_b(void) __banked
{
	const UINT8 *p = SR17_WPPATH_PTR;
	UINT8 ok;
	HW_BANK = SAVE_info_sram_bank;
	hw_set_page(A000Address_SRAM);
	ok = (UINT8)(p[0] == 'W' && p[1] == 'P' && p[2] == '/');
	HW_BANK = 0U;
	hw_set_page(A000Address_TF);
	return ok;
}

UINT8 cfg_wppath_basename_b(char *out24) __banked
{
	const UINT8 *p = SR17_WPPATH_PTR;
	const char *src = (const char *)(p + 2U);
	const char *g;
	UINT8 i;
	HW_BANK = SAVE_info_sram_bank;
	hw_set_page(A000Address_SRAM);
	if (p[0] != 'W' || p[1] != 'P' || src[0] != '/')
	{
		out24[0] = 0;
		HW_BANK = 0U;
		hw_set_page(A000Address_TF);
		return 0U;
	}
	g = src;
	for (i = 0U; i < WPPATH_MAX && src[i] && (UINT8)src[i] != 0xFFU; i++)
		if (src[i] == '/') g = src + i + 1U;
	if (!*g)
	{
		out24[0] = 0;
		HW_BANK = 0U;
		hw_set_page(A000Address_TF);
		return 0U;
	}
	for (i = 0U; i < 22U && g[i] && g[i] != '.'; i++)
		out24[i] = g[i];
	out24[i] = 0;
	HW_BANK = 0U;
	hw_set_page(A000Address_TF);
	return (UINT8)(i > 0U);
}

void cfg_homedir_get_b(char *dst) __banked
{
	const UINT8 *p = SR17_HOMEDIR_PTR;
	UINT8 i = 0U;
	HW_BANK = SAVE_info_sram_bank;
	hw_set_page(A000Address_SRAM);
	if (p[0] == 'H' && p[1] == 'D' && p[2] == '/' && p[3] != 0U && p[3] != 0xFFU)
	{
		for (; i < HOMEDIR_MAX && p[2U + i] && p[2U + i] != 0xFFU; i++)
			dst[i] = (char)p[2U + i];
		while (i > 1U && dst[i - 1U] == '/') i--;
		dst[i] = 0;
	}
	else
	{
		dst[0] = '/';
		dst[1] = 0;
	}
	HW_BANK = 0U;
	hw_set_page(A000Address_TF);
}

void cfg_homedir_set_b(const char *src) __banked
{
	UINT8 *p = SR17_HOMEDIR_PTR;
	UINT8 i = 0U;
	HW_BANK = SAVE_info_sram_bank;
	hw_set_page(A000Address_SRAM);
	p[0] = 'H';
	p[1] = 'D';
	if (src && src[0] == '/' && src[1] != 0)
	{
		for (; i < HOMEDIR_MAX && src[i]; i++)
			p[2U + i] = (UINT8)src[i];
		while (i > 1U && p[2U + i - 1U] == '/') i--;
		p[2U + i] = 0U;
	}
	else
	{
		p[2] = '/';
		p[3] = 0U;
	}
	HW_BANK = 0U;
	hw_set_page(A000Address_TF);
}

UINT8 cfg_homedir_has_b(void) __banked
{
	const UINT8 *p = SR17_HOMEDIR_PTR;
	UINT8 ok;
	HW_BANK = SAVE_info_sram_bank;
	hw_set_page(A000Address_SRAM);
	ok = (UINT8)(p[0] == 'H' && p[1] == 'D' && p[2] == '/' && p[3] != 0U && p[3] != 0xFFU);
	HW_BANK = 0U;
	hw_set_page(A000Address_TF);
	return ok;
}

void cfg_homedir_label_b(char *out26) __banked
{
	char hd[HOMEDIR_MAX + 2U];
	const char *g;
	UINT8 i, out = 0U;

	if (!cfg_homedir_has_b())
	{
		strcpy(out26, ZHS_VAL_SDCARD);
		strcat(out26, " >");
		return;
	}
	cfg_homedir_get_b(hd);
	g = hd;
	for (i = 0U; hd[i]; i++)
		if (hd[i] == '/' && hd[i + 1U]) g = hd + i + 1U;
	if (*g == '/') g++;
	if (!*g)
	{
		strcpy(out26, ZHS_VAL_SDCARD);
		strcat(out26, " >");
		return;
	}
	/* Copy up to 8 chars / 4 GBK characters safely without splitting a 2-byte GBK char */
	i = 0U;
	while (g[i] && out < 12U)
	{
		if ((UINT8)g[i] >= 0x80U)
		{
			if (!g[i + 1U] || (UINT8)(out + 2U) > 12U) break;
			out26[out++] = g[i++];
			out26[out++] = g[i++];
		}
		else
		{
			out26[out++] = g[i++];
		}
	}
	out26[out++] = ' ';
	out26[out++] = '>';
	out26[out]   = 0;
}

void v8_init_homedir_path_b(void) __banked
{
	cfg_homedir_get_b(currentpath);
	if (currentpath[0] == '/' && currentpath[1] != 0)
	{
		hw_set_page(A000Address_TF);
		if (f_chdir(currentpath) != FR_OK)
		{
			/* Auto-fallback to SD root if chosen HOMEDIR was deleted/renamed on PC */
			currentpath[0] = '/';
			currentpath[1] = 0;
			cfg_homedir_set_b("/");
		}
	}
	s6_save_tab_path_b(0U, currentpath);
}

UINT8 v8_at_file_root_b(void) __banked
{
	char hd[HOMEDIR_MAX + 2U];
	if (currentpath[0] == '/' && currentpath[1] == 0)
		return 1U;
	if (!cfg_homedir_has_b())
		return 0U;
	cfg_homedir_get_b(hd);
	return v8_same_path_ci(currentpath, hd);
}

UINT8 v8_at_media_cat_root_b(void) __banked
{
	UINT8 i, slashes = 0U;
	for (i = 0U; currentpath[i]; i++)
		if (currentpath[i] == '/') slashes++;
	return (slashes <= 1U) ? 1U : 0U;
}

/* ============================================================================
   2. [媒体] 1-Frame 3-Category Hub (音乐 / 阅读 / 图片)
   ========================================================================== */

extern UINT8 boot_regs[8];

static UINT8 v8_show_hqmusic(void)
{
	/* boot_regs: [0]=F [1]=A [2]=C [3]=B; GBA leaves B bit0=1, GBC leaves 0 */
	return (UINT8)(cgb_mode && ((boot_regs[3] & 0x01U) == 0U));
}

static void v8_render_media_hub(UINT8 sel)
{
	UINT8 show_hq = v8_show_hqmusic();
	UINT8 row = 0U;
	s6_list_cache_inv_b();
	s4_page_begin();
	strcpy(lfname_temp, ZHS_MEDIA_MUSIC);
	s4_page_set_row(row++, S6_KIND_CAT_MUSIC,   (const UINT8 *)lfname_temp);
	if (show_hq)
	{
		strcpy(lfname_temp, ZHS_MEDIA_HQMUSIC);
		s4_page_set_row(row++, S6_KIND_CAT_HQMUSIC, (const UINT8 *)lfname_temp);
	}
	strcpy(lfname_temp, ZHS_MEDIA_READ);
	s4_page_set_row(row++, S6_KIND_CAT_READ,    (const UINT8 *)lfname_temp);
	if (cgb_mode)
	{
		strcpy(lfname_temp, ZHS_MEDIA_IMAGE);
		s4_page_set_row(row++, S6_KIND_CAT_IMAGE,   (const UINT8 *)lfname_temp);
	}
	s4_prepare_list_shell(1U, S4_BAR_MEDIA_HUB, (UINT16)(sel + 1U), row);
	s4_defer_cursor(sel);
	s4_page_commit();
	s6_list_cache_inv_b();
}

UINT8 v8_media_hub_loop_b(void) __banked
{
	static const char * const cat_paths[4] = { "/music", "/gbm", "/book", "/image" };
	static const UINT8 cat_modes[4]        = { 1U, 5U, 2U, 3U };
	UINT8  show_hq = v8_show_hqmusic();
	UINT8  nitems  = (UINT8)(2U + show_hq + (cgb_mode ? 1U : 0U));
	UINT8  sel = (s_media_hub_sel < nitems) ? s_media_hub_sel : 0U;
	UINT16 idle_frames = 0U, idle_lim;
	UINT8  idle_sys_t, raw_pad, keys;

	v8_render_media_hub(sel);
	pad_take();
	idle_sys_t = (UINT8)sys_time;

	while (1)
	{
		wait_vbl_done();
		raw_pad = joypad();
		keys    = pad_menu();

		if (raw_pad || keys)
		{
			idle_frames = 0U;
			idle_sys_t  = (UINT8)sys_time;
		}
		else
		{
			idle_lim = wp_idle_threshold_frames();
			if (idle_lim != 0U)
			{
				UINT8 dt = (UINT8)((UINT8)sys_time - idle_sys_t);
				idle_sys_t = (UINT8)sys_time;
				if (dt == 0U || dt > 16U) dt = 1U;
				idle_frames = (UINT16)(idle_frames + dt);
				if (idle_frames >= idle_lim)
				{
					idle_frames = 0U;
					wp_enter_standby();
					v8_render_media_hub(sel);
					pad_take();
					idle_sys_t = (UINT8)sys_time;
					continue;
				}
			}
		}

		if (!keys) continue;

		if (keys & J_SELECT)
		{
			s_media_hub_sel = sel;
			return 0U; /* Advance to Tab 2 [收藏] */
		}
		if (keys & J_UP)
		{
			sel = (sel > 0U) ? (UINT8)(sel - 1U) : (UINT8)(nitems - 1U);
			s_media_hub_sel = sel;
			s4_set_cursor(sel);
			s4_update_bottom_count((UINT16)(sel + 1U), nitems);
		}
		else if (keys & J_DOWN)
		{
			sel = (sel < (UINT8)(nitems - 1U)) ? (UINT8)(sel + 1U) : 0U;
			s_media_hub_sel = sel;
			s4_set_cursor(sel);
			s4_update_bottom_count((UINT16)(sel + 1U), nitems);
		}
		else if (keys & J_A)
		{
			UINT8 idx = (!show_hq && sel >= 1U) ? (UINT8)(sel + 1U) : sel;
			s_media_hub_sel = sel;
			s6_scan_media   = cat_modes[idx]; /* 1=Music, 5=HQ .GBM, 2=Book, 3=Image */
			strcpy(currentpath, cat_paths[idx]);
			browser_nav_reset_root();
			browser_cache_inv(2U);
			{
				UINT8 tries;
				FRESULT cr = FR_DISK_ERR;
				for (tries = 0U; tries < 3U; tries++)
				{
					EZcardFs.winsect = 0xFFFFFFFFUL;
					HW_BANK = 0U;
					hw_set_page(A000Address_TF);
					cr = f_chdir(currentpath);
					if (cr == FR_OK || cr == FR_NO_PATH || cr == FR_NO_FILE)
						break;
					hw_sd_control(0U);
					delay(20U);
				}
				if (cr == FR_OK)
					return 1U;
				if (cr != FR_NO_PATH && cr != FR_NO_FILE)
					return 1U; /* Delegate genuine SD bus faults to sdlist.c 3-try recovery/diagnostic */
			}
			/* Missing /music, /gbm, /book, or /image on TF card -> open clean 0/0 empty view! */
			return 2U;
		}
	}
}

/* ============================================================================
   3. [设置 -> 首页设置] Dedicated Folder Picker (Virtual Row 0 + Subfolders)
   ========================================================================== */

static void v8_picker_draw_page(UINT16 top, UINT8 sel_row, UINT16 vtot)
{
	UINT8 vis = cfg_font_small ? 10U : 8U;
	UINT8 r;

	s6_list_cache_inv_b();
	s4_page_begin();
	for (r = 0U; r < vis; r++)
	{
		UINT16 vidx = (UINT16)(top + r);
		if (vidx >= vtot)
		{
			s4_page_set_row(r, S6_KIND_NONE, 0);
		}
		else if (vidx == 0U)
		{
			if (currentpath[0] == '/' && currentpath[1] == 0)
			{
				strcpy(lfname_temp, ZHS_HOME_SDROOT);
				s4_page_set_row(r, S6_KIND_SD_ROOT, (const UINT8 *)lfname_temp);
			}
			else
			{
				const char *g = currentpath;
				UINT8 i;
				for (i = 0U; currentpath[i]; i++)
					if (currentpath[i] == '/' && currentpath[i + 1U]) g = currentpath + i + 1U;
				strcpy(lfname_temp, ZHS_HOME_USECUR);
				strncat(lfname_temp, g, 40U);
				s4_page_set_row(r, S6_KIND_SD_ROOT, (const UINT8 *)lfname_temp);
			}
		}
		else
		{
			UINT16 didx = (UINT16)(vidx - 1U);
			hw_set_page(A000Address_SRAM);
			HW_BANK = (UINT8)(Folder_sram_bank + (UINT8)(didx >> 5));
			strncpy(lfname_temp, (const char *)pFilename_buffer[didx & 31U].filename, 120U);
			lfname_temp[120] = 0;
			HW_BANK = 0U;
			hw_set_page(A000Address_TF);
			s4_page_set_row(r, S6_KIND_DIR, (const UINT8 *)lfname_temp);
		}
	}
	s4_prepare_list_shell(3U, S4_BAR_HOMEDIR, (UINT16)(top + sel_row + 1U), vtot);
	s4_defer_cursor(sel_row);
	s4_page_commit();
	s6_list_cache_inv_b();
}

static void v8_picker_scan_cur(void)
{
	UINT8 err_st = 0U;
	UINT8 prev_media = s6_scan_media;
	s6_scan_media = 4U; /* Dirs-only scan mode */
	game_folder_total = 0U;
	readdir_fail = 0U;
	if (browser_open_cur_dir(&err_st) == FR_OK)
		Read_all_DIR();
	if (readdir_fail)
	{
		game_folder_total = 0U;
		readdir_fail = 0U;
	}
	s6_scan_media = prev_media;
}

static UINT8 v8_commit_chosen_homedir(const char *chosen)
{
	cfg_homedir_set_b(chosen);
	s6_save_tab_path_b(0U, chosen);
	browser_cache_inv(3U);
	cfg_changed(CFG_OTHER);
	cfg_flush();
	return 1U;
}

UINT8 v8_homedir_picker_b(void) __banked
{
	UINT16 top = 0U, vtot;
	UINT8  sel = 0U, vis, keys;

	currentpath[0] = '/';
	currentpath[1] = 0;
	browser_nav_reset_root();
	browser_cache_inv(3U);

rescan_dir:
	v8_picker_scan_cur();
	vtot = (UINT16)(game_folder_total + 1U); /* Row 0 = SD卡 / [选此目录] */
	top  = 0U;
	sel  = 0U;
	v8_picker_draw_page(top, sel, vtot);
	pad_take();

	while (1)
	{
		wait_vbl_done();
		vis  = cfg_font_small ? 10U : 8U;
		keys = pad_menu();
		if (!keys) continue;

		if (keys & J_B)
		{
			if (currentpath[0] == '/' && currentpath[1] != 0)
			{
				UINT16 plen = (UINT16)strlen(currentpath);
				while (plen > 1U && currentpath[plen - 1U] != '/') plen--;
				if (plen > 1U) currentpath[plen - 1U] = 0;
				else { currentpath[0] = '/'; currentpath[1] = 0; }
				browser_nav_up();
				goto rescan_dir;
			}
			/* Cancel at root: restore Tab 0 path cleanly */
			s6_load_tab_path_b(0U, currentpath);
			browser_nav_reset_root();
			browser_cache_inv(3U);
			return 0U;
		}

		if (keys & J_UP)
		{
			if (sel > 0U)
			{
				sel--;
				s4_set_cursor(sel);
				s4_update_bottom_count((UINT16)(top + sel + 1U), vtot);
			}
			else if (top > 0U)
			{
				top--;
				v8_picker_draw_page(top, sel, vtot);
			}
			else if (vtot > 1U)
			{
				if (vtot > vis) { top = (UINT16)(vtot - vis); sel = (UINT8)(vis - 1U); v8_picker_draw_page(top, sel, vtot); }
				else { sel = (UINT8)(vtot - 1U); s4_set_cursor(sel); s4_update_bottom_count(vtot, vtot); }
			}
		}
		else if (keys & J_DOWN)
		{
			if ((UINT8)(sel + 1U) < vis && (UINT16)(top + sel + 1U) < vtot)
			{
				sel++;
				s4_set_cursor(sel);
				s4_update_bottom_count((UINT16)(top + sel + 1U), vtot);
			}
			else if ((UINT16)(top + vis) < vtot)
			{
				top++;
				v8_picker_draw_page(top, sel, vtot);
			}
			else if (vtot > 1U)
			{
				top = 0U; sel = 0U;
				v8_picker_draw_page(top, sel, vtot);
			}
		}
		else if (keys & J_LEFT)
		{
			if (top > 0U)
			{
				top = (top > vis) ? (UINT16)(top - vis) : 0U;
				v8_picker_draw_page(top, sel, vtot);
			}
			else if (sel > 0U)
			{
				sel = 0U;
				s4_set_cursor(0U);
				s4_update_bottom_count(1U, vtot);
			}
		}
		else if (keys & J_RIGHT)
		{
			if ((UINT16)(top + vis) < vtot)
			{
				top = ((UINT16)(top + (UINT16)(vis << 1)) <= vtot) ? (UINT16)(top + vis) : (UINT16)(vtot - vis);
				if ((UINT16)(top + sel) >= vtot) sel = (UINT8)(vtot - top - 1U);
				v8_picker_draw_page(top, sel, vtot);
			}
			else if ((UINT16)(top + sel + 1U) < vtot)
			{
				sel = (UINT8)(vtot - top - 1U);
				s4_set_cursor(sel);
				s4_update_bottom_count(vtot, vtot);
			}
		}
		else if (keys & (J_A | J_START))
		{
			UINT16 vidx = (UINT16)(top + sel);
			if (vidx == 0U)
			{
				/* Row 0: Both [A] and [START] confirm current root/directory! */
				return v8_commit_chosen_homedir(currentpath);
			}
			else
			{
				UINT16 didx = (UINT16)(vidx - 1U);
				UINT32 sclust;
				UINT16 clen, nlen;

				hw_set_page(A000Address_SRAM);
				HW_BANK = (UINT8)(Folder_sram_bank + (UINT8)(didx >> 5));
				strncpy(lfname_temp, (const char *)pFilename_buffer[didx & 31U].filename, 120U);
				lfname_temp[120] = 0;
				sclust = pFilename_buffer[didx & 31U].fsize;
				HW_BANK = 0U;
				hw_set_page(A000Address_TF);

				clen = (UINT16)strlen(currentpath);
				nlen = (UINT16)strlen(lfname_temp);
				if ((UINT16)((clen == 1U ? 1U : (UINT16)(clen + 1U)) + nlen) > HOMEDIR_MAX)
					continue;

				strcpy(currentpath_temp, currentpath);
				if (currentpath_temp[1] != 0) strcat(currentpath_temp, "/");
				strcat(currentpath_temp, lfname_temp);

				if (keys & J_START)
				{
					/* [START] on folder row: directly select highlighted folder as HOMEDIR! */
					return v8_commit_chosen_homedir(currentpath_temp);
				}
				else
				{
					/* [A] on folder row: enter subfolder to inspect or pick deeper folder */
					browser_nav_enter(sclust);
					strcpy(currentpath, currentpath_temp);
					goto rescan_dir;
				}
			}
		}
	}
}

/* ============================================================================
   4. Non-Muting [START] 3-Mode Loop Toast (tx=13..18, y=114..123, 0ms Audio Gap)
   ========================================================================== */

void v8_draw_loop_toast_b(UINT8 mode_or_restore, const UINT8 *tot_mmss) __banked
{
	/* 6 tiles wide: tx=13..18 (x=104..151), 10 scanlines: y=114..123 */
	UINT8 lbuf[60];
	UINT8 r, c;

	memset(lbuf, 0, 60U);
	if (mode_or_restore < WAV_LOOP_COUNT)
	{
		static const char * const lnames[3] = {
			ZHS_LOOP_LIST, ZHS_LOOP_ONE, ZHS_LOOP_STOP
		};
		const UINT8 *s = (const UINT8 *)lnames[mode_or_restore];
		UINT8 xr = 4U; /* x = 104 + 4 = 108..147 (40px wide, aligns right edge 147 with tot_mmss!) */
		while (*s && (UINT8)(xr + 10U) <= 48U)
		{
			UINT8 c1 = *s++;
			UINT8 c2 = *s++;
			if (zh_fetch10(c1, c2, zh_gbuf))
			{
				UINT8 col = (UINT8)(xr >> 3);
				UINT8 sh  = (UINT8)(xr & 7U);
				UINT8 inv = (UINT8)(8U - sh);
				for (r = 0U; r < 10U; r++)
				{
					UINT8 b0 = zh_gbuf[(UINT8)(r << 1)];
					UINT8 b1 = zh_gbuf[(UINT8)((r << 1) + 1U)];
					if (!(b0 | b1)) continue;
					if (sh == 0U)
					{
						lbuf[(UINT8)(r * 6U + col)] |= b0;
						if ((UINT8)(col + 1U) < 6U) lbuf[(UINT8)(r * 6U + col + 1U)] |= b1;
					}
					else
					{
						lbuf[(UINT8)(r * 6U + col)] |= (UINT8)(b0 >> sh);
						if ((UINT8)(col + 1U) < 6U)
							lbuf[(UINT8)(r * 6U + col + 1U)] |= (UINT8)((UINT8)(b0 << inv) | (UINT8)(b1 >> sh));
						if ((UINT8)(col + 2U) < 6U)
							lbuf[(UINT8)(r * 6U + col + 2U)] |= (UINT8)(b1 << inv);
					}
				}
			}
			xr = (UINT8)(xr + 10U);
		}
	}
	else if (tot_mmss)
	{
		/* Restore tot_mmss at x = 118..147 -> xr = 118 - 104 = 14 */
		UINT8 i;
		for (i = 0U; i < 5U && tot_mmss[i]; i++)
		{
			UINT8 xr  = (UINT8)(14U + (UINT8)(i * 6U));
			UINT8 col = (UINT8)(xr >> 3);
			UINT8 sh  = (UINT8)(xr & 7U);
			UINT8 inv = (UINT8)(8U - sh);
			UINT8 ch  = tot_mmss[i];
			if (ch < 0x20U || ch > 0x7EU) continue;
			for (r = 0U; r < 10U; r++)
			{
				UINT8 gb = S4_ASC10[(UINT16)(ch - 0x20U) * 10U + r];
				if (!gb) continue;
				lbuf[(UINT8)(r * 6U + col)] |= (UINT8)(gb >> sh);
				if (sh && (UINT8)(col + 1U) < 6U)
					lbuf[(UINT8)(r * 6U + col + 1U)] |= (UINT8)(gb << inv);
			}
		}
	}

	for (r = 0U; r < 10U; r++)
	{
		const UINT8 *sr = &lbuf[(UINT8)(r * 6U)];
		UINT8 py = (UINT8)(114U + r);
		for (c = 0U; c < 6U; c++)
			s4_rmw_tile_xy((UINT8)(13U + c), py, 0x00U, sr[c], sr[c]);
	}
}

/* ============================================================================
   5. [音乐画报] Zero-Spin 1-VBlank-Locked Standby-Speed Poster + RTC Engine
      - Zero Audio Stutter & Standby-Matched Transition Speed (~0.70s Enter / ~0.30s Wake):
        * Full 360-tile APA Player screen + 32x18 attrs + OAM pre-snapshotted once into
          menu-idle SRAM Bank 12 (`MWP_PBAK_BANK`) at track/style open (`0` live VRAM readbacks!).
        * Active scanlines (`v8_music_wp_prep_b`, `LY < 135`) pre-compute scaled 128B RGB555
          palettes, tilemaps, and live progress/timestamp patches with interrupts 100% enabled.
        * VBlank commit (`v8_music_wp_vbl_b`) synchronizes once to `LY=143->144` (masking only
          `VBL_IFLAG` while keeping `TIM_IFLAG` 16.384kHz audio ISR live!), blasts <=3-block
          (`48B = 37us`) GDMA micro-bursts or 16B (`31.5us`) palette micro-bursts within
          `LY=144..150`, and NEVER spins into a second VBlank (`max_dv == 1` guaranteed!).
        * `v8_mwp_staged_px` tracks the exact progress-bar pixel committed to VRAM so post-wake
          `wav_step_progress_b` continues seamlessly with 0 mid-bar gaps!

      SRAM Bank 14 (`MWP_BANK` = `S6_SCR_CACHE_BANK`) Memory Map:
      - 0xA000..0xB67F (5,760 B): 360 .ewp 2bpp tiles (16B-aligned)
      - 0xB680..0xB7E7 (  360 B): 360 .ewp CGB attributes
      - 0xB7F0..0xB82F (   64 B): 64B .ewp CGB BGP0..7
      - 0xB830..0xB83F (   16 B): 16B Clock OBP0..1
      - 0xB840..0xBA3F (  512 B): Clock 8x16 sprite tiles (VRAM1 0x8600..0x87FF)
      - 0xBA40..0xBADF (  160 B): 40-entry OAM clock stage
      - 0xBAE0..0xBC1F (  320 B): Style 5 ty=15 etched row (20 tiles)
      - 0xBC20..0xBC23 (    4 B): [0]=0x5A valid, [1]=style, [2]=spr_cnt, [3]=last_min
      - 0xBC40..0xBCBF (  128 B): Pre-scaled 128B BGP0..7 + OBP0..7 ready for VBlank blast
      - 0xBCC0..0xBEFF (  576 B): 16B-aligned 32x18 tilemap / attr GDMA staging buffer
      - 0xBF80..0xBFFF (  128 B): Live Player BGP0..7 + OBP0..7 snapshot

      SRAM Bank 12 (`MWP_PBAK_BANK`, 100% free during kernel menu & music player):
      - 0xA000..0xB67F (5,760 B): Full 360-tile APA Player screen (`0x8100..0x977F`)
      - 0xB680..0xB8BF (  576 B): Full 32x18 Player CGB BG attribute map (`0x9800..0x9A3F`)
      - 0xB8C0..0xB95F (  160 B): Full 40-sprite Player `shadow_OAM` snapshot
      - 0xB960..0xB987 (   40 B): Saved `y=16` top divider 2bpp line (`20 x 2B`)
      - 0xB990         (    1 B): `0x5A` Player snapshot valid marker
      - 0xBA00..0xBDFF (1,024 B): Clock staging preservation scratch (theme_wp.c)
   ========================================================================== */

#define MWP_BANK          S6_SCR_CACHE_BANK
#define MWP_TILES_OFF     0xA000U
#define MWP_ATTRS_OFF     0xB680U
#define MWP_BGP_OFF       0xB7F0U
#define MWP_OBP_OFF       0xB830U
#define MWP_SPR_OFF       0xB840U
#define MWP_OAM_OFF       0xBA40U
#define MWP_TY15_OFF      0xBAE0U
#define MWP_META_PTR      ((UINT8 *)0xBC20U)
#define MWP_SCALED_PAL128 0xBC40U
#define MWP_MAP_SCRATCH   0xBCC0U
#define MWP_UI_PAL128     0xBF80U

#define MWP_PBAK_BANK     12U
#define MWP_PBAK_TILES    0xA000U
#define MWP_PBAK_ATTRS    0xB680U
#define MWP_PBAK_OAM      0xB8C0U
#define MWP_PBAK_Y16      0xB960U
#define MWP_PBAK_VALID    ((UINT8 *)0xB990U)

#define EWP30_PAL_OFF     0xA010U
#define EWP30_TILES_OFF   0xA050U
#define EWP30_ATTRS_OFF   0xB6D0U

#define MWP_VOP_WAIT      0U
#define MWP_VOP_PAL       1U
#define MWP_VOP_CLK_UPD   2U

static UINT8  s_mwp_sub;
static UINT8  s_mwp_lvl;
static UINT8  s_mwp_hold;
static UINT8  s_mwp_vop;
static UINT16 s_mwp_blk_off;

static UINT16 s_mwp_gsrc;
static UINT16 s_mwp_gdst;
static UINT8  s_mwp_gcnt;
static UINT8  s_mwp_gvbk;
static const UINT8 *s_mwp_pptr;

void v8_music_wp_prestage_b(void) __banked
{
	UINT8 rtc_dt[6];
	UINT8 clk_style, spr_cnt;
	UINT16 off;

	v8_mwp_active      = 0U;
	v8_mwp_idle_frames = 0U;
	v8_mwp_staged_px   = 0U;
	v8_mwp_staged_sec  = 0U;
	s_mwp_sub          = 0U;
	s_mwp_lvl          = 8U;
	s_mwp_hold         = 0U;
	s_mwp_vop          = MWP_VOP_WAIT;
	s_mwp_blk_off      = 0U;

	hw_set_page(A000Address_SRAM);
	HW_BANK = MWP_BANK;
	MWP_META_PTR[0] = 0U;
	HW_BANK = MWP_PBAK_BANK;
	*MWP_PBAK_VALID = 0U;
	HW_BANK = 0U;
	hw_set_page(A000Address_TF);

	if (!cgb_mode || !cfg_music_wp || cfg_wp_mode == 0U)
		return;

	/* 1. Load active .ewp into SRAM Bank 30 while gfil is completely free */
	wp_load_active_sram30_b();

	/* 2. Copy 5,760B tiles + 360B attrs + 64B BGP from SRAM Bank 30 -> SRAM Bank 14 */
	for (off = 0U; off < 5760U; off = (UINT16)(off + 512U))
	{
		UINT16 chunk = (UINT16)(5760U - off);
		if (chunk > 512U) chunk = 512U;
		hw_set_page(A000Address_SRAM);
		HW_BANK = 30U;
		memcpy(s4_page_buf, (const void *)(EWP30_TILES_OFF + off), chunk);
		HW_BANK = MWP_BANK;
		memcpy((void *)(MWP_TILES_OFF + off), s4_page_buf, chunk);
	}
	hw_set_page(A000Address_SRAM);
	HW_BANK = 30U;
	memcpy(s4_page_buf, (const void *)EWP30_ATTRS_OFF, 360U);
	memcpy(&s4_page_buf[384], (const void *)EWP30_PAL_OFF, 64U);
	HW_BANK = MWP_BANK;
	memcpy((void *)MWP_ATTRS_OFF, s4_page_buf, 360U);
	memcpy((void *)MWP_BGP_OFF, &s4_page_buf[384], 64U);
	HW_BANK = 0U;
	hw_set_page(A000Address_TF);

	/* 3. Stage initial RTC clock sprites (+ Style 5 etched ty=15) into SRAM Bank 14 */
	wp_read_rtc_b(rtc_dt);
	clk_style = (cfg_wp_clk < WP_CLK_COUNT) ? cfg_wp_clk : 1U;
	spr_cnt   = wp_stage_music_clock_sram14_b(clk_style, rtc_dt, 1U);

	hw_set_page(A000Address_SRAM);
	HW_BANK = MWP_BANK;
	MWP_META_PTR[0] = 0x5AU;
	MWP_META_PTR[1] = clk_style;
	MWP_META_PTR[2] = spr_cnt;
	MWP_META_PTR[3] = rtc_dt[0];
	HW_BANK = 0U;
	hw_set_page(A000Address_TF);
}

UINT8 v8_music_wp_can_enter_b(void) __banked
{
	UINT8 ok;
	if (!cgb_mode || !cfg_music_wp || cfg_wp_mode == 0U)
		return 0U;
	hw_set_page(A000Address_SRAM);
	HW_BANK = MWP_BANK;
	ok = (UINT8)(MWP_META_PTR[0] == 0x5AU);
	if (ok)
	{
		HW_BANK = MWP_PBAK_BANK;
		ok = (UINT8)((*MWP_PBAK_VALID & 0xFEU) == 0x5AU);
	}
	HW_BANK = 0U;
	hw_set_page(A000Address_TF);
	return ok;
}

/* Snapshot full 360-tile APA Player screen + 32x18 attrs + OAM once at track/style open (while audio is stopped!) */
void v8_music_wp_snapshot_player_b(void) __banked
{
	UINT8 ok, tx;
	if (!cgb_mode || !cfg_music_wp || cfg_wp_mode == 0U)
		return;
	hw_set_page(A000Address_SRAM);
	HW_BANK = MWP_BANK;
	ok = (UINT8)(MWP_META_PTR[0] == 0x5AU);
	HW_BANK = 0U;
	hw_set_page(A000Address_TF);
	if (!ok)
		return;

	wp_vram_read_sram_b(MWP_PBAK_BANK, 0x8100U, MWP_PBAK_TILES, 5760U, 0U);
	wp_vram_read_sram_b(MWP_PBAK_BANK, 0x9800U, MWP_PBAK_ATTRS,  576U, 1U);

	hw_set_page(A000Address_SRAM);
	HW_BANK = MWP_PBAK_BANK;
	memcpy((void *)MWP_PBAK_OAM, shadow_OAM, 160U);
	for (tx = 0U; tx < 20U; tx++)
	{
		const UINT8 *t2 = (const UINT8 *)(MWP_PBAK_TILES + 640U + ((UINT16)tx << 4));
		((UINT8 *)MWP_PBAK_Y16)[(UINT8)(tx << 1)]        = t2[0];
		((UINT8 *)MWP_PBAK_Y16)[(UINT8)((tx << 1) + 1U)] = t2[1];
	}
	*MWP_PBAK_VALID = 0x5AU;
	HW_BANK = 0U;
	hw_set_page(A000Address_TF);

	v8_mwp_staged_px  = wav_ui_px;
	v8_mwp_staged_sec = wav_ui_sec;
}

/* Refresh SRAM Bank 12 20x14 body + attrs between tracks when playlist auto-advances while inside [音乐画报]! */
void v8_music_wp_refresh_track_b(const UINT8 *title, const UINT8 *tot_mmss) __banked
{
	UINT8 *ab = &s4_page_buf[1024];
	UINT16 off;
	UINT8 tx, r;

	if (!v8_mwp_active)
		return;

	wav_viz_stage_body_b(title, tot_mmss, ab);

	hw_set_page(A000Address_SRAM);
	HW_BANK = MWP_PBAK_BANK;
	memcpy((void *)(MWP_PBAK_ATTRS + 64U), ab, 448U);
	for (off = 0U; off < 4480U; off = (UINT16)(off + 512U))
	{
		UINT16 chunk = (UINT16)(4480U - off);
		if (chunk > 512U) chunk = 512U;
		HW_BANK = 30U;
		memcpy(s4_page_buf, (const void *)(0xA000U + off), chunk);
		HW_BANK = MWP_PBAK_BANK;
		memcpy((void *)(MWP_PBAK_TILES + 640U + off), s4_page_buf, chunk);
	}
	HW_BANK = MWP_PBAK_BANK;
	for (tx = 0U; tx < 20U; tx++)
	{
		UINT8 *t2 = (UINT8 *)(MWP_PBAK_TILES + 640U + ((UINT16)tx << 4));
		t2[0] = ((const UINT8 *)MWP_PBAK_Y16)[(UINT8)(tx << 1)];
		t2[1] = ((const UINT8 *)MWP_PBAK_Y16)[(UINT8)((tx << 1) + 1U)];
	}
	HW_BANK = 0U;
	hw_set_page(A000Address_TF);

	if (wav_viz_style == WAV_STYLE_CASSETTE)
	{
		wav_cas_prepare_frame_b(0U, 0U, (const UINT8 *)0);
		hw_set_page(A000Address_SRAM);
		for (r = 0U; r < 6U; r++)
		{
			HW_BANK = 30U;
			memcpy(s4_page_buf, (const void *)(0xA000U + ((UINT16)r << 8)), 256U);
			HW_BANK = MWP_PBAK_BANK;
			memcpy((void *)(MWP_PBAK_TILES + (UINT16)(5U + r) * 320U + 32U), s4_page_buf, 256U);
		}
		HW_BANK = 0U;
		hw_set_page(A000Address_TF);
	}

	v8_mwp_staged_px  = 0U;
	v8_mwp_staged_sec = 0U;
}

/* Synchronize cleanly to LY=144 dot=0 masking ONLY VBL_IFLAG (keeping TIM_IFLAG 16.384kHz audio ISR 100% live!) */
static UINT8 s_mwp_last_vbl_t;
static UINT8 s_mwp_rtc_chk_t;

static UINT8 mwp_enter_vbl_lead(void)
{
	UINT8 saved_ie;
	UINT8 ly = LY_REG;
	/* If we are still in the SAME VBlank we already serviced (sys_time unchanged), wait for active frame first! */
	if (ly >= 144U && (UINT8)sys_time == s_mwp_last_vbl_t)
	{
		while (LY_REG >= 144U) {}
		ly = LY_REG;
	}
	/* If we arrived slightly after LY=144 (LY=144..148) on a NEW VBlank (e.g. slow SD card!), use THIS VBlank immediately! */
	if (ly >= 144U && ly <= 146U)
	{
		__asm__("di");
		saved_ie = IE_REG;
		IE_REG = (UINT8)(saved_ie & (UINT8)~VBL_IFLAG);
		__asm__("ei");
		return saved_ie;
	}
	if (ly > 146U)
	{
		while (LY_REG >= 144U) {}
	}
	while (LY_REG < 143U) {}
	__asm__("di");
	saved_ie = IE_REG;
	IE_REG = (UINT8)(saved_ie & (UINT8)~VBL_IFLAG);
	__asm__("ei");
	while (LY_REG < 144U) {}
	return saved_ie;
}

static void mwp_leave_vbl_lead(UINT8 saved_ie)
{
	__asm__("di");
	IE_REG = saved_ie;
	__asm__("ei\n\tnop\n\tnop");
	s_mwp_last_vbl_t = (UINT8)sys_time;
}

/* <=3-block (48B = 37us di..ei) VBlank GDMA slice in LY=144..150; returns blocks_done immediately if LY>=151 (0 multi-frame spin!) */
static UINT8 mwp_gdma_vbl_slice_asm(void) __naked
{
	__asm
	push	bc
	ld	a, (_s_mwp_gsrc)
	ld	l, a
	ld	a, (_s_mwp_gsrc + 1)
	ld	h, a
	ld	a, (_s_mwp_gdst)
	ld	e, a
	ld	a, (_s_mwp_gdst + 1)
	and	a, #0x1F
	ld	d, a
	ld	a, (_s_mwp_gcnt)
	ld	b, a
00010$:
	ldh	a, (#0x44)
	sub	a, #144
	cp	a, #8
	jr	NC, 00090$
	ld	a, b
	cp	a, #8
	jr	C, 00011$
	ld	a, #8
00011$:
	ld	c, a
	dec	a
	di
	push	af
	ldh	a, (#0x44)
	sub	a, #144
	cp	a, #8
	jr	NC, 00089$
	ld	a, (_s_mwp_gvbk)
	ldh	(#0x4F), a
	ld	a, h
	ldh	(#0x51), a
	ld	a, l
	ldh	(#0x52), a
	ld	a, d
	ldh	(#0x53), a
	ld	a, e
	ldh	(#0x54), a
	pop	af
	ldh	(#0x55), a
	xor	a, a
	ldh	(#0x4F), a
	ei
	ld	a, c
	swap	a
	and	a, #0xF0
	ld	c, a
	add	a, l
	ld	l, a
	jr	NC, 00012$
	inc	h
00012$:
	ld	a, c
	add	a, e
	ld	e, a
	jr	NC, 00013$
	inc	d
00013$:
	ld	a, c
	swap	a
	and	a, #0x0F
	ld	c, a
	ld	a, b
	sub	a, c
	ld	b, a
	jr	NZ, 00010$
00090$:
	ld	a, (_s_mwp_gcnt)
	sub	a, b
	pop	bc
	ret
00089$:
	pop	af
	ei
	jr	00090$
	__endasm;
}

static void mwp_fast_copy16_asm(UINT8 *dst, const UINT8 *src, UINT8 nblks) __naked
{
	(void)dst; (void)src; (void)nblks;
	__asm
	ld	h, b
	ld	l, c
	ld	hl, #2
	add	hl, sp
	ld	a, (hl)
	ld	h, b
	ld	l, c
	ld	b, a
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
	ld	a, (hl+)
	ld	(de), a
	inc	e
	ld	a, (hl+)
	ld	(de), a
	inc	e
	ld	a, (hl+)
	ld	(de), a
	inc	e
	ld	a, (hl+)
	ld	(de), a
	inc	e
	ld	a, (hl+)
	ld	(de), a
	inc	e
	ld	a, (hl+)
	ld	(de), a
	inc	e
	ld	a, (hl+)
	ld	(de), a
	inc	e
	ld	a, (hl+)
	ld	(de), a
	inc	e
	ld	a, (hl+)
	ld	(de), a
	inc	e
	ld	a, (hl+)
	ld	(de), a
	inc	e
	ld	a, (hl+)
	ld	(de), a
	inc	e
	ld	a, (hl+)
	ld	(de), a
	inc	e
	ld	a, (hl+)
	ld	(de), a
	inc	de
	dec	b
	jr	NZ, 00001$
	pop	hl
	inc	sp
	jp	(hl)
	__endasm;
}

static UINT8 mwp_gdma_vbl_slice(UINT16 src, UINT16 dst, UINT8 req_blocks, UINT8 vbk)
{
	if (req_blocks == 0U)
		return 0U;
	if (src >= 0xA000U && src < 0xC000U)
	{
		UINT8 wstage[144];
		UINT8 *aw = (UINT8 *)(((UINT16)wstage + 15U) & 0xFFF0U);
		UINT8 is_2x = (UINT8)((KEY1_REG & 0x80U) != 0U);
		UINT8 max_c = is_2x ? 8U : 3U;
		UINT8 ly_lim = is_2x ? 151U : 149U;
		UINT8 tot_done = 0U;
		while (tot_done < req_blocks)
		{
			UINT8 ly_now = LY_REG;
			UINT8 chunk, got;
			if (ly_now < 144U || ly_now >= ly_lim) break;
			chunk = (UINT8)(req_blocks - tot_done);
			if (chunk > max_c) chunk = max_c;
			mwp_fast_copy16_asm(aw, (const UINT8 *)(src + ((UINT16)tot_done << 4)), chunk);
			s_mwp_gsrc = (UINT16)aw;
			s_mwp_gdst = (UINT16)(dst + ((UINT16)tot_done << 4));
			s_mwp_gcnt = chunk;
			s_mwp_gvbk = vbk;
			got = mwp_gdma_vbl_slice_asm();
			tot_done = (UINT8)(tot_done + got);
			if (got < chunk) break;
		}
		return tot_done;
	}
	s_mwp_gsrc = src;
	s_mwp_gdst = dst;
	s_mwp_gcnt = req_blocks;
	s_mwp_gvbk = vbk;
	return mwp_gdma_vbl_slice_asm();
}

/* Eight 16B (33us di..ei) palette micro-bursts at LY=144..148 (~560 MC total, 0 mode3_pal, 0 missed WAV Timer ticks!) */
static void mwp_blast_pal128_vbl_asm(void) __naked
{
	__asm
	push	bc
	ld	a, (_s_mwp_pptr)
	ld	l, a
	ld	a, (_s_mwp_pptr + 1)
	ld	h, a
	ld	c, #0x69
	ld	b, #0x80
00001$:
	di
	ld	a, b
	ldh	(#0x68), a
	ld	a, (hl+)
	ldh	(c), a
	ld	a, (hl+)
	ldh	(c), a
	ld	a, (hl+)
	ldh	(c), a
	ld	a, (hl+)
	ldh	(c), a
	ld	a, (hl+)
	ldh	(c), a
	ld	a, (hl+)
	ldh	(c), a
	ld	a, (hl+)
	ldh	(c), a
	ld	a, (hl+)
	ldh	(c), a
	ld	a, (hl+)
	ldh	(c), a
	ld	a, (hl+)
	ldh	(c), a
	ld	a, (hl+)
	ldh	(c), a
	ld	a, (hl+)
	ldh	(c), a
	ld	a, (hl+)
	ldh	(c), a
	ld	a, (hl+)
	ldh	(c), a
	ld	a, (hl+)
	ldh	(c), a
	ld	a, (hl+)
	ldh	(c), a
	ei
	ld	a, b
	add	a, #0x10
	ld	b, a
	cp	a, #0xC0
	jr	NZ, 00001$

	ld	c, #0x6B
	ld	b, #0x80
00002$:
	di
	ld	a, b
	ldh	(#0x6A), a
	ld	a, (hl+)
	ldh	(c), a
	ld	a, (hl+)
	ldh	(c), a
	ld	a, (hl+)
	ldh	(c), a
	ld	a, (hl+)
	ldh	(c), a
	ld	a, (hl+)
	ldh	(c), a
	ld	a, (hl+)
	ldh	(c), a
	ld	a, (hl+)
	ldh	(c), a
	ld	a, (hl+)
	ldh	(c), a
	ld	a, (hl+)
	ldh	(c), a
	ld	a, (hl+)
	ldh	(c), a
	ld	a, (hl+)
	ldh	(c), a
	ld	a, (hl+)
	ldh	(c), a
	ld	a, (hl+)
	ldh	(c), a
	ld	a, (hl+)
	ldh	(c), a
	ld	a, (hl+)
	ldh	(c), a
	ld	a, (hl+)
	ldh	(c), a
	ei
	ld	a, b
	add	a, #0x10
	ld	b, a
	cp	a, #0xC0
	jr	NZ, 00002$
	pop	bc
	ret
	__endasm;
}

static const UINT8 MWP_POSTER_MAP576[576] = {
	0x00U, 0x01U, 0x02U, 0x03U, 0x04U, 0x05U, 0x06U, 0x07U, 0x08U, 0x09U, 0x0AU, 0x0BU, 0x0CU, 0x0DU, 0x0EU, 0x0FU, 0x10U, 0x11U, 0x12U, 0x13U, 0x00U, 0x00U, 0x00U, 0x00U, 0x00U, 0x00U, 0x00U, 0x00U, 0x00U, 0x00U, 0x00U, 0x00U,
	0x14U, 0x15U, 0x16U, 0x17U, 0x18U, 0x19U, 0x1AU, 0x1BU, 0x1CU, 0x1DU, 0x1EU, 0x1FU, 0x20U, 0x21U, 0x22U, 0x23U, 0x24U, 0x25U, 0x26U, 0x27U, 0x00U, 0x00U, 0x00U, 0x00U, 0x00U, 0x00U, 0x00U, 0x00U, 0x00U, 0x00U, 0x00U, 0x00U,
	0x28U, 0x29U, 0x2AU, 0x2BU, 0x2CU, 0x2DU, 0x2EU, 0x2FU, 0x30U, 0x31U, 0x32U, 0x33U, 0x34U, 0x35U, 0x36U, 0x37U, 0x38U, 0x39U, 0x3AU, 0x3BU, 0x00U, 0x00U, 0x00U, 0x00U, 0x00U, 0x00U, 0x00U, 0x00U, 0x00U, 0x00U, 0x00U, 0x00U,
	0x3CU, 0x3DU, 0x3EU, 0x3FU, 0x40U, 0x41U, 0x42U, 0x43U, 0x44U, 0x45U, 0x46U, 0x47U, 0x48U, 0x49U, 0x4AU, 0x4BU, 0x4CU, 0x4DU, 0x4EU, 0x4FU, 0x00U, 0x00U, 0x00U, 0x00U, 0x00U, 0x00U, 0x00U, 0x00U, 0x00U, 0x00U, 0x00U, 0x00U,
	0x50U, 0x51U, 0x52U, 0x53U, 0x54U, 0x55U, 0x56U, 0x57U, 0x58U, 0x59U, 0x5AU, 0x5BU, 0x5CU, 0x5DU, 0x5EU, 0x5FU, 0x60U, 0x61U, 0x62U, 0x63U, 0x00U, 0x00U, 0x00U, 0x00U, 0x00U, 0x00U, 0x00U, 0x00U, 0x00U, 0x00U, 0x00U, 0x00U,
	0x64U, 0x65U, 0x66U, 0x67U, 0x68U, 0x69U, 0x6AU, 0x6BU, 0x6CU, 0x6DU, 0x6EU, 0x6FU, 0x70U, 0x71U, 0x72U, 0x73U, 0x74U, 0x75U, 0x76U, 0x77U, 0x00U, 0x00U, 0x00U, 0x00U, 0x00U, 0x00U, 0x00U, 0x00U, 0x00U, 0x00U, 0x00U, 0x00U,
	0x78U, 0x79U, 0x7AU, 0x7BU, 0x7CU, 0x7DU, 0x7EU, 0x7FU, 0x80U, 0x81U, 0x82U, 0x83U, 0x84U, 0x85U, 0x86U, 0x87U, 0x88U, 0x89U, 0x8AU, 0x8BU, 0x00U, 0x00U, 0x00U, 0x00U, 0x00U, 0x00U, 0x00U, 0x00U, 0x00U, 0x00U, 0x00U, 0x00U,
	0x8CU, 0x8DU, 0x8EU, 0x8FU, 0x90U, 0x91U, 0x92U, 0x93U, 0x94U, 0x95U, 0x96U, 0x97U, 0x98U, 0x99U, 0x9AU, 0x9BU, 0x9CU, 0x9DU, 0x9EU, 0x9FU, 0x00U, 0x00U, 0x00U, 0x00U, 0x00U, 0x00U, 0x00U, 0x00U, 0x00U, 0x00U, 0x00U, 0x00U,
	0xA0U, 0xA1U, 0xA2U, 0xA3U, 0xA4U, 0xA5U, 0xA6U, 0xA7U, 0xA8U, 0xA9U, 0xAAU, 0xABU, 0xACU, 0xADU, 0xAEU, 0xAFU, 0xB0U, 0xB1U, 0xB2U, 0xB3U, 0x00U, 0x00U, 0x00U, 0x00U, 0x00U, 0x00U, 0x00U, 0x00U, 0x00U, 0x00U, 0x00U, 0x00U,
	0xB4U, 0xB5U, 0xB6U, 0xB7U, 0xB8U, 0xB9U, 0xBAU, 0xBBU, 0xBCU, 0xBDU, 0xBEU, 0xBFU, 0xC0U, 0xC1U, 0xC2U, 0xC3U, 0xC4U, 0xC5U, 0xC6U, 0xC7U, 0x00U, 0x00U, 0x00U, 0x00U, 0x00U, 0x00U, 0x00U, 0x00U, 0x00U, 0x00U, 0x00U, 0x00U,
	0xC8U, 0xC9U, 0xCAU, 0xCBU, 0xCCU, 0xCDU, 0xCEU, 0xCFU, 0xD0U, 0xD1U, 0xD2U, 0xD3U, 0xD4U, 0xD5U, 0xD6U, 0xD7U, 0xD8U, 0xD9U, 0xDAU, 0xDBU, 0x00U, 0x00U, 0x00U, 0x00U, 0x00U, 0x00U, 0x00U, 0x00U, 0x00U, 0x00U, 0x00U, 0x00U,
	0xDCU, 0xDDU, 0xDEU, 0xDFU, 0xE0U, 0xE1U, 0xE2U, 0xE3U, 0xE4U, 0xE5U, 0xE6U, 0xE7U, 0xE8U, 0xE9U, 0xEAU, 0xEBU, 0xECU, 0xEDU, 0xEEU, 0xEFU, 0x00U, 0x00U, 0x00U, 0x00U, 0x00U, 0x00U, 0x00U, 0x00U, 0x00U, 0x00U, 0x00U, 0x00U,
	0x80U, 0x81U, 0x82U, 0x83U, 0x84U, 0x85U, 0x86U, 0x87U, 0x88U, 0x89U, 0x8AU, 0x8BU, 0x8CU, 0x8DU, 0x8EU, 0x8FU, 0x90U, 0x91U, 0x92U, 0x93U, 0x00U, 0x00U, 0x00U, 0x00U, 0x00U, 0x00U, 0x00U, 0x00U, 0x00U, 0x00U, 0x00U, 0x00U,
	0x94U, 0x95U, 0x96U, 0x97U, 0x98U, 0x99U, 0x9AU, 0x9BU, 0x9CU, 0x9DU, 0x9EU, 0x9FU, 0xA0U, 0xA1U, 0xA2U, 0xA3U, 0xA4U, 0xA5U, 0xA6U, 0xA7U, 0x00U, 0x00U, 0x00U, 0x00U, 0x00U, 0x00U, 0x00U, 0x00U, 0x00U, 0x00U, 0x00U, 0x00U,
	0xA8U, 0xA9U, 0xAAU, 0xABU, 0xACU, 0xADU, 0xAEU, 0xAFU, 0xB0U, 0xB1U, 0xB2U, 0xB3U, 0xB4U, 0xB5U, 0xB6U, 0xB7U, 0xB8U, 0xB9U, 0xBAU, 0xBBU, 0x00U, 0x00U, 0x00U, 0x00U, 0x00U, 0x00U, 0x00U, 0x00U, 0x00U, 0x00U, 0x00U, 0x00U,
	0xBCU, 0xBDU, 0xBEU, 0xBFU, 0xC0U, 0xC1U, 0xC2U, 0xC3U, 0xC4U, 0xC5U, 0xC6U, 0xC7U, 0xC8U, 0xC9U, 0xCAU, 0xCBU, 0xCCU, 0xCDU, 0xCEU, 0xCFU, 0x00U, 0x00U, 0x00U, 0x00U, 0x00U, 0x00U, 0x00U, 0x00U, 0x00U, 0x00U, 0x00U, 0x00U,
	0xD0U, 0xD1U, 0xD2U, 0xD3U, 0xD4U, 0xD5U, 0xD6U, 0xD7U, 0xD8U, 0xD9U, 0xDAU, 0xDBU, 0xDCU, 0xDDU, 0xDEU, 0xDFU, 0xE0U, 0xE1U, 0xE2U, 0xE3U, 0x00U, 0x00U, 0x00U, 0x00U, 0x00U, 0x00U, 0x00U, 0x00U, 0x00U, 0x00U, 0x00U, 0x00U,
	0xE4U, 0xE5U, 0xE6U, 0xE7U, 0xE8U, 0xE9U, 0xEAU, 0xEBU, 0xECU, 0xEDU, 0xEEU, 0xEFU, 0xF0U, 0xF1U, 0xF2U, 0xF3U, 0xF4U, 0xF5U, 0xF6U, 0xF7U, 0x00U, 0x00U, 0x00U, 0x00U, 0x00U, 0x00U, 0x00U, 0x00U, 0x00U, 0x00U, 0x00U, 0x00U
};

static const UINT8 MWP_APA_MAP576[576] = {
	0x10U, 0x11U, 0x12U, 0x13U, 0x14U, 0x15U, 0x16U, 0x17U, 0x18U, 0x19U, 0x1AU, 0x1BU, 0x1CU, 0x1DU, 0x1EU, 0x1FU, 0x20U, 0x21U, 0x22U, 0x23U, 0x00U, 0x00U, 0x00U, 0x00U, 0x00U, 0x00U, 0x00U, 0x00U, 0x00U, 0x00U, 0x00U, 0x00U,
	0x24U, 0x25U, 0x26U, 0x27U, 0x28U, 0x29U, 0x2AU, 0x2BU, 0x2CU, 0x2DU, 0x2EU, 0x2FU, 0x30U, 0x31U, 0x32U, 0x33U, 0x34U, 0x35U, 0x36U, 0x37U, 0x00U, 0x00U, 0x00U, 0x00U, 0x00U, 0x00U, 0x00U, 0x00U, 0x00U, 0x00U, 0x00U, 0x00U,
	0x38U, 0x39U, 0x3AU, 0x3BU, 0x3CU, 0x3DU, 0x3EU, 0x3FU, 0x40U, 0x41U, 0x42U, 0x43U, 0x44U, 0x45U, 0x46U, 0x47U, 0x48U, 0x49U, 0x4AU, 0x4BU, 0x00U, 0x00U, 0x00U, 0x00U, 0x00U, 0x00U, 0x00U, 0x00U, 0x00U, 0x00U, 0x00U, 0x00U,
	0x4CU, 0x4DU, 0x4EU, 0x4FU, 0x50U, 0x51U, 0x52U, 0x53U, 0x54U, 0x55U, 0x56U, 0x57U, 0x58U, 0x59U, 0x5AU, 0x5BU, 0x5CU, 0x5DU, 0x5EU, 0x5FU, 0x00U, 0x00U, 0x00U, 0x00U, 0x00U, 0x00U, 0x00U, 0x00U, 0x00U, 0x00U, 0x00U, 0x00U,
	0x60U, 0x61U, 0x62U, 0x63U, 0x64U, 0x65U, 0x66U, 0x67U, 0x68U, 0x69U, 0x6AU, 0x6BU, 0x6CU, 0x6DU, 0x6EU, 0x6FU, 0x70U, 0x71U, 0x72U, 0x73U, 0x00U, 0x00U, 0x00U, 0x00U, 0x00U, 0x00U, 0x00U, 0x00U, 0x00U, 0x00U, 0x00U, 0x00U,
	0x74U, 0x75U, 0x76U, 0x77U, 0x78U, 0x79U, 0x7AU, 0x7BU, 0x7CU, 0x7DU, 0x7EU, 0x7FU, 0x80U, 0x81U, 0x82U, 0x83U, 0x84U, 0x85U, 0x86U, 0x87U, 0x00U, 0x00U, 0x00U, 0x00U, 0x00U, 0x00U, 0x00U, 0x00U, 0x00U, 0x00U, 0x00U, 0x00U,
	0x88U, 0x89U, 0x8AU, 0x8BU, 0x8CU, 0x8DU, 0x8EU, 0x8FU, 0x90U, 0x91U, 0x92U, 0x93U, 0x94U, 0x95U, 0x96U, 0x97U, 0x98U, 0x99U, 0x9AU, 0x9BU, 0x00U, 0x00U, 0x00U, 0x00U, 0x00U, 0x00U, 0x00U, 0x00U, 0x00U, 0x00U, 0x00U, 0x00U,
	0x9CU, 0x9DU, 0x9EU, 0x9FU, 0xA0U, 0xA1U, 0xA2U, 0xA3U, 0xA4U, 0xA5U, 0xA6U, 0xA7U, 0xA8U, 0xA9U, 0xAAU, 0xABU, 0xACU, 0xADU, 0xAEU, 0xAFU, 0x00U, 0x00U, 0x00U, 0x00U, 0x00U, 0x00U, 0x00U, 0x00U, 0x00U, 0x00U, 0x00U, 0x00U,
	0xB0U, 0xB1U, 0xB2U, 0xB3U, 0xB4U, 0xB5U, 0xB6U, 0xB7U, 0xB8U, 0xB9U, 0xBAU, 0xBBU, 0xBCU, 0xBDU, 0xBEU, 0xBFU, 0xC0U, 0xC1U, 0xC2U, 0xC3U, 0x00U, 0x00U, 0x00U, 0x00U, 0x00U, 0x00U, 0x00U, 0x00U, 0x00U, 0x00U, 0x00U, 0x00U,
	0xC4U, 0xC5U, 0xC6U, 0xC7U, 0xC8U, 0xC9U, 0xCAU, 0xCBU, 0xCCU, 0xCDU, 0xCEU, 0xCFU, 0xD0U, 0xD1U, 0xD2U, 0xD3U, 0xD4U, 0xD5U, 0xD6U, 0xD7U, 0x00U, 0x00U, 0x00U, 0x00U, 0x00U, 0x00U, 0x00U, 0x00U, 0x00U, 0x00U, 0x00U, 0x00U,
	0xD8U, 0xD9U, 0xDAU, 0xDBU, 0xDCU, 0xDDU, 0xDEU, 0xDFU, 0xE0U, 0xE1U, 0xE2U, 0xE3U, 0xE4U, 0xE5U, 0xE6U, 0xE7U, 0xE8U, 0xE9U, 0xEAU, 0xEBU, 0x00U, 0x00U, 0x00U, 0x00U, 0x00U, 0x00U, 0x00U, 0x00U, 0x00U, 0x00U, 0x00U, 0x00U,
	0xECU, 0xEDU, 0xEEU, 0xEFU, 0xF0U, 0xF1U, 0xF2U, 0xF3U, 0xF4U, 0xF5U, 0xF6U, 0xF7U, 0xF8U, 0xF9U, 0xFAU, 0xFBU, 0xFCU, 0xFDU, 0xFEU, 0xFFU, 0x00U, 0x00U, 0x00U, 0x00U, 0x00U, 0x00U, 0x00U, 0x00U, 0x00U, 0x00U, 0x00U, 0x00U,
	0x00U, 0x01U, 0x02U, 0x03U, 0x04U, 0x05U, 0x06U, 0x07U, 0x08U, 0x09U, 0x0AU, 0x0BU, 0x0CU, 0x0DU, 0x0EU, 0x0FU, 0x10U, 0x11U, 0x12U, 0x13U, 0x00U, 0x00U, 0x00U, 0x00U, 0x00U, 0x00U, 0x00U, 0x00U, 0x00U, 0x00U, 0x00U, 0x00U,
	0x14U, 0x15U, 0x16U, 0x17U, 0x18U, 0x19U, 0x1AU, 0x1BU, 0x1CU, 0x1DU, 0x1EU, 0x1FU, 0x20U, 0x21U, 0x22U, 0x23U, 0x24U, 0x25U, 0x26U, 0x27U, 0x00U, 0x00U, 0x00U, 0x00U, 0x00U, 0x00U, 0x00U, 0x00U, 0x00U, 0x00U, 0x00U, 0x00U,
	0x28U, 0x29U, 0x2AU, 0x2BU, 0x2CU, 0x2DU, 0x2EU, 0x2FU, 0x30U, 0x31U, 0x32U, 0x33U, 0x34U, 0x35U, 0x36U, 0x37U, 0x38U, 0x39U, 0x3AU, 0x3BU, 0x00U, 0x00U, 0x00U, 0x00U, 0x00U, 0x00U, 0x00U, 0x00U, 0x00U, 0x00U, 0x00U, 0x00U,
	0x3CU, 0x3DU, 0x3EU, 0x3FU, 0x40U, 0x41U, 0x42U, 0x43U, 0x44U, 0x45U, 0x46U, 0x47U, 0x48U, 0x49U, 0x4AU, 0x4BU, 0x4CU, 0x4DU, 0x4EU, 0x4FU, 0x00U, 0x00U, 0x00U, 0x00U, 0x00U, 0x00U, 0x00U, 0x00U, 0x00U, 0x00U, 0x00U, 0x00U,
	0x50U, 0x51U, 0x52U, 0x53U, 0x54U, 0x55U, 0x56U, 0x57U, 0x58U, 0x59U, 0x5AU, 0x5BU, 0x5CU, 0x5DU, 0x5EU, 0x5FU, 0x60U, 0x61U, 0x62U, 0x63U, 0x00U, 0x00U, 0x00U, 0x00U, 0x00U, 0x00U, 0x00U, 0x00U, 0x00U, 0x00U, 0x00U, 0x00U,
	0x64U, 0x65U, 0x66U, 0x67U, 0x68U, 0x69U, 0x6AU, 0x6BU, 0x6CU, 0x6DU, 0x6EU, 0x6FU, 0x70U, 0x71U, 0x72U, 0x73U, 0x74U, 0x75U, 0x76U, 0x77U, 0x00U, 0x00U, 0x00U, 0x00U, 0x00U, 0x00U, 0x00U, 0x00U, 0x00U, 0x00U, 0x00U, 0x00U
};

static const UINT8 MWP_SCALE5_LUT[256] = {
	0U, 0U, 0U, 0U, 0U, 0U, 0U, 0U, 0U, 0U, 0U, 0U, 0U, 0U, 0U, 0U, 0U, 0U, 0U, 0U, 0U, 0U, 0U, 0U, 0U, 0U, 0U, 0U, 0U, 0U, 0U, 0U,
	0U, 0U, 0U, 0U, 0U, 0U, 0U, 0U, 1U, 1U, 1U, 1U, 1U, 1U, 1U, 1U, 2U, 2U, 2U, 2U, 2U, 2U, 2U, 2U, 3U, 3U, 3U, 3U, 3U, 3U, 3U, 3U,
	0U, 0U, 0U, 0U, 1U, 1U, 1U, 1U, 2U, 2U, 2U, 2U, 3U, 3U, 3U, 3U, 4U, 4U, 4U, 4U, 5U, 5U, 5U, 5U, 6U, 6U, 6U, 6U, 7U, 7U, 7U, 7U,
	0U, 0U, 0U, 1U, 1U, 1U, 2U, 2U, 3U, 3U, 3U, 4U, 4U, 4U, 5U, 5U, 6U, 6U, 6U, 7U, 7U, 7U, 8U, 8U, 9U, 9U, 9U, 10U, 10U, 10U, 11U, 11U,
	0U, 0U, 1U, 1U, 2U, 2U, 3U, 3U, 4U, 4U, 5U, 5U, 6U, 6U, 7U, 7U, 8U, 8U, 9U, 9U, 10U, 10U, 11U, 11U, 12U, 12U, 13U, 13U, 14U, 14U, 15U, 15U,
	0U, 0U, 1U, 1U, 2U, 3U, 3U, 4U, 5U, 5U, 6U, 6U, 7U, 8U, 8U, 9U, 10U, 10U, 11U, 11U, 12U, 13U, 13U, 14U, 15U, 15U, 16U, 16U, 17U, 18U, 18U, 19U,
	0U, 0U, 1U, 2U, 3U, 3U, 4U, 5U, 6U, 6U, 7U, 8U, 9U, 9U, 10U, 11U, 12U, 12U, 13U, 14U, 15U, 15U, 16U, 17U, 18U, 18U, 19U, 20U, 21U, 21U, 22U, 23U,
	0U, 0U, 1U, 2U, 3U, 4U, 5U, 6U, 7U, 7U, 8U, 9U, 10U, 11U, 12U, 13U, 14U, 14U, 15U, 16U, 17U, 18U, 19U, 20U, 21U, 21U, 22U, 23U, 24U, 25U, 26U, 27U
};

static void mwp_prep_scaled_pal128(const UINT8 *src128, UINT8 lvl)
{
	UINT8 scaled[128];
	UINT8 i;

	if (lvl == 0U)
	{
		memset(scaled, 0, 128U);
	}
	else if (lvl >= 8U)
	{
		memcpy(scaled, src128, 128U);
	}
	else
	{
		const UINT8 *lut = &MWP_SCALE5_LUT[(UINT16)lvl << 5];
		for (i = 0U; i < 128U; i = (UINT8)(i + 2U))
		{
			UINT8 lo = src128[i];
			UINT8 hi = src128[(UINT8)(i + 1U)];
			UINT8 r5 = lut[lo & 31U];
			UINT8 g5 = lut[((UINT8)(lo >> 5) | (UINT8)(hi << 3)) & 31U];
			UINT8 b5 = lut[(hi >> 2) & 31U];
			scaled[i]               = (UINT8)(r5 | (UINT8)(g5 << 5));
			scaled[(UINT8)(i + 1U)] = (UINT8)((UINT8)(g5 >> 3) | (UINT8)(b5 << 2));
		}
	}
	hw_set_page(A000Address_SRAM);
	HW_BANK = MWP_BANK;
	memcpy((void *)MWP_SCALED_PAL128, scaled, 128U);
	HW_BANK = 0U;
	hw_set_page(A000Address_TF);
}

static void mwp_snapshot_ui_pal128_sram14(void)
{
	UINT8 tp128[128];
	th_sync_shadow();
	th_fetch_theme_pack128_b(tp128);
	memcpy(&tp128[40],  &wav_pal24[0],  16U); /* Live visualizer BGP5 & BGP6 */
	memcpy(&tp128[104], &wav_pal24[16], 8U);  /* Live visualizer OBP5 */
	hw_set_page(A000Address_SRAM);
	HW_BANK = MWP_BANK;
	memcpy((void *)MWP_UI_PAL128, tp128, 128U);
	HW_BANK = 0U;
	hw_set_page(A000Address_TF);
}

static void mwp_fetch_ewp_pal128(UINT8 *out128)
{
	hw_set_page(A000Address_SRAM);
	HW_BANK = MWP_BANK;
	memcpy(out128, (const void *)MWP_BGP_OFF, 64U);
	memset(out128 + 64U, 0, 64U);
	memcpy(out128 + 64U, (const void *)MWP_OBP_OFF, 16U);
	HW_BANK = 0U;
	hw_set_page(A000Address_TF);
}

/* Fast pure-SRAM horizontal line & 6x10 timestamp patcher for SRAM Bank 12 (`ty=13..15`, <0.45ms in active scanlines!) */
static const UINT8 MWP_LMASK[8] = { 0xFFU, 0x7FU, 0x3FU, 0x1FU, 0x0FU, 0x07U, 0x03U, 0x01U };
static const UINT8 MWP_RMASK[8] = { 0x80U, 0xC0U, 0xE0U, 0xF0U, 0xF8U, 0xFCU, 0xFEU, 0xFFU };

static void mwp_pbak12_hline(UINT8 x0, UINT8 x1, UINT8 y, UINT8 col)
{
	UINT8 c0 = (UINT8)(x0 >> 3);
	UINT8 c1 = (UINT8)(x1 >> 3);
	UINT8 p0_set = (col & 1U) ? 0xFFU : 0x00U;
	UINT8 p1_set = (col & 2U) ? 0xFFU : 0x00U;
	UINT8 *p = (UINT8 *)(MWP_PBAK_TILES + (UINT16)(y >> 3) * 320U + (UINT8)((y & 7U) << 1) + ((UINT16)c0 << 4));
	UINT8 m, c;

	if (c0 == c1)
	{
		m = (UINT8)(MWP_LMASK[x0 & 7U] & MWP_RMASK[x1 & 7U]);
		p[0] = (UINT8)((p[0] & (UINT8)~m) | (p0_set & m));
		p[1] = (UINT8)((p[1] & (UINT8)~m) | (p1_set & m));
		return;
	}
	m = MWP_LMASK[x0 & 7U];
	p[0] = (UINT8)((p[0] & (UINT8)~m) | (p0_set & m));
	p[1] = (UINT8)((p[1] & (UINT8)~m) | (p1_set & m));
	p += 16U;
	for (c = (UINT8)(c0 + 1U); c < c1; c++)
	{
		p[0] = p0_set;
		p[1] = p1_set;
		p += 16U;
	}
	m = MWP_RMASK[x1 & 7U];
	p[0] = (UINT8)((p[0] & (UINT8)~m) | (p0_set & m));
	p[1] = (UINT8)((p[1] & (UINT8)~m) | (p1_set & m));
}

static void mwp_pbak12_asc10_y114(UINT8 x0, const UINT8 *s)
{
	UINT8 i, r, x = x0;
	for (i = 0U; i < 5U && s[i]; i++, x = (UINT8)(x + 6U))
	{
		UINT8 ch = s[i];
		UINT8 col, sh, inv;
		const UINT8 *gp;
		UINT8 *p0;
		if (ch < 0x20U || ch > 0x7EU) continue;
		col = (UINT8)(x >> 3);
		sh  = (UINT8)(x & 7U);
		inv = (UINT8)(8U - sh);
		gp  = &S4_ASC10[(UINT16)((UINT8)(ch - 0x20U)) * 10U];
		p0  = (UINT8 *)(MWP_PBAK_TILES + 14U * 320U + 4U + ((UINT16)col << 4));
		for (r = 0U; r < 10U; r++)
		{
			UINT8 gb = *gp++;
			if (r == 6U)
				p0 = (UINT8 *)(MWP_PBAK_TILES + 15U * 320U + ((UINT16)col << 4));
			if (gb)
			{
				UINT8 b0 = (UINT8)(gb >> sh);
				p0[0] |= b0;
				p0[1] |= b0;
				if (sh)
				{
					UINT8 b1 = (UINT8)(gb << inv);
					p0[16] |= b1;
					p0[17] |= b1;
				}
			}
			p0 += 2U;
		}
	}
}

static void mwp_patch_pbak_live_sram12(UINT8 px, UINT16 sec, const UINT8 *tot_mmss)
{
	UINT8 el_buf[8];
	UINT8 is_dark = (UINT8)(cfg_theme == 1U);
	UINT8 sy;

	if (px > 133U) px = 133U;
	wav_fmt_mmss_b(sec, el_buf);

	hw_set_page(A000Address_SRAM);
	HW_BANK = MWP_PBAK_BANK;

	/* ty=13..15 (`y=104..127`) already pre-cleared during WAKE_SWAP sub==1! */

	if (wav_viz_style == WAV_STYLE_PIANO)
	{
		UINT8 tr_in = is_dark ? 0U : 1U;
		for (sy = 105U; sy <= 108U; sy++)
			mwp_pbak12_hline(12U, 147U, sy, 2U);
		mwp_pbak12_hline(13U, 146U, 106U, tr_in);
		mwp_pbak12_hline(13U, 146U, 107U, tr_in);
		if (px > 0U)
		{
			UINT8 x1 = (UINT8)(12U + px);
			for (sy = 105U; sy <= 108U; sy++)
				mwp_pbak12_hline(12U, x1, sy, 2U);
			mwp_pbak12_hline(13U, x1, 106U, 1U);
		}
	}
	else if (wav_viz_style == WAV_STYLE_CASSETTE)
	{
		UINT8 dark_let = (UINT8)(wav_cas_era == 2U);
		UINT8 bf = dark_let ? 3U : 2U;
		UINT8 bh = dark_let ? 2U : 1U;
		UINT8 tr_in = is_dark ? 0U : bh;
		for (sy = 105U; sy <= 108U; sy++)
			mwp_pbak12_hline(12U, 147U, sy, bf);
		mwp_pbak12_hline(13U, 146U, 106U, tr_in);
		mwp_pbak12_hline(13U, 146U, 107U, tr_in);
		if (px > 0U)
		{
			UINT8 x1 = (UINT8)(12U + px);
			for (sy = 105U; sy <= 108U; sy++)
				mwp_pbak12_hline(12U, x1, sy, bf);
			mwp_pbak12_hline(13U, x1, 106U, bh);
		}
	}
	else
	{
		for (sy = 105U; sy <= 108U; sy++)
			mwp_pbak12_hline(12U, 147U, sy, 1U);
		if (px > 0U)
		{
			UINT8 x1 = (UINT8)(13U + px);
			mwp_pbak12_hline(13U, x1, 105U, 2U);
			for (sy = 106U; sy <= 108U; sy++)
				mwp_pbak12_hline(13U, x1, sy, 3U);
		}
	}

	(void)tot_mmss;
	mwp_pbak12_asc10_y114(12U, el_buf);

	HW_BANK = 0U;
	hw_set_page(A000Address_TF);

	v8_mwp_staged_px  = px;
	v8_mwp_staged_sec = sec;
}

void v8_music_wp_begin_enter_b(void) __banked
{
	UINT8 need_snap;
	if (!v8_music_wp_can_enter_b())
		return;
	hw_set_page(A000Address_SRAM);
	HW_BANK = MWP_PBAK_BANK;
	need_snap = (UINT8)(*MWP_PBAK_VALID == 0x5BU);
	HW_BANK = 0U;
	hw_set_page(A000Address_TF);
	if (need_snap)
		v8_music_wp_snapshot_player_b();
	mwp_snapshot_ui_pal128_sram14();
	v8_mwp_staged_px  = wav_ui_px;
	v8_mwp_staged_sec = wav_ui_sec;
	s_mwp_lvl         = 7U;
	s_mwp_hold        = 0U;
	s_mwp_sub         = 0U;
	s_mwp_blk_off     = 0U;
	s_mwp_vop         = MWP_VOP_WAIT;
	s_mwp_last_vbl_t  = (UINT8)sys_time;
	s_mwp_rtc_chk_t   = (UINT8)sys_time;
	v8_mwp_active     = MWP_ST_ENTER_FADE;
}

UINT8 v8_music_wp_is_waking_b(void) __banked
{
	return (UINT8)(v8_mwp_active >= MWP_ST_WAKE_FADE);
}

UINT8 v8_music_wp_need_prog_b(void) __banked
{
	return (UINT8)(v8_mwp_active == MWP_ST_WAKE_SWAP && s_mwp_sub == 1U && s_mwp_blk_off == 0U);
}

void v8_music_wp_begin_wake_b(void) __banked
{
	if (!v8_mwp_active || v8_mwp_active >= MWP_ST_WAKE_FADE)
		return;

	if (v8_mwp_active == MWP_ST_ENTER_FADE)
	{
		/* VRAM has NOT been touched yet! Fast 4-step fade right back up to Player UI! */
		s_mwp_lvl     = (s_mwp_lvl < 6U) ? (UINT8)((s_mwp_lvl + 2U) & 0xFEU) : 8U;
		if (s_mwp_lvl == 0U) s_mwp_lvl = 2U;
		v8_mwp_active = MWP_ST_WAKE_UNFADE;
		return;
	}
	if (v8_mwp_active == MWP_ST_ENTER_SWAP)
	{
		/* Screen is already #000000 & SRAM Bank 12 holds full Player backup -> jump straight to WAKE_SWAP! */
		s_mwp_sub     = 0U;
		s_mwp_blk_off = 0U;
		v8_mwp_active = MWP_ST_WAKE_SWAP;
		return;
	}
	if (v8_mwp_active == MWP_ST_ENTER_UNFADE)
	{
		s_mwp_lvl     = (s_mwp_lvl >= 2U) ? (UINT8)((s_mwp_lvl - 2U) & 0xFEU) : 0U;
		v8_mwp_active = MWP_ST_WAKE_FADE;
		return;
	}
	/* MWP_ST_IDLE -> crisp 4-step fast wake fade-out (lvl = 6, 4, 2, 0 = 0.067s, identical to standby!) */
	s_mwp_lvl     = 6U;
	v8_mwp_active = MWP_ST_WAKE_FADE;
}

/* Phase A: Active-scanline non-blocking preparation (`LY < 135`, interrupts 100% enabled!) */
UINT8 v8_music_wp_prep_b(const UINT8 *tot_mmss) __banked
{
	UINT8 pal128[128];

	s_mwp_vop = MWP_VOP_WAIT;
	if (!v8_mwp_active)
		return 0U;

	if (v8_mwp_active == MWP_ST_IDLE)
	{
		if ((UINT8)((UINT8)sys_time - s_mwp_rtc_chk_t) >= 32U)
		{
			UINT8 rtc_dt[6], clk_style, last_min, spr_cnt;
			s_mwp_rtc_chk_t = (UINT8)sys_time;
			hw_set_page(A000Address_SRAM);
			HW_BANK   = MWP_BANK;
			clk_style = MWP_META_PTR[1];
			last_min  = MWP_META_PTR[3];
			HW_BANK   = 0U;
			hw_set_page(A000Address_TF);
			if (clk_style != 0U)
			{
				wp_read_rtc_b(rtc_dt);
				if (rtc_dt[0] != last_min)
				{
					spr_cnt = wp_stage_music_clock_sram14_b(clk_style, rtc_dt, 0U);
					hw_set_page(A000Address_SRAM);
					HW_BANK = MWP_BANK;
					MWP_META_PTR[2] = spr_cnt;
					MWP_META_PTR[3] = rtc_dt[0];
					HW_BANK = 0U;
					hw_set_page(A000Address_TF);
					s_mwp_blk_off = 0U;
					s_mwp_vop     = MWP_VOP_CLK_UPD;
				}
			}
		}
		return (UINT8)(s_mwp_vop != MWP_VOP_WAIT);
	}

	if (v8_mwp_active == MWP_ST_ENTER_FADE)
	{
		hw_set_page(A000Address_SRAM);
		HW_BANK = MWP_BANK;
		memcpy(pal128, (const void *)MWP_UI_PAL128, 128U);
		HW_BANK = 0U;
		hw_set_page(A000Address_TF);
		mwp_prep_scaled_pal128(pal128, s_mwp_lvl);
		s_mwp_vop = MWP_VOP_PAL;
		return 1U;
	}

	if (v8_mwp_active == MWP_ST_ENTER_UNFADE)
	{
		mwp_fetch_ewp_pal128(pal128);
		mwp_prep_scaled_pal128(pal128, s_mwp_lvl);
		s_mwp_vop = MWP_VOP_PAL;
		return 1U;
	}

	if (v8_mwp_active == MWP_ST_WAKE_FADE)
	{
		mwp_fetch_ewp_pal128(pal128);
		mwp_prep_scaled_pal128(pal128, s_mwp_lvl);
		s_mwp_vop = MWP_VOP_PAL;
		return 1U;
	}

	if (v8_mwp_active == MWP_ST_WAKE_UNFADE)
	{
		hw_set_page(A000Address_SRAM);
		HW_BANK = MWP_BANK;
		memcpy(pal128, (const void *)MWP_UI_PAL128, 128U);
		HW_BANK = 0U;
		hw_set_page(A000Address_TF);
		mwp_prep_scaled_pal128(pal128, s_mwp_lvl);
		s_mwp_vop = MWP_VOP_PAL;
		return 1U;
	}

	if (v8_mwp_active == MWP_ST_ENTER_SWAP)
	{
		if (s_mwp_sub == 0U)
		{
			UINT8 rtc_dt[6], clk_style, last_min, spr_cnt;
			wp_read_rtc_b(rtc_dt);
			hw_set_page(A000Address_SRAM);
			HW_BANK   = MWP_BANK;
			clk_style = MWP_META_PTR[1];
			last_min  = MWP_META_PTR[3];
			HW_BANK   = 0U;
			hw_set_page(A000Address_TF);
			if (clk_style != 0U && rtc_dt[0] != last_min)
			{
				spr_cnt = wp_stage_music_clock_sram14_b(clk_style, rtc_dt, 0U);
				hw_set_page(A000Address_SRAM);
				HW_BANK = MWP_BANK;
				MWP_META_PTR[2] = spr_cnt;
				MWP_META_PTR[3] = rtc_dt[0];
				HW_BANK = 0U;
				hw_set_page(A000Address_TF);
			}
		}
		else if (s_mwp_sub == 5U && s_mwp_blk_off == 0U)
		{
			hw_set_page(A000Address_SRAM);
			HW_BANK = MWP_BANK;
			memcpy((void *)MWP_MAP_SCRATCH, MWP_POSTER_MAP576, 576U);
			HW_BANK = 0U;
			hw_set_page(A000Address_TF);
		}
		else if (s_mwp_sub == 6U && s_mwp_blk_off == 0U)
		{
			const UINT8 *sa = (const UINT8 *)MWP_ATTRS_OFF;
			UINT8 *da = (UINT8 *)MWP_MAP_SCRATCH;
			UINT8 ty, tx;
			hw_set_page(A000Address_SRAM);
			HW_BANK = MWP_BANK;
			for (ty = 0U; ty < 18U; ty++)
			{
				UINT8 vb = (ty >= 12U) ? 0x08U : 0x00U;
				for (tx = 0U; tx < 20U; tx++)
					da[tx] = (UINT8)((*sa++ & 7U) | vb);
				da += 32U;
			}
			HW_BANK = 0U;
			hw_set_page(A000Address_TF);
		}
		return 1U;
	}

	if (v8_mwp_active == MWP_ST_WAKE_SWAP)
	{
		if (s_mwp_sub == 0U && s_mwp_blk_off == 0U)
		{
			hw_set_page(A000Address_SRAM);
			HW_BANK = MWP_BANK;
			memcpy((void *)MWP_MAP_SCRATCH, MWP_APA_MAP576, 576U);
			HW_BANK = 0U;
			hw_set_page(A000Address_TF);
		}
		else if (s_mwp_sub == 1U && s_mwp_blk_off == 0U)
		{
			hw_set_page(A000Address_SRAM);
			HW_BANK = MWP_BANK;
			memset((void *)MWP_MAP_SCRATCH, 0, 256U);
			HW_BANK = MWP_PBAK_BANK;
			memset((void *)(MWP_PBAK_TILES + 13U * 320U), 0, 320U);
			memset((void *)(MWP_PBAK_TILES + 14U * 320U + 16U), 0, 80U);
			memset((void *)(MWP_PBAK_TILES + 15U * 320U + 16U), 0, 80U);
			HW_BANK = 0U;
			hw_set_page(A000Address_TF);
		}
		else if (s_mwp_sub == 2U && s_mwp_blk_off == 0U)
		{
			mwp_patch_pbak_live_sram12(wav_ui_px, wav_ui_sec, tot_mmss);
			if (wav_viz_style == WAV_STYLE_CASSETTE)
			{
				UINT8 r;
				wav_cas_prepare_frame_b(wav_ui_paused, v8_mwp_staged_px, (const UINT8 *)0);
				hw_set_page(A000Address_SRAM);
				for (r = 0U; r < 6U; r++)
				{
					HW_BANK = 30U;
					memcpy(s4_page_buf, (const void *)(0xA000U + ((UINT16)r << 8)), 256U);
					HW_BANK = MWP_PBAK_BANK;
					memcpy((void *)(MWP_PBAK_TILES + (UINT16)(5U + r) * 320U + 32U), s4_page_buf, 256U);
				}
				HW_BANK = 0U;
				hw_set_page(A000Address_TF);
			}
		}
		else if (s_mwp_sub == 3U && s_mwp_blk_off == 0U)
		{
			wav_viz_reset_dyn_b();
			wav_viz_sync_pal24_b();
			mwp_snapshot_ui_pal128_sram14();
		}
	}
	return 1U;
}

/* Phase B: Exact 1-VBlank-Locked Commit (`LY=143->144`, 0 multi-frame spin!). Returns 1U when wake finishes! */
UINT8 v8_music_wp_vbl_b(UINT16 pl_idx, UINT16 pl_tot) __banked
{
	UINT8 pal_local[128];
	UINT8 saved_ie;

	if (!v8_mwp_active)
		return 0U;

	if (s_mwp_vop == MWP_VOP_PAL)
	{
		hw_set_page(A000Address_SRAM);
		HW_BANK = MWP_BANK;
		memcpy(pal_local, (const void *)MWP_SCALED_PAL128, 128U);
		HW_BANK = 0U;
		hw_set_page(A000Address_TF);
		s_mwp_pptr = pal_local;
	}

	/* ---------------- STATE 4: Steady-State Poster + Live Minute Clock ---------------- */
	if (v8_mwp_active == MWP_ST_IDLE)
	{
		if (s_mwp_vop == MWP_VOP_CLK_UPD)
		{
			UINT8 spr_cnt;
			hw_set_page(A000Address_SRAM);
			HW_BANK = MWP_BANK;
			spr_cnt = MWP_META_PTR[2];
			memcpy(shadow_OAM, (const void *)MWP_OAM_OFF, 160U);
			saved_ie = mwp_enter_vbl_lead();
			if (spr_cnt > 0U)
				(void)mwp_gdma_vbl_slice(MWP_SPR_OFF, 0x8600U, (UINT8)(spr_cnt << 1), 1U);
			mwp_leave_vbl_lead(saved_ie);
			HW_BANK = 0U;
			hw_set_page(A000Address_TF);
		}
		else
		{
			saved_ie = mwp_enter_vbl_lead();
			mwp_leave_vbl_lead(saved_ie);
		}
		return 0U;
	}

	/* ---------------- STATE 1: 8-Step Smooth RGB555 Fade-Out (16 frames = 0.27s) ---------------- */
	if (v8_mwp_active == MWP_ST_ENTER_FADE)
	{
		saved_ie = mwp_enter_vbl_lead();
		mwp_blast_pal128_vbl_asm();
		mwp_leave_vbl_lead(saved_ie);
		if (s_mwp_lvl == 0U)
		{
			s_mwp_sub     = 0U;
			s_mwp_blk_off = 0U;
			v8_mwp_active = MWP_ST_ENTER_SWAP;
		}
		else
		{
			s_mwp_lvl--;
		}
		return 0U;
	}

	/* ---------------- STATE 2: Pitch-Black Non-Blocking Poster GDMA Swap (~0.18s) ---------------- */
	if (v8_mwp_active == MWP_ST_ENTER_SWAP)
	{
		UINT8 sub = s_mwp_sub;
		if (sub == 0U)
		{
			saved_ie = mwp_enter_vbl_lead();
			saved_ie &= (UINT8)~LCD_IFLAG;
			LCDC_REG  = 0x95U;
			mwp_leave_vbl_lead(saved_ie);
			s_mwp_sub     = 1U;
			s_mwp_blk_off = 0U;
			return 0U;
		}
		if (sub == 1U || sub == 2U)
		{
			UINT16 total_b = (sub == 1U) ? 240U : 120U;
			UINT16 rem16   = (UINT16)(total_b - s_mwp_blk_off);
			UINT8  req     = (rem16 > 64U) ? 64U : (UINT8)rem16;
			UINT8  done;
			UINT16 sbase   = (sub == 1U) ? MWP_TILES_OFF : (UINT16)(MWP_TILES_OFF + 3840U);
			UINT16 dbase   = (sub == 1U) ? 0x8000U : 0x8800U;
			UINT8  vbk     = (sub == 1U) ? 0U : 1U;

			hw_set_page(A000Address_SRAM);
			HW_BANK  = MWP_BANK;
			saved_ie = mwp_enter_vbl_lead();
			done     = mwp_gdma_vbl_slice((UINT16)(sbase + (s_mwp_blk_off << 4)),
			                              (UINT16)(dbase + (s_mwp_blk_off << 4)), req, vbk);
			mwp_leave_vbl_lead(saved_ie);
			HW_BANK = 0U;
			hw_set_page(A000Address_TF);

			s_mwp_blk_off = (UINT16)(s_mwp_blk_off + done);
			if (s_mwp_blk_off >= total_b)
			{
				s_mwp_blk_off = 0U;
				s_mwp_sub     = (UINT8)(sub + 1U);
			}
			return 0U;
		}
		if (sub == 3U)
		{
			UINT8 clk_style;
			hw_set_page(A000Address_SRAM);
			HW_BANK   = MWP_BANK;
			clk_style = MWP_META_PTR[1];
			if (clk_style == 5U)
			{
				UINT8 rem  = (UINT8)(20U - (UINT8)s_mwp_blk_off);
				UINT8 done;
				saved_ie = mwp_enter_vbl_lead();
				done     = mwp_gdma_vbl_slice((UINT16)(MWP_TY15_OFF + (s_mwp_blk_off << 4)),
				                              (UINT16)(0x8BC0U      + (s_mwp_blk_off << 4)), rem, 1U);
				mwp_leave_vbl_lead(saved_ie);
				HW_BANK = 0U;
				hw_set_page(A000Address_TF);
				s_mwp_blk_off = (UINT16)(s_mwp_blk_off + done);
				if (s_mwp_blk_off >= 20U)
				{
					s_mwp_blk_off = 0U;
					s_mwp_sub     = 4U;
				}
				return 0U;
			}
			HW_BANK = 0U;
			hw_set_page(A000Address_TF);
			s_mwp_blk_off = 0U;
			sub           = 4U;
			s_mwp_sub     = 4U;
		}
		if (sub == 4U)
		{
			UINT8 spr_blks, done = 0U;
			hw_set_page(A000Address_SRAM);
			HW_BANK  = MWP_BANK;
			spr_blks = (UINT8)(MWP_META_PTR[2] << 1);
			saved_ie = mwp_enter_vbl_lead();
			if (spr_blks > (UINT8)s_mwp_blk_off)
			{
				UINT8 rem = (UINT8)(spr_blks - (UINT8)s_mwp_blk_off);
				done = mwp_gdma_vbl_slice((UINT16)(MWP_SPR_OFF + (s_mwp_blk_off << 4)),
				                          (UINT16)(0x8600U     + (s_mwp_blk_off << 4)), rem, 1U);
			}
			mwp_leave_vbl_lead(saved_ie);
			HW_BANK = 0U;
			hw_set_page(A000Address_TF);
			s_mwp_blk_off = (UINT16)(s_mwp_blk_off + done);
			if (s_mwp_blk_off >= (UINT16)spr_blks)
			{
				s_mwp_blk_off = 0U;
				s_mwp_sub     = 5U;
			}
			return 0U;
		}
		if (sub == 5U || sub == 6U)
		{
			UINT8 rem  = (UINT8)(36U - (UINT8)s_mwp_blk_off);
			UINT8 vbk  = (sub == 5U) ? 0U : 1U;
			UINT8 done;

			hw_set_page(A000Address_SRAM);
			HW_BANK = MWP_BANK;
			if (sub == 6U && (UINT8)(s_mwp_blk_off + rem) >= 36U)
				memcpy(shadow_OAM, (const void *)MWP_OAM_OFF, 160U);
			saved_ie = mwp_enter_vbl_lead();
			done     = mwp_gdma_vbl_slice((UINT16)(MWP_MAP_SCRATCH + (s_mwp_blk_off << 4)),
			                              (UINT16)(0x9800U         + (s_mwp_blk_off << 4)), rem, vbk);
			if (sub == 6U && (UINT16)(s_mwp_blk_off + done) >= 36U)
			{
				SCX_REG  = 0U;
				SCY_REG  = 0U;
				LCDC_REG = 0x97U;
			}
			mwp_leave_vbl_lead(saved_ie);
			HW_BANK = 0U;
			hw_set_page(A000Address_TF);

			s_mwp_blk_off = (UINT16)(s_mwp_blk_off + done);
			if (s_mwp_blk_off >= 36U)
			{
				s_mwp_blk_off = 0U;
				if (sub == 5U)
				{
					s_mwp_sub = 6U;
				}
				else
				{
					s_mwp_lvl     = 1U;
					s_mwp_hold    = 0U;
					v8_mwp_active = MWP_ST_ENTER_UNFADE;
				}
			}
			return 0U;
		}
	}

	/* ---------------- STATE 3: 8-Step Smooth RGB555 Fade-In (16 frames = 0.27s) ---------------- */
	if (v8_mwp_active == MWP_ST_ENTER_UNFADE)
	{
		saved_ie = mwp_enter_vbl_lead();
		mwp_blast_pal128_vbl_asm();
		mwp_leave_vbl_lead(saved_ie);
		if (s_mwp_lvl >= 8U)
			v8_mwp_active = MWP_ST_IDLE;
		else
			s_mwp_lvl++;
		return 0U;
	}

	/* ---------------- STATE 5: 4-Step Fast Wake Fade-Out (4 frames = 0.067s) ---------------- */
	if (v8_mwp_active == MWP_ST_WAKE_FADE)
	{
		saved_ie = mwp_enter_vbl_lead();
		mwp_blast_pal128_vbl_asm();
		mwp_leave_vbl_lead(saved_ie);
		if (s_mwp_lvl == 0U)
		{
			s_mwp_sub     = 0U;
			s_mwp_blk_off = 0U;
			v8_mwp_active = MWP_ST_WAKE_SWAP;
		}
		else
		{
			s_mwp_lvl = (s_mwp_lvl >= 2U) ? (UINT8)(s_mwp_lvl - 2U) : 0U;
		}
		return 0U;
	}

	/* ---------------- STATE 6: Pitch-Black Fast GDMA Restore from SRAM Bank 12 (~0.17s) ---------------- */
	if (v8_mwp_active == MWP_ST_WAKE_SWAP)
	{
		UINT8 sub = s_mwp_sub;
		if (sub == 0U || sub == 1U)
		{
			UINT8 total_b = (sub == 0U) ? 36U : 16U;
			UINT8 rem     = (UINT8)(total_b - (UINT8)s_mwp_blk_off);
			UINT16 dbase  = (sub == 0U) ? 0x9800U : 0x8000U;
			UINT8 done;

			hw_set_page(A000Address_SRAM);
			HW_BANK  = MWP_BANK;
			saved_ie = mwp_enter_vbl_lead();
			if (sub == 0U && s_mwp_blk_off == 0U)
				LCDC_REG = 0x95U;
			done = mwp_gdma_vbl_slice((UINT16)(MWP_MAP_SCRATCH + (s_mwp_blk_off << 4)),
			                          (UINT16)(dbase           + (s_mwp_blk_off << 4)), rem, 0U);
			mwp_leave_vbl_lead(saved_ie);
			HW_BANK = 0U;
			hw_set_page(A000Address_TF);

			s_mwp_blk_off = (UINT16)(s_mwp_blk_off + done);
			if (s_mwp_blk_off >= (UINT16)total_b)
			{
				s_mwp_blk_off = 0U;
				s_mwp_sub     = (UINT8)(sub + 1U);
			}
			return 0U;
		}
		if (sub == 2U)
		{
			UINT16 rem16 = (UINT16)(360U - s_mwp_blk_off);
			UINT8  req   = (rem16 > 64U) ? 64U : (UINT8)rem16;
			UINT8  done;

			hw_set_page(A000Address_SRAM);
			HW_BANK  = MWP_PBAK_BANK;
			saved_ie = mwp_enter_vbl_lead();
			done     = mwp_gdma_vbl_slice((UINT16)(MWP_PBAK_TILES + (s_mwp_blk_off << 4)),
			                              (UINT16)(0x8100U        + (s_mwp_blk_off << 4)), req, 0U);
			mwp_leave_vbl_lead(saved_ie);
			HW_BANK = 0U;
			hw_set_page(A000Address_TF);

			s_mwp_blk_off = (UINT16)(s_mwp_blk_off + done);
			if (s_mwp_blk_off >= 360U)
			{
				s_mwp_blk_off = 0U;
				s_mwp_sub     = 3U;
			}
			return 0U;
		}
		if (sub == 3U)
		{
			UINT8 rem = (UINT8)(36U - (UINT8)s_mwp_blk_off);
			UINT8 done, kx;

			hw_set_page(A000Address_SRAM);
			HW_BANK  = MWP_PBAK_BANK;
			saved_ie = mwp_enter_vbl_lead();
			done     = mwp_gdma_vbl_slice((UINT16)(MWP_PBAK_ATTRS + (s_mwp_blk_off << 4)),
			                              (UINT16)(0x9800U        + (s_mwp_blk_off << 4)), rem, 1U);
			if ((UINT16)(s_mwp_blk_off + done) >= 36U)
			{
				memcpy(shadow_OAM, (const void *)MWP_PBAK_OAM, 160U);
				kx = (UINT8)(12U + (v8_mwp_staged_px > 132U ? 132U : v8_mwp_staged_px));
				shadow_OAM[32].y    = (UINT8)(115U + 16U);
				shadow_OAM[32].x    = (UINT8)((wav_ui_paused ? 76U : 77U) + 8U);
				shadow_OAM[32].tile = wav_ui_paused ? S4_TILE_PAUSE7 : S4_TILE_PLAY6;
				shadow_OAM[32].prop = (UINT8)(S_BANK | 5U);
				shadow_OAM[33].y    = (UINT8)(103U + 16U);
				shadow_OAM[33].x    = (UINT8)(kx + 8U);
				shadow_OAM[33].tile = S4_TILE_KNOB4;
				shadow_OAM[33].prop = (UINT8)(S_BANK | 5U);

				LYC_REG   = 72U;
				STAT_REG |= 0x40U;
				LCDC_REG  = 0x97U;
				IF_REG   &= (UINT8)~LCD_IFLAG;
				saved_ie |= LCD_IFLAG;
			}
			mwp_leave_vbl_lead(saved_ie);
			HW_BANK = 0U;
			hw_set_page(A000Address_TF);

			s_mwp_blk_off = (UINT16)(s_mwp_blk_off + done);
			if (s_mwp_blk_off >= 36U)
			{
				s_mwp_blk_off = 0U;
				s_mwp_lvl     = 2U;
				v8_mwp_active = MWP_ST_WAKE_UNFADE;
			}
			return 0U;
		}
	}

	/* ---------------- STATE 7: 4-Step Fast Wake Fade-In (4 frames = 0.067s) ---------------- */
	if (v8_mwp_active == MWP_ST_WAKE_UNFADE)
	{
		saved_ie = mwp_enter_vbl_lead();
		mwp_blast_pal128_vbl_asm();
		mwp_leave_vbl_lead(saved_ie);
		if (s_mwp_lvl >= 8U)
		{
			v8_mwp_active = 0U;
			s4_update_bottom_count(pl_idx, pl_tot);
			return 1U;
		}
		s_mwp_lvl = (s_mwp_lvl <= 6U) ? (UINT8)(s_mwp_lvl + 2U) : 8U;
		return 0U;
	}

	return 0U;
}

/* Cleanly settle any in-flight transition at track EOF (when audio has already stopped) */
void v8_music_wp_sync_track_b(const UINT8 *tot_mmss, UINT16 pl_idx, UINT16 pl_tot, UINT8 force_wake) __banked
{
	if (!v8_mwp_active)
		return;
	if (force_wake)
		v8_music_wp_begin_wake_b();
	while (v8_mwp_active != 0U && (force_wake || v8_mwp_active != MWP_ST_IDLE))
	{
		(void)v8_music_wp_prep_b(tot_mmss);
		(void)v8_music_wp_vbl_b(pl_idx, pl_tot);
	}
}

extern void s6_pal_nowait_home(UINT8 body_mode);

static void mwp_poke_oam_slot_vbl(UINT8 slot) __naked
{
	(void)slot;
	__asm
	add	a, a
	add	a, a
	ld	e, a
	ld	d, #0x00
	ld	hl, #_shadow_OAM
	add	hl, de
	push	bc
	ld	b, (hl)
	inc	hl
	ld	c, (hl)
	inc	hl
	ld	d, (hl)
	inc	hl
	ld	a, (hl)
	ld	h, #0xFE
	ld	l, e
	ld	e, a
00001$:
	di
	ldh	a, (#0x44)
	sub	a, #144
	cp	a, #8
	jr	C, 00002$
	ei
	nop
	jr	00001$
00002$:
	ld	(hl), b
	inc	l
	ld	(hl), c
	inc	l
	ld	(hl), d
	inc	l
	ld	(hl), e
	ei
	pop	bc
	ret
	__endasm;
}

/* Zero-Stall, Zero-Audio-Drop CGB Live Visualizer & Cassette-Era Switcher (0 stack arrays!):
   - Uses s4_page_buf[0..895] strictly (NEVER touches s4_page_buf[1088+] track_name / trk_starts!)
   - Keeps TIM_IFLAG & NR51_REG 100% LIVE (zero audio mute, zero buzz, zero underrun!)
   - Updates SRAM Bank 12 MWP_PBAK directly from SRAM Bank 30 RAM (<1.5ms vs 7-frame VRAM read-back!) */
void v8_switch_viz_live_cgb_b(UINT16 pl_idx, UINT16 pl_tot, const UINT8 *title, const UINT8 *tot_mmss) __banked
{
	UINT8 *al0    = (UINT8 *)(((UINT16)s4_page_buf + 15U) & 0xFFF0U); /* [0..463] 16B-aligned attrs, later [0..655] bar tiles */
	UINT8 *bar200 = &s4_page_buf[880];                                /* [672..871] 200B 1bpp bottom bar */
	UINT8  bmode  = WAV_CUR_BAR_MODE(wav_ui_paused);
	UINT8  bar_act, canvas_only, kx, saved_ie, pbak_ok = 0U;
	UINT16 b_done;

	{
		UINT8 req_co = wav_viz_canvas_only;
		bar_act             = s6_prep_wav_bar_live_b(bmode, pl_idx, pl_tot, bar200);
		canvas_only         = (UINT8)(bar_act == 0U && wav_viz_style != WAV_STYLE_CASSETTE);
		wav_viz_canvas_only = canvas_only ? 1U : ((bar_act == 0U && req_co == 2U) ? 2U : 0U);
		pbak_ok             = (UINT8)(wav_viz_canvas_only == 2U);
	}
	wav_viz_stage_body_b(title, tot_mmss, al0);
	wav_viz_canvas_only = 0U;
	if (!canvas_only)
	{
		UINT8 tx;
		hw_set_page(A000Address_SRAM);
		HW_BANK = S6_UI_SRAM_BANK;
		for (tx = 0U; tx < 20U; tx++)
		{
			const volatile UINT8 *vp = (const volatile UINT8 *)(0x8380U + ((UINT16)tx << 4));
			UINT8 *sp = (UINT8 *)(0xA000U + ((UINT16)tx << 4));
			UINT8 b0, b1;
			__asm__("di");
			while ((STAT_REG & 2U) != 0U) {}
			b0 = vp[0];
			b1 = vp[1];
			__asm__("ei");
			sp[0] = b0;
			sp[1] = b1;
		}
		HW_BANK = 0U;
		hw_set_page(A000Address_TF);
	}

	kx = (UINT8)(12U + (wav_ui_px > 132U ? 132U : wav_ui_px));
	shadow_OAM[32].y    = (UINT8)(115U + 16U);
	shadow_OAM[32].x    = (UINT8)((wav_ui_paused ? 76U : 77U) + 8U);
	shadow_OAM[32].tile = wav_ui_paused ? S4_TILE_PAUSE7 : S4_TILE_PLAY6;
	shadow_OAM[32].prop = (UINT8)(S_BANK | 5U);
	shadow_OAM[33].y    = (UINT8)(103U + 16U);
	shadow_OAM[33].x    = (UINT8)(kx + 8U);
	shadow_OAM[33].tile = S4_TILE_KNOB4;
	shadow_OAM[33].prop = (UINT8)(S_BANK | 5U);

	if (cfg_music_wp && cfg_wp_mode != 0U)
	{
		hw_set_page(A000Address_SRAM);
		HW_BANK = MWP_PBAK_BANK;
		*MWP_PBAK_VALID = 0x5BU;
		HW_BANK = 0U;
		hw_set_page(A000Address_TF);
	}

	/* Tear-Free, Zero-Color-Flash Live Commit:
	   1. Blank BGP5 (and BGP6 when badge/cassette changes) + OBP5 to body_bg on VBlank #1 (~22us di..ei!).
	   2. Guarantee ALL 28 VBK=1 attribute blocks (0x9840..0x99FF) commit via tracked loop (0 dropped rows!).
	   3. Stream 240..280 body tiles completely invisibly while BGP5/6 == body_bg (0 curtain wipe!).
	   4. Atomically reveal wav_pal24 + OAM on the Final VBlank once 100% of VRAM is ready! */
	s_mwp_last_vbl_t = (UINT8)(sys_time - 1U);
	hw_set_page(A000Address_SRAM);
	HW_BANK = S6_UI_SRAM_BANK;

	{
		UINT16 b_end     = (canvas_only || pbak_ok) ? 240U : 280U;
		UINT8  keep_bgp6 = (UINT8)(canvas_only && wav_viz_style >= 1U && wav_viz_style <= 3U);
		UINT8  n_bg_clr  = keep_bgp6 ? 4U : 8U;
		UINT8  bg0 = th_bgp0_8[0], bg1 = th_bgp0_8[1];
		UINT8  a_done = 0U, k;

		b_done = canvas_only ? 60U : 0U;

		/* Pre-stage first 24 body blocks (384B) in internal WRAM al0+448 BEFORE entering VBlank #1! */
		{
			UINT8 *wpre = al0 + 448U;
			UINT8 pre_n = ((UINT16)(b_end - b_done) > 24U) ? 24U : (UINT8)(b_end - b_done);
			memcpy(wpre, (const void *)(0xA000U + (b_done << 4)), (UINT16)pre_n << 4);
			saved_ie = mwp_enter_vbl_lead();
			__asm__("di");
			if (LY_REG >= 144U && LY_REG <= 151U)
			{
				BCPS_REG = (UINT8)(0x80U | (5U << 3));
				for (k = 0U; k < n_bg_clr; k++) { BCPD_REG = bg0; BCPD_REG = bg1; }
				OCPS_REG = (UINT8)(0x80U | (5U << 3) | 2U);
				for (k = 0U; k < 3U; k++) { OCPD_REG = bg0; OCPD_REG = bg1; }
			}
			__asm__("ei");
			if (wav_viz_style == WAV_STYLE_CASSETTE)
			{
				a_done = mwp_gdma_vbl_slice((UINT16)al0, 0x9840U, 28U, 1U);
			}
			b_done = (UINT16)(b_done + mwp_gdma_vbl_slice((UINT16)wpre,
			                                              (UINT16)(0x8380U + (b_done << 4)), pre_n, 0U));
			mwp_leave_vbl_lead(saved_ie);
		}

		if (wav_viz_style == WAV_STYLE_CASSETTE)
		{
			while (a_done < 28U)
			{
				UINT8 got_a;
				saved_ie = mwp_enter_vbl_lead();
				got_a = mwp_gdma_vbl_slice((UINT16)(al0 + ((UINT16)a_done << 4)),
				                           (UINT16)(0x9840U + ((UINT16)a_done << 4)),
				                           (UINT8)(28U - a_done), 1U);
				mwp_leave_vbl_lead(saved_ie);
				a_done = (UINT8)(a_done + (got_a ? got_a : 1U));
			}
		}

		while (b_done < b_end)
		{
			UINT8 *wpre = al0 + 448U;
			UINT16 rem_b = (UINT16)(b_end - b_done);
			UINT8  ask_b = (rem_b > 25U) ? 25U : (UINT8)rem_b;
			UINT8  got_b;
			memcpy(wpre, (const void *)(0xA000U + (b_done << 4)), (UINT16)ask_b << 4);
			saved_ie = mwp_enter_vbl_lead();
			got_b = mwp_gdma_vbl_slice((UINT16)wpre,
			                           (UINT16)(0x8380U + (b_done << 4)), ask_b, 0U);
			mwp_leave_vbl_lead(saved_ie);
			b_done = (UINT16)(b_done + got_b);
		}

		if (wav_viz_style != WAV_STYLE_CASSETTE)
		{
			while (a_done < 28U)
			{
				UINT8 got_a;
				saved_ie = mwp_enter_vbl_lead();
				got_a = mwp_gdma_vbl_slice((UINT16)(al0 + ((UINT16)a_done << 4)),
				                           (UINT16)(0x9840U + ((UINT16)a_done << 4)),
				                           (UINT8)(28U - a_done), 1U);
				mwp_leave_vbl_lead(saved_ie);
				a_done = (UINT8)(a_done + (got_a ? got_a : 1U));
			}
		}

		/* Fast pointer-walk expansion of 200B bottom bar (<0.7ms) now that al0 attrs are 100% committed! */
		if (bar_act == 2U)
		{
			UINT8 sy, c;
			UINT8 *tp;
			const UINT8 *sr = bar200;
			memset(al0, 0, 640U);
			for (tp = al0, c = 0U; c < 20U; c++, tp += 16U) { tp[0] = 0xFFU; tp[2] = 0xFFU; tp[5] = 0xFFU; }
			for (sy = 0U; sy < 10U; sy++)
			{
				UINT8 py = (UINT8)(132U + sy);
				tp = al0 + (UINT16)((UINT8)(py >> 3) - 16U) * 320U + (UINT8)((py & 7U) << 1);
				for (c = 0U; c < 20U; c++, tp += 16U)
				{
					UINT8 m = *sr++;
					if (m) { tp[0] = m; tp[1] = m; }
				}
			}
			{
				UINT8 bar_done = 0U;
				while (bar_done < 40U)
				{
					UINT8 got_bar;
					saved_ie = mwp_enter_vbl_lead();
					got_bar = mwp_gdma_vbl_slice((UINT16)(al0 + ((UINT16)bar_done << 4)),
					                             (UINT16)(0x9500U + ((UINT16)bar_done << 4)),
					                             (UINT8)(40U - bar_done), 0U);
					mwp_leave_vbl_lead(saved_ie);
					bar_done = (UINT8)(bar_done + (got_bar ? got_bar : 1U));
				}
			}
		}

		/* Final Atomic Reveal VBlank: OAM + real wav_pal24 light up simultaneously in <1.6 scanlines! */
		{
			UINT8 pal_ok = 0U;
			while (!pal_ok)
			{
				saved_ie = mwp_enter_vbl_lead();
				SHOW_SPRITES;
				mwp_poke_oam_slot_vbl(32U);
				mwp_poke_oam_slot_vbl(33U);
				if (bar_act == 2U)
				{
					UINT8 sl;
					for (sl = 25U; sl <= 30U; sl++)
						mwp_poke_oam_slot_vbl(sl);
				}
				__asm__("di");
				if (LY_REG >= 144U && LY_REG <= 151U)
				{
					s6_pal_nowait_home(S6_MASK_NOWAIT_WAV);
					pal_ok = 1U;
				}
				__asm__("ei");
				mwp_leave_vbl_lead(saved_ie);
			}
		}
	}

	HW_BANK = 0U;
	hw_set_page(A000Address_TF);
	if (bar_act == 1U)
		s4_update_bottom_count(pl_idx, pl_tot);
	if (wav_viz_style == WAV_STYLE_CASSETTE)
		wav_cas_invalidate_phase_b();
	(void)pbak_ok;
}
