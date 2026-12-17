/* ============================================================================
   savemgr.c  -  EZ-Flash Junior v6.1 Zero-Slowdown Save Backup Manager
   - Draws rounded popup card shell once on entry, then uses 1-frame interior
     slot blaster (s4_card_blit_rows4) for scrolling, Restore/Delete submenus,
     confirmation prompts & status updates, with zero button-release exit lag!
   ========================================================================== */

#include <gb/gb.h>
#include <gb/drawing.h>
#include <string.h>

#include "ezgb_hw.h"
#include "main.h"
#include "ff.h"
#include "Bank_fun.h"
#include "savemgr.h"
#include "ezcfg.h"
#include "list12.h"
#include "font12.h"

#ifdef LANG_ZH
#include "ui_zh.h"
#include "zh_str.h"
#include "s4_pages.h"
#endif

#include "modbank.h"

extern UINT8 SD_buffer[0x200];
extern FIL gfil;
extern FILINFO fileinfo;
extern DIR dir;
extern TCHAR lfname_temp[];

#define LIST_MAX	37U
#define BASE_MAX	60U
#define PATH_MAX	100U
#ifdef LANG_ZH
#define ROWS		4U
#else
#define ROWS		(ui_font ? 5U : 7U)
#endif

UINT8 draw_colors(void);

typedef struct {
	UINT8 y, mo, d, h, mi;
	UINT8 n;
} stamp_t;

#ifdef LANG_ZH
extern UINT8 s4_page_buf[1808];
#define fil2 (*(FIL *)(&s4_page_buf[1088]))
#else
static FIL fil2;
#endif
static stamp_t list[LIST_MAX];
static UINT8 count;
static UINT8 have_live;
static stamp_t live;
static char base[BASE_MAX + 1U];
static UINT8 blen;
static char path[PATH_MAX];
static char path2[PATH_MAX];

static UINT8 up(UINT8 c)
{
	if((c >= 'a') && (c <= 'z')) return (UINT8)(c - 0x20U);
	return c;
}

static UINT8 two(const char *p)
{
	if((p[0] < '0') || (p[0] > '9') || (p[1] < '0') || (p[1] > '9')) return 0xFFU;
	return (UINT8)((p[0] - '0') * 10U + (p[1] - '0'));
}

static char *put2(char *p, UINT8 v)
{
	*p++ = (char)('0' + v / 10U);
	*p++ = (char)('0' + v % 10U);
	return p;
}

static UINT8 match(const char *name, stamp_t *s)
{
	const char *p;
	UINT8 i;
	UINT8 v;
	UINT16 yr;

	for(i = 0U; i < blen; i++) if(up((UINT8)name[i]) != up((UINT8)base[i])) return 0U;
	p = name + blen;
	if((p[0] == '.') && (up((UINT8)p[1]) == 'S') && (up((UINT8)p[2]) == 'A') && (up((UINT8)p[3]) == 'V') && !p[4])
		return 1U;
	if((p[0] != ' ') || (p[5] != '-') || (p[8] != '-') || (p[11] != ' ') || (p[14] != '-')) return 0U;
	v = two(p + 1);
	i = two(p + 3);
	if((v == 0xFFU) || (i == 0xFFU)) return 0U;
	yr = (UINT16)v * 100U + i;
	if((yr < 1980U) || (yr > 2107U)) return 0U;
	s->y = (UINT8)(yr - 1980U);
	s->mo = two(p + 6);
	s->d = two(p + 9);
	s->h = two(p + 12);
	s->mi = two(p + 15);
	if((s->mo < 1U) || (s->mo > 12U) || (s->d < 1U) || (s->d > 31U) || (s->h > 23U) || (s->mi > 59U)) return 0U;
	p += 17;
	s->n = 0U;
	if((p[0] == ' ') && (p[1] == '('))
	{
		yr = 0U;
		p += 2;
		while((*p >= '0') && (*p <= '9') && (yr < 1000U)) yr = (UINT16)(yr * 10U + (UINT16)(*p++ - '0'));
		if((*p != ')') || (yr < 2U) || (yr > 250U)) return 0U;
		s->n = (UINT8)yr;
		p++;
	}
	if((p[0] == '.') && (up((UINT8)p[1]) == 'S') && (up((UINT8)p[2]) == 'A') && (up((UINT8)p[3]) == 'V') && !p[4])
		return 2U;
	return 0U;
}

