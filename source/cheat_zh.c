/* ============================================================================
   cheat_zh.c  -  EZ-Flash Junior v6.4 Cheat Parser & Zero-Flicker UI (Bank 44)
   - Dedicated Bank 44 + SRAM Bank 16 (0xAE00..0xBFFF, 4.5 KB unused tail):
     * 0 bytes permanent WRAM added (preserves full 1,507 B SM83 hardware stack!)
   - Supports /CHEATS/<stem>.cht (and /CHEATS/<rom_name>.cht), auto-detecting
     UTF-8 (with/without BOM) & GBK/CP936, supporting both "中文名称 = 码1+码2"
     and Libretro/RetroArch cheatN_desc / cheatN_code / cheatN_enable formats.
   - Supports Game Genie (XXX-YYY-ZZZ / XXX-YYY) + GameShark (01/80/90..97).
   - Zero-flicker popup UI inside unchanged x=16..143, y=24..113 rounded card,
     with START smart global Enable-All / Disable-All across all pages & marquee.
   ========================================================================== */

#include <gb/gb.h>
#include <string.h>

#pragma bank 44

#include "ezgb_hw.h"
#include "main.h"
#include "ff.h"
#include "SD_operate.h"
#include "Bank_fun.h"
#include "ezcfg.h"
#include "ui_zh.h"
#include "zh_str.h"
#include "s4_assets.h"
#include "cheat_zh.h"
#include "cheat_priv.h"

extern FATFS EZcardFs;
extern FIL gfil;
extern UINT8 SD_buffer[0x200];
extern UINT16 ROMBankCount_real;
extern UINT8 Header_Checksum;
extern UINT8 m_iROMSize;
extern enum CartridgeTypes m_Type;
extern UINT8 s4_page_buf[1808];
extern UINT8 zh_gbuf[24];
extern UINT8 cgb_mode;
extern UINT8 cp_u2o_str(const WCHAR *wsrc, UINT8 *dst);
extern UINT8 zh_punct_in(UINT8 c1, UINT8 c2);

static void cht_map_sram(void)
{
	HW_BANK = CHT_SRAM_BANK;
	hw_set_page(A000Address_SRAM);
}

static void cht_map_titles(void)
{
	HW_BANK = CHT_TITLE_SRAM_BANK;
	hw_set_page(A000Address_SRAM);
}

static void cht_unmap_tf(void)
{
	HW_BANK = 0U;
	hw_set_page(A000Address_TF);
}

static void cht_stash_sram30(UINT16 dst_sram, const void *src, UINT16 len)
{
	HW_BANK = S6_UI_SRAM_BANK;
	hw_set_page(A000Address_SRAM);
	memcpy((void *)dst_sram, src, len);
	cht_unmap_tf();
}

static UINT8 cht_up(UINT8 c)
{
	return (c >= 'a' && c <= 'z') ? (UINT8)(c - 0x20U) : c;
}

static UINT8 cht_hex_nib(UINT8 c)
{
	if (c >= '0' && c <= '9') return (UINT8)(c - '0');
	if (c >= 'A' && c <= 'F') return (UINT8)(c - 'A' + 10U);
	if (c >= 'a' && c <= 'f') return (UINT8)(c - 'a' + 10U);
	return 0xFFU;
}

/* Extract bare filename & stem (without .gb / .gbc) into WRAM dst_base / dst_stem */
static void cht_extract_stem(const char *rom_name, char *dst_base, char *dst_stem)
{
	const char *p = rom_name;
	const char *base = rom_name;
	UINT8 n, cut;

	while (*p)
	{
		if (*p == '/') base = p + 1;
		p++;
	}
	strncpy(dst_base, base, 148U);
	dst_base[148] = 0;

	strcpy(dst_stem, dst_base);
	n = (UINT8)strlen(dst_stem);
	cut = n;
	if (n > 4U && dst_stem[n - 4U] == '.' &&
	    cht_up((UINT8)dst_stem[n - 3U]) == 'G' &&
	    cht_up((UINT8)dst_stem[n - 2U]) == 'B' &&
	    cht_up((UINT8)dst_stem[n - 1U]) == 'C')
	{
		cut = (UINT8)(n - 4U);
	}
	else if (n > 3U && dst_stem[n - 3U] == '.' &&
	         cht_up((UINT8)dst_stem[n - 2U]) == 'G' &&
	         cht_up((UINT8)dst_stem[n - 1U]) == 'B')
	{
		cut = (UINT8)(n - 3U);
	}
	dst_stem[cut] = 0;
}

void cht_extract_stem_b(const char *rom_name, char *dst_base, char *dst_stem) __banked
{
	cht_extract_stem(rom_name, dst_base, dst_stem);
}

static UINT8 cht_mask_get(const UINT8 *m4, UINT8 idx)
{
	return (UINT8)((m4[idx >> 3] >> (idx & 7U)) & 1U);
}

static void cht_mask_set(UINT8 *m4, UINT8 idx, UINT8 on)
{
	if (on) m4[idx >> 3] |= (UINT8)(1U << (idx & 7U));
	else    m4[idx >> 3] &= (UINT8)(~(1U << (idx & 7U)));
}

static UINT8 cht_count_enabled_sram(void)
{
	UINT8 i, n, cnt = 0U;
	UINT8 m16[CHT_MASK_BYTES];
	cht_map_sram();
	if (!CHT_HDR_PTR->has_file) { cht_unmap_tf(); return 0U; }
	n = CHT_HDR_PTR->item_cnt;
	memcpy(m16, CHT_HDR_PTR->en_mask, CHT_MASK_BYTES);
	cht_unmap_tf();
	for (i = 0U; i < n; i++)
		if (cht_mask_get(m16, i)) cnt++;
	return cnt;
}

/* ----------------------------------------------------------------------------
   Toggle Persistence: /SAVER/<stem>.chc (8 bytes: 'C','H','C', cnt, m0..m3)
   ---------------------------------------------------------------------------- */
static void cht_build_chc_path(const char *stem_wram, char *path_wram)
{
	strcpy(path_wram, "/SAVER/");
	strncat(path_wram, stem_wram, 138U);
	strcat(path_wram, ".chc");
}

static UINT8 cht_load_chc(const char *stem_wram, UINT8 *out_m16)
{
	char *pbuf = (char *)&s4_page_buf[1280];
	UINT8 *rbuf = &s4_page_buf[1440];
	UINT16 got = 0U;

	cht_build_chc_path(stem_wram, pbuf);
	cht_unmap_tf();
	if (f_open_bank(&gfil, pbuf, FA_READ) != FR_OK)
		return 0U;
	memset(rbuf, 0, 20U);
	f_read_bank(&gfil, rbuf, 20U, &got);
	f_close_bank(&gfil);
	if ((got == 20U || got == 8U) && rbuf[0] == 'C' && rbuf[1] == 'H' && rbuf[2] == 'C')
	{
		memset(out_m16, 0, CHT_MASK_BYTES);
		memcpy(out_m16, &rbuf[4], (got == 20U) ? CHT_MASK_BYTES : 4U);
		return 1U;
	}
	return 0U;
}

UINT8 cht_load_chc_b(const char *stem_wram, UINT8 *out_m4) __banked
{
	return cht_load_chc(stem_wram, out_m4);
}

