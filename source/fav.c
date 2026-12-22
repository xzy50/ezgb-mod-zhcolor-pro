/* ============================================================================
   fav.c  -  EZ-Flash Junior v6.1 Dedicated Favorites [收藏] Module (Bank 41)
   - Stores up to 52 full-path ROM entries in FAV_sram_bank (0xA080..0xBA7F)
   - Supports both 标准 (8-row 12px) and 小 (9-row 10px) list modes seamlessly
   - 1-frame 10px START management popup with in-place single-slot toggle
   ========================================================================== */

#include <gb/gb.h>
#include <string.h>

#pragma bank 41

#include "ezgb_hw.h"
#include "main.h"
#include "ff.h"
#include "UI.h"
#include "Bank_fun.h"
#include "ezcfg.h"
#include "savemgr.h"
#include "plays.h"
#include "ui_zh.h"
#include "zh_str.h"
#include "fav.h"
#include "cheat_zh.h"
#include "theme_wp.h"

extern UINT8 SD_buffer[0x200];
extern FIL gfil;
extern TCHAR currentpath[MAX_path_len];
extern TCHAR currentpath_temp[MAX_path_len];
extern TCHAR lfname_temp[MAX_path_len];
extern char *my_strrchr(const char *s, char c) __banked;
extern FRESULT f_mkdir_bank(const TCHAR *path);

#define FAV_MAX       52U
#define FAV_REC_SIZE  128U
#define FAV_HDR_PTR   ((UINT8 *)0xA000U)
#define FAV_ENT_PTR(i) ((char *)(0xA080U + ((UINT16)(i) << 7)))

static char fav_file_path[19];
static char fav_saver_dir[7];
static char fav_tmp_path[128];
#define fav_disp ((UINT8 *)(&currentpath_temp[128]))

static void fav_map(void)
{
	HW_BANK = FAV_sram_bank;
	hw_set_page(A000Address_SRAM);
}

static void fav_unmap(void)
{
	HW_BANK = 0U;
	hw_set_page(A000Address_TF);
}

static UINT8 fav_up(UINT8 c)
{
	return (c >= 'a' && c <= 'z') ? (UINT8)(c - 0x20U) : c;
}

static UINT8 fav_same_path(const char *a, const char *b)
{
	while (*a && *b)
	{
		if (fav_up((UINT8)*a) != fav_up((UINT8)*b)) return 0U;
		a++;
		b++;
	}
	return (*a == *b) ? 1U : 0U;
}

static void fav_ensure_hdr(void)
{
	if (FAV_HDR_PTR[0] == 'E' && FAV_HDR_PTR[1] == 'Z' &&
	    FAV_HDR_PTR[2] == 'F' && FAV_HDR_PTR[3] == '6' &&
	    FAV_HDR_PTR[4] <= FAV_MAX)
	{
		return;
	}
	memset(FAV_HDR_PTR, 0, FAV_REC_SIZE);
	FAV_HDR_PTR[0] = 'E';
	FAV_HDR_PTR[1] = 'Z';
	FAV_HDR_PTR[2] = 'F';
	FAV_HDR_PTR[3] = '6';
	FAV_HDR_PTR[4] = 0U;
}

static void fav_save_sd(void)
{
	UINT16 total_bytes, off, put;
	UINT8 cnt;

	fav_map();
	fav_ensure_hdr();
	cnt = FAV_HDR_PTR[4];
	fav_unmap();

	total_bytes = (UINT16)(((UINT16)(cnt + 1U) << 7) + 0x1FFU) & 0xFE00U;
	if (total_bytes < 0x200U) total_bytes = 0x200U;

	memcpy(fav_saver_dir, "/SAVER", 7U);
	memcpy(fav_file_path, "/SAVER/EZGBFAV.DAT", 19U);
	hw_set_page(A000Address_TF);
	f_mkdir_bank(fav_saver_dir);
	if (f_open_bank(&gfil, fav_file_path, FA_WRITE | FA_OPEN_ALWAYS) != FR_OK)
		return;

	for (off = 0U; off < total_bytes; off += 0x200U)
	{
		fav_map();
		memcpy(SD_buffer, FAV_HDR_PTR + off, 0x200U);
		hw_set_page(A000Address_TF);
		if (f_write_bank(&gfil, SD_buffer, 0x200U, &put) != FR_OK)
			break;
	}
	f_close_bank(&gfil);
	fav_unmap();
}

void fav_load(void) __banked
{
	UINT16 off, got;

	memcpy(fav_file_path, "/SAVER/EZGBFAV.DAT", 19U);
	hw_set_page(A000Address_TF);
	if (f_open_bank(&gfil, fav_file_path, FA_READ) == FR_OK)
	{
		for (off = 0U; off < 0x1A80U; off += 0x200U)
		{
			hw_set_page(A000Address_TF);
			memset(SD_buffer, 0, 0x200U);
			if (f_read_bank(&gfil, SD_buffer, 0x200U, &got) != FR_OK || got == 0U)
				break;
			if (off == 0U && (SD_buffer[0] != 'E' || SD_buffer[1] != 'Z' ||
			                  SD_buffer[2] != 'F' || SD_buffer[3] != '6'))
				break;
			fav_map();
			memcpy(FAV_HDR_PTR + off, SD_buffer, (got <= 0x200U) ? got : 0x200U);
			if (got < 0x200U) break;
		}
		hw_set_page(A000Address_TF);
		f_close_bank(&gfil);
	}
	fav_map();
	if (FAV_HDR_PTR[4] > FAV_MAX) FAV_HDR_PTR[4] = FAV_MAX;
	fav_ensure_hdr();
	fav_unmap();
}

UINT8 fav_count(void) __banked
{
	UINT8 c;
	fav_map();
	fav_ensure_hdr();
	c = FAV_HDR_PTR[4];
	fav_unmap();
	return c;
}

static UINT8 fav_make_cur_path(const char *name, char *dst)
{
	UINT16 lp = (UINT16)strlen(currentpath);
	UINT16 ln = (UINT16)strlen(name);
	if (lp + ln + 2U >= FAV_REC_SIZE) return 0U;
	strcpy(dst, currentpath);
	if (currentpath[1] != 0) strcat(dst, "/");
	strcat(dst, name);
	return 1U;
}

UINT8 fav_is_fav_full(const char *full_path) __banked
{
	UINT8 i, cnt, found = 0U;

	fav_map();
	fav_ensure_hdr();
	cnt = FAV_HDR_PTR[4];
	for (i = 0U; i < cnt; i++)
	{
		if (fav_same_path(full_path, FAV_ENT_PTR(i)))
		{
			found = 1U;
			break;
		}
	}
	fav_unmap();
	return found;
}

UINT8 fav_is_fav_cur(const char *name) __banked
{
	if (!fav_make_cur_path(name, fav_tmp_path)) return 0U;
	return fav_is_fav_full(fav_tmp_path);
}

UINT8 fav_toggle_full(const char *full_path) __banked
{
	UINT8 i, k, cnt;

	if (strlen(full_path) >= FAV_REC_SIZE) return 0U;

	fav_map();
	fav_ensure_hdr();
	cnt = FAV_HDR_PTR[4];

	for (i = 0U; i < cnt; i++)
	{
		if (fav_same_path(full_path, FAV_ENT_PTR(i)))
		{
			for (k = i; (UINT8)(k + 1U) < cnt; k++)
				memcpy(FAV_ENT_PTR(k), FAV_ENT_PTR(k + 1U), FAV_REC_SIZE);
			memset(FAV_ENT_PTR(cnt - 1U), 0, FAV_REC_SIZE);
			FAV_HDR_PTR[4] = (UINT8)(cnt - 1U);
			fav_unmap();
			fav_save_sd();
			return 1U;
		}
	}

	if (cnt >= FAV_MAX)
	{
		fav_unmap();
		return 0U;
	}

	memset(FAV_ENT_PTR(cnt), 0, FAV_REC_SIZE);
	strcpy(FAV_ENT_PTR(cnt), full_path);
	FAV_HDR_PTR[4] = (UINT8)(cnt + 1U);
	fav_unmap();

	fav_save_sd();
	return 1U;
}

UINT8 fav_toggle_cur(const char *name) __banked
{
	if (!fav_make_cur_path(name, fav_tmp_path)) return 0U;
	return fav_toggle_full(fav_tmp_path);
}

/* ============================================================================
   Tab 2 [收藏] Interactive UI (Optional Row 0 Clock + 8/9-Row Dual Font + 10px Menu)
   ========================================================================== */

