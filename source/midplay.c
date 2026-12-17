/* ============================================================================
   midplay.c  -  Bank 56 Native Standard MIDI File (.MID / .MIDI) Player
                 - Supports SMF Format 0 & Format 1 (up to 16 concurrent tracks)
                 - Full Tempo Map (`FF 51 03`) + Exact Duration Pre-Scanner
                 - 20 KB CGB `SVBK` Zero-SD-Read RAM Cache + Multi-Track Paged
                   Streamer for Large >20 KB Symphony/Pop MIDIs & DMG 1x
                 - Drives All 6 `SE` Visualizers at Locked 60.0 fps with `[MID]`
                   Badge & 30-Frame Look-Ahead Falling Notes on Style 5 Piano!
                 - Seamless `↑ / ↓` Cross-Playlist Switching with `.WAV` Tracks!
   ========================================================================== */

#include <gb/gb.h>
#include <string.h>

#pragma bank 56

#include "ezgb_hw.h"
#include "main.h"
#include "ff.h"
#include "Bank_fun.h"
#include "ezcfg.h"
#include "ui_zh.h"
#include "zh_str.h"
#include "wavplay.h"
#include "wavplay_viz.h"
#include "midplay.h"
#include "vgmplay.h"
#include "theme_wp.h"
#include "v8_hub_wp.h"
extern void s4_copy_sd512(UINT8 *dst, const UINT8 *src);

extern UINT16 game_folder_total;

extern UINT8 SD_buffer[0x200]; /* Guaranteed at 0xC0A0..0xC29F in Fixed WRAM Bank 0! */
extern FIL gfil;
extern FM_FILE_FS *pFilename_buffer;
extern TCHAR currentpath[MAX_path_len];
extern TCHAR currentpath_temp[MAX_path_len];
extern UINT8 s4_page_buf[1808];

extern void  wav_fmt_mmss_b(UINT16 sec, UINT8 *out6) __banked;
extern void  wav_draw_elapsed_b(UINT16 sec) __banked;
extern void  wav_reset_elapsed_cache_b(void) __banked;
extern void  wav_step_progress_b(UINT8 px, UINT8 prev_px, UINT8 paused) __banked;
extern void  wav_scan_playlist_b(UINT16 cur_entry, UINT16 *out4) __banked;

/* Shared non-recursive cross-format playlist handoff (`rommenu.c` loops on `music_chain_req`) */
UINT8  wav_is_midi_mode = 0U;
UINT8  music_chain_req  = 0U;
UINT16 music_chain_idx  = 0U;

#define MID_MAX_TRKS     16U
#define MID_RAM_TIER0    32768UL  /* SRAM Banks 4..7   (32 KB) */
#define MID_RAM_TIER1    40960UL  /* + SVBK Banks 6..7 (40 KB) */
#define MID_RAM_TIER2    73728UL  /* + SRAM Banks 26..29 (72 KB when folder <= 256) */
#define MID_SRAM_BANK    13U      /* 0xA000..0xBBFF MIDI scratch (0xBC00..0xBDFF = synth state) */

/* SRAM Bank 15 layout:
   - 0xA000..0xA7FF (2,048 B): 16 x 128B per-track read-ahead cache (`TRK_CACHE(t)`)
   - 0xA800..0xAFFF (2,048 B): 16 x 128B look-ahead / pre-scan cache (`LA_CACHE(t)`)
   - 0xB800..0xBBFF (1,024 B): `mid_ctx_t` main + look-ahead multi-track state */
typedef struct {
	UINT32 cur;
	UINT32 end;
	UINT32 rem_ticks;
	UINT32 win_base;
	UINT8  win_len;
	UINT8  run_st;
	UINT8  active;
	UINT8  win_idx;
} mid_trk_t;

typedef struct {
	mid_trk_t trk[MID_MAX_TRKS];
	mid_trk_t la_trk[MID_MAX_TRKS];
	UINT32    file_sz;
	UINT32    us_per_qn;
	UINT32    tick_acc_us;
	UINT32    la_us_per_qn;
	UINT32    la_tick_acc_us;
	UINT32    la_wm;
	UINT16    la_bm;
	UINT8     la_note_cnt[30]; /* active look-ahead note refcounts across 30 piano keys */
	UINT16    ppqn;
	UINT16    total_sec;
	UINT32    elapsed_us;
	UINT16    elapsed_frames;
	UINT16    total_frames;
	UINT8     ntrk;
	UINT8     in_svbk;
	UINT8     all_done;
	UINT8     la_done;
	UINT8     bars[16];
	UINT8     title[48];
	UINT32    trk_starts[MID_MAX_TRKS];
	UINT32    trk_ends[MID_MAX_TRKS];
} mid_ctx_t;

#define MCTX        ((mid_ctx_t *)0xB800U)
#define TRK_WIN(t)  ((UINT8 *)(0xA000U + ((UINT16)(t) << 7)))
#define LA_WIN(t)   ((UINT8 *)(0xA800U + ((UINT16)(t) << 7)))

static void mid_fast_cpy(UINT8 *d, const UINT8 *s, UINT16 n)
{
	memcpy(d, s, n);
}

static void mid_map_sram(void)
{
	HW_BANK = MID_SRAM_BANK;
	hw_set_page(A000Address_SRAM);
}

static void mid_unmap_tf(void)
{
	HW_BANK = 0U;
	hw_set_page(A000Address_TF);
}

/* Safe micro-sliced SVBK write: copies 512B from Fixed Bank-0 `SD_buffer` (`0xC0A0`)
   into CGB `SVBK` `bank` (`2..6`) at `dst_d000` (`0xD000..0xDE00`), 8B per `di` slice! */
static void mid_svbk_push512(UINT8 bank, UINT8 *dst_d000) __naked
{
	(void)bank;
	(void)dst_d000;
	__asm
	push	bc
	ld	b, a
	ld	hl, #_SD_buffer
	ld	c, #64
00001$:
	di
	ld	a, b
	ldh	(0x70), a
	ld	a, (hl+)
	ld	(de), a
	inc	de
	ld	a, (hl+)
	ld	(de), a
	inc	de
	ld	a, (hl+)
	ld	(de), a
	inc	de
	ld	a, (hl+)
	ld	(de), a
	inc	de
	ld	a, (hl+)
	ld	(de), a
	inc	de
	ld	a, (hl+)
	ld	(de), a
	inc	de
	ld	a, (hl+)
	ld	(de), a
	inc	de
	ld	a, (hl+)
	ld	(de), a
	inc	de
	ld	a, #0x01
	ldh	(0x70), a
	ei
	dec	c
	jr	NZ, 00001$
	pop	bc
	ret
	__endasm;
}

/* Safe micro-sliced SVBK read: copies 128B from CGB `SVBK` `bank` (`2..6`) at `src_d000`
   into Fixed Bank-0 `SD_buffer[0..127]` (`0xC0A0`), 8B per `di` slice (`0` STAT jitter!). */
static void mid_svbk_pull128(UINT8 bank, const UINT8 *src_d000) __naked
{
	(void)bank;
	(void)src_d000;
	__asm
	push	bc
	ld	b, a
	ld	l, e
	ld	h, d
	ld	de, #_SD_buffer
	ld	c, #16
00001$:
	di
	ld	a, b
	ldh	(0x70), a
	ld	a, (hl+)
	ld	(de), a
	inc	de
	ld	a, (hl+)
	ld	(de), a
	inc	de
	ld	a, (hl+)
	ld	(de), a
	inc	de
	ld	a, (hl+)
	ld	(de), a
	inc	de
	ld	a, (hl+)
	ld	(de), a
	inc	de
	ld	a, (hl+)
	ld	(de), a
	inc	de
	ld	a, (hl+)
	ld	(de), a
	inc	de
	ld	a, (hl+)
	ld	(de), a
	inc	de
	ld	a, #0x01
	ldh	(0x70), a
	ei
	dec	c
	jr	NZ, 00001$
	pop	bc
	ret
	__endasm;
}