extern UINT8 cfg_dry;
static void cht_save_chc(void)
{
	char *stem_w = (char *)&s4_page_buf[1120];
	char *pbuf   = (char *)&s4_page_buf[1280];
	UINT8 *wbuf  = &s4_page_buf[1440];
	UINT16 bw = 0U;
	UINT8 i;

	cht_map_sram();
	if (CHT_HDR_PTR->magic0 != 0xC5U || CHT_HDR_PTR->magic1 != 0x90U ||
	    CHT_HDR_PTR->has_file > 1U   || CHT_HDR_PTR->item_cnt > CHT_MAX_ITEMS)
	{
		CHT_HDR_PTR->magic0 = 0U;
		CHT_HDR_PTR->magic1 = 0U;
		CHT_HDR_PTR->has_file = 0U;
		CHT_HDR_PTR->dirty_cfg = 0U;
		cht_unmap_tf();
		return;
	}
	if (CHT_HDR_PTR->has_file != 1U || CHT_HDR_PTR->dirty_cfg != 1U || CHT_HDR_PTR->item_cnt == 0U)
	{
		CHT_HDR_PTR->dirty_cfg = 0U;
		cht_unmap_tf();
		return;
	}
	memcpy(stem_w, CHT_HDR_PTR->stem, 149U);
	stem_w[149] = 0;
	if (stem_w[0] == 0 || (UINT8)stem_w[0] == 0xFFU)
	{
		CHT_HDR_PTR->dirty_cfg = 0U;
		cht_unmap_tf();
		return;
	}
	for (i = 0U; i < 149U && stem_w[i]; i++)
	{
		UINT8 c = (UINT8)stem_w[i];
		if (c < 0x20U || c == '/' || c == '\\' || c == 0xFFU)
		{
			CHT_HDR_PTR->dirty_cfg = 0U;
			cht_unmap_tf();
			return;
		}
	}
	wbuf[0] = 'C'; wbuf[1] = 'H'; wbuf[2] = 'C';
	wbuf[3] = CHT_HDR_PTR->item_cnt;
	memcpy(&wbuf[4], CHT_HDR_PTR->en_mask, CHT_MASK_BYTES);
	CHT_HDR_PTR->dirty_cfg = 0U;
	cht_unmap_tf();

	cht_build_chc_path(stem_w, pbuf);
	if (f_open_bank(&gfil, pbuf, FA_WRITE | FA_OPEN_ALWAYS) != FR_OK)
	{
		strcpy(pbuf, "/SAVER");
		f_mkdir_bank(pbuf);
		cht_build_chc_path(stem_w, pbuf);
		if (f_open_bank(&gfil, pbuf, FA_WRITE | FA_OPEN_ALWAYS) != FR_OK)
			return;
	}
	f_lseek_bank(&gfil, 0UL);
	f_write_bank(&gfil, wbuf, 20U, &bw);
	f_close_bank(&gfil);
}

void cheat_flush_pending(void) __banked
{
	cht_save_chc();
}

/* ----------------------------------------------------------------------------
   UTF-8 / GBK Auto-Detect & Code String Decoder (Game Genie + GameShark)
   ---------------------------------------------------------------------------- */
static UINT8 cht_is_utf8_buf(const UINT8 *buf, UINT16 len, UINT16 *skip_bom)
{
	UINT16 p = 0U;
	UINT8 saw_hi = 0U;
	*skip_bom = 0U;
	if (len >= 3U && buf[0] == 0xEFU && buf[1] == 0xBBU && buf[2] == 0xBFU)
	{
		*skip_bom = 3U;
		return 1U;
	}
	while (p < len)
	{
		UINT8 b0 = buf[p];
		if (b0 < 0x80U) { p++; continue; }
		saw_hi = 1U;
		if ((b0 & 0xE0U) == 0xC0U)
		{
			if (p + 1U >= len) break;
			if ((buf[p + 1U] & 0xC0U) != 0x80U) return 0U;
			p += 2U;
		}
		else if ((b0 & 0xF0U) == 0xE0U)
		{
			if (p + 2U >= len) break;
			if (((buf[p + 1U] & 0xC0U) != 0x80U) || ((buf[p + 2U] & 0xC0U) != 0x80U)) return 0U;
			p += 3U;
		}
		else return 0U;
	}
	return saw_hi;
}

static void cht_convert_title_gbk(const UINT8 *src, UINT8 slen, UINT8 is_utf8, char *out44)
{
	UINT8 i = 0U, o = 0U;

	while (i < slen && src[i] == ' ') i++;
	while (slen > i && (src[slen - 1U] == ' ' || src[slen - 1U] == '"')) slen--;
	if (i < slen && src[i] == '"') i++;

	if (!is_utf8)
	{
		while (i < slen && o < 42U)
		{
			UINT8 b0 = src[i];
			if (b0 < 0x80U)
			{
				if (b0 >= 0x20U) out44[o++] = (char)b0;
				i++;
			}
			else if ((UINT8)(i + 1U) < slen && o < 41U)
			{
				out44[o++] = (char)b0;
				out44[o++] = (char)src[i + 1U];
				i += 2U;
			}
			else break;
		}
		out44[o] = 0;
		return;
	}
	{
		WCHAR wl[26];
		UINT8 gtmp[56];
		UINT8 wn = 0U, gl;
		while (i < slen && wn < 24U)
		{
			UINT8 b0 = src[i];
			if (b0 < 0x80U)
			{
				if (b0 >= 0x20U) wl[wn++] = (WCHAR)b0;
				i++;
			}
			else if ((b0 & 0xE0U) == 0xC0U && (UINT8)(i + 1U) < slen)
			{
				wl[wn++] = (WCHAR)(((WCHAR)(b0 & 0x1FU) << 6) | (WCHAR)(src[i + 1U] & 0x3FU));
				i += 2U;
			}
			else if ((b0 & 0xF0U) == 0xE0U && (UINT8)(i + 2U) < slen)
			{
				wl[wn++] = (WCHAR)(((WCHAR)(b0 & 0x0FU) << 12) | ((WCHAR)(src[i + 1U] & 0x3FU) << 6) | (WCHAR)(src[i + 2U] & 0x3FU));
				i += 3U;
			}
			else i++;
		}
		wl[wn] = 0U;
		gl = cp_u2o_str(wl, gtmp);
		for (i = 0U; i < gl && o < 42U; )
		{
			if (gtmp[i] >= 0x80U)
			{
				if ((UINT8)(i + 1U) >= gl || o >= 41U) break;
				out44[o++] = (char)gtmp[i++];
				out44[o++] = (char)gtmp[i++];
			}
			else out44[o++] = (char)gtmp[i++];
		}
		out44[o] = 0;
	}
}

/* Decode one token (hex digits with optional '-' stripped) into cht_code_t */
static UINT8 cht_decode_token(const UINT8 *hex_nibs, UINT8 n_hex, UINT8 had_dash, cht_code_t *out_c)
{
	memset(out_c, 0, sizeof(cht_code_t));
	if (n_hex == 8U && !had_dash)
	{
		/* GameShark: TTVVLLHH */
		UINT8 tp = (UINT8)((hex_nibs[0] << 4) | hex_nibs[1]);
		UINT8 vl = (UINT8)((hex_nibs[2] << 4) | hex_nibs[3]);
		UINT8 lo = (UINT8)((hex_nibs[4] << 4) | hex_nibs[5]);
		UINT8 hi = (UINT8)((hex_nibs[6] << 4) | hex_nibs[7]);
		UINT16 ad = ((UINT16)hi << 8) | lo;

		if (ad >= 0xE000U && ad <= 0xFDFFU)
			ad = (UINT16)(ad - 0x2000U);
		if (!((ad >= 0xA000U && ad <= 0xDFFFU) || (ad >= 0xFF80U && ad <= 0xFFFEU)))
			return 0U;

		if (tp == 0x00U || tp == 0x01U || tp == 0x80U || tp == 0x90U)
		{
			out_c->kind = CHT_KIND_GS01;
			out_c->bank = 1U;
			out_c->val  = vl;
			out_c->addr = ad;
			return 1U;
		}
		if (tp >= 0x91U && tp <= 0x97U)
		{
			out_c->kind = CHT_KIND_GS9X;
			out_c->bank = (UINT8)(tp & 0x07U);
			out_c->val  = vl;
			out_c->addr = ad;
			return 1U;
		}
		return 0U;
	}
	if (n_hex == 6U || n_hex == 9U)
	{
		/* Game Genie: D0 D1 D2 - D3 D4 D5 [- D6 D7 D8] */
		UINT8 vl = (UINT8)((hex_nibs[0] << 4) | hex_nibs[1]);
		UINT16 ad;
		if ((UINT8)(hex_nibs[5] ^ 0x0FU) > 7U) return 0U;
		ad = ((UINT16)(hex_nibs[5] ^ 0x0FU) << 12) |
		            ((UINT16)hex_nibs[2] << 8) |
		            ((UINT16)hex_nibs[3] << 4) |
		            (UINT16)hex_nibs[4];
		out_c->val  = vl;
		out_c->addr = ad;
		out_c->bank = 0xFFU;
		if (n_hex == 6U)
		{
			out_c->kind = CHT_KIND_GG6;
			return 1U;
		}
		else
		{
			UINT8 raw = (UINT8)((hex_nibs[6] << 4) | hex_nibs[8]);
			UINT8 rot = (UINT8)((raw >> 2) | (UINT8)(raw << 6));
			out_c->kind = CHT_KIND_GG9;
			out_c->cmp  = (UINT8)(rot ^ 0xBAU);
			return 1U;
		}
	}
	return 0U;
}

