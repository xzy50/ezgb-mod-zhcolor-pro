#pragma bank 61
#include <gb/gb.h>
#include <string.h>
#include "ezgb_hw.h"

#ifdef LANG_ZH
#include "ff.h"
#include "main.h"
#include "ml_fold_b2.inc"

extern WCHAR cp_raw_u2o(WCHAR chr);
extern WCHAR cp_raw_o2u(WCHAR chr);
extern UINT8 cp_u2o_needs_sfn;
extern FM_FILE_FS *pFilename_buffer;
extern UINT16 game_folder_total;

static UINT8 ml_is_renderable_oem(UINT16 oem)
{
	UINT8 c1, c2, idx94;
	if (oem >= 0x0020U && oem <= 0x007EU) return 1U;
	c1 = (UINT8)(oem >> 8);
	c2 = (UINT8)oem;
	if (c2 < 0xA1U || c2 > 0xFEU) return 0U;
	if (c1 >= 0xB0U && c1 <= 0xF7U)
	{
		if (c1 == 0xD7U && c2 >= 0xFAU) return 0U;
		return 1U;
	}
	if (c1 >= 0xA1U && c1 <= 0xA9U)
	{
		idx94 = (UINT8)(c2 - 0xA1U);
		return (UINT8)((ml_a1_a9_mask[(UINT8)((c1 - 0xA1U) * 12U + (idx94 >> 3))] & (UINT8)(1U << (idx94 & 7U))) != 0U);
	}
	return 0U;
}

static UINT16 ml_bsearch_fold(UINT16 key)
{
	const UINT16 *base = ml_fold_tbl;
	if (base[(ML_FOLD_COUNT - 2048U) * 2U] <= key) base += (ML_FOLD_COUNT - 2048U) * 2U;
	if (base[1024U * 2U] <= key) base += 1024U * 2U;
	if (base[ 512U * 2U] <= key) base +=  512U * 2U;
	if (base[ 256U * 2U] <= key) base +=  256U * 2U;
	if (base[ 128U * 2U] <= key) base +=  128U * 2U;
	if (base[  64U * 2U] <= key) base +=   64U * 2U;
	if (base[  32U * 2U] <= key) base +=   32U * 2U;
	if (base[  16U * 2U] <= key) base +=   16U * 2U;
	if (base[   8U * 2U] <= key) base +=    8U * 2U;
	if (base[   4U * 2U] <= key) base +=    4U * 2U;
	if (base[   2U * 2U] <= key) base +=    2U * 2U;
	if (base[   1U * 2U] <= key) base +=    1U * 2U;
	return (base[0] == key) ? base[1] : 0U;
}

/* Precompose macOS NFD Kana dakuten (U+3099/FF9E) & handakuten (U+309A/FF9F) */
static WCHAR ml_compose_dakuten(WCHAR base, UINT8 is_handaku)
{
	/* Halfwidth Katakana -> Fullwidth Katakana first so dakuten composes cleanly */
	if (base >= 0xFF66U && base <= 0xFF9DU)
	{
		UINT16 fo = ml_bsearch_fold(base);
		if (fo >= 0xA5A1U && fo <= 0xA5F6U)
			base = (WCHAR)(0x30A0U + (fo - 0xA5A0U));
	}
	if (is_handaku)
	{
		/* ha/hi/fu/he/ho (+2): Hira 306F..307B step 3, Kata 30CF..30DB step 3 */
		if ((base >= 0x306FU && base <= 0x307BU) || (base >= 0x30CFU && base <= 0x30DBU))
		{
			UINT8 d = (UINT8)((base - ((base < 0x30A0U) ? 0x306FU : 0x30CFU)) % 3U);
			if (d == 0U) return (WCHAR)(base + 2U);
		}
		return 0U;
	}
	/* Dakuten (+1): ka..to (304B..3068 / 30AB..30C8) & ha..ho (306F..307B / 30CF..30DB) & u->vu (30A6->30F4, 3046->3094) */
	if (base == 0x30A6U) return 0x30F4U;
	if (base == 0x3046U) return 0x3046U;
	if ((base >= 0x304BU && base <= 0x3062U) || (base >= 0x30ABU && base <= 0x30C2U))
	{
		UINT8 off = (UINT8)(base - ((base < 0x30A0U) ? 0x304BU : 0x30ABU));
		if ((off & 1U) == 0U) return (WCHAR)(base + 1U);
	}
	if (base == 0x3064U || base == 0x3066U || base == 0x3068U ||
	    base == 0x30C4U || base == 0x30C6U || base == 0x30C8U)
		return (WCHAR)(base + 1U);
	if ((base >= 0x306FU && base <= 0x307BU) || (base >= 0x30CFU && base <= 0x30DBU))
	{
		UINT8 d = (UINT8)((base - ((base < 0x30A0U) ? 0x306FU : 0x30CFU)) % 3U);
		if (d == 0U) return (WCHAR)(base + 1U);
	}
	return 0U;
}