static UINT8 fav_icon_kind(const char *base)
{
	UINT8 n = (UINT8)strlen(base);
	if (n > 5U && base[n - 5U] == '.' &&
	    fav_up((UINT8)base[n - 4U]) == 'M' && fav_up((UINT8)base[n - 3U]) == 'I' &&
	    fav_up((UINT8)base[n - 2U]) == 'D' && fav_up((UINT8)base[n - 1U]) == 'I')
		return S6_KIND_MID;
	if (n > 4U && base[n - 4U] == '.')
	{
		UINT8 c1 = fav_up((UINT8)base[n - 3U]);
		UINT8 c2 = fav_up((UINT8)base[n - 2U]);
		UINT8 c3 = fav_up((UINT8)base[n - 1U]);
		if (c1 == 'G' && c2 == 'B' && c3 == 'C') return S6_KIND_GBC;
		if (c1 == 'G' && c2 == 'B' && c3 == 'M') return S6_KIND_GBM;
		if (c1 == 'E' && c2 == 'W' && c3 == 'P') return S6_KIND_IMAGE;
		if ((c1 == 'T' && c2 == 'X' && c3 == 'T') ||
		    (c1 == 'I' && c2 == 'N' && c3 == 'I') ||
		    (c1 == 'C' && c2 == 'F' && c3 == 'G')) return S6_KIND_BOOK;
		if (c1 == 'V' && c2 == 'G' && c3 == 'M') return S6_KIND_MUSIC;
		if (c1 == 'M' && c2 == 'I' && c3 == 'D') return S6_KIND_MID;
	}
	if (n > 3U && base[n - 3U] == '.' && fav_up((UINT8)base[n - 2U]) == 'M' && fav_up((UINT8)base[n - 1U]) == 'D')
		return S6_KIND_BOOK;
	return S6_KIND_GB;
}

static void fav_clean_title(const char *base, UINT8 *dst)
{
	UINT8 i, cut = 0xFFU, out = 0U;
	if (tags_hide)
	{
		for (i = 0U; i < 120U && base[i]; i++)
		{
			if (i >= 2U && base[i - 1U] == ' ' && (base[i] == '(' || base[i] == '['))
			{
				cut = (UINT8)(i - 1U);
				break;
			}
			if (i >= 1U && base[i] == '.') cut = i;
		}
		while (cut != 0xFFU && cut > 1U && base[cut - 1U] == ' ') cut--;
	}
	for (i = 0U; i < 120U && base[i]; i++)
	{
		if (cut != 0xFFU && i >= cut) break;
		dst[out++] = (UINT8)base[i];
	}
	dst[out] = 0U;
}

static void fav_draw_window(UINT8 fav_cnt, UINT8 has_rec, UINT8 top, UINT8 sel)
{
	UINT8 vis = LIST_ROWS;
	UINT8 total = (UINT8)(fav_cnt + has_rec);
	UINT8 r, v_idx, f_idx, kind;
	const char *slash, *base;

	if (total == 0U)
	{
		s4_wide_begin(8U);
		strcpy((char *)fav_disp, ZHS_EMPTY_FAV);
		s4_wide_colors(2U, 3U, 3U);
		if (cfg_font_small)
			s4_wide_text10(2U, 50U, fav_disp, 150U);
		else
			s4_wide_text12(2U, 44U, fav_disp, 150U);

		strcpy((char *)fav_disp, ZHS_EMPTY_FAV2);
		s4_wide_colors(4U, 2U, 2U);
		if (cfg_font_small)
			s4_wide_text10(4U, 26U, fav_disp, 150U);
		else
			s4_wide_text12(4U, 16U, fav_disp, 150U);

		s4_wide_commit_8rows(2U, S4_BAR_FAV, 0xFFU, 0U, 0U);
		return;
	}

	{
		UINT8 r0 = 0U, r1 = vis;
		if (s6_list_try_shift1_b(2U, top, total, &r0))
			r1 = (UINT8)(r0 + 1U);
		else
			s4_page_begin();

		for (r = r0; r < r1; r++)
		{
			v_idx = (UINT8)(top + r);
			if (v_idx < total)
			{
				if (has_rec && v_idx == 0U)
				{
					strcpy((char *)fav_disp, ZHS_RECENT_FAV);
					s4_page_set_row(r, S6_KIND_CLOCK, fav_disp);
				}
				else
				{
					f_idx = (UINT8)(v_idx - has_rec);
					fav_map();
					strcpy(fav_tmp_path, FAV_ENT_PTR(f_idx));
					fav_unmap();

					slash = my_strrchr(fav_tmp_path, '/');
					base  = slash ? (slash + 1) : fav_tmp_path;
					kind  = fav_icon_kind(base);
					fav_clean_title(base, fav_disp);
					s4_page_set_row(r, kind, fav_disp);
				}
			}
		}
	}
	s6_list_cache_save_b(2U, top, total);
	s4_prepare_list_shell(2U, S4_BAR_FAV, (UINT16)(sel + 1U), total);
	s4_defer_cursor((UINT8)(sel - top));
	s4_page_commit();
}

static UINT8 fav_is_flaunch_full(const char *full_path)
{
	const char *cf = cfg_flaunch + ((cfg_flaunch[0] == '#') ? 1U : 0U);
	return fav_same_path(full_path, cf);
}

static const char *fav_fl_label(const char *full_path)
{
	return fav_is_flaunch_full(full_path)
	     ? ((cfg_flaunch[0] != '#') ? ZHS_RM_FL_ON : ZHS_RM_FL_SET)
	     : ZHS_RM_FL_OFF;
}

static void fav_stage_str10(UINT8 slot, UINT8 x, const char *s)
{
	UINT8 i;
	for (i = 0U; i < 44U && s[i]; i++) fav_disp[i] = (UINT8)s[i];
	fav_disp[i] = 0U;
	s4_wide_text10(slot, x, fav_disp, 141U);
}

static char fav_cht_lbl[24];

static void fav_sram_save_menu_path(const char *src)
{
	char *dst = (char *)0xBC00U;
	fav_map();
	strncpy(dst, src, 250U);
	dst[250] = 0;
	fav_unmap();
}

static void fav_sram_load_menu_path(char *dst)
{
	const char *src = (const char *)0xBC00U;
	fav_map();
	strncpy(dst, src, 250U);
	dst[250] = 0;
	fav_unmap();
}

static void fav_stage_5slots(const char *full_path, const char *base, UINT8 mtop, UINT8 is_fav_tab)
{
	UINT16 tw;
	UINT8 tx, i;
	const char *fav_lbl = (is_fav_tab || fav_is_fav_full(full_path)) ? ZHS_RM_FAV_DEL : ZHS_RM_FAV_ADD;

	cheat_format_menu_entry(base, fav_cht_lbl);
	s4_wide_begin(5U);
	fav_clean_title(base, fav_disp);
	tw = s4_text10_width(fav_disp);
	tx = (tw < 120U) ? (UINT8)(80U - (UINT8)(tw >> 1)) : 20U;
	s4_wide_text10(0U, tx, fav_disp, 141U);

	for (i = 0U; i < 4U; i++)
	{
		UINT8 idx = (UINT8)(mtop + i);
		const char *s = (idx == 0U) ? ZHS_RM_START
		              : (idx == 1U) ? fav_cht_lbl
		              : (idx == 2U) ? fav_lbl
		              : (idx == 3U) ? ZHS_RM_SAVES
		                            : fav_fl_label(full_path);
		fav_stage_str10((UINT8)(1U + i), 34U, s);
	}
}

