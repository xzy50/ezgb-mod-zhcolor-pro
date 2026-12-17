/* ============================================================================
   rommenu.c  -  EZ-Flash Junior v6.1 10px 1-Frame Game Options Popup (Bank 4)
   - Uses s6_real_idx() so START menu & media launch work seamlessly inside
     independent filtered search results!
   - Single-slot VBlank update (s4_card_blit_slot) on Fav / FastLaunch toggle
     and zero button-release stall on exit!
   ========================================================================== */

#include <gb/gb.h>
#include <gb/drawing.h>
#include <string.h>

#include "ezgb_hw.h"
#include "main.h"
#include "ff.h"
#include "UI.h"
#include "Bank_fun.h"
#include "ezcfg.h"
#include "rommenu.h"
#ifdef LANG_ZH
extern UINT8 s4_page_buf[1808];
#endif
#include "savemgr.h"
#include "plays.h"
#include "textview.h"
#include "list12.h"
#include "font12.h"

#ifdef LANG_ZH
#include "ui_zh.h"
#include "s4_assets.h"
#include "s4_pages.h"
#include "zh_str.h"
#include "fav.h"
#include "cheat_zh.h"
#include "wavplay.h"
#include "vgmplay.h"
#include "midplay.h"
#include "theme_wp.h"
/* WAV removed in v8.8 Pro; VGM + MID share cross-format playlist loop */
extern UINT8  music_chain_req;
extern UINT16 music_chain_idx;
#endif

#pragma bank 4

extern FM_FILE_FS *pFilename_buffer;
extern TCHAR currentpath[];

#define HOLD_FRAMES	30U
#define NAME_COLS	18U
#ifdef LANG_ZH
#define ITEMS		5U
#else
#define ITEMS		4U
#endif

static UINT8 up(UINT8 c)
{
	if((c >= 'a') && (c <= 'z')) return (UINT8)(c - 0x20U);
	return c;
}

static UINT8 is_gbm_name(const UINT8 *nm)
{
	UINT8 n = (UINT8)strlen((const char *)nm);
	return (UINT8)((n > 4U) && (nm[n - 4U] == '.') && (up(nm[n - 3U]) == 'G') &&
	               (up(nm[n - 2U]) == 'B') && (up(nm[n - 1U]) == 'M'));
}

static UINT8 is_rom(const UINT8 *nm)
{
	UINT8 n = (UINT8)strlen((const char *)nm);

	if((n > 3U) && (nm[n - 3U] == '.') && (up(nm[n - 2U]) == 'G') && (up(nm[n - 1U]) == 'B')) return 1U;
	if((n > 4U) && (nm[n - 4U] == '.') && (up(nm[n - 3U]) == 'G') && (up(nm[n - 2U]) == 'B') &&
	   (up(nm[n - 1U]) == 'C')) return 1U;
	return 0U;
}

static UINT8 path_of(const char *name, char *dst, UINT8 lead)
{
	UINT16 n = (UINT16)strlen(currentpath) + (UINT16)strlen(name) + 1U + lead;

	if(n > FLAUNCH_MAX) return 0U;
	dst[0] = '#';
	strcpy(dst + lead, currentpath);
	if(currentpath[1]) strcat(dst, "/");
	strcat(dst, name);
	return 1U;
}

static UINT8 is_flaunch(const char *name)
{
	char p[FLAUNCH_MAX + 1U];

	if(!path_of(name, p, 0U)) return 0U;
	return strcmp(p, cfg_flaunch + ((cfg_flaunch[0] == '#') ? 1U : 0U)) ? 0U : 1U;
}

#ifdef LANG_ZH
static void rm_sram_save_name(const char *src)
{
	char *dst = (char *)0xBA80U;
	HW_BANK = FAV_sram_bank;
	hw_set_page(A000Address_SRAM);
	strncpy(dst, src, 158U);
	dst[158] = 0;
	HW_BANK = 0U;
	hw_set_page(A000Address_TF);
}

static void rm_sram_load_name(char *dst)
{
	const char *src = (const char *)0xBA80U;
	HW_BANK = FAV_sram_bank;
	hw_set_page(A000Address_SRAM);
	strncpy(dst, src, 158U);
	dst[158] = 0;
	HW_BANK = 0U;
	hw_set_page(A000Address_TF);
}

#define rm_cht_lbl ((char *)(&s4_page_buf[1700]))
static UINT8 rm_top;

