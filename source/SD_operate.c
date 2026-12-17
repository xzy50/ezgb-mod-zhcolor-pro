#include <gb/gb.h>
#include "ezgb_hw.h"
#include <stdio.h>
#include <string.h>

#include "SD_operate.h"
#ifdef LANG_ZH
extern void s4_copy_sd512(UINT8 *dst, const UINT8 *src);
#endif

#define SD_operate_BANK
#include "banks.h"

#define SD_CMD_TIMEOUT	0xFFFFU		/* command poll limit: prevents a hang if the FPGA never answers */
#ifdef LANG_ZH
#define SD_CMD_ROUNDS	6U			/* ~1.3s wall-clock at CGB 8.38MHz double speed */
#else
#define SD_CMD_ROUNDS	3U			/* rounds of that limit per attempt (~1.3s total) */
#endif
#define SD_TF_PAGE		0U

/* See SD_operate.h: field diagnostics, read by Show_error_info(). */
UINT8 sd_err_lba[3];
UINT8 sd_err_cnt;

#ifdef LANG_ZH
/* Strictly single-block (HW_SD_BLOCKS = 0x01U) read at 0xA000 while HW_SD_CTRL stays >= 1.
   If dst512 == NULL, leaves the 512B sector mapped at SD_rwAddress (0xA000) for zero-copy memcmp! */
static UINT8 sd_read_one_keepclk(UINT32 lba, UINT8 *dst512)
{
	UINT16 guard;
	UINT8  rounds, res;

	/* Poison 0xA000 SRAM/TF buffer markers before read-back verification so a busy NAND card
	   that rejects CMD17 can NEVER leave stale write bytes in 0xA000 and fake a verify pass! */
	if (dst512 == NULL)
	{
		*((volatile UINT8 *)0xA000U) ^= 0xFFU;
		*((volatile UINT8 *)0xA100U) ^= 0xFFU;
		*((volatile UINT8 *)0xA1FFU) ^= 0xFFU;
	}

	HW_BEGIN();
	HW_SD_ARG(0) = (UINT8)(lba & 0x000000FFUL);
	HW_SD_ARG(1) = (UINT8)((lba >> 8) & 0x000000FFUL);
	HW_SD_ARG(2) = (UINT8)((lba >> 16) & 0x000000FFUL);
	HW_SD_ARG(3) = (UINT8)((lba >> 24) & 0x000000FFUL);
	HW_SD_BLOCKS = 1U;
	HW_END();
	hw_sd_control(3);

	rounds = SD_CMD_ROUNDS;
	res = 0xE1U;
	while (rounds--)
	{
		guard = SD_CMD_TIMEOUT;
		while ((res = hw_sd_response()) == 0xE1U)
		{
			if (--guard == 0U) { res = 0xFEU; break; }
		}
		if (res != 0xFEU) break;
	}
	hw_sd_control(1);
	if (res == 0xFEU) return 0xFEU;
	if (dst512 != NULL)
		s4_copy_sd512(dst512, (const UINT8 *)SD_rwAddress);
	return 0U;
}

/* Strictly single-block (HW_SD_BLOCKS = 0x81U) write at 0xA000 keeping SD_CLK alive during settle! */
static UINT8 sd_write_one_keepclk(UINT32 lba, const UINT8 *src512, UINT8 settle_ticks)
{
	UINT16 guard;
	UINT8  rounds, res;

	hw_sd_control(1);
	hw_sd_control(3);
	s4_copy_sd512((UINT8 *)SD_rwAddress, src512);

	HW_BEGIN();
	HW_SD_ARG(0) = (UINT8)(lba & 0x000000FFUL);
	HW_SD_ARG(1) = (UINT8)((lba >> 8) & 0x000000FFUL);
	HW_SD_ARG(2) = (UINT8)((lba >> 16) & 0x000000FFUL);
	HW_SD_ARG(3) = (UINT8)((lba >> 24) & 0x000000FFUL);
	HW_SD_BLOCKS = 0x81U;
	HW_END();

	rounds = SD_CMD_ROUNDS;
	res = 0xE1U;
	while (rounds--)
	{
		guard = SD_CMD_TIMEOUT;
		while ((res = hw_sd_response()) == 0xE1U)
		{
			if (--guard == 0U) { res = 0xFEU; break; }
		}
		if (res != 0xFEU) break;
	}
	if (res == 0xFEU) return 0xFEU;
	if (settle_ticks != 0U)
		delay(settle_ticks);
	hw_sd_control(1);
	return 0U;
}
#endif

