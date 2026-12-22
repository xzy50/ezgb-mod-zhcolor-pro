/* ============================================================================
   ui_zh_home.c  -  Bank 0 fast 10px & 12px glyph fetch, 10px ASCII table,
                    Tile-Order 8/9-Row List Compositor, Search Filter Mapper,
                    16x SD copy, VRAM Bank 1 loader & 16,384 Hz WAV Streamer
   ========================================================================== */

#include <gb/gb.h>
#include <gb/cgb.h>
#include <string.h>
#include "ezgb_hw.h"
#include "main.h"
#include "s4_assets.h"
#include "search_zh.h"
#include "theme_wp.h"

#include "s4_asc10_home.inc"

#define ZH_GLYPH_BYTES 24U

extern const UINT8 ASC_DATA[1536];
extern UINT8 cgb_mode;
extern UINT8 zh_gbuf[24];
extern UINT8 s4_page_buf[1808];

UINT8  s6_bot_pal_mute = 0U;
UINT8  s6_in_book_mode = 0U;
UINT8  s6_srch_active = 0U;
UINT16 s6_srch_count  = 0U;
UINT8  s6_srch_cache_valid = 0U;



/* v6.8 Active Theme Shadow Palettes (pre-initialized to Theme 0 v6.7 frozen defaults) */
UINT8 th_bgp0_8[8]    = { 0xFF,0x7B,0xFF,0x7F,0xB6,0x52,0x63,0x0C };
UINT8 th_bgp56_16[16] = {
	0xFF,0x7B,0x56,0x77,0xAF,0x6A,0xC9,0x51,
	0xFF,0x7B,0x18,0x5B,0xE9,0x55,0x25,0x35
};
UINT8 th_card8[8]     = { 0xFF,0x7B,0xFF,0x7F,0xB6,0x52,0x63,0x0C };
UINT8 th_book8[8]     = { 0xFF,0x7B,0xFF,0x7F,0xB6,0x52,0x63,0x0C };
UINT8 th_obp4_dmg8[8] = { 0x00,0x00,0x7B,0x6B,0x70,0x32,0x28,0x21 };
UINT8 th_obp4_bk8[8]  = { 0x00,0x00,0x7B,0x6B,0xD1,0x55,0xE9,0x34 };
UINT8 th_obp5_gbc8[8] = { 0x00,0x00,0xDF,0x43,0xFE,0x16,0xE7,0x18 };
UINT8 th_obp5_bmk8[8] = { 0x00,0x00,0xBF,0x47,0x7C,0x16,0x2F,0x09 };
UINT8 th_loaded_id = 0U;
UINT8 th_vbl_commit_req = 0U;

static void th_bcpd8_home(const UINT8 *p) __naked
{
	(void)p;
	__asm
	ld	h, d
	ld	l, e
	ld	a, (hl+)
	ldh	(0x69), a
	ld	a, (hl+)
	ldh	(0x69), a
	ld	a, (hl+)
	ldh	(0x69), a
	ld	a, (hl+)
	ldh	(0x69), a
	ld	a, (hl+)
	ldh	(0x69), a
	ld	a, (hl+)
	ldh	(0x69), a
	ld	a, (hl+)
	ldh	(0x69), a
	ld	a, (hl)
	ldh	(0x69), a
	ret
	__endasm;
}

static void th_ocpd8_home(const UINT8 *p) __naked
{
	(void)p;
	__asm
	ld	h, d
	ld	l, e
	ld	a, (hl+)
	ldh	(0x6B), a
	ld	a, (hl+)
	ldh	(0x6B), a
	ld	a, (hl+)
	ldh	(0x6B), a
	ld	a, (hl+)
	ldh	(0x6B), a
	ld	a, (hl+)
	ldh	(0x6B), a
	ld	a, (hl+)
	ldh	(0x6B), a
	ld	a, (hl+)
	ldh	(0x6B), a
	ld	a, (hl)
	ldh	(0x6B), a
	ret
	__endasm;
}

static void th_ocpd8_safe_asm(const UINT8 *p) __naked
{
	(void)p;
	__asm
	ld	h, d
	ld	l, e
	ld	bc, #0x0004
	add	hl, bc
	ld	a, #0xA4
	ldh	(0x6A), a
00001$:
	ldh	a, (0x41)
	and	a, #0x02
	jr	NZ, 00001$
	ld	a, (hl+)
	ldh	(0x6B), a
	ld	a, (hl+)
	ldh	(0x6B), a
	ld	a, (hl+)
	ldh	(0x6B), a
	ld	a, (hl)
	ldh	(0x6B), a
	ret
	__endasm;
}


