#ifndef FAV_H
#define FAV_H

#include <gb/gb.h>

#define FAV_ACT_NEXT_TAB 1U
#define FAV_ACT_LAUNCH   2U
#define FAV_ACT_RECENT   3U

void  fav_load(void) __banked;
UINT8 fav_count(void) __banked;
UINT8 fav_is_fav_full(const char *full_path) __banked;
UINT8 fav_is_fav_cur(const char *name) __banked;
UINT8 fav_toggle_full(const char *full_path) __banked;
UINT8 fav_toggle_cur(const char *name) __banked;
UINT8 fav_rom_menu_fullpath(const char *full_path, UINT8 is_fav_tab) __banked;
UINT8 fav_tab_loop(void) __banked;

#endif /* FAV_H */