WCHAR cp_fold_to_oem_b(WCHAR chr) __banked
{
	UINT16 oem;
	if (chr < 0x80U) return chr;
	oem = ml_bsearch_fold((UINT16)chr);
	if (oem != 0U) return (WCHAR)oem;
	oem = (UINT16)cp_raw_u2o(chr);
	if (ml_is_renderable_oem(oem)) return (WCHAR)oem;
	return 0xA1F5U; /* Verified GB2312 hollow square □ */
}

WCHAR cp_fold_uni_b(WCHAR chr) __banked
{
	UINT16 oem;
	if (chr < 0x80U) return chr;
	oem = ml_bsearch_fold((UINT16)chr);
	if (oem != 0U)
	{
		if (oem < 0x80U) return (WCHAR)oem;
		return cp_raw_o2u((WCHAR)oem);
	}
	oem = (UINT16)cp_raw_u2o(chr);
	if (ml_is_renderable_oem(oem)) return chr;
	return 0x25A1U; /* Unicode equivalent of 0xA1F5 □ */
}

UINT8 cp_u2o_fold_str_b(const WCHAR *wsrc, UINT8 *dst) __banked
{
	UINT8 len = 0U, flags = 0U;
	UINT16 i = 0U;

	while (wsrc[i] != 0U && wsrc[i] != 0xFFFFU)
	{
		WCHAR w = wsrc[i++];
		WCHAR nxt = wsrc[i];
		UINT16 oem;

		/* Skip stray leading combining marks */
		if ((w >= 0x0300U && w <= 0x036FU) || w == 0x3099U || w == 0x309AU || w == 0xFF9EU || w == 0xFF9FU)
		{
			flags |= 1U;
			continue;
		}
		/* Collapse UTF-16 surrogate pairs (Emoji / CJK Ext-B..G > U+FFFF) into 1 single □ */
		if (w >= 0xD800U && w <= 0xDBFFU)
		{
			if (nxt >= 0xDC00U && nxt <= 0xDFFFU) i++;
			flags |= 3U;
			oem = 0xA1F5U;
			goto emit_oem;
		}
		if (w >= 0xDC00U && w <= 0xDFFFU)
		{
			flags |= 3U;
			oem = 0xA1F5U;
			goto emit_oem;
		}

		/* Absorb trailing Latin combining diacritics (macOS NFD e + U+0301 -> e) */
		while (nxt >= 0x0300U && nxt <= 0x036FU)
		{
			flags |= 1U;
			i++;
			nxt = wsrc[i];
		}
		/* Precompose macOS NFD Japanese dakuten / handakuten (ホ + U+309A -> ポ) */
		if (nxt == 0x3099U || nxt == 0xFF9EU || nxt == 0x309AU || nxt == 0xFF9FU)
		{
			WCHAR comp = ml_compose_dakuten(w, (UINT8)(nxt == 0x309AU || nxt == 0xFF9FU));
			flags |= 1U;
			i++;
			if (comp != 0U) w = comp;
		}

		if (w < 0x80U)
		{
			oem = (UINT16)w;
		}
		else
		{
			oem = ml_bsearch_fold((UINT16)w);
			if (oem == 0U)
			{
				oem = (UINT16)cp_raw_u2o(w);
				if (!ml_is_renderable_oem(oem))
				{
					oem = 0xA1F5U;
					flags |= 2U;
				}
			}
		}

	emit_oem:
		if (oem >= 0x100U)
		{
			if (len >= 248U) { len = 0U; break; }
			dst[len++] = (UINT8)(oem >> 8);
			dst[len++] = (UINT8)oem;
		}
		else
		{
			if (len >= 249U) { len = 0U; break; }
			dst[len++] = (UINT8)oem;
		}
	}
	dst[len] = 0U;
	cp_u2o_needs_sfn = (len != 0U) ? flags : 0U;
	return len;
}

/* Resolve exact open filename for entry_idx: uses folded display LFN normally,
   and transparently falls back to exact 8.3 SFN on macOS NFD length-changed names
   or multi-□ collisions (e.g. 포켓몬.gbc vs 디지몬.gbc in the same folder)! */
