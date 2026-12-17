#ifndef CHEAT_ZH_H
#define CHEAT_ZH_H

#include <gb/gb.h>

/* Returns number of currently enabled cheat items (0..32) for rom_name
   (reads cached SRAM state or /CHEATS/<stem>.cht + /SAVER/<stem>.chc). */
UINT8 cheat_get_enabled_count(const char *rom_name) __banked;

/* Formats "金手指: 已开N项" or "金手指: 未开启" into out24 and returns out24. */
const char *cheat_format_menu_entry(const char *rom_name, char *out24) __banked;

/* Opens the zero-flicker 10px Cheat Settings popup (preserving exact v6.2/v6.3
   x=16..143, y=24..113, div_y=40 rounded popup card geometry & drop shadow). */
void cheat_menu_open(const char *rom_name) __banked;

/* Called at BOOT: right after Check_game_save_FAT(lfname_temp) == 0.
   - If 0 cheats enabled: 0ms fast-return, leaving SD_buffer & ROM untouched.
   - If >=1 cheats enabled: applies Game Genie ROM patches first, then injects
     4-tier (VBlank/STAT/Timer/Joypad-Poll) + 2-tier adaptive (Bank 0 gap or
     16KB temporary expanded tail bank) GameShark memory-lock hook via
     /SAVER/_cht_tmp.bin dirty-sector splicing into SD_buffer FAT_table. */
void cheat_flush_pending(void) __banked;
void cheat_boot_sync(void) __banked;
void cheat_apply_on_boot(const char *rom_name) __banked;

#endif /* CHEAT_ZH_H */
