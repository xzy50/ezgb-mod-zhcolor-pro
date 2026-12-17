/* ============================================================================
   sdlist.c  -  EZ-Flash Junior v6.1 Main 4-Tab Browser + Search Filter View
   ========================================================================== */

#include <gb/gb.h>
#include "ezgb_hw.h"
#include <gb/drawing.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <gbdk/console.h>

#include "main.h"
#include "ff.h"
#include "UI.h"

#include "SD_operate.h"
#include "GBcard_OP.h"
#include "Bank_fun.h"

#include "RTC.h"
#include "ezcfg.h"
#include "list12.h"
UINT8 list8_scroll(UINT16 old_offset, UINT16 show_offset, UINT16 file_select) __banked;
#include "rommenu.h"
#include "savemgr.h"

#ifdef LANG_ZH
#include <gb/cgb.h>
#include "ui_zh.h"
#include "zh_bg.h"
#include "zh_str.h"
#include "s4_pages.h"
#include "fav.h"
#include "search_zh.h"
#include "cheat_zh.h"
#include "theme_wp.h"
extern void browser_nav_reset_root(void) __banked;
extern void browser_nav_restore_cdir(UINT32 cdir) __banked;
extern void browser_nav_enter(UINT32 sclust) __banked;
extern void browser_nav_up(void) __banked;
extern UINT8 browser_open_cur_dir(UINT8 *stage_out) __banked;
extern void browser_cache_inv(UINT8 mask) __banked;
extern UINT8 browser_cache_restore(UINT8 slot) __banked;
#define SD_CUR_TOT VIEW_TOTAL
#else
#define SD_CUR_TOT game_folder_total
#endif

#include "modbank.h"

extern UINT8 SD_buffer[0x200];
extern FM_FILE_FS *pFilename_buffer;
extern UINT16 game_folder_total;
extern UINT8 readdir_fail;
extern UINT8 readdir_stage;
extern UINT16 ROMBankCount_real;
extern TCHAR currentpath[MAX_path_len];
extern TCHAR currentpath_temp[MAX_path_len];
extern TCHAR lfname_temp[MAX_path_len];
extern enum CartridgeTypes m_Type;
extern BOOL m_bBattery;
extern BOOL m_bRTCPresent;
extern UINT8 m_iROMSize;
extern UINT8 m_iRAMSize;
extern UINT8 Header_Checksum;
extern UINT8 Read_file_end;
extern UINT8 is_lasttime;
extern FATFS EZcardFs;
extern FILINFO fileinfo;
extern DIR dir;
extern FIL gfil;
extern BYTE g_y;
extern BYTE g_x;

#ifdef LANG_ZH
static UINT32 s6_tab_cdir[2];
static UINT16 s6_file_off, s6_media_off, s6_pre_srch_off;
static BYTE   s6_file_sel, s6_media_sel, s6_pre_srch_sel;
static UINT8  s6_restore_pos;

#define s6_save_tab_path(m, s) s6_save_tab_path_b((m), (s))
#define s6_load_tab_path(m, d) s6_load_tab_path_b((m), (d))
#endif
static char s_none[1] = "";
static char s_root[2] = "/";
static char s_saver[7] = "/SAVER";

#define KEY_DIR_DIV  2
#define KEY_HOLD_DELAY  19U

static
int mem_cmp (const void* dst, const void* src, BYTE cnt) {
	const BYTE *d = (const BYTE *)dst, *s = (const BYTE *)src;
	int r = 0;

	while (cnt-- && (r = *d++ - *s++) == 0) ;
	return r;
}
static
void mem_set (void* dst, int val, BYTE cnt) {
	BYTE *d = (BYTE*)dst;

	while (cnt--)
		*d++ = (BYTE)val;
}