UINT8 fav_rom_menu_fullpath(const char *in_full_path, UINT8 is_fav_tab) __banked
{
	char *full_path = lfname_temp;
	const char *slash;
	const char *base;
	UINT8 msel = 0U, mtop = 0U, keys;

	fav_sram_save_menu_path(in_full_path);
	fav_sram_load_menu_path(full_path);
	slash = my_strrchr(full_path, '/');
	base  = slash ? (slash + 1) : full_path;

	if (msel < mtop) mtop = msel;
	else if (msel >= (UINT8)(mtop + 4U)) mtop = (UINT8)(msel - 3U);
	fav_stage_5slots(full_path, base, mtop, is_fav_tab);
	s4_sub_commit(4U, 25U, S6_MENU10_CUR_Y(msel - mtop), 0U, 0U, S4_BAR_MENU, (UINT16)(msel + 1U), 5U);
	pad_take();

	while (1)
	{
		wait_vbl_done();
		keys = pad_menu();
		if (!keys) continue;

		if (keys & (J_B | J_START))
		{
			fav_sram_load_menu_path(full_path);
			return 0U;
		}
		if (keys & (J_UP | J_DOWN))
		{
			UINT8 old_top = mtop;
			if (keys & J_UP) msel = msel ? (UINT8)(msel - 1U) : 4U;
			else             msel = (msel < 4U) ? (UINT8)(msel + 1U) : 0U;
			if (msel < mtop) mtop = msel;
			else if (msel >= (UINT8)(mtop + 4U)) mtop = (UINT8)(msel - 3U);
			if (mtop != old_top)
			{
				fav_sram_load_menu_path(full_path);
				slash = my_strrchr(full_path, '/');
				base  = slash ? (slash + 1) : full_path;
				fav_stage_5slots(full_path, base, mtop, is_fav_tab);
				s4_card_blit_rows4_bar(S6_MENU10_CUR_Y(msel - mtop), S4_BAR_MENU, (UINT16)(msel + 1U), 5U);
			}
			else
			{
				s6_blast_cheat_frame_b((const UINT8 *)0, (const UINT8 *)0, 0U,
				                       25U, S6_MENU10_CUR_Y(msel - mtop),
				                       S4_BAR_MENU, (UINT16)(msel + 1U), 5U);
			}
		}
		else if (keys & J_A)
		{
			fav_sram_load_menu_path(full_path);
			slash = my_strrchr(full_path, '/');
			base  = slash ? (slash + 1) : full_path;
			if (msel == 0U) return 2U;
			if (msel == 1U)
			{
				cheat_menu_open(base);
				fav_sram_load_menu_path(full_path);
				slash = my_strrchr(full_path, '/');
				base  = slash ? (slash + 1) : full_path;
				fav_stage_5slots(full_path, base, mtop, is_fav_tab);
				s4_sub_commit(4U, 25U, S6_MENU10_CUR_Y(msel - mtop), 0U, 0U, S4_BAR_MENU, (UINT16)(msel + 1U), 5U);
				pad_take();
				continue;
			}
			if (msel == 2U)
			{
				fav_toggle_full(full_path);
				if (is_fav_tab)
					return 1U;
				s4_wide_begin(1U);
				fav_stage_str10(0U, 34U, fav_is_fav_full(full_path) ? ZHS_RM_FAV_DEL : ZHS_RM_FAV_ADD);
				s4_card_blit_slot(0U, (UINT8)(45U + (UINT8)((2U - mtop) << 4)));
				continue;
			}
			if (msel == 3U)
			{
				save_manager(base);
				fav_sram_load_menu_path(full_path);
				slash = my_strrchr(full_path, '/');
				base  = slash ? (slash + 1) : full_path;
				fav_stage_5slots(full_path, base, mtop, is_fav_tab);
				s4_card_blit_rows4_bar(S6_MENU10_CUR_Y(msel - mtop), S4_BAR_MENU, (UINT16)(msel + 1U), 5U);
				pad_take();
				continue;
			}
			if (fav_is_flaunch_full(full_path))
			{
				cfg_flaunch[0] = '#';
				cfg_flaunch[1] = 0;
			}
			else if (strlen(full_path) + 2U <= FLAUNCH_MAX)
			{
				if (cfg_flaunch[0] == '#')
				{
					cfg_flaunch[0] = '#';
					strcpy(cfg_flaunch + 1, full_path);
				}
				else
				{
					strcpy(cfg_flaunch, full_path);
				}
			}
			cfg_changed(CFG_OTHER);
			cfg_flush();
			s4_wide_begin(1U);
			fav_stage_str10(0U, 34U, fav_fl_label(full_path));
			s4_card_blit_slot(0U, (UINT8)(45U + (UINT8)((4U - mtop) << 4)));
		}
	}
}

static UINT8 fav_prepare_launch_idx(UINT8 f_idx)
{
	char *slash;
	INT16 dlen;

	fav_map();
	strcpy(lfname_temp, FAV_ENT_PTR(f_idx));
	fav_unmap();

	slash = my_strrchr(lfname_temp, '/');
	if (!slash) return 0U;
	dlen = (INT16)(slash - lfname_temp);
	if (dlen < 0 || dlen >= MAX_path_len) return 0U;

	if (dlen == 0)
	{
		currentpath[0] = '/';
		currentpath[1] = 0;
	}
	else
	{
		memcpy(currentpath, lfname_temp, (UINT16)dlen);
		currentpath[dlen] = 0;
	}
	if (!s6_chdir_healed(currentpath))
		return 0U;
	memmove(lfname_temp, slash + 1, strlen(slash + 1) + 1U);
	hw_set_page(A000Address_TF);
	if (f_open_bank(&gfil, lfname_temp, FA_READ) != FR_OK)
		return 0U;
	f_close_bank(&gfil);
	return 1U;
}

UINT8 fav_tab_loop(void) __banked
{
	UINT8 vis     = LIST_ROWS;
	UINT8 has_rec = cfg_recent_fav ? 1U : 0U;
	UINT8 fav_cnt = fav_count();
	UINT8 total   = (UINT8)(fav_cnt + has_rec);
	UINT8 sel = 0U, top = 0U;
	UINT16 shift = 0U, last_px = 0U, full_w, px, idle_f = 0U, idle_lim;
	UINT8 keys, old_sel, act, f_idx, idle_t = (UINT8)sys_time;
	const char *slash, *base;

	s6_list_cache_inv_b();
	fav_draw_window(fav_cnt, has_rec, top, sel);
	pad_take();

	while (1)
	{
		wait_vbl_done();
		vis = LIST_ROWS;
		keys = pad_menu();
		if (!keys && total != 0U && !(has_rec && sel == 0U))
		{
			shift++;
			if (shift >= 32U && (shift & 1U) == 0U)
			{
				f_idx = (UINT8)(sel - has_rec);
				fav_map();
				strcpy(fav_tmp_path, FAV_ENT_PTR(f_idx));
				fav_unmap();
				slash = my_strrchr(fav_tmp_path, '/');
				base  = slash ? (slash + 1) : fav_tmp_path;
				fav_clean_title(base, fav_disp);
				full_w = s4_list_text_width(fav_disp);
				if (full_w > 126U)
				{
					UINT16 max_px = (UINT16)(full_w - 126U);
					UINT16 glide  = (UINT16)(max_px << 1);
					UINT16 period = (UINT16)(92U + glide);
					UINT16 t      = (UINT16)(shift % period);
					if (t < 32U) px = 0U;
					else if (t < (UINT16)(32U + glide)) px = (UINT16)(((t - 32U) >> 1) + 1U);
					else px = max_px;
					if (px > max_px) px = max_px;
					if (px != last_px)
					{
						last_px = px;
						s4_scroll_row12((UINT8)(sel - top), fav_disp, px);
					}
				}
			}
		}

		if (!keys)
		{
			idle_lim = wp_idle_threshold_frames();
			if (idle_lim != 0U)
			{
				UINT8 dt = (UINT8)((UINT8)sys_time - idle_t);
				idle_t = (UINT8)sys_time;
				if (dt == 0U || dt > 16U) dt = 1U;
				idle_f = (UINT16)(idle_f + dt);
				if (idle_f >= idle_lim)
				{
					idle_f = 0U;
					wp_enter_standby();
					s6_list_cache_inv_b();
					fav_draw_window(fav_cnt, has_rec, top, sel);
					pad_take();
					idle_t = (UINT8)sys_time;
					last_px = 0U;
					shift = 0U;
				}
			}
			continue;
		}
		idle_f = 0U;
		idle_t = (UINT8)sys_time;

		if (keys & J_SELECT)
			return FAV_ACT_NEXT_TAB;

		if (total == 0U) continue;

		if (keys & (J_UP | J_DOWN | J_LEFT | J_RIGHT))
		{
			old_sel = sel;
			if (last_px != 0U && !(has_rec && old_sel == 0U))
			{
				f_idx = (UINT8)(old_sel - has_rec);
				fav_map();
				strcpy(fav_tmp_path, FAV_ENT_PTR(f_idx));
				fav_unmap();
				slash = my_strrchr(fav_tmp_path, '/');
				base  = slash ? (slash + 1) : fav_tmp_path;
				fav_clean_title(base, fav_disp);
				s4_scroll_row12((UINT8)(old_sel - top), fav_disp, 0U);
				last_px = 0U;
			}
			shift = 0U;

			if (keys & J_UP)
				sel = sel ? (UINT8)(sel - 1U) : (UINT8)(total - 1U);
			else if (keys & J_DOWN)
				sel = ((UINT8)(sel + 1U) < total) ? (UINT8)(sel + 1U) : 0U;
			else if (keys & J_LEFT)
			{
				if (top > 0U)
				{
					UINT8 roff = (UINT8)(sel - top);
					top = (top > vis) ? (UINT8)(top - vis) : 0U;
					sel = (UINT8)(top + roff);
					fav_draw_window(fav_cnt, has_rec, top, sel);
					continue;
				}
				sel = 0U;
			}
			else
			{
				if ((UINT8)(top + vis) < total)
				{
					UINT8 roff = (UINT8)(sel - top);
					top = ((UINT8)(top + (UINT8)(vis << 1)) <= total) ? (UINT8)(top + vis) : (UINT8)(total - vis);
					sel = (UINT8)(top + roff);
					if (sel >= total) sel = (UINT8)(total - 1U);
					fav_draw_window(fav_cnt, has_rec, top, sel);
					continue;
				}
				sel = (UINT8)(total - 1U);
			}

			if (sel < top)
			{
				top = sel;
				fav_draw_window(fav_cnt, has_rec, top, sel);
			}
			else if ((UINT8)(sel - top) >= vis)
			{
				top = (UINT8)(sel - (vis - 1U));
				fav_draw_window(fav_cnt, has_rec, top, sel);
			}
			else
			{
				s4_set_cursor((UINT8)(sel - top));
				s4_update_bottom_count((UINT16)(sel + 1U), total);
			}
		}
		else if (keys & J_A)
		{
			if (has_rec && sel == 0U)
				return FAV_ACT_RECENT;
			if (fav_prepare_launch_idx((UINT8)(sel - has_rec)))
				return FAV_ACT_LAUNCH;
			Show_Error_file();
			while (!(joypad() & J_B)) wait_vbl_done();
			while (joypad() & J_B) wait_vbl_done();
			fav_draw_window(fav_cnt, has_rec, top, sel);
			pad_take();
		}
		else if (keys & J_START)
		{
			if (has_rec && sel == 0U)
				continue;
			f_idx = (UINT8)(sel - has_rec);
			fav_map();
			strcpy(fav_tmp_path, FAV_ENT_PTR(f_idx));
			fav_unmap();
			act = fav_rom_menu_fullpath(fav_tmp_path, 1U);
			if (act == 2U)
			{
				if (fav_prepare_launch_idx(f_idx))
					return FAV_ACT_LAUNCH;
				Show_Error_file();
				while (!(joypad() & J_B)) wait_vbl_done();
				while (joypad() & J_B) wait_vbl_done();
			}
			fav_cnt = fav_count();
			total   = (UINT8)(fav_cnt + has_rec);
			if (total == 0U) { sel = 0U; top = 0U; }
			else
			{
				if (sel >= total) sel = (UINT8)(total - 1U);
				if (top > sel) top = sel;
			}
			last_px = 0U;
			shift = 0U;
			s6_list_cache_inv_b();
			fav_draw_window(fav_cnt, has_rec, top, sel);
			pad_take();
		}
	}
}