static UINT8 newer(const stamp_t *a, const stamp_t *b)
{
	UINT8 i;
	const UINT8 *pa = (const UINT8 *)a;
	const UINT8 *pb = (const UINT8 *)b;

	for(i = 0U; i < 6U; i++) if(pa[i] != pb[i]) return (pa[i] > pb[i]) ? 1U : 0U;
	return 0U;
}

static void path_of(char *dst, const stamp_t *s)
{
	char *p;
	UINT16 yr;

	memcpy(dst, "/SAVER/", 7U);
	memcpy(dst + 7, base, blen);
	p = dst + 7 + blen;
	if(s)
	{
		yr = (UINT16)1980U + s->y;
		*p++ = ' ';
		p = put2(p, (UINT8)(yr / 100U));
		p = put2(p, (UINT8)(yr % 100U));
		*p++ = '-';
		p = put2(p, s->mo);
		*p++ = '-';
		p = put2(p, s->d);
		*p++ = ' ';
		p = put2(p, s->h);
		*p++ = '-';
		p = put2(p, s->mi);
		if(s->n)
		{
			*p++ = ' ';
			*p++ = '(';
			if(s->n >= 100U) *p++ = (char)('0' + s->n / 100U);
			if(s->n >= 10U) *p++ = (char)('0' + (s->n / 10U) % 10U);
			*p++ = (char)('0' + s->n % 10U);
			*p++ = ')';
		}
	}
	memcpy(p, ".sav", 5U);
}

static void scan(void)
{
	stamp_t s;
	UINT8 k;
	UINT8 i;
	const char *fn;

	count = 0U;
	have_live = 0U;
	memcpy(path, "/SAVER", 7U);
	fileinfo.lfname = lfname_temp;
	fileinfo.lfsize = MAX_filename_len;
	hw_set_page(A000Address_TF);
	if(f_opendir(&dir, path) != FR_OK) return;
	while(1)
	{
		hw_set_page(A000Address_TF);
		if(f_readdir(&dir, &fileinfo) != FR_OK) break;
		if(fileinfo.fname[0] == 0) break;
		if(fileinfo.fattrib & AM_DIR) continue;
		fn = *fileinfo.lfname ? fileinfo.lfname : fileinfo.fname;
		if(strlen(fn) < (UINT16)(blen + 4U)) continue;
		k = match(fn, &s);
		if(k == 1U)
		{
			have_live = 1U;
			live.y = (UINT8)(((UINT16)fileinfo.fdate >> 9) & 0x7FU);
			live.mo = (UINT8)(((UINT16)fileinfo.fdate >> 5) & 15U);
			live.d = (UINT8)(fileinfo.fdate & 31U);
			live.h = (UINT8)(((UINT16)fileinfo.ftime >> 11) & 31U);
			live.mi = (UINT8)(((UINT16)fileinfo.ftime >> 5) & 63U);
			live.n = 0U;
		}
		else if(k == 2U)
		{
			for(i = 0U; i < count; i++) if(newer(&s, &list[i])) break;
			if(i >= LIST_MAX) continue;
			if(count < LIST_MAX) count++;
			for(k = (UINT8)(count - 1U); k > i; k--) list[k] = list[k - 1U];
			list[i] = s;
		}
	}
	hw_set_page(A000Address_TF);
}

static UINT8 copy(void)
{
	UINT16 got;
	UINT16 put;
	UINT8 bad = 0U;

	hw_set_page(A000Address_TF);
	if(f_open_bank(&gfil, path, FA_READ) != FR_OK) return 1U;
	if(f_open_bank(&fil2, path2, FA_WRITE | FA_OPEN_ALWAYS) != FR_OK)
	{
		f_close_bank(&gfil);
		return 1U;
	}
	while(1)
	{
#ifdef LANG_ZH
		UINT8 *cbuf = &s4_page_buf[0];
		UINT16 chunk = 0x400U;
#else
		UINT8 *cbuf = SD_buffer;
		UINT16 chunk = 0x200U;
#endif
		hw_set_page(A000Address_TF);
		if(f_read_bank(&gfil, cbuf, chunk, &got) != FR_OK)
		{
			bad = 1U;
			break;
		}
		if(got == 0U) break;
		if((f_write_bank(&fil2, cbuf, got, &put) != FR_OK) || (put != got))
		{
			bad = 1U;
			break;
		}
		if(got < chunk) break;
	}
	f_close_bank(&gfil);
	if(f_close_bank(&fil2) != FR_OK) bad = 1U;
	hw_set_page(A000Address_TF);
	return bad;
}