void Show_SD_list(void) __banked
{
	FRESULT res;
	BYTE file_select;
	UINT16 show_offset;
	BYTE updata;
	BYTE keysrepeat;
	BYTE keydiv = 0;
	UINT8 keyhold = 0;
	UINT8 keynext = 0;
	UINT8 keystage = 0;
	UINT8 navstep = 1;
	UINT8 key_t = 0;
	UINT8 keymark = 0;
	UINT8 to_set = 0;
	UINT8 count_play = 0U;
#ifdef LANG_ZH
	UINT8 is_gbm_cart = 0U;
#endif
	UINT16 scroll_from = 0;
	UINT8 save_flag;

	UINT8 save_size;
	UINT8 namelen;
	UINT16 count;

	UINT8 page_num;
	UINT8 try_level;
	UINT8 err_stage;
	UINT16 plen;
	TCHAR *pext;
	UINT8  rn, rsel, rdiv, rkey;
#ifdef LANG_ZH
	UINT8  rtop;
	UINT8  set_row = 0U;
	UINT8  launch_origin = 0U;
	UINT8  raw_pad;
	UINT16 real_entry_idx;
	UINT16 idle_frames = 0U;
	UINT16 idle_lim;
	UINT8  idle_sys_t = 0U;
#endif
	UINT16 rshift;
	TCHAR *rext;
	INT16  rpathlen;

	UINT8 BANK_index;
	UINT8 BANK_num;

	UINT32 shift;
	pFilename_buffer = (FM_FILE_FS*)0xa000;

	for (try_level = 0U; try_level < 3U; try_level++)
	{
		hw_set_page(A000Address_TF);
		res = f_mount(&EZcardFs, s_none, 1);
		if (res == FR_OK) break;
		hw_sd_control(0);
		delay(25);
	}
	if( res != FR_OK)
	{
#ifdef LANG_ZH
		UINT8 emsg[20];
		if (!(LCDC_REG & 0x80U)) { th_apply_all_pals_b(); LCDC_REG |= 0x80U; }
		strcpy((char *)emsg, ZHS_SD_INIT_ERR);
		s4_card_toast(emsg, (const UINT8 *)0);
		while(1) wait_vbl_done();
#else
		Draw_Text(UI_ERR_SD_INIT, UI_LEN(UI_ERR_SD_INIT), 0, g_y);
		while(1);
#endif
	}
#ifndef LANG_ZH
	else
	{
		Draw_Text(UI_OK_SD_INIT, UI_LEN(UI_OK_SD_INIT), 0, g_y);
	}
#endif
	cfg_boot();

	//check save info
	{
		UINT8 is_autosave;

		HW_BANK = SAVE_info_sram_bank;
		hw_set_page(A000Address_SRAM);
		save_flag = *((volatile UINT8 *)(FlashBase_SRAM+0));

		if(save_flag == 0xAAu){

				is_autosave = *((volatile UINT8 *)(FlashBase_SRAM+0x200));
				is_lasttime = *((volatile UINT8 *)(FlashBase_SRAM+0x202));

				save_size = *((volatile UINT8 *)(FlashBase_SRAM+1));
				*((volatile UINT8 *)(FlashBase_SRAM+0)) = 0;

				namelen =  *((volatile UINT8 *)(FlashBase_SRAM+0xF));
				if(namelen > MAX_path_len-1) namelen = MAX_path_len-1;

				for(count=0;count<namelen;count++)
				{
					currentpath_temp[count] = *((volatile UINT8 *)(FlashBase_SRAM+0x10+count));
				}

				currentpath_temp[namelen] =0;

				hw_set_page(A000Address_TF);
				if(save_size >= 1U && save_size <= 16U && save_stamp_ok())
				{
#ifndef LANG_ZH
					res = f_mkdir_bank(s_saver);
#endif
					save_daily(currentpath_temp, (UINT8)save_size);
					Show_SAVE_info(save_size,is_autosave);
					cfg_backup();
				}
		}
		HW_BANK = 0;
		hw_set_page(A000Address_TF);
	}

	currentpath[0] = '/';
	currentpath[1] = 0;
#ifdef LANG_ZH
	s6_scan_media = 0U;
	s6_tab_cdir[0] = 0UL;
	s6_tab_cdir[1] = 0UL;
	s6_save_tab_path(1U, s_root);
	s6_file_off = 0U; s6_media_off = 0U; s6_pre_srch_off = 0U;
	s6_file_sel = 0;  s6_media_sel = 0;  s6_pre_srch_sel = 0;
	s6_restore_pos = 0U;
	fav_load();
	browser_nav_reset_root();
#endif

	Recently_Commit();
#ifdef LANG_ZH
	cheat_boot_sync();
#endif

	if(cfg_fastlaunch())
	{
#ifdef LANG_ZH
		s4_draw_shell(0U, S4_BAR_SD, 1U, 1U);
		Show_loading();
		launch_origin = 0U;
		count_play = 0U;
		is_gbm_cart = 0U;
		goto BOOT;
#else
		Show_loading();
		Save_filename();
		count_play = 0U;
		goto BOOT;
#endif
	}
#ifdef LANG_ZH
	v8_init_homedir_path_b();
	if (cfg_tab_ord[0] != 0U)
	{
		set_row = 0U;
		if (cfg_tab_ord[0] == 1U) goto enter_zh_media_hub;
		if (cfg_tab_ord[0] == 2U) goto enter_zh_fav;
		if (cfg_tab_ord[0] == 3U) goto enter_zh_set;
	}
#endif


refind_file:
	pad_take();
	ui_font = ui_font_cfg;
	g_y = 0;
	g_x = 0;
	page_num = 0;
	Read_file_end = 0;
#ifndef LANG_ZH
	Show_reading();
#endif

	for(try_level = 0U; try_level < 3U; try_level++)
	{
#ifdef LANG_ZH
		res = (FRESULT)browser_open_cur_dir(&err_stage);
#else
		hw_set_page(A000Address_TF);
		res = f_chdir(currentpath);
		err_stage = 1U;
		if(res == FR_OK)
		{
			res = f_opendir(&dir, currentpath);
			err_stage = 2U;
		}
#endif
		if(res == FR_OK) break;

		Show_error_info((UINT8)res, err_stage, (const char *)currentpath);
		if(currentpath[0] == '/' && currentpath[1] == 0)
			break;

		if(try_level == 0U)
		{
			plen = (UINT16)strlen(currentpath);
			while(plen > 1U && currentpath[plen - 1U] != '/') plen--;
			if(plen > 1U) currentpath[plen - 1U] = 0;
			else { currentpath[0] = '/'; currentpath[1] = 0; }
		}
		else
		{
			currentpath[0] = '/';
			currentpath[1] = 0;
		}
	}

	game_folder_total = 0;
	lfname_temp[0] = 0;
	memset(&fileinfo,00,sizeof(fileinfo));
	fileinfo.lfname = lfname_temp;
	fileinfo.lfsize  =MAX_filename_len;

	Read_all_DIR();

	if(readdir_fail)
		Show_error_info(readdir_fail, readdir_stage, (const char *)currentpath);

restore_pos_and_list:
	file_select = 0;
	show_offset = 0;
#ifdef LANG_ZH
	if (s6_restore_pos)
	{
		UINT16 want_off = s6_scan_media ? s6_media_off : s6_file_off;
		BYTE   want_sel = s6_scan_media ? s6_media_sel : s6_file_sel;
		s6_restore_pos = 0U;
		if (game_folder_total > 0U)
		{
			if ((UINT16)(want_off + want_sel) >= game_folder_total)
			{
				want_off = 0U;
				want_sel = 0;
			}
			if (want_sel >= LIST_ROWS)
			{
				want_off = (UINT16)(want_off + (want_sel - (LIST_ROWS - 1U)));
				want_sel = (BYTE)(LIST_ROWS - 1U);
			}
			if (game_folder_total > LIST_ROWS && (UINT16)(want_off + LIST_ROWS) > game_folder_total)
			{
				UINT16 cur_abs = (UINT16)(want_off + want_sel);
				want_off = (UINT16)(game_folder_total - LIST_ROWS);
				want_sel = (BYTE)(cur_abs - want_off);
			}
			show_offset = want_off;
			file_select = want_sel;
		}
	}
#endif
relisted:
	updata = 1;
	shift = 0;

#ifdef LANG_ZH
	zh_box_forget();
#else
	DrawGB(0);
	DrawGB(3);
#endif

re_showfile:
	pad_take();
	while(1)
	{
		shift++;
		if(updata)
		{
			shift = 0;
#ifndef LANG_ZH
			if(updata==4){
				hw_set_page(A000Address_SRAM);
				if(ui_font) list12_scroll(scroll_from, show_offset, file_select);
				else if(!list8_scroll(scroll_from, show_offset, file_select)) Show_filename(show_offset,file_select);
			}
			else
#else
			if(updata==4 || updata==5){
				hw_set_page(A000Address_SRAM);
				list_zh_show_interruptible(show_offset, file_select, 1U);
				updata = 0;
				goto poll_input_now; /* Skip redundant post-commit wait_vbl_done() for >=8 pages/sec! */
			}
			else
#endif
			if(updata==1){
				hw_set_page(A000Address_SRAM);
				Show_filename(show_offset,file_select);
			}
			else if((updata>1) && (updata<4)){
				hw_set_page(A000Address_SRAM);
				Refresh_filename(show_offset,file_select,updata);
			}
		}
		if(keymark)
		{
			keymark = 0;
			key_t = (UINT8)sys_time;
		}
#ifdef LANG_ZH
		if(SD_CUR_TOT && shift >= 32UL){
			Filename_loop(shift,show_offset,file_select);
		}
#else
		if(SD_CUR_TOT){
			Filename_loop(shift,show_offset,file_select);
		}
#endif

		updata=0;
		wait_vbl_done();

#ifdef LANG_ZH
poll_input_now:
		raw_pad    = joypad();
		keysrepeat = pad_menu();
		navstep    = 1U;
		if (raw_pad || keysrepeat)
		{
			idle_frames = 0U;
			idle_sys_t  = (UINT8)sys_time;
		}
		else if (!pick_rom)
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
					hw_set_page(A000Address_SRAM);
					Show_filename(show_offset, file_select);
					pad_take();
					idle_sys_t = (UINT8)sys_time;
					shift = 0;
					continue;
				}
			}
		}