/* ============================================================================
   v8.6 Pro Bank 41 Accelerator Helpers:
   1. 1-Pass Raw-Sector /CHEATS/ Unicode FNV-1a Hash + 512-Bit Bloom Index
      in Battery-Backed SRAM Bank 17 (0xA800..0xB65F, 0 ff_convert calls during scan!)
   2. Direct Raw-Cluster .CHT Sequential Sector Reader (0 f_open / 0 f_lseek!)
   3. Pure Mode-1 VBlank (0 Mode-3 read/write violations!) Outer Strip + 18-OAM
      Save/Restore & 6-Tile-Row GDMA Staging Builder for 1-VBlank Cheat Flip/Scroll
   ========================================================================== */
#include <gb/cgb.h>
#include "SD_operate.h"
#include "cheat_priv.h"

extern FATFS EZcardFs;
extern DIR dir;
extern WCHAR LfnBuf[];

#define CHT_IDX_HASH_LO16  ((UINT16 *)0xA800U) /* 512 * 2B = 1,024B (0xA800..0xABFF) */
#define CHT_IDX_LOC32      ((UINT32 *)0xAC00U) /* 512 * 4B = 2,048B (0xAC00..0xB3FF): (dir_lba << 4) | eidx */
#define CHT_IDX_HASH_HI8   ((UINT8  *)0xB400U) /* 512 * 1B =   512B (0xB400..0xB5FF) */
#define CHT_IDX_BLOOM64      ((UINT8  *)0xB600U) /*  64B = 512-bit primary Bloom filter (0xB600..0xB63F) */
#define CHT_IDX_HDR_PTR      ((cht_didx_hdr_t *)0xB640U) /* 24B header (0xB640..0xB657) */
#define CHT_IDX_OVF_BLOOM128 ((UINT8  *)0xB660U) /* 128B = 1024-bit overflow Bloom filter (0xB660..0xB6DF < 0xB7F8!) */

typedef struct {
	UINT8  m0;            /* 'C' */
	UINT8  m1;            /* 'I' */
	UINT8  m2;            /* 'B' */
	UINT8  state;         /* 1 = /CHEATS/ indexed, 2 = /CHEATS/ absent on TF card */
	UINT8  overflow;      /* 1 = >448 .cht files */
	UINT8  csize;
	UINT16 count;
	UINT32 dir_sect0;
	UINT32 dir_sect_last;
	UINT32 database;
	UINT16 dir_sig16;
	UINT16 dir_sig_last;
} cht_didx_hdr_t;

static UINT8 s_cht41_boot_unverified = 1U;
extern UINT8 s4_page_buf[];
extern UINT32 cp_hash_wstem_oem_b(const WCHAR *wsrc, UINT8 wlen, WCHAR *ck64, WCHAR *cv64) __banked;

static WCHAR cht41_wup(WCHAR w)
{
	if (w >= (WCHAR)'a' && w <= (WCHAR)'z') return (WCHAR)(w - 0x20U);
	return w;
}

static UINT8 cht41_sum_sfn(const UINT8 *ent)
{
	UINT8 s = 0U, i;
	for (i = 0U; i < 11U; i++)
		s = (UINT8)(((s >> 1) | (UINT8)(s << 7)) + ent[i]);
	return s;
}

static void cht41_lfn_unpack13(WCHAR *dst, const UINT8 *ent)
{
	memcpy(dst,       ent + 1U,  10U);
	memcpy(dst + 5U,  ent + 14U, 12U);
	memcpy(dst + 11U, ent + 28U,  4U);
}

/* Direct zero-bank-switch 16-bit-pair OEM stem hash (matches cp_hash_wstem_oem_b 100%!) */
static UINT32 cht41_hash_gbk_stem(const char *gbk_s)
{
	UINT16 h_lo = 0x9DC5U, h_hi = 0x811CU;
	while (*gbk_s)
	{
		UINT8 c1 = (UINT8)*gbk_s++;
		UINT16 oem;
		if (c1 < 0x80U)
		{
			oem = (UINT16)((c1 >= 'a' && c1 <= 'z') ? (UINT8)(c1 - 0x20U) : c1);
		}
		else if (*gbk_s)
		{
			oem = ((UINT16)c1 << 8) | (UINT8)*gbk_s++;
		}
		else
		{
			break;
		}
		h_lo = (UINT16)((h_lo << 1) | (h_lo >> 15)) ^ oem;
		h_hi = (UINT16)((h_hi << 1) | (h_hi >> 15)) + (UINT16)(h_lo ^ 0x9E37U);
	}
	h_lo ^= (UINT16)(h_hi >> 3) ^ (UINT16)(h_lo << 7);
	h_hi += (UINT16)(h_lo << 5) ^ (UINT16)(h_lo >> 9);
	if ((h_lo | h_hi) == 0U) h_lo = 1U;
	return ((UINT32)h_hi << 16) | (UINT32)h_lo;
}

static UINT16 cht41_sect_sig16(const UINT8 *buf512)
{
	UINT16 s = 0x5A3CU, i;
	for (i = 0U; i < 512U; i += 2U)
		s = (UINT16)(((s << 3) | (s >> 13)) ^ ((UINT16)buf512[i] | ((UINT16)buf512[i + 1U] << 8)));
	return s;
}

void cht_b41_dir_idx_inv(void) __banked
{
	s_cht41_boot_unverified = 1U;
	HW_BANK = SAVE_info_sram_bank;
	hw_set_page(A000Address_SRAM);
	CHT_IDX_HDR_PTR->m0 = 0U;
	CHT_IDX_HDR_PTR->state = 0U;
	HW_BANK = 0U;
	hw_set_page(A000Address_TF);
}

void cht_b41_mark_warm_boot(void) __banked
{
	s_cht41_boot_unverified = 1U;
}

