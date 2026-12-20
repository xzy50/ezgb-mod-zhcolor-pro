/* ============================================================================
   cheat_cache.c  -  EZ-Flash Junior v9.1 Pro Cheat Cache, Full-ROM In-Place
                     Slot Finder, Safe MBC5 Bank-256 Guard, Anti-IPS Live FP
                     LUT Cache & Non-Silent GS Failure Toast (Bank 63)
   ========================================================================== */

#include <gb/gb.h>
#include <string.h>

#pragma bank 63

#include "ezgb_hw.h"
#include "main.h"
#include "ff.h"
#include "ezcfg.h"
#include "SD_operate.h"
#include "Bank_fun.h"
#include "s4_pages.h"
#include "zh_str.h"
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

typedef struct {
	UINT8  magic0;          /* 0xF9 */
	UINT8  magic1;          /* 0x91 */
	UINT8  csize;
	UINT8  orig_run_cnt;
	UINT32 orig_fsize;
	UINT32 orig_lba0;
	UINT32 orig_lba_last;
	UINT16 rom_sample_crc16;
	UINT16 total_banks;
	UINT8  inp_bank;
	UINT8  code_hi;
	UINT8  can_b256;
	UINT8  fp_mode;
	UINT16 fp_a1;
	UINT16 fp_a2;
	UINT16 lut_crc16;
} cht_fpcache_t;

static void cc_map_sram(void)
{
	HW_BANK = CHT_SRAM_BANK;
	hw_set_page(A000Address_SRAM);
}

static void cc_unmap_tf(void)
{
	HW_BANK = 0U;
	hw_set_page(A000Address_TF);
}

static cht_pcache_t *cc_pc_ptr(void)
{
	return (cht_pcache_t *)0xB850U;
}

static UINT16 cc_crc16_step(UINT16 crc, const UINT8 *p, UINT16 nbytes)
{
	UINT16 i;
	for (i = 0U; i < nbytes; i++)
	{
		UINT8 x = (UINT8)((crc >> 8) ^ p[i]);
		x ^= (UINT8)(x >> 4);
		crc = (UINT16)((crc << 8) ^ ((UINT16)x << 12) ^ ((UINT16)x << 5) ^ (UINT16)x);
	}
	return crc;
}

static UINT16 cc_calc_codes_crc16(void)
{
	UINT16 crc = 0x1D0FU, nbytes, i;
	const UINT8 *p = (const UINT8 *)CHT_CODES_PTR;

	cc_map_sram();
	nbytes = (UINT16)CHT_HDR_PTR->code_cnt * (UINT16)sizeof(cht_code_t);
	if (nbytes > (UINT16)(CHT_MAX_CODES * sizeof(cht_code_t)))
		nbytes = (UINT16)(CHT_MAX_CODES * sizeof(cht_code_t));
	for (i = 0U; i < nbytes; i++)
	{
		UINT8 x = (UINT8)((crc >> 8) ^ p[i]);
		x ^= (UINT8)(x >> 4);
		crc = (UINT16)((crc << 8) ^ ((UINT16)x << 12) ^ ((UINT16)x << 5) ^ (UINT16)x);
	}
	cc_unmap_tf();
	return crc;
}

static void cc_orig_fat_sig(UINT32 *out_fsize, UINT8 *out_rcnt, UINT32 *out_lba0, UINT32 *out_lba_last)
{
	UINT8 k = 0U;
	UINT32 rs, lb, l0 = 0UL, ll = 0UL;
	const UINT8 *base = (const UINT8 *)0xBC00U;
	cc_map_sram();
	memcpy(out_fsize, base + 0x1F0U, 4U);
	while (k < 61U)
	{
		memcpy(&rs, base + ((UINT16)k << 3), 4U);
		if (rs == 0xFFFFFFFFUL) break;
		memcpy(&lb, base + ((UINT16)k << 3) + 4U, 4U);
		ll = lb;
		if (k == 0U) l0 = lb;
		k++;
	}
	cc_unmap_tf();
	*out_rcnt     = k;
	*out_lba0     = l0;
	*out_lba_last = ll;
}

