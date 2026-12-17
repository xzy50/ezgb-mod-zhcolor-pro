/* ============================================================================
   midplay.h  -  EZ-Flash Junior v7.8 Native 4-Channel GBC Polyphonic MIDI
                 Synthesizer & 60fps 6-Style Visualizer Interface (Banks 56..57)
   ========================================================================== */
#ifndef MIDPLAY_H
#define MIDPLAY_H

#include <gb/gb.h>

extern UINT8 wav_is_midi_mode;

/* Returns 1 if filename ends in .MID or .MIDI (case-insensitive) */
UINT8 mid_is_mid_name(const char *nm) __banked;

/* Play .MID / .MIDI entry (supports seamless UP/DOWN cross-switching with .WAV!) */
UINT8 mid_play_file(UINT16 cur_entry_idx) __banked;

/* Bank 57 4-Channel GBC GM Polyphonic Synthesizer Engine */
void  mid_synth_init_b(void) __banked;
void  mid_synth_stop_b(void) __banked;
void  mid_synth_pause_b(UINT8 pause_on) __banked;
void  mid_synth_note_on_b(UINT8 ch, UINT8 note, UINT8 vel) __banked;
void  mid_synth_note_off_b(UINT8 ch, UINT8 note) __banked;
void  mid_synth_ctrl_b(UINT8 ch, UINT8 cc, UINT8 val) __banked;
void  mid_synth_prog_b(UINT8 ch, UINT8 prog) __banked;
void  mid_synth_pitch_b(UINT8 ch, UINT8 lsb, UINT8 msb) __banked;
void  mid_synth_batch_b(const UINT8 *ev4, UINT8 count) __banked;
UINT16 mid_fast_ram_sec_b(const UINT32 *trk_starts, const UINT32 *trk_ends, UINT8 ntrk, UINT16 ppqn) __banked;
void  mid_synth_tick_60hz_b(UINT8 *out_bars16, UINT32 *out_wmask, UINT16 *out_bmask) __banked;
void  mid_map_note_piano_b(UINT8 ch, UINT8 note, UINT32 *io_wm, UINT16 *io_bm) __banked;

#endif /* MIDPLAY_H */
