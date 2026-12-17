/* ============================================================================
   ui_zh.h  -  EZ-Flash Junior v6.5 CGB/DMG Dual-Mode Zero-Flicker UI Engine
   - Layout A: Top 4-Tab Bar (文件 | 媒体 | 收藏 | 设置) with 2px rounded active tab
     + 1px right shadow, 1px top & bottom divider shadows, 10px top/bottom font
   - Dual-Mode 4-Tab List: 标准 (8-Row 12px) & 小 (9-Row 10px) with Left '>' Cursor
   - All Popups & Menus unified on crisp 10px font via SRAM-Bank-30 1-frame atomic
     off-screen 2bpp tile-stream synthesis (0 Mode-3 VRAM / Mode-2/3 OAM violations)
   ========================================================================== */
#ifndef UI_ZH_H
#define UI_ZH_H

#include <gb/gb.h>

#define ZH_TOP        18U
#define ZH_PITCH      14U
#define ZH_COLS       20U
#define ZH_X_END      160U
#define ZH_MARK_W     6U
#define ZH_TEXT_X     26U
#define ZH_MAP_COLS   20U

#define ZH_ASC_W      6U          /* Source 12px & 10px ASCII advance (6px) */
#define ZH_HZ_W       12U         /* Source 12px CJK advance          (12px) */
#define ZH_HZ10_W     10U         /* Source 10px CJK advance          (10px) */

/* Dedicated UI 2bpp off-screen staging bank (idle outside UI commit) */
#define S6_UI_SRAM_BANK  30U

/* Row icon kinds for s4_page_set_row (v8.0 Dual-Tier 11-Icon Set) */
#define S6_KIND_DIR        0U
#define S6_KIND_GB         1U
#define S6_KIND_GBC        2U
#define S6_KIND_MUSIC      3U
#define S6_KIND_BOOK       4U
#define S6_KIND_CLOCK      5U
#define S6_KIND_IMAGE      6U
#define S6_KIND_CAT_MUSIC  7U
#define S6_KIND_CAT_READ   8U
#define S6_KIND_CAT_IMAGE  9U
#define S6_KIND_SD_ROOT     10U
#define S6_KIND_CAT_HQMUSIC 11U
#define S6_KIND_GBM         12U
#define S6_KIND_MID         13U
#define S6_KIND_NONE        0xFFU

/* Footer / context modes for s4_draw_shell & s4_update_bottom_bar */
#define S4_BAR_SD          0U   /* [A]打开 [SE]切换 [ST]菜单   p/P */
#define S4_BAR_RECENT      1U   /* [A]启动 [ST]菜单 [B]返回    p/P */
#define S4_BAR_SET         2U   /* [A]修改 [SE]切换 [B]返回    p/P */
#define S4_BAR_PICK        3U   /* [A]选择 [SE]取消 [B]上级    p/P */
#define S4_BAR_DOC         4U   /* [<>]翻页 [ST]书签 [B]返回   p/P */
#define S4_BAR_MENU        5U   /* [A]确定 [B]返回             i/N */
#define S4_BAR_SAVE        6U   /* [A]确定 [B]返回             i/N */
#define S4_BAR_CLOCK       7U   /* [<>]选位 [A]保存 [B]取消    1/1 */
#define S4_BAR_MEDIA       8U   /* [A]打开 [SE]切换 [B]上级    p/P */
#define S4_BAR_FAV         9U   /* [A]启动 [SE]切换 [ST]管理   p/P */
#define S4_BAR_MUSIC_PLAY  10U  /* [A]暂停 [<>]切歌 [B]返回    i/N */
#define S4_BAR_MUSIC_PAUSE 11U  /* [A]播放 [<>]切歌 [B]返回    i/N */
#define S4_BAR_ABOUT       12U  /* [A]确定 [B]返回             1/1 */
#define S4_BAR_SEARCH      13U  /* [A]选字 [B]退格 [ST]确认    N项 */
#define S4_BAR_SRCH_SD     14U  /* [A]打开 [B]返回 [ST]菜单    p/P */
#define S4_BAR_SRCH_MEDIA  15U  /* [A]打开 [SE]切换 [B]返回    p/P */
#define S4_BAR_CHEAT_ON    16U  /* [A]开关 [ST]全开 [B]返回    i/N */
#define S4_BAR_CHEAT_OFF   17U  /* [A]开关 [ST]全关 [B]返回    i/N */
#define S4_BAR_TH_MOD      18U  /* [A]修改 [B]返回 [ST]预览    i/N */
#define S4_BAR_TH_PICK     19U  /* [A]选图 [B]返回 [ST]预览    i/N */
#define S4_BAR_CAS_PLAY    20U  /* [A]暂停 [<>]卡带 [SE]风格   i/N */
#define S4_BAR_CAS_PAUSE   21U  /* [A]播放 [<>]卡带 [SE]风格   i/N */
#define S4_BAR_MEDIA_HUB   22U  /* [A]打开 [SE]切换            i/3 */
#define S4_BAR_HOMEDIR     23U  /* [A]进入 [ST]选定 [B]返回    p/P */
#define S4_BAR_TABORD_PICK 24U  /* [A]选格 [ST]默认 [B]返回    i/4 */
#define S4_BAR_TABORD_SWAP 25U  /* [A]互换 [ST]默认 [B]取消    i/4 */