void s6_vbl_mask_dirty_col2_home(void) __naked
{
	__asm
	ld	a, #0xA8
	ldh	(0x68), a
	ld	de, #_th_bgp56_16
	call	_th_bcpd8_home
	ld	de, #_th_bgp0_8
	call	_th_bcpd8_home
	ld	a, #0xA8
	ldh	(0x6A), a
	ld	de, #_th_obp5_gbc8
	call	_th_ocpd8_home
	ld	a, #0x01
	ldh	(0x4F), a
	ld	hl, #0x9842
	ld	de, #0x0020
	ld	b, #14
	xor	a, a
00001$:
	ld	(hl), a
	add	hl, de
	dec	b
	jr	NZ, 00001$
	ldh	(0x4F), a
	ret
	__endasm;
}

static void s6_wait_fresh_m0_di(void) __naked
{
	__asm
00001$:
	ldh	a, (0x41)
	and	a, #0x02
	jr	Z, 00001$
00002$:
	di
	ldh	a, (0x41)
	and	a, #0x03
	ret	Z
	ei
	jr	00002$
	__endasm;
}

void s6_restore_bgp6_safe_home(void) __naked
{
	__asm
	push	bc
	ld	hl, #0x9843
	ld	de, #0x0010
	ld	b, #14
00010$:
	ld	c, #2
00011$:
	call	_s6_wait_fresh_m0_di
	ld	a, #0x01
	ldh	(0x4F), a
	xor	a, a
	ld	(hl+), a
	ld	(hl+), a
	ld	(hl+), a
	ld	(hl+), a
	ld	(hl+), a
	ld	(hl+), a
	ld	(hl+), a
	ld	(hl+), a
	ldh	(0x4F), a
	ei
	dec	c
	jr	NZ, 00011$
	add	hl, de
	dec	b
	jr	NZ, 00010$

	ld	hl, #(_th_bgp56_16 + 8)
	ld	a, #0xB0
	ldh	(0x68), a
	ld	c, #2
00020$:
	call	_s6_wait_fresh_m0_di
	ld	a, (hl+)
	ldh	(0x69), a
	ld	a, (hl+)
	ldh	(0x69), a
	ld	a, (hl+)
	ldh	(0x69), a
	ld	a, (hl+)
	ldh	(0x69), a
	ei
	dec	c
	jr	NZ, 00020$
	pop	bc
	ret
	__endasm;
}

void s6_load_obp4_home(UINT8 want_book)
{
	th_ocpd8_safe_asm(want_book ? th_obp4_bk8 : th_obp4_dmg8);
}

extern UINT8 wav_pal24[24];

void s6_pal_nowait_home(UINT8 mode)
{
	if (!cgb_mode)
	{
		BGP_REG = 0xE4U;
		return;
	}
	if (mode == 8U)
	{
		BCPS_REG = 0x9AU; BCPD_REG = th_bgp0_8[0]; BCPD_REG = th_bgp0_8[1];
		BCPS_REG = 0xA2U; BCPD_REG = th_bgp0_8[0]; BCPD_REG = th_bgp0_8[1];
		BCPS_REG = 0xA8U;
		th_bcpd8_home(th_bgp56_16);
		th_bcpd8_home(th_bgp56_16 + 8U);
		OCPS_REG = 0xA8U;
		th_ocpd8_home(th_obp5_gbc8);
		return;
	}
	if (mode == 10U)
	{
		BCPS_REG = (UINT8)(0x80U | (5U << 3));
		th_bcpd8_home(wav_pal24);
		th_bcpd8_home(wav_pal24 + 8U);
		OCPS_REG = (UINT8)(0x80U | (5U << 3));
		th_ocpd8_home(wav_pal24 + 16U);
		return;
	}
	if (mode == 7U) /* S6_MASK_NOWAIT_CARD: BGP6 = th_card8 */
	{
		BCPS_REG = (UINT8)(0x80U | (6U << 3));
		th_bcpd8_home(th_card8);
	}
	else /* S6_MASK_NOWAIT_BK (9U): BGP6 = th_book8, BGP3.c1/BGP4.c1 = th_book8.c0, OBP5 = th_obp5_bmk8 */
	{
		BCPS_REG = 0x9AU; BCPD_REG = th_book8[0]; BCPD_REG = th_book8[1];
		BCPS_REG = 0xA2U; BCPD_REG = th_book8[0]; BCPD_REG = th_book8[1];
		BCPS_REG = (UINT8)(0x80U | (6U << 3));
		th_bcpd8_home(th_book8);
		OCPS_REG = (UINT8)(0x80U | (5U << 3));
		th_ocpd8_home(th_obp5_bmk8);
	}
}

