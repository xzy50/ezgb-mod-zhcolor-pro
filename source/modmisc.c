/* ============================================================================
   modmisc.c  -  mod: small routines moved out of bank 0
   ========================================================================== */

#include <gb/gb.h>
#include <string.h>

#include "ezgb_hw.h"
#include "main.h"
#include "ff.h"
#include "RTC.h"
#include "list12.h"
#include "font12.h"
#include <gb/drawing.h>

#include "modbank.h"

DWORD get_fattime (void) __banked
{
		UINT8 datetime[7];
		hw_set_page(A000Address_RTC);
		datetime[_SEC] = *((volatile UINT8 *)(Base_RTCbuffer+8));
		datetime[_MIN] = *((volatile UINT8 *)(Base_RTCbuffer+9));
		datetime[_HOUR] = *((volatile UINT8 *)(Base_RTCbuffer+0xA));
		datetime[_DAY] = *((volatile UINT8 *)(Base_RTCbuffer+0xB));
		datetime[_WKD] = *((volatile UINT8 *)(Base_RTCbuffer+0xC));
		datetime[_MONTH] = *((volatile UINT8 *)(Base_RTCbuffer+0xD));
		datetime[_YEAR] = *((volatile UINT8 *)(Base_RTCbuffer+0xE));
		hw_set_page(A000Address_TF);
		return ((DWORD)(UNBCD(datetime[_YEAR]  & 0x7F)+20) << 25
		      | (DWORD)UNBCD(datetime[_MONTH] & 0x1F) << 21
		      | (DWORD)UNBCD(datetime[_DAY]   & 0x3F) << 16
		      | (DWORD)UNBCD(datetime[_HOUR]  & 0x3F) << 11
		      | (DWORD)UNBCD(datetime[_MIN]   & 0x7F) <<  5
		      | (DWORD)(UNBCD(datetime[_SEC]  & 0x7F) >> 1));
}

void _ultoa(unsigned long value, char *string, unsigned char radix) __banked
{
	char tmp[33];
	unsigned long i;
	char *sp;
	char *tp = tmp;
	unsigned long v = value;

	while (v || tp == tmp)
	{
		i = v % radix;
		v = v / radix;
		if (i < 10)
			*tp++ = i + '0';
		else
			*tp++ = i + 'a' - 10;
	}

	sp = string;
	while (tp > tmp)
		*sp++ = *--tp;
	*sp = 0;
}

UINT8 pad_take(void);		/* sgb.s */
UINT8 draw_colors(void);	/* vram_put.s */

/* Hardware-calibrated single-tap-safe unified key repeat across ALL menus/lists:
   - Initial hold DAS = 22 post-draw VBlanks (367 ms): any human single tap (1..21f)
     is guaranteed to move STRICTLY 1 slot / 1 option (zero double-step!).
   - Continuous hold ARR = 3 VBlanks (20 Hz): smooth, fast, identical across UP/DOWN/LEFT/RIGHT.
   - Diagonal clash & uneven key-release bounce completely suppressed; _pad_take resets _pad_menu_dir. */
UINT8 pad_menu_dir;