void s6_resolve_open_name_b(UINT16 entry_idx, char *out_name) __banked
{
	UINT8 saved_bank = HW_BANK;
	const FM_FILE_FS *e;
	UINT8 len, flags, use_sfn = 0U;
	char sfn_buf[13];

	hw_set_page(A000Address_SRAM);
	HW_BANK = (UINT8)(Folder_sram_bank + (UINT8)(entry_idx >> 5));
	e = &pFilename_buffer[entry_idx & 31U];
	len = e->fn_len;
	if (len > 249U) len = (UINT8)strlen((const char *)e->filename);
	memcpy(out_name, e->filename, len);
	out_name[len] = 0;

	if (len <= 234U && e->filename[(UINT8)(len + 1U)] == 0x5AU)
	{
		flags = e->filename[(UINT8)(len + 14U)];
		memcpy(sfn_buf, &e->filename[(UINT8)(len + 2U)], 12U);
		sfn_buf[12] = 0;
		if ((flags & 1U) != 0U)
		{
			use_sfn = 1U;
		}
		else if ((flags & 2U) != 0U)
		{
			UINT16 j;
			for (j = 0U; j < game_folder_total; j++)
			{
				const FM_FILE_FS *je;
				if (j == entry_idx) continue;
				HW_BANK = (UINT8)(Folder_sram_bank + (UINT8)(j >> 5));
				je = &pFilename_buffer[j & 31U];
				if (je->fn_len == len && memcmp(je->filename, out_name, len) == 0)
				{
					use_sfn = 1U;
					break;
				}
			}
		}
		if (use_sfn && sfn_buf[0] != 0)
			strcpy(out_name, sfn_buf);
	}
	HW_BANK = saved_bank;
	hw_set_page(A000Address_TF);
}

UINT32 cp_hash_wstem_oem_b(const WCHAR *wsrc, UINT8 wlen, WCHAR *ck64, WCHAR *cv64) __banked
{
	UINT16 h_lo = 0x9DC5U, h_hi = 0x811CU;
	UINT8 i = 0U;

	while (i < wlen)
	{
		WCHAR w = wsrc[i++];
		WCHAR nxt = (i < wlen) ? wsrc[i] : 0U;
		UINT16 oem;

		if ((w >= 0x0300U && w <= 0x036FU) || w == 0x3099U || w == 0x309AU || w == 0xFF9EU || w == 0xFF9FU)
			continue;
		if (w >= 0xD800U && w <= 0xDBFFU)
		{
			if (nxt >= 0xDC00U && nxt <= 0xDFFFU) i++;
			oem = 0xA1F5U;
			goto feed_tok;
		}
		if (w >= 0xDC00U && w <= 0xDFFFU)
		{
			oem = 0xA1F5U;
			goto feed_tok;
		}
		while (nxt >= 0x0300U && nxt <= 0x036FU)
		{
			i++;
			nxt = (i < wlen) ? wsrc[i] : 0U;
		}
		if (nxt == 0x3099U || nxt == 0xFF9EU || nxt == 0x309AU || nxt == 0xFF9FU)
		{
			WCHAR comp = ml_compose_dakuten(w, (UINT8)(nxt == 0x309AU || nxt == 0xFF9FU));
			i++;
			if (comp != 0U) w = comp;
		}
		if (w < 0x80U)
		{
			oem = (UINT16)w;
		}
		else
		{
			UINT8 slot = (UINT8)(((UINT8)w ^ (UINT8)(w >> 5)) & 63U);
			if (ck64[slot] == w)
			{
				oem = cv64[slot];
			}
			else
			{
				oem = ml_bsearch_fold((UINT16)w);
				if (oem == 0U)
				{
					oem = (UINT16)cp_raw_u2o(w);
					if (!ml_is_renderable_oem(oem))
						oem = 0xA1F5U;
				}
				ck64[slot] = w;
				cv64[slot] = oem;
			}
		}
	feed_tok:
		if (oem >= (UINT16)'a' && oem <= (UINT16)'z')
			oem = (UINT16)(oem - 0x20U);
		h_lo = (UINT16)((h_lo << 1) | (h_lo >> 15)) ^ oem;
		h_hi = (UINT16)((h_hi << 1) | (h_hi >> 15)) + (UINT16)(h_lo ^ 0x9E37U);
	}
	h_lo ^= (UINT16)(h_hi >> 3) ^ (UINT16)(h_lo << 7);
	h_hi += (UINT16)(h_lo << 5) ^ (UINT16)(h_lo >> 9);
	if ((h_lo | h_hi) == 0U) h_lo = 1U;
	return ((UINT32)h_hi << 16) | (UINT32)h_lo;
}
#endif
