/* mod: /EZGB.CFG, the settings file (ezcfg.c) */
#ifndef EZCFG_H
#define EZCFG_H

extern UINT8 tab_to_sd;		/* START left the SET tab: sdlist.c goes to the SD tab */
extern UINT8 cfg_dry;		/* main() sets it when the boot showed BATTERY DRY */

void console_init(void) __banked;		/* first thing in main() */
void cfg_boot(void) __banked;			/* the card is mounted */
UINT8 cfg_fastlaunch(void) __banked;		/* boot: 1 when FLAUNCH= is to be launched */
void cfg_launch(UINT8 count) __banked;			/* a game is about to be loaded */
void cfg_timeset(const UINT8 *t) __banked;	/* TIME SET confirmed */
void cfg_autosave_set(UINT8 v) __banked;	/* the AUTO SAVE box changed */
#define SET_RESUME	2U
#define SET_PAGE2	3U
#define SET_PAGE3	8U
UINT8 set_page2(UINT8 start) __banked;
void set_page1_rows(void) __banked;
UINT8 cfg_played(UINT8 *dst) __banked;
void cfg_backup(void) __banked;

#define FLAUNCH_MAX	122U

void set_check_ring(UINT8 y, UINT8 sel) __banked;

UINT8 pad_take(void);
UINT8 pad_menu(void) __banked;

extern UINT8 acc_idx;
extern UINT8 pop_idx;

#ifdef LANG_ZH
#define SEL_INK	BLACK
#define SEL_PAPER	DKGREY
#else
#define SEL_INK	WHITE
#define SEL_PAPER	BLACK
#endif
extern UINT8 cfg_rtcsd, cfg_bootrom, cfg_theme, cfg_ui, cfg_sgb, cgb_mode, tags_hide, cfg_daily, sgb_auto, custom_ok, cfg_can_jump;
extern UINT8 fw_mod[2], fw_bad_load;
#ifdef LANG_ZH
extern UINT8 cfg_recent_fav, cfg_font_small;
extern UINT8 cfg_wp_mode, cfg_wp_time, cfg_wp_clk;
extern UINT8 cfg_tab_ord[4], cfg_tab_vis[4];
void  cfg_set_tab_ord_b(const UINT8 *ord4) __banked;
UINT8 cfg_wppath_pick(const char *name) __banked;
void  cfg_mark_zh_theme(void) __banked;
void  cfg_early_theme_peek(void) __banked;
#endif
extern char cfg_flaunch[FLAUNCH_MAX + 1U];
#define THEMES		8U
#define CFG_BOOTROM	0U
#define CFG_THEME	1U
#define CFG_FONT	2U
#define CFG_SGB		3U
#define CFG_OTHER	4U
void cfg_changed(UINT8 what) __banked;
void cfg_flush(void) __banked;
UINT8 cfg_flaunch_pick(const char *name) __banked;
UINT8 cfg_skip_ok(void) __banked;
extern UINT8 pick_rom;
UINT8 sgb_record(void) __banked;
UINT8 theme_now(void) __banked;
extern UINT8 custom_ch[9];
void cfg_colors_changed(void) __banked;
void cfg_colors_seed(UINT8 *dst) __banked;

void mq_start(const UINT8 *s, UINT8 x, UINT8 row, UINT8 cells, UINT8 ink, UINT8 paper) __banked;
void mq_step(void) __banked;
void mq_stop(void) __banked;

#endif