static void cht41_build_dir_idx(void)
{
	static const UINT8 off13[19] = {
		0U, 13U, 26U, 39U, 52U, 65U, 78U, 91U, 104U, 117U,
		130U, 143U, 156U, 169U, 182U, 195U, 208U, 221U, 234U
	};
	char cdir_path[8];
	UINT32 cur_clust, cur_sect, last_sect = 0UL, cached_fat = 0xFFFFFFFFUL, fat_sect, tmp_cl;
	UINT16 root_left, cnt = 0U, sig0 = 0U, sig_last = 0U;
	UINT8  sec_in_cl = 0U, csz, overflow = 0U, first_sec = 1U;
	UINT8  lfn_ord = 0xFFU, lfn_sum = 0U;
	UINT8  eidx, c0, attr, ord, woff;

	HW_BANK = SAVE_info_sram_bank;
	hw_set_page(A000Address_SRAM);
	if (CHT_IDX_HDR_PTR->m0 == 'C' && CHT_IDX_HDR_PTR->m1 == 'I' &&
	    CHT_IDX_HDR_PTR->m2 == 'B' && CHT_IDX_HDR_PTR->state != 0U &&
	    CHT_IDX_HDR_PTR->database == EZcardFs.database &&
	    CHT_IDX_HDR_PTR->csize == EZcardFs.csize)
	{
		UINT8  st_c   = CHT_IDX_HDR_PTR->state;
		UINT32 ds0    = CHT_IDX_HDR_PTR->dir_sect0;
		UINT32 dsl    = CHT_IDX_HDR_PTR->dir_sect_last;
		UINT16 esig0  = CHT_IDX_HDR_PTR->dir_sig16;
		UINT16 esigl  = CHT_IDX_HDR_PTR->dir_sig_last;
		HW_BANK = 0U;
		hw_set_page(A000Address_TF);
		if (!s_cht41_boot_unverified)
			return;
		s_cht41_boot_unverified = 0U;
		if (st_c == 1U && ds0 != 0UL &&
		    Read_SD_sectors(ds0, 1U, SD_buffer) == 0U &&
		    cht41_sect_sig16(SD_buffer) == esig0 &&
		    (dsl == ds0 || dsl == 0UL ||
		     (Read_SD_sectors(dsl, 1U, SD_buffer) == 0U && cht41_sect_sig16(SD_buffer) == esigl)))
		{
			return;
		}
		HW_BANK = SAVE_info_sram_bank;
		hw_set_page(A000Address_SRAM);
	}
	s_cht41_boot_unverified = 0U;
	memset((void *)0xA800U, 0, 0x0EE0U);
	CHT_IDX_HDR_PTR->m0       = 'C';
	CHT_IDX_HDR_PTR->m1       = 'I';
	CHT_IDX_HDR_PTR->m2       = 'B';
	memset(&s4_page_buf[512], 0, 256U);
	CHT_IDX_HDR_PTR->csize    = EZcardFs.csize;
	CHT_IDX_HDR_PTR->database = EZcardFs.database;
	HW_BANK = 0U;
	hw_set_page(A000Address_TF);

	memcpy(cdir_path, "/CHEATS", 8U);
	if (f_opendir(&dir, cdir_path) != FR_OK ||
	    (EZcardFs.fs_type != FS_FAT32 && EZcardFs.fs_type != FS_FAT16))
	{
		HW_BANK = SAVE_info_sram_bank;
		hw_set_page(A000Address_SRAM);
		CHT_IDX_HDR_PTR->state = 2U;
		HW_BANK = 0U;
		hw_set_page(A000Address_TF);
		return;
	}

	cur_clust = dir.clust;
	cur_sect  = dir.sect;
	root_left = (cur_clust == 0UL) ? (UINT16)(EZcardFs.n_rootdir >> 4) : 0U;

	HW_BANK = SAVE_info_sram_bank;
	hw_set_page(A000Address_SRAM);
	CHT_IDX_HDR_PTR->dir_sect0 = cur_sect;
	HW_BANK = 0U;
	hw_set_page(A000Address_TF);

	while (cur_sect != 0UL)
	{
		const UINT8 *ent;
		hw_set_page(A000Address_TF);
		if (Read_SD_sectors(cur_sect, 1U, EZcardFs.win) != 0U)
			break;
		last_sect = cur_sect;
		sig_last  = cht41_sect_sig16(EZcardFs.win);
		if (first_sec) { sig0 = sig_last; first_sec = 0U; }

		ent = EZcardFs.win;
		for (eidx = 0U; eidx < 16U; eidx++, ent += 32U)
		{
			WCHAR sfn_w[12];
			const WCHAR *ws = LfnBuf;
			UINT8 wlen = 0U;

			c0 = ent[0];
			if (c0 == 0x00U) goto idx_done;
			if (c0 == 0xE5U) { lfn_ord = 0xFFU; continue; }

			attr = (UINT8)(ent[11] & 0x3FU);
			if (attr == 0x0FU)
			{
				if (ent[26] != 0U || ent[27] != 0U) { lfn_ord = 0xFFU; continue; }
				ord = (UINT8)(c0 & 0x3FU);
				if (c0 & 0x40U)
				{
					if (ord == 0U || ord > 19U) { lfn_ord = 0xFFU; continue; }
					lfn_sum = ent[13];
					lfn_ord = ord;
				}
				if (ord != lfn_ord || ent[13] != lfn_sum || ord == 0U || ord > 19U)
				{
					lfn_ord = 0xFFU;
					continue;
				}
				woff = off13[(UINT8)(ord - 1U)];
				cht41_lfn_unpack13(&LfnBuf[woff], ent);
				if (c0 & 0x40U) LfnBuf[woff + 13U] = 0U;
				lfn_ord--;
				continue;
			}
			if (attr & (AM_VOL | AM_DIR)) { lfn_ord = 0xFFU; continue; }

			if (lfn_ord == 0U && cht41_sum_sfn(ent) == lfn_sum)
			{
				while (wlen < 240U && LfnBuf[wlen] != 0U && LfnBuf[wlen] != 0xFFFFU) wlen++;
			}
			lfn_ord = 0xFFU;

			if (wlen == 0U)
			{
				UINT8 si = 0U;
				while (si < 11U)
				{
					UINT8 sc = ent[si++];
					if (sc == ' ') continue;
					if (sc == 0x05U) sc = 0xE5U;
					if (si == 9U) sfn_w[wlen++] = (WCHAR)'.';
					sfn_w[wlen++] = (WCHAR)sc;
				}
				ws = sfn_w;
			}

			if (wlen > 4U && ws[wlen - 4U] == (WCHAR)'.' &&
			    cht41_wup(ws[wlen - 3U]) == (WCHAR)'C' &&
			    cht41_wup(ws[wlen - 2U]) == (WCHAR)'H' &&
			    cht41_wup(ws[wlen - 1U]) == (WCHAR)'T')
			{
				UINT32 h = cp_hash_wstem_oem_b(ws, (UINT8)(wlen - 4U), (WCHAR *)&s4_page_buf[512], (WCHAR *)&s4_page_buf[640]);
				UINT16 b1 = (UINT16)h & 511U;
				UINT16 b2 = (UINT16)(h >> 9) & 511U;
				HW_BANK = SAVE_info_sram_bank;
				hw_set_page(A000Address_SRAM);
				if (cnt < 448U)
				{
					UINT16 sl = b1;
					UINT16 step;
					CHT_IDX_BLOOM64[b1 >> 3] |= (UINT8)(1U << (b1 & 7U));
					CHT_IDX_BLOOM64[b2 >> 3] |= (UINT8)(1U << (b2 & 7U));
					for (step = 0U; step < 512U; step++)
					{
						if (CHT_IDX_LOC32[sl] == 0UL)
						{
							CHT_IDX_LOC32[sl]     = (cur_sect << 4) | (UINT32)eidx;
							CHT_IDX_HASH_LO16[sl] = (UINT16)h;
							CHT_IDX_HASH_HI8[sl]  = (UINT8)(h >> 16);
							cnt++;
							break;
						}
						sl = (UINT16)((sl + 1U) & 511U);
					}
				}
				else
				{
					UINT16 ob1 = (UINT16)h & 1023U;
					UINT16 ob2 = (UINT16)(h >> 10) & 1023U;
					CHT_IDX_OVF_BLOOM128[ob1 >> 3] |= (UINT8)(1U << (ob1 & 7U));
					CHT_IDX_OVF_BLOOM128[ob2 >> 3] |= (UINT8)(1U << (ob2 & 7U));
					overflow = 1U;
				}
				HW_BANK = 0U;
				hw_set_page(A000Address_TF);
			}
		}

		if (cur_clust == 0UL)
		{
			if (--root_left == 0U) break;
			cur_sect++;
		}
		else if (++sec_in_cl < EZcardFs.csize)
		{
			cur_sect++;
		}
		else
		{
			const UINT8 *pf;
			sec_in_cl = 0U;
			if (EZcardFs.fs_type == FS_FAT32)
			{
				fat_sect = EZcardFs.fatbase + (cur_clust >> 7);
				if (fat_sect != cached_fat)
				{
					hw_set_page(A000Address_TF);
					if (Read_SD_sectors(fat_sect, 1U, SD_buffer) != 0U) break;
					cached_fat = fat_sect;
				}
				pf = SD_buffer + (((UINT16)cur_clust & 0x7FU) << 2);
				cur_clust = (UINT32)pf[0] | ((UINT32)pf[1] << 8) |
				            ((UINT32)pf[2] << 16) | ((UINT32)(pf[3] & 0x0FU) << 24);
			}
			else
			{
				fat_sect = EZcardFs.fatbase + (cur_clust >> 8);
				if (fat_sect != cached_fat)
				{
					hw_set_page(A000Address_TF);
					if (Read_SD_sectors(fat_sect, 1U, SD_buffer) != 0U) break;
					cached_fat = fat_sect;
				}
				pf = SD_buffer + (((UINT16)cur_clust & 0xFFU) << 1);
				cur_clust = (UINT32)pf[0] | ((UINT32)pf[1] << 8);
				if (cur_clust >= 0xFFF8UL) break;
			}
			if (cur_clust < 2UL || cur_clust >= EZcardFs.n_fatent) break;
			tmp_cl = cur_clust - 2UL;
			csz = EZcardFs.csize;
			while (csz > 1U) { tmp_cl <<= 1; csz >>= 1; }
			cur_sect = EZcardFs.database + tmp_cl;
		}
	}

idx_done:
	EZcardFs.winsect = 0xFFFFFFFFUL;
	HW_BANK = SAVE_info_sram_bank;
	hw_set_page(A000Address_SRAM);
	CHT_IDX_HDR_PTR->count         = cnt;
	CHT_IDX_HDR_PTR->overflow      = overflow;
	CHT_IDX_HDR_PTR->dir_sect_last = last_sect;
	CHT_IDX_HDR_PTR->dir_sig16     = sig0;
	CHT_IDX_HDR_PTR->dir_sig_last  = sig_last;
	CHT_IDX_HDR_PTR->state         = 1U;
	HW_BANK = 0U;
	hw_set_page(A000Address_TF);
}