#else
		keysrepeat = (UINT8)((joypad() & 0x0FU) | (pad_take() & 0xF0U));
		if(++keydiv >= KEY_DIR_DIV)
		{
			keydiv = 0;
		}
		else
		{
			keysrepeat &= (UINT8)~(J_LEFT | J_RIGHT);
		}

		navstep = 1U;
		if(keysrepeat & (J_UP | J_DOWN))
		{
			if(!keyhold)
			{
				keyhold = 1U;
				keystage = 0U;
				keynext = 18U;
				keymark = 1U;
			}
			else if((UINT8)((UINT8)sys_time - key_t) >= keynext)
			{
				keynext = (keystage < 6U) ? (UINT8)(6U - (keystage >> 1)) : 3U;
				if(keystage < 6U) keystage++;
				navstep = (UINT8)((keystage >> 1) + 1U);
				key_t = (UINT8)sys_time;
			}
			else keysrepeat &= (UINT8)~(J_UP | J_DOWN);
		}
		else
		{
			keyhold = 0;
		}
#endif

		if(pick_rom || to_set)
		{
			keysrepeat &= (UINT8)~J_START;
			if(to_set || (keysrepeat & J_SELECT) || ((keysrepeat & J_B) &&
#ifdef LANG_ZH
			   !s6_srch_active && ((pick_rom == 2U) ? v8_at_media_cat_root_b() : (currentpath[1] == 0))
#else
			   (currentpath[1] == 0)
#endif
			   ))
			{
				UINT8 was_pick = pick_rom;
				pick_rom = 0;
				to_set = 0;
#ifdef LANG_ZH
				if (was_pick == 2U)
				{
					browser_cache_inv(3U);
					s6_load_tab_path(0U, currentpath);
					browser_nav_reset_root();
				}
				s6_srch_reset();
				set_row = (was_pick == 2U) ? 0x83U : 10U;
				goto enter_zh_set;
#else
				page_num = 0;
				keysrepeat = J_SELECT;
#endif
			}
		}

		if(keysrepeat & J_LEFT){
	    if ( show_offset )
	    {
	      if ( show_offset > (LIST_ROWS - 1))
	        show_offset -= LIST_ROWS;
	      else
	        show_offset = 0;

#ifdef LANG_ZH
	      updata=5;
#else
	      updata=1;
#endif
	    }
	    else{
	    	if(file_select){
	    		file_select=0;
#ifdef LANG_ZH
	    		s4_set_cursor(0U);
	    		s4_update_bottom_count(1U, SD_CUR_TOT);
#else
	    		updata=1;
#endif
	   	 	}
	    }
    }
		else if(keysrepeat &  J_RIGHT){
      if ( show_offset + LIST_ROWS < SD_CUR_TOT )
      {
        if ( show_offset + (LIST_ROWS * 2) <= SD_CUR_TOT )
          show_offset += LIST_ROWS;
        else
          show_offset = SD_CUR_TOT - LIST_ROWS;

#ifdef LANG_ZH
				updata=5;
#else
				updata=1;
#endif
      }
			else if(SD_CUR_TOT && ((UINT16)(show_offset + file_select + 1) < SD_CUR_TOT))
			{
				file_select = (BYTE)(SD_CUR_TOT - show_offset - 1);
#ifdef LANG_ZH
				s4_set_cursor((UINT8)file_select);
				s4_update_bottom_count(SD_CUR_TOT, SD_CUR_TOT);
#else
				updata=1;
#endif
			}
		}
		else if(keysrepeat &  J_UP){
			if (file_select) {
				file_select--;
				updata=3;
			}
			else if (show_offset) {
				scroll_from = show_offset;
				show_offset = (show_offset > navstep) ? (UINT16)(show_offset - navstep) : 0;
				updata=4;
			}
			else if (SD_CUR_TOT > 1) {
				if (SD_CUR_TOT > LIST_ROWS) {
					show_offset = SD_CUR_TOT - LIST_ROWS;
					file_select = LIST_ROWS - 1;
					updata=4;
				}
				else {
					file_select = (BYTE)(SD_CUR_TOT - 1);
#ifdef LANG_ZH
					s4_set_cursor((UINT8)file_select);
					s4_update_bottom_count(SD_CUR_TOT, SD_CUR_TOT);
#else
					updata=1;
#endif
				}
			}
    }
		else if(keysrepeat &  J_DOWN){
			if (file_select < (LIST_ROWS - 1))
			{
				if ((UINT16)(show_offset + file_select + 1) < SD_CUR_TOT)
				{
					file_select++;
					updata=2;
				}
			}
			else if ((UINT16)(show_offset + LIST_ROWS) < SD_CUR_TOT)
			{
				scroll_from = show_offset;
				show_offset += navstep;
				if((UINT16)(show_offset + LIST_ROWS) > SD_CUR_TOT)
					show_offset = SD_CUR_TOT - LIST_ROWS;
				updata=4;
			}
			if (!updata && (SD_CUR_TOT > 1) &&
			    ((UINT16)(show_offset + file_select + 1) >= SD_CUR_TOT))
			{
				show_offset = 0;
				file_select = 0;
				updata=4;
			}
    }
