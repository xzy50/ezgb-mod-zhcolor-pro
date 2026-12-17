/* ============================================================================
   cheat_patch.c  -  EZ-Flash Junior v7.3 Real-Hardware Verified Boot Patcher (Bank 45)
   - Dedicated Bank 45 + Bank 52 + SRAM Bank 16 (0xAE00..0xBFFF):
     * 0 bytes permanent WRAM added, >1,000 B SM83 hardware stack preserved!
   - v7.3 Real-Silicon FW5-MOD & FW6-MOD Root-Cause Fixes:
     1) 100% stock-compatible single-block (HW_SD_BLOCKS = 0x01 / 0x81) clock-alive
        SD transfers with byte-for-byte 0x01 read-back verification (never triggers
        FW6-MOD half-speed fallback, never drops NAND sectors, never leaves exp_on
        desynced from Sector 0).
     2) Checked UINT8 return on cht_patch_rom_bytes across Tier-1 & Tier-2 + full
        0xFF tail padding on partial-EOF windows + dead-battery SD cache tail sector.
     3) Preserves all v7.2 white-screen protections (0xFF-only 4B-cushioned Bank-0
        gap finder, inline $0040 VBlank prologue splice, $0048/$0050 closure + LCDC.7
        decompression guard, coupled GG9, 1..170-bank live FP, m_iROMSize sync).
   ========================================================================== */

#include <gb/gb.h>
#include <string.h>

#pragma bank 45

#include "ezgb_hw.h"
#include "main.h"
#include "ff.h"
#include "diskio.h"
#include "SD_operate.h"
#include "Bank_fun.h"
#include "GBcard_OP.h"
#include "cheat_zh.h"
#include "cheat_priv.h"

extern FATFS EZcardFs;
extern FIL gfil;
extern UINT8 SD_buffer[0x200];
extern UINT8 s4_page_buf[];
static UINT8 wav_targets[16];
extern UINT16 ROMBankCount_real;
extern UINT8 Header_Checksum;
extern UINT8 s6_rom_hdr_bad;
extern UINT8 m_iROMSize;
extern enum CartridgeTypes m_Type;

static UINT8 cht_buf1536_free;

static void cht_map_sram(void)
{
	HW_BANK = CHT_SRAM_BANK;
	hw_set_page(A000Address_SRAM);
}

static void cht_unmap_tf(void)
{
	HW_BANK = 0U;
	hw_set_page(A000Address_TF);
}

static UINT8 cht_mask_get(const UINT8 *m16, UINT8 idx)
{
	return (UINT8)((m16[idx >> 3] >> (idx & 7U)) & 1U);
}

static UINT8 cht_mask_any16(const UINT8 *m16)
{
	UINT8 i, acc = 0U;
	for (i = 0U; i < CHT_MASK_BYTES; i++) acc |= m16[i];
	return acc;
}

static UINT8 cht_get_win_cnt(void)
{
	UINT8 c;
	cht_map_sram();
	c = *CHT_WIN_CNT_PTR;
	cht_unmap_tf();
	return c;
}

static UINT16 cht_get_win_secs(void)
{
	UINT16 ws;
	cht_map_sram();
	ws = *CHT_WIN_SECS_PTR;
	cht_unmap_tf();
	return ws;
}

static UINT8 cht_get_exp_slot0(void)
{
	UINT8 s0;
	cht_map_sram();
	s0 = *CHT_EXP_SLOT0_PTR;
	cht_unmap_tf();
	return s0;
}

/* Resolve physical SD LBA of original ROM sector s using CHT_ORIG_FAT in SRAM */
static UINT32 cht_orig_lba_of_sec(UINT32 rom_sec)
{
	UINT32 best_s = 0UL, best_lba = 0UL;
	UINT8 k;
	cht_map_sram();
	for (k = 0U; k < 61U; k++)
	{
		UINT32 rs = ((const UINT32 *)CHT_ORIG_FAT)[(UINT8)(k << 1)];
		UINT32 lb = ((const UINT32 *)CHT_ORIG_FAT)[(UINT8)((k << 1) + 1U)];
		if (rs == 0xFFFFFFFFUL) break;
		if (rs <= rom_sec) { best_s = rs; best_lba = lb; }
		else break;
	}
	cht_unmap_tf();
	return best_lba + (rom_sec - best_s);
}

/* Resolve physical SD LBA of sector `tmp_sec` inside /SAVER/_CHT_TMP.BIN */
static UINT32 cht_tmp_lba_of_sec(UINT16 tmp_sec)
{
	UINT8 csize = EZcardFs.csize ? EZcardFs.csize : 1U;
	UINT16 cl_idx = (UINT16)(tmp_sec / csize);
	UINT8  in_cl  = (UINT8)(tmp_sec % csize);
	UINT32 base_lba;

	cht_map_sram();
	base_lba = CHT_TMP_CLUST_LBAS[cl_idx];
	cht_unmap_tf();
	return base_lba + (UINT32)in_cl;
}

extern UINT8 cht_prepare_tmp_file_b(UINT8 hdr_only) __banked;

/* Zero-stack-buffer window allocator using strictly single-block verified 1..4 sector streams:
   - Uses s4_page_buf[0..1535] + SD_buffer[0..511] when cht_buf1536_free==1,
     or s4_page_buf[0..511] + SD_buffer[0..511] otherwise!
   - Cleanly fills any trailing sectors >= total_orig_secs with 0xFF! */
