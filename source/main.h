#ifndef __MAIN_H
#define __MAIN_H

#include <gb/gb.h>
#include "ff.h"	
#include "ui_text.h"		/* all fixed on-screen strings */

#ifndef __MAIN_BOOL_DEFINED
#define __MAIN_BOOL_DEFINED
typedef INT8 BOOL;
#endif


#define XIAOXIE(x) (x>='a' && x<='z') // is the byte a lowercase letter
#define ZHUANDAXIE(x) (x-'a'+'A') // to uppercase 


#ifdef LANG_ZH
#define MAX_filename_len  250
#else
#define MAX_filename_len  254
#endif

#define MAX_path_len  255


#define PAGE_num0  0
#define PAGE_num1  1
#define PAGE_num2  2


#define Folder_sram_bank     18
#define Filename_sram_bank   1
#define S6_SCR_CACHE_BANK    14
#define FAV_sram_bank        15
#define RECENT_sram_bank     16
#define SAVE_info_sram_bank  17


#define Num_perBank 32

/* Rows per screen: in LANG_ZH, 8 rows in 标准 (12px) mode and 9 rows in 小 (10px) mode! */
#ifdef LANG_ZH
extern UINT8 cfg_font_small;
#define LIST_ROWS   (cfg_font_small ? 10U : 8U)
#else
extern UINT8 list_rows;
#define LIST_ROWS   list_rows
#endif

#define A000Address_TF 						0x0U
#define A000Address_PSRAM 				0x1U
#define A000Address_FATbuffer			0x2U
#define A000Address_SRAM					0x3U
#define A000Address_read_FPGA_ver	0x4U
#define A000Address_Read_SPI_state 0x5U
#define A000Address_RTC						0x6U


#define FlashBase_S98	0xA000
#define FlashBase_SRAM	0xA000

#define Base_FATbuffer	0xA000
#define Base_RTCbuffer	0xA000


typedef struct FM_Folder_SECT{
	unsigned char filename[MAX_filename_len];	
} FM_Folder_FS;

/* LANG_ZH: exact 256-byte power-of-2 struct (250 + 1 + 1 + 4 = 256 bytes)
   so &pFilename_buffer[slot] compiles to (0xA0 + slot)<<8 with ZERO __mulint! */
typedef struct FM_FILE_SECT{
	unsigned char filename[MAX_filename_len];
#ifdef LANG_ZH
	UINT8 fn_len;
	UINT8 fattrib;
	UINT32 fsize;
#else
	UINT8 fattrib;	
#endif
} FM_FILE_FS;


void Draw_Text(UINT8 *str, UINT8 len, UINT8 x, UINT8 y);
void Read_all_DIR(void) __banked;	/* mod: browser.c */
void battery_box(UINT8 erase) __banked;	/* mod: msgbox.c, BATTERY DRY */
void cut_box(void) __banked;	/* mod: msgbox.c, Too many files */
void flaunch_box(void) __banked;	/* mod: msgbox.c, FAST LAUNCH was ticked */
void popup_rules(UINT8 row, UINT8 y1, UINT8 xv) __banked;	/* mod: msgbox.c, the rules of a two-button popup */
void msg_box(const UINT8 *text) __banked;	/* mod: msgbox.c, the small status box */
void msg_text(const UINT8 *text) __banked;	/* mod: msgbox.c, another message in that box */
void popup_rules_clear(UINT8 row, UINT8 y1) __banked;	/* mod: msgbox.c */
void Filename_loop(UINT32 shift,UINT16 show_offset,UINT16 file_select) __banked;	/* mod: list8.c */
void list_resort(UINT16 *show_offset, UINT8 *file_select) __banked;	/* mod: browser.c, the list again after a star */
UINT8 save_stamp_ok(void) __banked;	/* mod: Bank_fun.c, the boot stamp names a save */
UINT8 name_shown(const FM_FILE_FS *e) __banked;	/* mod: browser.c, a name's length as the list draws it */
extern UINT8 tags_hide;
extern UINT8 s6_scan_media;		/* mod: CLEAN NAMES, ezcfg.c */
void Draw_SRAM_Text(UINT8 num_num, UINT8 isFolder, UINT8 x, UINT8 y);
void wait_select(void);

UINT32 ClustToSect(FATFS* fs,	UINT32 clst);
UINT32 Get_NextCluster(FATFS* fs,UINT32 clst);

extern UINT32 clust2sect (	FATFS* fs,	DWORD clst		)__banked;
extern UINT32 get_fat (FATFS* fs,	DWORD clst	)__banked;

FRESULT f_open_bank  (FIL* fp, const TCHAR* path, BYTE mode);
FRESULT f_read_bank  (FIL* fp, void* buff, UINT btr, UINT* br);
FRESULT f_write_bank (FIL* fp, void* buff, UINT btw, UINT* bw);
FRESULT f_lseek_bank (FIL* fp, DWORD ofs);
FRESULT f_close_bank (FIL* fp);
FRESULT f_mkdir_bank (const TCHAR* path);

#endif