UINT8 mid_is_mid_name(const char *nm) __banked
{
	UINT8 n = (UINT8)strlen(nm);
	if (n > 4U && nm[n - 4U] == '.')
	{
		UINT8 c1 = (UINT8)(nm[n - 3U] & 0xDFU);
		UINT8 c2 = (UINT8)(nm[n - 2U] & 0xDFU);
		UINT8 c3 = (UINT8)(nm[n - 1U] & 0xDFU);
		if (c1 == 'M' && c2 == 'I' && c3 == 'D')
			return 1U;
	}
	if (n > 5U && nm[n - 5U] == '.')
	{
		UINT8 c1 = (UINT8)(nm[n - 4U] & 0xDFU);
		UINT8 c2 = (UINT8)(nm[n - 3U] & 0xDFU);
		UINT8 c3 = (UINT8)(nm[n - 2U] & 0xDFU);
		UINT8 c4 = (UINT8)(nm[n - 1U] & 0xDFU);
		if (c1 == 'M' && c2 == 'I' && c3 == 'D' && c4 == 'I')
			return 1U;
	}
	return 0U;
}

/* Fill 128B window for track `t` (`is_la`: 0=main `TRK_WIN`, 1=lookahead `LA_WIN`) at `fpos` */
static UINT8 mid_fill_win128(UINT8 t, UINT8 is_la, UINT32 fpos)
{
	UINT32 tend, rem;
	UINT16 to_rd, got = 0U;
	UINT8  in_sv;
	mid_trk_t *tk;

	mid_map_sram();
	tk    = is_la ? &MCTX->la_trk[t] : &MCTX->trk[t];
	tend  = tk->end;
	if (tend > MCTX->file_sz) tend = MCTX->file_sz;
	in_sv = MCTX->in_svbk;
	mid_unmap_tf();

	if (fpos >= tend) return 0U;
	rem   = tend - fpos;
	to_rd = (rem >= 128UL) ? 128U : (UINT16)rem;

	if (in_sv)
	{
		UINT16 done = 0U;
		while (done < to_rd)
		{
			UINT32 p = fpos + (UINT32)done;
			UINT16 chunk;
			if (p < MID_RAM_TIER0 || p >= MID_RAM_TIER1)
			{
				UINT8  sbk = (p < MID_RAM_TIER0) ? (UINT8)(4U + (UINT8)(p >> 13))
				                                 : (UINT8)(26U + (UINT8)((p - MID_RAM_TIER1) >> 13));
				UINT16 soff = (UINT16)(p & 0x1FFFU);
				chunk = (UINT16)(8192U - soff);
				if (p < MID_RAM_TIER0 && (p + (UINT32)chunk) > MID_RAM_TIER0)
					chunk = (UINT16)(MID_RAM_TIER0 - p);
				if (chunk > (UINT16)(to_rd - done)) chunk = (UINT16)(to_rd - done);
				HW_BANK = sbk;
				hw_set_page(A000Address_SRAM);
				mid_fast_cpy(SD_buffer, (const UINT8 *)(0xA000U + soff), chunk);
				mid_map_sram();
				mid_fast_cpy((is_la ? LA_WIN(t) : TRK_WIN(t)) + done, SD_buffer, chunk);
			}
			else
			{
				UINT32 sp = p - MID_RAM_TIER0;
				UINT8  bk = (UINT8)(6U + (UINT8)(sp >> 12));
				UINT16 off_in_bk = (UINT16)(sp & 0x0FFFU);
				UINT16 base_off;
				chunk = (UINT16)(4096U - off_in_bk);
				if (chunk > (UINT16)(to_rd - done)) chunk = (UINT16)(to_rd - done);
				if (chunk > 128U) chunk = 128U;
				base_off = (off_in_bk > 3968U) ? 3968U : off_in_bk;
				mid_svbk_pull128(bk, (const UINT8 *)(0xD000U + base_off));
				mid_map_sram();
				memcpy((is_la ? LA_WIN(t) : TRK_WIN(t)) + done, SD_buffer + (off_in_bk - base_off), chunk);
			}
			mid_unmap_tf();
			done = (UINT16)(done + chunk);
		}
		got = to_rd;
	}
	else
	{
		hw_set_page(A000Address_TF);
		if (gfil.fptr != fpos)
			f_lseek_bank(&gfil, fpos);
		if (f_read_bank(&gfil, SD_buffer, to_rd, &got) != FR_OK || got == 0U)
			return 0U;
		mid_map_sram();
		memcpy(is_la ? LA_WIN(t) : TRK_WIN(t), SD_buffer, got);
		mid_unmap_tf();
	}

	mid_map_sram();
	tk = is_la ? &MCTX->la_trk[t] : &MCTX->trk[t];
	tk->cur      = fpos;
	tk->win_base = fpos;
	tk->win_len  = (UINT8)got;
	tk->win_idx  = 0U;
	mid_unmap_tf();
	return (UINT8)got;
}

/* Slow-path refill called WITH SRAM Bank 13 MAPPED; returns with SRAM Bank 13 MAPPED! */
static UINT8 mid_trk_refill_sram(mid_trk_t *tk, const UINT8 *win, UINT8 t, UINT8 is_la)
{
	UINT32 fpos = (tk->win_len != 0U) ? (tk->win_base + (UINT32)tk->win_len) : tk->cur;
	if (fpos >= tk->end)
	{
		tk->active = 0U;
		return 0U;
	}
	mid_unmap_tf();
	if (!mid_fill_win128(t, is_la, fpos))
	{
		mid_map_sram();
		tk->active = 0U;
		return 0U;
	}
	mid_map_sram();
	tk->win_idx = 1U;
	return win[0];
}

/* Fast inline-able VLQ reader called WITH SRAM Bank 13 MAPPED! */
static UINT32 mid_trk_vlq_sram(mid_trk_t *tk, const UINT8 *win, UINT8 t, UINT8 is_la)
{
	UINT8 b, b2;
	UINT16 v16;
	UINT32 v;
	if (tk->win_idx < tk->win_len) b = win[tk->win_idx++];
	else                           b = mid_trk_refill_sram(tk, win, t, is_la);
	if (!(b & 0x80U)) return (UINT32)b;
	if (tk->win_idx < tk->win_len) b2 = win[tk->win_idx++];
	else                           b2 = mid_trk_refill_sram(tk, win, t, is_la);
	v16 = (UINT16)(((UINT16)(b & 0x7FU) << 7) | (UINT16)(b2 & 0x7FU));
	if (!(b2 & 0x80U)) return (UINT32)v16;
	v = (UINT32)v16;
	{
		UINT8 k;
		for (k = 0U; k < 2U; k++)
		{
			if (tk->win_idx < tk->win_len) b = win[tk->win_idx++];
			else                           b = mid_trk_refill_sram(tk, win, t, is_la);
			v = (v << 7) | (UINT32)(b & 0x7FU);
			if (!(b & 0x80U)) break;
		}
	}
	return v;
}

/* Fast skip called WITH SRAM Bank 13 MAPPED! */
static void mid_trk_skip_sram(mid_trk_t *tk, UINT32 len)
{
	UINT32 pos = (tk->win_len != 0U) ? (tk->win_base + (UINT32)tk->win_idx) : tk->cur;
	UINT32 np  = pos + len;
	if (np >= tk->end)
	{
		tk->cur     = tk->end;
		tk->win_len = 0U;
		tk->win_idx = 0U;
		tk->active  = 0U;
		return;
	}
	if (tk->win_len != 0U && np < (tk->win_base + (UINT32)tk->win_len))
	{
		tk->win_idx = (UINT8)(np - tk->win_base);
	}
	else
	{
		tk->cur     = np;
		tk->win_len = 0U;
		tk->win_idx = 0U;
	}
}