static UINT8 cht_parse_codes_into_sram(const UINT8 *s, UINT16 slen, UINT8 *io_code_cnt, UINT8 *out_flags, UINT8 *io_ovf)
{
	UINT8 nibs[12];
	UINT8 nn = 0U, dash = 0U, added = 0U;
	UINT16 i;
	cht_code_t dec;

	for (i = 0U; i <= slen; i++)
	{
		UINT8 ch = (i < slen) ? s[i] : '+';
		UINT8 nb = cht_hex_nib(ch);
		if (nb != 0xFFU)
		{
			if (nn < 12U) nibs[nn++] = nb;
			else nn = 12U;
			continue;
		}
		if (ch == '-')
		{
			dash = 1U;
			continue;
		}
		if (nn > 0U)
		{
			if (nn < 12U && cht_decode_token(nibs, nn, dash, &dec))
			{
				if (*io_code_cnt < CHT_MAX_CODES)
				{
					cht_map_sram();
					CHT_CODES_PTR[*io_code_cnt] = dec;
					cht_unmap_tf();
					(*io_code_cnt)++;
					if (added < 255U) added++;
					if (dec.kind == CHT_KIND_GG6 || dec.kind == CHT_KIND_GG9) *out_flags |= 1U;
					else *out_flags |= 2U;
				}
				else
				{
					*io_ovf = 1U;
				}
			}
			nn = 0U;
			dash = 0U;
		}
	}
	return added;
}

static UINT8 cht_match_ra_key(const UINT8 *ln, UINT8 eq_pos, UINT8 *out_idx, UINT8 *out_kind)
{
	/* Matches cheat<N>_desc (kind=1), cheat<N>_code (kind=2), cheat<N>_enable (kind=3) up to N=127 */
	UINT8  p = 0U, has_d = 0U;
	UINT16 num = 0U;
	while (p < eq_pos && (ln[p] == ' ' || ln[p] == '\t')) p++;
	if ((UINT8)(eq_pos - p) < 11U) return 0U;
	if (cht_up(ln[p]) != 'C' || cht_up(ln[p+1]) != 'H' || cht_up(ln[p+2]) != 'E' ||
	    cht_up(ln[p+3]) != 'A' || cht_up(ln[p+4]) != 'T')
		return 0U;
	p += 5U;
	while (p < eq_pos && ln[p] >= '0' && ln[p] <= '9')
	{
		has_d = 1U;
		if (num < 1000U) num = (UINT16)(num * 10U + (UINT16)(ln[p] - '0'));
		p++;
	}
	if (!has_d || num >= (UINT16)CHT_MAX_ITEMS || p >= eq_pos || ln[p] != '_') return 0U;
	p++;
	if (cht_up(ln[p]) == 'D' && cht_up(ln[p+1]) == 'E' && cht_up(ln[p+2]) == 'S' && cht_up(ln[p+3]) == 'C')
	{
		*out_idx = (UINT8)num; *out_kind = 1U; return 1U;
	}
	if (cht_up(ln[p]) == 'C' && cht_up(ln[p+1]) == 'O' && cht_up(ln[p+2]) == 'D' && cht_up(ln[p+3]) == 'E')
	{
		*out_idx = (UINT8)num; *out_kind = 2U; return 1U;
	}
	if (cht_up(ln[p]) == 'E' && cht_up(ln[p+1]) == 'N' && cht_up(ln[p+2]) == 'A')
	{
		*out_idx = (UINT8)num; *out_kind = 3U; return 1U;
	}
	return 0U;
}

/* Parse /CHEATS/<stem>.cht (up to 32 KB streamed via direct raw-cluster Read_SD_sectors!)
   When need_titles == 0 (START menu label / game boot), skips 128-title UTF-8->GBK conversion for <0.10s popup! */
static UINT8 s_cht_hdr_unver = 0U;