static UINT32 cc_orig_lba_of_sec(UINT32 rom_sec)
{
	UINT32 best_s = 0UL, best_lba = 0UL;
	UINT8 k;
	cc_map_sram();
	for (k = 0U; k < 61U; k++)
	{
		UINT32 rs = ((const UINT32 *)CHT_ORIG_FAT)[(UINT8)(k << 1)];
		UINT32 lb = ((const UINT32 *)CHT_ORIG_FAT)[(UINT8)((k << 1) + 1U)];
		if (rs == 0xFFFFFFFFUL) break;
		if (rs <= rom_sec) { best_s = rs; best_lba = lb; }
		else break;
	}
	cc_unmap_tf();
	return best_lba + (rom_sec - best_s);
}

/* 9-Sector Anti-IPS Sampled ROM CRC16:
   Hashes full Sector 0 (512 B) + 128 B of 8 evenly spaced ROM banks across [1..nb-1]
   using `s4_page_buf[0..511]` ONLY so callers' `code512` / `lut` buffers stay intact! */
static UINT8 cc_sampled_rom_crc16(UINT32 orig_fsize, UINT16 *out_crc)
{
	UINT8 *sbuf = &s4_page_buf[0];
	UINT32 nb = (orig_fsize + 0x3FFFUL) >> 14;
	UINT16 crc = 0x1D0FU;
	UINT8 i;

	if (nb < 2UL) nb = 2UL;
	if (Read_SD_sectors(cc_orig_lba_of_sec(0UL), 1U, sbuf) != 0U)
		return 0U;
	crc = cc_crc16_step(crc, sbuf, 512U);

	for (i = 0U; i < 8U; i++)
	{
		UINT32 b = 1UL + (((nb - 1UL) * (UINT32)i) / 8UL);
		if (b >= nb) b = nb - 1UL;
		if (Read_SD_sectors(cc_orig_lba_of_sec(b << 5), 1U, sbuf) != 0U)
			return 0U;
		crc = cc_crc16_step(crc, sbuf, 128U);
	}
	*out_crc = crc;
	return 1U;
}

static UINT32 cc_tmp_meta_lba_n(UINT8 idx)
{
	UINT8  csize = EZcardFs.csize ? EZcardFs.csize : 1U;
	UINT8  tot_wins = (csize == 1U) ? 4U : CHT_TOTAL_WINS;
	UINT16 full_win = (csize >= 32U) ? (UINT16)csize : 32U;
	UINT16 tsec, cl_idx;
	UINT8  in_cl;
	UINT32 base_lba;

	if ((full_win % csize) != 0U)
		full_win = (UINT16)(((full_win + csize - 1U) / csize) * csize);
	tsec   = (UINT16)(full_win * (UINT16)tot_wins + (UINT16)idx);
	cl_idx = (UINT16)(tsec / csize);
	in_cl  = (UINT8)(tsec % csize);
	cc_map_sram();
	base_lba = CHT_TMP_CLUST_LBAS[cl_idx];
	cc_unmap_tf();
	return base_lba ? (base_lba + (UINT32)in_cl) : 0UL;
}

void cht_patch_cache_inv_b(void) __banked
{
	cht_pcache_t *pc = cc_pc_ptr();
	cc_map_sram();
	pc->magic0 = 0U;
	pc->magic1 = 0U;
	cc_unmap_tf();
}