static UINT8 exists(const char *p)
{
	hw_set_page(A000Address_TF);
	if(f_open_bank(&gfil, p, FA_READ) != FR_OK) return 0U;
	f_close_bank(&gfil);
	return 1U;
}

static UINT8 backup(void)
{
	stamp_t s;

	if(!have_live) return 1U;
	s = live;
	if((s.mo < 1U) || (s.mo > 12U) || (s.d < 1U)) { s.mo = 1U; s.d = 1U; }
	while(1)
	{
		path_of(path2, &s);
		if(!exists(path2)) break;
		if(s.n == 0U) s.n = 2U;
		else if(s.n >= 250U) return 1U;
		else s.n++;
	}
	path_of(path, 0);
	return copy();
}

static UINT8 restore(UINT8 i)
{
	stamp_t s = list[i];

	if(have_live && backup()) return 1U;
	path_of(path, &s);
	path_of(path2, 0);
	return copy();
}

static UINT8 del_backup(UINT8 i)
{
	path_of(path, &list[i]);
	hw_set_page(A000Address_TF);
	i = (f_unlink(path) != FR_OK) ? 1U : 0U;
	hw_set_page(A000Address_TF);
	return i;
}

static void label(char *dst, const stamp_t *s)
{
	char *p = dst;

	p = put2(p, (UINT8)((s->y + 80U) % 100U));
	*p++ = '-';
	p = put2(p, s->mo);
	*p++ = '-';
	p = put2(p, s->d);
	*p++ = ' ';
	p = put2(p, s->h);
	*p++ = ':';
	p = put2(p, s->mi);
	if(s->n)
	{
		*p++ = ' ';
		*p++ = '(';
		if(s->n >= 100U) *p++ = (char)('0' + s->n / 100U);
		if(s->n >= 10U) *p++ = (char)('0' + (s->n / 10U) % 10U);
		*p++ = (char)('0' + s->n % 10U);
		*p++ = ')';
	}
	*p = 0;
}

#ifdef LANG_ZH

static UINT8 sm_wb[48];

static void sm_zh_stage_str(UINT8 slot, UINT8 x, const char *s, UINT8 x_limit)
{
	UINT8 i;
	for (i = 0U; i < 46U && s[i]; i++) sm_wb[i] = (UINT8)s[i];
	sm_wb[i] = 0U;
	s4_wide_text10(slot, x, sm_wb, x_limit);
}

static void sm_zh_stage_center(UINT8 slot, const char *s)
{
	UINT8 i, tx;
	UINT16 tw;
	for (i = 0U; i < 46U && s[i]; i++) sm_wb[i] = (UINT8)s[i];
	sm_wb[i] = 0U;
	tw = s4_text10_width(sm_wb);
	tx = (tw < 120U) ? (UINT8)(80U - (UINT8)(tw >> 1)) : 20U;
	s4_wide_text10(slot, tx, sm_wb, 141U);
}

static void sm_zh_show_working(const char *hdr)
{
	s4_wide_begin(5U);
	sm_zh_stage_center(0U, hdr);
	s4_wide_colors(2U, 2U, 2U);
	sm_zh_stage_center(2U, ZHS_SM_WORK);
	s4_card_blit_rows4_bar(0U, S4_BAR_SAVE, 1U, 1U);
}

static void sm_zh_draw_list(const char *hdr, UINT8 top, UINT8 sel, UINT8 total, UINT8 full_card)
{
	char s[22];
	UINT8 r, idx;
	UINT8 cur_y = S6_MENU10_CUR_Y(sel - top);

	s4_wide_begin(5U);
	sm_zh_stage_center(0U, hdr);

	for (r = 0U; r < ROWS; r++)
	{
		idx = (UINT8)(top + r);
		if (idx == 0U)
		{
			s4_wide_colors((UINT8)(1U + r), have_live ? 3U : 2U, have_live ? 3U : 2U);
			sm_zh_stage_str((UINT8)(1U + r), 34U, have_live ? ZHS_SM_BACKUP : ZHS_SM_NOSAVE, 141U);
		}
		else if (idx <= count)
		{
			label(s, &list[idx - 1U]);
			s4_wide_colors((UINT8)(1U + r), 3U, 3U);
			sm_zh_stage_str((UINT8)(1U + r), 34U, s, 141U);
		}
	}

	if (full_card)
	{
		s4_sub_commit(ROWS, 25U, cur_y, 0U, 0U, S4_BAR_SAVE, (UINT16)(sel + 1U), total);
	}
	else
	{
		s4_card_blit_rows4_bar(cur_y, S4_BAR_SAVE, (UINT16)(sel + 1U), total);
	}
}