static UINT32 mid_read_vlq(UINT8 t, UINT8 is_la)
{
	UINT32 v;
	mid_trk_t *tk;
	const UINT8 *win = is_la ? LA_WIN(t) : TRK_WIN(t);
	mid_map_sram();
	tk = is_la ? &MCTX->la_trk[t] : &MCTX->trk[t];
	v = mid_trk_vlq_sram(tk, win, t, is_la);
	mid_unmap_tf();
	return v;
}

static UINT16 rd16be(const UINT8 *p)
{
	return ((UINT16)p[0] << 8) | (UINT16)p[1];
}

static UINT32 rd32be(const UINT8 *p)
{
	return ((UINT32)p[0] << 24) | ((UINT32)p[1] << 16) | ((UINT32)p[2] << 8) | (UINT32)p[3];
}

static UINT8 s_ev_cnt;
static UINT8 s_use_pcm;

static void mid_flush_ev_batch(void)
{
	if (s_ev_cnt == 0U) return;
	mid_synth_batch_b(&SD_buffer[256], s_ev_cnt);
	s_ev_cnt = 0U;
}

/* Process all 0-delta events on track `t` (`mode`: 0=live synth, 1=look-ahead piano, 2=duration pre-scan) */
static void mid_fire_due_events(UINT8 t, UINT8 mode)
{
	UINT8 is_la = (UINT8)(mode != 0U);
	UINT8 guard = 128U;
	mid_trk_t *tk;
	const UINT8 *win = is_la ? LA_WIN(t) : TRK_WIN(t);

	tk = is_la ? &MCTX->la_trk[t] : &MCTX->trk[t];

	#define TRK_U8(dst) do { \
		if (tk->win_idx < tk->win_len) (dst) = win[tk->win_idx++]; \
		else                           (dst) = mid_trk_refill_sram(tk, win, t, is_la); \
	} while (0)

	while (guard--)
	{
		UINT8 st, cmd, ch, d1, d2;

		if (!tk->active || tk->rem_ticks != 0UL) break;

		TRK_U8(st);
		if (!tk->active) break;

		if (st < 0x80U)
		{
			d1 = st;
			st = tk->run_st;
			if (st < 0x80U)
			{
				tk->active = 0U;
				break;
			}
		}
		else
		{
			if (st < 0xF0U)
			{
				tk->run_st = st;
				TRK_U8(d1);
			}
			else
			{
				d1 = 0U;
			}
		}

		if (st == 0xFFU)
		{
			UINT8  mtype;
			UINT32 mlen;
			TRK_U8(mtype);
			mlen = mid_trk_vlq_sram(tk, win, t, is_la);
			if (mtype == 0x2FU)
			{
				tk->active = 0U;
				break;
			}
			if (mtype == 0x51U && mlen == 3UL)
			{
				UINT8 tb0, tb1, tb2;
				UINT32 usp;
				TRK_U8(tb0); TRK_U8(tb1); TRK_U8(tb2);
				usp = ((UINT32)tb0 << 16) | ((UINT32)tb1 << 8) | (UINT32)tb2;
				if (usp < 40000UL) usp = 40000UL;
				if (usp > 2500000UL) usp = 2500000UL;
				if (is_la) MCTX->la_us_per_qn = usp;
				else       MCTX->us_per_qn    = usp;
			}
			else if (mlen != 0UL)
			{
				mid_trk_skip_sram(tk, mlen);
			}
		}
		else if (st == 0xF0U || st == 0xF7U)
		{
			UINT32 slen = mid_trk_vlq_sram(tk, win, t, is_la);
			if (slen != 0UL)
				mid_trk_skip_sram(tk, slen);
		}
		else if (st < 0xF0U)
		{
			cmd = (UINT8)(st & 0xF0U);
			ch  = (UINT8)(st & 0x0FU);
			if (cmd == 0xC0U || cmd == 0xD0U)
			{
				if (mode == 0U && cmd == 0xC0U)
				{
					UINT8 *ep;
					if (s_ev_cnt >= 64U) { mid_unmap_tf(); mid_flush_ev_batch(); mid_map_sram(); }
					ep = &SD_buffer[256U + (UINT16)(s_ev_cnt << 2)];
					ep[0] = st; ep[1] = d1; ep[2] = 0U; ep[3] = 0U;
					s_ev_cnt++;
				}
			}
			else
			{
				TRK_U8(d2);
				if (mode == 0U && (cmd == 0x90U || cmd == 0x80U || cmd == 0xB0U || cmd == 0xE0U))
				{
					UINT8 *ep;
					if (s_ev_cnt >= 64U) { mid_unmap_tf(); mid_flush_ev_batch(); mid_map_sram(); }
					ep = &SD_buffer[256U + (UINT16)(s_ev_cnt << 2)];
					ep[0] = st; ep[1] = d1; ep[2] = d2; ep[3] = 0U;
					s_ev_cnt++;
				}
				else if (mode == 1U && ch != 9U && (cmd <= 0x90U || cmd == 0xB0U))
				{
					static const UINT8 c30_m[30] = {
						0U, 0x80U, 1U, 0x81U, 2U, 3U, 0x82U, 4U, 0x83U, 5U, 0x84U, 6U,
						7U, 0x85U, 8U, 0x86U, 9U, 10U, 0x87U, 11U, 0x88U, 12U, 0x89U, 13U,
						14U, 0x8AU, 15U, 0x8BU, 16U, 17U
					};
					static const UINT8 b8_m[8] = { 1U, 2U, 4U, 8U, 16U, 32U, 64U, 128U };
					UINT8 n_fold = d1;
					while (n_fold < 48U) n_fold = (UINT8)(n_fold + 12U);
					while (n_fold > 77U) n_fold = (UINT8)(n_fold - 12U);
					n_fold = (UINT8)(n_fold - 48U);
					if (cmd == 0x90U && d2 != 0U)
					{
						UINT8 prev_c = MCTX->la_note_cnt[n_fold];
						UINT8 k = c30_m[n_fold];
						if (prev_c < 15U) MCTX->la_note_cnt[n_fold] = (UINT8)(prev_c + 1U);
						if (prev_c == 0U)
						{
							if (k & 0x80U) { UINT8 bi = (UINT8)(k & 15U); ((UINT8 *)&MCTX->la_bm)[bi >> 3] |= b8_m[bi & 7U]; }
							else           { ((UINT8 *)&MCTX->la_wm)[k >> 3]  |= b8_m[k & 7U]; }
						}
					}
					else if (cmd == 0x80U || (cmd == 0x90U && d2 == 0U))
					{
						UINT8 prev_c = MCTX->la_note_cnt[n_fold];
						if (prev_c != 0U)
						{
							prev_c--;
							MCTX->la_note_cnt[n_fold] = prev_c;
							if (prev_c == 0U)
							{
								UINT8 k = c30_m[n_fold];
								if (k & 0x80U) { UINT8 bi = (UINT8)(k & 15U); ((UINT8 *)&MCTX->la_bm)[bi >> 3] &= (UINT8)~b8_m[bi & 7U]; }
								else           { ((UINT8 *)&MCTX->la_wm)[k >> 3]  &= (UINT8)~b8_m[k & 7U]; }
							}
						}
					}
					else if (cmd == 0xB0U && (d1 == 120U || d1 == 123U))
					{
						memset(MCTX->la_note_cnt, 0, 30U);
						MCTX->la_wm = 0UL;
						MCTX->la_bm = 0U;
					}
				}
			}
		}

		if (!tk->active) break;
		{
			UINT32 dt = mid_trk_vlq_sram(tk, win, t, is_la);
			if (!tk->active) break;
			tk->rem_ticks = dt;
			if (dt != 0UL) break;
		}
	}
	#undef TRK_U8

	if (tk->active && tk->rem_ticks == 0UL)
		tk->rem_ticks = 1UL;
}