UINT8 cht_patch_cache_try_b(const UINT8 *m4) __banked
{
	char tpath[20];
	cht_pcache_t *pc = cc_pc_ptr();
	UINT32 ofsz, ol0, oll, tscl, tneed, pfsz, v32;
	UINT16 crc, orig_s0_crc = 0U, rb_out;
	UINT8  orcnt, csize = EZcardFs.csize ? EZcardFs.csize : 1U;
	UINT8  ocnt, mt_out, hc_out, rs_out, sram_hit = 0U, tmp_open = 0U;

	crc = cc_calc_codes_crc16();
	cc_orig_fat_sig(&ofsz, &orcnt, &ol0, &oll);
	if (ol0 == 0UL || !cc_sampled_rom_crc16(ofsz, &orig_s0_crc))
		return 0U;

	cc_map_sram();
	if (pc->magic0 == 0xC7U && pc->magic1 == 0x91U)
		sram_hit = 1U;
	cc_unmap_tf();

	if (!sram_hit)
	{
		UINT32 fsz;
		UINT16 meta_secs = (csize >= 4U) ? (UINT16)csize : 4U;
		UINT32 tail_off = (UINT32)meta_secs << 9;
		UINT16 got = 0U;
		UINT8 *rbuf = &s4_page_buf[0];

		strcpy(tpath, "/SAVER/_CHT_TMP.BIN");
		if (f_open_bank(&gfil, tpath, FA_READ) != FR_OK)
			return 0U;
		tmp_open = 1U;
		fsz = f_size(&gfil);
		if (fsz <= tail_off || f_lseek_bank(&gfil, fsz - tail_off) != FR_OK)
		{
			f_close_bank(&gfil);
			return 0U;
		}
		memset(rbuf, 0, 512U);
		if (f_read_bank(&gfil, rbuf, (UINT16)sizeof(cht_pcache_t), &got) != FR_OK ||
		    got != (UINT16)sizeof(cht_pcache_t))
		{
			f_close_bank(&gfil);
			return 0U;
		}
		cc_map_sram();
		memcpy(pc, rbuf, sizeof(cht_pcache_t));
		cc_unmap_tf();
	}

	cc_map_sram();
	if (pc->magic0 != 0xC7U || pc->magic1 != 0x91U ||
	    pc->csize != csize ||
	    memcmp(pc->en_mask, m4, CHT_MASK_BYTES) != 0 ||
	    pc->codes_crc16 != crc ||
	    pc->orig_sec0_crc16 != orig_s0_crc ||
	    pc->orig_fsize != ofsz ||
	    pc->orig_run_cnt != orcnt ||
	    pc->orig_lba0 != ol0 ||
	    pc->orig_lba_last != oll ||
	    pc->out_cnt == 0U || pc->out_cnt > CHT_PCACHE_MAX_RUNS)
	{
		cc_unmap_tf();
		if (tmp_open) f_close_bank(&gfil);
		return 0U;
	}
	tscl   = pc->tmp_sclust;
	tneed  = pc->tmp_need_bytes;
	ocnt   = pc->out_cnt;
	pfsz   = pc->patched_fsize;
	mt_out = pc->m_type_out;
	hc_out = pc->hdr_chk_out;
	rs_out = pc->rom_size_out;
	rb_out = pc->rom_banks_out;
	cc_unmap_tf();

	if (!tmp_open)
	{
		strcpy(tpath, "/SAVER/_CHT_TMP.BIN");
		if (f_open_bank(&gfil, tpath, FA_READ) != FR_OK)
			return 0U;
	}
	if (gfil.sclust != tscl || f_size(&gfil) < tneed)
	{
		f_close_bank(&gfil);
		return 0U;
	}
	f_close_bank(&gfil);

	{
		UINT32 lba0;
		cc_map_sram();
		lba0 = pc->out_runs[1];
		cc_unmap_tf();
		if (Read_SD_sectors(lba0, 1U, &s4_page_buf[0]) != 0U ||
		    s4_page_buf[0x104U] != 0xCEU ||
		    s4_page_buf[0x14DU] != hc_out)
		{
			return 0U;
		}
	}

	memset(SD_buffer, 0, 512U);
	cc_map_sram();
	memcpy(SD_buffer, pc->out_runs, (UINT16)ocnt << 3);
	cc_unmap_tf();
	v32 = 0xFFFFFFFFUL;
	memcpy(SD_buffer + ((UINT16)ocnt << 3), &v32, 4U);
	memcpy(SD_buffer + 0x1F0U, &pfsz, 4U);
	v32 = 1UL;
	memcpy(SD_buffer + 0x1F4U, &v32, 4U);
	v32 = (UINT32)((fw_bad_load && (csize > 32U)) ? 32U : csize);
	memcpy(SD_buffer + 0x1F8U, &v32, 4U);

	m_Type            = (enum CartridgeTypes)mt_out;
	Header_Checksum   = hc_out;
	m_iROMSize        = rs_out;
	ROMBankCount_real = rb_out;
	return 1U;
}

