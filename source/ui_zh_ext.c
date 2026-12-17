/* ============================================================================
   ui_zh_ext.c  -  Bank 1 Palette Control, 18-Tile Wide Staging (10px & 12px),
                   Footer Bar Compositors, SRAM-Bank-30 Off-Screen 2bpp Popup/
                   Body Tile-Stream Compositors & VBlank LCD-Off Launch Handoff
   ========================================================================== */

#include <gb/gb.h>
#include <gb/cgb.h>
#include <string.h>

#pragma bank 47
#define S6_ROW_W_SLICES S6_EXT_ROW_W_SLICES
#define S6_DMG_ROW_SLICES S6_EXT_DMG_ROW_SLICES
#include "s6_small_slices.inc"
#undef S6_ROW_W_SLICES
#undef S6_DMG_ROW_SLICES

#include "ezgb_hw.h"
#include "main.h"
#include "ui_zh.h"
#include "ezcfg.h"
#include "s4_assets.h"
#include "zh_str.h"
#include "theme_wp.h"
#include "wavplay_viz.h"

extern const UINT8 ASC_DATA[1536];
extern UINT8 zh_gbuf[24];
extern UINT8 s4_page_buf[1808];
extern UINT8 s4_wide_lcol[10];
extern UINT8 s4_wide_rcol[10];
extern UINT8 s6_wide_c10;
extern UINT8 s4_page_kinds[10];
extern void s4_copy_sd512(UINT8 *dst, const UINT8 *src);

extern UINT8 zh_punct_in(UINT8 c1, UINT8 c2);
extern UINT16 zh_glyph_in(UINT8 c1, UINT8 c2, UINT8 *page);

#include "s4_assets_b1.inc"

void s4_apply_palettes(void) __banked
{
	if (!cgb_mode)
	{
		BGP_REG  = 0xE4U;
		OBP0_REG = 0xE4U;
		OBP1_REG = 0xE4U;
		return;
	}

	th_apply_all_pals_b();
}

/* Single-VBlank zero-tear palette masker/unmasker for body & dialog transitions! */
static void s6_bcpd8(const UINT8 *p)
{
	BCPD_REG = p[0]; BCPD_REG = p[1]; BCPD_REG = p[2]; BCPD_REG = p[3];
	BCPD_REG = p[4]; BCPD_REG = p[5]; BCPD_REG = p[6]; BCPD_REG = p[7];
}

static void s6_ocpd8(const UINT8 *p)
{
	OCPD_REG = p[0]; OCPD_REG = p[1]; OCPD_REG = p[2]; OCPD_REG = p[3];
	OCPD_REG = p[4]; OCPD_REG = p[5]; OCPD_REG = p[6]; OCPD_REG = p[7];
}

void s6_mask_body_pal(UINT8 mode) __banked
{
	if (mode == S6_MASK_OBP5_GBC)
	{
		if (!cgb_mode) return;
		OCPS_REG = (UINT8)(0x80U | (5U << 3));
		s6_ocpd8(th_obp5_gbc8);
		return;
	}

	if (mode < S6_MASK_NOWAIT_CARD)
		wait_vbl_done();

	if (!cgb_mode)
	{
		BGP_REG = 0xE4U;
		return;
	}

	if (mode == S6_MASK_UNMASK_BK || mode == S6_MASK_NOWAIT_BK)
	{
		BCPS_REG = 0x9AU; BCPD_REG = th_book8[0]; BCPD_REG = th_book8[1];
		BCPS_REG = 0xA2U; BCPD_REG = th_book8[0]; BCPD_REG = th_book8[1];
		BCPS_REG = (UINT8)(0x80U | (6U << 3));
		s6_bcpd8(th_book8);
		OCPS_REG = (UINT8)(0x80U | (5U << 3));
		s6_ocpd8(th_obp5_bmk8);
	}
	else if (mode == S6_MASK_UNMASK_CARD || mode == S6_MASK_NOWAIT_CARD)
	{
		BCPS_REG = (UINT8)(0x80U | (6U << 3));
		s6_bcpd8(th_card8);
	}
	else /* S6_MASK_UNMASK_UI / S6_MASK_NOWAIT_UI */
	{
		BCPS_REG = 0x9AU; BCPD_REG = th_bgp0_8[0]; BCPD_REG = th_bgp0_8[1];
		BCPS_REG = 0xA2U; BCPD_REG = th_bgp0_8[0]; BCPD_REG = th_bgp0_8[1];
		BCPS_REG = (UINT8)(0x80U | (5U << 3));
		s6_bcpd8(th_bgp56_16);
		s6_bcpd8(th_bgp56_16 + 8U);
		OCPS_REG = (UINT8)(0x80U | (5U << 3));
		s6_ocpd8(th_obp5_gbc8);
	}
}



void s4_prepare_launch(void) __banked
{
	UINT8 i;

	NR52_REG = 0x00U;

	if (LCDC_REG & 0x80U)
	{
		while (LY_REG >= 144U) {}
		while (LY_REG < 144U) {}
		HIDE_SPRITES;
		BGP_REG  = 0x00U;
		OBP0_REG = 0x00U;
		OBP1_REG = 0x00U;
		if (cgb_mode)
		{
			BCPS_REG = 0x80U;
			OCPS_REG = 0x80U;
			for (i = 0U; i < 64U; i++)
			{
				BCPD_REG = 0xFFU;
				OCPD_REG = 0xFFU;
			}
		}
		while (LY_REG >= 144U) {}
		while (LY_REG < 144U) {}
		LCDC_REG = 0x00U;
	}

	disable_interrupts();
	IE_REG = 0x00U;
	P1_REG = 0x30U;
	IF_REG = 0x00U;

	/* Pan Docs CGB STOP hardware rule: deselect BOTH P14 & P15 (P1=0x30) with IE=0 BEFORE STOP!
	   Otherwise holding A/START during fast launch enters infinite HALT with LCDC=0 (white screen)! */
	if (cgb_mode && (KEY1_REG & 0x80U))
	{
		__asm
		xor	a, a
		ldh	(0xFF), a
		ld	a, #0x30
		ldh	(0x00), a
		ld	a, #0x01
		ldh	(0x4D), a
		stop
		nop
		xor	a, a
		ldh	(0x0F), a
		__endasm;
	}
}

UINT16 s4_text10_width(const UINT8 *s) __banked
{
	UINT16 w = 0U;
	UINT8 c1, c2;

	if (!s) return 0U;
	while (*s)
	{
		c1 = *s++;
		if (c1 < 0x80U) { w += ZH_ASC_W; continue; }
		if (*s == 0U) break;
		c2 = *s++;
		if (zh_punct_in(c1, c2) != 0U) w += ZH_ASC_W;
		else                           w += ZH_HZ10_W;
	}
	return w;
}

UINT16 s4_text12_width(const UINT8 *s) __banked
{
	UINT16 w = 0U;
	UINT8 c1, c2, pg;

	if (!s) return 0U;
	while (*s)
	{
		c1 = *s++;
		if (c1 < 0x80U) { w += ZH_ASC_W; continue; }
		if (*s == 0U) break;
		c2 = *s++;
		if (zh_punct_in(c1, c2) != 0U) w += ZH_ASC_W;
		else if (zh_glyph_in(c1, c2, &pg) != 0xFFFFU) w += ZH_HZ_W;
	}
	return w;
}

UINT16 s4_list_text_width(const UINT8 *s) __banked
{
	return cfg_font_small ? s4_text10_width(s) : s4_text12_width(s);
}

/* ============================================================================
   18-Tile Wide Offscreen Row Compositor
   ========================================================================== */

void s6_wide_begin_ex(UINT8 count, UINT8 compact10) __banked
{
	UINT8 i;
	UINT16 stride = compact10 ? 180U : 216U;
	UINT8 max_c   = compact10 ? 10U  : 8U;

	s6_wide_c10 = compact10 ? 1U : 0U;
	if (count > max_c) count = max_c;
	memset(s4_page_buf, 0, (UINT16)count * stride);
	for (i = 0U; i < 10U; i++)
	{
		s4_wide_lcol[i] = 3U;
		s4_wide_rcol[i] = 3U;
	}
}

void s4_wide_begin(UINT8 count) __banked
{
	s6_wide_begin_ex(count, 0U);
}

void s4_wide_colors(UINT8 slot, UINT8 lcol, UINT8 rcol) __banked
{
	if (slot < 10U)
	{
		s4_wide_lcol[slot] = lcol;
		s4_wide_rcol[slot] = rcol;
	}
}

static void s4_wide_or_glyph(UINT8 *slot_buf, UINT8 x, UINT8 y_in, UINT8 h, UINT8 max_lines, UINT8 bpr, const UINT8 *g)
{
	UINT8 xr, col, sh, inv, r, b0, b1, m0, m1, m2;
	UINT8 *p;

	if (x < 8U || x >= 152U) return;
	xr  = (UINT8)(x - 8U);
	col = (UINT8)(xr >> 3);
	sh  = (UINT8)(xr & 7U);
	inv = (UINT8)(8U - sh);
	p   = &slot_buf[(UINT8)(y_in * 18U + col)];

	for (r = 0U; r < h; r++, p += 18U)
	{
		if ((UINT8)(y_in + r) >= max_lines) break;
		if (bpr == 1U)
		{
			b0 = g[r];
			if (!b0) continue;
			if (sh == 0U)
			{
				p[0] |= b0;
			}
			else
			{
				p[0] |= (UINT8)(b0 >> sh);
				if (col < 17U) p[1] |= (UINT8)(b0 << inv);
			}
		}
		else
		{
			b0 = g[(UINT8)(r << 1)];
			b1 = g[(UINT8)((r << 1) + 1U)];
			if (!(b0 | b1)) continue;
			if (sh == 0U)
			{
				p[0] |= b0;
				if (col < 17U) p[1] |= b1;
			}
			else
			{
				m0 = (UINT8)(b0 >> sh);
				m1 = (UINT8)((UINT8)(b0 << inv) | (UINT8)(b1 >> sh));
				m2 = (UINT8)(b1 << inv);
				p[0] |= m0;
				if (col < 17U) p[1] |= m1;
				if (col < 16U) p[2] |= m2;
			}
		}
	}
}

