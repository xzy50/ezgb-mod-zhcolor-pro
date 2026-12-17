/* ============================================================================
   wavplay_hdr.c  -  Bank 46 WAV Header Parser (Crystal-Locked 4kHz..21.8kHz),
                     Search-Aware Playlist, Flicker-Free Progress UI &
                     Clean-Room SM83 Noise-Shaped Ch3 Packetizer (v7.6)
   ========================================================================== */

#include <gb/gb.h>
#include <string.h>

#pragma bank 46

#include "ezgb_hw.h"
#include "main.h"
#include "ui_zh.h"
#include "s4_assets.h"
#include "ezcfg.h"
#include "wavplay_viz.h"
#include "midplay.h"

extern UINT8  SD_buffer[0x200];
extern UINT8  cgb_mode;
extern UINT8  s4_page_buf[1808];
extern FM_FILE_FS *pFilename_buffer;
extern UINT16 game_folder_total;

static UINT16 rd16le(const UINT8 *p)
{
	return (UINT16)p[0] | ((UINT16)p[1] << 8);
}

static UINT32 rd32le(const UINT8 *p)
{
	return (UINT32)p[0] | ((UINT32)p[1] << 8) | ((UINT32)p[2] << 16) | ((UINT32)p[3] << 24);
}

#include "vgmplay.h"

void wav_fmt_mmss_b(UINT16 sec, UINT8 *out6) __banked
{
	UINT8 mm = (UINT8)(sec / 60U);
	UINT8 ss = (UINT8)(sec % 60U);
	if (mm > 99U) mm = 99U;
	out6[0] = (UINT8)('0' + (UINT8)(mm / 10U));
	out6[1] = (UINT8)('0' + (UINT8)(mm % 10U));
	out6[2] = ':';
	out6[3] = (UINT8)('0' + (UINT8)(ss / 10U));
	out6[4] = (UINT8)('0' + (UINT8)(ss % 10U));
	out6[5] = 0U;
}

static UINT8 s_prev_sec_hi = 0xFFU;

void wav_reset_elapsed_cache_b(void) __banked
{
	s_prev_sec_hi = 0xFFU;
}

void wav_draw_elapsed_b(UINT16 sec) __banked
{
	UINT8 *tbuf = &s4_page_buf[1632];
	UINT8 *ebuf = &s4_page_buf[1640];
	UINT8 i, r, xr, col, sh, inv, gb;

	wav_fmt_mmss_b(sec, tbuf);
	memset(ebuf, 0, 50U);
	for (i = 0U; i < 5U; i++)
	{
		xr  = (UINT8)(4U + (UINT8)(i * 6U));
		col = (UINT8)(xr >> 3);
		sh  = (UINT8)(xr & 7U);
		inv = (UINT8)(8U - sh);
		for (r = 0U; r < 10U; r++)
		{
			gb = S4_ASC10[(UINT16)(tbuf[i] - 0x20U) * 10U + r];
			if (!gb) continue;
			ebuf[(UINT8)(r * 5U + col)] |= (UINT8)(gb >> sh);
			if (sh && (UINT8)(col + 1U) < 5U)
				ebuf[(UINT8)(r * 5U + col + 1U)] |= (UINT8)(gb << inv);
		}
	}
	{
		UINT8 sec_hi = (UINT8)(sec / 10U);
		UINT8 full_draw = (UINT8)(sec <= 1U || sec_hi != s_prev_sec_hi);
		s_prev_sec_hi = sec_hi;
		for (r = 0U; r < 10U; r++)
		{
			const UINT8 *sr = &ebuf[(UINT8)(r * 5U)];
			UINT8 py = (UINT8)(114U + r);
			UINT8 m4 = (UINT8)(sr[4] & 0xC0U);
			if (full_draw)
			{
				UINT8 m0 = (UINT8)(sr[0] & 0x0FU);
				s4_rmw_tile_xy(1U, py, 0xF0U, m0,    m0);
				s4_rmw_tile_xy(2U, py, 0x00U, sr[1], sr[1]);
				s4_rmw_tile_xy(3U, py, 0x00U, sr[2], sr[2]);
			}
			s4_rmw_tile_xy(4U, py, 0x00U, sr[3], sr[3]);
			s4_rmw_tile_xy(5U, py, 0x3FU, m4,    m4);
		}
	}
}