void cht_patch_cache_save_b(const UINT8 *m4) __banked
{
	cht_pcache_t *pc = cc_pc_ptr();
	UINT32 ofsz, ol0, oll, tscl, tneed, rs, pfsz, meta_lba;
	UINT16 crc, orig_s0_crc = 0U;
	UINT8  orcnt, ocnt = 0U;
	UINT8  csize = EZcardFs.csize ? EZcardFs.csize : 1U;

	while (ocnt < 61U)
	{
		memcpy(&rs, SD_buffer + ((UINT16)ocnt << 3), 4U);
		if (rs == 0xFFFFFFFFUL) break;
		ocnt++;
	}
	if (ocnt == 0U || ocnt > CHT_PCACHE_MAX_RUNS)
		return;

	cc_map_sram();
	if (CHT_TMP_META_PTR->magic0 != 0x54U || CHT_TMP_META_PTR->magic1 != 0x73U)
	{
		cc_unmap_tf();
		return;
	}
	tscl     = CHT_TMP_META_PTR->sclust;
	tneed    = CHT_TMP_META_PTR->need_bytes;
	meta_lba = CHT_TMP_META_PTR->meta_lba;
	cc_unmap_tf();

	crc = cc_calc_codes_crc16();
	cc_orig_fat_sig(&ofsz, &orcnt, &ol0, &oll);
	if (ol0 == 0UL || !cc_sampled_rom_crc16(ofsz, &orig_s0_crc))
		return;
	memcpy(&pfsz, SD_buffer + 0x1F0U, 4U);

	cc_map_sram();
	pc->magic0          = 0xC7U;
	pc->magic1          = 0x91U;
	memcpy(pc->en_mask, m4, CHT_MASK_BYTES);
	pc->csize           = csize;
	pc->m_type_out      = (UINT8)m_Type;
	pc->hdr_chk_out     = Header_Checksum;
	pc->orig_run_cnt    = orcnt;
	pc->out_cnt         = ocnt;
	pc->rom_size_out    = m_iROMSize;
	pc->rom_banks_out   = ROMBankCount_real;
	pc->codes_crc16     = crc;
	pc->orig_sec0_crc16 = orig_s0_crc;
	pc->orig_fsize      = ofsz;
	pc->orig_lba0       = ol0;
	pc->orig_lba_last   = oll;
	pc->tmp_sclust      = tscl;
	pc->tmp_need_bytes  = tneed;
	pc->patched_fsize   = pfsz;
	memcpy(pc->out_runs, SD_buffer, (UINT16)ocnt << 3);
	if (meta_lba != 0UL)
	{
		memset(&s4_page_buf[0], 0, 512U);
		memcpy(&s4_page_buf[0], pc, sizeof(cht_pcache_t));
	}
	cc_unmap_tf();

	if (meta_lba != 0UL)
		Write_SD_sector_fast(meta_lba, &s4_page_buf[0]);
}

/* Persistent Cross-Toggle Live Bank Fingerprint & In-Place Slot Cache:
   Stored in `_CHT_TMP.BIN` tail metadata sectors `+1..+3` (`s4_page_buf[0..511]` scratch only!). */