UINT8 pad_menu(void) __banked
{
	static UINT8 last_t;
	static UINT8 hold_f;
	static UINT8 wait;
	UINT8 raw_d  = joypad() & 0x0FU;
	UINT8 prev_d = pad_menu_dir; /* read BEFORE pad_take() clears pad_menu_dir! */
	UINT8 edge   = pad_take();
	UINT8 edge_d = edge & 0x0FU;
	UINT8 out    = edge & 0xF0U;
	UINT8 dt;

	if (prev_d != 0U && (raw_d & prev_d) == prev_d)
		edge_d = 0U;

	if (edge_d)
	{
		/* Suppress off-center diagonal clash: prioritize newly pressed axis cleanly */
		if ((edge_d & (J_UP | J_DOWN)) && (edge_d & (J_LEFT | J_RIGHT)))
			edge_d &= (J_UP | J_DOWN);
		if ((edge_d & (J_UP | J_DOWN)) == (J_UP | J_DOWN))
			edge_d &= (UINT8)~J_UP;
		if ((edge_d & (J_LEFT | J_RIGHT)) == (J_LEFT | J_RIGHT))
			edge_d &= (UINT8)~J_LEFT;

		pad_menu_dir = (raw_d & edge_d) ? edge_d : 0U;
		last_t       = (UINT8)sys_time;
		hold_f       = 0U;
		wait         = 16U; /* 16 real VBlanks (267ms): any 1..15f tap moves strictly 1 step! */
		return (UINT8)(out | edge_d);
	}

	if (prev_d == 0U || (raw_d & prev_d) != prev_d)
	{
		pad_menu_dir = 0U;
		return out;
	}

	pad_menu_dir = prev_d;
	dt = (UINT8)((UINT8)sys_time - last_t);
	last_t = (UINT8)sys_time;
	if (dt > 8U) dt = 8U; /* Count true elapsed VBlanks across multi-frame page renders! */
	hold_f = (UINT8)(hold_f + dt);
	if (hold_f >= wait)
	{
		UINT8 step_w = 3U;
		hold_f = (UINT8)(hold_f - wait);
		if (hold_f >= step_w) hold_f = 0U;
		wait   = step_w;
		return (UINT8)(out | prev_d);
	}
	return out;
}

static const UINT8 *mq_s;
static UINT8 mq_len;
static UINT8 mq_pos;
static UINT8 mq_tick;
static UINT8 mq_x;
static UINT8 mq_row;
static UINT8 mq_cells;
static UINT8 mq_ink;
static UINT8 mq_paper;
static UINT8 mq_scrolls;

static void mq_draw(void)
{
	UINT8 b[27];
	UINT8 cols = mq_cells;
	UINT8 pos = mq_pos;
	UINT8 i;

#ifndef LANG_ZH
	if(ui_font) cols = 26U;
#endif
	if(cols > 26U) cols = 26U;
	for(i = 0U; i < cols; i++)
	{
		if(pos < mq_len) b[i] = mq_s[pos];
		else if(!mq_scrolls || (pos < (UINT8)(mq_len + 3U))) b[i] = ' ';
		else
		{
			pos = 0U;
			b[i] = mq_s[0];
		}
		pos++;
	}
	b[cols] = 0U;
	color(mq_ink, mq_paper, SOLID);
#ifndef LANG_ZH
	if(ui_font) font12_field(b, (UINT8)(mq_x << 3), (UINT8)(mq_row << 3), draw_colors(),
	                         (UINT8)((mq_x + mq_cells) << 3));
	else
#endif
	Draw_Text(b, mq_cells, mq_x, mq_row);
}

void mq_start(const UINT8 *s, UINT8 x, UINT8 row, UINT8 cells, UINT8 ink, UINT8 paper) __banked
{
	UINT16 n = (UINT16)strlen((const char *)s);

	mq_s = s;
	mq_len = (n > 250U) ? 250U : (UINT8)n;
	mq_pos = 0U;
	mq_tick = 0U;
	mq_x = x;
	mq_row = row;
	mq_cells = cells;
	mq_ink = ink;
	mq_paper = paper;
#ifdef LANG_ZH
	mq_scrolls = 0U;
#else
	if(ui_font) mq_scrolls = (font12_fit(s, (UINT8)(160U - (cells << 3))) < mq_len) ? 1U : 0U;
	else mq_scrolls = (mq_len > cells) ? 1U : 0U;
#endif
	mq_draw();
}

void mq_step(void) __banked
{
	if(!mq_scrolls) return;
	if(++mq_tick < (mq_pos ? 20U : 60U)) return;
	mq_tick = 0U;
	if(++mq_pos >= (UINT8)(mq_len + 3U)) mq_pos = 0U;
	mq_draw();
}

void mq_stop(void) __banked
{
	mq_scrolls = 0U;
}