/* Palette mask modes for s6_mask_body_pal() */
#define S6_MASK_WHITE       0U  /* Mask BGP0/5/6 to list background white */
#define S6_MASK_BOOK        1U  /* Mask BGP6 to warm parchment paper */
#define S6_MASK_UNMASK_UI   2U  /* Restore normal BGP0/5/6 & OBP5 */
#define S6_MASK_UNMASK_BK   3U  /* Reveal S6_BGP7_BOOK & S6_OBP5_BMK */
#define S6_MASK_CARD        4U  /* Mask BGP6 to off-white for zero-tear popup card */
#define S6_MASK_UNMASK_CARD 5U
#define S6_MASK_OBP5_GBC    6U  /* Reveal OBP5 as GBC icon palette */
#define S6_MASK_NOWAIT_CARD 7U  /* Load BGP6 = card palette immediately (caller in VBlank) */
#define S6_MASK_NOWAIT_UI   8U  /* Load BGP0/5/6 & OBP5 immediately (caller in VBlank) */
#define S6_MASK_NOWAIT_BK   9U  /* Load BGP0 + BGP6 book + OBP5 bmk immediately (in VBlank) */

/* Popup menu 10px item Y helper: Slot 1..4 at y = 45, 61, 77, 93; cursor at y+1 */
#define S6_MENU10_CUR_Y(sel) ((UINT8)(46U + (UINT8)((sel) << 4)))

/* Search Filter State (Bank 0 ui_zh_home.c) */
extern UINT8  s6_srch_active;
extern UINT16 s6_srch_count;
extern UINT8  s6_srch_cache_valid;
#define VIEW_TOTAL (s6_srch_active ? s6_srch_count : game_folder_total)

/* Shared 1,792B off-screen staging buffer (14 tile-rows x 16 cols x 8B in list mode) */
extern UINT8 s4_page_buf[1808];

/* WRAM slot Y array, compact-10px wide flag & E-book 20-tile fast burst flag */
extern UINT8 s6_card_ys[8];
extern UINT8 s6_bot_pal_mute;
extern UINT8 s6_in_book_mode;
extern UINT8 s6_cheat6_mode;
extern UINT8 s6_cheat6_restore_pend;
void   cht_b41_bg_save_restore(UINT8 restore) __banked;
extern UINT8 s6_wide_c10;
extern UINT8 s6_book_fast20;