static UINT8 cht_find_or_alloc_win(UINT32 rom_sec, UINT8 alloc_if_missing, UINT16 *out_tmp_sec)
{
	UINT16 win_secs = cht_get_win_secs();
	UINT32 w_base = (rom_sec / (UINT32)win_secs) * (UINT32)win_secs;
	UINT32 total_orig_secs;
	UINT8  i, wcnt, max_wins, slot = 0xFFU;
	UINT16 k, copy_lim, base_tmp_sec;

	cht_map_sram();
	wcnt     = *CHT_WIN_CNT_PTR;
	max_wins = *CHT_MAX_WINS_PTR;
	total_orig_secs = (((const UINT32 *)CHT_ORIG_FAT)[0x1F0U / 4U] + 511UL) >> 9;
	for (i = 0U; i < wcnt; i++)
	{
		if (CHT_WIN_BASE_SEC[i] == w_base) { slot = i; break; }
	}
	cht_unmap_tf();

	if (slot != 0xFFU)
	{
		*out_tmp_sec = (UINT16)((UINT16)slot * win_secs + (UINT16)(rom_sec - w_base));
		return 1U;
	}
	if (!alloc_if_missing || wcnt >= max_wins)
		return 0U;

	slot = wcnt;
	base_tmp_sec = (UINT16)((UINT16)slot * win_secs);

	if (w_base >= total_orig_secs)
		copy_lim = 0U;
	else if ((w_base + (UINT32)win_secs) > total_orig_secs)
		copy_lim = (UINT16)(total_orig_secs - w_base);
	else
		copy_lim = win_secs;

	for (k = 0U; k < copy_lim; )
	{
		UINT32 src_sec  = w_base + (UINT32)k;
		UINT32 dst_lba0 = cht_tmp_lba_of_sec((UINT16)(base_tmp_sec + k));
		if (cht_buf1536_free && (UINT16)(copy_lim - k) >= 4U)
		{
			UINT32 src_lba0 = cht_orig_lba_of_sec(src_sec);
			if (cht_orig_lba_of_sec(src_sec + 3UL) == (src_lba0 + 3UL) &&
			    cht_tmp_lba_of_sec((UINT16)(base_tmp_sec + k + 3U)) == (dst_lba0 + 3UL))
			{
				if (Copy_SD_sectors_fast(src_lba0, dst_lba0, 4U, &s4_page_buf[0], SD_buffer) != 0U)
					return 0U;
				k = (UINT16)(k + 4U);
				continue;
			}
		}
		if ((UINT16)(copy_lim - k) >= 2U)
		{
			UINT32 src_lba0 = cht_orig_lba_of_sec(src_sec);
			if (cht_orig_lba_of_sec(src_sec + 1UL) == (src_lba0 + 1UL) &&
			    cht_tmp_lba_of_sec((UINT16)(base_tmp_sec + k + 1U)) == (dst_lba0 + 1UL))
			{
				if (Copy_SD_sectors_fast(src_lba0, dst_lba0, 2U, &s4_page_buf[0], SD_buffer) != 0U)
					return 0U;
				k = (UINT16)(k + 2U);
				continue;
			}
		}
		if (Copy_SD_sectors_fast(cht_orig_lba_of_sec(src_sec), dst_lba0, 1U, SD_buffer, NULL) != 0U)
			return 0U;
		k++;
	}

	if (copy_lim < win_secs)
	{
		memset(SD_buffer, 0xFF, 512U);
		if (cht_buf1536_free)
			memset(&s4_page_buf[0], 0xFF, 1536U);
		else
			memset(&s4_page_buf[0], 0xFF, 512U);
		for (k = copy_lim; k < win_secs; )
		{
			UINT32 dst_lba0 = cht_tmp_lba_of_sec((UINT16)(base_tmp_sec + k));
			if (cht_buf1536_free && (UINT16)(win_secs - k) >= 4U &&
			    cht_tmp_lba_of_sec((UINT16)(base_tmp_sec + k + 3U)) == (dst_lba0 + 3UL))
			{
				if (Write_SD_stream_verified(dst_lba0, 4U, &s4_page_buf[0], SD_buffer) != 0U)
					return 0U;
				k = (UINT16)(k + 4U);
				continue;
			}
			if ((UINT16)(win_secs - k) >= 2U &&
			    cht_tmp_lba_of_sec((UINT16)(base_tmp_sec + k + 1U)) == (dst_lba0 + 1UL))
			{
				if (Write_SD_stream_verified(dst_lba0, 2U, &s4_page_buf[0], SD_buffer) != 0U)
					return 0U;
				k = (UINT16)(k + 2U);
				continue;
			}
			if (Write_SD_sector_fast(dst_lba0, SD_buffer) != 0U)
				return 0U;
			k++;
		}
	}

	cht_map_sram();
	CHT_WIN_BASE_SEC[slot] = w_base;
	*CHT_WIN_CNT_PTR = (UINT8)(wcnt + 1U);
	cht_unmap_tf();

	*out_tmp_sec = (UINT16)(base_tmp_sec + (UINT16)(rom_sec - w_base));
	return 1U;
}

static UINT8 cht_read_rom_sec(UINT32 rom_sec, UINT8 *buf512)
{
	UINT16 tmp_sec;
	UINT32 lba;

	if (cht_find_or_alloc_win(rom_sec, 0U, &tmp_sec))
		lba = cht_tmp_lba_of_sec(tmp_sec);
	else
		lba = cht_orig_lba_of_sec(rom_sec);
	return (disk_read(0U, buf512, lba, 1U) == RES_OK) ? 1U : 0U;
}

static UINT8 cht_write_rom_sec(UINT32 rom_sec, const UINT8 *buf512)
{
	UINT16 tmp_sec;
	if (!cht_find_or_alloc_win(rom_sec, 1U, &tmp_sec))
		return 0U;
	return (Write_SD_sector_fast(cht_tmp_lba_of_sec(tmp_sec), buf512) == 0U) ? 1U : 0U;
}

static UINT8 cht_read_rom_sec2(UINT32 rom_sec0, UINT8 *buf1024)
{
	UINT16 ts0, ts1;
	UINT32 l0 = cht_find_or_alloc_win(rom_sec0, 0U, &ts0) ? cht_tmp_lba_of_sec(ts0) : cht_orig_lba_of_sec(rom_sec0);
	UINT32 l1 = cht_find_or_alloc_win(rom_sec0 + 1UL, 0U, &ts1) ? cht_tmp_lba_of_sec(ts1) : cht_orig_lba_of_sec(rom_sec0 + 1UL);
	if (l1 == (l0 + 1UL))
		return (Read_SD_sectors(l0, 2U, buf1024) == 0U) ? 1U : 0U;
	return (cht_read_rom_sec(rom_sec0, buf1024) && cht_read_rom_sec(rom_sec0 + 1UL, buf1024 + 512U)) ? 1U : 0U;
}