/* MID_Q8_ZERO_DIV_STEPPER: Tempo-cached Q8 ticks/VBlank (0 per-frame 32-bit divisions!) */
static UINT32 s_mid_cached_usp[2];
static UINT16 s_mid_cached_ppqn;
static UINT16 s_mid_ticks_vbl_q8[2];
static UINT8  s_mid_q8_is_pkt[2];
static UINT8  s_mid_frac_q8[2];
static UINT8  s_mid_fast_ok[2];
static UINT8  s_mid_fast_ntrk;
static UINT16 s_mid_fast_acc[2];
#define MID_FAST_REM(idx) ((UINT16 *)(0xBF00U + ((UINT8)(idx) << 5)))

static void mid_reset_q8_lane(UINT8 idx)
{
	s_mid_cached_usp[idx]   = 0UL;
	s_mid_ticks_vbl_q8[idx] = 512U;
	s_mid_frac_q8[idx]      = 0U;
	s_mid_fast_ok[idx]      = 0U;
	s_mid_fast_acc[idx]     = 0U;
}

/* Advance multi-track sequencer by `vbls` GBC VBlanks (0 `__mulint(t, 20)` calls via pointer walk!) */
static void mid_advance_vblanks(UINT8 mode, UINT8 vbls)
{
	UINT8  is_la = (UINT8)(mode != 0U);
	UINT8  idx   = is_la ? 1U : 0U;
	UINT8  ntrk, t, any_act;
	UINT8  outer_guard = 32U;
	UINT16 ppqn;
	UINT32 usp, tot_q8, step_ticks;

	/* Ultra-fast WRAM countdown when tempo is cached & no track event falls due this VBlank (~260 MC!) */
	if (mode <= 1U && s_mid_fast_ok[idx] && s_mid_cached_usp[idx] != 0UL)
	{
		UINT16 st16;
		if (vbls <= 1U)
			tot_q8 = (UINT32)s_mid_frac_q8[idx] + (UINT32)s_mid_ticks_vbl_q8[idx];
		else
			tot_q8 = (UINT32)s_mid_frac_q8[idx] + ((UINT32)s_mid_ticks_vbl_q8[idx] * (UINT32)vbls);
		st16 = (UINT16)(tot_q8 >> 8);
		if (st16 <= 512U && (UINT16)(s_mid_fast_acc[idx] + st16) < 30000U)
		{
			UINT16 *rp = MID_FAST_REM(idx);
			UINT8 can_fast = 1U;
			mid_map_sram();
			for (t = 0U; t < s_mid_fast_ntrk; t++)
			{
				if (rp[t] != 0xFFFFU && rp[t] <= st16) { can_fast = 0U; break; }
			}
			if (can_fast)
			{
				s_mid_frac_q8[idx] = (UINT8)(tot_q8 & 0xFFU);
				if (st16 != 0U)
				{
					for (t = 0U; t < s_mid_fast_ntrk; t++)
						if (rp[t] != 0xFFFFU) rp[t] = (UINT16)(rp[t] - st16);
					s_mid_fast_acc[idx] = (UINT16)(s_mid_fast_acc[idx] + st16);
				}
				mid_unmap_tf();
				return;
			}
			mid_unmap_tf();
		}
	}

	mid_map_sram();
	ntrk = MCTX->ntrk;
	ppqn = MCTX->ppqn;
	if (s_mid_fast_ok[idx] && s_mid_fast_acc[idx] != 0U)
	{
		UINT32 acc32 = (UINT32)s_mid_fast_acc[idx];
		mid_trk_t *ftk = is_la ? MCTX->la_trk : MCTX->trk;
		for (t = 0U; t < ntrk; t++, ftk++)
		{
			if (ftk->active)
				ftk->rem_ticks = (ftk->rem_ticks > acc32) ? (ftk->rem_ticks - acc32) : 0UL;
		}
		s_mid_fast_acc[idx] = 0U;
	}
	s_mid_fast_ok[idx] = 0U;
	usp = is_la ? MCTX->la_us_per_qn : MCTX->us_per_qn;
	mid_unmap_tf();

	{
		UINT8 want_pkt = 0U;
		if (usp != s_mid_cached_usp[idx] || ppqn != s_mid_cached_ppqn || want_pkt != s_mid_q8_is_pkt[idx])
		{
			UINT32 t_div = (usp >> 2);
			UINT32 mult  = want_pkt ? 3000000UL : 1071552UL;
			UINT32 q8;
			if (t_div == 0UL) t_div = 1UL;
			q8 = (mult * (UINT32)(ppqn ? ppqn : 120U)) / t_div;
			if (q8 < 4UL) q8 = 4UL;
			if (q8 > 16384UL) q8 = 16384UL;
			s_mid_ticks_vbl_q8[idx] = (UINT16)q8;
			s_mid_cached_usp[idx]   = usp;
			s_mid_cached_ppqn       = ppqn;
			s_mid_q8_is_pkt[idx]    = want_pkt;
		}
	}

	if (mode == 3U)
		tot_q8 = (UINT32)s_mid_frac_q8[idx] + ((UINT32)s_mid_ticks_vbl_q8[idx] * 60UL);
	else if (vbls <= 1U)
		tot_q8 = (UINT32)s_mid_frac_q8[idx] + (UINT32)s_mid_ticks_vbl_q8[idx];
	else
		tot_q8 = (UINT32)s_mid_frac_q8[idx] + ((UINT32)s_mid_ticks_vbl_q8[idx] * (UINT32)vbls);
	s_mid_frac_q8[idx] = (UINT8)(tot_q8 & 0xFFU);
	step_ticks = (tot_q8 >> 8);

	(void)outer_guard;
	mid_map_sram();
	{
		UINT16 st16 = (step_ticks > 30000UL) ? 30000U : (UINT16)step_ticks;
		mid_trk_t *tk = is_la ? MCTX->la_trk : MCTX->trk;
		any_act = 0U;

		for (t = 0U; t < ntrk; t++, tk++)
		{
			UINT16 budget = st16;
			UINT8  t_guard = 24U;
			UINT8 *rb;
			if (!tk->active) continue;
			rb = (UINT8 *)&tk->rem_ticks;

			while (tk->active && t_guard-- != 0U)
			{
				if ((rb[2] | rb[3]) != 0U)
				{
					/* > 65,535 ticks away: single 32-bit subtract & done with this track! */
					tk->rem_ticks -= (UINT32)budget;
					budget = 0U;
					break;
				}
				{
					UINT16 r16 = *(UINT16 *)rb;
					if (r16 > budget)
					{
						*(UINT16 *)rb = (UINT16)(r16 - budget);
						budget = 0U;
						break;
					}
					budget = (UINT16)(budget - r16);
					*(UINT16 *)rb = 0U;
					mid_fire_due_events(t, mode);
				}
			}
			if (tk->active) any_act = 1U;
		}

		if (!any_act && !is_la)
			MCTX->all_done = 1U;
	}
	mid_unmap_tf();

	if (mode == 0U && s_ev_cnt != 0U)
		mid_flush_ev_batch();

	if (mode <= 1U)
	{
		mid_trk_t *stk;
		UINT16 *rp = MID_FAST_REM(idx);
		mid_map_sram();
		usp = is_la ? MCTX->la_us_per_qn : MCTX->us_per_qn;
		if (usp != s_mid_cached_usp[idx])
		{
			s_mid_cached_usp[idx] = 0UL;
			s_mid_fast_ok[idx]    = 0U;
		}
		else
		{
			s_mid_fast_ntrk = ntrk;
			stk = is_la ? MCTX->la_trk : MCTX->trk;
			for (t = 0U; t < ntrk; t++, stk++)
			{
				if (!stk->active) rp[t] = 0xFFFFU;
				else rp[t] = (stk->rem_ticks > 30000UL) ? 30000U : (UINT16)stk->rem_ticks;
			}
			s_mid_fast_acc[idx] = 0U;
			s_mid_fast_ok[idx]  = 1U;
		}
		mid_unmap_tf();
	}
}