static void th_blast_all_pals_asm(void) __naked
{
	__asm
	ld	a, #0x80
	ldh	(0x68), a
	ld	hl, #(_s4_page_buf + 1200)
	ld	b, #8
00001$:
	ld	a, (hl+)
	ldh	(0x69), a
	ld	a, (hl+)
	ldh	(0x69), a
	ld	a, (hl+)
	ldh	(0x69), a
	ld	a, (hl+)
	ldh	(0x69), a
	ld	a, (hl+)
	ldh	(0x69), a
	ld	a, (hl+)
	ldh	(0x69), a
	ld	a, (hl+)
	ldh	(0x69), a
	ld	a, (hl+)
	ldh	(0x69), a
	dec	b
	jr	NZ, 00001$

	ld	a, #0x80
	ldh	(0x6A), a
	ld	hl, #(_s4_page_buf + 1264)
	ld	b, #8
00002$:
	ld	a, (hl+)
	ldh	(0x6B), a
	ld	a, (hl+)
	ldh	(0x6B), a
	ld	a, (hl+)
	ldh	(0x6B), a
	ld	a, (hl+)
	ldh	(0x6B), a
	ld	a, (hl+)
	ldh	(0x6B), a
	ld	a, (hl+)
	ldh	(0x6B), a
	ld	a, (hl+)
	ldh	(0x6B), a
	ld	a, (hl+)
	ldh	(0x6B), a
	dec	b
	jr	NZ, 00002$
	ret
	__endasm;
}

/* Single-VBlank atomic commit of OAM[39] + Tab 3 [设置] 160B GDMA + all 128B BGP/OBP (finishes by LY=148!) */
extern UINT8 cfg_tab_vis[4];
void th_vbl_commit_set_home(void)
{
	UINT16 tsrc = (UINT16)((((UINT16)s4_page_buf + 15U) & 0xFFF0U) + 1408U);
	UINT16 tsrc2 = (UINT16)(tsrc + 80U);
	UINT8  vis = cfg_tab_vis[3] & 3U;
	UINT8  off80 = (UINT8)(vis * 80U);
	UINT16 d0 = (UINT16)(0x8100U + off80);
	UINT16 d1 = (UINT16)(0x8240U + off80);

	th_vbl_commit_req = 0U;
	if (!cgb_mode) return;

	shadow_OAM[39].y    = (th_loaded_id == 1U) ? 0U : 16U;
	shadow_OAM[39].x    = (UINT8)(vis * 40U + 40U);
	shadow_OAM[39].tile = (vis == 3U) ? S4_TILE_TCORN_T3 : S4_TILE_TCORN_STD;
	shadow_OAM[39].prop = (UINT8)(S_BANK | 4U);
	refresh_OAM();
	HDMA1_REG = (UINT8)(tsrc >> 8);  HDMA2_REG = (UINT8)tsrc;
	HDMA3_REG = (UINT8)(d0 >> 8);    HDMA4_REG = (UINT8)d0;    HDMA5_REG = 4U;
	HDMA1_REG = (UINT8)(tsrc2 >> 8); HDMA2_REG = (UINT8)tsrc2;
	HDMA3_REG = (UINT8)(d1 >> 8);    HDMA4_REG = (UINT8)d1;    HDMA5_REG = 4U;
	th_blast_all_pals_asm();
}

void wp_copy_rom_to_sram30_home(UINT8 rom_bank, const UINT8 *rom_src, UINT16 len)
{
	UINT8 old = _current_bank;
	hw_set_page(A000Address_SRAM);
	HW_BANK = 30U;
	SWITCH_ROM(rom_bank);
	memcpy((void *)0xA008U, rom_src, len);
	SWITCH_ROM(old);
	HW_BANK = 0U;
	hw_set_page(A000Address_TF);
}