#ifdef LANG_ZH
		else if(keysrepeat & J_SELECT){
			UINT8 next_lt;
			if (!s6_scan_media)
			{
				s6_tab_cdir[0] = EZcardFs.cdir;
				s6_save_tab_path(0U, currentpath);
				s6_file_off = s6_srch_active ? s6_pre_srch_off : show_offset;
				s6_file_sel = s6_srch_active ? s6_pre_srch_sel : file_select;
				s6_srch_reset();
				next_lt = cfg_tab_ord[(UINT8)((cfg_tab_vis[0] + 1U) & 3U)];
			}
			else
			{
				s6_scan_media = 0U;
				s6_srch_reset();
				next_lt = cfg_tab_ord[(UINT8)((cfg_tab_vis[1] + 1U) & 3U)];
			}

		dispatch_zh_tab:
			if (next_lt == 0U) goto return_to_zh_file;
			if (next_lt == 1U) goto enter_zh_media_hub;
			if (next_lt == 2U) goto enter_zh_fav;
			set_row = 0U;
			goto enter_zh_set;

		enter_zh_media_hub:
			{
				UINT8 mact;
				s6_scan_media = 0U;
				s6_srch_reset();
				mact = v8_media_hub_loop_b();
				if (mact == 1U)
				{
					s6_restore_pos = 0U;
					goto refind_file;
				}
				if (mact == 2U)
				{
					game_folder_total = 0U;
					readdir_fail = 0U;
					s6_restore_pos = 0U;
					s6_srch_reset();
					goto restore_pos_and_list;
				}
				next_lt = cfg_tab_ord[(UINT8)((cfg_tab_vis[1] + 1U) & 3U)];
				goto dispatch_zh_tab;
			}

		enter_zh_fav:
			{
				UINT8 fav_res;
				s6_scan_media = 0U;
				s6_srch_reset();
				fav_res = fav_tab_loop();
				if (fav_res == FAV_ACT_LAUNCH)
				{
					Show_loading();
					launch_origin = 1U;
					count_play = 1U;
					is_gbm_cart = 0U;
					goto BOOT;
				}
				if (fav_res == FAV_ACT_RECENT)
				{
					page_num = 2U;
					goto enter_zh_recent;
				}
				next_lt = cfg_tab_ord[(UINT8)((cfg_tab_vis[2] + 1U) & 3U)];
				goto dispatch_zh_tab;
			}

		enter_zh_set:
			{
				UINT8 sr = s4_settings_tab(set_row);
				if (sr == 3U)
				{
					page_num = 3U;
				enter_zh_recent:
					rn = Recently_Load();
					rsel = 0;
					rtop = 0;
					rshift = 0;
					list_zh_recent_tab(page_num, rn, rsel);
					pad_take();

					while (1)
					{
						UINT8 rvis = LIST_ROWS;
						wait_vbl_done();
						rkey = pad_menu();
						if (!rkey)
						{
							if (rn)
							{
								rshift++;
								if (rshift >= 32U)
									list_zh_recent_loop(rshift, rtop, rsel, rn);
							}
							continue;
						}

						if (rkey & J_B)
						{
							if (page_num == 2U) goto enter_zh_fav;
							set_row = 3U;
							goto enter_zh_set;
						}
						if (rkey & J_SELECT)
						{
							if (page_num == 2U)
							{
								next_lt = cfg_tab_ord[(UINT8)((cfg_tab_vis[2] + 1U) & 3U)];
								goto dispatch_zh_tab;
							}
							set_row = 3U;
							goto enter_zh_set;
						}
						if (!rn) continue;

						if (rkey & J_UP)
						{
							UINT8 oldsel = rsel;
							rsel = rsel ? (UINT8)(rsel - 1U) : (UINT8)(rn - 1U);
							rshift = 0;
							if (rsel < rtop)
							{
								rtop = rsel;
								list_zh_recent_window_tab(page_num, rn, rtop, rsel);
							}
							else if ((UINT8)(rsel - rtop) >= rvis)
							{
								rtop = (UINT8)(rn - rvis);
								list_zh_recent_window_tab(page_num, rn, rtop, rsel);
							}
							else
							{
								list_zh_recent_refresh(rtop, oldsel, rsel, rn);
							}
						}
						else if (rkey & J_DOWN)
						{
							UINT8 oldsel = rsel;
							rsel = ((UINT8)(rsel + 1U) < rn) ? (UINT8)(rsel + 1U) : 0U;
							rshift = 0;
							if (rsel < rtop)
							{
								rtop = 0U;
								list_zh_recent_window_tab(page_num, rn, rtop, rsel);
							}
							else if ((UINT8)(rsel - rtop) >= rvis)
							{
								rtop = (UINT8)(rsel - (rvis - 1U));
								list_zh_recent_window_tab(page_num, rn, rtop, rsel);
							}
							else
							{
								list_zh_recent_refresh(rtop, oldsel, rsel, rn);
							}
						}
						else if (rkey & (J_LEFT | J_RIGHT))
						{
							UINT8 oldsel = rsel, oldtop = rtop;
							rshift = 0;
							if (rkey & J_LEFT)
							{
								if (rtop > 0U) { rtop = (rtop > rvis) ? (UINT8)(rtop - rvis) : 0U; rsel = rtop; }
								else rsel = 0U;
							}
							else
							{
								if ((UINT8)(rtop + rvis) < rn)
								{
									rtop = ((UINT8)(rtop + (UINT8)(rvis << 1)) <= rn) ? (UINT8)(rtop + rvis) : (UINT8)(rn - rvis);
									rsel = rtop;
								}
								else rsel = (UINT8)(rn - 1U);
							}
							if (rtop != oldtop)
								list_zh_recent_window_tab(page_num, rn, rtop, rsel);
							else if (rsel != oldsel)
								list_zh_recent_refresh(rtop, oldsel, rsel, rn);
						}
						else if (rkey & J_START)
						{
							HW_BANK = RECENT_sram_bank;
							hw_set_page(A000Address_SRAM);
							strncpy(lfname_temp, (char*)pFilename_buffer[rsel].filename, MAX_path_len - 1);
							lfname_temp[MAX_path_len - 1] = 0;
							rext = my_strrchr(lfname_temp, '/');
							if (rext != NULL)
							{
								UINT8 ract = fav_rom_menu_fullpath(lfname_temp, 0U);
								if (ract == 2U)
								{
									rext = my_strrchr(lfname_temp, '/');
									if (rext == NULL) continue;
									rpathlen = (INT16)(rext - lfname_temp);
									if (rpathlen < 0 || rpathlen >= MAX_path_len) continue;
									memcpy(currentpath, lfname_temp, (UINT16)rpathlen);
									currentpath[rpathlen] = 0;
									if (rpathlen == 0) { currentpath[0] = '/'; currentpath[1] = 0; }
									memmove(lfname_temp, rext + 1, strlen(rext + 1) + 1);
									if (!s6_chdir_healed(currentpath))
									{
										Show_Error_file();
										while (!(joypad() & J_B)) wait_vbl_done();
										while (joypad() & J_B) wait_vbl_done();
										s6_load_tab_path(s6_scan_media, currentpath);
									}
									else
									{
										Show_loading();
										launch_origin = 2U;
										count_play = 0U;
										is_gbm_cart = 0U;
										goto BOOT;
									}
								}
								rn = Recently_Load();
								if (rsel >= rn && rn > 0U) rsel = (UINT8)(rn - 1U);
								if (rtop > rsel) rtop = rsel;
								if (rtop) list_zh_recent_window_tab(page_num, rn, rtop, rsel);
								else      list_zh_recent_tab(page_num, rn, rsel);
								pad_take();
							}
						}
						else if (rkey & J_A)
						{
							HW_BANK = RECENT_sram_bank;
							hw_set_page(A000Address_SRAM);
							strncpy(lfname_temp, (char*)pFilename_buffer[rsel].filename, MAX_path_len-1);
							lfname_temp[MAX_path_len-1] = 0;

							rext = my_strrchr(lfname_temp, '/');
							if(rext == NULL) continue;
							rpathlen = (INT16)(rext - lfname_temp);
							if(rpathlen < 0 || rpathlen >= MAX_path_len) continue;

							memcpy(currentpath, lfname_temp, (UINT16)rpathlen);
							currentpath[rpathlen] = 0;
							if(rpathlen == 0) { currentpath[0]='/'; currentpath[1]=0; }
							memmove(lfname_temp, rext+1, strlen(rext+1)+1);

							if (!s6_chdir_healed(currentpath))
							{
								Show_Error_file();
								while (!(joypad() & J_B)) wait_vbl_done();
								while (joypad() & J_B) wait_vbl_done();
								s6_load_tab_path(s6_scan_media, currentpath);
								if (rtop) list_zh_recent_window_tab(page_num, rn, rtop, rsel);
								else      list_zh_recent_tab(page_num, rn, rsel);
								pad_take();
								continue;
							}

							Show_loading();
							launch_origin = 2U;
							count_play = 0U;
							is_gbm_cart = 0U;
							goto BOOT;
						}
					}
				}

				/* Handle Settings exit: sr==2 pick_rom; sr&4 SELECT->next visual tab; sr==0/1 B->Slot 0 (or File) */
				if ((sr & 3U) == 1U)
				{
					browser_cache_inv(3U);
					v8_init_homedir_path_b();
					s6_file_off = 0U;
					s6_file_sel = 0;
				}
				if (sr == 2U)
				{
					s6_scan_media = 0U;
					s6_load_tab_path(0U, currentpath);
					browser_nav_reset_root();
					if (pick_rom == 2U)
					{
						browser_cache_inv(3U);
						hw_set_page(A000Address_TF);
						strcpy(currentpath, "/image");
						browser_nav_reset_root();
						if (f_chdir(currentpath) != FR_OK)
						{
							game_folder_total = 0U;
							readdir_fail = 0U;
							s6_srch_reset();
							goto restore_pos_and_list;
						}
					}
					goto refind_file;
				}
				if (sr & 4U)
				{
					next_lt = cfg_tab_ord[(UINT8)((cfg_tab_vis[3] + 1U) & 3U)];
					if (next_lt != 0U) goto dispatch_zh_tab;
				}
				else if (cfg_tab_ord[0] != 0U && cfg_tab_ord[0] != 3U)
				{
					next_lt = cfg_tab_ord[0];
					goto dispatch_zh_tab;
				}
				if ((sr & 3U) == 1U)
				{
					s6_scan_media = 0U;
					s6_load_tab_path(0U, currentpath);
					browser_nav_reset_root();
					set_row = 0U;
					s6_restore_pos = 1U;
					goto refind_file;
				}
			return_to_zh_file:
				s6_scan_media = 0U;
				s6_load_tab_path(0U, currentpath);
				browser_nav_reset_root();
				set_row = 0U;
				s6_restore_pos = 1U;
				if (browser_cache_restore(0U))
				{
					if (s6_tab_cdir[0] != 0UL || (currentpath[0] == '/' && currentpath[1] == 0))
						browser_nav_restore_cdir(s6_tab_cdir[0]);
					else
					{
						hw_set_page(A000Address_TF);
						f_chdir(currentpath);
					}
					goto restore_pos_and_list;
				}
				goto refind_file;
			}
		}
		else if(keysrepeat & J_START){
			if (VIEW_TOTAL)
			{
				real_entry_idx = s6_real_idx((UINT16)(show_offset + file_select));
				BANK_num   = (UINT8)(real_entry_idx / Num_perBank);
				BANK_index = (UINT8)(real_entry_idx % Num_perBank);
				hw_set_page(A000Address_SRAM);
				HW_BANK = Folder_sram_bank + BANK_num;
				if (pFilename_buffer[BANK_index].fattrib != AM_DIR)
				{
					UINT8 rm = rom_menu_ex(show_offset, file_select, 1U);
					if (rm == 2U)
					{
						list_resort(&show_offset, &file_select);
						goto relisted;
					}
					if (rm == 3U)
					{
						goto launch_selected_rom;
					}
					pad_take();
				}
			}
		}