UINT8 cht_fpcache_try_b(UINT16 total_banks, UINT8 *out_inp_bank, UINT8 *out_code_hi, UINT8 *out_b256,
                        UINT8 *out_fpm, UINT16 *out_a1, UINT16 *out_a2, UINT8 *lut1_512, UINT8 *lut2_512) __banked
{
	UINT8 *sbuf = &s4_page_buf[0];
	cht_fpcache_t fc;
	UINT32 ofsz, ol0, oll, lba1, lba2, lba3;
	UINT16 scrc = 0U, lcrc = 0x1D0FU;
	UINT8  orcnt, csize = EZcardFs.csize ? EZcardFs.csize : 1U;

	lba1 = cc_tmp_meta_lba_n(1U);
	lba2 = cc_tmp_meta_lba_n(2U);
	lba3 = cc_tmp_meta_lba_n(3U);
	if (!lba1 || !lba2 || !lba3)
		return 0U;

	if (Read_SD_sectors(lba1, 1U, sbuf) != 0U)
		return 0U;
	memcpy(&fc, sbuf, sizeof(cht_fpcache_t));
	if (fc.magic0 != 0xF9U || fc.magic1 != 0x91U || fc.csize != csize || fc.total_banks != total_banks)
		return 0U;

	cc_orig_fat_sig(&ofsz, &orcnt, &ol0, &oll);
	if (fc.orig_fsize != ofsz || fc.orig_run_cnt != orcnt || fc.orig_lba0 != ol0 || fc.orig_lba_last != oll)
		return 0U;
	if (!cc_sampled_rom_crc16(ofsz, &scrc) || fc.rom_sample_crc16 != scrc)
		return 0U;

	if (fc.fp_mode >= 1U && lut1_512 != (UINT8 *)0)
	{
		if (Read_SD_sectors(lba2, 1U, lut1_512) != 0U)
			return 0U;
		lcrc = cc_crc16_step(lcrc, lut1_512, 512U);
		if (fc.fp_mode == 3U)
		{
			if (!lut2_512 || Read_SD_sectors(lba3, 1U, lut2_512) != 0U)
				return 0U;
			lcrc = cc_crc16_step(lcrc, lut2_512, 512U);
		}
		if (lcrc != fc.lut_crc16)
			return 0U;
	}

	if (out_inp_bank) *out_inp_bank = fc.inp_bank;
	if (out_code_hi)  *out_code_hi  = fc.code_hi;
	if (out_b256)     *out_b256     = fc.can_b256;
	if (out_fpm)      *out_fpm      = fc.fp_mode;
	if (out_a1)       *out_a1       = fc.fp_a1;
	if (out_a2)       *out_a2       = fc.fp_a2;
	return 1U;
}

void cht_fpcache_save_b(UINT16 total_banks, UINT8 inp_bank, UINT8 code_hi, UINT8 b256,
                        UINT8 fpm, UINT16 a1, UINT16 a2, const UINT8 *lut1_512, const UINT8 *lut2_512) __banked
{
	UINT8 *sbuf = &s4_page_buf[0];
	cht_fpcache_t fc;
	UINT32 ofsz, ol0, oll, lba1, lba2, lba3;
	UINT16 scrc = 0U, lcrc = 0x1D0FU;
	UINT8  orcnt, csize = EZcardFs.csize ? EZcardFs.csize : 1U;

	lba1 = cc_tmp_meta_lba_n(1U);
	lba2 = cc_tmp_meta_lba_n(2U);
	lba3 = cc_tmp_meta_lba_n(3U);
	if (!lba1 || !lba2 || !lba3)
		return;

	cc_orig_fat_sig(&ofsz, &orcnt, &ol0, &oll);
	if (!cc_sampled_rom_crc16(ofsz, &scrc))
		return;

	if (fpm >= 1U)
	{
		if (!lut1_512 || Write_SD_sector_fast(lba2, lut1_512) != 0U)
			return;
		lcrc = cc_crc16_step(lcrc, lut1_512, 512U);
		if (fpm == 3U)
		{
			if (!lut2_512 || Write_SD_sector_fast(lba3, lut2_512) != 0U)
				return;
			lcrc = cc_crc16_step(lcrc, lut2_512, 512U);
		}
	}

	memset(&fc, 0, sizeof(cht_fpcache_t));
	fc.magic0           = 0xF9U;
	fc.magic1           = 0x91U;
	fc.csize            = csize;
	fc.orig_run_cnt     = orcnt;
	fc.orig_fsize       = ofsz;
	fc.orig_lba0        = ol0;
	fc.orig_lba_last    = oll;
	fc.rom_sample_crc16 = scrc;
	fc.total_banks      = total_banks;
	fc.inp_bank         = inp_bank;
	fc.code_hi          = code_hi;
	fc.can_b256         = b256;
	fc.fp_mode          = fpm;
	fc.fp_a1            = a1;
	fc.fp_a2            = a2;
	fc.lut_crc16        = lcrc;

	memset(sbuf, 0, 512U);
	memcpy(sbuf, &fc, sizeof(cht_fpcache_t));
	Write_SD_sector_fast(lba1, sbuf);
}

static UINT8 cc_sec_all_ff(UINT32 rom_sec, UINT8 *buf512)
{
	UINT16 i;
	if (!cht_b45_read_rom_sec(rom_sec, buf512)) return 0U;
	if (buf512[0] != 0xFFU || buf512[256] != 0xFFU || buf512[511] != 0xFFU) return 0U;
	for (i = 0U; i < 512U; i++)
	{
		if (buf512[i] != 0xFFU) return 0U;
	}
	return 1U;
}