/* Rewind all tracks to their initial MTrk data offsets (`is_la`: 0=main, 1=lookahead/prescan) */
static void mid_rewind_tracks(UINT8 ntrk, UINT8 is_la)
{
	UINT8 t;
	mid_reset_q8_lane(is_la ? 1U : 0U);
	mid_map_sram();
	if (is_la)
	{
		MCTX->la_us_per_qn   = 500000UL;
		MCTX->la_tick_acc_us = 0UL;
		MCTX->la_done        = 0U;
		MCTX->la_wm          = 0UL;
		MCTX->la_bm          = 0U;
		memset(MCTX->la_note_cnt, 0, 30U);
	}
	else
	{
		MCTX->us_per_qn      = 500000UL;
		MCTX->tick_acc_us    = 0UL;
		MCTX->all_done       = 0U;
		MCTX->elapsed_frames = 0U;
	}
	for (t = 0U; t < ntrk; t++)
	{
		mid_trk_t *tk = is_la ? &MCTX->la_trk[t] : &MCTX->trk[t];
		tk->cur       = MCTX->trk_starts[t];
		tk->end       = MCTX->trk_ends[t];
		tk->rem_ticks = 0UL;
		tk->win_base  = 0UL;
		tk->win_len   = 0U;
		tk->win_idx   = 0U;
		tk->run_st    = 0U;
		tk->active    = (MCTX->trk_starts[t] < MCTX->trk_ends[t]) ? 1U : 0U;
	}
	mid_unmap_tf();

	for (t = 0U; t < ntrk; t++)
	{
		UINT8 a;
		mid_map_sram();
		a = is_la ? MCTX->la_trk[t].active : MCTX->trk[t].active;
		mid_unmap_tf();
		if (a)
		{
			UINT32 dt0 = mid_read_vlq(t, is_la);
			mid_map_sram();
			if (is_la) MCTX->la_trk[t].rem_ticks = dt0;
			else       MCTX->trk[t].rem_ticks    = dt0;
			mid_unmap_tf();
		}
	}
}

/* Sync Style 5 Piano Roll 30-row look-ahead buffer when entering Piano style! */
/* O(1) Style 5 Piano Roll 30-row look-ahead sync: clones live track cursors directly (<3 frames at any timestamp!) */
static void mid_push_la_row(void)
{
	UINT32 wm;
	UINT16 bm;
	mid_map_sram();
	wm = MCTX->la_wm;
	bm = MCTX->la_bm;
	mid_unmap_tf();
	wav_viz_push_piano_mask_b(wm, bm);
}

static void mid_init_piano_roll(UINT8 ntrk)
{
	UINT8 t, f;
	wav_viz_clear_piano_b();

	/* 1. Flush any pending fast-lane countdown on main lane 0 so MCTX->trk[].rem_ticks is exact to the current tick! */
	mid_map_sram();
	if (s_mid_fast_ok[0] && s_mid_fast_acc[0] != 0U)
	{
		UINT32 acc32 = (UINT32)s_mid_fast_acc[0];
		for (t = 0U; t < ntrk; t++)
		{
			if (MCTX->trk[t].active)
				MCTX->trk[t].rem_ticks = (MCTX->trk[t].rem_ticks > acc32) ? (MCTX->trk[t].rem_ticks - acc32) : 0UL;
		}
		s_mid_fast_acc[0] = 0U;
	}
	s_mid_fast_ok[0] = 0U;

	/* 2. Clone live track cursors, 128B read-ahead windows, and tempo/Q8 accumulator into look-ahead lane 1! */
	memcpy(MCTX->la_trk, MCTX->trk, sizeof(mid_trk_t) * MID_MAX_TRKS);
	memcpy((void *)0xA800U, (const void *)0xA000U, 2048U);
	MCTX->la_us_per_qn   = MCTX->us_per_qn;
	MCTX->la_tick_acc_us = MCTX->tick_acc_us;
	MCTX->la_done        = MCTX->all_done;
	MCTX->la_wm          = 0UL;
	MCTX->la_bm          = 0U;
	memset(MCTX->la_note_cnt, 0, 30U);

	s_mid_cached_usp[1]   = s_mid_cached_usp[0];
	s_mid_ticks_vbl_q8[1] = s_mid_ticks_vbl_q8[0];
	s_mid_q8_is_pkt[1]    = 0U;
	s_mid_frac_q8[1]      = s_mid_frac_q8[0];
	s_mid_fast_ok[1]      = 0U;
	s_mid_fast_acc[1]     = 0U;

	/* Seed currently sounding melodic notes from synth voices if switching to Style 5 mid-song,
	   OR fire 0-tick initial Note-Ons when starting at t = 0! */
	for (t = 0U; t < ntrk; t++)
	{
		if (MCTX->la_trk[t].active && MCTX->la_trk[t].rem_ticks == 0UL)
			mid_fire_due_events(t, 1U);
	}
	mid_unmap_tf();

	/* 3. Pre-push 30 frames (t_now .. t_now + 29) so row 29 hits the piano keyline on the EXACT frame Ch1..Ch4 sound! */
	mid_push_la_row();
	for (f = 1U; f < 30U; f++)
	{
		mid_advance_vblanks(1U, 1U);
		mid_push_la_row();
	}
}