/* Bank 0 helpers */
void   zh_fetch(UINT8 page, UINT16 off, UINT8 *dst);
UINT8  zh_fetch10(UINT8 c1, UINT8 c2, UINT8 *dst20);
void   s6_stage_list_row_home(UINT8 row, const UINT8 *s, UINT8 is_small) __banked;
void   s6_read_vram16_home(UINT16 vram_src, UINT8 *ram_dst);
void   s6_copy_vram_bank1_home(const UINT8 *src, UINT8 tile_cnt);
void   s6_load_obp4_home(UINT8 want_book);
void   s6_pal_nowait_home(UINT8 mode);
void   s6_srch_reset(void);
UINT16 s6_real_idx(UINT16 view_idx);
/* WAV Timer PCM ISR removed in v8.8 Pro (pure hardware VGM + MID engines) */

/* Core CGB / APA initialization, palette control & VBlank-safe launch handoff */
void s4_apply_palettes(void) __banked;
void s6_set_book_palette(UINT8 enable) __banked;
void s6_set_obp4_mode(UINT8 is_book) __banked;
void s6_mask_body_pal(UINT8 mode) __banked;
void s4_prepare_launch(void) __banked;
void s4_attr_rect(UINT8 tx0, UINT8 ty0, UINT8 tx1, UINT8 ty1, UINT8 pal_id) __banked;
void s4_shell_invalidate(void) __banked;
void s4_body_invalidate_only(void) __banked;

/* Arbitrary 2-bit color (0..3) pixel/rectangle/popup primitives */
void s4_fill_rect(UINT8 x0, UINT8 y0, UINT8 x1, UINT8 y1, UINT8 col) __banked;
void s4_hline(UINT8 x0, UINT8 x1, UINT8 y, UINT8 col) __banked;
void s4_vline(UINT8 x, UINT8 y0, UINT8 y1, UINT8 col) __banked;
void s4_put_px(UINT8 x, UINT8 y, UINT8 col) __banked;
void s4_rounded_box(UINT8 x0, UINT8 y0, UINT8 x1, UINT8 y1, UINT8 border_col, UINT8 fill_col, UINT8 shadow_col) __banked;
void s4_rmw_tile_xy(UINT8 tile_col, UINT8 y, UINT8 keep_mask, UINT8 p0, UINT8 p1) __banked;
void s6_apply_rmw_batch_b(const UINT8 *ops5, UINT8 count) __banked;

/* Shell, Tabs, Scrollbar, Cursor & Unified Bottom Keycap Bar */
UINT8 s4_row_y(UINT8 row) __banked;
void s4_draw_shell(UINT8 active_tab, UINT8 bar_mode, UINT16 idx, UINT16 total) __banked;
void s4_redraw_top_tabs_only(UINT8 active_tab) __banked;
void s4_prepare_list_shell(UINT8 active_tab, UINT8 bar_mode, UINT16 idx, UINT16 total) __banked;
void s4_clear_left_panel(void) __banked;
void s4_clear_left_row(UINT8 row) __banked;
void s6_draw_scrollbar(UINT16 top, UINT16 vis, UINT16 total) __banked;
void s4_update_bottom_bar(UINT8 bar_mode, UINT16 idx, UINT16 total) __banked;
void s4_update_bottom_count(UINT16 idx, UINT16 total) __banked;
void s4_draw_ab_pills_at(UINT8 ax, UINT8 bx, UINT8 y) __banked;
void s4_hide_ab_footer(void) __banked;
void s4_set_cursor(UINT8 row) __banked;
void s4_defer_cursor(UINT8 row) __banked;
void s4_set_cursor_xy(UINT8 x, UINT8 y) __banked;
void s4_hide_cursor(void) __banked;
void s6_hide_body_sprites(void) __banked;
void s6_sync_all_oam(void) __banked;
void s6_place_music_sprites(UINT8 paused, UINT8 knob_x) __banked;
void s6_place_book_bmk(UINT8 show) __banked;
void s6_blast_book20_10(const UINT8 *buf200, UINT8 y) __banked;
void s6_open_book_atomic(const UINT8 *hdr200, UINT8 show_bmk, UINT16 page_no, UINT16 est_pages) __banked;
void s6_open_wav_atomic(UINT8 tab_id, UINT16 pl_idx, UINT16 pl_tot, const UINT8 *title, const UINT8 *tot_mmss) __banked;
UINT8 s6_prep_wav_bar_live_b(UINT8 bar_mode, UINT16 idx, UINT16 total, UINT8 *bar_out200) __banked;
void s6_draw_wav_box(void) __banked;
void s6_draw_spectrum_bars(const UINT8 *heights16) __banked;
extern UINT8 s6_loading_toast_up;
void s4_show_loading_toast(void) __banked;