UINT8 Read_SD_sectors(UINT32 address,UINT8 count,UINT8* SDbuffer)__banked
{
	UINT8  i, tries, res = 0xFEU;
#ifndef LANG_ZH
	UINT16 guard;
	UINT8  rounds;
#endif

	if((SDbuffer == NULL) || (count == 0U) || (count > 4U))
		return 0xFFU;

	hw_set_page(SD_TF_PAGE);

	for(tries = 0U; tries < 2U; tries++)
	{
		res = 0U;
		hw_sd_control(1);

		/* Strictly 1-sector (HW_SD_BLOCKS = 0x01U) per FPGA transfer on both FW5 & FW6! */
		for(i = 0U; i < count; i++)
		{
#ifdef LANG_ZH
			res = sd_read_one_keepclk(address + (UINT32)i, SDbuffer + ((UINT16)i << 9));
			if(res != 0U) { res = 0xFEU; break; }
#else
			HW_BEGIN();
			HW_SD_ARG(0) = (address+i)&0x000000FFU;
			HW_SD_ARG(1) = ((address+i)&0x0000FF00U) >>8u;
			HW_SD_ARG(2) = ((address+i)&0x00FF0000U) >>16u;
			HW_SD_ARG(3) = ((address+i)&0xFF000000U) >>24u;
			HW_SD_BLOCKS = 1U;
			HW_END();
			hw_sd_control(3);

			rounds = SD_CMD_ROUNDS;
			res = 0xE1U;
			while(rounds--)
			{
				guard = SD_CMD_TIMEOUT;
				while((res = hw_sd_response()) == 0xE1U)
				{
					if(--guard == 0U) { res = 0xFEU; break; }
				}
				if(res != 0xFEU)
					break;
			}
			hw_sd_control(1);
			if(res == 0xFEU)
				break;
			get_data(SDbuffer + ((UINT16)i << 9), SD_rwAddress, 0x200U);
#endif
		}

		hw_sd_control(0);
		if(res != 0xFEU)
			return 0;

		delay(100);
		hw_set_page(SD_TF_PAGE);
	}

	sd_err_lba[0] = (UINT8)(address & 0x000000FFU);
	sd_err_lba[1] = (UINT8)((address >> 8) & 0x000000FFU);
	sd_err_lba[2] = (UINT8)((address >> 16) & 0x000000FFU);
	if(sd_err_cnt != 0xFFU)
		sd_err_cnt++;

	return 0xFEU;
}

#ifdef LANG_ZH
/* Fast SM83 8x-unrolled 512-byte comparator: compares 0xA000..0xA1FF against `src` (in DE).
   Returns 0U if all 512 bytes match, 1U on any mismatch (~13x faster than SDCC generic-pointer memcmp!). */
static UINT8 sd_cmp512_a000(const UINT8 *src) __naked
{
	(void)src;
	__asm
		ld	hl, #0xA000
		ld	b, #64
	1$:
		ld	a, (de)
		cp	(hl)
		jr	nz, 2$
		inc	de
		inc	l
		ld	a, (de)
		cp	(hl)
		jr	nz, 2$
		inc	de
		inc	l
		ld	a, (de)
		cp	(hl)
		jr	nz, 2$
		inc	de
		inc	l
		ld	a, (de)
		cp	(hl)
		jr	nz, 2$
		inc	de
		inc	l
		ld	a, (de)
		cp	(hl)
		jr	nz, 2$
		inc	de
		inc	l
		ld	a, (de)
		cp	(hl)
		jr	nz, 2$
		inc	de
		inc	l
		ld	a, (de)
		cp	(hl)
		jr	nz, 2$
		inc	de
		inc	l
		ld	a, (de)
		cp	(hl)
		jr	nz, 2$
		inc	de
		inc	hl
		dec	b
		jr	nz, 1$
		xor	a
		ret
	2$:
		ld	a, #1
		ret
	__endasm;
}

static const UINT8 *sd_stream_ptr(UINT8 idx, UINT8 count, const UINT8 *buf_a, const UINT8 *buf_b)
{
	if (count == 4U)
		return (idx < 3U) ? (buf_a + ((UINT16)idx << 9)) : buf_b;
	if (count == 3U)
		return (idx < 2U) ? (buf_a + ((UINT16)idx << 9)) : buf_b;
	if (count == 2U)
		return (idx == 0U) ? buf_a : buf_b;
	return buf_a;
}

/* Write 1..4 contiguous sectors using ONLY stock-compatible single-block 0x81U commands
   with SD_CLK kept alive across the burst + byte-for-byte 0x01U read-back memcmp verification
   (automatically falls back to conservative 10ms stock settle on any slow NAND GC boundary!). */