static UINT8 cht41_probe_stem(const char *gbk_stem, UINT32 *out_sclust, UINT32 *out_fsize, UINT8 *out_overflow_miss)
{
	UINT8 st, ovf;
	UINT32 h, loc = 0UL;
	UINT16 b1, b2, sl, step;

	*out_overflow_miss = 0U;
	cht41_build_dir_idx();

	HW_BANK = SAVE_info_sram_bank;
	hw_set_page(A000Address_SRAM);
	st  = CHT_IDX_HDR_PTR->state;
	ovf = CHT_IDX_HDR_PTR->overflow;
	if (st != 1U || CHT_IDX_HDR_PTR->count == 0U)
	{
		HW_BANK = 0U;
		hw_set_page(A000Address_TF);
		return 0U;
	}
	HW_BANK = 0U;
	hw_set_page(A000Address_TF);

	h    = cht41_hash_gbk_stem(gbk_stem);
	b1   = (UINT16)h & 511U;
	b2   = (UINT16)(h >> 9) & 511U;

	HW_BANK = SAVE_info_sram_bank;
	hw_set_page(A000Address_SRAM);
	if (((CHT_IDX_BLOOM64[b1 >> 3] & (UINT8)(1U << (b1 & 7U))) != 0U) &&
	    ((CHT_IDX_BLOOM64[b2 >> 3] & (UINT8)(1U << (b2 & 7U))) != 0U))
	{
		sl = b1;
		for (step = 0U; step < 512U; step++)
		{
			UINT32 lv = CHT_IDX_LOC32[sl];
			if (lv == 0UL) break;
			if (CHT_IDX_HASH_LO16[sl] == (UINT16)h &&
			    CHT_IDX_HASH_HI8[sl]  == (UINT8)(h >> 16))
			{
				loc = lv;
				break;
			}
			sl = (UINT16)((sl + 1U) & 511U);
		}
	}
	if (loc == 0UL && ovf)
	{
		UINT16 ob1 = (UINT16)h & 1023U;
		UINT16 ob2 = (UINT16)(h >> 10) & 1023U;
		if (((CHT_IDX_OVF_BLOOM128[ob1 >> 3] & (UINT8)(1U << (ob1 & 7U))) != 0U) &&
		    ((CHT_IDX_OVF_BLOOM128[ob2 >> 3] & (UINT8)(1U << (ob2 & 7U))) != 0U))
		{
			*out_overflow_miss = 1U;
		}
	}
	HW_BANK = 0U;
	hw_set_page(A000Address_TF);

	if (loc == 0UL)
		return 0U;

	if (Read_SD_sectors(loc >> 4, 1U, SD_buffer) != 0U)
		return 0U;
	{
		const UINT8 *ent = SD_buffer + (((UINT16)loc & 15U) << 5);
		UINT32 cl = (UINT32)ent[26] | ((UINT32)ent[27] << 8);
		if (EZcardFs.fs_type == FS_FAT32)
			cl |= ((UINT32)ent[20] << 16) | ((UINT32)(ent[21] & 0x0FU) << 24);
		*out_sclust = cl;
		*out_fsize  = (UINT32)ent[28] | ((UINT32)ent[29] << 8) |
		              ((UINT32)ent[30] << 16) | ((UINT32)ent[31] << 24);
	}
	return 1U;
}

/* Locate /CHEATS/<stem>.cht (or /CHEATS/<base>.cht) in <=1 SD read (0 SD reads on miss!) */
UINT8 cht_b41_locate_cht(const char *stem_w, const char *base_w, UINT32 *out_sclust, UINT32 *out_fsize) __banked
{
	UINT8 ovf1 = 0U, ovf2 = 0U;
	if (cht41_probe_stem(stem_w, out_sclust, out_fsize, &ovf1))
		return 1U;
	if (strcmp(stem_w, base_w) != 0 && cht41_probe_stem(base_w, out_sclust, out_fsize, &ovf2))
		return 1U;
	if (ovf1 || ovf2)
	{
		char *lpath = (char *)&s4_page_buf[512];
		UINT8 pass;
		for (pass = 0U; pass < 2U; pass++)
		{
			const char *cand = (pass == 0U) ? stem_w : base_w;
			if (pass == 0U && !ovf1) continue;
			if (pass == 1U && (!ovf2 || strcmp(stem_w, base_w) == 0)) continue;
			strcpy(lpath, "/CHEATS/");
			strncat(lpath, cand, 148U);
			strcat(lpath, ".cht");
			hw_set_page(A000Address_TF);
			if (f_open_bank(&gfil, lpath, FA_READ) == FR_OK)
			{
				*out_sclust = gfil.sclust;
				*out_fsize  = f_size(&gfil);
				f_close_bank(&gfil);
				return 1U;
			}
		}
	}
	return 0U;
}

/* Pure Mode-1 VBlank (LY=144..150, ZERO Mode-3 VRAM reads/writes!) backup & restore of
   outer strips ty=2,3,14,15 (tx=2..18, 4 * 272B tiles + 4 * 17B attrs) + 18 row-icon shadow_OAM .y bytes
   stored in SRAM Bank 12 0xB700..0xBBA0! */
static void cht41_wait_mode1_di(void)
{
	while (LY_REG >= 143U) {}
	while (LY_REG < 143U) {}
	__asm__("di");
	while (LY_REG < 144U) {}
}

/* SRAM Bank 12 0xB700..0xBF71 (2,162 B < 2,304 B free) Full 19-Col Cheat-6 Backup & 1-Frame Atomic Restore:
   - [0x000..0x4BF] (1,216 B): ty = 2, 3, 14, 15 x 19 cols (tx = 1..19 at 0x8390, 0x84D0, 0x9290, 0x93D0)
   - [0x4C0..0x69F] (  480 B): ty = 4..13 x 3 cols (tx = 1, 18, 19 at +0x10, +0x120, +0x130)
   - [0x6A0..0x85F] (  448 B): full VBK=1 0x9840..0x99FF (ty = 2..15 x 32 cols = 28 GDMA blocks)
   - [0x860..0x871] (   18 B): 18 row-icon shadow_OAM .y bytes */
static UINT8 s_cht_oy18[20];

static void cht41_gdma_blocks(UINT16 ts, UINT16 td, UINT8 nblk, UINT8 vbk)
{
	UINT8 k = 0U;
	while (k < nblk)
	{
		UINT8 rem = (UINT8)(nblk - k);
		UINT8 ly  = LY_REG;
		UINT8 nb  = (ly >= 144U && ly <= 150U) ? ((rem > 28U) ? 28U : rem) : ((rem >= 2U) ? 2U : 1U);
		UINT8 sh = (UINT8)(ts >> 8), sl = (UINT8)ts;
		UINT8 dh = (UINT8)((td >> 8) & 0x1FU), dl = (UINT8)td;
		__asm__("di");
		if (LY_REG < 144U || LY_REG > 151U)
		{
			nb = (rem >= 2U) ? 2U : 1U;
			while ((STAT_REG & 3U) != 3U) {}
			while ((STAT_REG & 3U) != 0U) {}
		}
		if (vbk) VBK_REG = 1U;
		HDMA1_REG = sh; HDMA2_REG = sl;
		HDMA3_REG = dh; HDMA4_REG = dl;
		HDMA5_REG = (UINT8)(nb - 1U);
		if (vbk) VBK_REG = 0U;
		__asm__("ei");
		ts = (UINT16)(ts + ((UINT16)nb << 4));
		td = (UINT16)(td + ((UINT16)nb << 4));
		k  = (UINT8)(k + nb);
	}
}

static void cht41_dmg_copy(UINT16 vdst, const UINT8 *src, UINT16 len)
{
	UINT16 i = 0U;
	volatile UINT8 *vp = (volatile UINT8 *)vdst;
	while (i < len)
	{
		UINT8 b0 = src[i], b1 = src[i + 1U];
		__asm__("di");
		while ((STAT_REG & 2U) != 0U) {}
		vp[i]      = b0;
		vp[i + 1U] = b1;
		__asm__("ei");
		i = (UINT16)(i + 2U);
	}
}