void s6_srch_reset(void)
{
	s6_srch_active = 0U;
	s6_srch_count  = 0U;
	s6_srch_cache_valid = 0U;
}

UINT16 s6_real_idx(UINT16 view_idx)
{
	UINT16 real_i;
	if (!s6_srch_active)
		return view_idx;
	hw_set_page(A000Address_SRAM);
	HW_BANK = SRCH_SRAM_BANK;
	real_i = ((const UINT16 *)SRCH_ACTIVE_MAP)[view_idx];
	return real_i;
}

/* ============================================================================
   Crystal-Locked Hardware Timer-ISR Wave Ch3 Packet Streamer (v7.6 Clean-Room:
   - < 4% CPU (~165 M-cycles/block) Pre-Shaped 16B Packet Consumer
   - NR12=0x08 Master HPF Bias Lock + NR51=0x00 Reload Rail-Spike Shield
   - 1,024-Packet (16 KB, 2.0s @ 16.384kHz) CGB SVBK WRAM Ring (Banks 2..5))
   ========================================================================== */
/* Full 87-entry *94 table (0..86): eliminates 16-bit software multiply in zh_fetch10 & zh_glyph_in! */
static const UINT16 S6_MUL94_87[87] = {
	   0U,   94U,  188U,  282U,  376U,  470U,  564U,  658U,  752U,  846U,
	 940U, 1034U, 1128U, 1222U, 1316U, 1410U, 1504U, 1598U, 1692U, 1786U,
	1880U, 1974U, 2068U, 2162U, 2256U, 2350U, 2444U, 2538U, 2632U, 2726U,
	2820U, 2914U, 3008U, 3102U, 3196U, 3290U, 3384U, 3478U, 3572U, 3666U,
	3760U, 3854U, 3948U, 4042U, 4136U, 4230U, 4324U, 4418U, 4512U, 4606U,
	4700U, 4794U, 4888U, 4982U, 5076U, 5170U, 5264U, 5358U, 5452U, 5546U,
	5640U, 5734U, 5828U, 5922U, 6016U, 6110U, 6204U, 6298U, 6392U, 6486U,
	6580U, 6674U, 6768U, 6862U, 6956U, 7050U, 7144U, 7238U, 7332U, 7426U,
	7520U, 7614U, 7708U, 7802U, 7896U, 7990U, 8084U
};

/* Fast 3x8-unrolled 24-byte 12px glyph fetch (0 generic-pointer memcpy call overhead!) */
void zh_fetch(UINT8 page, UINT16 off, UINT8 *dst)
{
	UINT8 old = _current_bank;
	const UINT8 *s = (const UINT8 *)(0x4000U + off);
	UINT8 b = 3U;

	SWITCH_ROM(page);
	do {
		*dst++ = *s++; *dst++ = *s++; *dst++ = *s++; *dst++ = *s++;
		*dst++ = *s++; *dst++ = *s++; *dst++ = *s++; *dst++ = *s++;
	} while (--b);
	SWITCH_ROM(old);
}

UINT8 zh_punct_in(UINT8 c1, UINT8 c2)
{
	if ((c1 == 0xA3U) && (c2 >= 0xA1U) && (c2 <= 0xFEU))
		return (UINT8)(c2 - 0x80U);
	if ((c1 == 0xA1U) && (c2 == 0xA1U))
		return ' ';
	if ((c1 == 0xA8U) && ((c2 == 0x43U) || (c2 == 0x44U)))
		return '-';
	return 0U;
}