/* Full-ROM In-Place 1.5KB `0xFF` Slot Scanner across ALL Banks `(total_banks-1)..1`!
   Checks tail sector `bsec + 31` first (1 read per non-empty bank) before checking `30` & `29`! */
UINT8 cht_find_inplace_t2_slot_b(UINT16 total_banks, UINT8 *out_bank, UINT8 *out_code_hi) __banked
{
	UINT8 *sbuf = &s4_page_buf[0];
	UINT16 b_top = (total_banks > 256U) ? 255U : (UINT16)(total_banks - 1U);
	UINT16 b;

	for (b = b_top; b >= 1U; b--)
	{
		UINT32 bsec = (UINT32)b << 5;
		if (cc_sec_all_ff(bsec + 31UL, sbuf) &&
		    cc_sec_all_ff(bsec + 30UL, sbuf) &&
		    cc_sec_all_ff(bsec + 29UL, sbuf))
		{
			if (cht_b45_read_rom_sec(bsec + 28UL, sbuf))
			{
				UINT8 k, tail_ok = 1U;
				for (k = 0U; k < 8U; k++)
				{
					if (sbuf[504U + k] != 0xFFU) { tail_ok = 0U; break; }
				}
				if (tail_ok)
				{
					*out_bank    = (UINT8)b;
					*out_code_hi = 0x7AU;
					return 1U;
				}
			}
		}
		if (b >= (UINT16)(b_top > 16U ? (b_top - 15U) : 1U))
		{
			if (cc_sec_all_ff(bsec + 0UL, sbuf) &&
			    cc_sec_all_ff(bsec + 1UL, sbuf) &&
			    cc_sec_all_ff(bsec + 2UL, sbuf))
			{
				*out_bank    = (UINT8)b;
				*out_code_hi = 0x40U;
				return 1U;
			}
		}
		if (b == 1U) break;
	}
	return 0U;
}

/* Verify Bank 0 ($0000..$3FFF) contains ZERO writes to MBC5 9th-bit register ($3000..$3FFF),
   ensuring raising `HW_ROM_BANKS_HI = 1` for Bank 256 never alters game bank mirroring! */
UINT8 cht_mbc5_can_bank256_b(void) __banked
{
	UINT8 *sbuf = &s4_page_buf[0];
	UINT8 s;
	UINT16 i;

	for (s = 0U; s < 32U; s++)
	{
		UINT16 i0 = (s == 0U) ? 0x0150U : 0U;
		if (!cht_b45_read_rom_sec((UINT32)s, sbuf))
			return 0U;
		for (i = i0; i < 510U; i++)
		{
			/* LD ($3000..$3FFF), A = EA xx 30..3F */
			if (sbuf[i] == 0xEAU && sbuf[i + 2U] >= 0x30U && sbuf[i + 2U] <= 0x3FU)
				return 0U;
		}
	}
	return 1U;
}

/* Verify an empty 0xFF RST vector `$08..$30` (never `$38` bus-fault!) has zero `RST vec` opcodes in Bank 0 */
UINT8 cht_rst_safe_in_bank0_b(UINT8 rst_addr) __banked
{
	UINT8 *sbuf = &s4_page_buf[0];
	UINT8 rst_op = (UINT8)(0xC7U | (rst_addr & 0x38U));
	UINT8 s;
	UINT16 i;

	if (rst_addr < 0x08U || rst_addr >= 0x38U || (rst_addr & 7U) != 0U)
		return 0U;
	for (s = 0U; s < 32U; s++)
	{
		UINT16 i0 = (s == 0U) ? 0x0150U : 0U;
		if (!cht_b45_read_rom_sec((UINT32)s, sbuf))
			return 0U;
		for (i = i0; i < 512U; i++)
		{
			if (sbuf[i] == rst_op)
				return 0U;
		}
	}
	return 1U;
}