static void cht_ensure_loaded_ex(const char *rom_name, UINT8 need_titles)
{
	UINT8 *fbuf  = &s4_page_buf[0];    /* 512 B raw sector buffer */
	UINT8 *ln    = &s4_page_buf[512];  /* 896 B streaming line assembler (512..1407) */
	char *base_w = (char *)&s4_page_buf[1408]; /* 152 B (1408..1559) */
	char *stem_w = (char *)&s4_page_buf[1560]; /* 152 B (1560..1711) */
	char *t44    = (char *)&s4_page_buf[1712]; /*  48 B (1712..1759) */
	UINT16 skip_bom = 0U, llen = 0U, strm_eq = 0xFFFFU;
	UINT32 sclust = 0UL, fsz = 0UL, orig_fsz = 0UL, rem, fpos = 0UL, cur_cl, cur_sec = 0UL, cached_fat = 0xFFFFFFFFUL;
	UINT8 is_u8 = 0U, first_chunk = 1U, sec_in_cl = 0U;
	UINT8 item_cnt = 0U, code_cnt = 0U, ra_mode = 0U, ra_max = 0U;
	UINT8 strm_on = 0U, strm_fc = 0U, strm_nc = 0U, strm_flg = 0U, strm_ovf = 0U, line_bad = 0U;
	UINT8 keep_mask = 0U, keep_dirty = 0U;
	UINT8 def_mask[CHT_MASK_BYTES], saved_mask[CHT_MASK_BYTES];

	cht_extract_stem(rom_name, base_w, stem_w);

	cht_map_sram();
	if (CHT_HDR_PTR->magic0 == 0xC5U && CHT_HDR_PTR->magic1 == 0x90U)
	{
		if (strcmp(CHT_HDR_PTR->stem, stem_w) == 0)
		{
			UINT8  has_f = CHT_HDR_PTR->has_file;
			UINT8  tot_f = CHT_HDR_PTR->item_cnt;
			UINT32 old_c = CHT_HDR_PTR->cht_sclust;
			UINT32 old_s = CHT_HDR_PTR->cht_fsize;
			if (s_cht_hdr_unver)
			{
				UINT32 vc = 0UL, vs = 0UL;
				UINT8  now_f;
				s_cht_hdr_unver = 0U;
				cht_unmap_tf();
				now_f = (cht_b41_locate_cht(stem_w, base_w, &vc, &vs) && vc >= 2UL && vs > 0UL) ? 1U : 0U;
				if (now_f != has_f || (has_f && (vc != old_c || vs != old_s)))
				{
					cht_map_sram();
					goto cht_rebuild_hdr;
				}
				cht_map_sram();
			}
			if (!need_titles || !has_f)
			{
				cht_unmap_tf();
				return;
			}
			cht_map_titles();
			if (CHT_THDR_PTR->magic0 == 0xC5U && CHT_THDR_PTR->magic1 == 0x12U &&
			    CHT_THDR_PTR->item_cnt == tot_f && strcmp(CHT_THDR_PTR->stem, stem_w) == 0)
			{
				cht_unmap_tf();
				return;
			}
			cht_map_sram();
			memcpy(saved_mask, CHT_HDR_PTR->en_mask, CHT_MASK_BYTES);
			keep_dirty = CHT_HDR_PTR->dirty_cfg;
			keep_mask  = 1U;
		}
		else if (CHT_HDR_PTR->dirty_cfg)
		{
			/* Flush previous game's battery-SRAM cheat config before switching stem */
			cht_unmap_tf();
			cht_save_chc();
			cht_extract_stem(rom_name, base_w, stem_w);
			cht_map_sram();
		}
	}
cht_rebuild_hdr:
	s_cht_hdr_unver = 0U;
	memset(CHT_HDR_PTR, 0, sizeof(cht_hdr_t));
	CHT_HDR_PTR->magic0 = 0xC5U;
	CHT_HDR_PTR->magic1 = 0x90U;
	strcpy(CHT_HDR_PTR->stem, stem_w);
	memset(CHT_META_PTR, 0, sizeof(cht_meta_t) * CHT_MAX_ITEMS);
	if (need_titles)
	{
		cht_map_titles();
		memset(CHT_TITLES_PTR, 0, sizeof(cht_title_t) * CHT_MAX_ITEMS);
		CHT_THDR_PTR->magic0   = 0xC5U;
		CHT_THDR_PTR->magic1   = 0x12U;
		CHT_THDR_PTR->item_cnt = 0U;
		strcpy(CHT_THDR_PTR->stem, stem_w);
	}
	cht_unmap_tf();

	/* O(1) SRAM Bank 17 hash+Bloom lookup -> 0 SD reads on miss, 1 SD read on hit! */
	if (!cht_b41_locate_cht(stem_w, base_w, &sclust, &fsz) || sclust < 2UL || fsz == 0UL)
		return;

	orig_fsz = fsz;
	memset(def_mask, 0, CHT_MASK_BYTES);
	if (fsz > 131072UL) fsz = 131072UL;
	cur_cl = sclust;
	{
		UINT32 tc = cur_cl - 2UL;
		UINT8 csz = EZcardFs.csize;
		while (csz > 1U) { tc <<= 1; csz >>= 1; }
		cur_sec = EZcardFs.database + tc;
	}

	while (fpos < fsz || llen > 0U)
	{
		UINT16 bi, chunk_n = 0U;
		if (fpos < fsz)
		{
			if (cur_sec == 0UL || Read_SD_sectors(cur_sec, 1U, fbuf) != 0U)
			{
				fpos = fsz;
			}
			else
			{
				rem = fsz - fpos;
				chunk_n = (rem > 512UL) ? 512U : (UINT16)rem;
				fpos += (UINT32)chunk_n;
				if (++sec_in_cl < EZcardFs.csize)
				{
					cur_sec++;
				}
				else if (fpos < fsz)
				{
					const UINT8 *pf;
					UINT32 fsec, tc;
					UINT8 csz = EZcardFs.csize;
					sec_in_cl = 0U;
					if (EZcardFs.fs_type == FS_FAT32)
					{
						fsec = EZcardFs.fatbase + (cur_cl >> 7);
						if (fsec != cached_fat)
						{
							if (Read_SD_sectors(fsec, 1U, SD_buffer) != 0U) { cur_sec = 0UL; }
							cached_fat = fsec;
						}
						pf = SD_buffer + (((UINT16)cur_cl & 0x7FU) << 2);
						cur_cl = (UINT32)pf[0] | ((UINT32)pf[1] << 8) | ((UINT32)pf[2] << 16) | ((UINT32)(pf[3] & 0x0FU) << 24);
					}
					else
					{
						fsec = EZcardFs.fatbase + (cur_cl >> 8);
						if (fsec != cached_fat)
						{
							if (Read_SD_sectors(fsec, 1U, SD_buffer) != 0U) { cur_sec = 0UL; }
							cached_fat = fsec;
						}
						pf = SD_buffer + (((UINT16)cur_cl & 0xFFU) << 1);
						cur_cl = (UINT32)pf[0] | ((UINT32)pf[1] << 8);
						if (cur_cl >= 0xFFF8UL) cur_cl = 0UL;
					}
					if (cur_cl < 2UL || cur_cl >= EZcardFs.n_fatent) cur_sec = 0UL;
					else
					{
						tc = cur_cl - 2UL;
						while (csz > 1U) { tc <<= 1; csz >>= 1; }
						cur_sec = EZcardFs.database + tc;
					}
				}
			}
			if (first_chunk && chunk_n > 0U)
			{
				is_u8 = cht_is_utf8_buf(fbuf, chunk_n, &skip_bom);
				first_chunk = 0U;
			}
			else skip_bom = 0U;
		}
		else
		{
			fbuf[0] = '\n';
			chunk_n = 1U;
			skip_bom = 0U;
		}

		for (bi = skip_bom; bi < chunk_n; bi++)
		{
			UINT8 c = fbuf[bi];
			if (c == '\r') continue;
			if (c != '\n')
			{
				if (line_bad) continue;
				if (c == '=' && strm_eq == 0xFFFFU && llen < 240U)
					strm_eq = llen;
				if (llen >= 860U && strm_eq != 0xFFFFU &&
				    (c == '+' || c == ' ' || c == '\t' || c == ';' || c == ','))
				{
					UINT8 add_n;
					if (!strm_on)
					{
						strm_on  = 1U;
						strm_fc  = code_cnt;
						strm_nc  = 0U;
						strm_flg = 0U;
						strm_ovf = 0U;
					}
					add_n = cht_parse_codes_into_sram(&ln[strm_eq + 1U], (UINT16)(llen - (strm_eq + 1U)), &code_cnt, &strm_flg, &strm_ovf);
					if ((UINT16)strm_nc + (UINT16)add_n > 255U) strm_nc = 255U;
					else strm_nc = (UINT8)(strm_nc + add_n);
					llen = (UINT16)(strm_eq + 1U);
					continue;
				}
				if (llen < 892U)
					ln[llen++] = c;
				else
					line_bad = 1U;
				continue;
			}
			if (line_bad)
			{
				if (strm_on) code_cnt = strm_fc;
			}
			else
			{
				UINT16 s0 = 0U, eq = 0xFFFFU, k;
				ln[llen] = 0U;
				while (s0 < llen && (ln[s0] == ' ' || ln[s0] == '\t')) s0++;
				if (s0 < llen && ln[s0] != '#' && ln[s0] != ';' &&
				    !(ln[s0] == '/' && ln[s0 + 1U] == '/'))
				{
					for (k = s0; k < llen; k++)
					{
						if (ln[k] == '=') { eq = k; break; }
					}
					if (eq != 0xFFFFU && eq > s0 && (UINT16)(eq - s0) < 220U)
					{
						UINT8 ra_idx, ra_k;
						if (cht_match_ra_key(&ln[s0], (UINT8)(eq - s0), &ra_idx, &ra_k))
						{
							UINT16 vs = (UINT16)(eq + 1U);
							ra_mode = 1U;
							if ((UINT8)(ra_idx + 1U) > ra_max) ra_max = (UINT8)(ra_idx + 1U);
							if (ra_k == 1U)
							{
								if (strm_on) code_cnt = strm_fc;
								if (need_titles)
								{
									UINT16 dlen = (UINT16)(llen - vs);
									if (dlen > 200U) dlen = 200U;
									cht_convert_title_gbk(&ln[vs], (UINT8)dlen, is_u8, t44);
									cht_map_titles();
									strcpy(CHT_TITLES_PTR[ra_idx].title, t44);
									cht_unmap_tf();
								}
							}
							else if (ra_k == 2U)
							{
								UINT8 fc  = strm_on ? strm_fc  : code_cnt;
								UINT8 flg = strm_on ? strm_flg : 0U;
								UINT8 ovf = strm_on ? strm_ovf : 0U;
								UINT8 add_n = cht_parse_codes_into_sram(&ln[vs], (UINT16)(llen - vs), &code_cnt, &flg, &ovf);
								UINT8 nc  = strm_on ? (UINT8)(strm_nc + add_n) : add_n;
								if (ovf)
								{
									code_cnt = fc;
									nc = 0U;
									flg = 0U;
								}
								cht_map_sram();
								CHT_META_PTR[ra_idx].first_code = (UINT16)fc;
								CHT_META_PTR[ra_idx].num_codes  = nc;
								CHT_META_PTR[ra_idx].flags      = flg;
								cht_unmap_tf();
							}
							else if (ra_k == 3U)
							{
								if (strm_on) code_cnt = strm_fc;
								while (vs < llen && (ln[vs] == ' ' || ln[vs] == '"')) vs++;
								if (vs < llen && (ln[vs] == '1' || cht_up(ln[vs]) == 'T'))
									cht_mask_set(def_mask, ra_idx, 1U);
							}
						}
						else if (!ra_mode && item_cnt < CHT_MAX_ITEMS)
						{
							UINT16 ts = s0;
							UINT8  def_on = 0U;
							UINT8  fc  = strm_on ? strm_fc  : code_cnt;
							UINT8  flg = strm_on ? strm_flg : 0U;
							UINT8  ovf = strm_on ? strm_ovf : 0U;
							UINT8  has_t = 0U, add_n, nc;
							if (ln[ts] == '*') { def_on = 1U; ts++; }
							else if ((UINT16)(ts + 2U) < eq && ln[ts] == '[' &&
							         (ln[ts+1U] == '1' || cht_up(ln[ts+1U]) == 'X') && ln[ts+2U] == ']')
							{
								def_on = 1U; ts = (UINT16)(ts + 3U);
							}
							if (need_titles)
							{
								UINT16 tlen = (UINT16)(eq - ts);
								if (tlen > 200U) tlen = 200U;
								cht_convert_title_gbk(&ln[ts], (UINT8)tlen, is_u8, t44);
								has_t = (UINT8)(t44[0] != 0);
							}
							else
							{
								UINT16 ti = ts;
								while (ti < eq && (ln[ti] == ' ' || ln[ti] == '"')) ti++;
								has_t = (UINT8)(ti < eq);
							}
							if (has_t)
							{
								add_n = cht_parse_codes_into_sram(&ln[eq + 1U], (UINT16)(llen - (eq + 1U)), &code_cnt, &flg, &ovf);
								nc = strm_on ? (UINT8)(strm_nc + add_n) : add_n;
								if (ovf)
								{
									code_cnt = fc;
									nc = 0U;
								}
								if (nc > 0U)
								{
									cht_map_sram();
									CHT_META_PTR[item_cnt].first_code = (UINT16)fc;
									CHT_META_PTR[item_cnt].num_codes  = nc;
									CHT_META_PTR[item_cnt].flags      = flg;
									if (need_titles)
									{
										cht_map_titles();
										strcpy(CHT_TITLES_PTR[item_cnt].title, t44);
									}
									cht_unmap_tf();
									if (def_on) cht_mask_set(def_mask, item_cnt, 1U);
									item_cnt++;
								}
							}
							else if (strm_on)
							{
								code_cnt = strm_fc;
							}
						}
						else if (strm_on)
						{
							code_cnt = strm_fc;
						}
					}
					else if (strm_on)
					{
						code_cnt = strm_fc;
					}
				}
				else if (strm_on)
				{
					code_cnt = strm_fc;
				}
			}
			llen     = 0U;
			strm_eq  = 0xFFFFU;
			strm_on  = 0U;
			line_bad = 0U;
			if (fpos >= fsz && bi + 1U >= chunk_n) break;
		}
		if (fpos >= fsz && llen == 0U) break;
	}

	if (ra_mode)
	{
		UINT8 r_i, out_i = 0U;
		UINT8 new_def[CHT_MASK_BYTES];
		memset(new_def, 0, CHT_MASK_BYTES);
		for (r_i = 0U; r_i < ra_max; r_i++)
		{
			cht_meta_t mt;
			cht_map_sram();
			mt = CHT_META_PTR[r_i];
			if (mt.num_codes > 0U)
			{
				if (out_i != r_i) CHT_META_PTR[out_i] = mt;
				if (need_titles)
				{
					UINT8 n1 = (UINT8)(out_i + 1U);
					cht_map_titles();
					strcpy(t44, CHT_TITLES_PTR[r_i].title);
					if (t44[0] == 0)
					{
						UINT8 tp = 0U;
						t44[tp++] = '#';
						if (n1 >= 100U) { t44[tp++] = (char)('0' + (UINT8)(n1 / 100U)); t44[tp++] = (char)('0' + (UINT8)((n1 / 10U) % 10U)); }
						else if (n1 >= 10U) t44[tp++] = (char)('0' + (UINT8)(n1 / 10U));
						t44[tp++] = (char)('0' + (UINT8)(n1 % 10U));
						t44[tp]   = 0;
					}
					strcpy(CHT_TITLES_PTR[out_i].title, t44);
				}
				if (cht_mask_get(def_mask, r_i)) cht_mask_set(new_def, out_i, 1U);
				out_i++;
			}
		}
		cht_unmap_tf();
		item_cnt = out_i;
		memcpy(def_mask, new_def, CHT_MASK_BYTES);
	}

	if (item_cnt == 0U) return;

	if (keep_mask)
		memcpy(def_mask, saved_mask, CHT_MASK_BYTES);
	else if (cht_load_chc(stem_w, saved_mask))
		memcpy(def_mask, saved_mask, CHT_MASK_BYTES);

	{
		UINT8 b;
		for (b = item_cnt; b < CHT_MAX_ITEMS; b++) cht_mask_set(def_mask, b, 0U);
	}

	cht_map_sram();
	CHT_HDR_PTR->has_file   = 1U;
	CHT_HDR_PTR->item_cnt   = item_cnt;
	CHT_HDR_PTR->code_cnt   = code_cnt;
	CHT_HDR_PTR->dirty_cfg  = keep_mask ? keep_dirty : 0U;
	CHT_HDR_PTR->cht_sclust = sclust;
	CHT_HDR_PTR->cht_fsize  = orig_fsz;
	memcpy(CHT_HDR_PTR->en_mask, def_mask, CHT_MASK_BYTES);
	if (need_titles)
	{
		cht_map_titles();
		CHT_THDR_PTR->item_cnt = item_cnt;
	}
	cht_unmap_tf();
}