static UINT8 sm_zh_key(void)
{
	UINT8 k;
	while (1)
	{
		wait_vbl_done();
		k = pad_menu();
		if (k & (J_A | J_B | J_UP | J_DOWN)) return k;
	}
}

static const char *act(UINT8 i)
{
	char s[22];
	UINT8 sel = 0U;
	UINT8 k, bad;

	label(s, &list[i]);

	s4_wide_begin(5U);
	sm_zh_stage_center(0U, s);
	sm_zh_stage_str(1U, 34U, ZHS_SM_RESTORE, 141U);
	sm_zh_stage_str(2U, 34U, ZHS_SM_DELETE,  141U);
	s4_card_blit_rows4_bar(S6_MENU10_CUR_Y(0U), S4_BAR_SAVE, 1U, 2U);

	while (1)
	{
		k = sm_zh_key();
		if (k & J_B) return 0;
		if (k & (J_UP | J_DOWN))
		{
			sel ^= 1U;
			s4_set_cursor_xy(25U, S6_MENU10_CUR_Y(sel));
			s4_update_bottom_count((UINT16)(sel + 1U), 2U);
		}
		else if (k & J_A) break;
	}

	s4_wide_begin(5U);
	sm_zh_stage_center(0U, s);
	sm_zh_stage_center(2U, sel ? ZHS_SM_ASK_DEL : ZHS_SM_ASK_RES);
	s4_card_blit_rows4_bar(0U, S4_BAR_SAVE, 1U, 1U);

	do k = sm_zh_key(); while (!(k & (J_A | J_B)));
	if (k & J_B) return 0;

	sm_zh_show_working(s);
	bad = sel ? del_backup(i) : restore(i);
	return bad ? ZHS_SM_ERR : ZHS_SM_DONE;
}

void save_manager(const char *name) __banked
{
	const char *title = ZHS_SM_TITLE;
	UINT8 sel = 0U;
	UINT8 top = 0U;
	UINT8 dirty = 1U;
	UINT8 first_open = 1U;
	UINT8 n, k, prev_top;

	n = (UINT8)strlen(name);
	while (n && (name[n - 1U] != '.')) n--;
	if (n < 2U) return;
	count = 0U;
	have_live = 0U;
	if ((UINT8)(n - 1U) <= BASE_MAX)
	{
		blen = (UINT8)(n - 1U);
		memcpy(base, name, blen);
		base[blen] = 0;
		scan();
	}

	pad_take();
	while (1)
	{
		n = (UINT8)(count + 1U);
		if (sel >= n) sel = (UINT8)(n - 1U);
		prev_top = top;
		if (sel < top) top = sel;
		if (sel >= (UINT8)(top + ROWS)) top = (UINT8)(sel - (ROWS - 1U));
		if (top != prev_top) dirty = 1U;

		if (dirty)
		{
			sm_zh_draw_list(title, top, sel, n, first_open);
			first_open = 0U;
			title = ZHS_SM_TITLE;
			dirty = 0U;
		}
		else
		{
			s4_set_cursor_xy(25U, S6_MENU10_CUR_Y(sel - top));
			s4_update_bottom_count((UINT16)(sel + 1U), n);
		}

		k = sm_zh_key();
		if (k & J_B) break;
		if (k & J_UP)
		{
			if (sel) sel--;
		}
		else if (k & J_DOWN)
		{
			if ((UINT8)(sel + 1U) < n) sel++;
		}
		else if (k & J_A)
		{
			if (sel == 0U)
			{
				if (!have_live) continue;
				sm_zh_show_working(ZHS_SM_TITLE);
				title = backup() ? ZHS_SM_ERR : ZHS_SM_DONE;
			}
			else
			{
				title = act((UINT8)(sel - 1U));
				if (!title)
				{
					title = ZHS_SM_TITLE;
					dirty = 1U;
					continue;
				}
			}
			scan();
			sel = 0U;
			top = 0U;
			dirty = 1U;
		}
	}
}