UINT8 s4_wide_text12(UINT8 slot, UINT8 x, const UINT8 *s, UINT8 x_limit) __banked
{
	UINT8 *sb;
	UINT8 c1, c2, pa, page;
	UINT16 off;

	if (slot >= 8U || !s) return x;
	if (x_limit > 152U) x_limit = 152U;
	sb = &s4_page_buf[(UINT16)slot * 216U];

	while (*s)
	{
		c1 = *s++;
		if (c1 < 0x80U)
		{
			if ((UINT8)(x + ZH_ASC_W) > x_limit) break;
			s4_wide_or_glyph(sb, x, 0U, 12U, 12U, 1U, &ASC_DATA[(UINT16)c1 * 12U]);
			x = (UINT8)(x + ZH_ASC_W);
			continue;
		}
		if (*s == 0U) break;
		c2 = *s++;

		pa = zh_punct_in(c1, c2);
		if (pa != 0U)
		{
			if ((UINT8)(x + ZH_ASC_W) > x_limit) break;
			s4_wide_or_glyph(sb, x, 0U, 12U, 12U, 1U, &ASC_DATA[(UINT16)pa * 12U]);
			x = (UINT8)(x + ZH_ASC_W);
			continue;
		}

		if ((UINT8)(x + ZH_HZ_W) > x_limit) break;
		off = zh_glyph_in(c1, c2, &page);
		if (off == 0xFFFFU) continue;
		zh_fetch(page, off, zh_gbuf);
		s4_wide_or_glyph(sb, x, 0U, 12U, 12U, 2U, zh_gbuf);
		x = (UINT8)(x + ZH_HZ_W);
	}
	return x;
}

UINT8 s4_wide_text10(UINT8 slot, UINT8 x, const UINT8 *s, UINT8 x_limit) __banked
{
	UINT8 *sb;
	UINT8 c1, c2, pa;
	UINT8 max_s = s6_wide_c10 ? 10U  : 8U;
	UINT8 y_in  = s6_wide_c10 ? 0U   : 1U;
	UINT8 mline = s6_wide_c10 ? 10U  : 12U;
	UINT16 strd = s6_wide_c10 ? 180U : 216U;

	if (slot >= max_s || !s) return x;
	if (x_limit > 152U) x_limit = 152U;
	sb = &s4_page_buf[(UINT16)slot * strd];

	while (*s)
	{
		c1 = *s++;
		if (c1 < 0x80U)
		{
			if ((UINT8)(x + 6U) > x_limit) break;
			if (c1 >= 0x20U && c1 <= 0x7EU)
				s4_wide_or_glyph(sb, x, y_in, 10U, mline, 1U, &S4_ASC10[(UINT16)(c1 - 0x20U) * 10U]);
			x = (UINT8)(x + 6U);
			continue;
		}
		if (*s == 0U) break;
		c2 = *s++;

		pa = zh_punct_in(c1, c2);
		if (pa != 0U)
		{
			if ((UINT8)(x + 6U) > x_limit) break;
			if (pa >= 0x20U && pa <= 0x7EU)
				s4_wide_or_glyph(sb, x, y_in, 10U, mline, 1U, &S4_ASC10[(UINT16)(pa - 0x20U) * 10U]);
			x = (UINT8)(x + 6U);
			continue;
		}

		if ((UINT8)(x + 10U) > x_limit) break;
		if (zh_fetch10(c1, c2, zh_gbuf))
			s4_wide_or_glyph(sb, x, y_in, 10U, mline, 2U, zh_gbuf);
		x = (UINT8)(x + 10U);
	}
	return x;
}

/* ============================================================================
   SRAM Bank 30 Off-Screen 2bpp Hybrid Tile-Stream Packer & Compositors
   Memory layout inside 8 KB SRAM Bank 30 (0xA000..0xBFFF):
     - 0xA000..0xB17F : Raw 2bpp tile grid (up to 14 x 20 x 16B = 4,480 B),
                        packed in-place starting at dst = 0xA000. Because every
                        emitted packet satisfies packed_len <= raw_len (0 or 16 B
                        emitted per 16 or 32 B consumed), dst <= src holds at
                        every step with zero overwrite hazard.
     - 0xBE00..0xBF3F : Control tag stream (<= 320 B, 2,688 B clear of 0xB17F).
   ========================================================================== */

static UINT8 s6_pk_ncols, s6_pk_nrows;
static UINT8 s6_pk_rem_r, s6_pk_rem_c;
static UINT8 s6_pk_p0_or, s6_pk_p1_or, s6_pk_p0_and, s6_pk_xor;
static UINT16 s6_pk_tags;
static UINT16 s6_pk_src;