void cht_notify_gs_fail_b(UINT8 gg_ok) __banked
{
	UINT8 l1[24], l2[24], f;
	if ((LCDC_REG & 0x80U) == 0U)
		return;
	strcpy((char *)l1, ZHS_CHT_GS_FAIL1);
	strcpy((char *)l2, gg_ok ? ZHS_CHT_GS_FAIL2_GG : ZHS_CHT_GS_FAIL2_NO);
	s4_card_toast(l1, l2);
	for (f = 0U; f < 55U; f++)
	{
		wait_vbl_done();
		if (f >= 8U && (joypad() & (J_A | J_B | J_START)))
			break;
	}
}

static UINT32 cc_tmp_lba_sec(UINT16 tmp_sec)
{
	UINT8 csize = EZcardFs.csize ? EZcardFs.csize : 1U;
	UINT16 cl_idx = (UINT16)(tmp_sec / csize);
	UINT8  in_cl  = (UINT8)(tmp_sec % csize);
	UINT32 base_lba;
	cc_map_sram();
	base_lba = CHT_TMP_CLUST_LBAS[cl_idx];
	cc_unmap_tf();
	return base_lba + (UINT32)in_cl;
}

static UINT8 cc_emit_fat_run(UINT32 *out_fat, UINT8 *p_cnt, UINT32 rom_sec, UINT32 lba)
{
	UINT8 c = *p_cnt;
	if (c > 0U)
	{
		UINT32 prev_rs  = out_fat[(UINT8)((c - 1U) << 1)];
		UINT32 prev_lba = out_fat[(UINT8)(((c - 1U) << 1) + 1U)];
		if (lba == prev_lba + (rom_sec - prev_rs))
			return 1U;
	}
	if (c >= 60U) return 0U;
	out_fat[(UINT8)(c << 1)]       = rom_sec;
	out_fat[(UINT8)((c << 1) + 1)] = lba;
	*p_cnt = (UINT8)(c + 1U);
	return 1U;
}