#else
		else if(keysrepeat &  J_SELECT){
			page_num++;
			if(page_num==2){
				page_num=0;
			}
			else if(page_num==1){
				DrawGB(1);
				Set_window();
				page_num	=2;
				if(pick_rom)
				{
					updata=1;
					goto refind_file;
				}
				if(tab_to_sd)
				{
					tab_to_sd = 0;
					updata=1;
					goto refind_file;
				}
			}

			if(page_num==2){//help
				DrawGB(2);
				Help_window();
				updata=1;
				delay(50);
				goto refind_file;
			}
    }
    else if(keysrepeat & J_START){
				rn = Recently_Load();
				if(rn == 0)
				{
					updata = 1;
					goto re_showfile;
				}

				rsel = 0;
				rdiv = 0;
				rshift = 0;

				DrawGB(4);
				if(ui_font)
				{
					UINT8 rt[UI_LEN(UI_RECENT_TITLE) + 1U];

					memcpy(rt, UI_RECENT_TITLE, UI_LEN(UI_RECENT_TITLE) + 1U);
					text12_center(rt, 0U);
				}
				else
				Draw_Text(UI_RECENT_TITLE, UI_LEN(UI_RECENT_TITLE), 2, 0);
				Show_gamelist_BG();
				Show_recent_list(rn, rsel);

				while(1)
				{
					wait_vbl_done();
					rshift++;
					Show_recent_scroll(rn, rsel, rshift);
					if(++rdiv >= 2)
					{
						rdiv = 0;
						rkey = joypad();
					}
					else
					{
						rkey = 0;
					}

					if(rkey & J_UP)
					{
						if(rsel) { rsel--; rshift = 0; Show_recent_list(rn, rsel); }
					}
					else if(rkey & J_DOWN)
					{
						if(rsel + 1 < rn) { rsel++; rshift = 0; Show_recent_list(rn, rsel); }
					}
					else if(rkey & J_A)
					{
						HW_BANK = Folder_sram_bank;
						strncpy(lfname_temp, (char*)pFilename_buffer[rsel].filename, MAX_path_len-1);
						lfname_temp[MAX_path_len-1] = 0;

						rext = my_strrchr(lfname_temp, '/');
						if(rext == NULL) continue;
						rpathlen = (INT16)(rext - lfname_temp);
						if(rpathlen < 0 || rpathlen >= MAX_path_len) continue;

						memcpy(currentpath, lfname_temp, (UINT16)rpathlen);
						currentpath[rpathlen] = 0;
						if(rpathlen == 0) { currentpath[0]='/'; currentpath[1]=0; }

						hw_set_page(A000Address_TF);
						f_chdir(currentpath);
						memmove(lfname_temp, rext+1, strlen(rext+1)+1);

						Show_loading();
						Save_filename();
						count_play = 0U;
						goto BOOT;
					}
					else if(rkey & J_B)
					{
						updata = 1;
						goto refind_file;
					}
				}
    }
