/* ============================================================================
   cc936_zh.c  -  code page 936 (GB2312 + CP936 supplement), SM83 asm + batch
   ========================================================================== */

#include <gb/gb.h>
#include "ff.h"

#define CP_O2U_BANK0    28U
#define CP_U2O_BANK0    22U

#define CP_O2U_BANKS    2U
#define CP_U2O_BANKS    6U

static const UINT cp_o2u_split[CP_O2U_BANKS] = { 0xA1A1U, 0xD3FCU };
static const UINT cp_u2o_split[CP_U2O_BANKS] =
	{ 0x0000U, 0x5B32U, 0x6B32U, 0x7B32U, 0x8B32U, 0x9B32U };

static const UINT cp_o2u_ext[][2] = {
	{0xA840U, 0x02CAU}, {0xA841U, 0x02CBU}, {0xA842U, 0x02D9U}, {0xA843U, 0x2013U}, {0xA844U, 0x2015U},
	{0xA845U, 0x2025U}, {0xA846U, 0x2035U}, {0xA847U, 0x2105U}, {0xA848U, 0x2109U}, {0xA849U, 0x2196U},
	{0xA84AU, 0x2197U}, {0xA84BU, 0x2198U}, {0xA84CU, 0x2199U}, {0xA84DU, 0x2215U}, {0xA84EU, 0x221FU},
	{0xA84FU, 0x2223U}, {0xA850U, 0x2252U}, {0xA851U, 0x2266U}, {0xA852U, 0x2267U}, {0xA853U, 0x22BFU},
	{0xA854U, 0x2550U}, {0xA855U, 0x2551U}, {0xA856U, 0x2552U}, {0xA857U, 0x2553U}, {0xA858U, 0x2554U},
	{0xA859U, 0x2555U}, {0xA85AU, 0x2556U}, {0xA85BU, 0x2557U}, {0xA85CU, 0x2558U}, {0xA85DU, 0x2559U},
	{0xA85EU, 0x255AU}, {0xA85FU, 0x255BU}, {0xA860U, 0x255CU}, {0xA861U, 0x255DU}, {0xA862U, 0x255EU},
	{0xA863U, 0x255FU}, {0xA864U, 0x2560U}, {0xA865U, 0x2561U}, {0xA866U, 0x2562U}, {0xA867U, 0x2563U},
	{0xA868U, 0x2564U}, {0xA869U, 0x2565U}, {0xA86AU, 0x2566U}, {0xA86BU, 0x2567U}, {0xA86CU, 0x2568U},
	{0xA86DU, 0x2569U}, {0xA86EU, 0x256AU}, {0xA86FU, 0x256BU}, {0xA870U, 0x256CU}, {0xA871U, 0x256DU},
	{0xA872U, 0x256EU}, {0xA873U, 0x256FU}, {0xA874U, 0x2570U}, {0xA875U, 0x2571U}, {0xA876U, 0x2572U},
	{0xA877U, 0x2573U}, {0xA878U, 0x2581U}, {0xA879U, 0x2582U}, {0xA87AU, 0x2583U}, {0xA87BU, 0x2584U},
	{0xA87CU, 0x2585U}, {0xA87DU, 0x2586U}, {0xA87EU, 0x2587U}, {0xA880U, 0x2588U}, {0xA881U, 0x2589U},
	{0xA882U, 0x258AU}, {0xA883U, 0x258BU}, {0xA884U, 0x258CU}, {0xA885U, 0x258DU}, {0xA886U, 0x258EU},
	{0xA887U, 0x258FU}, {0xA888U, 0x2593U}, {0xA889U, 0x2594U}, {0xA88AU, 0x2595U}, {0xA88BU, 0x25BCU},
	{0xA88CU, 0x25BDU}, {0xA88DU, 0x25E2U}, {0xA88EU, 0x25E3U}, {0xA88FU, 0x25E4U}, {0xA890U, 0x25E5U},
	{0xA891U, 0x2609U}, {0xA892U, 0x2295U}, {0xA893U, 0x3012U}, {0xA894U, 0x301DU}, {0xA895U, 0x301EU},
	{0xA940U, 0x3021U}, {0xA941U, 0x3022U}, {0xA942U, 0x3023U}, {0xA943U, 0x3024U}, {0xA944U, 0x3025U},
	{0xA945U, 0x3026U}, {0xA946U, 0x3027U}, {0xA947U, 0x3028U}, {0xA948U, 0x3029U}, {0xA949U, 0x32A3U},
	{0xA94AU, 0x338EU}, {0xA94BU, 0x338FU}, {0xA94CU, 0x339CU}, {0xA94DU, 0x339DU}, {0xA94EU, 0x339EU},
	{0xA94FU, 0x33A1U}, {0xA950U, 0x33C4U}, {0xA951U, 0x33CEU}, {0xA952U, 0x33D1U}, {0xA953U, 0x33D2U},
	{0xA954U, 0x33D5U}, {0xA955U, 0xFE30U}, {0xA956U, 0xFFE2U}, {0xA957U, 0xFFE4U}, {0xA959U, 0x2121U},
	{0xA95AU, 0x3231U}, {0xA95CU, 0x2010U}, {0xA960U, 0x30FCU}, {0xA961U, 0x309BU}, {0xA962U, 0x309CU},
	{0xA963U, 0x30FDU}, {0xA964U, 0x30FEU}, {0xA965U, 0x3006U}, {0xA966U, 0x309DU}, {0xA967U, 0x309EU},
	{0xA968U, 0xFE49U}, {0xA969U, 0xFE4AU}, {0xA96AU, 0xFE4BU}, {0xA96BU, 0xFE4CU}, {0xA96CU, 0xFE4DU},
	{0xA96DU, 0xFE4EU}, {0xA96EU, 0xFE4FU}, {0xA96FU, 0xFE50U}, {0xA970U, 0xFE51U}, {0xA971U, 0xFE52U},
	{0xA972U, 0xFE54U}, {0xA973U, 0xFE55U}, {0xA974U, 0xFE56U}, {0xA975U, 0xFE57U}, {0xA976U, 0xFE59U},
	{0xA977U, 0xFE5AU}, {0xA978U, 0xFE5BU}, {0xA979U, 0xFE5CU}, {0xA97AU, 0xFE5DU}, {0xA97BU, 0xFE5EU},
	{0xA97CU, 0xFE5FU}, {0xA97DU, 0xFE60U}, {0xA97EU, 0xFE61U}, {0xA980U, 0xFE62U}, {0xA981U, 0xFE63U},
	{0xA982U, 0xFE64U}, {0xA983U, 0xFE65U}, {0xA984U, 0xFE66U}, {0xA985U, 0xFE68U}, {0xA986U, 0xFE69U},
	{0xA987U, 0xFE6AU}, {0xA988U, 0xFE6BU}, {0xA996U, 0x3007U}, {0xFD9CU, 0xF92CU}, {0xFD9DU, 0xF979U},
	{0xFD9EU, 0xF995U}, {0xFD9FU, 0xF9E7U}, {0xFDA0U, 0xF9F1U}, {0xFE40U, 0xFA0CU}, {0xFE41U, 0xFA0DU},
	{0xFE42U, 0xFA0EU}, {0xFE43U, 0xFA0FU}, {0xFE44U, 0xFA11U}, {0xFE45U, 0xFA13U}, {0xFE46U, 0xFA14U},
	{0xFE47U, 0xFA18U}, {0xFE48U, 0xFA1FU}, {0xFE49U, 0xFA20U}, {0xFE4AU, 0xFA21U}, {0xFE4BU, 0xFA23U},
	{0xFE4CU, 0xFA24U}, {0xFE4DU, 0xFA27U}, {0xFE4EU, 0xFA28U}, {0xFE4FU, 0xFA29U}
};

