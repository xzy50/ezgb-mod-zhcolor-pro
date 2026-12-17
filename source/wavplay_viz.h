/* ============================================================================
   wavplay_viz.h  -  EZ-Flash Junior v7.7 6-Style WAV Visualizer,
                     6 Low-Saturation Menu-Harmonized RGB555 Palettes &
                     6 Chronological Era Silkscreened Cassettes (1960s..2000s)
   ========================================================================== */
#ifndef WAVPLAY_VIZ_H
#define WAVPLAY_VIZ_H

#include <gb/gb.h>

#define WAV_STYLE_MIRROR   0U  /* 经典镜像柱状图 */
#define WAV_STYLE_LEDGRID  1U  /* 峰值浮标 LED 格栅 */
#define WAV_STYLE_VUDIAL   2U  /* 复古双表盘 VU 指针 */
#define WAV_STYLE_CUBERIP  3U  /* 点阵光立方涟漪 */
#define WAV_STYLE_CASSETTE 4U  /* 全尺寸 6 大年代写实丝印卡带 */
#define WAV_STYLE_PIANO    5U  /* 律动钢琴音阶卷帘 */
#define WAV_STYLE_COUNT    6U

#define S6_MASK_NOWAIT_WAV 10U

extern UINT8  wav_viz_style;
extern UINT8  wav_viz_dv;
extern UINT8  wav_viz_canvas_only;
extern UINT8  wav_viz_pal;
extern UINT8  wav_cas_era;
extern UINT8  wav_ui_paused;
extern UINT8  wav_ui_px;
extern UINT16 wav_ui_sec;
extern UINT8  wav_pal24[24];

#define WAV_CUR_BAR_MODE(p) \
	((wav_viz_style == WAV_STYLE_CASSETTE) \
		? ((p) ? S4_BAR_CAS_PAUSE : S4_BAR_CAS_PLAY) \
		: ((p) ? S4_BAR_MUSIC_PAUSE : S4_BAR_MUSIC_PLAY))

void wav_viz_sync_pal24_b(void) __banked;
void wav_viz_apply_pal_vbl_b(void) __banked;
void wav_viz_reset_dyn_b(void) __banked;
void wav_viz_stage_body_b(const UINT8 *title, const UINT8 *tot_mmss, UINT8 *attr_buf448) __banked;
void wav_viz_set_look_pkts_b(UINT16 look_pkts) __banked;
void wav_viz_clear_piano_b(void) __banked;
void wav_viz_push_piano_mask_b(UINT32 wm, UINT16 bm) __banked;
void wav_viz_init_piano_lookahead_b(UINT16 pkt_rd, UINT16 pkt_wr, UINT16 pkt_mask) __banked;
UINT8 wav_viz_prepare_frame_b(const UINT8 *bars16, UINT8 paused, UINT8 prog_px,
                              UINT16 pkt_rd, UINT16 pkt_wr, UINT16 pkt_mask) __banked;
void wav_viz_commit_16col_b(UINT8 ty0, UINT8 nrows) __banked;

void wav_cas_fill_pal24_b(UINT8 *out24) __banked;
void wav_cas_stage_full_b(const UINT8 *title, UINT8 prog_px) __banked;
void wav_cas_prepare_frame_b(UINT8 paused, UINT8 prog_px, const UINT8 *bars16) __banked;
void wav_cas_invalidate_phase_b(void) __banked;

#endif /* WAVPLAY_VIZ_H */