static const char *rm_zh_item_label(UINT8 i, const char *name)
{
	if (i == 0U) return ZHS_RM_START;
	if (i == 1U) return cheat_format_menu_entry(name, rm_cht_lbl);
	if (i == 2U) return fav_is_fav_cur(name) ? ZHS_RM_FAV_DEL : ZHS_RM_FAV_ADD;
	if (i == 3U) return ZHS_RM_SAVES;
	return is_flaunch(name) ? ((cfg_flaunch[0] != '#') ? ZHS_RM_FL_ON : ZHS_RM_FL_SET) : ZHS_RM_FL_OFF;
}

static void rm_zh_stage_str10(UINT8 slot, UINT8 x, const char *s, UINT8 x_limit)
{
	UINT8 wb[52], i;
	for (i = 0U; i < 50U && s[i]; i++) wb[i] = (UINT8)s[i];
	wb[i] = 0U;
	s4_wide_text10(slot, x, wb, x_limit);
}

static void rm_zh_redraw_item(UINT8 item_i, const char *name)
{
	if (item_i < rm_top || item_i >= (UINT8)(rm_top + 4U)) return;
	s4_wide_begin(1U);
	rm_zh_stage_str10(0U, 34U, rm_zh_item_label(item_i, name), 141U);
	s4_card_blit_slot(0U, (UINT8)(45U + (UINT8)((item_i - rm_top) << 4)));
}

static void rm_zh_stage_5slots(const char *name)
{
	UINT8 wb[52];
	UINT8 i, cut = 0xFFU, tx;
	UINT16 tw;

	/* Copy clean title & restore SRAM-backed `name` right after cheat_format_menu_entry
	   (which uses s4_page_buf[1408..1711], overlapping `name` at s4_page_buf[1520]!) */
	cheat_format_menu_entry(name, rm_cht_lbl);
	rm_sram_load_name((char *)name);

	for (i = 0U; i < 48U && name[i]; i++)
	{
		if (tags_hide && i >= 2U && name[i - 1U] == ' ' && (name[i] == '(' || name[i] == '['))
		{
			cut = (UINT8)(i - 1U);
			break;
		}
		if (i >= 1U && name[i] == '.') cut = i;
	}
	while (cut != 0xFFU && cut > 1U && name[cut - 1U] == ' ') cut--;
	for (i = 0U; i < 48U && name[i]; i++)
	{
		if (cut != 0xFFU && i >= cut) break;
		wb[i] = (UINT8)name[i];
	}
	wb[i] = 0U;

	s4_wide_begin(5U);
	tw = s4_text10_width(wb);
	tx = (tw < 120U) ? (UINT8)(80U - (UINT8)(tw >> 1)) : 20U;
	s4_wide_text10(0U, tx, wb, 141U);

	for (i = 0U; i < 4U; i++)
	{
		UINT8 idx = (UINT8)(rm_top + i);
		const char *lbl = (idx == 1U) ? rm_cht_lbl : rm_zh_item_label(idx, name);
		rm_zh_stage_str10((UINT8)(1U + i), 34U, lbl, 141U);
	}
}

static void rm_zh_draw_all(UINT8 sel, const char *name)
{
	if (sel < rm_top) rm_top = sel;
	else if (sel >= (UINT8)(rm_top + 4U)) rm_top = (UINT8)(sel - 3U);
	rm_zh_stage_5slots(name);
	s4_sub_commit(4U, 25U, S6_MENU10_CUR_Y(sel - rm_top), 0U, 0U, S4_BAR_MENU, (UINT16)(sel + 1U), ITEMS);
}
#else
static void item_draw(UINT8 i, UINT8 sel, const char *name)
{
	UINT8 s[20];

	memset(s, ' ', 19U);
	s[19] = 0U;
	s[0] = sel ? '>' : ' ';
	if(i == 0U) memcpy(s + 2, "Start", 5U);
	else if(i == 1U) memcpy(s + 2, "Manage saves", 12U);
	else if(i == 2U) memcpy(s + 2, star_query((const UINT8 *)name) ? "Unstar" : "Star  ", 6U);
	else
	{
		memcpy(s + 2, "Fast launch: ", 13U);
		memcpy(s + 15, is_flaunch(name) ? ((cfg_flaunch[0] != '#') ? "YES" : "OFF") : "NO ", 3U);
	}
	color(BLACK, DKGREY, SOLID);
	Draw_Text(s, 18U, 1U, (UINT8)(7U + i * 2U));
}
#endif