void cht_ensure_loaded_b(const char *rom_name) __banked
{
	cht_ensure_loaded_ex(rom_name, 0U);
}

UINT8 cheat_get_enabled_count(const char *rom_name) __banked
{
	cht_ensure_loaded_ex(rom_name, 0U);
	return cht_count_enabled_sram();
}

const char *cheat_format_menu_entry(const char *rom_name, char *out24) __banked
{
	UINT8 c = cheat_get_enabled_count(rom_name);
	UINT8 p;
	if (c == 0U)
	{
		strcpy(out24, ZHS_CHT_MENU_OFF);
		return out24;
	}
	strcpy(out24, ZHS_CHT_MENU_PFX);
	p = (UINT8)strlen(out24);
	if (c >= 100U) { out24[p++] = (char)('0' + (UINT8)(c / 100U)); out24[p++] = (char)('0' + (UINT8)((c / 10U) % 10U)); }
	else if (c >= 10U) out24[p++] = (char)('0' + (UINT8)(c / 10U));
	out24[p++] = (char)('0' + (UINT8)(c % 10U));
	strcpy(&out24[p], ZHS_SRCH_UNIT);
	return out24;
}

/* ============================================================================
   Zero-Flicker 10px Dual-Color Popup UI (100% Unchanged v6.2/v6.3 Card Shell)
   ========================================================================== */
static void cht_raw16_paint(UINT8 *dst384, UINT8 ry, UINT8 col16, UINT8 mask, UINT8 color)
{
	UINT8 *p;
	if (!mask || col16 >= 16U) return;
	p = &dst384[(UINT16)ry * 32U + (UINT8)(col16 << 1)];
	if (color & 1U) p[0] |= mask; else p[0] &= (UINT8)(~mask);
	if (color & 2U) p[1] |= mask; else p[1] &= (UINT8)(~mask);
}

static void cht_raw16_glyph10_clip(UINT8 *dst384, INT16 x, UINT8 bpr, const UINT8 *g, UINT8 color, UINT8 clip_l, UINT8 clip_r)
{
	UINT8 gw = (bpr == 1U) ? 6U : 10U;
	UINT8 dx, r, bit_on;
	INT16 px;

	if (x + (INT16)gw <= (INT16)clip_l || x >= (INT16)clip_r) return;

	if (x >= (INT16)clip_l && (x + (INT16)gw) <= (INT16)clip_r)
	{
		UINT8 x_rel = (UINT8)((UINT8)x - 16U);
		UINT8 col   = (UINT8)(x_rel >> 3);
		UINT8 sh    = (UINT8)(x_rel & 7U);
		UINT8 inv   = (UINT8)(8U - sh);
		UINT8 c0 = (UINT8)(color & 1U), c1 = (UINT8)(color & 2U);
		UINT8 *p = &dst384[32U + (UINT8)(col << 1)];
		UINT8 b0, b1, m0, m1, m2;
		for (r = 0U; r < 10U; r++, p += 32U)
		{
			b0 = (bpr == 1U) ? g[r] : g[(UINT8)(r << 1)];
			b1 = (bpr == 1U) ? 0U   : g[(UINT8)((r << 1) + 1U)];
			if (!(b0 | b1)) continue;
			if (sh == 0U) { m0 = b0; m1 = b1; m2 = 0U; }
			else
			{
				m0 = (UINT8)(b0 >> sh);
				m1 = (UINT8)((UINT8)(b0 << inv) | (UINT8)(b1 >> sh));
				m2 = (UINT8)(b1 << inv);
			}
			if (m0) { if (c0) p[0] |= m0; else p[0] &= (UINT8)~m0; if (c1) p[1] |= m0; else p[1] &= (UINT8)~m0; }
			if (m1) { if (c0) p[2] |= m1; else p[2] &= (UINT8)~m1; if (c1) p[3] |= m1; else p[3] &= (UINT8)~m1; }
			if (m2 && col < 14U) { if (c0) p[4] |= m2; else p[4] &= (UINT8)~m2; if (c1) p[5] |= m2; else p[5] &= (UINT8)~m2; }
		}
		return;
	}

	for (dx = 0U; dx < gw; dx++)
	{
		px = x + (INT16)dx;
		if (px < (INT16)clip_l || px >= (INT16)clip_r) continue;
		{
			UINT8 x_rel = (UINT8)((UINT8)px - 16U);
			UINT8 col = (UINT8)(x_rel >> 3);
			UINT8 mbit = (UINT8)(0x80U >> (x_rel & 7U));
			for (r = 0U; r < 10U; r++)
			{
				if (bpr == 1U)
					bit_on = (UINT8)(g[r] & (UINT8)(0x80U >> dx));
				else if (dx < 8U)
					bit_on = (UINT8)(g[(UINT8)(r << 1)] & (UINT8)(0x80U >> dx));
				else
					bit_on = (UINT8)(g[(UINT8)((r << 1) + 1U)] & (UINT8)(0x80U >> (dx - 8U)));
				if (bit_on)
					cht_raw16_paint(dst384, (UINT8)(1U + r), col, mbit, color);
			}
		}
	}
}

