#ifndef VGMPLAY_H
#define VGMPLAY_H

#include <gb/gb.h>

/* Returns 1 if filename ends in .VGM (case-insensitive) */
UINT8 vgm_is_vgm_name(const char *nm) __banked;

/* Play native Game Boy / Game Boy Color .VGM entry (0xB3 register stream)
   with 60fps 6-style rhythmic visualizers, 30-frame lookahead piano roll,
   and seamless UP/DOWN cross-switching with .MID! */
UINT8 vgm_play_file(UINT16 cur_entry_idx) __banked;

#endif /* VGMPLAY_H */
