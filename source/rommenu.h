/* mod: hold A or press START on a game for its options (rommenu.c) */
#ifndef ROMMENU_H
#define ROMMENU_H

UINT8 rom_menu(UINT16 show_offset, UINT16 file_select) __banked;
UINT8 rom_menu_ex(UINT16 show_offset, UINT16 file_select, UINT8 instant) __banked;

#endif