static UINT16 cht_str10_width(const char *s)
{
	UINT16 w = 0U;
	UINT8 c1, c2;
	while (*s)
	{
		c1 = (UINT8)*s++;
		if (c1 < 0x80U) { w += 6U; continue; }
		if (*s == 0) break;
		c2 = (UINT8)*s++;
		w += (zh_punct_in(c1, c2) != 0U) ? 6U : 10U;
	}
	return w;
}

static void cht_raw16_text10_scroll(UINT8 *dst384, UINT8 x0, const char *s, UINT8 color, UINT8 x_limit, UINT16 px_off)
{
	INT16 cx = (INT16)x0 - (INT16)px_off;
	UINT8 c1, c2, pa;
	while (*s)
	{
		if (cx >= (INT16)x_limit) break;
		c1 = (UINT8)*s++;
		if (c1 < 0x80U)
		{
			if (cx + 6 > (INT16)x0 && (px_off > 0U || (cx + 6) <= (INT16)x_limit))
			{
				if (c1 >= 0x20U && c1 <= 0x7EU)
					cht_raw16_glyph10_clip(dst384, cx, 1U, &S4_ASC10[(UINT16)(c1 - 0x20U) * 10U], color, x0, x_limit);
			}
			else if (px_off == 0U && (cx + 6) > (INT16)x_limit) break;
			cx += 6;
			continue;
		}
		if (*s == 0) break;
		c2 = (UINT8)*s++;
		pa = zh_punct_in(c1, c2);
		if (pa != 0U)
		{
			if (cx + 6 > (INT16)x0 && (px_off > 0U || (cx + 6) <= (INT16)x_limit))
			{
				if (pa >= 0x20U && pa <= 0x7EU)
					cht_raw16_glyph10_clip(dst384, cx, 1U, &S4_ASC10[(UINT16)(pa - 0x20U) * 10U], color, x0, x_limit);
			}
			else if (px_off == 0U && (cx + 6) > (INT16)x_limit) break;
			cx += 6;
			continue;
		}
		if (cx + 10 > (INT16)x0 && (px_off > 0U || (cx + 10) <= (INT16)x_limit))
		{
			if (zh_fetch10(c1, c2, zh_gbuf))
				cht_raw16_glyph10_clip(dst384, cx, 2U, zh_gbuf, color, x0, x_limit);
		}
		else if (px_off == 0U && (cx + 10) > (INT16)x_limit) break;
		cx += 10;
	}
}

static void cht_init_raw16(UINT8 *dst384)
{
	UINT8 ry, c;
	UINT8 wp0 = cgb_mode ? 0xFFU : 0x00U;
	for (ry = 0U; ry < 12U; ry++)
	{
		UINT8 *row = &dst384[(UINT16)ry * 32U];
		for (c = 0U; c < 16U; c++)
		{
			row[(UINT8)(c << 1)]       = wp0;
			row[(UINT8)((c << 1) + 1)] = 0x00U;
		}
		row[0]  |= 0x80U; row[1]  |= 0x80U;
		row[30] |= 0x01U; row[31] |= 0x01U;
	}
}

static void cht6_init_raw16(UINT8 *dst384)
{
	UINT16 i;
	UINT8 wp0 = cgb_mode ? 0xFFU : 0x00U;
	for (i = 0U; i < 384U; i += 2U)
	{
		dst384[i]      = wp0;
		dst384[i + 1U] = 0x00U;
	}
}

static void cht_stage_hdr(UINT8 *dst384, UINT8 en_cnt)
{
	char sbuf[16];
	UINT8 p, x_r;
	cht6_init_raw16(dst384);
	cht_raw16_text10_scroll(dst384, 16U, ZHS_CHT_TITLE, 3U, 96U, 0U);
	if (en_cnt == 0U)
	{
		cht_raw16_text10_scroll(dst384, 114U, ZHS_CHT_UNSET, 2U, 144U, 0U);
	}
	else
	{
		strcpy(sbuf, ZHS_CHT_ON_PFX);
		p = (UINT8)strlen(sbuf);
		if (en_cnt >= 100U) { sbuf[p++] = (char)('0' + (UINT8)(en_cnt / 100U)); sbuf[p++] = (char)('0' + (UINT8)((en_cnt / 10U) % 10U)); }
		else if (en_cnt >= 10U) sbuf[p++] = (char)('0' + (UINT8)(en_cnt / 10U));
		sbuf[p++] = (char)('0' + (UINT8)(en_cnt % 10U));
		strcpy(&sbuf[p], ZHS_SRCH_UNIT);
		x_r = (en_cnt >= 100U) ? 96U : ((en_cnt >= 10U) ? 102U : 108U);
		cht_raw16_text10_scroll(dst384, x_r, sbuf, 2U, 144U, 0U);
	}
}

static void cht_stage_row(UINT8 *dst384, UINT8 idx, UINT8 total, const UINT8 *m4, UINT16 px_off)
{
	char *tbuf = (char *)&s4_page_buf[1740];
	cht6_init_raw16(dst384);
	if (idx < total)
	{
		cht_map_titles();
		strcpy(tbuf, CHT_TITLES_PTR[idx].title);
		cht_unmap_tf();
		cht_raw16_text10_scroll(dst384, 25U, tbuf, 3U, 119U, px_off);
		if (cht_mask_get(m4, idx))
			cht_raw16_text10_scroll(dst384, 124U, ZHS_VAL_ON, 3U, 144U, 0U);
		else
			cht_raw16_text10_scroll(dst384, 124U, ZHS_VAL_OFF, 2U, 144U, 0U);
	}
}

#define CHT_ROW6_Y(r) ((UINT8)(34U + (UINT8)((r) * 15U)))
#define CHT_CUR6_Y(r) ((UINT8)(35U + (UINT8)((r) * 15U)))

/* SRAM Bank 30 6-Row Sliding Cache (0xA000..0xA8FF = 6 * 384B, Header at 0xA900..0xAA7F) */
static UINT8 s_cht_cache_top = 0xFFU;

static void cht_commit_window(UINT8 top, UINT8 sel, UINT8 total, const UINT8 *m4, UINT8 en_cnt, UINT8 update_hdr)
{
	UINT8 bar_m = en_cnt ? S4_BAR_CHEAT_OFF : S4_BAR_CHEAT_ON;
	UINT8 *gdma_buf;
	UINT8 r;

	if (update_hdr)
	{
		cht_stage_hdr(&s4_page_buf[0], en_cnt);
		cht_stash_sram30(0xA900U, &s4_page_buf[0], 384U);
		s_cht_cache_top = 0xFFU;
	}

	if (s_cht_cache_top != 0xFFU && (UINT8)(s_cht_cache_top + 1U) == top)
	{
		HW_BANK = S6_UI_SRAM_BANK;
		hw_set_page(A000Address_SRAM);
		memmove((void *)0xA000U, (const void *)0xA180U, 1920U);
		cht_unmap_tf();
		cht_stage_row(&s4_page_buf[0], (UINT8)(top + 5U), total, m4, 0U);
		cht_stash_sram30(0xA780U, &s4_page_buf[0], 384U);
	}
	else if (s_cht_cache_top != 0xFFU && s_cht_cache_top == (UINT8)(top + 1U))
	{
		HW_BANK = S6_UI_SRAM_BANK;
		hw_set_page(A000Address_SRAM);
		memmove((void *)0xA180U, (const void *)0xA000U, 1920U);
		cht_unmap_tf();
		cht_stage_row(&s4_page_buf[0], top, total, m4, 0U);
		cht_stash_sram30(0xA000U, &s4_page_buf[0], 384U);
	}
	else
	{
		for (r = 0U; r < 6U; r++)
		{
			cht_stage_row(&s4_page_buf[0], (UINT8)(top + r), total, m4, 0U);
			cht_stash_sram30((UINT16)(0xA000U + (UINT16)r * 384U), &s4_page_buf[0], 384U);
		}
	}
	s_cht_cache_top = top;

	gdma_buf = cht_b41_build_gdma6_from_sram30();
	s6_blast_cheat_frame_b((const UINT8 *)(update_hdr ? 0xA900U : 0U),
	                       gdma_buf,
	                       0U,
	                       16U,
	                       CHT_CUR6_Y(sel - top),
	                       bar_m,
	                       (UINT16)(sel + 1U),
	                       total);
}

