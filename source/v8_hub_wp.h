/* ============================================================================
   v8_hub_wp.h  -  EZ-Flash Junior v8.0/v8.2 Bank 58 Feature Engine:
     - SRAM Bank 17 Persistent Paths: HOMEDIR (0xA500), WPPATH (0xA580), Tab Paths
     - [媒体] 1-Frame 3-Category Hub: 音乐 (/music), 阅读 (/book), 图片 (/image)
     - [设置] Row 4 首页设置 Dedicated Folder Picker (SD卡 / Subfolder lock)
     - [设置] Row 5 音乐画报 Zero-Spin 1-VBlank-Locked Poster + RTC Engine
     - [START] Non-Muting 3-Mode Loop Status Toast (列表循环 / 单曲循环 / 播完即停)
   ========================================================================== */
#ifndef V8_HUB_WP_H
#define V8_HUB_WP_H

#include <gb/gb.h>

#define HOMEDIR_MAX       96U

#define WAV_LOOP_LIST     0U  /* 列表循环 (默认) */
#define WAV_LOOP_ONE      1U  /* 单曲循环 */
#define WAV_LOOP_STOP     2U  /* 播完即停 */
#define WAV_LOOP_COUNT    3U

extern UINT8  cfg_music_wp;
extern UINT8  wav_loop_mode;
extern UINT8  v8_mwp_active;
extern UINT16 v8_mwp_idle_frames;
extern UINT8  v8_mwp_staged_px;
extern UINT16 v8_mwp_staged_sec;

/* SRAM Bank 17 Tab Path & Wallpaper Path Persistence (replaces Bank 0 / 0xBD00) */
void  s6_save_tab_path_b(UINT8 media_slot, const char *src) __banked;
void  s6_load_tab_path_b(UINT8 media_slot, char *dst) __banked;

void  cfg_wppath_get_b(char *dst) __banked;
void  cfg_wppath_set_b(const char *src) __banked;
UINT8 cfg_wppath_has_b(void) __banked;
UINT8 cfg_wppath_basename_b(char *out24) __banked;

/* SRAM Bank 17 Home Directory (首页设置 HOMEDIR=) Persistence & Root Guard */
void  cfg_homedir_get_b(char *dst) __banked;
void  cfg_homedir_set_b(const char *src) __banked;
UINT8 cfg_homedir_has_b(void) __banked;
void  cfg_homedir_label_b(char *out26) __banked;
void  v8_init_homedir_path_b(void) __banked;
UINT8 v8_at_file_root_b(void) __banked;

/* [媒体] 1-Frame 3-Category Hub: returns 0=goto Fav, 1=open dir, 2=missing dir (empty 0/0) */
UINT8 v8_media_hub_loop_b(void) __banked;
UINT8 v8_at_media_cat_root_b(void) __banked;

/* [设置 -> 首页设置] Dedicated Folder Picker: returns 1 if HOMEDIR changed, 0 if cancelled */
UINT8 v8_homedir_picker_b(void) __banked;

/* [START] 3-Mode Loop Non-Muting 10px Toast at tx=13..18, y=114..123 (mode=0..2 or 0xFF restore) */
void  v8_draw_loop_toast_b(UINT8 mode_or_restore, const UINT8 *tot_mmss) __banked;

/* [音乐画报] Zero-Spin 1-VBlank-Locked State Machine & Standby-Speed RGB555 Black-Fade Engine */
#define MWP_ST_OFF          0U
#define MWP_ST_ENTER_FADE   1U
#define MWP_ST_ENTER_SWAP   2U
#define MWP_ST_ENTER_UNFADE 3U
#define MWP_ST_IDLE         4U
#define MWP_ST_WAKE_FADE    5U
#define MWP_ST_WAKE_SWAP    6U
#define MWP_ST_WAKE_UNFADE  7U

void  v8_music_wp_prestage_b(void) __banked;
void  v8_music_wp_snapshot_player_b(void) __banked;
void  v8_switch_viz_live_cgb_b(UINT16 pl_idx, UINT16 pl_tot, const UINT8 *title, const UINT8 *tot_mmss) __banked;
void  v8_music_wp_refresh_track_b(const UINT8 *title, const UINT8 *tot_mmss) __banked;
UINT8 v8_music_wp_can_enter_b(void) __banked;
void  v8_music_wp_begin_enter_b(void) __banked;
void  v8_music_wp_begin_wake_b(void) __banked;
UINT8 v8_music_wp_is_waking_b(void) __banked;
UINT8 v8_music_wp_need_prog_b(void) __banked;
UINT8 v8_music_wp_prep_b(const UINT8 *tot_mmss) __banked;
UINT8 v8_music_wp_vbl_b(UINT16 pl_idx, UINT16 pl_tot) __banked;
void  v8_music_wp_sync_track_b(const UINT8 *tot_mmss, UINT16 pl_idx, UINT16 pl_tot, UINT8 force_wake) __banked;

#endif /* V8_HUB_WP_H */