/* Parse SMF header (`MThd`), locate up to 16 `MTrk` chunks, cache <=20KB in SVBK, & compute duration! */
static UINT8 mid_open_and_parse(UINT32 *trk_starts, UINT32 *trk_ends, UINT8 *out_ntrk)
{
	UINT32 fsz, pos, hlen;
	UINT16 got = 0U, ntrks_hdr, div_raw, ppqn;
	UINT8  ntrk = 0U, in_sv = 0U;

	hw_set_page(A000Address_TF);
	fsz = f_size(&gfil);
	if (fsz < 22UL) return 0U;

	f_lseek_bank(&gfil, 0UL);
	if (f_read_bank(&gfil, SD_buffer, 14U, &got) != FR_OK || got < 14U)
		return 0U;
	if (memcmp(SD_buffer, "MThd", 4U) != 0)
		return 0U;

	hlen      = rd32be(&SD_buffer[4]);
	ntrks_hdr = rd16be(&SD_buffer[10]);
	div_raw   = rd16be(&SD_buffer[12]);
	if (hlen < 6UL) return 0U;

	if (div_raw & 0x8000U)
	{
		/* SMPTE frame division fallback */
		UINT8 fps = (UINT8)(-(INT8)(div_raw >> 8));
		UINT8 sub = (UINT8)(div_raw & 0xFFU);
		ppqn = (UINT16)((UINT16)(fps ? fps : 25U) * (UINT16)(sub ? sub : 4U));
	}
	else
	{
		ppqn = div_raw ? div_raw : 120U;
	}

	/* Scan MTrk chunk table */
	pos = 8UL + hlen;
	while (pos + 8UL <= fsz && ntrk < MID_MAX_TRKS && (UINT16)ntrk < ntrks_hdr)
	{
		UINT32 clen;
		hw_set_page(A000Address_TF);
		f_lseek_bank(&gfil, pos);
		if (f_read_bank(&gfil, SD_buffer, 8U, &got) != FR_OK || got < 8U)
			break;
		clen = rd32be(&SD_buffer[4]);
		pos += 8UL;
		if (memcmp(SD_buffer, "MTrk", 4U) == 0)
		{
			UINT32 tend = (pos + clen <= fsz) ? (pos + clen) : fsz;
			trk_starts[ntrk] = pos;
			trk_ends[ntrk]   = tend;
			ntrk++;
		}
		if (clen > fsz - pos) break;
		pos += clen;
	}
	if (ntrk == 0U) return 0U;

	/* Cache entire .MID up to 72 KB (SRAM 4..7 32KB + CGB SVBK 6..7 8KB + SRAM 26..29 32KB) -> 0 SD reads! */
	{
		UINT32 ram_cap = cgb_mode ? ((game_folder_total <= 256U) ? MID_RAM_TIER2 : MID_RAM_TIER1) : MID_RAM_TIER0;
		if (fsz <= ram_cap)
		{
			UINT32 loaded = 0UL;
			hw_set_page(A000Address_TF);
			f_lseek_bank(&gfil, 0UL);
			in_sv = 1U;
			while (loaded < fsz)
			{
				UINT16 ask = ((fsz - loaded) >= 512UL) ? 512U : (UINT16)(fsz - loaded);
				if (ask < 512U) memset(SD_buffer, 0, 512U);
				hw_set_page(A000Address_TF);
				if (f_read_bank(&gfil, SD_buffer, ask, &got) != FR_OK || got == 0U)
				{
					in_sv = 0U;
					break;
				}
				if (loaded < MID_RAM_TIER0 || loaded >= MID_RAM_TIER1)
				{
					UINT8  sbk = (loaded < MID_RAM_TIER0) ? (UINT8)(4U + (UINT8)(loaded >> 13))
					                                      : (UINT8)(26U + (UINT8)((loaded - MID_RAM_TIER1) >> 13));
					UINT16 soff = (UINT16)(loaded & 0x1FFFU);
					HW_BANK = sbk;
					hw_set_page(A000Address_SRAM);
					s4_copy_sd512((UINT8 *)(0xA000U + soff), SD_buffer);
					HW_BANK = 0U;
					hw_set_page(A000Address_TF);
				}
				else
				{
					UINT32 sp  = loaded - MID_RAM_TIER0;
					UINT8  bk  = (UINT8)(6U + (UINT8)(sp >> 12));
					UINT16 off = (UINT16)(sp & 0x0FFFU);
					mid_svbk_push512(bk, (UINT8 *)(0xD000U + off));
				}
				loaded += (UINT32)got;
			}
		}
	}

	mid_map_sram();
	memset(MCTX, 0, sizeof(mid_ctx_t));
	memcpy(MCTX->trk_starts, trk_starts, (UINT16)ntrk * 4U);
	memcpy(MCTX->trk_ends,   trk_ends,   (UINT16)ntrk * 4U);
	MCTX->file_sz   = fsz;
	MCTX->ppqn      = ppqn;
	MCTX->ntrk      = ntrk;
	MCTX->in_svbk   = in_sv;
	MCTX->us_per_qn = 500000UL;
	mid_unmap_tf();

	/* Exact tempo-aware duration pre-scan when in SVBK RAM (fast `< 35 ms`, capped at 36,000 frames = 10 min);
	   for large streamed >20 KB MIDIs, estimate cleanly from file byte density so open stays instant! */
	/* Fast exact tempo-aware duration scan (jumps in 2-second quanta, capped at 150 steps -> <8ms instant open!) */
	/* Fast exact tempo-aware duration scan (jumps in 2-second quanta, capped at 150 steps -> <8ms instant open!) */
	if (in_sv)
	{
		UINT16 sec_exact = mid_fast_ram_sec_b(trk_starts, trk_ends, ntrk, ppqn);
		mid_map_sram();
		MCTX->total_sec    = sec_exact;
		MCTX->total_frames = (sec_exact > 1000U) ? 60000U : (UINT16)(sec_exact * 60U);
		mid_unmap_tf();
	}
	else
	{
		UINT32 est_sec = fsz / 180UL;
		if (est_sec < 5UL) est_sec = 5UL;
		if (est_sec > 3600UL) est_sec = 3600UL;
		mid_map_sram();
		MCTX->total_sec    = (UINT16)est_sec;
		MCTX->total_frames = (UINT16)((est_sec > 1000UL) ? 60000U : (UINT16)(est_sec * 60UL));
		mid_unmap_tf();
	}

	*out_ntrk = ntrk;
	return 1U;
}

static void mid_start_active_engine(UINT8 ntrk)
{
	s_ev_cnt  = 0U;
		mid_synth_init_b();
	mid_rewind_tracks(ntrk, 0U);
	if (wav_viz_style == WAV_STYLE_PIANO)
		mid_init_piano_roll(ntrk);
}

static void mid_stop_active_engine(void)
{
	mid_synth_stop_b();
}

static void mid_close_all(void)
{
	mid_stop_active_engine();
	hw_set_page(A000Address_TF);
	f_close_bank(&gfil);
	wav_is_midi_mode = 0U;
}