static void cht_open_empty_card(void)
{
	UINT8 r;
	cht_b41_bg_save_restore(0U);
	cht6_init_raw16(&s4_page_buf[0]);
	cht_raw16_text10_scroll(&s4_page_buf[0], 55U, ZHS_CHT_TITLE, 3U, 144U, 0U);
	cht_stash_sram30(0xB100U, &s4_page_buf[0], 384U);
	for (r = 0U; r < 6U; r++)
	{
		cht6_init_raw16(&s4_page_buf[0]);
		if (r == 2U) cht_raw16_text10_scroll(&s4_page_buf[0], 45U, ZHS_CHT_NONE, 2U, 144U, 0U);
		if (r == 3U) cht_raw16_text10_scroll(&s4_page_buf[0], 41U, "/CHEATS/*.cht", 2U, 144U, 0U);
		cht_stash_sram30((UINT16)(0xB280U + (UINT16)r * 384U), &s4_page_buf[0], 384U);
	}
	s6_cheat6_mode = 1U;
	s6_overlay_card_ex(18U, 123U, 32U, 0U, 0U, 0U, S4_BAR_MENU, 0U, 0U);
}

void cheat_menu_open(const char *rom_name) __banked
{
	UINT8 *raw = &s4_page_buf[1088];
	char *tbuf = (char *)&s4_page_buf[1740];
	UINT8 m4[CHT_MASK_BYTES];
	UINT8 has_f, total, en_cnt, i, top = 0U, sel = 0U, keys;
	UINT16 shift = 0U, last_px = 0U, full_w, px;

	cht_ensure_loaded_ex(rom_name, 1U);
	cht_map_sram();
	has_f = CHT_HDR_PTR->has_file;
	total = CHT_HDR_PTR->item_cnt;
	memcpy(m4, CHT_HDR_PTR->en_mask, CHT_MASK_BYTES);
	cht_unmap_tf();

	if (!has_f || total == 0U)
	{
		cht_open_empty_card();
		pad_take();
		while (1)
		{
			wait_vbl_done();
			keys = pad_menu();
			if (keys & (J_A | J_B | J_START))
			{
				s6_cheat6_mode = 0U;
				s6_cheat6_restore_pend = 1U;
				return;
			}
		}
	}

	en_cnt = 0U;
	for (i = 0U; i < total; i++) if (cht_mask_get(m4, i)) en_cnt++;

	/* 1. Pure Mode-1 VBlank save of outer strips ty=2,3,14,15 + all 18 list-icon OAM .y bytes into SRAM Bank 12 */
	cht_b41_bg_save_restore(0U);

	/* 2. Pre-stage Header -> 0xB100 and Rows 0..5 -> 0xB280..0xBB7F in SRAM Bank 30 BEFORE opening 19-col card! */
	cht_stage_hdr(&s4_page_buf[0], en_cnt);
	cht_stash_sram30(0xB100U, &s4_page_buf[0], 384U);
	for (i = 0U; i < 6U; i++)
	{
		cht_stage_row(&s4_page_buf[0], i, total, m4, 0U);
		cht_stash_sram30((UINT16)(0xB280U + (UINT16)i * 384U), &s4_page_buf[0], 384U);
	}

	/* 3. Single-VBlank atomic commit of full-width (x=9..150) rounded 6-row card + header + all 6 rows + blue cursor cur_x=16! */
	s6_cheat6_mode = 1U;
	s6_overlay_card_ex(18U, 123U, 32U, 0U, 16U, CHT_CUR6_Y(0U),
	                   en_cnt ? S4_BAR_CHEAT_OFF : S4_BAR_CHEAT_ON, 1U, total);

	/* 4. Copy pre-staged 6 rows 0xB280..0xBB7F -> 0xA000..0xA8FF sliding cache so first UP/DOWN scroll is 1-row instant! */
	HW_BANK = S6_UI_SRAM_BANK;
	hw_set_page(A000Address_SRAM);
	memcpy((void *)0xA000U, (const void *)0xB280U, 2304U);
	cht_unmap_tf();
	s_cht_cache_top = 0U;
	pad_take();

	while (1)
	{
		wait_vbl_done();
		keys = pad_menu();
		if (!keys)
		{
			/* Smooth horizontal marquee inside x=34..114 (80px) if selected item > 8 CJK chars */
			shift++;
			if ((shift & 1U) == 0U)
			{
				cht_map_titles();
				strcpy(tbuf, CHT_TITLES_PTR[sel].title);
				cht_unmap_tf();
				full_w = cht_str10_width(tbuf);
				if (full_w > 90U)
				{
					UINT16 max_px = (UINT16)(full_w - 90U);
					UINT16 glide  = (UINT16)(max_px << 1);
					UINT16 period = (UINT16)(112U + glide);
					UINT16 t      = (UINT16)(shift % period);
					if (t < 56U) px = 0U;
					else if (t < (UINT16)(56U + glide)) px = (UINT16)(((t - 56U) >> 1) + 1U);
					else px = max_px;
					if (px > max_px) px = max_px;
					if (px != last_px)
					{
						last_px = px;
						cht_stage_row(raw, sel, total, m4, px);
						s6_blast_cheat_frame_b((const UINT8 *)0, raw, CHT_ROW6_Y(sel - top),
						                       0xFFU, 0U, 0xFFU, 0U, 0U);
					}
				}
			}
			continue;
		}

		if (keys & J_B)
		{
			/* Defer outer-strip restore until caller finishes off-screen staging of START popup in SRAM30! */
			s6_cheat6_mode = 0U;
			s6_cheat6_restore_pend = 1U;
			return;
		}

		if (keys & J_A)
		{
			UINT8 now_on = (UINT8)(cht_mask_get(m4, sel) ^ 1U);
			cht_mask_set(m4, sel, now_on);
			en_cnt = now_on ? (UINT8)(en_cnt + 1U) : (UINT8)(en_cnt - 1U);
			cht_map_sram();
			memcpy(CHT_HDR_PTR->en_mask, m4, CHT_MASK_BYTES);
			CHT_HDR_PTR->dirty_cfg = 1U;
			cht_unmap_tf();

			/* Reset marquee to px=0 on toggle so leading character is never scrolled off-left */
			shift = 0U;
			last_px = 0U;
			/* Stage BOTH header & toggled row off-screen, update SRAM30 sliding cache slot, and blast in 1 VBlank! */
			cht_stage_hdr(&s4_page_buf[0], en_cnt);
			cht_stage_row(&s4_page_buf[384], sel, total, m4, 0U);
			cht_stash_sram30((UINT16)(0xA000U + (UINT16)(sel - top) * 384U), &s4_page_buf[384], 384U);
			s6_blast_cheat_frame_b(&s4_page_buf[0], &s4_page_buf[384], CHT_ROW6_Y(sel - top),
			                       0xFFU, 0U, en_cnt ? S4_BAR_CHEAT_OFF : S4_BAR_CHEAT_ON, (UINT16)(sel + 1U), total);
			continue;
		}

		if (keys & J_START)
		{
			/* Smart Global Enable-All / Disable-All across ALL pages (1-frame atomic update!) */
			UINT8 turn_on = (en_cnt == 0U) ? 1U : 0U;
			memset(m4, 0, CHT_MASK_BYTES);
			if (turn_on)
			{
				for (i = 0U; i < total; i++) cht_mask_set(m4, i, 1U);
				en_cnt = total;
			}
			else en_cnt = 0U;

			cht_map_sram();
			memcpy(CHT_HDR_PTR->en_mask, m4, CHT_MASK_BYTES);
			CHT_HDR_PTR->dirty_cfg = 1U;
			cht_unmap_tf();

			last_px = 0U;
			shift = 0U;
			cht_commit_window(top, sel, total, m4, en_cnt, 1U);
			continue;
		}

		if (keys & (J_UP | J_DOWN | J_LEFT | J_RIGHT))
		{
			UINT8 old_sel = sel, old_top = top;
			shift = 0U;

			if (keys & J_UP)
				sel = sel ? (UINT8)(sel - 1U) : (UINT8)(total - 1U);
			else if (keys & J_DOWN)
				sel = ((UINT8)(sel + 1U) < total) ? (UINT8)(sel + 1U) : 0U;
			else if (keys & J_LEFT)
				sel = (sel >= 6U) ? (UINT8)(sel - 6U) : 0U;
			else
				sel = ((UINT16)sel + 6U < total) ? (UINT8)(sel + 6U) : (UINT8)(total - 1U);

			if (total <= 6U) top = 0U;
			else
			{
				if (sel < top) top = sel;
				else if (sel >= (UINT8)(top + 6U)) top = (UINT8)(sel - 5U);
				if ((UINT16)top + 6U > total) top = (UINT8)(total - 6U);
			}

			if (top != old_top)
			{
				last_px = 0U;
				cht_commit_window(top, sel, total, m4, en_cnt, 0U);
			}
			else
			{
				const UINT8 *restore_row = (const UINT8 *)0;
				UINT8 restore_y = 0U;
				if (last_px != 0U)
				{
					cht_stage_row(raw, old_sel, total, m4, 0U);
					restore_row = raw;
					restore_y = CHT_ROW6_Y(old_sel - old_top);
					last_px = 0U;
				}
				s6_blast_cheat_frame_b((const UINT8 *)0, restore_row, restore_y,
				                       16U, CHT_CUR6_Y(sel - top),
				                       en_cnt ? S4_BAR_CHEAT_OFF : S4_BAR_CHEAT_ON,
				                       (UINT16)(sel + 1U), total);
			}
		}
	}
}