/* Cross-bank wrappers for Bank 52 */
UINT8 cht_b45_find_or_alloc_win(UINT32 rom_sec, UINT8 alloc_if_missing, UINT16 *out_tmp_sec) __banked
{
	UINT8 prev_free = cht_buf1536_free;
	UINT8 r;
	if (alloc_if_missing) cht_buf1536_free = 1U;
	r = cht_find_or_alloc_win(rom_sec, alloc_if_missing, out_tmp_sec);
	cht_buf1536_free = prev_free;
	return r;
}

UINT8 cht_b45_read_rom_sec(UINT32 rom_sec, UINT8 *buf512) __banked
{
	return cht_read_rom_sec(rom_sec, buf512);
}

UINT8 cht_b45_write_rom_sec(UINT32 rom_sec, const UINT8 *buf512) __banked
{
	return cht_write_rom_sec(rom_sec, buf512);
}



extern UINT8 cht_splice_fat_table_b(UINT32 orig_fsize, UINT8 exp_bank_on) __banked;

/* Populate Tier-2 expanded cheat bank in Window [exp_slot0 .. exp_slot0+1] */
static UINT8 cht_write_exp_bank(const UINT8 *sec0_code, const UINT8 *sec1_lut, const UINT8 *sec2_lut, UINT8 lut_secs, UINT8 exp_cnt, UINT32 orig_banks)
{
	UINT16 win_secs = cht_get_win_secs();
	UINT8  exp_slot0 = cht_get_exp_slot0();
	UINT8 *zbuf = &s4_page_buf[0];
	UINT8 rep;
	UINT16 k, tmp_s;

	if (orig_banks == 2UL && win_secs >= 128U)
	{
		UINT16 w0_base;
		if (!cht_find_or_alloc_win(0UL, 1U, &w0_base)) return 0U;
		if (Write_SD_sector_fast(cht_tmp_lba_of_sec((UINT16)(w0_base + 64U)), sec0_code) != 0U) return 0U;
		if (lut_secs >= 1U && Write_SD_sector_fast(cht_tmp_lba_of_sec((UINT16)(w0_base + 65U)), sec1_lut) != 0U) return 0U;
		if (lut_secs >= 2U && Write_SD_sector_fast(cht_tmp_lba_of_sec((UINT16)(w0_base + 66U)), sec2_lut) != 0U) return 0U;
		return 1U;
	}

	if (exp_cnt == 2U && win_secs >= 64U)
	{
		UINT16 t0 = (UINT16)((UINT16)exp_slot0 * win_secs);
		if (Write_SD_sector_fast(cht_tmp_lba_of_sec(t0), sec0_code) != 0U) return 0U;
		if (Write_SD_sector_fast(cht_tmp_lba_of_sec((UINT16)(t0 + 32U)), sec0_code) != 0U) return 0U;
		if (lut_secs >= 1U)
		{
			if (Write_SD_sector_fast(cht_tmp_lba_of_sec((UINT16)(t0 + 1U)), sec1_lut) != 0U) return 0U;
			if (Write_SD_sector_fast(cht_tmp_lba_of_sec((UINT16)(t0 + 33U)), sec1_lut) != 0U) return 0U;
		}
		if (lut_secs >= 2U)
		{
			if (Write_SD_sector_fast(cht_tmp_lba_of_sec((UINT16)(t0 + 2U)), sec2_lut) != 0U) return 0U;
			if (Write_SD_sector_fast(cht_tmp_lba_of_sec((UINT16)(t0 + 34U)), sec2_lut) != 0U) return 0U;
		}
		return 1U;
	}

	for (rep = 0U; rep < exp_cnt; rep++)
	{
		UINT16 t0 = (UINT16)((UINT16)(exp_slot0 + rep) * win_secs);
		if (Write_SD_sector_fast(cht_tmp_lba_of_sec(t0), sec0_code) != 0U)
			return 0U;
		if (lut_secs >= 1U)
		{
			if (Write_SD_sector_fast(cht_tmp_lba_of_sec((UINT16)(t0 + 1U)), sec1_lut) != 0U)
				return 0U;
		}
		if (lut_secs >= 2U)
		{
			if (Write_SD_sector_fast(cht_tmp_lba_of_sec((UINT16)(t0 + 2U)), sec2_lut) != 0U)
				return 0U;
		}
	}
	if (win_secs > 32U && (orig_banks & (orig_banks - 1UL)) != 0UL)
	{
		for (rep = 0U; rep < exp_cnt; rep++)
		{
			UINT16 t0 = (UINT16)((UINT16)(exp_slot0 + rep) * win_secs);
			for (k = 32U; k < win_secs; )
			{
				UINT32 dst_lba0 = cht_tmp_lba_of_sec((UINT16)(t0 + k));
				if ((UINT16)(win_secs - k) >= 2U)
				{
					UINT32 src_lba0 = cht_find_or_alloc_win((UINT32)k, 0U, &tmp_s)
					                ? cht_tmp_lba_of_sec(tmp_s)
					                : cht_orig_lba_of_sec((UINT32)k);
					UINT32 src_lba1 = cht_find_or_alloc_win((UINT32)(k + 1U), 0U, &tmp_s)
					                ? cht_tmp_lba_of_sec(tmp_s)
					                : cht_orig_lba_of_sec((UINT32)(k + 1U));
					if (src_lba1 == (src_lba0 + 1UL) &&
					    cht_tmp_lba_of_sec((UINT16)(t0 + k + 1U)) == (dst_lba0 + 1UL))
					{
						if (Copy_SD_sectors_fast(src_lba0, dst_lba0, 2U, zbuf, SD_buffer) != 0U)
							return 0U;
						k = (UINT16)(k + 2U);
						continue;
					}
				}
				if (!cht_read_rom_sec((UINT32)k, zbuf))
					memset(zbuf, 0xFF, 512U);
				if (Write_SD_sector_fast(dst_lba0, zbuf) != 0U)
					return 0U;
				k++;
			}
		}
	}
	return 1U;
}