UINT16 zh_glyph_in(UINT8 c1, UINT8 c2, UINT8 *page)
{
	UINT16 code = ((UINT16)c1 << 8) | c2;
	UINT16 loc;

	if (c2 < 0xA1U || c2 > 0xFEU || c1 > 0xF7U) { *page = 0U; return 0xFFFFU; }

	if      (code >= 0xF1BCU) { *page = 21U; loc = S6_MUL94_87[(UINT8)(c1 - 0xF1U)] + c2 - 0xBCU; }
	else if (code >= 0xEAA4U) { *page = 20U; loc = S6_MUL94_87[(UINT8)(c1 - 0xEAU)] + c2 - 0xA4U; }
	else if (code >= 0xE2EAU) { *page = 19U; loc = S6_MUL94_87[(UINT8)(c1 - 0xE2U)] + c2 - 0xEAU; }
	else if (code >= 0xDBD2U) { *page = 18U; loc = S6_MUL94_87[(UINT8)(c1 - 0xDBU)] + c2 - 0xD2U; }
	else if (code >= 0xD4BAU) { *page = 17U; loc = S6_MUL94_87[(UINT8)(c1 - 0xD4U)] + c2 - 0xBAU; }
	else if (code >= 0xCDA2U) { *page = 16U; loc = S6_MUL94_87[(UINT8)(c1 - 0xCDU)] + c2 - 0xA2U; }
	else if (code >= 0xC5E8U) { *page = 15U; loc = S6_MUL94_87[(UINT8)(c1 - 0xC5U)] + c2 - 0xE8U; }
	else if (code >= 0xBED0U) { *page = 14U; loc = S6_MUL94_87[(UINT8)(c1 - 0xBEU)] + c2 - 0xD0U; }
	else if (code >= 0xB7B8U) { *page = 13U; loc = S6_MUL94_87[(UINT8)(c1 - 0xB7U)] + c2 - 0xB8U; }
	else if (code >= 0xB0A0U) { *page = 12U; loc = S6_MUL94_87[(UINT8)(c1 - 0xB0U)] + c2 - 0xA0U; }
	else if (code >= 0xA8B9U) { *page = 11U; loc = S6_MUL94_87[(UINT8)(c1 - 0xA8U)] + c2 - 0xB9U; }
	else if (code >= 0xA1A0U) { *page = 10U; loc = S6_MUL94_87[(UINT8)(c1 - 0xA1U)] + c2 - 0xA1U; }
	else                      { *page = 0U;  return 0xFFFFU; }

	if (loc >= 682U) { *page = 0U; return 0xFFFFU; }
	return (UINT16)((loc << 4) + (loc << 3));
}

/* Pure SM83 ASM 10x10 glyph unpacker from 16B-aligned `src` (DE) into `dst20` (BC); returns A = nz. */
static UINT8 s6_unpack10_asm(const UINT8 *src, UINT8 *dst20) __naked
{
	(void)src;
	(void)dst20;
	__asm
	ld	h, b
	ld	l, c
	ld	a, e
	add	a, #10
	ld	b, a
	ld	c, #0x00
	ld	a, #0x05
00001$:
	push	af
	ld	a, (de)
	inc	e
	ld	(hl+), a
	or	a, c
	ld	c, a
	push	de
	ld	e, b
	ld	a, (de)
	pop	de
	inc	b
	push	af
	or	a, c
	ld	c, a
	pop	af
	push	af
	and	a, #0xC0
	ld	(hl+), a
	ld	a, (de)
	inc	e
	ld	(hl+), a
	or	a, c
	ld	c, a
	pop	af
	swap	a
	and	a, #0xC0
	ld	(hl+), a
	pop	af
	dec	a
	jr	NZ, 00001$
	ld	a, c
	ret
	__endasm;
}

/* Unpack 10x10 GB2312 glyph from ROM banks 32..39 into 20-byte dst (10 rows x 2B).
   ~4x faster via LUT + ASM unpacker; falls back to cropped hzk12 for rare Level-2 kanji. */
UINT8 zh_fetch10(UINT8 c1, UINT8 c2, UINT8 *dst20)
{
	UINT8 old, page, nz;
	UINT16 idx, off12;
	const UINT8 *src;

	if (c1 < 0xA1U || c1 > 0xF7U || c2 < 0xA1U || c2 > 0xFEU)
	{
		memset(dst20, 0, 20U);
		return 0U;
	}

	idx  = S6_MUL94_87[(UINT8)(c1 - 0xA1U)] + (UINT8)(c2 - 0xA1U);
	page = (UINT8)(32U + (UINT8)(idx >> 10));
	src  = (const UINT8 *)(0x4000U + ((idx & 0x03FFU) << 4));

	old = _current_bank;
	SWITCH_ROM(page);
	nz = s6_unpack10_asm(src, dst20);
	SWITCH_ROM(old);

	if (nz != 0U)
		return 1U;

	off12 = zh_glyph_in(c1, c2, &page);
	if (off12 != 0xFFFFU)
	{
		old = _current_bank;
		SWITCH_ROM(page);
		memcpy(dst20, (const void *)(0x4000U + off12 + 2U), 20U);
		SWITCH_ROM(old);
		return 1U;
	}
	return 0U;
}