/* Bank 1 / Bank 44 zero-flicker bottom-bar & SRAM-Bank-30 2bpp stream compositors */
UINT8 s6_stage_bar_cnt_b(UINT16 idx, UINT16 total, UINT8 is_paged, UINT8 *buf40) __banked;
void  s6_stage_bar_text_b(UINT8 bar_mode, UINT8 *buf100) __banked;
void  s6_stage_row16_text10_b(UINT8 *row_buf, const UINT8 *s) __banked;
void  s6_blast_raw16_12(const UINT8 *buf384, UINT8 y) __banked;
void  s6_stage_bar200_b(UINT8 k0, UINT8 k1, UINT8 k2, UINT8 *out200) __banked;
void  s6_stage_bar200_from_scratch_b(UINT8 k0, UINT8 k1, UINT8 k2, const UINT8 *scratch140, UINT8 *out200) __banked;
void  s6_build_popup_sram30_b(UINT8 y0, UINT8 y1, UINT8 div_y, UINT8 nslots) __banked;
void  s6_hide_occluded_row_icons_b(UINT8 y0, UINT8 y1) __banked;
void  s6_stage_wide_body20_sram30_b(UINT8 nrows, UINT16 top_est, UINT16 total) __banked;
void  s6_pack_wide20_sram30_b(void) __banked;
void  s6_list_cache_inv_b(void) __banked;
UINT8 s6_list_try_shift1_b(UINT8 ctx_id, UINT16 new_top, UINT16 total, UINT8 *out_row) __banked;
void  s6_list_cache_save_b(UINT8 ctx_id, UINT16 top, UINT16 total) __banked;
void  s6_wide_cache_inv_b(void) __banked;
UINT8 s6_wide_try_shift1_b(UINT8 new_top, UINT8 vis, UINT8 is_sm, UINT8 *out_slot) __banked;
void  s6_wide_cache_save_b(UINT8 top, UINT8 vis, UINT8 is_sm) __banked;
void  s6_stage_book_body20_sram30_b(const UINT8 *hdr200, UINT8 show_bmk) __banked;
void  s6_stage_wav_body20_sram30_b(const UINT8 *title, const UINT8 *tot_mmss) __banked;
void  s6_blast_cheat_frame_b(const UINT8 *hdr384, const UINT8 *rows_buf, UINT8 single_y, UINT8 cur_x, UINT8 cur_y, UINT8 bar_mode, UINT16 idx, UINT16 total) __banked;
void  s4_card_blit_rows4_bar(UINT8 cur_y, UINT8 bar_mode, UINT16 idx, UINT16 total) __banked;

/* Off-screen WRAM 8/9-Row Instant List Compositor (x=26..151, 16 tiles wide) & Marquee */
void s4_page_begin(void) __banked;
void s4_page_set_row(UINT8 row, UINT8 kind, const UINT8 *s) __banked;
void s4_page_commit(void) __banked;
void s4_scroll_row12(UINT8 row, const UINT8 *s, UINT16 px_off) __banked;