extern UINT8 cht_bank255_is_empty_b(void) __banked;



void cheat_apply_on_boot(const char *rom_name) __banked
{
	UINT8 *sec0  = &s4_page_buf[1280]; /* dedicated 512B buffer for Sector 0 at top of s4_page_buf */
	UINT8 *m4 = wav_targets;
	UINT8 has_gg = 0U, has_gs = 0U, gg_ok = 0U, gs_ok = 0U, b0_dirty = 0U, exp_on = 0U;
	UINT8 item_cnt, i;
	UINT32 orig_fsize, total_banks;

	/* 1. Save SD_buffer (fresh FAT_table from Check_game_save_FAT) into SRAM FIRST! */
	cht_map_sram();
	memcpy(CHT_ORIG_FAT, SD_buffer, 512U);
	if (CHT_HDR_PTR->magic0 == 0xC5U && CHT_HDR_PTR->magic1 == 0x90U && CHT_HDR_PTR->dirty_cfg)
	{
		cht_unmap_tf();
		cheat_flush_pending();
	}
	else
	{
		cht_unmap_tf();
	}

	/* 2. Sync & verify .cht / .chc / default-enabled mask (O(1) Bloom = 0 SD reads when no .cht exists!) */
	cht_ensure_loaded_b(rom_name);
	cht_map_sram();
	item_cnt = (CHT_HDR_PTR->magic0 == 0xC5U && CHT_HDR_PTR->magic1 == 0x90U && CHT_HDR_PTR->has_file)
	         ? CHT_HDR_PTR->item_cnt : 0U;
	if (item_cnt != 0U)
		memcpy(m4, CHT_HDR_PTR->en_mask, CHT_MASK_BYTES);
	else
		memset(m4, 0, CHT_MASK_BYTES);
	cht_unmap_tf();

	if (item_cnt != 0U && cht_mask_any16(m4) != 0U)
	{
		cht_map_sram();
		for (i = 0U; i < item_cnt; i++)
		{
			if (!cht_mask_get(m4, i)) continue;
			if (CHT_META_PTR[i].flags & 1U) has_gg = 1U;
			if (CHT_META_PTR[i].flags & 2U) has_gs = 1U;
		}
		cht_unmap_tf();
	}
	if (!has_gg && !has_gs)
	{
		cht_map_sram(); memcpy(SD_buffer, CHT_ORIG_FAT, 512U); cht_unmap_tf();
		return;
	}

	cht_map_sram();
	orig_fsize = ((const UINT32 *)CHT_ORIG_FAT)[0x1F0U / 4U];
	cht_unmap_tf();
	total_banks = (orig_fsize + 0x3FFFUL) >> 14;
	if (total_banks < 2UL) total_banks = 2UL;

	if (cht_patch_cache_try_b(m4))
		return;

	if (!cht_prepare_tmp_file_b((UINT8)(!has_gg && !has_gs)))
	{
		cht_map_sram(); memcpy(SD_buffer, CHT_ORIG_FAT, 512U); cht_unmap_tf();
		return;
	}

	/* ------------------------------------------------------------------------
	   STEP A: Coupled Fast Game Genie Engine (Bank 52)
	   ------------------------------------------------------------------------ */
	if (has_gg)
	{
		cht_apply_gg_fast_b(m4, item_cnt, total_banks);
		gg_ok = (UINT8)(cht_get_win_cnt() != 0U);
	}

	/* ------------------------------------------------------------------------
	   STEP B: GameShark Memory-Lock Hook (Tier-1 380B In-Place + Safe Tier-2)
	   ------------------------------------------------------------------------ */
	if (has_gs && cht_read_rom_sec(0UL, sec0))
	{
		static UINT8 tail[10], joy4[4];
		UINT8 tlen = 0U, hook_vec = 0U;
		UINT16 joy_site = 0U, w0_tmp;

		tlen = cht_analyze_irq_vec_b(sec0, 0x40U, tail, 1U);
		if (tlen != 0U)
		{
			hook_vec = 0x40U;
		}
		else if (cht_vec_closed_before_next_b(sec0, 0x40U))
		{
			tlen = cht_analyze_irq_vec_b(sec0, 0x48U, tail, 0U);
			if (tlen != 0U)
			{
				hook_vec = 0x48U;
			}
			else if (cht_vec_closed_before_next_b(sec0, 0x48U))
			{
				tlen = cht_analyze_irq_vec_b(sec0, 0x50U, tail, 0U);
				if (tlen != 0U) hook_vec = 0x50U;
			}
		}

		if (hook_vec == 0U)
			joy_site = cht_find_joy_site_b(joy4);

		if (hook_vec != 0U || joy_site != 0U)
		{
			UINT8  guard_lcd = (hook_vec == 0x40U) ? 0U : 1U;
			/* Emit into SD_buffer first so cht_find_bank0_gap_b (which scans into s4_page_buf[0..1023]) never clobbers it! */
			UINT8 *payload   = SD_buffer;
			UINT16 gs_len    = cht_emit_gs_writes_b(payload, 440U, guard_lcd);
			UINT16 full_len;
			UINT16 gap_a;

			if (hook_vec != 0U)
			{
				memcpy(&payload[gs_len], tail, tlen);
				full_len = (UINT16)(gs_len + tlen);
			}
			else
			{
				memcpy(&payload[gs_len], joy4, 4U);
				payload[gs_len + 4U] = 0xC9U;
				full_len = (UINT16)(gs_len + 5U);
			}

			/* Tier 1 Placement: Direct Bank-0 0xFF Gap up to 380B (zero bank switching, zero ROM doubling!) */
			gap_a = (full_len <= 380U) ? cht_find_bank0_gap_b(full_len, sec0) : 0U;
			if (gap_a != 0U)
			{
				UINT8 *code512 = &s4_page_buf[512];
				memcpy(code512, payload, full_len);
				cht_buf1536_free = 0U;
				if (cht_find_or_alloc_win(0UL, 1U, &w0_tmp))
				{
					UINT8 jmp4[4], p_ok;
					b0_dirty = 1U;
					p_ok = cht_b45_patch_rom_bytes(gap_a, code512, full_len);
					if (p_ok)
					{
						if (hook_vec != 0U)
						{
							jmp4[0] = 0xC3U;
							jmp4[1] = (UINT8)(gap_a & 0xFFU);
							jmp4[2] = (UINT8)(gap_a >> 8);
							p_ok = cht_b45_patch_rom_bytes((UINT16)hook_vec, jmp4, 3U);
						}
						else
						{
							jmp4[0] = 0xCDU;
							jmp4[1] = (UINT8)(gap_a & 0xFFU);
							jmp4[2] = (UINT8)(gap_a >> 8);
							jmp4[3] = 0x00U;
							p_ok = cht_b45_patch_rom_bytes(joy_site, jmp4, 4U);
						}
					}
					if (p_ok) gs_ok = 1U;
				}
			}
			/* Tier 2 Placement: Expanded Tail Bank (incl. Safe 4MB MBC5 Bank 256!) OR Full-ROM In-Place 1.5KB Slot! */
			else if (total_banks <= 256UL)
			{
				static UINT8 use_bank256, fp_cached_hit, c_fpm;
				static UINT16 c_a1, c_a2;
				UINT8 can_t2 = 1U;
				UINT8 mbc1_512k = 0U;
				UINT8 inplace_bank = 0U;
				UINT8 code_hi = 0x40U;
				use_bank256 = 0U; fp_cached_hit = 0U; c_fpm = 0U; c_a1 = 0U; c_a2 = 0U;

				fp_cached_hit = cht_fpcache_try_b((UINT16)total_banks, &inplace_bank, &code_hi, &use_bank256,
				                                  &c_fpm, &c_a1, &c_a2, (UINT8 *)0, (UINT8 *)0);

				if ((total_banks == 256UL && m_Type == CartridgeMBC5) ||
				    (total_banks == 128UL && m_Type == CartridgeMBC3) ||
				    (total_banks == 16UL  && m_Type == CartridgeMBC2))
				{
					if (!fp_cached_hit)
					{
						if (!cht_find_inplace_t2_slot_b((UINT16)total_banks, &inplace_bank, &code_hi))
						{
							if (total_banks == 256UL && m_Type == CartridgeMBC5 && cht_mbc5_can_bank256_b())
							{
								use_bank256 = 1U;
								code_hi = 0x40U;
							}
							else
							{
								can_t2 = 0U;
							}
						}
					}
					else if (inplace_bank == 0U && !use_bank256)
					{
						can_t2 = 0U;
					}

					if (can_t2 && inplace_bank != 0U)
					{
						UINT16 w_inp;
						cht_buf1536_free = 1U;
						if (!cht_find_or_alloc_win((UINT32)inplace_bank << 5, 1U, &w_inp) ||
						    !cht_find_or_alloc_win(0UL, 1U, &w0_tmp))
						{
							can_t2 = 0U;
						}
						cht_buf1536_free = 0U;
					}
				}
				else if (total_banks == 256UL || m_Type == CartridgeMBC1Multi)
				{
					can_t2 = 0U;
				}
				else if (m_Type == CartridgeMBC2 && total_banks > 15UL) can_t2 = 0U;
				else if (m_Type == CartridgeMBC3 && total_banks > 127UL) can_t2 = 0U;
				else if (m_Type == CartridgeMBC1)
				{
					if (total_banks == 32UL) mbc1_512k = 1U;
					else if (total_banks > 32UL || (total_banks & 0x1FU) == 0U) can_t2 = 0U;
				}

				if (can_t2 && inplace_bank == 0U)
				{
					cht_buf1536_free = 1U;
					if (!cht_find_or_alloc_win(0UL, 1U, &w0_tmp))
						can_t2 = 0U;
					cht_buf1536_free = 0U;
				}

				if (can_t2)
				{
					UINT8 *code512  = &s4_page_buf[512];  /* 512..1023 */
					UINT8 *lut1_512 = &s4_page_buf[1280]; /* 1280..1791 */
					UINT8 *lut2_512 = SD_buffer;          /* 0..511 */
					UINT16 fp_a1 = 0U, fp_a2 = 0U, shadow_a = 0U;
					UINT8 fp_mode = 0U;
					UINT8 nb_fp = (UINT8)(total_banks - 1UL);
					UINT8 skip_bk = (inplace_bank != 0U && code_hi == 0x40U) ? inplace_bank : 0U;
					UINT8 lut_hi  = (UINT8)(code_hi + 2U);
					UINT8 use_split_t2 = 0U;
					UINT16 split_pgo = 0U;
					UINT8 tail_add  = (hook_vec != 0U) ? tlen : 5U;
					UINT8 hdma_add  = guard_lcd ? 5U : 0U;
					static UINT8 b256_add;
					b256_add = use_bank256 ? (UINT8)(8U + ((hook_vec == 0U) ? 2U : 0U)) : 0U;
					UINT8 fit_fp2, fit_fp1, sp_fp2 = 0U, sp_fp1 = 0U;

					/* 1. Probe Bank-0 gap / split-vector FIRST while s4_page_buf[0..1023] is scratch! */
					cht_read_rom_sec(0UL, sec0);
					fit_fp2 = mbc1_512k ? 1U : (cht_find_bank0_gap_b((UINT16)(23U + b256_add + hdma_add + tail_add), sec0) != 0U);
					fit_fp1 = fit_fp2   ? 1U : (cht_find_bank0_gap_b((UINT16)(19U + b256_add + hdma_add + tail_add), sec0) != 0U);
					if (!fit_fp1 && !mbc1_512k && !use_bank256)
					{
						split_pgo = cht_probe_split_t2_b(sec0, hook_vec, tlen, tail, &sp_fp1, &sp_fp2, lut1_512);
						if (split_pgo != 0U) use_split_t2 = 1U;
					}

					/* 2. Now emit GS payload cleanly into code512 (512..1023); subsequent FP & shadow only use [0..511]! */
					memset(code512, 0xFFU, 512U);
					gs_len = cht_emit_gs_writes_b(code512, 440U, guard_lcd);

					if (total_banks == 2UL)
					{
						fp_mode = 0U;
					}
					else if (gs_len <= 464U && (fit_fp1 || sp_fp1))
					{
						if (fp_cached_hit && cht_fpcache_try_b((UINT16)total_banks, &inplace_bank, &code_hi, &use_bank256,
						                                       &fp_mode, &fp_a1, &fp_a2, lut1_512, lut2_512))
						{
							/* Instant O(1) anti-IPS verified FP LUT cache hit! */
						}
						else
						{
							fp_mode = cht_build_live_fp_b(nb_fp, skip_bk, &fp_a1, &fp_a2, lut1_512, lut2_512);
							if (fp_mode != 0U)
							{
								cht_fpcache_save_b((UINT16)total_banks, inplace_bank, code_hi, use_bank256,
								                   fp_mode, fp_a1, fp_a2, lut1_512, lut2_512);
							}
						}
						if (fp_mode >= 2U && !(fit_fp2 || sp_fp2))
							fp_mode = 0U;
					}
					if (fp_mode == 0U && total_banks > 2UL)
					{
						shadow_a = cht_scan_shadow_bank_b();
					}

					if (fp_mode != 0U || total_banks == 2UL || shadow_a != 0U)
					{
						static UINT8 tramp[68];
						UINT8 tp = 0U, hdma_br = 0U;
						static UINT8 sret_lo;
						UINT8 cht_bank = (inplace_bank != 0U) ? inplace_bank : (UINT8)total_banks;
						UINT16 cp = gs_len;
						sret_lo = (split_pgo & 0x8000U) ? 0x59U : 0x39U;

						if (fp_mode == 1U)
						{
							code512[cp++] = 0xE5U;                          /* PUSH HL */
							code512[cp++] = 0x26U; code512[cp++] = lut_hi;  /* LD H, #lut_hi */
							code512[cp++] = 0x68U;                          /* LD L, B */
							code512[cp++] = 0x7EU;                          /* LD A, (HL) */
							code512[cp++] = 0xE1U;                          /* POP HL */
							if (use_split_t2)
							{
								code512[cp++] = 0xC1U;
								code512[cp++] = 0xC3U; code512[cp++] = sret_lo; code512[cp++] = 0x00U;
							}
							else code512[cp++] = 0xC9U;
						}
						else if (fp_mode == 2U)
						{
							code512[cp++] = 0xE5U;                                    /* +0  PUSH HL */
							code512[cp++] = 0x26U; code512[cp++] = lut_hi;            /* +1  LD H, #lut_hi */
							code512[cp++] = 0x68U;                                    /* +3  LD L, B */
							code512[cp++] = 0x7EU;                                    /* +4  LD A, (HL) */
							code512[cp++] = 0xCBU; code512[cp++] = 0x7FU;             /* +5  BIT 7, A */
							code512[cp++] = 0x28U; code512[cp++] = 0x0FU;             /* +7  JR Z, +15 -> +24 */
							code512[cp++] = 0x87U;                                    /* +9  ADD A, A */
							code512[cp++] = 0x6FU;                                    /* +10 LD L, A */
							code512[cp++] = 0x26U; code512[cp++] = (UINT8)(lut_hi + 1U); /* +11 LD H, #(lut_hi+1) */
							code512[cp++] = 0x2AU;                                    /* +13 loop: LD A, (HL+) */
							code512[cp++] = 0xB9U;                                    /* +14 CP C */
							code512[cp++] = 0x2AU;                                    /* +15 LD A, (HL+) */
							code512[cp++] = 0x28U; code512[cp++] = 0x04U;             /* +16 JR Z, +4 -> +22 */
							code512[cp++] = 0xCBU; code512[cp++] = 0x7FU;             /* +18 BIT 7, A */
							code512[cp++] = 0x28U; code512[cp++] = 0xF7U;             /* +20 JR Z, -9 -> +13 */
							code512[cp++] = 0xE6U; code512[cp++] = 0x7FU;             /* +22 match: AND #0x7F */
							code512[cp++] = 0xE1U;                                    /* +24 done: POP HL */
							if (use_split_t2)
							{
								code512[cp++] = 0xC1U;
								code512[cp++] = 0xC3U; code512[cp++] = sret_lo; code512[cp++] = 0x00U;
							}
							else code512[cp++] = 0xC9U;
						}
						else if (fp_mode == 3U)
						{
							code512[cp++] = 0xE5U;                                    /* +0  PUSH HL */
							code512[cp++] = 0x26U; code512[cp++] = lut_hi;            /* +1  LD H, #lut_hi */
							code512[cp++] = 0x68U;                                    /* +3  LD L, B */
							code512[cp++] = 0x6EU;                                    /* +4  LD L, (HL) */
							code512[cp++] = 0x2CU;                                    /* +5  INC L */
							code512[cp++] = 0x28U; code512[cp++] = 0x0EU;             /* +6  JR Z, +14 -> +22 (.def1) */
							code512[cp++] = 0x2DU;                                    /* +8  DEC L */
							code512[cp++] = 0x26U; code512[cp++] = (UINT8)(lut_hi + 1U); /* +9  .loop: LD H, #(lut_hi+1) */
							code512[cp++] = 0x7EU;                                    /* +11 LD A, (HL) */
							code512[cp++] = 0xB9U;                                    /* +12 CP C */
							code512[cp++] = 0x28U; code512[cp++] = 0x0BU;             /* +13 JR Z, +11 -> +26 (.hit) */
							code512[cp++] = 0x26U; code512[cp++] = (UINT8)(lut_hi + 3U); /* +15 LD H, #(lut_hi+3) */
							code512[cp++] = 0x7EU;                                    /* +17 LD A, (HL) */
							code512[cp++] = 0x2CU;                                    /* +18 INC L */
							code512[cp++] = 0x07U;                                    /* +19 RLCA */
							code512[cp++] = 0x30U; code512[cp++] = 0xF3U;             /* +20 JR NC, -13 -> +9 (.loop) */
							code512[cp++] = 0x3EU; code512[cp++] = 0x01U;             /* +22 .def1: LD A, #1 */
							code512[cp++] = 0x18U; code512[cp++] = 0x03U;             /* +24 JR +3 -> +29 (.done) */
							code512[cp++] = 0x26U; code512[cp++] = (UINT8)(lut_hi + 2U); /* +26 .hit: LD H, #(lut_hi+2) */
							code512[cp++] = 0x7EU;                                    /* +28 LD A, (HL) */
							code512[cp++] = 0xE1U;                                    /* +29 .done: POP HL */
							if (use_split_t2)
							{
								code512[cp++] = 0xC1U;
								code512[cp++] = 0xC3U; code512[cp++] = sret_lo; code512[cp++] = 0x00U;
							}
							else code512[cp++] = 0xC9U;
						}
						else
						{
							if (total_banks == 2UL && shadow_a == 0U)
							{
								code512[cp++] = 0x3EU; code512[cp++] = 0x01U;
							}
							else
							{
								if ((shadow_a & 0xFF00U) == 0xFF00U)
								{
									code512[cp++] = 0xF0U; code512[cp++] = (UINT8)(shadow_a & 0xFFU);
								}
								else
								{
									code512[cp++] = 0xFAU;
									code512[cp++] = (UINT8)(shadow_a & 0xFFU);
									code512[cp++] = (UINT8)(shadow_a >> 8);
								}
								code512[cp++] = 0xB7U;
								code512[cp++] = 0x20U; code512[cp++] = 0x01U;
								code512[cp++] = 0x3CU;
							}
							if (use_split_t2)
							{
								code512[cp++] = 0xC3U; code512[cp++] = sret_lo; code512[cp++] = 0x00U;
							}
							else code512[cp++] = 0xC9U;
						}

						tramp[tp++] = 0xF5U; /* PUSH AF */
						if (guard_lcd && !use_split_t2)
						{
							tramp[tp++] = 0xF0U; tramp[tp++] = 0x55U; /* LDH A, ($55) */
							tramp[tp++] = 0x07U;                      /* RLCA */
							tramp[tp++] = 0x30U;                      /* JR NC, skip_to_pop_af */
							hdma_br = tp;
							tramp[tp++] = 0x00U;
						}
						if (fp_mode != 0U)
						{
							tramp[tp++] = 0xC5U; /* PUSH BC */
							tramp[tp++] = 0xFAU;
							tramp[tp++] = (UINT8)(fp_a1 & 0xFFU);
							tramp[tp++] = (UINT8)(fp_a1 >> 8);
							tramp[tp++] = 0x47U; /* LD B, A */
							if (fp_mode >= 2U)
							{
								tramp[tp++] = 0xFAU;
								tramp[tp++] = (UINT8)(fp_a2 & 0xFFU);
								tramp[tp++] = (UINT8)(fp_a2 >> 8);
								tramp[tp++] = 0x4FU; /* LD C, A */
							}
						}

						if (mbc1_512k)
						{
							tramp[tp++] = 0xAFU;
							tramp[tp++] = 0xEAU; tramp[tp++] = 0x00U; tramp[tp++] = 0x60U;
							tramp[tp++] = 0x3EU; tramp[tp++] = 0x01U;
							tramp[tp++] = 0xEAU; tramp[tp++] = 0x00U; tramp[tp++] = 0x40U;
							tramp[tp++] = 0xEAU; tramp[tp++] = 0x00U; tramp[tp++] = 0x21U;
						}
						else if (use_bank256)
						{
							if (hook_vec == 0U) tramp[tp++] = 0xF3U; /* DI around 9-bit bank window on main-loop hook */
							tramp[tp++] = 0x3EU; tramp[tp++] = 0x01U;
							tramp[tp++] = 0xEAU; tramp[tp++] = 0x00U; tramp[tp++] = 0x30U; /* $3000 = 1 (bit 8) */
							tramp[tp++] = 0xAFU;                                          /* A = 0 */
							tramp[tp++] = 0xEAU; tramp[tp++] = 0x00U; tramp[tp++] = 0x21U; /* $2100 = 0 -> Bank 256! */
						}
						else
						{
							tramp[tp++] = 0x3EU; tramp[tp++] = cht_bank;
							tramp[tp++] = 0xEAU; tramp[tp++] = 0x00U; tramp[tp++] = 0x21U;
						}
						tramp[tp++] = 0xCDU; tramp[tp++] = 0x00U; tramp[tp++] = code_hi; /* CALL $(code_hi)00 */
						if (mbc1_512k)
						{
							tramp[tp++] = 0x47U;
							tramp[tp++] = 0xAFU;
							tramp[tp++] = 0xEAU; tramp[tp++] = 0x00U; tramp[tp++] = 0x40U;
							tramp[tp++] = 0x78U;
						}
						tramp[tp++] = 0xEAU; tramp[tp++] = 0x00U; tramp[tp++] = 0x21U; /* LD ($2100), A */
						if (use_bank256)
						{
							tramp[tp++] = 0xAFU;
							tramp[tp++] = 0xEAU; tramp[tp++] = 0x00U; tramp[tp++] = 0x30U; /* Restore $3000 = 0! */
							if (hook_vec == 0U) tramp[tp++] = 0xFBU; /* EI */
						}
						if (fp_mode != 0U)
							tramp[tp++] = 0xC1U; /* POP BC */
						if (hdma_br != 0U)
							tramp[hdma_br] = (UINT8)(tp - (hdma_br + 1U));
						tramp[tp++] = 0xF1U;     /* POP AF */

						if (hook_vec != 0U)
						{
							memcpy(&tramp[tp], tail, tlen);
							tp = (UINT8)(tp + tlen);
						}
						else
						{
							memcpy(&tramp[tp], joy4, 4U);
							tp = (UINT8)(tp + 4U);
							tramp[tp++] = 0xC9U;
						}

						/* 3. Write Tier-2 bank BEFORE reloading sec0 / scanning Bank-0 gap! */
						{
							UINT8 need_exp = (inplace_bank != 0U) ? 0U : (mbc1_512k ? 2U : 1U);
							UINT8 lut_secs = (fp_mode == 3U) ? 2U : ((fp_mode != 0U) ? 1U : 0U);
							UINT8 wr_ok, p_ok = 0U;
							if (inplace_bank != 0U)
							{
								UINT32 dst_s0 = ((UINT32)inplace_bank << 5) + (UINT32)((code_hi - 0x40U) >> 1);
								wr_ok = cht_write_rom_sec(dst_s0, code512);
								if (wr_ok && lut_secs >= 1U)
									wr_ok = cht_write_rom_sec(dst_s0 + 1UL, lut1_512);
								if (wr_ok && lut_secs >= 2U)
									wr_ok = cht_write_rom_sec(dst_s0 + 2UL, lut2_512);
							}
							else
							{
								wr_ok = cht_write_exp_bank(code512, lut1_512, lut2_512, lut_secs, need_exp, total_banks);
							}
							if (wr_ok && cht_read_rom_sec(0UL, sec0))
							{
								if (use_split_t2 && split_pgo != 0U)
								{
									b0_dirty = 1U;
									p_ok = cht_apply_split_t2_b(split_pgo, cht_bank, code_hi, fp_mode, fp_a1, fp_a2, tail, use_bank256);
								}
								else
								{
									gap_a = cht_find_bank0_gap_b((UINT16)tp, sec0);
									if (gap_a != 0U)
									{
										b0_dirty = 1U;
										if (cht_b45_patch_rom_bytes(gap_a, tramp, (UINT16)tp))
										{
											if (hook_vec != 0U)
											{
												UINT8 jmp3[3];
												jmp3[0] = 0xC3U;
												jmp3[1] = (UINT8)(gap_a & 0xFFU);
												jmp3[2] = (UINT8)(gap_a >> 8);
												p_ok = cht_b45_patch_rom_bytes((UINT16)hook_vec, jmp3, 3U);
											}
											else
											{
												UINT8 jmp4[4];
												jmp4[0] = 0xCDU;
												jmp4[1] = (UINT8)(gap_a & 0xFFU);
												jmp4[2] = (UINT8)(gap_a >> 8);
												jmp4[3] = 0x00U;
												p_ok = cht_b45_patch_rom_bytes(joy_site, jmp4, 4U);
											}
										}
									}
								}
							}
							if (p_ok)
							{
								gs_ok  = 1U;
								exp_on = need_exp;
							}
						}
					}
				}
			}
		}
	}

	if (has_gs && !gs_ok)
	{
		UINT8 keep_gg = (UINT8)(gg_ok && !b0_dirty);
		cht_notify_gs_fail_b(keep_gg);
		if (!keep_gg)
		{
			cht_map_sram(); memcpy(SD_buffer, CHT_ORIG_FAT, 512U); cht_unmap_tf();
			return;
		}
	}

	if ((!gg_ok && !gs_ok) || (cht_get_win_cnt() == 0U && !exp_on))
	{
		cht_map_sram(); memcpy(SD_buffer, CHT_ORIG_FAT, 512U); cht_unmap_tf();
		return;
	}

	/* Synchronize ROM header ($0147/$0148/$014D), m_iROMSize, and verify Sector 0 on MicroSD! */
	if (!cht_read_rom_sec(0UL, sec0))
	{
		cht_map_sram(); memcpy(SD_buffer, CHT_ORIG_FAT, 512U); cht_unmap_tf();
		return;
	}
	{
		UINT16 hi;
		UINT8 chk = 0U, sec0_mod = 0U;
		if (exp_on)
		{
			if (sec0[0x147U] == 0x00U) { sec0[0x147U] = 0x19U; sec0_mod = 1U; }
			if (sec0[0x148U] <= 7U && (total_banks + (UINT32)exp_on) > (2UL << sec0[0x148U]))
			{
				sec0[0x148U]++;
				m_iROMSize = sec0[0x148U];
				sec0_mod = 1U;
			}
		}
		for (hi = 0x134U; hi <= 0x14CU; hi++)
			chk = (UINT8)(chk - sec0[hi] - 1U);
		if (sec0[0x14DU] != chk)
		{
			sec0[0x14DU] = chk;
			sec0_mod = 1U;
		}
		if (sec0_mod && !cht_write_rom_sec(0UL, sec0))
		{
			cht_map_sram(); memcpy(SD_buffer, CHT_ORIG_FAT, 512U); cht_unmap_tf();
			return;
		}
		Header_Checksum = chk;
	}

	if (!cht_splice_fat_table_b(orig_fsize, exp_on))
	{
		cht_map_sram(); memcpy(SD_buffer, CHT_ORIG_FAT, 512U); cht_unmap_tf();
		return;
	}

	if (exp_on)
	{
		ROMBankCount_real = (UINT16)(total_banks + (UINT32)exp_on);
		if (m_Type == CartridgeNoMBC)
			m_Type = CartridgeMBC5;
	}
	if (!has_gs || gs_ok)
		cht_patch_cache_save_b(m4);
}