/* Mode-0/1 hardware-safe copy from Bank 6 S4_SPR_DATA directly to VRAM Bank 1 0x8000! */
void s6_copy_vram_bank1_home(const UINT8 *src, UINT8 tile_cnt) __naked
{
	(void)src;
	(void)tile_cnt;
	__asm
	push	bc
	ld	b, a
	ld	hl, #0x8000
00010$:
	ld	c, #0x10
00011$:
	ld	a, (de)
	push	af
	ld	a, #0x01
	di
	ldh	(0x4F), a
00012$:
	ldh	a, (0x41)
	and	a, #0x02
	jr	NZ, 00012$
	pop	af
	ld	(hl+), a
	xor	a, a
	ldh	(0x4F), a
	ei
	inc	de
	dec	c
	jr	NZ, 00011$
	dec	b
	jr	NZ, 00010$
	pop	bc
	ret
	__endasm;
}

/* 16x-unrolled 512-byte copy from 0xA000 SD window to dst (DE=dst, BC=src in __sdcccall(1)). */
void s4_copy_sd512(UINT8 *dst, const UINT8 *src) __naked
{
	(void)dst;
	(void)src;
	__asm
	ld	h, b
	ld	l, c
	ld	b, #64
00001$:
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
	dec	b
	jr	NZ, 00001$
	ret
	__endasm;
}

/* Mode-0/1 hardware-safe 16-byte VRAM tile reader (__sdcccall(1): DE=vram_src, BC=ram_dst) */
void s6_read_vram16_home(UINT16 vram_src, UINT8 *ram_dst) __naked
{
	(void)vram_src;
	(void)ram_dst;
	__asm
	ld	h, d
	ld	l, e
	ld	d, b
	ld	e, c
	ld	a, (#_cgb_mode)
	or	a, a
	jr	NZ, 00003$
	ld	b, #8
00010$:
	di
00011$:
	ldh	a, (0x41)
	and	a, #0x02
	jr	NZ, 00011$
	ld	a, (hl+)
	ld	(de), a
	inc	de
	ld	a, (hl+)
	ld	(de), a
	ei
	inc	de
	dec	b
	jr	NZ, 00010$
	ret
00003$:
	ld	b, #4
00001$:
	di
00002$:
	ldh	a, (0x41)
	and	a, #0x02
	jr	NZ, 00002$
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
	ei
	inc	de
	dec	b
	jr	NZ, 00001$
	ret
	__endasm;
}

UINT8  s6_c1_cnt = 0U;
UINT16 s6_c1_va[18];
UINT8  s6_c1_val[18];

void s6_apply_col1_pokes_home(void) __naked
{
	__asm
	ld	a, (#_s6_c1_cnt)
	or	a, a
	ret	Z
	ld	b, a
	xor	a, a
	ld	(#_s6_c1_cnt), a
	ld	hl, #_s6_c1_va
	ld	de, #_s6_c1_val
00001$:
	ld	c, (hl)
	inc	hl
	push	hl
	ld	h, (hl)
	ld	l, c
	ld	a, (de)
	inc	de
	ld	(hl+), a
	xor	a, a
	ld	(hl), a
	pop	hl
	inc	hl
	dec	b
	jr	NZ, 00001$
	ret
	__endasm;
}

void s6_commit_tab_attrs_home(UINT8 oo5, UINT8 on5) __naked
{
	(void)oo5;
	(void)on5;
	__asm
	ld	l, a
	ld	h, #0x98
	ld	a, #0x01
	ldh	(0x4F), a
	ld	(hl+), a
	ld	(hl+), a
	ld	(hl+), a
	ld	(hl+), a
	ld	(hl), a
	ld	bc, #28
	add	hl, bc
	ld	(hl+), a
	ld	(hl+), a
	ld	(hl+), a
	ld	(hl+), a
	ld	(hl), a
	ld	l, e
	ld	h, #0x98
	inc	a
	ld	(hl+), a
	ld	(hl+), a
	ld	(hl+), a
	ld	(hl+), a
	ld	(hl), #0x07
	add	hl, bc
	ld	(hl+), a
	ld	(hl+), a
	ld	(hl+), a
	ld	(hl+), a
	ld	(hl), #0x07
	xor	a, a
	ldh	(0x4F), a
	ret
	__endasm;
}

/* v8.0: cfg_wppath_* relocated to Bank 58 v8_hub_wp.c (SRAM Bank 17 0xA580) */