UINT8 mid_play_file(UINT16 cur_entry_idx) __banked
{
	char   *track_name = (char *)(&s4_page_buf[1088]);
	UINT32 *trk_starts = (UINT32 *)(&s4_page_buf[1216]);
	UINT32 *trk_ends   = (UINT32 *)(&s4_page_buf[1280]);
	UINT16 pl_info[4];
	UINT8  tbuf[8];
	UINT8  local_bars[16];
	UINT8  local_title[48];
	UINT16 total_sec, total_frames, cur_sec, shown_sec, ef, last_vbl;
	UINT8  ntrk = 0U, paused, keys, cur_px, shown_px, tab_id, force_viz, i, in_sv, all_dn, px_div = 0U, loop_toast_rem = 0U, mwp_last_t, last_viz_t, wake_guard = 0U;

	tab_id = s6_scan_media ? 1U : 0U;

load_mid_track:
	music_chain_req = 0U;
	mid_stop_active_engine();

	hw_set_page(A000Address_SRAM);
	HW_BANK = (UINT8)(Folder_sram_bank + (UINT8)(cur_entry_idx >> 5));
	strncpy(track_name, (const char *)pFilename_buffer[cur_entry_idx & 31U].filename, 250U);
	track_name[250] = 0;
	hw_set_page(A000Address_TF);

	if (!mid_is_mid_name(track_name))
	{
		if (vgm_is_vgm_name(track_name))
		{
			wav_is_midi_mode = 0U;
			music_chain_req  = 1U; /* Hand off cleanly to WAV engine without stack recursion! */
			music_chain_idx  = cur_entry_idx;
			return 1U;
		}
		wav_is_midi_mode = 0U;
		return 0U;
	}

	wav_is_midi_mode = 1U;
	wav_scan_playlist_b(cur_entry_idx, pl_info);

	{
		extern void s6_resolve_open_name_b(UINT16 entry_idx, char *out_name) __banked;
		char *open_nm = (char *)(&s4_page_buf[1344]);
		s6_resolve_open_name_b(cur_entry_idx, open_nm);
		strcpy(currentpath_temp, currentpath);
		if (currentpath[1] != 0) strcat(currentpath_temp, "/");
		strcat(currentpath_temp, open_nm);
	}

	hw_set_page(A000Address_TF);
	if (f_open_bank(&gfil, currentpath_temp, FA_READ) != FR_OK)
	{
		wav_is_midi_mode = 0U;
		return 1U;
	}

	if (!mid_open_and_parse(trk_starts, trk_ends, &ntrk))
	{
		f_close_bank(&gfil);
		wav_is_midi_mode = 0U;
		return 1U;
	}

	{
		UINT8 cut = (UINT8)strlen(track_name);
		if (cut > 4U && track_name[cut - 4U] == '.') cut = (UINT8)(cut - 4U);
		else if (cut > 5U && track_name[cut - 5U] == '.') cut = (UINT8)(cut - 5U);
		if (cut > 46U) cut = 46U;
		memcpy(local_title, track_name, cut);
		local_title[cut] = 0U;
	}

	mid_map_sram();
	total_sec    = MCTX->total_sec;
	total_frames = MCTX->total_frames ? MCTX->total_frames : 60U;
	in_sv        = MCTX->in_svbk;
	memcpy(MCTX->title, local_title, 48U);
	mid_unmap_tf();

	/* If entire MIDI is cached in SVBK, close SD handle immediately for 100% 0-SD-bus operation! */
	if (in_sv)
	{
		hw_set_page(A000Address_TF);
		f_close_bank(&gfil);
	}

	for (i = 0U; i < 16U; i++) local_bars[i] = 1U;
	paused        = 0U;
	shown_px      = 0U;
	shown_sec     = 0U;
	wav_ui_paused = 0U;
	wav_ui_px     = 0U;
	wav_ui_sec    = 0U;
	force_viz     = 1U;

	wav_fmt_mmss_b(total_sec, tbuf);
	loop_toast_rem = 0U;
	if (!v8_mwp_active)
		s6_open_wav_atomic(tab_id, pl_info[0], pl_info[1], local_title, tbuf);
	else
		v8_music_wp_refresh_track_b(local_title, tbuf);

	mid_start_active_engine(ntrk);

	if (!v8_mwp_active) pad_take();
	last_vbl = sys_time;
	mwp_last_t = (UINT8)sys_time;
	last_viz_t = (UINT8)sys_time;

	while (1)
	{
		UINT32 live_wm = 0UL;
		UINT16 live_bm = 0U;

		keys = pad_take();
		if (v8_mwp_active)
		{
			if ((keys || joypad()) && !v8_music_wp_is_waking_b())
			{
				wav_ui_paused = paused;
				wav_ui_px     = shown_px;
				wav_ui_sec    = shown_sec;
				v8_music_wp_begin_wake_b();
				pad_take();
				keys = 0U;
			}
		}
		else if (wake_guard)
		{
			if (joypad() != 0U)
			{
				keys = 0U;
			}
			else
			{
				wake_guard = 0U;
				pad_take();
				keys = 0U;
			}
			v8_mwp_idle_frames = 0U;
			mwp_last_t         = (UINT8)sys_time;
		}
		else if (keys || joypad() || paused)
		{
			v8_mwp_idle_frames = 0U;
			mwp_last_t      = (UINT8)sys_time;
		}
		else if (v8_music_wp_can_enter_b())
		{
			UINT16 ilim = wp_idle_threshold_frames();
			if (ilim != 0U)
			{
				UINT8 dt = (UINT8)((UINT8)sys_time - mwp_last_t);
				if (dt != 0U) mwp_last_t = (UINT8)sys_time;
				if (dt > 16U) dt = 1U;
				v8_mwp_idle_frames = (UINT16)(v8_mwp_idle_frames + dt);
				if (v8_mwp_idle_frames >= ilim)
				{
					v8_mwp_idle_frames = 0U;
					if (loop_toast_rem != 0U)
					{
						loop_toast_rem = 0U;
						v8_draw_loop_toast_b(0xFFU, tbuf);
					}
					wav_ui_paused = paused;
					wav_ui_px     = shown_px;
					wav_ui_sec    = shown_sec;
					v8_music_wp_begin_enter_b();
					pad_take();
					keys = 0U;
				}
			}
		}

		if (!v8_mwp_active && keys)
		{
			if (keys & J_B)
			{
				mid_close_all();
				return 1U;
			}
			if (keys & J_A)
			{
				paused ^= 1U;
				wav_ui_paused = paused;
				force_viz     = 1U;
				if (paused)
				{
					mid_synth_pause_b(1U);
					s6_place_music_sprites(1U, (UINT8)(12U + (shown_px > 132U ? 132U : shown_px)));
					s4_update_bottom_bar(WAV_CUR_BAR_MODE(1U), pl_info[0], pl_info[1]);
				}
				else
				{
					mid_map_sram(); all_dn = MCTX->all_done; mid_unmap_tf();
					if (all_dn)
					{
						shown_px   = 0U;
						shown_sec  = 0U;
						wav_ui_px  = 0U;
						wav_ui_sec = 0U;
						mid_start_active_engine(ntrk);
						wav_draw_elapsed_b(0U);
						wav_step_progress_b(0U, 0xFFU, 0U);
					}
					else
					{
						mid_synth_pause_b(0U);
					}
					last_vbl = sys_time;
					last_viz_t = (UINT8)sys_time;
					s6_place_music_sprites(0U, (UINT8)(12U + (shown_px > 132U ? 132U : shown_px)));
					s4_update_bottom_bar(WAV_CUR_BAR_MODE(0U), pl_info[0], pl_info[1]);
				}
				continue;
			}
			if (keys & J_SELECT)
			{
				wav_viz_style = (UINT8)((wav_viz_style + 1U) % WAV_STYLE_COUNT);
			L_mid_live_sw:
				wav_ui_paused = paused;
				wav_ui_px     = shown_px;
				wav_ui_sec    = shown_sec;
				if (cgb_mode) v8_switch_viz_live_cgb_b(pl_info[0], pl_info[1], local_title, tbuf);
				else          s6_open_wav_atomic(tab_id, pl_info[0], pl_info[1], local_title, tbuf);
				if (wav_viz_style == WAV_STYLE_PIANO)
					mid_init_piano_roll(ntrk);
				if ((UINT16)(sys_time - last_vbl) > 1U) last_vbl = (UINT16)(sys_time - 1U);
				last_viz_t = (UINT8)sys_time;
				force_viz  = 1U;
				continue;
			}
			if (keys & (J_LEFT | J_RIGHT))
			{
				if (wav_viz_style == WAV_STYLE_CASSETTE)
				{
					if (keys & J_RIGHT)
						wav_cas_era = (UINT8)((wav_cas_era + 1U) % 6U);
					else
						wav_cas_era = (wav_cas_era == 0U) ? 5U : (UINT8)(wav_cas_era - 1U);
					goto L_mid_live_sw;
				}
				else
				{
					if (keys & J_RIGHT)
						wav_viz_pal = (UINT8)((wav_viz_pal + 1U) % 6U);
					else
						wav_viz_pal = (wav_viz_pal == 0U) ? 5U : (UINT8)(wav_viz_pal - 1U);
					wav_viz_apply_pal_vbl_b();
				}
				continue;
			}
			if (keys & J_START)
			{
				wav_loop_mode  = (UINT8)((wav_loop_mode + 1U) % WAV_LOOP_COUNT);
				loop_toast_rem = 75U;
				v8_draw_loop_toast_b(wav_loop_mode, tbuf);
				continue;
			}
			if (keys & (J_UP | J_DOWN))
			{
				v8_mwp_idle_frames = 0U;
				if (pl_info[1] > 1U)
				{
					mid_stop_active_engine();
					if (!in_sv) { hw_set_page(A000Address_TF); f_close_bank(&gfil); }
					cur_entry_idx = (keys & J_UP) ? pl_info[2] : pl_info[3];
					goto load_mid_track;
				}
				paused        = 0U;
				wav_ui_paused = 0U;
				shown_px      = 0U; wav_ui_px  = 0U;
				shown_sec     = 0U; wav_ui_sec = 0U;
				mid_stop_active_engine();
				mid_start_active_engine(ntrk);
				wav_draw_elapsed_b(0U);
				wav_step_progress_b(0U, 0xFFU, 0U);
				s4_update_bottom_bar(WAV_CUR_BAR_MODE(0U), pl_info[0], pl_info[1]);
				last_vbl  = sys_time;
				force_viz = 1U;
				continue;
			}
		}

		if (!paused)
		{
			UINT16 now_vbl = sys_time;
			UINT16 dv = (UINT16)(now_vbl - last_vbl);
			UINT8  steps_v, sv_i;
			if (dv >= 0x8000U) { last_vbl = now_vbl; dv = 0U; }
			steps_v  = (dv > 16U) ? 16U : (UINT8)dv;
			last_vbl = (UINT16)(last_vbl + steps_v);

			if (steps_v != 0U) mid_advance_vblanks(0U, steps_v);
			mid_map_sram();
			if (steps_v != 0U && !MCTX->all_done && MCTX->elapsed_frames < 65000U)
				MCTX->elapsed_frames = (UINT16)(MCTX->elapsed_frames + steps_v);
			ef     = MCTX->elapsed_frames;
			all_dn = MCTX->all_done;
			mid_unmap_tf();
			if (steps_v != 0U)
			{
				UINT8 env_n = (steps_v > 2U) ? 2U : steps_v;
				if (wav_viz_style == WAV_STYLE_PIANO && !v8_mwp_active)
				{
					for (sv_i = 0U; sv_i < env_n; sv_i++)
						mid_synth_tick_60hz_b(NULL, NULL, NULL);
					for (sv_i = 0U; sv_i < steps_v; sv_i++)
					{
						mid_advance_vblanks(1U, 1U);
						mid_push_la_row();
					}
				}
				else
				{
					for (sv_i = 0U; sv_i < env_n; sv_i++)
						mid_synth_tick_60hz_b((!v8_mwp_active && (UINT8)(sv_i + 1U) == env_n) ? local_bars : NULL, NULL, NULL);
				}
			}
		}
		else
		{
			last_vbl = sys_time;
			for (i = 0U; i < 16U; i++) local_bars[i] = 1U;
			mid_map_sram();
			ef     = MCTX->elapsed_frames;
			all_dn = MCTX->all_done;
			mid_unmap_tf();
		}

		if (v8_mwp_active)
		{
			wav_ui_paused = paused;
			if (v8_music_wp_need_prog_b())
			{
				UINT16 clamped_f = (ef > total_frames) ? total_frames : ef;
				wav_ui_px  = (UINT8)(((UINT32)clamped_f * 133UL) / (UINT32)total_frames);
				cur_sec    = (UINT16)(ef / 60U);
				if (cur_sec > total_sec) cur_sec = total_sec;
				wav_ui_sec = cur_sec;
			}

			(void)v8_music_wp_prep_b(tbuf);
			if (v8_music_wp_vbl_b(pl_info[0], pl_info[1]))
			{
				if (wav_viz_style == WAV_STYLE_PIANO)
					mid_init_piano_roll(ntrk);
				shown_px           = v8_mwp_staged_px;
				wav_ui_px          = shown_px;
				shown_sec          = v8_mwp_staged_sec;
				wav_ui_sec         = shown_sec;
				wav_reset_elapsed_cache_b();
				px_div             = 17U;
				force_viz          = 1U;
				loop_toast_rem     = 0U;
				v8_mwp_idle_frames = 0U;
				mwp_last_t         = (UINT8)sys_time;
				pad_take();
				wake_guard         = (joypad() != 0U) ? 1U : 0U;
			}
		}
		else
		{

			/* Render visualizer tiles, then (in PCM mode) use remaining scanlines before LY=144
			   — or the 2nd frame's active scanlines if 5-voice tutti crossed LY=146 — to pump a 2nd super-frame
			   (12.0 pkts / 2 VBlanks > 11.43 pkts consumed -> ZERO wasted spin & ZERO underruns ever!) */
			{
				UINT8 vdt = (UINT8)((UINT8)sys_time - last_viz_t);
				last_viz_t = (UINT8)sys_time;
				wav_viz_dv = force_viz ? 1U : ((vdt == 0U) ? 1U : ((vdt > 24U) ? 24U : vdt));
			}
			UINT8 span_info = wav_viz_prepare_frame_b(local_bars, paused, shown_px, 0U, 0U, 0U);
			force_viz = 0U;
			if (!paused)
			{
				UINT16 dv2 = (UINT16)(sys_time - last_vbl);
				if (dv2 != 0U && dv2 < 0x8000U)
				{
					UINT8 st2 = (dv2 > 4U) ? 4U : (UINT8)dv2;
					last_vbl = (UINT16)(last_vbl + st2);
					mid_advance_vblanks(0U, st2);
					mid_map_sram();
					if (!MCTX->all_done && MCTX->elapsed_frames < 65000U)
						MCTX->elapsed_frames = (UINT16)(MCTX->elapsed_frames + st2);
					ef     = MCTX->elapsed_frames;
					all_dn = MCTX->all_done;
					mid_unmap_tf();
					if (wav_viz_style == WAV_STYLE_PIANO && !v8_mwp_active)
					{
						UINT8 k2;
						mid_synth_tick_60hz_b(NULL, NULL, NULL);
						for (k2 = 0U; k2 < st2; k2++)
						{
							mid_advance_vblanks(1U, 1U);
							mid_push_la_row();
						}
					}
					else
					{
						mid_synth_tick_60hz_b(NULL, NULL, NULL);
					}
				}
			}
			wav_viz_commit_16col_b((UINT8)(span_info >> 4), (UINT8)(span_info & 15U));

			px_div++;
			if (px_div >= 18U || all_dn || force_viz)
			{
				UINT16 clamped_f = (ef > total_frames) ? total_frames : ef;
				px_div = 0U;
				cur_px = (UINT8)(((UINT32)clamped_f * 133UL) / (UINT32)total_frames);
				if (cur_px != shown_px)
				{
					wav_step_progress_b(cur_px, shown_px, paused);
					shown_px  = cur_px;
					wav_ui_px = cur_px;
				}
			}
			if (ef >= (UINT16)((shown_sec + 1U) * 60U) && shown_sec < total_sec)
			{
				cur_sec = (UINT16)(shown_sec + 1U);
				while (ef >= (UINT16)((cur_sec + 1U) * 60U) && cur_sec < total_sec) cur_sec++;
				shown_sec  = cur_sec;
				wav_ui_sec = cur_sec;
				wav_draw_elapsed_b(cur_sec);
			}
			if (loop_toast_rem != 0U)
			{
				loop_toast_rem--;
				if (loop_toast_rem == 0U)
					v8_draw_loop_toast_b(0xFFU, tbuf);
			}
		}

		if (!paused && all_dn)
		{
			mid_stop_active_engine();
			if (wav_loop_mode == WAV_LOOP_ONE ||
			    (wav_loop_mode == WAV_LOOP_LIST && (pl_info[1] <= 1U || pl_info[3] == cur_entry_idx)))
			{
				shown_px   = 0U; wav_ui_px  = 0U;
				shown_sec  = 0U; wav_ui_sec = 0U;
				mid_start_active_engine(ntrk);
				if (!v8_mwp_active)
				{
					wav_draw_elapsed_b(0U);
					wav_step_progress_b(0U, 0xFFU, 0U);
					force_viz = 1U;
				}
				last_vbl = sys_time;
				continue;
			}
			if (wav_loop_mode == WAV_LOOP_LIST && pl_info[1] > 1U && pl_info[3] != cur_entry_idx)
			{
				v8_music_wp_sync_track_b(tbuf, pl_info[0], pl_info[1], 0U);
				if (!in_sv) { hw_set_page(A000Address_TF); f_close_bank(&gfil); }
				cur_entry_idx = pl_info[3];
				goto load_mid_track;
			}
			/* WAV_LOOP_STOP: keep gfil OPEN if !in_sv so [A] replays immediately from 00:00! */
			paused        = 1U;
			wav_ui_paused = 1U;
			shown_px      = 133U; wav_ui_px  = 133U;
			shown_sec     = total_sec; wav_ui_sec = total_sec;
			for (i = 0U; i < 16U; i++) local_bars[i] = 1U;
			if (v8_mwp_active)
			{
				v8_music_wp_sync_track_b(tbuf, pl_info[0], pl_info[1], 1U);
				pad_take();
			}
			s4_update_bottom_bar(WAV_CUR_BAR_MODE(1U), pl_info[0], pl_info[1]);
			wav_draw_elapsed_b(total_sec);
			wav_step_progress_b(133U, 0xFFU, 1U);
			force_viz = 1U;
		}
	}
}