void cht_b41_bg_save_restore(UINT8 restore) __banked
{
	static const UINT16 vt4[4] = { 0x8390U, 0x84D0U, 0x9290U, 0x93D0U };
	UINT8 *al0 = (UINT8 *)(((UINT16)s4_page_buf + 15U) & 0xFFF0U);
	UINT8 s, k;

	if (!restore)
	{
		/* 1. Save 4 x 304B strips (ty = 2, 3, 14, 15, tx = 1..19) into SRAM12 0xB700..0xBBBF */
		for (s = 0U; s < 4U; s++)
		{
			UINT8 *dt = al0 + (UINT16)s * 304U;
			cht41_wait_mode1_di();
			memcpy(dt, (const void *)vt4[s], 160U);
			__asm__("ei");
			cht41_wait_mode1_di();
			memcpy(dt + 160U, (const void *)(vt4[s] + 160U), 144U);
			__asm__("ei");
		}
		HW_BANK = CHT_TITLE_SRAM_BANK;
		hw_set_page(A000Address_SRAM);
		memcpy((void *)0xB700U, al0, 1216U);

		/* 2. Save ty = 4..13 x 3 cols (tx = 1, 18, 19 = 480 B) + VBK=1 0x9840..0x99FF (448 B) + 18B OAM */
		for (s = 0U; s < 10U; s++)
		{
			UINT16 vr = (UINT16)(0x8100U + (UINT16)(4U + s) * 320U);
			UINT8 *dm = al0 + (UINT16)s * 48U;
			s6_read_vram16_home((UINT16)(vr + 0x10U),  dm);
			s6_read_vram16_home((UINT16)(vr + 0x120U), dm + 16U);
			s6_read_vram16_home((UINT16)(vr + 0x130U), dm + 32U);
		}
		if (cgb_mode)
		{
			UINT8 *da = al0 + 480U;
			cht41_wait_mode1_di();
			VBK_REG = 1U;
			memcpy(da, (const void *)0x9840U, 160U);
			VBK_REG = 0U;
			__asm__("ei");
			cht41_wait_mode1_di();
			VBK_REG = 1U;
			memcpy(da + 160U, (const void *)(0x9840U + 160U), 160U);
			VBK_REG = 0U;
			__asm__("ei");
			cht41_wait_mode1_di();
			VBK_REG = 1U;
			memcpy(da + 320U, (const void *)(0x9840U + 320U), 128U);
			VBK_REG = 0U;
			__asm__("ei");
		}
		for (k = 0U; k < 16U; k++) s_cht_oy18[k] = shadow_OAM[(UINT8)(9U + k)].y;
		s_cht_oy18[16] = shadow_OAM[34].y;
		s_cht_oy18[17] = shadow_OAM[35].y;
		s_cht_oy18[18] = shadow_OAM[37].y;
		s_cht_oy18[19] = shadow_OAM[38].y;

		HW_BANK = CHT_TITLE_SRAM_BANK;
		hw_set_page(A000Address_SRAM);
		memcpy((void *)(0xB700U + 0x4C0U), al0, 928U);
		memcpy((void *)(0xB700U + 0x860U), s_cht_oy18, 20U);
		HW_BANK = 0U;
		hw_set_page(A000Address_TF);
		return;
	}

	if (restore == 4U)
	{
		/* Pre-VBlank off-screen boundary seed for 17-col START menu (ty=3..14, tx=2..18) in SRAM30!
		   Note: s4_page_buf[0..1079] holds START menu's 5 slots right now -> use scratch at s4_page_buf[1088..1679]! */
		UINT8 *wtmp = &s4_page_buf[1088];
		HW_BANK = CHT_TITLE_SRAM_BANK;
		hw_set_page(A000Address_SRAM);
		memcpy(wtmp, (const void *)(0xB700U + 304U + 16U), 272U);         /* ty=3, tx=2..18 */
		memcpy(wtmp + 272U, (const void *)(0xB700U + 608U + 16U), 272U);  /* ty=14, tx=2..18 */
		memcpy(s_cht_oy18, (const void *)(0xB700U + 0x860U), 20U);

		HW_BANK = S6_UI_SRAM_BANK;
		memcpy((void *)0xA000U, wtmp, 272U);
		memcpy((void *)(0xA000U + 11U * 272U), wtmp + 272U, 272U);

		/* Copy saved tx=18 (col 16 of 17-col START menu) for ty=4..13 from SRAM12 so Cheat-6's x=144..150 border never leaks! */
		HW_BANK = CHT_TITLE_SRAM_BANK;
		for (s = 0U; s < 10U; s++)
			memcpy(wtmp + (UINT16)s * 16U, (const void *)(0xB700U + 0x4C0U + (UINT16)s * 48U + 16U), 16U);

		HW_BANK = S6_UI_SRAM_BANK;
		for (s = 0U; s < 10U; s++)
			memcpy((void *)(0xA000U + (UINT16)(1U + s) * 272U + 256U), wtmp + (UINT16)s * 16U, 16U);
		return;
	}

	if (restore == 7U)
	{
		/* Tag-9 skip-unchanged-tile compression on ty=7..14 (tx=2..18) so B#1 commits in 1 single VBlank frame! */
		if (cgb_mode)
		{
			UINT8 vt[16];
			HW_BANK = S6_UI_SRAM_BANK;
			hw_set_page(A000Address_SRAM);
			for (s = 4U; s < 12U; s++)
			{
				UINT16 vrow = (UINT16)(0x8100U + (UINT16)(3U + s) * 320U + 0x20U);
				UINT8 *srow = (UINT8 *)(0xA000U + (UINT16)s * 272U);
				for (k = 0U; k < 17U; k++, vrow += 16U, srow += 16U)
				{
					s6_read_vram16_home(vrow, vt);
					if (memcmp(srow, vt, 16U) == 0)
					{
						srow[0] = 0x5AU; srow[1] = 0xA5U; srow[2] = 0x5AU; srow[3] = 0xA5U;
					}
				}
			}
		}
		return;
	}

	if (restore == 5U)
	{
		for (k = 0U; k < 16U; k++) shadow_OAM[(UINT8)(9U + k)].y = s_cht_oy18[k];
		shadow_OAM[34].y = s_cht_oy18[16];
		shadow_OAM[35].y = s_cht_oy18[17];
		shadow_OAM[37].y = s_cht_oy18[18];
		shadow_OAM[38].y = s_cht_oy18[19];
		return;
	}

	if (restore == 3U)
	{
		/* Runs right after s6_gdma_top_rows consumed al0[0..1087] -> al0[0..1439] is 100% free 16B-aligned WRAM!
		   Restore full VBK=1 0x9840..0x99FF (28 blocks) + ty=2 (tx=1..19, 19 blocks) + tx=1 (ty=3..14, 12 x 1 block)! */
		HW_BANK = CHT_TITLE_SRAM_BANK;
		hw_set_page(A000Address_SRAM);
		memcpy(al0, (const void *)(0xB700U + 0x6A0U), 448U);
		memcpy(al0 + 448U, (const void *)0xB700U, 304U);
		memcpy(al0 + 752U, (const void *)(0xB700U + 304U), 16U);
		for (s = 0U; s < 10U; s++)
			memcpy(al0 + 768U + (UINT16)s * 16U, (const void *)(0xB700U + 0x4C0U + (UINT16)s * 48U), 16U);
		memcpy(al0 + 928U, (const void *)(0xB700U + 608U), 16U);
		HW_BANK = S6_UI_SRAM_BANK;

		if (cgb_mode)
		{
			cht41_gdma_blocks((UINT16)al0, 0x1840U, 28U, 1U);
			cht41_gdma_blocks((UINT16)(al0 + 448U), 0x0390U, 19U, 0U);
			for (s = 0U; s < 12U; s++)
				cht41_gdma_blocks((UINT16)(al0 + 752U + (UINT16)s * 16U), (UINT16)(0x04D0U + (UINT16)s * 320U), 1U, 0U);
		}
		else
		{
			cht41_dmg_copy(0x8390U, al0 + 448U, 304U);
			for (s = 0U; s < 12U; s++)
				cht41_dmg_copy((UINT16)(0x84D0U + (UINT16)s * 320U), al0 + 752U + (UINT16)s * 16U, 16U);
		}
		return;
	}

	if (restore == 8U)
	{
		/* Runs ahead of ty=15 beam right after s6_blast_sram_stream -> restore tx=19 (ty=3..14) + ty=15 (tx=1..19)! */
		HW_BANK = CHT_TITLE_SRAM_BANK;
		hw_set_page(A000Address_SRAM);
		memcpy(al0, (const void *)(0xB700U + 304U + 288U), 16U);
		for (s = 0U; s < 10U; s++)
			memcpy(al0 + 16U + (UINT16)s * 16U, (const void *)(0xB700U + 0x4C0U + (UINT16)s * 48U + 32U), 16U);
		memcpy(al0 + 176U, (const void *)(0xB700U + 608U + 288U), 16U);
		memcpy(al0 + 192U, (const void *)(0xB700U + 912U), 304U);
		HW_BANK = 0U;
		hw_set_page(A000Address_TF);

		if (cgb_mode)
		{
			for (s = 0U; s < 12U; s++)
				cht41_gdma_blocks((UINT16)(al0 + (UINT16)s * 16U), (UINT16)(0x05F0U + (UINT16)s * 320U), 1U, 0U);
			cht41_gdma_blocks((UINT16)(al0 + 192U), 0x13D0U, 19U, 0U);
		}
		else
		{
			for (s = 0U; s < 12U; s++)
				cht41_dmg_copy((UINT16)(0x85F0U + (UINT16)s * 320U), al0 + (UINT16)s * 16U, 16U);
			cht41_dmg_copy(0x93D0U, al0 + 192U, 304U);
		}
		return;
	}
}

/* Build 16B-aligned 6-tile-row (ty=4..9, y=32..79, tx=2..17 = 1,536B) GDMA buffer in al0 from SRAM Bank 30 6-row cache (0xA000..0xA8FF)!
   In full-width Cheat-6 (x=9..150), borders live in tx=1 (x=9) & tx=18 (x=150), so tx=2..17 has pure white interior + full y=32 divider! */
