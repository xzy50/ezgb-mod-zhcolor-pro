/* ============================================================================
   theme_wp.h  -  EZ-Flash Junior v6.8 6-Theme Engine & 32-Color .ewp Standby/
                  Preview Wallpaper Engine (Bank 51 + ROM Banks 49..50)
   ========================================================================== */
#ifndef THEME_WP_H
#define THEME_WP_H

#include <gb/gb.h>

#define ZH_THEME_COUNT  6U
#define WP_MODE_COUNT   6U   /* 0=关闭, 1..4=内置1..4, 5=TF卡自选 */
#define WP_TIME_COUNT   6U   /* 0=关闭, 1=5秒, 2=10秒, 3=15秒, 4=30秒, 5=60秒 */
#define WP_CLK_COUNT    6U   /* 0=关闭, 1=锁屏大字, 2=极简胶囊, 3=机械翻页, 4=左下角标, 5=取景刻度 */
#define WPPATH_MAX      96U

/* Bank 0 WRAM active theme shadow palette cache (ui_zh_home.c, 178B total) */
extern UINT8 th_bgp0_8[8];
extern UINT8 th_bgp56_16[16];
extern UINT8 th_card8[8];
extern UINT8 th_book8[8];
extern UINT8 th_obp4_dmg8[8];
extern UINT8 th_obp4_bk8[8];
extern UINT8 th_obp5_gbc8[8];
extern UINT8 th_obp5_bmk8[8];
extern UINT8 th_loaded_id;
extern UINT8 th_vbl_commit_req;

/* Bank 0 cross-bank & VBlank helpers (ui_zh_home.c) */
void th_vbl_commit_set_home(void);
void wp_copy_rom_to_sram30_home(UINT8 rom_bank, const UINT8 *rom_src, UINT16 len);

/* Bank 51 Theme & Wallpaper APIs (theme_wp.c) */
void th_sync_shadow(void) __banked;
void th_apply_all_pals_b(void) __banked;
void th_invalidate_hw_pals(void) __banked;
#include "v8_hub_wp.h"
#define cfg_wppath_get_home(d)      cfg_wppath_get_b(d)
#define cfg_wppath_set_home(s)      cfg_wppath_set_b(s)
#define cfg_wppath_has_home()       cfg_wppath_has_b()
#define cfg_wppath_basename_home(o) cfg_wppath_basename_b(o)
void th_prepare_live_set_switch(void) __banked;
void th_prepare_live_popup_switch(void) __banked;
void th_fetch_dark_act_slice(UINT8 ti, UINT8 *dst170) __banked;
void th_copy_theme_name(UINT8 tid, char *dst) __banked;
void wp_copy_mode_name(UINT8 m, char *dst) __banked;
void wp_copy_time_name(UINT8 t, char *dst) __banked;
void wp_copy_clk_name(UINT8 c, char *dst) __banked;
UINT16 wp_idle_threshold_frames(void) __banked;

UINT8 wp_is_ewp_name(const UINT8 *fn) __banked;
UINT8 wp_view_sd_idx(UINT16 real_idx) __banked;
void  wp_preview_active(void) __banked;
void  wp_enter_standby(void) __banked;
void  wp_read_rtc_b(UINT8 *dt6) __banked;
void  wp_load_active_sram30_b(void) __banked;
UINT8 wp_stage_music_clock_sram14_b(UINT8 style, const UINT8 *dt6, UINT8 build_ty15) __banked;
void  th_fetch_theme_pack128_b(UINT8 *dst128) __banked;
void  wp_vram_read_sram_b(UINT8 sram_bank, UINT16 vsrc, UINT16 dst, UINT16 len, UINT8 vbk) __banked;

#endif /* THEME_WP_H */