/* Relocated s4_rounded_box to Bank 41 (fav.c) for Bank 44 headroom */

extern UINT8 s4_wide_lcol[10];
extern UINT8 s4_wide_rcol[10];

static void s6_exp1_slot_to_raw16(const UINT8 *src216, UINT8 lcol, UINT8 rcol, UINT8 *dst384)
{
	UINT8 ry, c, m, col, p0, p1;
	UINT8 *row;

	cht_init_raw16(dst384);
	for (ry = 1U; ry <= 10U; ry++)
	{
		const UINT8 *sr = &src216[(UINT8)(ry * 18U)];
		row = &dst384[(UINT16)ry * 32U];
		for (c = 0U; c < 16U; c++)
		{
			m   = sr[(UINT8)(c + 1U)];
			col = (c < 8U) ? lcol : rcol;
			p1  = m;
			if (cgb_mode)
				p0 = (col == 2U) ? (UINT8)(~m) : 0xFFU;
			else
				p0 = (col == 2U) ? 0x00U : m;
			row[(UINT8)(c << 1)]       = p0;
			row[(UINT8)((c << 1) + 1)] = p1;
		}
		row[0]  |= 0x80U; row[1]  |= 0x80U;
		row[30] |= 0x01U; row[31] |= 0x01U;
	}
}

/* Converts 5 staged card16 slots in s4_page_buf[0..1079] into hdr_out384 (WRAM or SRAM30) + s4_page_buf[0..1535] with 0 B stack! */
void s6_expand_5slots_raw16_b(UINT8 *hdr_out384) __banked
{
	UINT8 *tmp216 = &s4_page_buf[1536];
	UINT8 s;

	s6_exp1_slot_to_raw16(&s4_page_buf[0], s4_wide_lcol[0], s4_wide_rcol[0], &s4_page_buf[1152]);
	if ((((UINT8)((UINT16)hdr_out384 >> 8)) & 0xE0U) == 0xA0U)
		cht_stash_sram30((UINT16)hdr_out384, &s4_page_buf[1152], 384U);
	else
		memcpy(hdr_out384, &s4_page_buf[1152], 384U);

	cht_stash_sram30(0xB980U, &s4_page_buf[384], 48U);
	for (s = 4U; s >= 2U; s--)
	{
		memcpy(tmp216, &s4_page_buf[(UINT16)s * 216U], 216U);
		s6_exp1_slot_to_raw16(tmp216, s4_wide_lcol[s], s4_wide_rcol[s], &s4_page_buf[(UINT16)(s - 1U) * 384U]);
	}
	memcpy(tmp216, &s4_page_buf[216], 168U);
	HW_BANK = S6_UI_SRAM_BANK;
	hw_set_page(A000Address_SRAM);
	memcpy(&tmp216[168], (const void *)0xB980U, 48U);
	cht_unmap_tf();
	s6_exp1_slot_to_raw16(tmp216, s4_wide_lcol[1], s4_wide_rcol[1], &s4_page_buf[0]);
}

static const UINT8 cht_key_w_masks[90] = {
  0x00,0x00,0x00,0x00,0x00,0xC0,0x01,0x20,0x01,0xE0,0x01,0x20,0x01,0x20,0x00,0x00,
  0x00,0x00,0x00,0x00,0x00,0x00,0x01,0xC0,0x01,0x20,0x01,0xC0,0x01,0x20,0x01,0xC0,
  0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x0E,0xE0,0x08,0x80,0x0E,0xC0,0x02,0x80,
  0x0E,0xE0,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x0E,0xE0,0x08,0x40,0x0E,0x40,
  0x02,0x40,0x0E,0x40,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x02,0x80,0x06,0xC0,
  0x0E,0xE0,0x06,0xC0,0x02,0x80,0x00,0x00,0x00,0x00,
};

void s6_stage_bar200_from_scratch_b(UINT8 k0, UINT8 k1, UINT8 k2, const UINT8 *scratch140, UINT8 *out200) __banked
{
	const UINT8 *t0  = &scratch140[0];
	const UINT8 *t1  = &scratch140[30];
	const UINT8 *t2  = &scratch140[60];
	const UINT8 *cnt = &scratch140[100];
	UINT8 r;

	for (r = 0U; r < 10U; r++)
	{
		UINT8 *d = &out200[(UINT8)(r * 20U)];
		UINT8 r3 = (UINT8)(r * 3U);
		UINT8 r4 = (UINT8)(r << 2);

		if (r == 0U || k0 >= 5U) { d[0] = 0U; d[1] = 0U; }
		else {
			const UINT8 *m = &cht_key_w_masks[(UINT8)(k0 * 18U + ((r - 1U) << 1))];
			d[0] = m[0]; d[1] = m[1];
		}
		d[2] = t0[r3]; d[3] = t0[(UINT8)(r3 + 1U)]; d[4] = t0[(UINT8)(r3 + 2U)];

		if (r == 0U || k1 >= 5U) { d[5] = 0U; d[6] = 0U; }
		else {
			const UINT8 *m = &cht_key_w_masks[(UINT8)(k1 * 18U + ((r - 1U) << 1))];
			d[5] = m[0]; d[6] = m[1];
		}
		d[7] = t1[r3]; d[8] = t1[(UINT8)(r3 + 1U)]; d[9] = t1[(UINT8)(r3 + 2U)];

		if (r == 0U || k2 >= 5U) { d[10] = 0U; d[11] = 0U; }
		else {
			const UINT8 *m = &cht_key_w_masks[(UINT8)(k2 * 18U + ((r - 1U) << 1))];
			d[10] = m[0]; d[11] = m[1];
		}
		d[12] = t2[r4]; d[13] = t2[(UINT8)(r4 + 1U)]; d[14] = t2[(UINT8)(r4 + 2U)]; d[15] = t2[(UINT8)(r4 + 3U)];
		d[16] = cnt[r4]; d[17] = cnt[(UINT8)(r4 + 1U)]; d[18] = cnt[(UINT8)(r4 + 2U)]; d[19] = cnt[(UINT8)(r4 + 3U)];
	}
}

void s6_stage_bar200_b(UINT8 k0, UINT8 k1, UINT8 k2, UINT8 *out200) __banked
{
	s6_stage_bar200_from_scratch_b(k0, k1, k2, &s4_page_buf[1536], out200);
}

/* ============================================================================
   v6.7 Battery-SRAM Last-Patched Game Cache (0 SD writes on repeat launch!)
   ========================================================================== */
void cheat_boot_sync(void) __banked
{
	extern void cht_b41_mark_warm_boot(void) __banked;
	if (cfg_dry) cht_b41_dir_idx_inv();
	else         cht_b41_mark_warm_boot();
	if (cfg_dry)
	{
		cht_patch_cache_inv_b();
		cht_map_sram();
		CHT_TMP_META_PTR->magic0 = 0U;
		CHT_TMP_META_PTR->magic1 = 0U;
		CHT_HDR_PTR->magic0 = 0U;
		CHT_HDR_PTR->magic1 = 0U;
		CHT_HDR_PTR->has_file = 0U;
		CHT_HDR_PTR->dirty_cfg = 0U;
		cht_unmap_tf();
	}
	else
	{
		cheat_flush_pending();
		s_cht_hdr_unver = 1U;
	}
}