/* Emit 100% csize-cluster-aligned FAT_table into SD_buffer (plus power-of-2 upper bank mirrors!) */
UINT8 cht_splice_fat_table_b(UINT32 orig_fsize, UINT8 exp_bank_on) __banked
{
	static UINT32 w_base[CHT_MAX_WINS];
	static UINT8  w_slot[CHT_MAX_WINS];
	UINT32 *out_fat = (UINT32 *)SD_buffer;
	UINT16 win_secs;
	UINT8  exp_slot0;
	UINT8  csize = EZcardFs.csize ? EZcardFs.csize : 1U;
	UINT32 total_orig_secs = (orig_fsize + 511UL) >> 9;
	UINT32 aligned_orig_secs = ((total_orig_secs + (UINT32)csize - 1UL) / (UINT32)csize) * (UINT32)csize;
	UINT32 cur_sec = 0UL;
	UINT8  i, j, wcnt, w_idx = 0U, out_cnt = 0U, orig_cnt = 0U;

	cc_map_sram();
	win_secs  = *CHT_WIN_SECS_PTR;
	exp_slot0 = *CHT_EXP_SLOT0_PTR;
	wcnt      = *CHT_WIN_CNT_PTR;
	for (i = 0U; i < wcnt; i++)
	{
		w_base[i] = CHT_WIN_BASE_SEC[i];
		w_slot[i] = i;
	}
	while (orig_cnt < 61U && ((const UINT32 *)CHT_ORIG_FAT)[(UINT8)(orig_cnt << 1)] != 0xFFFFFFFFUL)
		orig_cnt++;
	cc_unmap_tf();

	for (i = 1U; i < wcnt; i++)
	{
		UINT32 kb = w_base[i];
		UINT8  ks = w_slot[i];
		j = i;
		while (j > 0U && w_base[(UINT8)(j - 1U)] > kb)
		{
			w_base[j] = w_base[(UINT8)(j - 1U)];
			w_slot[j] = w_slot[(UINT8)(j - 1U)];
			j--;
		}
		w_base[j] = kb; w_slot[j] = ks;
	}

	while (cur_sec < aligned_orig_secs)
	{
		if (w_idx < wcnt && cur_sec == w_base[w_idx])
		{
			UINT16 t0 = (UINT16)((UINT16)w_slot[w_idx] * win_secs);
			UINT16 off;
			for (off = 0U; off < win_secs && (cur_sec + (UINT32)off) < aligned_orig_secs; off = (UINT16)(off + csize))
			{
				if (!cc_emit_fat_run(out_fat, &out_cnt, cur_sec + (UINT32)off, cc_tmp_lba_sec((UINT16)(t0 + off))))
					return 0U;
			}
			cur_sec += (UINT32)win_secs;
			w_idx++;
		}
		else
		{
			UINT32 r_start = 0UL, r_end = aligned_orig_secs, r_lba = 0UL, next_w;
			cc_map_sram();
			for (j = 0U; j < orig_cnt; j++)
			{
				UINT32 rs = ((const UINT32 *)CHT_ORIG_FAT)[(UINT8)(j << 1)];
				UINT32 rl = ((const UINT32 *)CHT_ORIG_FAT)[(UINT8)((j << 1) + 1U)];
				if (rs <= cur_sec)
				{
					r_start = rs;
					r_lba   = rl;
					r_end   = ((UINT8)(j + 1U) < orig_cnt)
					        ? ((const UINT32 *)CHT_ORIG_FAT)[(UINT8)((j + 1U) << 1)]
					        : aligned_orig_secs;
				}
				else break;
			}
			cc_unmap_tf();

			next_w = (w_idx < wcnt) ? w_base[w_idx] : aligned_orig_secs;
			if (next_w < r_end) r_end = next_w;
			if (r_end <= cur_sec) r_end = cur_sec + (UINT32)csize;

			if (!cc_emit_fat_run(out_fat, &out_cnt, cur_sec, r_lba + (cur_sec - r_start)))
				return 0U;
			cur_sec = r_end;
		}
	}

	if (exp_bank_on)
	{
		UINT8 rep;
		UINT8 win_reps = (exp_bank_on == 2U && win_secs >= 64U) ? 1U : exp_bank_on;
		UINT32 end_sec = aligned_orig_secs;
		UINT32 orig_banks = total_orig_secs >> 5;
		UINT32 pow2_banks = 2UL;
		UINT32 target_banks;
		if (orig_banks < 2UL) orig_banks = 2UL;
		target_banks = orig_banks + (UINT32)exp_bank_on;
		while (pow2_banks < target_banks) pow2_banks <<= 1;

		if (!(total_orig_secs <= 64UL && win_secs >= 128U))
		{
			for (rep = 0U; rep < win_reps; rep++)
			{
				UINT16 t0 = (UINT16)((UINT16)(exp_slot0 + rep) * win_secs);
				UINT16 span = (rep + 1U == win_reps && win_secs > 32U) ? win_secs : 32U;
				UINT16 off;
				for (off = 0U; off < span; off = (UINT16)(off + csize))
				{
					if (!cc_emit_fat_run(out_fat, &out_cnt, end_sec + (UINT32)off, cc_tmp_lba_sec((UINT16)(t0 + off))))
						return 0U;
				}
				end_sec += (UINT32)span;
			}
		}

		{
			UINT32 pow2_secs = (orig_banks >= 256UL) ? end_sec : (pow2_banks << 5);
			while (end_sec < pow2_secs && out_cnt < 58U)
			{
				UINT32 b_idx = (end_sec >> 5) % orig_banks;
				UINT32 src_sec;
				if (b_idx == 0UL && orig_banks > 1UL) b_idx = 1UL;
				src_sec = (b_idx << 5) + ((csize < 32U) ? (end_sec & 31UL) : 0UL);
				src_sec = (src_sec / (UINT32)csize) * (UINT32)csize;
				if (!cc_emit_fat_run(out_fat, &out_cnt, end_sec, cc_orig_lba_of_sec(src_sec)))
					break;
				end_sec += (UINT32)csize;
			}
			orig_fsize = end_sec << 9;
		}
	}

	out_fat[(UINT8)(out_cnt << 1)]       = 0xFFFFFFFFUL;
	out_fat[(UINT8)((out_cnt << 1) + 1)] = 0x00000000UL;
	out_fat[0x1F0U / 4U] = orig_fsize;
	out_fat[0x1F4U / 4U] = 1UL;
	out_fat[0x1F8U / 4U] = (UINT32)((fw_bad_load && (csize > 32U)) ? 32U : csize);
	return 1U;
}
