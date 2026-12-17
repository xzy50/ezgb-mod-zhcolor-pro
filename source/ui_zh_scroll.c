/* ============================================================================
   ui_zh_scroll.c  -  Bank 46 SRAM Bank 14 (S6_SCR_CACHE_BANK) 1-Frame 1-Row
                      Boundary Scroll Cache Engine (Lists, Favorites, Recent,
                      and 14-Item Wide Settings Menu)
   ========================================================================== */

#include <gb/gb.h>
#include <gb/cgb.h>
#include <string.h>

#pragma bank 46

#include "ezgb_hw.h"
#include "main.h"
#include "ui_zh.h"
#include "ezcfg.h"

extern UINT8 s4_page_buf[1808];
extern UINT8 s4_wide_lcol[10];
extern UINT8 s4_wide_rcol[10];
extern UINT8 s6_wide_c10;
extern UINT8 s4_page_kinds[10];
extern void s4_copy_sd512(UINT8 *dst, const UINT8 *src);

static const UINT8 S6_SCR_Y8[8]  = { 18U, 32U, 46U, 60U, 74U, 88U, 102U, 116U };
static const UINT8 S6_SCR_Y9[10] = { 18U, 29U, 40U, 51U, 62U, 73U,  84U,  95U, 106U, 117U };

void s6_wide_cache_inv_b(void) __banked
{
	HW_BANK = S6_SCR_CACHE_BANK;
	hw_set_page(A000Address_SRAM);
	*((volatile UINT8 *)0xA760U) = 0U;
	HW_BANK = 0U;
	hw_set_page(A000Address_TF);
}

UINT8 s6_wide_try_shift1_b(UINT8 new_top, UINT8 vis, UINT8 is_sm, UINT8 *out_slot) __banked
{
	UINT8 old_top, dir = 0U, slot, i;
	UINT16 stride = is_sm ? 180U : 216U;
	UINT16 keep_b;

	HW_BANK = S6_SCR_CACHE_BANK;
	hw_set_page(A000Address_SRAM);
	if (*((const UINT8 *)0xA760U) == 0x5AU &&
	    *((const UINT8 *)0xA762U) == vis &&
	    *((const UINT8 *)0xA763U) == (is_sm ? 1U : 0U))
	{
		old_top = *((const UINT8 *)0xA761U);
		if (new_top == (UINT8)(old_top + 1U)) dir = 1U;
		else if ((UINT8)(new_top + 1U) == old_top) dir = 2U;
	}
	if (dir == 0U)
	{
		*((volatile UINT8 *)0xA760U) = 0U;
		HW_BANK = 0U;
		hw_set_page(A000Address_TF);
		return 0U;
	}

	s6_wide_c10 = is_sm ? 1U : 0U;
	keep_b = (UINT16)(vis - 1U) * stride;
	for (i = 0U; i < 10U; i++) { s4_wide_lcol[i] = 3U; s4_wide_rcol[i] = 3U; }

	if (dir == 1U)
	{
		memcpy(&s4_page_buf[0], (const void *)(0xA000U + stride), keep_b);
		memcpy(&s4_wide_lcol[0], (const void *)0xA741U, (UINT8)(vis - 1U));
		memcpy(&s4_wide_rcol[0], (const void *)0xA751U, (UINT8)(vis - 1U));
		memset(&s4_page_buf[keep_b], 0, stride);
		slot = (UINT8)(vis - 1U);
	}
	else
	{
		memcpy(&s4_page_buf[stride], (const void *)0xA000U, keep_b);
		memcpy(&s4_wide_lcol[1], (const void *)0xA740U, (UINT8)(vis - 1U));
		memcpy(&s4_wide_rcol[1], (const void *)0xA750U, (UINT8)(vis - 1U));
		memset(&s4_page_buf[0], 0, stride);
		slot = 0U;
	}
	HW_BANK = 0U;
	hw_set_page(A000Address_TF);
	*out_slot = slot;
	return 1U;
}

void s6_wide_cache_save_b(UINT8 top, UINT8 vis, UINT8 is_sm) __banked
{
	UINT16 tot_b = (UINT16)vis * (is_sm ? 180U : 216U);
	HW_BANK = S6_SCR_CACHE_BANK;
	hw_set_page(A000Address_SRAM);
	memcpy((void *)0xA000U, &s4_page_buf[0], tot_b);
	memcpy((void *)0xA740U, &s4_wide_lcol[0], 10U);
	memcpy((void *)0xA750U, &s4_wide_rcol[0], 10U);
	*((volatile UINT8 *)0xA761U) = top;
	*((volatile UINT8 *)0xA762U) = vis;
	*((volatile UINT8 *)0xA763U) = is_sm ? 1U : 0U;
	*((volatile UINT8 *)0xA760U) = 0x5AU;
	HW_BANK = 0U;
	hw_set_page(A000Address_TF);
}