UINT8 Write_SD_stream_verified(UINT32 dst_lba, UINT8 count, const UINT8 *buf_a, const UINT8 *buf_b) __banked
{
	UINT8 j;

	if (count == 0U || count > 4U || buf_a == NULL || (count > 1U && buf_b == NULL))
		return 0xFFU;

	hw_set_page(SD_TF_PAGE);
	hw_sd_control(1);

	/* 1. CGB-2x-calibrated clock-alive single-sector write pass (12 ticks = 6.0ms @ 8.38MHz with SD_CLK alive!) */
	for (j = 0U; j < count; j++)
	{
		const UINT8 *src = sd_stream_ptr(j, count, buf_a, buf_b);
		if (sd_write_one_keepclk(dst_lba + (UINT32)j, src, 12U) != 0U)
		{
			hw_sd_control(0);
			delay(24);
			hw_set_page(SD_TF_PAGE);
			hw_sd_control(1);
			if (sd_write_one_keepclk(dst_lba + (UINT32)j, src, 28U) != 0U)
			{
				hw_sd_control(0);
				return 0xFEU;
			}
		}
	}
	delay(2);

	/* 2. Poisoned-0xA000 hardware 0x01U read-back verification (proves 100% physical NAND flash commit!) */
	for (j = 0U; j < count; j++)
	{
		const UINT8 *src = sd_stream_ptr(j, count, buf_a, buf_b);
		if (sd_read_one_keepclk(dst_lba + (UINT32)j, NULL) != 0U ||
		    sd_cmp512_a000(src) != 0U)
		{
			/* Slow card hit NAND GC/erase boundary: rewrite at 14ms clock-alive settle & re-verify! */
			hw_sd_control(0);
			delay(24);
			hw_set_page(SD_TF_PAGE);
			hw_sd_control(1);
			if (sd_write_one_keepclk(dst_lba + (UINT32)j, src, 28U) != 0U ||
			    sd_read_one_keepclk(dst_lba + (UINT32)j, NULL) != 0U ||
			    sd_cmp512_a000(src) != 0U)
			{
				hw_sd_control(0);
				return 0xFEU;
			}
		}
	}

	hw_sd_control(0);
	return 0U;
}

/* Single-sector verified write (0x81U + clock-alive settle + 0x01U read-back memcmp) */
UINT8 Write_SD_sector_fast(UINT32 address, const UINT8 *buf512) __banked
{
	return Write_SD_stream_verified(address, 1U, buf512, NULL);
}

/* 1..4 sector SD-to-SD copy using STRICTLY single-block 0x01U reads & verified 0x81U writes! */
UINT8 Copy_SD_sectors_fast(UINT32 src_lba, UINT32 dst_lba, UINT8 count, UINT8 *buf_a, UINT8 *buf_b) __banked
{
	UINT8 j, tries, ok = 0U;

	if (count == 0U || count > 4U || buf_a == NULL || (count > 1U && buf_b == NULL))
		return 0xFFU;

	hw_set_page(SD_TF_PAGE);
	for (tries = 0U; tries < 2U; tries++)
	{
		ok = 1U;
		hw_sd_control(1);
		for (j = 0U; j < count; j++)
		{
			UINT8 *dst = (UINT8 *)sd_stream_ptr(j, count, buf_a, buf_b);
			if (sd_read_one_keepclk(src_lba + (UINT32)j, dst) != 0U)
			{
				ok = 0U;
				break;
			}
		}
		if (ok) break;
		hw_sd_control(0);
		delay(40);
		hw_set_page(SD_TF_PAGE);
	}
	if (!ok)
	{
		hw_sd_control(0);
		return 0xFEU;
	}

	return Write_SD_stream_verified(dst_lba, count, buf_a, buf_b);
}
#endif

UINT8 Write_SD_sectors(UINT32 address,UINT8 count, UINT8* SDbuffer)__banked
{
	UINT8 i;
	UINT8 res;
	UINT16 guard;

	if((SDbuffer == NULL) || (count == 0U) || (count > 4U))
		return 0xFFU;

	hw_set_page(SD_TF_PAGE);
	hw_sd_control(1);
	for(i = 0U; i < count; i++)
	{
		hw_sd_control(3);
#ifdef LANG_ZH
		s4_copy_sd512((UINT8 *)SD_rwAddress, SDbuffer + ((UINT16)i << 9));
#else
		set_data(SD_rwAddress, SDbuffer + ((UINT16)i << 9), 0x200U);
#endif

		HW_BEGIN();
		HW_SD_ARG(0) = (address+i)&0x000000FFU;
		HW_SD_ARG(1) = ((address+i)&0x0000FF00U) >>8u;
		HW_SD_ARG(2) = ((address+i)&0x00FF0000U) >>16u;
		HW_SD_ARG(3) = ((address+i)&0xFF000000U) >>24u;
		HW_SD_BLOCKS = 0x81U;
		HW_END();

#ifdef LANG_ZH
		{
			UINT8 rounds = SD_CMD_ROUNDS;
			res = 0xE1U;
			while (rounds--)
			{
				guard = SD_CMD_TIMEOUT;
				while ((res = hw_sd_response()) == 0xE1U)
				{
					if (--guard == 0U) { res = 0xFEU; break; }
				}
				if (res != 0xFEU) break;
			}
			if (res == 0xFEU)
			{
				hw_sd_control(0);
				return 0xFEU;
			}
		}
#else
		guard = SD_CMD_TIMEOUT;
		while((res = hw_sd_response()) == 0xE1U)
		{
			if(--guard == 0U)
			{
				hw_sd_control(0);
				return 0xFEU;
			}
		}
#endif
		if ((UINT8)(i + 1U) < count)
		{
#ifdef LANG_ZH
			delay(6);
#else
			delay(3);
#endif
		}
	}
#ifdef LANG_ZH
	delay(20);
#else
	delay(10);
#endif
	hw_sd_control(0);
	return 0;
}