UINT8 rom_menu_ex(UINT16 show_offset, UINT16 file_select, UINT8 instant) __banked
{
#ifdef LANG_ZH
	char *p    = (char *)(&s4_page_buf[1232]);
	char *name = (char *)(&s4_page_buf[1520]);
	UINT16 n   = s6_real_idx((UINT16)(show_offset + file_select));
#else
	char name[MAX_filename_len];
	char p[FLAUNCH_MAX + 1U];
	UINT8 s[20];
	UINT8 last;
	UINT16 n = (UINT16)(show_offset + file_select);
#endif
	UINT8 t;
	UINT8 sel = 0U;
	UINT8 keys;

#ifdef LANG_ZH
	{
		extern void s6_resolve_open_name_b(UINT16 entry_idx, char *out_name) __banked;
		s6_resolve_open_name_b(n, p);
		strncpy(name, p, 158U);
		name[158] = 0;
		hw_set_page(A000Address_SRAM);
		HW_BANK = Folder_sram_bank + (UINT8)(n / Num_perBank);
	}
#else
	hw_set_page(A000Address_SRAM);
	HW_BANK = Folder_sram_bank + (UINT8)(n / Num_perBank);
	strncpy(name, (const char *)pFilename_buffer[n % Num_perBank].filename, 158U);
	name[158] = 0;
#endif

	if(!is_rom((const UINT8 *)name))
	{
#ifdef LANG_ZH
		if (is_gbm_name((const UINT8 *)name))
			return instant ? 1U : 0U;
		if (instant && wp_is_ewp_name((const UINT8 *)name))
		{
			UINT8 w;
			strcpy(p, name);
			cfg_wppath_pick(p);
			strcpy(p, ZHS_WP_SET_OK);
			s4_card_toast((const UINT8 *)p, (const UINT8 *)0);
			for (w = 0U; w < 24U; w++) wait_vbl_done();
			hw_set_page(A000Address_SRAM);
			Show_filename(show_offset, file_select);
			return 1U;
		}
		if (wp_view_sd_idx(n))
		{
			hw_set_page(A000Address_SRAM);
			Show_filename(show_offset, file_select);
			return 1U;
		}
		if (vgm_is_vgm_name(name) || mid_is_mid_name(name))
		{
			UINT16 cur_m = n;
			v8_music_wp_prestage_b();
			music_chain_req = vgm_is_vgm_name(name) ? 1U : 2U;
			while (music_chain_req != 0U)
			{
				UINT8 mode_m = music_chain_req;
				music_chain_req = 0U;
				if (mode_m == 1U) vgm_play_file(cur_m);
				else              mid_play_file(cur_m);
				if (music_chain_req != 0U)
					cur_m = music_chain_idx;
			}
			/* v8.0 Zero-Discoloration Exit: do NOT touch BGP5/6/OBP5 while player tiles
			   are still visible! Let s4_page_commit() switch attrs + tiles + BGP5/6/OBP5
			   atomically in 1 single VBlank (0 discolored frames!). */
			s6_wide_cache_inv_b();
			s6_list_cache_inv_b();
			if (cgb_mode)
			{
				s6_load_vram_sprites();
				th_sync_shadow();
				th_invalidate_hw_pals();
			}
			hw_set_page(A000Address_SRAM);
			Show_filename(show_offset, file_select);
			if (cgb_mode)
				s4_apply_palettes();
			/* Drain held B button so long B press never leaks into sdlist folder/search exit! */
			wait_vbl_done();
			while (joypad() & J_B) wait_vbl_done();
			pad_take();
			return 1U;
		}
#endif
		if(!text_view(name)) return instant ? 1U : 0U;
		color(BLACK, WHITE, SOLID);
#ifndef LANG_ZH
		DrawGB(3);
#endif
		hw_set_page(A000Address_SRAM);
		Show_filename(show_offset, file_select);
		return 1U;
	}

	if(!instant)
	{
#ifdef LANG_ZH
		(void)t;
		return 0U;
#else
		for(t = 0U; t < HOLD_FRAMES; t++)
		{
			wait_vbl_done();
			if(!(joypad() & J_A)) return 0U;
		}
#endif
	}

#ifdef LANG_ZH
	rm_sram_save_name(name);
	rm_top = 0U;
#endif

redraw:
#ifdef LANG_ZH
	rm_sram_load_name(name);
	rm_zh_draw_all(sel, name);
	pad_take();
#else
	color(BLACK, DKGREY, SOLID);
	box(0, 16, 159, ui_font ? 139 : 135, M_FILL);
	memcpy(s, "Options", 8U);
	Draw_Text(s, 7U, 1U, 3U);
	mq_start((const UINT8 *)name, 1U, 5U, NAME_COLS, WHITE, BLACK);
	for(t = 0U; t < ITEMS; t++) item_draw(t, (t == sel) ? 1U : 0U, name);
	memcpy(s, "[B]back      [A]ok", 19U);
	Draw_Text(s, 18U, 1U, 15U);
	popup_rules(15U, ui_font ? 139U : 135U, 84U);
	last = joypad();
#endif

	while(1)
	{
		wait_vbl_done();
#ifdef LANG_ZH
		keys = pad_menu();
		if (!keys) continue;
#else
		mq_step();
		keys = joypad();
		if(keys == last) continue;
		last = keys;
#endif
		if(keys & (J_B | J_START)) break;
		if(keys & (J_UP | J_DOWN))
		{
#ifndef LANG_ZH
			item_draw(sel, 0U, name);
#endif
			if(keys & J_UP) sel = sel ? (UINT8)(sel - 1U) : (UINT8)(ITEMS - 1U);
			else sel = ((UINT8)(sel + 1U) < ITEMS) ? (UINT8)(sel + 1U) : 0U;
#ifdef LANG_ZH
			{
				UINT8 old_top = rm_top;
				if (sel < rm_top) rm_top = sel;
				else if (sel >= (UINT8)(rm_top + 4U)) rm_top = (UINT8)(sel - 3U);
				if (rm_top != old_top)
				{
					rm_sram_load_name(name);
					rm_zh_stage_5slots(name);
					s4_card_blit_rows4_bar(S6_MENU10_CUR_Y(sel - rm_top), S4_BAR_MENU, (UINT16)(sel + 1U), ITEMS);
				}
				else
				{
					s6_blast_cheat_frame_b((const UINT8 *)0, (const UINT8 *)0, 0U,
					                       25U, S6_MENU10_CUR_Y(sel - rm_top),
					                       S4_BAR_MENU, (UINT16)(sel + 1U), ITEMS);
				}
			}
#else
			item_draw(sel, 1U, name);
#endif
		}
		else if(keys & J_A)
		{
			if(sel == 0U)
			{
#ifdef LANG_ZH
				hw_set_page(A000Address_SRAM);
				HW_BANK = Folder_sram_bank + (UINT8)(n / Num_perBank);
				return instant ? 3U : 0U;
#else
				while(joypad()) wait_vbl_done();
				color(BLACK, WHITE, SOLID);
				DrawGB(3);
				hw_set_page(A000Address_SRAM);
				Show_filename(show_offset, file_select);
				HW_BANK = Folder_sram_bank + (UINT8)(n / Num_perBank);
				return instant ? 3U : 0U;
#endif
			}
#ifdef LANG_ZH
			rm_sram_load_name(name);
			if(sel == 1U)
			{
				cheat_menu_open(name);
				rm_sram_load_name(name);
				rm_zh_stage_5slots(name);
				s4_sub_commit(4U, 25U, S6_MENU10_CUR_Y(sel - rm_top), 0U, 0U, S4_BAR_MENU, (UINT16)(sel + 1U), ITEMS);
				rm_sram_load_name(name);
				pad_take();
				continue;
			}
			if(sel == 2U)
			{
				fav_toggle_cur(name);
				rm_sram_load_name(name);
				rm_zh_redraw_item(2U, name);
				continue;
			}
			if(sel == 3U)
			{
				save_manager(name);
				rm_sram_load_name(name);
				rm_zh_stage_5slots(name);
				s4_card_blit_rows4_bar(S6_MENU10_CUR_Y(sel - rm_top), S4_BAR_MENU, (UINT16)(sel + 1U), ITEMS);
				pad_take();
				continue;
			}
#else
			if(sel == 2U)
			{
				star_toggle((const UINT8 *)name);
				follow_set((const UINT8 *)name);
				while(joypad()) wait_vbl_done();
				color(BLACK, WHITE, SOLID);
				return 2U;
			}
			if(sel == 1U)
			{
				save_manager(name);
				color(BLACK, WHITE, SOLID);
				DrawGB(3);
				hw_set_page(A000Address_SRAM);
				Show_filename(show_offset, file_select);
				goto redraw;
			}
#endif
			if(is_flaunch(name))
			{
				cfg_flaunch[0] = '#';
				cfg_flaunch[1] = 0;
			}
			else
			{
				if(!path_of(name, p, (cfg_flaunch[0] == '#') ? 1U : 0U)) continue;
				strcpy(cfg_flaunch, p);
			}
			cfg_changed(CFG_OTHER);
			cfg_flush();
#ifdef LANG_ZH
			rm_sram_load_name(name);
			rm_zh_redraw_item(4U, name);
#else
			item_draw(3U, 1U, name);
#endif
		}
	}
#ifndef LANG_ZH
	while(joypad() & (J_B | J_START)) wait_vbl_done();
	color(BLACK, WHITE, SOLID);
	DrawGB(3);
#endif
	hw_set_page(A000Address_SRAM);
	Show_filename(show_offset, file_select);
	return 1U;
}

UINT8 rom_menu(UINT16 show_offset, UINT16 file_select) __banked
{
	return rom_menu_ex(show_offset, file_select, 0U);
}