/* Off-screen WRAM 18-Tile Wide Multi-Row Instant Compositor (Settings & 10px Popups) */
void s4_wide_begin(UINT8 count) __banked;
void s6_wide_begin_ex(UINT8 count, UINT8 compact10) __banked;
void s4_wide_colors(UINT8 slot, UINT8 lcol, UINT8 rcol) __banked;
UINT8 s4_wide_text12(UINT8 slot, UINT8 x, const UINT8 *s, UINT8 x_limit) __banked;
UINT8 s4_wide_text10(UINT8 slot, UINT8 x, const UINT8 *s, UINT8 x_limit) __banked;
void s4_wide_blast_single(UINT8 slot, UINT8 y) __banked;
void s6_wide_commit_rows(UINT8 active_tab, UINT8 bar_mode, UINT8 cursor_row, UINT16 idx, UINT16 total, UINT8 nrows) __banked;
void s4_wide_commit_8rows(UINT8 active_tab, UINT8 bar_mode, UINT8 cursor_row, UINT16 idx, UINT16 total) __banked;
void s4_sub_commit(UINT8 mode_rows, UINT8 cur_x, UINT8 cur_y, UINT8 ax, UINT8 bx, UINT8 bar_mode, UINT16 idx, UINT16 total) __banked;
void s6_overlay_card_ex(UINT8 y0, UINT8 y1, UINT8 div_y, UINT8 nslots, UINT8 cur_x, UINT8 cur_y, UINT8 bar_mode, UINT16 idx, UINT16 total) __banked;
void s6_overlay_card(UINT8 y0, UINT8 y1, UINT8 div_y, UINT8 nslots, UINT8 cur_x, UINT8 cur_y) __banked;
void s4_card_blit_slot(UINT8 slot, UINT8 y) __banked;
void s4_card_blit_rows4(UINT8 cur_y) __banked;

/* Fusion Pixel 10px & 12px Multi-Color Text Renderers */
UINT8  s4_text10(UINT8 x, UINT8 y, const UINT8 *s, UINT8 col, UINT8 x_limit) __banked;
UINT8  s4_text12_col(UINT8 x, UINT8 y, const UINT8 *s, UINT8 col, UINT8 x_limit) __banked;
UINT16 s4_text10_width(const UINT8 *s) __banked;
UINT16 s4_text12_width(const UINT8 *s) __banked;
UINT16 s4_list_text_width(const UINT8 *s) __banked;

/* Minimal legacy compatibility entry points */
void zh_box_forget(void) __banked;
void zh_text_row(UINT8 y, UINT8 x, const UINT8 *str, UINT8 len) __banked;

/* File & Recent List Renderers (list_zh.c, Bank 5) */
UINT8 list_zh_show_interruptible(UINT16 show_offset, UINT16 file_select, UINT8 allow_abort) __banked;
void list_zh_show(UINT16 show_offset, UINT16 file_select) __banked;
void list_zh_refresh(UINT16 show_offset, UINT16 file_select, UINT8 updown) __banked;
void list_zh_loop(UINT32 shift, UINT16 show_offset, UINT16 file_select) __banked;

void list_zh_recent_tab(UINT8 tab_id, UINT8 count, UINT8 sel) __banked;
void list_zh_recent(UINT8 count, UINT8 sel) __banked;
void list_zh_recent_window_tab(UINT8 tab_id, UINT8 count, UINT8 top, UINT8 sel) __banked;
void list_zh_recent_window(UINT8 count, UINT8 top, UINT8 sel) __banked;
void list_zh_recent_refresh(UINT8 top, UINT8 old_sel, UINT8 new_sel, UINT8 total) __banked;
void list_zh_recent_loop(UINT16 shift, UINT8 top, UINT8 sel, UINT8 count) __banked;

void s6_vbl_mask_dirty_col2_home(void);
void s6_restore_bgp6_safe_home(void);

#endif /* UI_ZH_H */