/* Flicker-free per-pixel incremental progress bar (unmasks WAV screen on initial 0xFF init!) */
void wav_step_progress_b(UINT8 px, UINT8 prev_px, UINT8 paused) __banked
{
	UINT8 knob_x;
	UINT8 is_framed = (UINT8)(wav_viz_style == WAV_STYLE_CASSETTE || wav_viz_style == WAV_STYLE_PIANO);

	if (px > 133U) px = 133U;
	knob_x = (UINT8)(12U + px);
	if (knob_x > 144U) knob_x = 144U;

	if (is_framed)
	{
		UINT8 dark_let = (UINT8)(wav_viz_style == WAV_STYLE_CASSETTE && wav_cas_era == 2U);
		UINT8 bf = dark_let ? 3U : 2U;
		UINT8 bh = dark_let ? 2U : 1U;
		UINT8 tr_in = (cfg_theme == 1U) ? 0U : bh;
		if (prev_px == 0xFFU || px < prev_px)
		{
			s4_fill_rect(12U, 105U, 147U, 108U, bf);
			s4_fill_rect(13U, 106U, 146U, 107U, tr_in);
			if (px > 0U)
			{
				UINT8 x1 = (UINT8)(12U + px);
				s4_fill_rect(12U, 105U, x1, 108U, bf);
				s4_hline(13U, x1, 106U, bh);
			}
		}
		else if (px > prev_px)
		{
			UINT8 x0 = (UINT8)(12U + (prev_px ? prev_px : 1U));
			UINT8 x1 = (UINT8)(12U + px);
			s4_fill_rect(x0, 105U, x1, 108U, bf);
			s4_hline(x0, x1, 106U, bh);
		}
	}
	else
	{
		if (prev_px == 0xFFU || px < prev_px)
		{
			s4_fill_rect(12U, 105U, 147U, 108U, 1U);
			if (px > 0U)
			{
				UINT8 x1 = (UINT8)(13U + px);
				if (x1 > 147U) x1 = 147U;
				s4_hline(13U, x1, 105U, 2U);
				s4_fill_rect(13U, 106U, x1, 108U, 3U);
			}
		}
		else if (px > prev_px)
		{
			UINT8 x0 = (UINT8)(13U + prev_px);
			UINT8 x1 = (UINT8)(13U + px);
			if (x1 > 147U) x1 = 147U;
			s4_hline(x0, x1, 105U, 2U);
			s4_fill_rect(x0, 106U, x1, 108U, 3U);
		}
	}

	s6_place_music_sprites(paused, knob_x);
}


void wav_scan_playlist_b(UINT16 cur_entry, UINT16 *out4) __banked
{
	UINT16 v, vtot = VIEW_TOTAL;
	UINT16 i, total = 0U, ord = 1U, first_w = cur_entry, last_w = cur_entry;
	UINT16 prev_w = cur_entry, next_w = cur_entry;
	UINT8 seen_cur = 0U;

	for (v = 0U; v < vtot; v++)
	{
		i = s6_real_idx(v);
		hw_set_page(A000Address_SRAM);
		HW_BANK = (UINT8)(Folder_sram_bank + (UINT8)(i >> 5));
		if (pFilename_buffer[i & 31U].fattrib == AM_DIR) continue;
		if (vgm_is_vgm_name((const char *)pFilename_buffer[i & 31U].filename) ||
		    mid_is_mid_name((const char *)pFilename_buffer[i & 31U].filename))
		{
			if (total == 0U) first_w = i;
			if (i == cur_entry)
			{
				ord = (UINT16)(total + 1U);
				prev_w = (total > 0U) ? last_w : cur_entry;
				seen_cur = 1U;
			}
			else if (seen_cur && next_w == cur_entry)
			{
				next_w = i;
			}
			last_w = i;
			total++;
		}
	}
	if (total > 1U)
	{
		if (cur_entry == first_w) prev_w = last_w;
		if (next_w == cur_entry)  next_w = first_w;
	}
	hw_set_page(A000Address_TF);
	out4[0] = ord;
	out4[1] = total ? total : 1U;
	out4[2] = prev_w;
	out4[3] = next_w;
}