void s6_list_cache_inv_b(void) __banked
{
	HW_BANK = S6_SCR_CACHE_BANK;
	hw_set_page(A000Address_SRAM);
	*((volatile UINT8 *)0xAF10U) = 0U;
	HW_BANK = 0U;
	hw_set_page(A000Address_TF);
}

UINT8 s6_list_try_shift1_b(UINT8 ctx_id, UINT16 new_top, UINT16 total, UINT8 *out_row) __banked
{
	UINT8 is_sm = cfg_font_small ? 1U : 0U;
	UINT8 vis   = is_sm ? 10U : 8U;
	UINT8 gh    = is_sm ? 10U : 12U;
	const UINT8 *ys = is_sm ? S6_SCR_Y9 : S6_SCR_Y8;
	UINT16 old_top;
	UINT8 dir = 0U, r_dst, r_src, sy;

	if (total <= (UINT16)vis)
		return 0U;

	HW_BANK = S6_SCR_CACHE_BANK;
	hw_set_page(A000Address_SRAM);
	if (*((const UINT8 *)0xAF10U) == 0x5AU &&
	    *((const UINT8 *)0xAF11U) == ctx_id &&
	    *((const UINT8 *)0xAF12U) == is_sm &&
	    *((const UINT8 *)0xAF13U) == tags_hide &&
	    *((const UINT8 *)0xAF14U) == s6_srch_active &&
	    *((const UINT16 *)0xAF18U) == total)
	{
		old_top = *((const UINT16 *)0xAF16U);
		if (new_top == (UINT16)(old_top + 1U)) dir = 1U;
		else if ((UINT16)(new_top + 1U) == old_top) dir = 2U;
	}
	if (dir == 0U)
	{
		*((volatile UINT8 *)0xAF10U) = 0U;
		HW_BANK = 0U;
		hw_set_page(A000Address_TF);
		return 0U;
	}
	HW_BANK = 0U;
	hw_set_page(A000Address_TF);

	s4_page_begin();

	HW_BANK = S6_SCR_CACHE_BANK;
	hw_set_page(A000Address_SRAM);
	for (r_dst = (dir == 1U) ? 0U : 1U;
	     r_dst < ((dir == 1U) ? (UINT8)(vis - 1U) : vis);
	     r_dst++)
	{
		UINT8 y_s0, y_d0;
		r_src = (dir == 1U) ? (UINT8)(r_dst + 1U) : (UINT8)(r_dst - 1U);
		s4_page_kinds[r_dst] = ((const UINT8 *)0xAF00U)[r_src];
		y_s0 = ys[r_src];
		y_d0 = ys[r_dst];
		for (sy = 0U; sy < gh; sy++)
		{
			UINT8 ys_l = (UINT8)(y_s0 + sy);
			UINT8 yd_l = (UINT8)(y_d0 + sy);
			const UINT8 *sp = (const UINT8 *)(0xA800U + (((UINT16)((UINT8)(ys_l >> 3) - 2U)) << 7) + (ys_l & 7U));
			UINT8 *dp = &s4_page_buf[(((UINT16)((UINT8)(yd_l >> 3) - 2U)) << 7) + (yd_l & 7U)];
			dp[0]   = sp[0];   dp[8]   = sp[8];   dp[16]  = sp[16];  dp[24]  = sp[24];
			dp[32]  = sp[32];  dp[40]  = sp[40];  dp[48]  = sp[48];  dp[56]  = sp[56];
			dp[64]  = sp[64];  dp[72]  = sp[72];  dp[80]  = sp[80];  dp[88]  = sp[88];
			dp[96]  = sp[96];  dp[104] = sp[104]; dp[112] = sp[112]; dp[120] = sp[120];
		}
	}
	HW_BANK = 0U;
	hw_set_page(A000Address_TF);

	*out_row = (dir == 1U) ? (UINT8)(vis - 1U) : 0U;
	return 1U;
}

void s6_list_cache_save_b(UINT8 ctx_id, UINT16 top, UINT16 total) __banked
{
	HW_BANK = S6_SCR_CACHE_BANK;
	hw_set_page(A000Address_SRAM);
	s4_copy_sd512((UINT8 *)0xA800U, &s4_page_buf[0]);
	s4_copy_sd512((UINT8 *)0xAA00U, &s4_page_buf[512]);
	s4_copy_sd512((UINT8 *)0xAC00U, &s4_page_buf[1024]);
	memcpy((void *)0xAE00U, &s4_page_buf[1536], 256U);
	memcpy((void *)0xAF00U, &s4_page_kinds[0], 10U);
	*((volatile UINT8 *)0xAF11U)  = ctx_id;
	*((volatile UINT8 *)0xAF12U)  = cfg_font_small ? 1U : 0U;
	*((volatile UINT8 *)0xAF13U)  = tags_hide;
	*((volatile UINT8 *)0xAF14U)  = s6_srch_active;
	*((volatile UINT16 *)0xAF16U) = top;
	*((volatile UINT16 *)0xAF18U) = total;
	*((volatile UINT8 *)0xAF10U)  = 0x5AU;
	HW_BANK = 0U;
	hw_set_page(A000Address_TF);
}

