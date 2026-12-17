#ifndef WAVPLAY_H
#define WAVPLAY_H

#include <gb/gb.h>

void wav_fmt_mmss_b(UINT16 sec, UINT8 *out6) __banked;
void wav_reset_elapsed_cache_b(void) __banked;
void wav_draw_elapsed_b(UINT16 sec) __banked;
void wav_step_progress_b(UINT8 px, UINT8 prev_px, UINT8 paused) __banked;
void wav_scan_playlist_b(UINT16 cur_entry, UINT16 *out4) __banked;

#endif