static WCHAR cp_ext_lookup (UINT key)
{
	UINT lo = 0U;
	UINT hi = (UINT)(sizeof(cp_o2u_ext) / sizeof(cp_o2u_ext[0]));
	UINT mid, k;

	while (lo < hi)
	{
		mid = (UINT)(lo + (hi - lo) / 2U);
		k = cp_o2u_ext[mid][0];
		if (k == key) return (WCHAR)cp_o2u_ext[mid][1];
		if (k < key) lo = mid + 1U;
		else         hi = mid;
	}
	return 0;
}

/* Zero-spill SM83 register-only 12-step binary search across 4096 sorted 4-byte
   (key_lo, key_hi, val_lo, val_hi) pairs at 0x4000..0x7FFF (~132 M-cycles).
   SDCC __sdcccall(1): key in DE (D=key_hi, E=key_lo), returns WCHAR in BC. */
static WCHAR cp_bsearch_4k(UINT key) __naked
{
	(void)key;
	__asm
	ld	b, d
	ld	c, e
	ld	de, #0x4000

	ld	a, d
	or	a, #0x20
	ld	h, a
	ld	l, #0x00
	ld	a, c
	sub	a, (hl)
	inc	l
	ld	a, b
	sbc	a, (hl)
	jr	C, 00001$
	ld	d, h
00001$:
	ld	a, d
	or	a, #0x10
	ld	h, a
	ld	l, #0x00
	ld	a, c
	sub	a, (hl)
	inc	l
	ld	a, b
	sbc	a, (hl)
	jr	C, 00002$
	ld	d, h
00002$:
	ld	a, d
	or	a, #0x08
	ld	h, a
	ld	l, #0x00
	ld	a, c
	sub	a, (hl)
	inc	l
	ld	a, b
	sbc	a, (hl)
	jr	C, 00003$
	ld	d, h
00003$:
	ld	a, d
	or	a, #0x04
	ld	h, a
	ld	l, #0x00
	ld	a, c
	sub	a, (hl)
	inc	l
	ld	a, b
	sbc	a, (hl)
	jr	C, 00004$
	ld	d, h
00004$:
	ld	a, d
	or	a, #0x02
	ld	h, a
	ld	l, #0x00
	ld	a, c
	sub	a, (hl)
	inc	l
	ld	a, b
	sbc	a, (hl)
	jr	C, 00005$
	ld	d, h
00005$:
	ld	a, d
	or	a, #0x01
	ld	h, a
	ld	l, #0x00
	ld	a, c
	sub	a, (hl)
	inc	l
	ld	a, b
	sbc	a, (hl)
	jr	C, 00006$
	ld	d, h
00006$:
	ld	h, d
	ld	l, #0x80
	ld	a, c
	sub	a, (hl)
	inc	l
	ld	a, b
	sbc	a, (hl)
	jr	C, 00007$
	ld	e, #0x80
00007$:
	ld	a, e
	or	a, #0x40
	ld	l, a
	ld	a, c
	sub	a, (hl)
	inc	l
	ld	a, b
	sbc	a, (hl)
	jr	C, 00008$
	dec	l
	ld	e, l
00008$:
	ld	a, e
	or	a, #0x20
	ld	l, a
	ld	a, c
	sub	a, (hl)
	inc	l
	ld	a, b
	sbc	a, (hl)
	jr	C, 00009$
	dec	l
	ld	e, l
00009$:
	ld	a, e
	or	a, #0x10
	ld	l, a
	ld	a, c
	sub	a, (hl)
	inc	l
	ld	a, b
	sbc	a, (hl)
	jr	C, 00010$
	dec	l
	ld	e, l
00010$:
	ld	a, e
	or	a, #0x08
	ld	l, a
	ld	a, c
	sub	a, (hl)
	inc	l
	ld	a, b
	sbc	a, (hl)
	jr	C, 00011$
	dec	l
	ld	e, l
00011$:
	ld	a, e
	or	a, #0x04
	ld	l, a
	ld	a, c
	sub	a, (hl)
	inc	l
	ld	a, b
	sbc	a, (hl)
	jr	C, 00012$
	dec	l
	ld	e, l
00012$:
	ld	l, e
	ld	a, (hl+)
	cp	a, c
	jr	NZ, 00013$
	ld	a, (hl+)
	cp	a, b
	jr	NZ, 00013$
	ld	a, (hl+)
	ld	c, a
	ld	b, (hl)
	ret
00013$:
	ld	bc, #0x0000
	ret
	__endasm;
}