static UINT16 s6_fw_tp;
static UINT16 s6_fw_sr;
static UINT8  s6_fw_col;

static void s6_fw_zero4480_asm(void) __naked
{
	__asm
	ld	hl, #0xA000
	xor	a, a
	ld	c, #35
00001$:
	ld	b, #32
00002$:
	ld	(hl+), a
	ld	(hl+), a
	ld	(hl+), a
	ld	(hl+), a
	dec	b
	jr	NZ, 00002$
	dec	c
	jr	NZ, 00001$
	ret
	__endasm;
}

static void s6_fw_9cols_asm(void) __naked
{
	__asm
	push	bc
	ld	hl, #_s6_fw_sr
	ld	a, (hl+)
	ld	b, (hl)
	ld	c, a
	ld	hl, #_s6_fw_tp
	ld	a, (hl+)
	ld	h, (hl)
	ld	l, a
	ld	de, #0x0010
	ld	a, (#_s6_fw_col)
	cp	a, #2
	jr	Z, 00010$

	ld	a, #9
00001$:
	push	af
	ld	a, (bc)
	inc	bc
	or	a, a
	jr	Z, 00002$
	ld	(hl+), a
	ld	(hl), a
	dec	l
00002$:
	add	hl, de
	pop	af
	dec	a
	jr	NZ, 00001$
	jr	00020$

00010$:
	ld	a, #9
00011$:
	push	af
	ld	a, (bc)
	inc	bc
	or	a, a
	jr	Z, 00012$
	inc	l
	ld	(hl), a
	dec	l
00012$:
	add	hl, de
	pop	af
	dec	a
	jr	NZ, 00011$

00020$:
	ld	a, l
	ld	(#_s6_fw_tp), a
	ld	a, h
	ld	(#_s6_fw_tp + 1), a
	ld	a, c
	ld	(#_s6_fw_sr), a
	ld	a, b
	ld	(#_s6_fw_sr + 1), a
	pop	bc
	ret
	__endasm;
}

void s6_fast_fill_wide_sram30_b(UINT8 nrows, UINT16 top_est, UINT16 total) __banked
{
	static const UINT8 ys8[8]  = { 18U, 32U, 46U, 60U, 74U, 88U, 102U, 116U };
	static const UINT8 ys9[10] = { 17U, 28U, 39U, 50U, 61U, 72U,  83U,  94U, 105U, 116U };
	static const UINT16 ty_base[14] = {
		0xA010U, 0xA150U, 0xA290U, 0xA3D0U, 0xA510U, 0xA650U, 0xA790U,
		0xA8D0U, 0xAA10U, 0xAB50U, 0xAC90U, 0xADD0U, 0xAF10U, 0xB050U
	};
	const UINT8 *ys = (nrows == 10U) ? ys9 : ys8;
	UINT16 stride = s6_wide_c10 ? 180U : 216U;
	UINT8 lines   = s6_wide_c10 ? 10U  : 12U;
	UINT8 y_off   = s6_wide_c10 ? 1U   : 0U;
	UINT8 sb_y0, sb_y1, h, r, sy, y;

	HW_BANK = S6_UI_SRAM_BANK;
	hw_set_page(A000Address_SRAM);
	s6_fw_zero4480_asm();

	for (r = 0U; r < nrows; r++)
	{
		UINT8 ry0 = (UINT8)(ys[r] + y_off);
		UINT8 lcol = s4_wide_lcol[r];
		UINT8 rcol = s4_wide_rcol[r];
		s6_fw_sr = (UINT16)&s4_page_buf[(UINT16)r * stride];

		for (sy = 0U; sy < lines; sy++)
		{
			UINT8 py = (UINT8)(ry0 + sy);
			s6_fw_tp = (UINT16)(ty_base[(UINT8)((py >> 3) - 2U)] + (UINT8)((py & 7U) << 1));
			s6_fw_col = lcol;
			s6_fw_9cols_asm();
			s6_fw_col = rcol;
			s6_fw_9cols_asm();
		}
	}

	if (total > (UINT16)nrows && total != 0U)
	{
		h = (UINT8)(((UINT32)nrows * 107UL) / total);
		if (h < 12U) h = 12U;
		if (h > 98U) h = 98U;
		sb_y0 = (UINT8)(19U + (UINT8)(((UINT32)top_est * (UINT32)(108U - h)) / (UINT32)(total - nrows)));
		sb_y1 = (UINT8)(sb_y0 + h - 1U);
		if (sb_y1 > 126U) sb_y1 = 126U;
		for (y = sb_y0; y <= sb_y1; y++)
		{
			UINT8 *tp = (UINT8 *)(ty_base[(UINT8)((y >> 3) - 2U)] + 0x0120U + (UINT8)((y & 7U) << 1));
			tp[1] = 0x0CU;
		}
	}
}