UINT8 *cht_b41_build_gdma6_from_sram30(void) __banked
{
	static const UINT8 ry6[6] = { 34U, 49U, 64U, 79U, 94U, 109U };
	UINT8 *al0 = (UINT8 *)(((UINT16)s4_page_buf + 15U) & 0xFFF0U);
	UINT8 wp0  = cgb_mode ? 0xFFU : 0x00U;
	UINT8 ty, c, py, r, sy;

	HW_BANK = S6_UI_SRAM_BANK;
	hw_set_page(A000Address_SRAM);

	for (ty = 0U; ty < 6U; ty++)
	{
		UINT8 *trow = al0 + ((UINT16)ty << 8);
		for (sy = 0U; sy < 8U; sy++)
		{
			py = (UINT8)(32U + (UINT8)(ty << 3) + sy);
			if (py == 32U)
			{
				for (c = 0U; c < 16U; c++)
				{
					UINT8 *tp = trow + ((UINT16)c << 4) + (UINT8)(sy << 1);
					tp[0] = 0x00U; tp[1] = 0xFFU;
				}
			}
			else
			{
				for (c = 0U; c < 16U; c++)
				{
					UINT8 *tp = trow + ((UINT16)c << 4) + (UINT8)(sy << 1);
					tp[0] = wp0; tp[1] = 0x00U;
				}
			}
		}
	}

	for (r = 0U; r < 4U; r++)
	{
		const UINT8 *sr = (const UINT8 *)(0xA000U + (UINT16)r * 384U);
		for (sy = 0U; sy < 12U; sy++, sr += 32U)
		{
			py = (UINT8)(ry6[r] + sy);
			if (py >= 80U) break;
			{
				UINT8 *trow = al0 + (((UINT16)((UINT8)(py >> 3) - 4U)) << 8) + (UINT8)((py & 7U) << 1);
				for (c = 0U; c < 16U; c++)
				{
					UINT8 *tp = trow + ((UINT16)c << 4);
					tp[0] = sr[(UINT8)(c << 1)];
					tp[1] = sr[(UINT8)((c << 1) + 1U)];
				}
			}
		}
	}

	HW_BANK = 0U;
	hw_set_page(A000Address_TF);
	return al0;
}

/* Relocated from Bank 47 (ui_zh_ext.c) & Bank 44 (cheat_zh.c) into spacious Bank 41 */
extern void s6_expand_5slots_raw16_b(UINT8 *hdr_out384) __banked;
extern void s6_fetch_tab_slice(UINT8 idx, UINT8 *dst160) __banked;

static void s6_pack_tab160_ext_b41(const UINT8 *src160, UINT8 *dst160)
{
	UINT8 y, c;
	for (y = 0U; y < 8U; y++)
	{
		for (c = 0U; c < 5U; c++)
		{
			UINT8 *d0 = &dst160[(UINT8)((c << 4) + (y << 1))];
			const UINT8 *s0 = &src160[(UINT8)(y * 10U + (c << 1))];
			d0[0]  = s0[0];  d0[1]  = s0[1];
			d0[80] = s0[80]; d0[81] = s0[81];
		}
	}
}

void s6_stage_tab_pair_b(UINT8 old_t, UINT8 new_t) __banked
{
	UINT8 tmp[170];
	UINT8 *tb = (UINT8 *)((((UINT16)s4_page_buf + 15U) & 0xFFF0U) + 1408U);
	s6_fetch_tab_slice((UINT8)(old_t << 1), tmp);
	if (cgb_mode) s6_pack_tab160_ext_b41(tmp, tb);
	else          memcpy(tb, tmp, 160U);
	s6_fetch_tab_slice((UINT8)((new_t << 1) | 1U), tmp);
	if (cgb_mode) s6_pack_tab160_ext_b41(tmp, tb + 160U);
	else          memcpy(tb + 160U, tmp, 160U);
}

void s4_card_blit_rows4_bar(UINT8 cur_y, UINT8 bar_mode, UINT16 idx, UINT16 total) __banked
{
	s6_expand_5slots_raw16_b((UINT8 *)0xB800U);
	s6_blast_cheat_frame_b((const UINT8 *)0xB800U,
	                       &s4_page_buf[0],
	                       0U,
	                       cur_y ? 25U : 0U,
	                       cur_y ? cur_y : 160U,
	                       bar_mode, idx, total);
}

void s4_card_blit_rows4(UINT8 cur_y) __banked
{
	s4_card_blit_rows4_bar(cur_y, 0xFFU, 0U, 0U);
}

void s4_rounded_box(UINT8 x0, UINT8 y0, UINT8 x1, UINT8 y1, UINT8 border_col, UINT8 fill_col, UINT8 shadow_col) __banked
{
	UINT8 br_out = (shadow_col != 0xFFU) ? shadow_col : 0U;
	s4_put_px(x0, y0, 0U); s4_put_px((UINT8)(x0 + 1U), y0, 0U); s4_put_px(x0, (UINT8)(y0 + 1U), 0U);
	s4_put_px(x1, y0, 0U); s4_put_px((UINT8)(x1 - 1U), y0, 0U); s4_put_px(x1, (UINT8)(y0 + 1U), 0U);
	s4_put_px(x0, y1, 0U); s4_put_px((UINT8)(x0 + 1U), y1, 0U); s4_put_px(x0, (UINT8)(y1 - 1U), 0U);
	s4_put_px(x1, y1, br_out); s4_put_px((UINT8)(x1 - 1U), y1, br_out); s4_put_px(x1, (UINT8)(y1 - 1U), br_out);

	s4_fill_rect((UINT8)(x0 + 2U), (UINT8)(y0 + 1U), (UINT8)(x1 - 2U), (UINT8)(y1 - 1U), fill_col);
	s4_fill_rect((UINT8)(x0 + 1U), (UINT8)(y0 + 2U), (UINT8)(x1 - 1U), (UINT8)(y1 - 2U), fill_col);

	s4_fill_rect((UINT8)(x0 + 2U), y0, (UINT8)(x1 - 2U), y0, border_col);
	s4_fill_rect((UINT8)(x0 + 2U), y1, (UINT8)(x1 - 2U), y1, border_col);
	s4_fill_rect(x0, (UINT8)(y0 + 2U), x0, (UINT8)(y1 - 2U), border_col);
	s4_fill_rect(x1, (UINT8)(y0 + 2U), x1, (UINT8)(y1 - 2U), border_col);
	s4_put_px((UINT8)(x0 + 1U), (UINT8)(y0 + 1U), border_col);
	s4_put_px((UINT8)(x1 - 1U), (UINT8)(y0 + 1U), border_col);
	s4_put_px((UINT8)(x0 + 1U), (UINT8)(y1 - 1U), border_col);
	s4_put_px((UINT8)(x1 - 1U), (UINT8)(y1 - 1U), border_col);

	if (shadow_col != 0xFFU)
	{
		s4_fill_rect((UINT8)(x0 + 3U), (UINT8)(y1 + 1U), x1, (UINT8)(y1 + 1U), shadow_col);
		s4_fill_rect((UINT8)(x0 + 4U), (UINT8)(y1 + 2U), (UINT8)(x1 - 1U), (UINT8)(y1 + 2U), shadow_col);
		s4_fill_rect((UINT8)(x1 + 1U), (UINT8)(y0 + 3U), (UINT8)(x1 + 1U), y1, shadow_col);
		s4_fill_rect((UINT8)(x1 + 2U), (UINT8)(y0 + 4U), (UINT8)(x1 + 2U), (UINT8)(y1 - 1U), shadow_col);
		s4_put_px((UINT8)(x1 + 1U), (UINT8)(y1 + 1U), shadow_col);
		s4_put_px(x1, (UINT8)(y1 + 2U), shadow_col);
		s4_put_px((UINT8)(x1 + 2U), y1, shadow_col);
	}
}

/* Bank 41: 黑白机底栏纯文字按键 (A / B / SE / ST / <>，仅 !cgb_mode 调用) */
void s6_dmg_keycaps_b41(const UINT8 *k_in) __banked
{
	static const UINT8 base_xs[3] = { 0U, 40U, 80U };
	UINT8 lb[3];
	UINT8 s, kid, bx, tx, oam_s;

	for (s = 0U; s < 3U; s++)
	{
		kid   = k_in[s];
		bx    = base_xs[s];
		oam_s = (UINT8)(25U + (s << 1));
		shadow_OAM[oam_s].y = 0U;
		shadow_OAM[(UINT8)(oam_s + 1U)].y = 0U;
		s4_fill_rect(bx, 132U, (UINT8)(bx + 15U), 141U, 0U);
		if (kid < 5U)
		{
			if (kid == 0U)      { lb[0] = 'A'; lb[1] = 0U; }
			else if (kid == 1U) { lb[0] = 'B'; lb[1] = 0U; }
			else if (kid == 2U) { lb[0] = 'S'; lb[1] = 'E'; lb[2] = 0U; }
			else if (kid == 3U) { lb[0] = 'S'; lb[1] = 'T'; lb[2] = 0U; }
			else                { lb[0] = '<'; lb[1] = '>'; lb[2] = 0U; }
			tx = (kid < 2U) ? (UINT8)(bx + 7U) : (UINT8)(bx + 2U);
			s4_text10(tx, 132U, lb, 3U, (UINT8)(bx + 16U));
		}
	}
}