/* Pure SM83 assembly batch UTF-16LE -> GBK converter in Bank 0 (~155 M-cycles/char)!
   __sdcccall(1): DE = wsrc, BC = dst; returns UINT8 byte length in A. */
static BYTE cp_s_old;
static BYTE cp_s_cur;
static BYTE cp_s_len;
static BYTE cp_c_init;
static BYTE cp_u2o_cache[64];
static const WCHAR *cp_s_wsrc;
static UINT8 *cp_s_dst;
UINT8 cp_u2o_needs_sfn;
extern UINT8 cp_u2o_fold_str_b(const WCHAR *wsrc, UINT8 *dst) __banked;
extern WCHAR cp_fold_to_oem_b(WCHAR chr) __banked;

static UINT8 cp_call_fold_b(void)
{
	return cp_u2o_fold_str_b(cp_s_wsrc, cp_s_dst);
}

UINT8 cp_u2o_str(const WCHAR *wsrc, UINT8 *dst) __naked
{
	(void)wsrc; (void)dst;
	__asm
	xor	a, a
	ld	(_cp_u2o_needs_sfn), a
	ld	hl, #_cp_s_wsrc
	ld	a, e
	ld	(hl+), a
	ld	(hl), d
	ld	hl, #_cp_s_dst
	ld	a, c
	ld	(hl+), a
	ld	(hl), b
	ld	a, (_cp_c_init)
	cp	a, #0xA5
	jr	Z, 00019$
	ld	a, #0xA5
	ld	(_cp_c_init), a
	push	bc
	ld	hl, #_cp_u2o_cache
	xor	a, a
	ld	b, #64
00018$:
	ld	(hl+), a
	dec	b
	jr	NZ, 00018$
	pop	bc
00019$:
	ldh	a, (__current_bank + 0)
	ld	(_cp_s_old), a
	ld	a, #0xFF
	ld	(_cp_s_cur), a
	xor	a, a
	ld	(_cp_s_len), a

00020$:
	ld	a, (de)
	inc	de
	ld	l, a
	ld	a, (de)
	inc	de
	ld	h, a
	or	a, l
	jp	Z, 00050$
	ld	a, h
	and	a, l
	inc	a
	jp	Z, 00050$

	ld	a, h
	cp	a, #0x03
	jp	Z, 00070$
	cp	a, #0x30
	jr	NZ, 00028$
	ld	a, l
	cp	a, #0x99
	jp	Z, 00070$
	cp	a, #0x9A
	jp	Z, 00070$
00028$:
	ld	a, h
	and	a, #0xF8
	cp	a, #0xD8
	jp	Z, 00070$
	ld	a, h
	or	a, a
	jr	NZ, 00030$
	bit	7, l
	jr	NZ, 00030$

	; ASCII fast path
	ld	a, (_cp_s_len)
	cp	a, #249
	jp	NC, 00060$
	inc	a
	ld	(_cp_s_len), a
	ld	a, l
	ld	(bc), a
	inc	bc
	jp	00020$

00030$:
	; 16-entry direct-mapped WRAM cache lookup: slot = ((L ^ H) & 0x0F) * 4
	push	de
	ld	d, h
	ld	e, l
	ld	a, l
	xor	a, h
	and	a, #0x0F
	add	a, a
	add	a, a
	add	a, #<(_cp_u2o_cache)
	ld	l, a
	ld	a, #>(_cp_u2o_cache)
	adc	a, #0x00
	ld	h, a
	ld	a, (hl+)
	cp	a, e
	jr	NZ, 00039$
	ld	a, (hl+)
	cp	a, d
	jr	NZ, 00039$
	ld	a, (hl+)
	ld	h, (hl)
	ld	l, a
	pop	de
	jr	00036$

00039$:
	; Cache miss: DE = w (d=w_hi, e=w_lo), [SP] = wsrc
	push	de
	ld	a, e
	sub	a, #0x32
	ld	a, d
	sbc	a, #0x5B
	jr	C, 00031$
	cp	a, #0x40
	jr	NC, 00032$
	swap	a
	and	a, #0x0F
	add	a, #23
	jr	00033$
00031$:
	ld	a, #22
	jr	00033$
00032$:
	ld	a, #27
00033$:
	ld	hl, #_cp_s_cur
	cp	a, (hl)
	jr	Z, 00034$
	ld	(hl), a
	ldh	(__current_bank + 0), a
	ld	(#0x2000), a
00034$:
	push	bc
	call	_cp_bsearch_4k
	ld	d, b
	ld	e, c
	pop	bc
	pop	hl

	ld	a, l
	xor	a, h
	and	a, #0x0F
	add	a, a
	add	a, a
	add	a, #<(_cp_u2o_cache)
	push	bc
	ld	c, a
	ld	a, #>(_cp_u2o_cache)
	adc	a, #0x00
	ld	b, a
	ld	a, l
	ld	(bc), a
	inc	bc
	ld	a, h
	ld	(bc), a
	inc	bc
	ld	a, e
	ld	(bc), a
	inc	bc
	ld	a, d
	ld	(bc), a
	pop	bc
	ld	h, d
	ld	l, e
	pop	de

00036$:
	ld	a, h
	cp	a, #0xB0
	jp	C, 00070$
	cp	a, #0xF8
	jp	NC, 00070$
	cp	a, #0xD7
	jr	NZ, 00037$
	ld	a, l
	cp	a, #0xFA
	jp	NC, 00070$
00037$:
	ld	a, l
	sub	a, #0xA1
	cp	a, #94
	jp	NC, 00070$

	ld	a, (_cp_s_len)
	cp	a, #248
	jp	NC, 00060$
	add	a, #2
	ld	(_cp_s_len), a
	ld	a, h
	ld	(bc), a
	inc	bc
	ld	a, l
	ld	(bc), a
	inc	bc
	jp	00020$

00035$:
	ld	a, (_cp_s_len)
	cp	a, #249
	jp	NC, 00060$
	inc	a
	ld	(_cp_s_len), a
	ld	a, l
	ld	(bc), a
	inc	bc
	jp	00020$

00060$:
	xor	a, a
	ld	(_cp_s_len), a
00050$:
	xor	a, a
	ld	(bc), a
	ld	a, (_cp_s_old)
	ldh	(__current_bank + 0), a
	ld	(#0x2000), a
	ld	a, (_cp_s_len)
	ret

00070$:
	ld	a, (_cp_s_old)
	ldh	(__current_bank + 0), a
	ld	(#0x2000), a
	jp	_cp_call_fold_b
	__endasm;
}

static WCHAR cp_lookup (UINT key, BYTE bank0, const UINT *split, BYTE banks)
{
	WCHAR c;
	BYTE old = _current_bank;
	BYTE blk = 0U, i;

	for (i = 1U; i < banks; i++)
	{
		if (key >= split[i]) blk = i;
		else break;
	}

	SWITCH_ROM((BYTE)(bank0 + blk));
	c = cp_bsearch_4k(key);
	SWITCH_ROM(old);
	return c;
}

WCHAR cp_raw_u2o(WCHAR chr)
{
	return cp_lookup(chr, CP_U2O_BANK0, cp_u2o_split, CP_U2O_BANKS);
}

WCHAR cp_raw_o2u(WCHAR chr)
{
	WCHAR c = cp_lookup(chr, CP_O2U_BANK0, cp_o2u_split, CP_O2U_BANKS);
	if (c == 0U) c = cp_ext_lookup((UINT)chr);
	return c;
}

WCHAR ff_convert (
	WCHAR	chr,
	UINT	dir
)
{
	if (chr < 0x80)
		return chr;

	if (dir)
		return cp_raw_o2u(chr);
	else
		return cp_fold_to_oem_b(chr);
}

WCHAR ff_wtoupper (
	WCHAR	chr
)
{
	if (chr >= 'a' && chr <= 'z')
		return (WCHAR)(chr - ('a' - 'A'));
	return chr;
}
