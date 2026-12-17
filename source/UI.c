#include <gb/gb.h>
#include <gb/drawing.h>
#include <gbdk/console.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "main.h"
void msg_box(const UINT8 *text) __banked;
#include "list12.h"

#ifdef LANG_ZH
#include "ui_zh.h"
#include "zh_str.h"
#include "s4_pages.h"
extern UINT8 pick_rom;
#else
void fill_fast_rect(UINT8 x0, UINT8 y0, UINT8 x1, UINT8 y1, UINT8 bg) __banked;
extern UINT8 pick_rom;
#endif

#define UI_BANK
#include "banks.h"


void DrawGB(UINT8 page)__banked
{
#ifdef LANG_ZH
	if (page == 3U) return;
	if (page == 4U)
	{
		s4_draw_shell(3U, S4_BAR_RECENT, 0U, 0U);
		return;
	}
	if (page == 1U || page == 2U)
	{
		s4_draw_shell(3U, S4_BAR_SET, 0U, 0U);
		return;
	}
	s4_draw_shell(0U, pick_rom ? S4_BAR_PICK : S4_BAR_SD, 0U, 0U);
#else
	if(ui_font)		/* mod: the 12px tab strip, list12.c */
	{
		tabs12(page);
		return;
	}
	color(BLACK,WHITE,SOLID);
	line(0,9,159,9);
	line(0,8,159,8);

	if(page==0)
	{
		fill_fast_rect(0U, 0U, 159U, 14U, 0U);

		if(pick_rom)		/* mod: the list is up to pick the fast launch game */
		{
			color(WHITE,BLACK,SOLID);
			Draw_Text(" PICK A ROM ", 12, 0, 0);
			color(BLACK,WHITE,SOLID);
		}
		else
		{
			color(WHITE,BLACK,SOLID)	/* mod: was black on dark gray */;
			Draw_Text(UI_TAB_SD, UI_LEN(UI_TAB_SD), 0, 0);

			color(BLACK,WHITE,SOLID);
			Draw_Text(UI_TAB_SET, UI_LEN(UI_TAB_SET), 4, 0);
			Draw_Text(UI_TAB_HELP, UI_LEN(UI_TAB_HELP), 9, 0);
		}
	}
	else if(page==1)
	{
		fill_fast_rect(0U, 15U, 159U, 143U, 0U);

		color(WHITE,BLACK,SOLID)	/* mod: was black on dark gray */;
		Draw_Text(UI_TAB_SET, UI_LEN(UI_TAB_SET), 4, 0);

		color(BLACK,WHITE,SOLID);
		Draw_Text(UI_TAB_SD, UI_LEN(UI_TAB_SD), 0, 0);
		Draw_Text(UI_TAB_HELP, UI_LEN(UI_TAB_HELP), 9, 0);
	}
	else if(page==2)
	{
		fill_fast_rect(0U, 15U, 159U, 143U, 0U);

		color(WHITE,BLACK,SOLID)	/* mod: was black on dark gray */;
		Draw_Text(UI_TAB_HELP, UI_LEN(UI_TAB_HELP), 9, 0);

		color(BLACK,WHITE,SOLID);
		Draw_Text(UI_TAB_SD, UI_LEN(UI_TAB_SD), 0, 0);
		Draw_Text(UI_TAB_SET, UI_LEN(UI_TAB_SET), 4, 0);
	}
	else if(page==3)
	{
		fill_fast_rect(0U, 15U, 159U, 143U, 0U);
		color(BLACK,WHITE,SOLID);
	}
	else if(page==4)
	{	/* Clear the whole screen including the tab bar (used by the recent list). */
		fill_fast_rect(0U, 0U, 159U, 143U, 0U);
		color(BLACK,WHITE,SOLID);
		line(0,9,159,9);
		line(0,8,159,8);
	}
#endif /* !LANG_ZH */
}


//---------------------------------------------------------------------------------
void Show_reading(void)__banked
{
	UINT8 t[16];
#ifdef LANG_ZH
	strcpy((char *)t, ZHS_READING);
	s4_card_toast(t, NULL);
#else
	strcpy((char *)t, UI_READING);
	msg_box(t);
#endif
}
//---------------------------------------------------------------------------------
void Show_loading(void)__banked
{
	UINT8 t[24];
#ifdef LANG_ZH
	strcpy((char *)t, ZHS_LOADING);
	s4_card_toast(t, NULL);
	wait_vbl_done();
	wait_vbl_done();
#else
	strcpy((char *)t, UI_LOAD_BUSY);
	msg_box(t);
#endif
}
//---------------------------------------------------------------------------------
void Show_recent(void)__banked
{
	UINT8 t[16];
#ifdef LANG_ZH
	strcpy((char *)t, ZHS_RECENT_BUSY);
	s4_card_toast(t, NULL);
#else
	strcpy((char *)t, "Recent...");
	msg_box(t);
#endif
}
//---------------------------------------------------------------------------------
void Show_Error_file(void)__banked
{
	UINT8 t[16];
#ifdef LANG_ZH
	strcpy((char *)t, ZHS_ERR_FILE);
	s4_card_toast(t, NULL);
#else
	strcpy((char *)t, UI_ERROR_FILE);
	msg_box(t);
#endif
}
//---------------------------------------------------------------------------------
#ifndef LANG_ZH	/* zh draws its own bottom bar in list_zh.c */
void Show_gamelist_BG(void)__banked
{
	color(BLACK,WHITE,SOLID);
	line(0,130,159,130);
	line(0,131,159,131);
	Draw_Text(UI_BTN_RETURN, UI_LEN(UI_BTN_RETURN), 1, 17);
	Draw_Text(UI_BTN_START, UI_LEN(UI_BTN_START), 11, 17);						
}
#endif	/* !LANG_ZH */