#else

static void text(const char *s, UINT8 x, UINT8 row, UINT8 width)
{
	UINT8 b[27];
	UINT8 n = (UINT8)strlen(s);

	memset(b, ' ', 26U);
	b[26] = 0U;
	if(n > (ui_font ? 26U : width)) n = ui_font ? 26U : width;
	memcpy(b, s, n);
#ifndef LANG_ZH
	if(ui_font) text12(b, width, x, row);
	else
#endif
	Draw_Text(b, width, x, row);
}

static void row_text(const char *t, UINT8 r, UINT8 sel)
{
	char s[20];
	UINT8 n = (UINT8)strlen(t);

	memset(s, ' ', 19U);
	s[19] = 0;
	if(n > 17U) n = 17U;
	memcpy(s + 1, t, n);
	if(sel) color(SEL_INK, SEL_PAPER, SOLID);
	else color(BLACK, DKGREY, SOLID);
#ifdef LANG_ZH
	Draw_Text(s, 18U, 1U, (UINT8)(7U + r * 2U));
#else
	if(ui_font) font12_field((const UINT8 *)s, 8U, (UINT8)(56U + r * 12U), draw_colors(), 152U);
	else Draw_Text(s, 18U, 1U, (UINT8)(7U + r));
#endif
	color(BLACK, DKGREY, SOLID);
}

static void item(UINT8 i, UINT8 r, UINT8 sel)
{
	char s[20];

	s[0] = 0;
	if(i == 0U) strcpy(s, have_live ? "Back up save" : "No save yet");
	else if(i <= count) label(s, &list[i - 1U]);
	row_text(s, r, sel);
}

static const char *rom;

static void buttons(const char *keys)
{
	color(BLACK, DKGREY, SOLID);
	text(keys, 1U, 15U, 18U);
#ifdef LANG_ZH
	popup_rules(15U, 135U, 84U);
#else
	popup_rules(15U, ui_font ? 139U : 135U, 84U);
#endif
}

static void frame(const char *title, const char *keys)
{
	color(BLACK, DKGREY, SOLID);
#ifdef LANG_ZH
	box(0, 16, 159, 135, M_FILL);
#else
	box(0, 16, 159, ui_font ? 139 : 135, M_FILL);
#endif
	text(title, 1U, 3U, 18U);
	mq_start((const UINT8 *)rom, 1U, 5U, 18U, WHITE, BLACK);
	buttons(keys);
}

static UINT8 key(void)
{
	UINT8 k;

	while(1)
	{
		wait_vbl_done();
		mq_step();
		k = pad_menu();
		if(k & (J_A | J_B | J_UP | J_DOWN)) return k;
	}
}

static const char *act(UINT8 i)
{
	char s[20];
	UINT8 sel = 0U;
	UINT8 k;
	UINT8 r;
	UINT8 bad;

	label(s, &list[i]);
	color(BLACK, DKGREY, SOLID);
	text(s, 1U, 3U, 18U);
	for(r = 2U; r < ROWS; r++) row_text("", r, 0U);
	while(1)
	{
		row_text("Restore", 0U, (UINT8)!sel);
		row_text("Delete", 1U, sel);
		k = key();
		if(k & J_B) return 0;
		if(k & (J_UP | J_DOWN)) sel ^= 1U;
		else if(k & J_A) break;
	}
	text(sel ? "Delete this save?" : "Restore this save?", 1U, 3U, 18U);
	buttons("[B]no       [A]yes");
	do k = key(); while(!(k & (J_A | J_B)));
	buttons("[B]back      [A]ok");
	if(k & J_B) return 0;
	text("Working...", 1U, 3U, 18U);
	bad = sel ? del_backup(i) : restore(i);
	return bad ? "Error" : "Done";
}