static void s6_pack_sram30_asm(void) __naked
{
	__asm
	push	bc
	ld	hl, #_s6_pk_src
	ld	a, (hl+)
	ld	h, (hl)
	ld	l, a		; HL = src
	ld	de, #0xA000		; DE = dst
	ld	a, #0x00
	ld	(#_s6_pk_tags), a
	ld	a, #0xBE
	ld	(#_s6_pk_tags + 1), a
	ld	a, (#_s6_pk_nrows)
	ld	(#_s6_pk_rem_r), a

pk_row_loop:
	ld	a, (#_s6_pk_ncols)
	ld	(#_s6_pk_rem_c), a

pk_col_loop:
	ld	a, (#_cgb_mode)
	or	a, a
	jp	Z, pk_emit_t1
	; Check 4-byte unchanged-VRAM tile sentinel (0x5A, 0xA5, 0x5A, 0xA5) -> Tag 9 (0 HBlanks!)
	ld	a, (hl)
	cp	a, #0x5A
	jr	NZ, pk_no_sent
	push	hl
	inc	hl
	ld	a, (hl+)
	cp	a, #0xA5
	jr	NZ, pk_sent_no
	ld	a, (hl+)
	cp	a, #0x5A
	jr	NZ, pk_sent_no
	ld	a, (hl)
	cp	a, #0xA5
	jr	NZ, pk_sent_no
	pop	hl
	ld	bc, #16
	add	hl, bc
	ld	a, (#_s6_pk_rem_c)
	dec	a
	ld	(#_s6_pk_rem_c), a
	ld	a, #9
	jp	pk_write_tag
pk_sent_no:
	pop	hl
pk_no_sent:
	ld	a, (#_s6_pk_rem_c)
	cp	a, #2
	jp	C, pk_emit_t1

	; Scan 32 bytes (2 tiles = 16 pairs of p0, p1) from HL
	push	hl
	push	de
	ld	b, #16
	ld	c, #0x00		; C = p0_or
	ld	d, #0x00		; D = p1_or
	ld	e, #0xFF		; E = p0_and
	xor	a, a
	ld	(#_s6_pk_xor), a
pk_scan16:
	ld	a, (hl+)		; p0
	push	af
	or	a, c
	ld	c, a
	pop	af
	push	af
	and	a, e
	ld	e, a
	pop	af
	xor	a, (hl)			; p0 ^ p1
	push	hl
	ld	hl, #_s6_pk_xor
	or	a, (hl)
	ld	(hl), a
	pop	hl
	ld	a, (hl+)		; p1
	or	a, d
	ld	d, a
	dec	b
	jr	NZ, pk_scan16

	ld	a, c
	ld	(#_s6_pk_p0_or), a
	ld	a, d
	ld	(#_s6_pk_p1_or), a
	ld	a, e
	ld	(#_s6_pk_p0_and), a
	pop	de
	pop	hl

	; 1. Both tiles pure 0x00? (p0_or == 0 && p1_or == 0)
	ld	a, (#_s6_pk_p0_or)
	ld	b, a
	ld	a, (#_s6_pk_p1_or)
	or	a, b
	jr	NZ, pk_not_zero

	; Check if 3rd tile also pure 0x00 (rem_c >= 3) -> Tag 7!
	ld	a, (#_s6_pk_rem_c)
	cp	a, #3
	jr	C, pk_emit_t5
	push	hl
	ld	bc, #32
	add	hl, bc
	ld	b, #16
	xor	a, a
pk_chk3:
	or	a, (hl)
	inc	hl
	dec	b
	jr	NZ, pk_chk3
	pop	hl
	or	a, a
	jr	NZ, pk_emit_t5

	; Emit Tag 7 (3 zero tiles, 0 data bytes)
	ld	bc, #48
	add	hl, bc
	ld	a, (#_s6_pk_rem_c)
	sub	a, #3
	ld	(#_s6_pk_rem_c), a
	ld	a, #7
	jp	pk_write_tag

pk_emit_t5:
	ld	bc, #32
	add	hl, bc
	ld	a, (#_s6_pk_rem_c)
	sub	a, #2
	ld	(#_s6_pk_rem_c), a
	ld	a, #5
	jp	pk_write_tag

pk_not_zero:
	; 2. p0_and == 0xFF? (Tag 6 if p1_or == 0, else Tag 4 copying odd bytes!)
	ld	a, (#_s6_pk_p0_and)
	cp	a, #0xFF
	jr	NZ, pk_not_ff
	ld	a, (#_s6_pk_p1_or)
	or	a, a
	jr	NZ, pk_emit_t4
	; Emit Tag 6 (2 pure card-white tiles, 0 data bytes)
	ld	bc, #32
	add	hl, bc
	ld	a, (#_s6_pk_rem_c)
	sub	a, #2
	ld	(#_s6_pk_rem_c), a
	ld	a, #6
	jp	pk_write_tag

pk_emit_t4:
	; Copy 16 odd bytes src[1,3..31] -> dst[0..15] (strictly in-place safe!)
	ld	b, #16
pk_cp_odd4:
	inc	hl
	ld	a, (hl+)
	ld	(de), a
	inc	de
	dec	b
	jr	NZ, pk_cp_odd4
	ld	a, (#_s6_pk_rem_c)
	sub	a, #2
	ld	(#_s6_pk_rem_c), a
	ld	a, #4
	jp	pk_write_tag

pk_not_ff:
	; 3. all_xor == 0? (Tag 2: p0 == p1, copy 16 even bytes!)
	ld	a, (#_s6_pk_xor)
	or	a, a
	jr	NZ, pk_not_eq
	ld	b, #16
pk_cp_even2:
	ld	a, (hl+)
	inc	hl
	ld	(de), a
	inc	de
	dec	b
	jr	NZ, pk_cp_even2
	ld	a, (#_s6_pk_rem_c)
	sub	a, #2
	ld	(#_s6_pk_rem_c), a
	ld	a, #2
	jp	pk_write_tag

pk_not_eq:
	; 4. p0_or == 0? (Tag 8: Dark-BG Color-2 p0 == 0x00, copy 16 odd bytes!)
	ld	a, (#_s6_pk_p0_or)
	or	a, a
	jr	NZ, pk_emit_t1
	ld	b, #16
pk_cp_odd8:
	inc	hl
	ld	a, (hl+)
	ld	(de), a
	inc	de
	dec	b
	jr	NZ, pk_cp_odd8
	ld	a, (#_s6_pk_rem_c)
	sub	a, #2
	ld	(#_s6_pk_rem_c), a
	ld	a, #8
	jr	pk_write_tag

pk_emit_t1:
	; Copy 16 bytes src -> dst (when dst != src, dst < src so forward copy is safe!)
	ld	a, h
	cp	a, d
	jr	NZ, pk_t1_cp
	ld	a, l
	cp	a, e
	jr	NZ, pk_t1_cp
	ld	bc, #16
	add	hl, bc
	ld	d, h
	ld	e, l
	jr	pk_t1_tag
pk_t1_cp:
	ld	b, #16
pk_t1_lp:
	ld	a, (hl+)
	ld	(de), a
	inc	de
	dec	b
	jr	NZ, pk_t1_lp
pk_t1_tag:
	ld	a, (#_s6_pk_rem_c)
	dec	a
	ld	(#_s6_pk_rem_c), a
	ld	a, #1

pk_write_tag:
	push	hl
	ld	hl, #_s6_pk_tags
	ld	c, (hl)
	inc	hl
	ld	b, (hl)
	ld	(bc), a
	inc	bc
	ld	(hl), b
	dec	hl
	ld	(hl), c
	pop	hl

	ld	a, (#_s6_pk_rem_c)
	or	a, a
	jp	NZ, pk_col_loop

	; End of tile-row: if ncols < 20 && rem_r > 1, emit Tag 3!
	ld	a, (#_s6_pk_rem_r)
	dec	a
	ld	(#_s6_pk_rem_r), a
	jr	Z, pk_all_done

	ld	a, (#_s6_pk_ncols)
	cp	a, #20
	jp	NC, pk_row_loop

	push	hl
	ld	hl, #_s6_pk_tags
	ld	c, (hl)
	inc	hl
	ld	b, (hl)
	ld	a, #3
	ld	(bc), a
	inc	bc
	ld	(hl), b
	dec	hl
	ld	(hl), c
	pop	hl
	jp	pk_row_loop

pk_all_done:
	ld	hl, #_s6_pk_tags
	ld	c, (hl)
	inc	hl
	ld	b, (hl)
	xor	a, a
	ld	(bc), a
	pop	bc
	ret
	__endasm;
}

static void s6_pack_sram30_from(UINT16 src_addr, UINT8 ncols, UINT8 nrows_ty)
{
	s6_pk_src   = src_addr;
	s6_pk_ncols = ncols;
	s6_pk_nrows = nrows_ty;
	s6_pack_sram30_asm();
}

void s6_stage_gdma3_and_pack_b(UINT8 ncols, UINT8 nrows_ty) __banked
{
	UINT8 gr = (ncols == 19U && nrows_ty >= 10U) ? 5U : ((ncols == 17U && nrows_ty >= 10U) ? 4U : 3U);
	if (cgb_mode && nrows_ty > gr)
	{
		UINT16 top_bytes = (UINT16)ncols * ((UINT16)gr << 4);
		UINT8 *gbuf = (UINT8 *)(((UINT16)s4_page_buf + 15U) & 0xFFF0U);
		memcpy(gbuf, (const void *)0xA000U, top_bytes);
		s6_pack_sram30_from((UINT16)(0xA000U + top_bytes), ncols, (UINT8)(nrows_ty - gr));
	}
	else
	{
		s6_pack_sram30_from(0xA000U, ncols, nrows_ty);
	}
}

/* Relocated s6_build_popup_sram30_b (17-col & 19-col Cheat-6) to Bank 60 for Bank 47 headroom! */

/* Stage full 20-col x 14-tile-row body (y=16..127) for Settings [设置] & Empty Views + Scrollbar */
extern void s6_fast_fill_wide_sram30_b(UINT8 nrows, UINT16 top_est, UINT16 total) __banked;
void s6_stage_wide_body20_sram30_b(UINT8 nrows, UINT16 top_est, UINT16 total) __banked
{
	UINT8 raw_only = (UINT8)((total & 0x8000U) != 0U);
	s6_fast_fill_wide_sram30_b(nrows, top_est, (UINT16)(total & 0x7FFFU));
	HW_BANK = S6_UI_SRAM_BANK;
	hw_set_page(A000Address_SRAM);
	if (!raw_only)
		s6_stage_gdma3_and_pack_b(20U, 14U);
	HW_BANK = 0U;
	hw_set_page(A000Address_TF);
}

void s6_pack_wide20_sram30_b(void) __banked
{
	HW_BANK = S6_UI_SRAM_BANK;
	hw_set_page(A000Address_SRAM);
	s6_stage_gdma3_and_pack_b(20U, 14U);
	HW_BANK = 0U;
	hw_set_page(A000Address_TF);
}


static void s6_sram30_or_glyph20(UINT8 x, UINT8 y, UINT8 gh, UINT8 bpr, const UINT8 *g, UINT8 col)
{
	UINT8 tc  = (UINT8)(x >> 3);
	UINT8 sh  = (UINT8)(x & 7U);
	UINT8 inv = (UINT8)(8U - sh);
	UINT8 r, b0, b1, m0, m1, m2;

	for (r = 0U; r < gh; r++)
	{
		UINT8 py = (UINT8)(y + r);
		UINT8 *tr;
		if (py < 16U || py >= 128U) continue;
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
		tr = (UINT8 *)(0xA000U + (UINT16)((UINT8)(py >> 3) - 2U) * 320U + (UINT8)((py & 7U) << 1));
		if (m0 && tc < 20U) { if (col & 1U) tr[(UINT16)tc << 4] |= m0; if (col & 2U) tr[((UINT16)tc << 4) + 1U] |= m0; }
		if (m1 && (UINT8)(tc + 1U) < 20U) { if (col & 1U) tr[(UINT16)(tc + 1U) << 4] |= m1; if (col & 2U) tr[((UINT16)(tc + 1U) << 4) + 1U] |= m1; }
		if (m2 && (UINT8)(tc + 2U) < 20U) { if (col & 1U) tr[(UINT16)(tc + 2U) << 4] |= m2; if (col & 2U) tr[((UINT16)(tc + 2U) << 4) + 1U] |= m2; }
	}
}

static void s6_sram30_text10(UINT8 x, UINT8 y, const UINT8 *s, UINT8 col, UINT8 x_limit)
{
	UINT8 c1, c2, pa;
	while (*s)
	{
		c1 = *s++;
		if (c1 < 0x80U)
		{
			if ((UINT8)(x + 6U) > x_limit) break;
			if (c1 >= 0x20U && c1 <= 0x7EU)
				s6_sram30_or_glyph20(x, y, 10U, 1U, &S4_ASC10[(UINT16)(c1 - 0x20U) * 10U], col);
			x = (UINT8)(x + 6U);
			continue;
		}
		if (*s == 0U) break;
		c2 = *s++;
		pa = zh_punct_in(c1, c2);
		if (pa != 0U)
		{
			if ((UINT8)(x + 6U) > x_limit) break;
			if (pa >= 0x20U && pa <= 0x7EU)
				s6_sram30_or_glyph20(x, y, 10U, 1U, &S4_ASC10[(UINT16)(pa - 0x20U) * 10U], col);
			x = (UINT8)(x + 6U);
			continue;
		}
		if ((UINT8)(x + 10U) > x_limit) break;
		if (zh_fetch10(c1, c2, zh_gbuf))
			s6_sram30_or_glyph20(x, y, 10U, 2U, zh_gbuf, col);
		x = (UINT8)(x + 10U);
	}
}

static void s6_sram30_text12(UINT8 x, UINT8 y, const UINT8 *s, UINT8 col, UINT8 x_limit)
{
	UINT8 c1, c2, pa, page;
	UINT16 off;
	while (*s)
	{
		c1 = *s++;
		if (c1 < 0x80U)
		{
			if ((UINT8)(x + 6U) > x_limit) break;
			s6_sram30_or_glyph20(x, y, 12U, 1U, &ASC_DATA[(UINT16)c1 * 12U], col);
			x = (UINT8)(x + 6U);
			continue;
		}
		if (*s == 0U) break;
		c2 = *s++;
		pa = zh_punct_in(c1, c2);
		if (pa != 0U)
		{
			if ((UINT8)(x + 6U) > x_limit) break;
			s6_sram30_or_glyph20(x, y, 12U, 1U, &ASC_DATA[(UINT16)pa * 12U], col);
			x = (UINT8)(x + 6U);
			continue;
		}
		if ((UINT8)(x + 12U) > x_limit) break;
		off = zh_glyph_in(c1, c2, &page);
		if (off != 0xFFFFU)
		{
			zh_fetch(page, off, zh_gbuf);
			s6_sram30_or_glyph20(x, y, 12U, 2U, zh_gbuf, col);
		}
		x = (UINT8)(x + 12U);
	}
}

void s6_stage_wav_body20_sram30_b(const UINT8 *title, const UINT8 *tot_mmss) __banked
{
	UINT8 *ab = (UINT8 *)((((UINT16)s4_page_buf + 15U) & 0xFFF0U) + 960U);
	wav_viz_stage_body_b(title, tot_mmss, ab);
	HW_BANK = S6_UI_SRAM_BANK;
	hw_set_page(A000Address_SRAM);
	s6_stage_gdma3_and_pack_b(20U, 14U);
	HW_BANK = 0U;
	hw_set_page(A000Address_TF);
}

/* Stage full 20-col x 14-tile-row E-Book first-open body (y=16..127) into SRAM Bank 30! */
void s6_stage_book_body20_sram30_b(const UINT8 *line9_200, UINT8 show_bmk) __banked
{
	static const UINT8 line_ys[10] = { 18U, 29U, 40U, 51U, 62U, 73U, 84U, 95U, 106U, 117U };
	UINT8 r, sy, c;
	(void)show_bmk;

	HW_BANK = S6_UI_SRAM_BANK;
	hw_set_page(A000Address_SRAM);
	memset((void *)0xA000U, 0, 4480U);

	/* 10 E-book content lines: lines 0..8 from s4_page_buf[0..1799], line 9 from line9_200 */
	for (r = 0U; r < 10U; r++)
	{
		const UINT8 *lb = (r < 9U) ? &s4_page_buf[(UINT16)r * 200U] : line9_200;
		for (sy = 0U; sy < 10U; sy++)
		{
			UINT8 py = (UINT8)(line_ys[r] + sy);
			UINT8 *trow = (UINT8 *)(0xA000U + (UINT16)((UINT8)(py >> 3) - 2U) * 320U + (UINT8)((py & 7U) << 1));
			const UINT8 *sr = &lb[(UINT16)sy * 20U];
			for (c = 0U; c < 20U; c++)
			{
				UINT8 m = sr[c];
				if (m) { trow[(UINT16)c << 4] = m; trow[((UINT16)c << 4) + 1U] = m; }
			}
		}
	}

	s6_stage_gdma3_and_pack_b(20U, 14U);
	HW_BANK = 0U;
	hw_set_page(A000Address_TF);
}

/* ============================================================================
   Zero-Flicker Bottom Bar 10px Compositors (y = 132..141)
   ========================================================================== */

static void s6_bar_or_cjk2(UINT8 *dst_cols, UINT8 ncols, const char *s)
{
	UINT8 cx = 0U;
	UINT8 c1, c2, r, col, sh, inv, b0, b1;
	const UINT8 *g;

	if (!s) return;
	while (*s)
	{
		c1 = (UINT8)*s++;
		if (c1 < 0x80U)
		{
			if (c1 >= 0x20U && c1 <= 0x7EU)
			{
				g   = &S4_ASC10[(UINT16)(c1 - 0x20U) * 10U];
				col = (UINT8)(cx >> 3);
				sh  = (UINT8)(cx & 7U);
				inv = (UINT8)(8U - sh);
				if (col < ncols)
				{
					for (r = 0U; r < 10U; r++)
					{
						b0 = g[r];
						if (!b0) continue;
						dst_cols[(UINT8)(r * ncols + col)] |= (UINT8)(b0 >> sh);
						if (sh && (UINT8)(col + 1U) < ncols)
							dst_cols[(UINT8)(r * ncols + col + 1U)] |= (UINT8)(b0 << inv);
					}
				}
			}
			cx = (UINT8)(cx + 6U);
			continue;
		}
		if (*s == 0) break;
		c2 = (UINT8)*s++;
		if (zh_fetch10(c1, c2, zh_gbuf))
		{
			col = (UINT8)(cx >> 3);
			sh  = (UINT8)(cx & 7U);
			inv = (UINT8)(8U - sh);
			if (col < ncols)
			{
				for (r = 0U; r < 10U; r++)
				{
					b0 = zh_gbuf[(UINT8)(r << 1)];
					b1 = zh_gbuf[(UINT8)((r << 1) + 1U)];
					if (!(b0 | b1)) continue;
					if (sh == 0U)
					{
						dst_cols[(UINT8)(r * ncols + col)] |= b0;
						if ((UINT8)(col + 1U) < ncols)
							dst_cols[(UINT8)(r * ncols + col + 1U)] |= b1;
					}
					else
					{
						dst_cols[(UINT8)(r * ncols + col)] |= (UINT8)(b0 >> sh);
						if ((UINT8)(col + 1U) < ncols)
							dst_cols[(UINT8)(r * ncols + col + 1U)] |= (UINT8)((UINT8)(b0 << inv) | (UINT8)(b1 >> sh));
						if ((UINT8)(col + 2U) < ncols)
							dst_cols[(UINT8)(r * ncols + col + 2U)] |= (UINT8)(b1 << inv);
					}
				}
			}
		}
		cx = (UINT8)(cx + 10U);
	}
}

void s6_stage_bar_text_b(UINT8 bar_mode, UINT8 *buf100) __banked
{
	const char *s0 = ZHS_KEY_OPEN;
	const char *s1 = ZHS_KEY_TAB;
	const char *s2 = ZHS_KEY_MENU;
	UINT8 is_sub = (UINT8)((bar_mode & 0x80U) != 0U);
	UINT8 m = (UINT8)(bar_mode & 0x7FU);

	memset(buf100, 0, 100U);

	if (m == S4_BAR_SD)
	{
		s0 = ZHS_KEY_OPEN;
		s1 = is_sub ? ZHS_KEY_UPDIR : ZHS_KEY_TAB;
		s2 = ZHS_KEY_MENU;
	}
	else if (m == S4_BAR_SRCH_SD)
	{
		s0 = ZHS_KEY_OPEN;
		s1 = ZHS_BTN_BACK;
		s2 = ZHS_KEY_MENU;
	}
	else if (m == S4_BAR_MEDIA)
	{
		s0 = ZHS_KEY_OPEN;
		s1 = ZHS_KEY_TAB;
		s2 = is_sub ? ZHS_KEY_UPDIR : 0;
	}
	else if (m == S4_BAR_SRCH_MEDIA)
	{
		s0 = ZHS_KEY_OPEN;
		s1 = ZHS_KEY_TAB;
		s2 = ZHS_BTN_BACK;
	}
	else if (m == S4_BAR_FAV)
	{
		s0 = ZHS_KEY_LAUNCH;
		s1 = ZHS_KEY_TAB;
		s2 = ZHS_KEY_MGR;
	}
	else if (m == S4_BAR_SET)
	{
		s0 = ZHS_KEY_EDIT;
		s1 = ZHS_KEY_TAB;
		s2 = ZHS_BTN_BACK;
	}
	else if (m == S4_BAR_PICK)
	{
		s0 = ZHS_KEY_PICK;
		s1 = ZHS_BTN_CANCEL;
		s2 = ZHS_KEY_UPDIR;
	}
	else if (m == S4_BAR_RECENT)
	{
		s0 = ZHS_KEY_LAUNCH;
		s1 = ZHS_KEY_MENU;
		s2 = ZHS_BTN_BACK;
	}
	else if (m == S4_BAR_MUSIC_PLAY || m == S4_BAR_CAS_PLAY)
	{
		s0 = ZHS_KEY_PAUSE;
		s1 = (m == S4_BAR_CAS_PLAY) ? ZHS_KEY_CASSETTE : ZHS_KEY_COLOR;
		s2 = ZHS_KEY_STYLE;
	}
	else if (m == S4_BAR_MUSIC_PAUSE || m == S4_BAR_CAS_PAUSE)
	{
		s0 = ZHS_KEY_PLAY;
		s1 = (m == S4_BAR_CAS_PAUSE) ? ZHS_KEY_CASSETTE : ZHS_KEY_COLOR;
		s2 = ZHS_KEY_STYLE;
	}
	else if (m == S4_BAR_DOC)
	{
		s0 = ZHS_KEY_PAGE;
		s1 = ZHS_KEY_BMK;
		s2 = ZHS_BTN_BACK;
	}
	else if (m == S4_BAR_CLOCK)
	{
		s0 = ZHS_KEY_FIELD;
		s1 = ZHS_BTN_SAVE;
		s2 = ZHS_BTN_CANCEL;
	}
	else if (m == S4_BAR_CHEAT_ON || m == S4_BAR_CHEAT_OFF)
	{
		s0 = ZHS_KEY_TOGGLE;
		s1 = (m == S4_BAR_CHEAT_ON) ? ZHS_KEY_ALLON : ZHS_KEY_ALLOFF;
		s2 = ZHS_BTN_BACK;
	}
	else if (m == S4_BAR_SEARCH)
	{
		s0 = ZHS_KEY_SELCHAR;
		s1 = ZHS_KEY_BKSP;
		s2 = ZHS_KEY_CONFIRM;
	}
	else if (m == S4_BAR_TH_MOD || m == S4_BAR_TH_PICK)
	{
		s0 = (m == S4_BAR_TH_PICK) ? ZHS_KEY_PICKIMG : ZHS_KEY_EDIT;
		s1 = ZHS_BTN_BACK;
		s2 = ZHS_KEY_PREVIEW;
	}
	else if (m == S4_BAR_MEDIA_HUB)
	{
		s0 = ZHS_KEY_OPEN;
		s1 = ZHS_KEY_TAB;
		s2 = 0;
	}
	else if (m == S4_BAR_HOMEDIR)
	{
		s0 = ZHS_KEY_ENTER;
		s1 = ZHS_KEY_SETHOME;
		s2 = ZHS_BTN_BACK;
	}
	else if (m == S4_BAR_TABORD_PICK || m == S4_BAR_TABORD_SWAP)
	{
		s0 = (m == S4_BAR_TABORD_SWAP) ? ZHS_KEY_SWAPSLOT : ZHS_KEY_PICKSLOT;
		s1 = ZHS_KEY_DEFAULT;
		s2 = (m == S4_BAR_TABORD_SWAP) ? ZHS_BTN_CANCEL : ZHS_BTN_BACK;
	}
	else
	{
		s0 = ZHS_BTN_OK;
		s1 = ZHS_BTN_BACK;
		s2 = 0;
	}

	s6_bar_or_cjk2(&buf100[0],  3U, s0);
	s6_bar_or_cjk2(&buf100[30], 3U, s1);
	s6_bar_or_cjk2(&buf100[60], 4U, s2);
}

/* Crisp 3x7 compact micro-digits ('/' + '0'..'9', rows 1..8) for >=7-char X/Y counters in 32px Cols 16..19 */
static const UINT8 S6_DIG3_8[11][8] = {
	{ 0x20U, 0x20U, 0x40U, 0x40U, 0x40U, 0x80U, 0x80U, 0x80U }, /* '/' */
	{ 0x00U, 0xE0U, 0xA0U, 0xA0U, 0xA0U, 0xA0U, 0xA0U, 0xE0U }, /* '0' */
	{ 0x00U, 0x40U, 0xC0U, 0x40U, 0x40U, 0x40U, 0x40U, 0xE0U }, /* '1' */
	{ 0x00U, 0xE0U, 0x20U, 0x20U, 0xE0U, 0x80U, 0x80U, 0xE0U }, /* '2' */
	{ 0x00U, 0xE0U, 0x20U, 0x20U, 0x60U, 0x20U, 0x20U, 0xE0U }, /* '3' */
	{ 0x00U, 0xA0U, 0xA0U, 0xA0U, 0xE0U, 0x20U, 0x20U, 0x20U }, /* '4' */
	{ 0x00U, 0xE0U, 0x80U, 0x80U, 0xE0U, 0x20U, 0x20U, 0xE0U }, /* '5' */
	{ 0x00U, 0xE0U, 0x80U, 0x80U, 0xE0U, 0xA0U, 0xA0U, 0xE0U }, /* '6' */
	{ 0x00U, 0xE0U, 0x20U, 0x20U, 0x40U, 0x40U, 0x40U, 0x40U }, /* '7' */
	{ 0x00U, 0xE0U, 0xA0U, 0xA0U, 0xE0U, 0xA0U, 0xA0U, 0xE0U }, /* '8' */
	{ 0x00U, 0xE0U, 0xA0U, 0xA0U, 0xE0U, 0x20U, 0x20U, 0xE0U }  /* '9' */
};

static char *s6_fmt_uint(char *p, UINT16 v)
{
	UINT8 started = 0U;
	if (v >= 10000U) { *p++ = (char)('0' + (UINT8)(v / 10000U)); v %= 10000U; started = 1U; }
	if (started || v >= 1000U) { *p++ = (char)('0' + (UINT8)(v / 1000U)); v %= 1000U; started = 1U; }
	if (started || v >= 100U)  { *p++ = (char)('0' + (UINT8)(v / 100U));  v %= 100U;  started = 1U; }
	if (started || v >= 10U)   { *p++ = (char)('0' + (UINT8)(v / 10U)); }
	*p++ = (char)('0' + (UINT8)(v % 10U));
	return p;
}

UINT8 s6_stage_bar_cnt_b(UINT16 idx, UINT16 total, UINT8 is_paged, UINT8 *buf40) __banked
{
	char cbuf[14];
	char *p = cbuf;
	UINT16 a, b;
	UINT8 vis = cfg_font_small ? 10U : 8U;
	UINT8 len, x0, xr, col, sh, inv, i, r, b0, b1;
	const UINT8 *g;

	memset(buf40, 0, 40U);

	if (is_paged == 2U)
	{
		UINT8 step_w, num_w;
		p = s6_fmt_uint(p, idx);
		*p = 0;
		len = (UINT8)(p - cbuf);
		step_w = (len <= 3U) ? 6U : 4U;
		num_w  = (UINT8)(len * step_w);
		x0 = (UINT8)((num_w + 10U <= 28U) ? (156U - (UINT8)(num_w + 10U)) : (160U - (UINT8)(num_w + 10U)));
		if (x0 < 128U) x0 = 128U;
		for (i = 0U; i < len; i++)
		{
			xr  = (UINT8)((x0 + (UINT8)(i * step_w)) - 128U);
			col = (UINT8)(xr >> 3);
			sh  = (UINT8)(xr & 7U);
			inv = (UINT8)(8U - sh);
			if (col >= 4U) break;
			if (step_w == 6U)
			{
				g = &S4_ASC10[(UINT16)((UINT8)cbuf[i] - 0x20U) * 10U];
				for (r = 0U; r < 10U; r++)
				{
					b0 = g[r];
					if (!b0) continue;
					buf40[(UINT8)(r * 4U + col)] |= (UINT8)(b0 >> sh);
					if (sh && (UINT8)(col + 1U) < 4U)
						buf40[(UINT8)(r * 4U + col + 1U)] |= (UINT8)(b0 << inv);
				}
			}
			else
			{
				g = S6_DIG3_8[(UINT8)((UINT8)cbuf[i] - (UINT8)'/')];
				for (r = 1U; r <= 8U; r++)
				{
					b0 = g[(UINT8)(r - 1U)];
					if (!b0) continue;
					buf40[(UINT8)(r * 4U + col)] |= (UINT8)(b0 >> sh);
					if (sh && (UINT8)(col + 1U) < 4U)
						buf40[(UINT8)(r * 4U + col + 1U)] |= (UINT8)(b0 << inv);
				}
			}
		}
		if (zh_fetch10((UINT8)ZHS_SRCH_UNIT[0], (UINT8)ZHS_SRCH_UNIT[1], zh_gbuf))
		{
			xr  = (UINT8)((x0 + num_w) - 128U);
			col = (UINT8)(xr >> 3);
			sh  = (UINT8)(xr & 7U);
			inv = (UINT8)(8U - sh);
			if (col < 4U)
			{
				for (r = 0U; r < 10U; r++)
				{
					b0 = zh_gbuf[(UINT8)(r << 1)];
					b1 = zh_gbuf[(UINT8)((r << 1) + 1U)];
					if (!(b0 | b1)) continue;
					if (sh == 0U)
					{
						buf40[(UINT8)(r * 4U + col)] |= b0;
						if ((UINT8)(col + 1U) < 4U) buf40[(UINT8)(r * 4U + col + 1U)] |= b1;
					}
					else
					{
						buf40[(UINT8)(r * 4U + col)] |= (UINT8)(b0 >> sh);
						if ((UINT8)(col + 1U) < 4U)
							buf40[(UINT8)(r * 4U + col + 1U)] |= (UINT8)((UINT8)(b0 << inv) | (UINT8)(b1 >> sh));
						if ((UINT8)(col + 2U) < 4U)
							buf40[(UINT8)(r * 4U + col + 2U)] |= (UINT8)(b1 << inv);
					}
				}
			}
		}
		return x0;
	}

	if (total == 0U)
	{
		a = 0U;
		b = 0U;
	}
	else if (is_paged)
	{
		a = (idx > 0U) ? (UINT16)(((idx - 1U) / vis) + 1U) : 1U;
		b = (UINT16)(((total - 1U) / vis) + 1U);
	}
	else
	{
		a = idx;
		b = total;
	}

	p = s6_fmt_uint(p, a);
	*p++ = '/';
	p = s6_fmt_uint(p, b);
	*p = 0;

	len = (UINT8)(p - cbuf);
	if (len <= 5U)
	{
		x0 = (UINT8)(156U - (UINT8)(len * 6U));
		if (x0 < 128U) x0 = 128U;
		for (i = 0U; i < len; i++)
		{
			xr  = (UINT8)((x0 + (UINT8)(i * 6U)) - 128U);
			col = (UINT8)(xr >> 3);
			sh  = (UINT8)(xr & 7U);
			inv = (UINT8)(8U - sh);
			if (col >= 4U) break;
			g = &S4_ASC10[(UINT16)((UINT8)cbuf[i] - 0x20U) * 10U];
			for (r = 0U; r < 10U; r++)
			{
				b0 = g[r];
				if (!b0) continue;
				buf40[(UINT8)(r * 4U + col)] |= (UINT8)(b0 >> sh);
				if (sh && (UINT8)(col + 1U) < 4U)
					buf40[(UINT8)(r * 4U + col + 1U)] |= (UINT8)(b0 << inv);
			}
		}
	}
	else
	{
		UINT8 std_tw = 0U, cur_x;
		for (i = 0U; i < len; i++)
			std_tw = (UINT8)(std_tw + ((cbuf[i] == '1') ? 4U : 5U));
		std_tw--;
		if (std_tw <= 30U)
		{
			x0 = (UINT8)(158U - std_tw);
			if (x0 < 128U) x0 = 128U;
			cur_x = x0;
			for (i = 0U; i < len; i++)
			{
				UINT8 ch  = (UINT8)cbuf[i];
				UINT8 adv = (ch == '1') ? 4U : 5U;
				UINT8 lsh = (ch == '1') ? 1U : 0U;
				if (cur_x >= 160U) break;
				xr  = (UINT8)(cur_x - 128U);
				col = (UINT8)(xr >> 3);
				sh  = (UINT8)(xr & 7U);
				inv = (UINT8)(8U - sh);
				if (col >= 4U) break;
				g = &S4_ASC10[(UINT16)(ch - 0x20U) * 10U];
				for (r = 0U; r < 10U; r++)
				{
					b0 = (UINT8)(g[r] << lsh);
					if (!b0) continue;
					buf40[(UINT8)(r * 4U + col)] |= (UINT8)(b0 >> sh);
					if (sh && (UINT8)(col + 1U) < 4U)
						buf40[(UINT8)(r * 4U + col + 1U)] |= (UINT8)(b0 << inv);
				}
				cur_x = (UINT8)(cur_x + adv);
			}
		}
		else
		{
			UINT8 ultra = (UINT8)(len >= 9U);
			UINT8 tw = 0U;
			for (i = 0U; i < len; i++)
				tw = (UINT8)(tw + ((ultra && (cbuf[i] == '1' || cbuf[i] == '/')) ? 3U : 4U));
			tw--;
			x0 = (tw <= 30U) ? (UINT8)(158U - tw) : ((tw <= 32U) ? (UINT8)(160U - tw) : 128U);
			cur_x = x0;
			for (i = 0U; i < len; i++)
			{
				UINT8 ch  = (UINT8)cbuf[i];
				UINT8 adv = (ultra && (ch == '1' || ch == '/')) ? 3U : 4U;
				if (cur_x >= 160U) break;
				xr  = (UINT8)(cur_x - 128U);
				col = (UINT8)(xr >> 3);
				sh  = (UINT8)(xr & 7U);
				inv = (UINT8)(8U - sh);
				if (col >= 4U) break;
				g = S6_DIG3_8[(UINT8)(ch - (UINT8)'/')];
				for (r = 1U; r <= 8U; r++)
				{
					b0 = g[(UINT8)(r - 1U)];
					if (ultra && ch == '1' && r == 8U) b0 = 0x40U;
					else if (ultra && ch == '/') b0 = (r <= 4U) ? 0x40U : 0x80U;
					if (!b0) continue;
					buf40[(UINT8)(r * 4U + col)] |= (UINT8)(b0 >> sh);
					if (sh && (UINT8)(col + 1U) < 4U)
						buf40[(UINT8)(r * 4U + col + 1U)] |= (UINT8)(b0 << inv);
				}
				cur_x = (UINT8)(cur_x + adv);
			}
		}
	}
	return x0;
}

extern UINT8 zh_last_bg;

void zh_box_forget(void) __banked {}

void zh_text_row(UINT8 y, UINT8 x, const UINT8 *str, UINT8 len) __banked
{
	UINT8 px = (UINT8)(x * 8U);
	UINT8 py = (UINT8)(y * 8U);
	UINT8 w  = (UINT8)(len * 8U);

	if (py > 132U) py = 132U;
	if (w == 0U) w = 144U;
	if ((UINT16)(px + w) > 160U) w = (UINT8)(160U - px);
	if (w != 0U)
		s4_fill_rect(px, py, (UINT8)(px + w - 1U), (UINT8)(py + 11U), (UINT8)(zh_last_bg & 3U));
	s4_text10(px, py, str, ((zh_last_bg & 3U) == 3U) ? 0U : 3U, (UINT8)(px + w));
}


extern const UINT8 ASC_DATA[1536];
extern UINT8 zh_gbuf[24];
extern UINT8 s4_page_buf[1808];
extern UINT8 zh_punct_in(UINT8 c1, UINT8 c2);
extern UINT16 zh_glyph_in(UINT8 c1, UINT8 c2, UINT8 *page);
extern void s6_stage_bar200_from_scratch_b(UINT8 k0, UINT8 k1, UINT8 k2, const UINT8 *scratch140, UINT8 *out200) __banked;

UINT8 s6_is_paged_bar_b(UINT8 m) __banked
{
	static const UINT8 pt[26] = { 1,1,1,1, 0,0,0,0, 1,1,0,0, 0,2,1,1, 0,0, 0,0, 0,0, 0,1, 0,0 };
	return (m < 26U) ? pt[m] : 1U;
}

void s6_build_full_bar_b(UINT8 bar_mode, UINT8 bar_key, UINT8 is_sub, UINT16 idx, UINT16 total, UINT8 *k_out, UINT8 *bar_out200) __banked
{
	static const UINT8 bk_tbl[78] = {
		0x00U,0x02U,0x03U,0x00U,0x03U,0x01U,0x00U,0x02U,0x01U,0x00U,0x02U,0x01U,0x04U,0x03U,0x01U,0x00U,0x01U,0xFFU,
		0x00U,0x01U,0xFFU,0x04U,0x00U,0x01U,0x00U,0x02U,0xFFU,0x00U,0x02U,0x03U,0x00U,0x04U,0x02U,0x00U,0x04U,0x02U,
		0x00U,0x01U,0xFFU,0x00U,0x01U,0x03U,0x00U,0x01U,0x03U,0x00U,0x02U,0x01U,0x00U,0x03U,0x01U,0x00U,0x03U,0x01U,
		0x00U,0x01U,0x03U,0x00U,0x01U,0x03U,0x00U,0x04U,0x02U,0x00U,0x04U,0x02U,
		0x00U,0x02U,0xFFU,0x00U,0x03U,0x01U,0x00U,0x03U,0x01U,0x00U,0x03U,0x01U
	};
	static const UINT8 pt[26] = { 1,1,1,1, 0,0,0,0, 1,1,0,0, 0,2,1,1, 0,0, 0,0, 0,0, 0,1, 0,0 };
	UINT8 *sc140 = (UINT8 *)0xBF40U;
	UINT8 bi = (bar_mode < 26U) ? (UINT8)(bar_mode * 3U) : 9U;
	UINT8 k0 = bk_tbl[bi], k1 = bk_tbl[(UINT8)(bi + 1U)], k2 = bk_tbl[(UINT8)(bi + 2U)];
	UINT8 pg = (bar_mode < 26U) ? pt[bar_mode] : 1U;

	if (is_sub)
	{
		if (bar_mode == S4_BAR_SD) k1 = 1U;
		else if (bar_mode == S4_BAR_MEDIA) k2 = 1U;
	}
	k_out[0] = k0; k_out[1] = k1; k_out[2] = k2;
	HW_BANK = S6_UI_SRAM_BANK;
	hw_set_page(A000Address_SRAM);
	s6_stage_bar_text_b(bar_key, &sc140[0]);
	s6_stage_bar_cnt_b(idx, total, pg, &sc140[100]);
	if (cgb_mode)
		s6_stage_bar200_from_scratch_b(k0, k1, k2, sc140, bar_out200);
	else
		memcpy(bar_out200, sc140, 140U);
	HW_BANK = 0U;
	hw_set_page(A000Address_TF);
}

void s6_raster_scroll_row_b(const UINT8 *s, UINT16 px_off) __banked
{
	UINT8 *rb = s4_page_buf;
	UINT8 is10 = cfg_font_small ? 1U : 0U;
	UINT8 gh   = is10 ? 10U : 12U;
	INT16 gx;
	UINT8 c1, c2, pa, page, cw, r, col, sh, inv, x_in, b0, b1;
	const UINT8 *g;
	UINT16 off, bits;
	UINT8 *p;

	memset(rb, 0, 192U);
	gx = -(INT16)px_off;
	while (*s)
	{
		c1 = *s++;
		if (c1 < 0x80U)
		{
			cw = 6U;
			if ((INT16)(gx + 6) <= 0) { gx += 6; continue; }
			if (gx >= 126 || (px_off == 0U && (gx + 6) > 126)) break;
			if (is10)
				g = (c1 >= 0x20U && c1 <= 0x7EU) ? &S4_ASC10[(UINT16)(c1 - 0x20U) * 10U] : 0;
			else
				g = &ASC_DATA[(UINT16)c1 * 12U];
		}
		else
		{
			if (*s == 0U) break;
			c2 = *s++;
			pa = zh_punct_in(c1, c2);
			if (pa != 0U)
			{
				cw = 6U;
				if ((INT16)(gx + 6) <= 0) { gx += 6; continue; }
				if (gx >= 126 || (px_off == 0U && (gx + 6) > 126)) break;
				if (is10)
					g = (pa >= 0x20U && pa <= 0x7EU) ? &S4_ASC10[(UINT16)(pa - 0x20U) * 10U] : 0;
				else
					g = &ASC_DATA[(UINT16)pa * 12U];
			}
			else if (is10)
			{
				cw = 10U;
				if ((INT16)(gx + 10) <= 0) { gx += 10; continue; }
				if (gx >= 126 || (px_off == 0U && (gx + 10) > 126)) break;
				g = zh_fetch10(c1, c2, zh_gbuf) ? zh_gbuf : 0;
			}
			else
			{
				off = zh_glyph_in(c1, c2, &page);
				if (off == 0xFFFFU) continue;
				cw = 12U;
				if ((INT16)(gx + 12) <= 0) { gx += 12; continue; }
				if (gx >= 126 || (px_off == 0U && (gx + 12) > 126)) break;
				zh_fetch(page, off, zh_gbuf);
				g = zh_gbuf;
			}
		}

		if (g)
		{
			p = is10 ? &rb[16] : rb;
			for (r = 0U; r < gh; r++, p += 16U)
			{
				bits = (cw == 6U)
				     ? ((UINT16)g[r] << 8)
				     : (((UINT16)g[(UINT8)(r << 1)] << 8) | g[(UINT8)((r << 1) + 1U)]);
				if (bits != 0U)
				{
					if (gx < 0)
					{
						bits <<= (UINT8)(-gx);
						col = 0U;
						sh  = 2U;
					}
					else
					{
						x_in = (UINT8)((UINT8)gx + 2U);
						col  = (UINT8)(x_in >> 3);
						sh   = (UINT8)(x_in & 7U);
					}
					b0 = (UINT8)(bits >> 8);
					b1 = (UINT8)bits;
					if (sh == 0U)
					{
						if (col < 16U) p[col] |= b0;
						if (col < 15U) p[col + 1U] |= b1;
					}
					else
					{
						inv = (UINT8)(8U - sh);
						if (col < 16U) p[col] |= (UINT8)(b0 >> sh);
						if (col < 15U) p[col + 1U] |= (UINT8)((UINT8)(b0 << inv) | (UINT8)(b1 >> sh));
						if (col < 14U) p[col + 2U] |= (UINT8)(b1 << inv);
					}
				}
			}
		}
		gx += (INT16)cw;
	}
}

/* ============================================================================
   Fast Bank-0 Tile-Contiguous List Row Compositor (8-Row 12px & 9-Row 10px)
   Stages directly into s4_page_buf[0..1791] (14 tile-rows ty=2..15 x 16 cols x 8B)
   with zero banked calls per row and zero post-transpose!
   ========================================================================== */
static const UINT8 S6_HOME_Y8[8]  = { 18U, 32U, 46U, 60U, 74U, 88U, 102U, 116U };
static const UINT8 S6_HOME_Y9[10] = { 18U, 29U, 40U, 51U, 62U, 73U,  84U,  95U, 106U, 117U };

static UINT8 *s6_tb_p;
static const UINT8 *s6_tb_g;
static UINT8 s6_tb_rem, s6_tb_col, s6_tb_sh, s6_tb_gh, s6_tb_cnt;
static UINT8 s6_exp_skip01;

static void s6_tilebuf_or_1b_fast(void) __naked
{
	__asm
	push	bc
	ld	hl, #_s6_tb_g
	ld	a, (hl+)
	ld	d, (hl)
	ld	e, a
	ld	hl, #_s6_tb_p
	ld	a, (hl+)
	ld	h, (hl)
	ld	l, a
	ld	a, (#_s6_tb_sh)
	or	a, a
	jr	NZ, tb1_sh_nz

	ld	a, (#_s6_tb_rem)
	ld	b, a
	ld	a, (#_s6_tb_gh)
	ld	c, a
tb1_z_lp:
	ld	a, (de)
	inc	de
	or	a, (hl)
	ld	(hl), a
	dec	b
	jr	Z, tb1_z_wrap
	inc	hl
tb1_z_nxt:
	dec	c
	jr	NZ, tb1_z_lp
	pop	bc
	ret
tb1_z_wrap:
	push	de
	ld	de, #121
	add	hl, de
	pop	de
	ld	b, #8
	jr	tb1_z_nxt

tb1_sh_nz:
	ld	a, (#_s6_tb_gh)
	ld	(#_s6_tb_cnt), a
tb1_nz_lp:
	ld	a, (de)
	inc	de
	or	a, a
	jr	Z, tb1_nz_step
	ld	b, a
	ld	c, #0x00
	ld	a, (#_s6_tb_sh)
tb1_srl:
	srl	b
	rr	c
	dec	a
	jr	NZ, tb1_srl
	ld	a, (hl)
	or	a, b
	ld	(hl), a
	ld	a, (#_s6_tb_col)
	cp	a, #15
	jr	NC, tb1_nz_step
	push	hl
	ld	a, l
	add	a, #8
	ld	l, a
	jr	NC, tb1_nc1
	inc	h
tb1_nc1:
	ld	a, (hl)
	or	a, c
	ld	(hl), a
	pop	hl
tb1_nz_step:
	ld	a, (#_s6_tb_rem)
	dec	a
	jr	Z, tb1_nz_wrap
	ld	(#_s6_tb_rem), a
	inc	hl
	jr	tb1_nz_next
tb1_nz_wrap:
	ld	a, #8
	ld	(#_s6_tb_rem), a
	push	de
	ld	de, #121
	add	hl, de
	pop	de
tb1_nz_next:
	ld	a, (#_s6_tb_cnt)
	dec	a
	ld	(#_s6_tb_cnt), a
	jr	NZ, tb1_nz_lp
	pop	bc
	ret
	__endasm;
}

static void s6_tilebuf_or_2b_fast(void) __naked
{
	__asm
	push	bc
	ld	hl, #_s6_tb_g
	ld	a, (hl+)
	ld	d, (hl)
	ld	e, a
	ld	hl, #_s6_tb_p
	ld	a, (hl+)
	ld	h, (hl)
	ld	l, a
	ld	a, (#_s6_tb_sh)
	or	a, a
	jr	NZ, tb2_sh_nz

	ld	a, (#_s6_tb_rem)
	ld	b, a
	ld	a, (#_s6_tb_gh)
	ld	c, a
tb2_z_lp:
	ld	a, (de)
	inc	de
	or	a, (hl)
	ld	(hl), a
	ld	a, (de)
	inc	de
	or	a, a
	jr	Z, tb2_z_step
	push	af
	ld	a, (#_s6_tb_col)
	cp	a, #15
	jr	NC, tb2_z_skip1
	pop	af
	push	hl
	push	bc
	ld	bc, #8
	add	hl, bc
	pop	bc
	or	a, (hl)
	ld	(hl), a
	pop	hl
	jr	tb2_z_step
tb2_z_skip1:
	pop	af
tb2_z_step:
	dec	b
	jr	Z, tb2_z_wrap
	inc	hl
tb2_z_nxt:
	dec	c
	jr	NZ, tb2_z_lp
	pop	bc
	ret
tb2_z_wrap:
	push	de
	ld	de, #121
	add	hl, de
	pop	de
	ld	b, #8
	jr	tb2_z_nxt

tb2_sh_nz:
	ld	a, (#_s6_tb_gh)
	ld	(#_s6_tb_cnt), a
tb2_nz_lp:
	ld	a, (de)
	inc	de
	ld	b, a
	ld	a, (de)
	inc	de
	ld	c, a
	or	a, b
	jr	Z, tb2_nz_step
	push	de
	ld	d, b
	ld	e, c
	ld	c, #0x00
	ld	a, (#_s6_tb_sh)
tb2_srl:
	srl	d
	rr	e
	rr	c
	dec	a
	jr	NZ, tb2_srl
	ld	a, (hl)
	or	a, d
	ld	(hl), a
	ld	a, (#_s6_tb_col)
	cp	a, #15
	jr	NC, tb2_nz_pop
	push	hl
	ld	a, l
	add	a, #8
	ld	l, a
	jr	NC, tb2_nc1
	inc	h
tb2_nc1:
	ld	a, (hl)
	or	a, e
	ld	(hl), a
	ld	a, (#_s6_tb_col)
	cp	a, #14
	jr	NC, tb2_nc2_done
	ld	a, l
	add	a, #8
	ld	l, a
	jr	NC, tb2_nc2
	inc	h
tb2_nc2:
	ld	a, (hl)
	or	a, c
	ld	(hl), a
tb2_nc2_done:
	pop	hl
tb2_nz_pop:
	pop	de
tb2_nz_step:
	ld	a, (#_s6_tb_rem)
	dec	a
	jr	Z, tb2_nz_wrap
	ld	(#_s6_tb_rem), a
	inc	hl
	jr	tb2_nz_next
tb2_nz_wrap:
	ld	a, #8
	ld	(#_s6_tb_rem), a
	push	de
	ld	de, #121
	add	hl, de
	pop	de
tb2_nz_next:
	ld	a, (#_s6_tb_cnt)
	dec	a
	ld	(#_s6_tb_cnt), a
	jr	NZ, tb2_nz_lp
	pop	bc
	ret
	__endasm;
}

#define s6_tilebuf_or_1b(p_, rem_, col_, sh_, gh_, g_) do { \
	s6_tb_p = (p_); s6_tb_rem = (rem_); s6_tb_col = (col_); s6_tb_sh = (sh_); s6_tb_gh = (gh_); s6_tb_g = (g_); \
	s6_tilebuf_or_1b_fast(); \
} while (0)

#define s6_tilebuf_or_2b(p_, rem_, col_, sh_, gh_, g_) do { \
	s6_tb_p = (p_); s6_tb_rem = (rem_); s6_tb_col = (col_); s6_tb_sh = (sh_); s6_tb_gh = (gh_); s6_tb_g = (g_); \
	s6_tilebuf_or_2b_fast(); \
} while (0)


void s6_stage_list_row_home(UINT8 row, const UINT8 *s, UINT8 is_small) __banked
{
	UINT8 x = 26U;
	UINT8 y0, yr0, rem0;
	UINT8 *row_ty_base;
	UINT8 c1, c2, pa, page, xr, col, sh;
	UINT16 off;

	if (!s) return;
	if (is_small)
	{
		if (row >= 10U) return;
		y0 = S6_HOME_Y9[row];
	}
	else
	{
		if (row >= 8U) return;
		y0 = S6_HOME_Y8[row];
	}

	yr0  = (UINT8)(y0 & 7U);
	rem0 = (UINT8)(8U - yr0);
	row_ty_base = &s4_page_buf[(((UINT16)((UINT8)(y0 >> 3) - 2U)) << 7) + yr0];

	while (*s && x < 151U)
	{
		c1 = *s++;
		if (c1 < 0x80U)
		{
			if ((UINT8)(x + 6U) > 152U) break;
			xr  = (UINT8)(x - 24U);
			col = (UINT8)(xr >> 3);
			sh  = (UINT8)(xr & 7U);
			if (is_small)
			{
				if (c1 >= 0x20U && c1 <= 0x7EU)
					s6_tilebuf_or_1b(&row_ty_base[(UINT8)(col << 3)], rem0, col, sh, 10U, &S4_ASC10[(UINT16)(c1 - 0x20U) * 10U]);
			}
			else
			{
				s6_tilebuf_or_1b(&row_ty_base[(UINT8)(col << 3)], rem0, col, sh, 12U, &ASC_DATA[(UINT16)c1 * 12U]);
			}
			x = (UINT8)(x + 6U);
			continue;
		}
		if (*s == 0U) break;
		c2 = *s++;

		pa = zh_punct_in(c1, c2);
		if (pa != 0U)
		{
			if ((UINT8)(x + 6U) > 152U) break;
			xr  = (UINT8)(x - 24U);
			col = (UINT8)(xr >> 3);
			sh  = (UINT8)(xr & 7U);
			if (is_small)
			{
				if (pa >= 0x20U && pa <= 0x7EU)
					s6_tilebuf_or_1b(&row_ty_base[(UINT8)(col << 3)], rem0, col, sh, 10U, &S4_ASC10[(UINT16)(pa - 0x20U) * 10U]);
			}
			else
			{
				s6_tilebuf_or_1b(&row_ty_base[(UINT8)(col << 3)], rem0, col, sh, 12U, &ASC_DATA[(UINT16)pa * 12U]);
			}
			x = (UINT8)(x + 6U);
			continue;
		}

		if (is_small)
		{
			if ((UINT8)(x + 10U) > 152U) break;
			if (zh_fetch10(c1, c2, zh_gbuf))
			{
				xr  = (UINT8)(x - 24U);
				col = (UINT8)(xr >> 3);
				sh  = (UINT8)(xr & 7U);
				s6_tilebuf_or_2b(&row_ty_base[(UINT8)(col << 3)], rem0, col, sh, 10U, zh_gbuf);
			}
			x = (UINT8)(x + 10U);
		}
		else
		{
			if ((UINT8)(x + 12U) > 152U) break;
			off = zh_glyph_in(c1, c2, &page);
			if (off == 0xFFFFU) continue;
			zh_fetch(page, off, zh_gbuf);
			xr  = (UINT8)(x - 24U);
			col = (UINT8)(xr >> 3);
			sh  = (UINT8)(xr & 7U);
			s6_tilebuf_or_2b(&row_ty_base[(UINT8)(col << 3)], rem0, col, sh, 12U, zh_gbuf);
			x = (UINT8)(x + 12U);
		}
	}
}

static void s6_expand_list_sram30_asm(void) __naked
{
	__asm
	push	bc
	ld	hl, #0xA000
	ld	de, #_s4_page_buf
	ld	c, #14
exp_row_lp:
	ld	a, (#_s6_exp_skip01)
	or	a, a
	ld	b, #16
	jr	NZ, exp_z_head
	ld	b, #48
exp_z_head:
	xor	a, a
exp_zh_lp:
	ld	(hl+), a
	dec	b
	jr	NZ, exp_zh_lp

	ld	b, #128
exp_txt_lp:
	ld	a, (de)
	inc	de
	ld	(hl+), a
	ld	(hl+), a
	dec	b
	jr	NZ, exp_txt_lp

	xor	a, a
	ld	b, #16
exp_zt_lp:
	ld	(hl+), a
	dec	b
	jr	NZ, exp_zt_lp

	dec	c
	jr	NZ, exp_row_lp
	pop	bc
	ret
	__endasm;
}

extern UINT8  s6_c1_cnt;
extern UINT16 s6_c1_va[18];
extern UINT8  s6_c1_val[18];

static UINT8 s6_kind_widx(UINT8 k)
{
	if (k == S6_KIND_MUSIC) return 14U;
	if (k == S6_KIND_MID)   return 4U;
	return (k < 13U) ? (UINT8)(k + 1U) : 0U;
}

void s6_hide_occluded_row_icons_b(UINT8 y0, UINT8 y1) __banked
{
	static const UINT8 ys8[8]  = { 18U, 32U, 46U, 60U, 74U, 88U, 102U, 116U };
	static const UINT8 ys9[10] = { 17U, 28U, 39U, 50U, 61U, 72U,  83U,  94U, 105U, 116U };
	UINT8 nrows = cfg_font_small ? 10U : 8U;
	const UINT8 *ys = cfg_font_small ? ys9 : ys8;
	UINT8 r;
	for (r = 0U; r < nrows; r++)
	{
		UINT8 iy0 = (UINT8)(ys[r] + 2U);
		UINT8 iy1 = (UINT8)(iy0 + 8U);
		UINT8 slot_l = (r < 8U) ? (UINT8)(9U + (r << 1)) : ((r == 8U) ? 34U : 37U);
		if (s6_cheat6_mode)
		{
			if (iy1 >= y0 && iy0 <= (UINT8)(y1 + 2U))
			{
				shadow_OAM[slot_l].y = 0U;
				shadow_OAM[(UINT8)(slot_l + 1U)].y = 0U;
			}
		}
		else if (iy0 >= y0 && iy1 <= y1)
		{
			shadow_OAM[(UINT8)(slot_l + 1U)].y = 0U;
		}
	}
}

UINT8 s6_stage_list_body20_sram30_b(const UINT8 *kinds9, const UINT8 *prev_kinds9, UINT8 nrows, UINT16 top_est, UINT16 total, UINT8 skip_col01, UINT8 *io_sb_y0, UINT8 *io_sb_y1) __banked
{
	static const UINT8 ys8[8]  = { 18U, 32U, 46U, 60U, 74U, 88U, 102U, 116U };
	static const UINT8 ys9[10] = { 17U, 28U, 39U, 50U, 61U, 72U,  83U,  94U, 105U, 116U };
	const UINT8 *ys = (nrows == 10U) ? ys9 : ys8;
	UINT16 row_stride, col2_off, col19_off;
	UINT8 sb_y0 = 0xFFU, sb_y1 = 0U, prev_y0 = *io_sb_y0, prev_y1 = *io_sb_y1;
	UINT8 c2_dirty[14], h, r, row_y, ty;

	/* Guard s6_c1_va[18] against overflow across all 11 dual-tier icon kinds! */
	if (cgb_mode && skip_col01)
	{
		UINT8 c1_need = 0U;
		for (r = 0U; r < nrows; r++)
		{
			UINT8 k0 = kinds9[r], k1 = prev_kinds9[r];
			if (k0 != k1)
			{
				const UINT8 *w0 = &S6_EXT_ROW_W_SLICES[(UINT16)s6_kind_widx(k0) * 18U];
				const UINT8 *w1 = &S6_EXT_ROW_W_SLICES[(UINT16)s6_kind_widx(k1) * 18U];
				for (row_y = 0U; row_y < 9U; row_y++)
					if (w0[(UINT8)(row_y << 1)] != w1[(UINT8)(row_y << 1)]) c1_need++;
			}
		}
		if (c1_need > 18U) skip_col01 = 0U;
	}
	row_stride = skip_col01 ? 288U : 320U;
	col2_off   = skip_col01 ? 0U   : 32U;
	col19_off  = skip_col01 ? 272U : 304U;

	if (total > nrows && total != 0U)
	{
		h = (UINT8)(((UINT32)nrows * 107UL) / total);
		if (h < 12U) h = 12U;
		if (h > 98U) h = 98U;
		sb_y0 = (UINT8)(19U + (UINT8)(((UINT32)top_est * (UINT32)(108U - h)) / (UINT32)(total - nrows)));
		sb_y1 = (UINT8)(sb_y0 + h - 1U);
		if (sb_y1 > 126U) sb_y1 = 126U;
	}
	*io_sb_y0 = sb_y0;
	*io_sb_y1 = sb_y1;

	HW_BANK = S6_UI_SRAM_BANK;
	hw_set_page(A000Address_SRAM);

	s6_exp_skip01 = skip_col01;
	s6_expand_list_sram30_asm();

	s6_c1_cnt = 0U;
	memset(c2_dirty, skip_col01 ? 0 : 1, 14U);

	/* 2. Composite row icon backing wedges (BGP0 Color 1 pure white 0x7FFF on CGB!) */
	for (r = 0U; r < nrows; r++)
	{
		UINT8 kind = kinds9[r];
		UINT8 w_idx = s6_kind_widx(kind);
		UINT8 ry0 = ys[r];
		if (cgb_mode)
		{
			const UINT8 *ws = &S6_EXT_ROW_W_SLICES[(UINT16)w_idx * 18U];
			UINT8 pk = prev_kinds9[r];
			UINT8 pw_idx = s6_kind_widx(pk);
			const UINT8 *pws = &S6_EXT_ROW_W_SLICES[(UINT16)pw_idx * 18U];
			UINT8 chg = (UINT8)(!skip_col01 || (pw_idx != w_idx && memcmp(pws, ws, 18U) != 0));
			if (skip_col01 && pw_idx != w_idx)
			{
				for (row_y = 0U; row_y < 9U; row_y++)
				{
					UINT8 nv = ws[(UINT8)(row_y << 1)];
					if (nv != pws[(UINT8)(row_y << 1)] && s6_c1_cnt < 18U)
					{
						UINT8 py = (UINT8)(ry0 + 2U + row_y);
						s6_c1_va[s6_c1_cnt]  = (UINT16)(0x8110U + (UINT16)(py >> 3) * 320U + ((UINT8)(py & 7U) << 1));
						s6_c1_val[s6_c1_cnt] = nv;
						s6_c1_cnt++;
					}
				}
			}
			for (row_y = 0U; row_y < 9U; row_y++)
			{
				UINT8 y = (UINT8)(ry0 + 2U + row_y);
				UINT8 tr = (UINT8)((y >> 3) - 2U);
				UINT8 *d = (UINT8 *)(0xA000U + (UINT16)tr * row_stride + col2_off + ((UINT8)(y & 7U) << 1));
				if (!skip_col01)
				{
					d[-16] = ws[(UINT8)(row_y << 1)];
					d[-15] = 0x00U;
				}
				d[0] = ws[(UINT8)((row_y << 1) + 1U)];
				d[1] = 0x00U;
				if (chg) c2_dirty[tr] = 1U;
			}
		}
		else if (w_idx != 0U)
		{
			const UINT8 *ds = &S6_EXT_DMG_ROW_SLICES[(UINT16)w_idx * 48U];
			for (row_y = 0U; row_y < 12U; row_y++)
			{
				UINT8 y = (UINT8)(ry0 + row_y);
				UINT8 *d1 = (UINT8 *)(0xA000U + (UINT16)((UINT8)(y >> 3) - 2U) * 320U + 16U + ((UINT8)(y & 7U) << 1));
				d1[0]  = ds[(UINT8)(row_y << 2)];
				d1[1]  = ds[(UINT8)((row_y << 2) + 1U)];
				d1[16] = ds[(UINT8)((row_y << 2) + 2U)];
				d1[17] = ds[(UINT8)((row_y << 2) + 3U)];
			}
		}
	}

	/* 3. Composite Col 19 scrollbar thumb */
	if (sb_y0 != 0xFFU)
	{
		for (row_y = sb_y0; row_y <= sb_y1; row_y++)
		{
			UINT8 *d = (UINT8 *)(0xA000U + (UINT16)((UINT8)(row_y >> 3) - 2U) * row_stride + col19_off + ((UINT8)(row_y & 7U) << 1));
			d[1] = 0x0CU;
		}
	}

	/* Mark unchanged Col 2 & unchanged Col 19 tiles with Tag 9 sentinel (0 HBlanks!) */
	if (skip_col01 && cgb_mode)
	{
		for (ty = 3U; ty < 14U; ty++)
		{
			if (!c2_dirty[ty])
			{
				UINT8 *d2 = (UINT8 *)(0xA000U + (UINT16)ty * 288U);
				d2[0] = 0x5AU; d2[1] = 0xA5U; d2[2] = 0x5AU; d2[3] = 0xA5U;
			}
			if (prev_y0 != 0xFEU)
			{
				UINT8 y_lo = (UINT8)((ty + 2U) << 3);
				UINT8 y_hi = (UINT8)(y_lo + 7U);
				UINT8 same19 = 1U;
				for (row_y = y_lo; row_y <= y_hi; row_y++)
				{
					UINT8 old_on = (UINT8)(prev_y0 != 0xFFU && row_y >= prev_y0 && row_y <= prev_y1);
					UINT8 new_on = (UINT8)(sb_y0   != 0xFFU && row_y >= sb_y0   && row_y <= sb_y1);
					if (old_on != new_on) { same19 = 0U; break; }
				}
				if (same19)
				{
					UINT8 *d19 = (UINT8 *)(0xA000U + (UINT16)ty * 288U + 272U);
					d19[0] = 0x5AU; d19[1] = 0xA5U; d19[2] = 0x5AU; d19[3] = 0xA5U;
				}
			}
		}
	}
	else if (cgb_mode)
	{
		extern void s6_read_vram16_home(UINT16 vaddr, UINT8 *dst16);
		UINT8 t16[16], c;
		for (ty = 3U; ty < 14U; ty++)
		{
			UINT16 vr = (UINT16)(0x8380U + (UINT16)ty * 320U);
			UINT8 *sr = (UINT8 *)(0xA000U + (UINT16)ty * 320U);
			for (c = 0U; c < 20U; c++)
			{
				if (c <= 1U || c == 19U || ty >= 12U)
				{
					UINT8 *d = sr + ((UINT16)c << 4);
					s6_read_vram16_home((UINT16)(vr + ((UINT16)c << 4)), t16);
					if (memcmp(d, t16, 16U) == 0)
					{
						d[0] = 0x5AU; d[1] = 0xA5U; d[2] = 0x5AU; d[3] = 0xA5U;
					}
				}
			}
		}
	}

	/* 4. Pack in-place into hybrid stream at 0xA000 + tags at 0xBE00 in ~0.8 frames! */
	s6_stage_gdma3_and_pack_b(skip_col01 ? 18U : 20U, 14U);
	HW_BANK = 0U;
	hw_set_page(A000Address_TF);
	return skip_col01;
}

/* Relocated s6_stage_tab_pair_b & s4_card_blit_rows4 to Bank 41 (fav.c) for Bank 47 headroom */

extern const UINT8 S4_ASC10[];
extern UINT8 zh_punct_in(UINT8 c1, UINT8 c2);
extern UINT8 zh_gbuf[24];
extern void s4_ensure_wide8_b(UINT8 y) __banked;

static void s4_ext_rmw_col(UINT8 tc, UINT8 y, UINT8 mask, UINT8 col)
{
	s4_rmw_tile_xy(tc, y, (UINT8)(~mask), (col & 1U) ? mask : 0U, (col & 2U) ? mask : 0U);
}

static void s4_blit_1bpp_glyph_ext(UINT8 x, UINT8 y, UINT8 h, UINT8 bytes_per_row, const UINT8 *g, UINT8 col)
{
	UINT8 r, sh, inv, tc, b0, b1, m0, m1, m2;
	sh  = (UINT8)(x & 7U);
	inv = (UINT8)(8U - sh);
	tc  = (UINT8)(x >> 3);
	for (r = 0U; r < h; r++)
	{
		UINT8 yr = (UINT8)(y + r);
		if (yr >= 144U) break;
		if (bytes_per_row == 1U) { b0 = g[r]; b1 = 0U; }
		else { b0 = g[(UINT8)(r << 1)]; b1 = g[(UINT8)((r << 1) + 1U)]; }
		if (!(b0 | b1)) continue;
		if (sh == 0U) { m0 = b0; m1 = b1; m2 = 0U; }
		else { m0 = (UINT8)(b0 >> sh); m1 = (UINT8)((UINT8)(b0 << inv) | (UINT8)(b1 >> sh)); m2 = (UINT8)(b1 << inv); }
		if (m0) s4_ext_rmw_col(tc, yr, m0, col);
		if (m1 && (UINT8)(tc + 1U) < 20U) s4_ext_rmw_col((UINT8)(tc + 1U), yr, m1, col);
		if (m2 && (UINT8)(tc + 2U) < 20U) s4_ext_rmw_col((UINT8)(tc + 2U), yr, m2, col);
	}
}

UINT8 s4_text10(UINT8 x, UINT8 y, const UINT8 *s, UINT8 col, UINT8 x_limit) __banked
{
	UINT8 c1, c2, pa;
	s4_ensure_wide8_b(y);
	while (*s)
	{
		c1 = *s++;
		if (c1 < 0x80U)
		{
			if ((UINT8)(x + 6U) > x_limit) break;
			if (c1 >= 0x20U && c1 <= 0x7EU)
				s4_blit_1bpp_glyph_ext(x, y, 10U, 1U, &S4_ASC10[(UINT16)(c1 - 0x20U) * 10U], col);
			x = (UINT8)(x + 6U);
			continue;
		}
		if (*s == 0U) break;
		c2 = *s++;
		pa = zh_punct_in(c1, c2);
		if (pa != 0U)
		{
			if ((UINT8)(x + 6U) > x_limit) break;
			if (pa >= 0x20U && pa <= 0x7EU)
				s4_blit_1bpp_glyph_ext(x, y, 10U, 1U, &S4_ASC10[(UINT16)(pa - 0x20U) * 10U], col);
			x = (UINT8)(x + 6U);
			continue;
		}
		if ((UINT8)(x + 10U) > x_limit) break;
		if (zh_fetch10(c1, c2, zh_gbuf))
			s4_blit_1bpp_glyph_ext(x, y, 10U, 2U, zh_gbuf, col);
		x = (UINT8)(x + 10U);
	}
	return x;
}