#endif
		else if(keysrepeat &  J_A){
						if (!game_folder_total) continue;
#ifdef LANG_ZH
						if (!pick_rom)
						{
							UINT8 hold_a;
							for (hold_a = 0U; hold_a < 22U; hold_a++)
							{
								wait_vbl_done();
								if (!(joypad() & J_A)) break;
							}
							if (hold_a >= 22U)
							{
								UINT8 was_srch = s6_srch_active;
								if (search_zh_open())
								{
									if (!was_srch)
									{
										s6_pre_srch_off = show_offset;
										s6_pre_srch_sel = file_select;
									}
									show_offset = 0U;
									file_select = 0;
								}
								hw_set_page(A000Address_SRAM);
								Show_filename(show_offset, file_select);
								pad_take();
								shift = 0;
								continue;
							}
						}
						if (!VIEW_TOTAL) continue;
						real_entry_idx = s6_real_idx((UINT16)(show_offset + file_select));
						BANK_num   = (UINT8)(real_entry_idx / Num_perBank);
						BANK_index = (UINT8)(real_entry_idx % Num_perBank);
#else
						BANK_num = (show_offset+file_select)/Num_perBank;
						BANK_index = (show_offset+file_select)%Num_perBank;
#endif
						hw_set_page(A000Address_SRAM);
						HW_BANK = Folder_sram_bank+BANK_num;
						if(pFilename_buffer[BANK_index].fattrib == AM_DIR)
						{
							UINT16 plen2 = strlen(currentpath);
							UINT16 flen = strlen((char*)pFilename_buffer[BANK_index].filename);
							if(plen2 + flen + 2 >= MAX_path_len)
							{
								goto refind_file;
							}
#ifdef LANG_ZH
							{
								extern void s6_resolve_open_name_b(UINT16 entry_idx, char *out_name) __banked;
								browser_cache_inv(s6_scan_media ? 2U : 1U);
								browser_nav_enter(pFilename_buffer[BANK_index].fsize);
								s6_resolve_open_name_b(real_entry_idx, lfname_temp);
								res = mystrcmp(currentpath, s_root);
								if (res != 0) mystrcat_n(currentpath, s_root, MAX_path_len);
								mystrcat_n(currentpath, lfname_temp, MAX_path_len);
								goto refind_file;
							}
#else
							res =  mystrcmp(currentpath,s_root);
							if(res !=0){
								mystrcat_n(currentpath,s_root,MAX_path_len);
							}
							mystrcat_n(currentpath,(char*)pFilename_buffer[BANK_index].filename,MAX_path_len);
							goto refind_file;
#endif
						}

						else{   //  file
							if(pick_rom)
							{
								const UINT8 *nm = pFilename_buffer[BANK_index].filename;
								UINT8 n = (UINT8)strlen((const char *)nm);

#ifdef LANG_ZH
								if (pick_rom == 2U)
								{
									if (!wp_is_ewp_name(nm))
										continue;
									strcpy(lfname_temp, (const char *)nm);
									cfg_wppath_pick(lfname_temp);
									to_set = 1;
									continue;
								}
#endif
								if(!(((n > 3U) && (nm[n - 3U] == '.') && ((nm[n - 2U] | 0x20U) == 'g') && ((nm[n - 1U] | 0x20U) == 'b')) ||
								     ((n > 4U) && (nm[n - 4U] == '.') && ((nm[n - 3U] | 0x20U) == 'g') && ((nm[n - 2U] | 0x20U) == 'b') &&
								      ((nm[n - 1U] | 0x20U) == 'c'))))
									continue;
								strcpy(lfname_temp, (const char *)nm);
								cfg_flaunch_pick(lfname_temp);
								to_set = 1;
								continue;
							}
							{
								UINT8 rm = rom_menu(show_offset, file_select);
								if(rm == 2U)
								{
									list_resort(&show_offset, &file_select);
									goto relisted;
								}
								if(rm)
								{
									pad_take();
									continue;
								}
							}
#ifdef LANG_ZH
						launch_selected_rom:
							real_entry_idx = s6_real_idx((UINT16)(show_offset + file_select));
							BANK_num   = (UINT8)(real_entry_idx / Num_perBank);
							BANK_index = (UINT8)(real_entry_idx % Num_perBank);
#endif
							Show_loading();
#ifdef LANG_ZH
							{
								extern void s6_resolve_open_name_b(UINT16 entry_idx, char *out_name) __banked;
								mem_set(lfname_temp, 0x00, MAX_path_len);
								s6_resolve_open_name_b(real_entry_idx, lfname_temp);
							}
#else
							hw_set_page(A000Address_SRAM);
							HW_BANK = Folder_sram_bank+BANK_num;

							mem_set(lfname_temp,0x00,MAX_path_len);
							strcpy(lfname_temp,pFilename_buffer[BANK_index].filename);
#endif

							pext=my_strrchr(lfname_temp, '.');
							if((pext == NULL) || ((UINT16)(pext - lfname_temp) + 5 > MAX_path_len))
							{
								Show_Error_file();
								while(joypad() != J_B) delay(50);
								goto refind_file;
							}
							mem_set(currentpath_temp,0x00,6);
							memcpy(currentpath_temp,pext,5);
							if(XIAOXIE(currentpath_temp[1])) currentpath_temp[1] = ZHUANDAXIE(currentpath_temp[1]);
							if(XIAOXIE(currentpath_temp[2])) currentpath_temp[2] = ZHUANDAXIE(currentpath_temp[2]);
							if(XIAOXIE(currentpath_temp[3])) currentpath_temp[3] = ZHUANDAXIE(currentpath_temp[3]);

							if( mem_cmp(currentpath_temp,".GBC",5) )
							{
								if( mem_cmp(currentpath_temp,".GB",4)
#ifdef LANG_ZH
								    && mem_cmp(currentpath_temp,".GBM",5)
#endif
								  )
								{
									Show_Error_file();
									while(1)
									{
										keysrepeat = joypad();
										if(keysrepeat &  J_B) break;
									}
									goto refind_file;
								}
							}
#ifdef LANG_ZH
							launch_origin = 0U;
							is_gbm_cart = (mem_cmp(currentpath_temp, ".GBM", 5) == 0) ? 1U : 0U;
							count_play = is_gbm_cart ? 0U : 1U;
#else
							Save_filename();
							count_play = 1U;
#endif

							BOOT:
#ifdef LANG_ZH
							if (!is_gbm_cart)
#endif
								cfg_launch(count_play);
							res = GatherMetadata(lfname_temp);
							if(res == 0xFF){
								Show_Error_file();
#ifdef LANG_ZH
								while(!(joypad() & J_B)) wait_vbl_done();
								while(joypad() & J_B) wait_vbl_done();
								if (launch_origin == 1U) { s6_load_tab_path(s6_scan_media, currentpath); goto enter_zh_fav; }
								if (launch_origin == 2U) { s6_load_tab_path(s6_scan_media, currentpath); goto enter_zh_recent; }
#else
								while(joypad() != J_B) delay(50);
#endif
								goto refind_file;
							}
#ifdef LANG_ZH
							if (!is_gbm_cart)
								Save_filename();
							else
							{
								m_bBattery    = 0;
								m_iRAMSize    = 0;
								m_bRTCPresent = 0;
							}
#endif

							{
								if(m_bBattery){
									Show_LOAD_info(0);
									if(LoadSAVE2SRAM(lfname_temp,0x2000) == 0)
										Show_LOAD_info(1);
									else
										Show_LOAD_info(2);
								}

								if(Check_game_save_FAT(lfname_temp) != 0)
								{
#ifdef LANG_ZH
									if (launch_origin == 1U) { s6_load_tab_path(s6_scan_media, currentpath); goto enter_zh_fav; }
									if (launch_origin == 2U) { s6_load_tab_path(s6_scan_media, currentpath); goto enter_zh_recent; }
#endif
									goto refind_file;
								}
#ifdef LANG_ZH
								if (!is_gbm_cart)
									cheat_apply_on_boot(lfname_temp);
#endif
								hw_set_page(A000Address_FATbuffer);

								SetTypesControl((m_bRTCPresent<<7) |m_Type);
								Set_GBboy(0x11);

								SetRAMBankCount(m_iRAMSize);
								SetROMBankCount(m_iROMSize );
								SetROMHeader_Checksum();

#ifdef LANG_ZH
								s4_prepare_launch();
#else
								DISPLAY_OFF;
								disable_interrupts();
#endif
								Send_FATbuffer(SD_buffer);

								while(1);
							}
							break;
						}
				}
		else if(keysrepeat &  J_B){
#ifdef LANG_ZH
					if (s6_srch_active)
					{
						s6_srch_active = 0U;
						s6_srch_count  = 0U;
						show_offset = s6_pre_srch_off;
						file_select = s6_pre_srch_sel;
						if ((UINT16)(show_offset + file_select) >= game_folder_total)
						{
							show_offset = 0U;
							file_select = 0;
						}
						hw_set_page(A000Address_SRAM);
						Show_filename(show_offset, file_select);
						pad_take();
						shift = 0;
						continue;
					}
					if (s6_scan_media != 0U && v8_at_media_cat_root_b())
					{
						s6_scan_media = 0U;
						browser_cache_inv(2U);
						goto enter_zh_media_hub;
					}
					if (s6_scan_media == 0U && !pick_rom && v8_at_file_root_b())
					{
						continue; /* Locked at HOMEDIR: do not navigate up to parent! */
					}
#endif
		   			if(mystrcmp(currentpath,s_root) !=0 ){
			    		memcpy(currentpath_temp,currentpath,MAX_path_len);
			    		{
			    			TCHAR *p=my_strrchr(currentpath_temp, '/');
			    			plen = (UINT16)(p - currentpath_temp);
			    			memcpy(currentpath, currentpath_temp, plen);
			    			currentpath[plen] = 0;
			    		}
			    		if(currentpath[0]==0) { currentpath[0]='/'; currentpath[1]=0; }
#ifdef LANG_ZH
			    		browser_cache_inv(s6_scan_media ? 2U : 1U);
			    		browser_nav_up();
#endif
					    goto refind_file;
				    }
    }

#ifndef LANG_ZH
		if(!keyhold) wait_vbl_done();
#endif
	}
}