void save_manager(const char *name) __banked
{
	const char *title = "Saves";
	UINT8 sel = 0U;
	UINT8 top = 0U;
	UINT8 full = 1U;
	UINT8 n;
	UINT8 r;
	UINT8 k;

	rom = name;
	n = (UINT8)strlen(name);
	while(n && (name[n - 1U] != '.')) n--;
	if(n < 2U) return;
	count = 0U;
	have_live = 0U;
	if((UINT8)(n - 1U) <= BASE_MAX)
	{
		blen = (UINT8)(n - 1U);
		memcpy(base, name, blen);
		base[blen] = 0;
		scan();
	}
	pad_take();
	while(1)
	{
		n = (UINT8)(count + 1U);
		if(sel >= n) sel = (UINT8)(n - 1U);
		if(sel < top) top = sel;
		if(sel >= (UINT8)(top + ROWS)) top = (UINT8)(sel - (ROWS - 1U));
		if(full) frame(title, "[B]back      [A]ok");
		else
		{
			color(BLACK, DKGREY, SOLID);
			text(title, 1U, 3U, 18U);
		}
		full = 0U;
		for(r = 0U; r < ROWS; r++)
			item((UINT8)(top + r), r, ((UINT8)(top + r) == sel) ? 1U : 0U);
		title = "Saves";

		k = key();
		if(k & J_B) break;
		if(k & J_UP)
		{
			if(sel) sel--;
		}
		else if(k & J_DOWN)
		{
			if((UINT8)(sel + 1U) < n) sel++;
		}
		else if(k & J_A)
		{
			if(sel == 0U)
			{
				if(!have_live) continue;
				color(BLACK, DKGREY, SOLID);
				text("Working...", 1U, 3U, 18U);
				title = backup() ? "Error" : "Done";
			}
			else
			{
				title = act((UINT8)(sel - 1U));
				if(!title)
				{
					title = "Saves";
					continue;
				}
			}
			scan();
			sel = 0U;
			top = 0U;
		}
	}
	while(joypad()) wait_vbl_done();
#ifdef LANG_ZH
	s4_clear_left_panel();
#else
	color(BLACK, WHITE, SOLID);
#endif
}

#endif

void save_daily(const char *savepath, UINT8 banks) __banked
{
	DWORD t;
	char s[20];
	UINT8 n;
	UINT8 i;

	if(!cfg_daily) return;
	n = (UINT8)strlen(savepath);
	if((n < 12U) || (n - 11U > BASE_MAX) || memcmp(savepath, "/SAVER/", 7U)) return;
	blen = (UINT8)(n - 11U);
	memcpy(base, savepath + 7, blen);
	base[blen] = 0;

	scan();
	if(!have_live) return;
	t = get_fattime() >> 16;
	if((live.y == (UINT8)(((UINT16)t >> 9) & 0x7FU)) && (live.mo == (UINT8)(((UINT16)t >> 5) & 15U)) && (live.d == (UINT8)(t & 31U))) return;

#ifdef LANG_ZH
	(void)banks;
	(void)s;
	{
		UINT8 t1[20];
		for (i = 0U; i < 19U && ZHS_SET_DAILY[i]; i++) t1[i] = (UINT8)ZHS_SET_DAILY[i];
		t1[i] = 0U;
		for (i = 0U; i < 44U && base[i]; i++) sm_wb[i] = (UINT8)base[i];
		sm_wb[i] = 0U;
		s4_shell_invalidate();
		s4_draw_shell(0U, S4_BAR_SAVE, 1U, 1U);
		s4_card_toast(t1, sm_wb);
	}
#else
	color(BLACK, DKGREY, SOLID);
	box(0, 35, 159, ui_font ? 103 : 99, M_FILL);
	text("Daily save backup", 1U, 5U, 18U);
	color(WHITE, BLACK, SOLID);
	text(base, 1U, 7U, 18U);
	color(BLACK, DKGREY, SOLID);
	text("Copy of older save", 1U, 9U, 18U);
	n = banks ? (UINT8)((((banks << 3) - banks) + 2U) >> 2) : 2U;
	memcpy(s, "About ", 6U);
	i = 6U;
	if(n >= 10U) s[i++] = (char)('0' + n / 10U);
	s[i++] = (char)('0' + n % 10U);
	memcpy(s + i, " seconds...", 12U);
	text(s, 1U, 11U, 18U);
#endif

	if(backup() == 0U)
	{
		for(i = 0U; i < 64U; i++)
		{
			scan();
			if(count <= 1U) break;
			if(del_backup((UINT8)(count - 1U))) break;
		}
	}
	color(BLACK, WHITE, SOLID);
}
