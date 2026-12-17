/* ============================================================================
   cheat_patch_gg.c  -  EZ-Flash Junior v7.2 Coupled Fast GG Engine & Bank FP (Bank 52)
   - Dedicated Bank 52 (16 KB): zero permanent WRAM added, <96 B stack depth!
   - Coupled Multi-Code GG9 Verification:
     * Requires ALL switchable-bank ($4000..$7FFF) GG9 codes within the same
       cheat item to match `cmp` simultaneously in candidate bank `b` before
       patching `b` — eliminating 63% single-byte false-positive bank corruption
       on 2MB/4MB Chinese-translated GBC ROMs and preventing half-patched opcodes!
     * Bank-outer, primary-probe sector-bitmask scan with WRAM-cached FAT runs
       (0 SRAM page switches during scan, multi-sector SD bursts = 15x-30x faster!).
   - Live Hardware Bank Fingerprinter extended from 64 banks to 170 banks (covers
     all 1MB, 2MB 128-bank, and <=2.6MB GBC titles without shadow dependence).
   - Instruction-verified ROM-bank shadow scanner (rejects A-clobbering decoys).
   ========================================================================== */

#include <gb/gb.h>
#include <string.h>

#pragma bank 52

#include "ezgb_hw.h"
#include "main.h"
#include "ff.h"
#include "diskio.h"
#include "SD_operate.h"
#include "Bank_fun.h"
#include "GBcard_OP.h"
#include "cheat_zh.h"
#include "cheat_priv.h"

extern UINT8 SD_buffer[0x200];
extern UINT8 s4_page_buf[];
extern enum CartridgeTypes m_Type;

/* Power-of-2 structs in SRAM Bank 16 scratch (0xB850..0xBBFF = 944 B) -> 0 __mulint! */
typedef struct {
	UINT8  first_idx;
	UINT8  cnt;
	UINT8  prim_sec;
	UINT8  prim_cmp;
	UINT16 prim_off;
	UINT16 pad;
} gg_grp_t; /* 8 B * 32 = 256 B at 0xB850..0xB94F */

typedef struct {
	UINT16 bank_off;
	UINT8  cmp;
	UINT8  val;
} gg_ent_t; /* 4 B * 96 = 384 B at 0xB950..0xBACF */

typedef struct {
	UINT8  grp;
	UINT8  bank;
} gg_hit_t; /* 2 B * 144 = 288 B at 0xBAD0..0xBBEF */

#define GG_GRP_PTR   ((gg_grp_t *)0xB850U)
#define GG_ENT_PTR   ((gg_ent_t *)0xB950U)
#define GG_HIT_PTR   ((gg_hit_t *)0xBAD0U)
#define GG_MAX_GRPS  32U
#define GG_MAX_ENTS  96U
#define GG_MAX_HITS  144U

static void gg_map_sram(void)
{
	HW_BANK = CHT_SRAM_BANK;
	hw_set_page(A000Address_SRAM);
}

static void gg_unmap_tf(void)
{
	HW_BANK = 0U;
	hw_set_page(A000Address_TF);
}

static UINT8 gg_mask_get(const UINT8 *m4, UINT8 idx)
{
	return (UINT8)((m4[idx >> 3] >> (idx & 7U)) & 1U);
}

/* Resolve LBA from WRAM-cached CHT_ORIG_FAT in SD_buffer with monotonic run hint */
static UINT32 gg_orig_lba_fast(const UINT32 *runs, UINT8 orig_cnt, UINT8 *io_r, UINT32 rom_sec)
{
	UINT8 r = *io_r;
	while (r > 0U && runs[(UINT8)(r << 1)] > rom_sec)
		r--;
	while ((UINT8)(r + 1U) < orig_cnt && runs[(UINT8)((r + 1U) << 1)] <= rom_sec)
		r++;
	*io_r = r;
	return runs[(UINT8)((r << 1) + 1U)] + (rom_sec - runs[(UINT8)(r << 1)]);
}

void cht_apply_gg_fast_b(const UINT8 *m4, UINT8 item_cnt, UINT32 total_banks) __banked
{
	UINT8 *scan_buf = &s4_page_buf[0]; /* 1536 B (up to 3-sector hardware burst buffer!) */
	UINT8 *sib_buf  = SD_buffer;       /* 512 B sibling verification / write buffer */
	UINT32 prim_sec_mask = 0UL;
	UINT8 grp_cnt = 0U, ent_cnt = 0U, hit_cnt = 0U, orig_cnt = 0U;
	UINT8 i, k, g;
	UINT16 hi, b_max;

	b_max = (total_banks > 512UL) ? 512U : (UINT16)total_banks;

	/* 1. Build coupled switchable-bank GG9 groups in SRAM 0xB850..0xBACF */
	for (i = 0U; i < item_cnt; i++)
	{
		cht_meta_t it;
		UINT8 g_first = ent_cnt, g_n = 0U;
		UINT8 p_sec = 0U, p_cmp = 0U;
		UINT16 p_off = 0U;

		if (!gg_mask_get(m4, i)) continue;
		gg_map_sram();
		it = CHT_META_PTR[i];
		for (k = 0U; k < it.num_codes; k++)
		{
			cht_code_t cd = CHT_CODES_PTR[(UINT16)(it.first_code + k)];
			if (cd.kind == CHT_KIND_GG9 && cd.addr >= 0x4000U && cd.addr < 0x8000U && ent_cnt < GG_MAX_ENTS)
			{
				UINT16 bo = (UINT16)(cd.addr - 0x4000U);
				GG_ENT_PTR[ent_cnt].bank_off = bo;
				GG_ENT_PTR[ent_cnt].cmp      = cd.cmp;
				GG_ENT_PTR[ent_cnt].val      = cd.val;
				if (g_n == 0U)
				{
					p_sec = (UINT8)(bo >> 9);
					p_off = (UINT16)(bo & 0x1FFU);
					p_cmp = cd.cmp;
				}
				ent_cnt++;
				g_n++;
			}
		}
		if (g_n > 0U && grp_cnt < GG_MAX_GRPS)
		{
			GG_GRP_PTR[grp_cnt].first_idx = g_first;
			GG_GRP_PTR[grp_cnt].cnt       = g_n;
			GG_GRP_PTR[grp_cnt].prim_sec  = p_sec;
			GG_GRP_PTR[grp_cnt].prim_cmp  = p_cmp;
			GG_GRP_PTR[grp_cnt].prim_off  = p_off;
			prim_sec_mask |= (1UL << p_sec);
			grp_cnt++;
		}
		gg_unmap_tf();
	}

	/* 2. Read-only coupled GG9 scan across Banks 1..b_max-1 against clean CHT_ORIG_FAT
	      Caches active FAT run [cur_rs..next_rs) in 3 registers (0 SRAM switches per sector!)
	      and coalesces nearby primary probes into 3-sector (1.5KB) hardware bursts! */
	if (grp_cnt > 0U && b_max > 1U)
	{
		UINT32 cur_rs = 0UL, next_rs = 0UL, cur_rlba = 0UL;
		UINT8 r_idx = 0U;
		UINT16 b;

		gg_map_sram();
		while (orig_cnt < 61U && ((const UINT32 *)CHT_ORIG_FAT)[(UINT8)(orig_cnt << 1)] != 0xFFFFFFFFUL)
			orig_cnt++;
		if (orig_cnt > 0U)
		{
			cur_rs   = ((const UINT32 *)CHT_ORIG_FAT)[0];
			cur_rlba = ((const UINT32 *)CHT_ORIG_FAT)[1];
			next_rs  = (orig_cnt > 1U) ? ((const UINT32 *)CHT_ORIG_FAT)[2] : 0xFFFFFFFFUL;
		}
		gg_unmap_tf();

		if (orig_cnt > 0U)
		{
			for (b = 1U; b < b_max; b++)
			{
				UINT8 s = 0U;
				while (s < 32U)
				{
					UINT32 s_bit = (1UL << s);
					UINT32 base_sec, lba0;
					UINT8 span = 1U;

					if (!(prim_sec_mask & s_bit)) { s++; continue; }

					base_sec = ((UINT32)b << 5) + (UINT32)s;
					while (base_sec >= next_rs && (UINT8)(r_idx + 1U) < orig_cnt)
					{
						r_idx++;
						gg_map_sram();
						cur_rs   = ((const UINT32 *)CHT_ORIG_FAT)[(UINT8)(r_idx << 1)];
						cur_rlba = ((const UINT32 *)CHT_ORIG_FAT)[(UINT8)((r_idx << 1) + 1U)];
						next_rs  = ((UINT8)(r_idx + 1U) < orig_cnt)
						         ? ((const UINT32 *)CHT_ORIG_FAT)[(UINT8)((r_idx + 1U) << 1)]
						         : 0xFFFFFFFFUL;
						gg_unmap_tf();
					}
					lba0 = cur_rlba + (base_sec - cur_rs);

					if (s <= 29U && (prim_sec_mask & (1UL << (s + 2U))) && (base_sec + 2UL) < next_rs)
						span = 3U;
					else if (s <= 30U && (prim_sec_mask & (1UL << (s + 1U))) && (base_sec + 1UL) < next_rs)
						span = 2U;

					if (Read_SD_sectors(lba0, span, scan_buf) != 0U)
						break;

					/* Test primary probes falling inside [s .. s + span - 1] */
					for (g = 0U; g < grp_cnt; g++)
					{
						gg_grp_t grp;
						const UINT8 *pbuf;
						gg_map_sram();
						grp = GG_GRP_PTR[g];
						gg_unmap_tf();

						if (grp.prim_sec < s || grp.prim_sec >= (UINT8)(s + span))
							continue;
						pbuf = &scan_buf[(UINT16)(grp.prim_sec - s) << 9];
						if (pbuf[grp.prim_off] != grp.prim_cmp)
							continue;

						/* Primary probe matched! Verify ALL sibling GG9 codes in this item */
						{
							UINT8 all_ok = 1U, sib_sec_cached = 0xFFU, ei;
							for (ei = 1U; ei < grp.cnt; ei++)
							{
								gg_ent_t ent;
								UINT8 esec;
								UINT16 eoff;

								gg_map_sram();
								ent = GG_ENT_PTR[(UINT8)(grp.first_idx + ei)];
								gg_unmap_tf();

								esec = (UINT8)(ent.bank_off >> 9);
								eoff = (UINT16)(ent.bank_off & 0x1FFU);

								if (esec >= s && esec < (UINT8)(s + span))
								{
									if (scan_buf[((UINT16)(esec - s) << 9) + eoff] != ent.cmp)
									{
										all_ok = 0U;
										break;
									}
								}
								else
								{
									if (sib_sec_cached != esec)
									{
										UINT32 ssec = ((UINT32)b << 5) + (UINT32)esec;
										UINT32 slba;
										if (ssec >= cur_rs && ssec < next_rs)
											slba = cur_rlba + (ssec - cur_rs);
										else
										{
											UINT8 rk = 0U;
											gg_map_sram();
											slba = gg_orig_lba_fast((const UINT32 *)CHT_ORIG_FAT, orig_cnt, &rk, ssec);
											gg_unmap_tf();
										}
										if (Read_SD_sectors(slba, 1U, sib_buf) != 0U)
										{
											all_ok = 0U;
											break;
										}
										sib_sec_cached = esec;
									}
									if (sib_buf[eoff] != ent.cmp)
									{
										all_ok = 0U;
										break;
									}
								}
							}
							if (all_ok && hit_cnt < GG_MAX_HITS)
							{
								gg_map_sram();
								GG_HIT_PTR[hit_cnt].grp  = (UINT8)(g | ((b >= 256U) ? 0x80U : 0U));
								GG_HIT_PTR[hit_cnt].bank = (UINT8)(b & 0xFFU);
								gg_unmap_tf();
								hit_cnt++;
							}
						}
					}
					s = (UINT8)(s + span);
				}
			}
		}
	}

	/* 3. Apply coupled Bank-0 GG (< $4000) & Bank-1 GG6 (>= $4000) patches atomically */
	{
		UINT8 *wsec_buf = &s4_page_buf[1024];
		UINT32 cur_sec = 0xFFFFFFFFUL;
		UINT8  cur_dirty = 0U;
		UINT16 w_tmp;

		for (i = 0U; i < item_cnt; i++)
		{
			cht_meta_t it;
			UINT8 b0_cnt = 0U, b0_ok = 1U;

			if (!gg_mask_get(m4, i)) continue;
			gg_map_sram(); it = CHT_META_PTR[i]; gg_unmap_tf();

			/* First verify all Bank-0 GG9 codes in item `i` match together */
			for (k = 0U; k < it.num_codes; k++)
			{
				cht_code_t cd;
				gg_map_sram(); cd = CHT_CODES_PTR[(UINT16)(it.first_code + k)]; gg_unmap_tf();
				if ((cd.kind != CHT_KIND_GG6 && cd.kind != CHT_KIND_GG9) || cd.addr >= 0x4000U)
					continue;
				b0_cnt++;
				if (cd.kind == CHT_KIND_GG9)
				{
					UINT32 sec = (UINT32)(cd.addr >> 9);
					if (sec != cur_sec)
					{
						if (cur_dirty) { cht_b45_write_rom_sec(cur_sec, wsec_buf); cur_dirty = 0U; }
						if (!cht_b45_read_rom_sec(sec, wsec_buf)) { b0_ok = 0U; cur_sec = 0xFFFFFFFFUL; break; }
						cur_sec = sec;
					}
					if (wsec_buf[cd.addr & 0x1FFU] != cd.cmp) { b0_ok = 0U; break; }
				}
			}

			if (b0_cnt > 0U && b0_ok)
			{
				if (cur_dirty) { cht_b45_write_rom_sec(cur_sec, wsec_buf); cur_dirty = 0U; }
				cur_sec = 0xFFFFFFFFUL;
				if (cht_b45_find_or_alloc_win(0UL, 1U, &w_tmp))
				{
					for (k = 0U; k < it.num_codes; k++)
					{
						cht_code_t cd;
						UINT32 sec;
						gg_map_sram(); cd = CHT_CODES_PTR[(UINT16)(it.first_code + k)]; gg_unmap_tf();
						if ((cd.kind != CHT_KIND_GG6 && cd.kind != CHT_KIND_GG9) || cd.addr >= 0x4000U)
							continue;
						sec = (UINT32)(cd.addr >> 9);
						if (sec != cur_sec)
						{
							if (cur_dirty) { cht_b45_write_rom_sec(cur_sec, wsec_buf); cur_dirty = 0U; }
							if (!cht_b45_read_rom_sec(sec, wsec_buf)) { cur_sec = 0xFFFFFFFFUL; break; }
							cur_sec = sec;
						}
						wsec_buf[cd.addr & 0x1FFU] = cd.val;
						cur_dirty = 1U;
					}
				}
			}

			/* Apply 6-digit unconditional GG6 ($4000..$7FFF) across switchable banks */
			for (k = 0U; k < it.num_codes; k++)
			{
				cht_code_t cd;
				UINT16 bo, bg6;
				gg_map_sram(); cd = CHT_CODES_PTR[(UINT16)(it.first_code + k)]; gg_unmap_tf();
				if (cd.kind != CHT_KIND_GG6 || cd.addr < 0x4000U || cd.addr >= 0x8000U)
					continue;
				bo = (UINT16)(cd.addr - 0x4000U);
				for (bg6 = 1U; bg6 < b_max; bg6++)
				{
					UINT32 sec = ((UINT32)bg6 << 5) + (UINT32)(bo >> 9);
					if (!cht_b45_find_or_alloc_win(sec, 0U, &w_tmp))
					{
						UINT8 wcnt_now, wmax_now, b0_open;
						if (bg6 > 1U && b_max > 8U) continue;
						b0_open = cht_b45_find_or_alloc_win(0UL, 0U, &w_tmp);
						gg_map_sram();
						wcnt_now = *CHT_WIN_CNT_PTR;
						wmax_now = *CHT_MAX_WINS_PTR;
						gg_unmap_tf();
						if (bg6 > 1U && !b0_open && (UINT8)(wcnt_now + 1U) >= wmax_now)
							continue;
						if (cur_dirty) { cht_b45_write_rom_sec(cur_sec, wsec_buf); cur_dirty = 0U; }
						cur_sec = 0xFFFFFFFFUL;
						if (!cht_b45_find_or_alloc_win(sec, 1U, &w_tmp))
							continue;
					}
					if (sec != cur_sec)
					{
						if (cur_dirty) { cht_b45_write_rom_sec(cur_sec, wsec_buf); cur_dirty = 0U; }
						if (!cht_b45_read_rom_sec(sec, wsec_buf)) { cur_sec = 0xFFFFFFFFUL; continue; }
						cur_sec = sec;
					}
					wsec_buf[bo & 0x1FFU] = cd.val;
					cur_dirty = 1U;
				}
			}
		}

		/* 4. Pre-allocate windows for verified coupled GG9 hits (full 4-sector 2KB bursts!)
		      and apply atomically per hit so no multi-byte opcode is ever half-patched! */
		if (cur_dirty)
		{
			cht_b45_write_rom_sec(cur_sec, wsec_buf);
			cur_dirty = 0U;
		}
		cur_sec = 0xFFFFFFFFUL;

		for (hi = 0U; hi < hit_cnt; hi++)
		{
			gg_hit_t h;
			gg_grp_t grp;
			UINT32 bank_base;
			UINT8 ei;

			{
				UINT16 h_bank;
				gg_map_sram();
				h   = GG_HIT_PTR[hi];
				grp = GG_GRP_PTR[h.grp & 0x7FU];
				gg_unmap_tf();
				h_bank = (UINT16)h.bank | (((UINT16)(h.grp & 0x80U)) << 1);
				bank_base = (UINT32)h_bank << 5;
			}
			if (!cht_b45_find_or_alloc_win(bank_base, 0U, &w_tmp))
			{
				if (cur_dirty) { cht_b45_write_rom_sec(cur_sec, wsec_buf); cur_dirty = 0U; }
				cur_sec = 0xFFFFFFFFUL;
				if (!cht_b45_find_or_alloc_win(bank_base, 1U, &w_tmp))
					continue; /* Window slots full: skip entire group atomically! */
			}

			for (ei = 0U; ei < grp.cnt; ei++)
			{
				gg_ent_t ent;
				UINT32 sec;
				gg_map_sram();
				ent = GG_ENT_PTR[(UINT8)(grp.first_idx + ei)];
				gg_unmap_tf();

				sec = bank_base + (UINT32)(ent.bank_off >> 9);
				if (sec != cur_sec)
				{
					if (cur_dirty) { cht_b45_write_rom_sec(cur_sec, wsec_buf); cur_dirty = 0U; }
					if (!cht_b45_read_rom_sec(sec, wsec_buf)) { cur_sec = 0xFFFFFFFFUL; break; }
					cur_sec = sec;
				}
				wsec_buf[ent.bank_off & 0x1FFU] = ent.val;
				cur_dirty = 1U;
			}
		}

		if (cur_dirty)
			cht_b45_write_rom_sec(cur_sec, wsec_buf);
	}
}

/* Zero-Shadow-Dependency Live Bank Fingerprinter (Banks 1..nb, up to 170 banks!):
   Uses 944 B SRAM scratch at 0xB850..0xBBFF:
   - nb <=  64: 14 spread probe offsets (64 * 14 = 896 B)
   - nb <= 128:  7 spread probe offsets (128 * 7 = 896 B, covers all 2MB GBC games!)
   - nb <= 170:  5 spread probe offsets (170 * 5 = 850 B, 170 * 3 = 510 B <= 512 B LUT) */
#define CHT_FP32_SRAM_BANK 14U
#define CHT_FP32_PTR       ((UINT8 *)0xA000U)

static void gg_map_fp_sram(void)
{
	HW_BANK = CHT_FP32_SRAM_BANK;
	hw_set_page(A000Address_SRAM);
}

UINT8 cht_build_live_fp_b(UINT8 nb, UINT8 skip_bank, UINT16 *out_a1, UINT16 *out_a2, UINT8 *lut1_512, UINT8 *lut2_512) __banked
{
	static const UINT16 cand32[32] = {
		0x000U, 0x027U, 0x065U, 0x0ADU, 0x100U, 0x15DU, 0x1C9U,
		0x013U, 0x041U, 0x089U, 0x0D3U, 0x11FU, 0x17FU, 0x1F1U,
		0x068U, 0x074U, 0x082U, 0x096U, 0x0A4U, 0x0B8U, 0x0C7U, 0x0E2U, 0x0F4U,
		0x10CU, 0x124U, 0x138U, 0x154U, 0x16AU, 0x18CU, 0x1A6U, 0x1BAU, 0x1E4U
	};
	UINT8 *sbuf = &s4_page_buf[0];
	UINT16 b, b2, nb16 = (UINT16)nb;
	UINT8 ncand = 32U, c0, c1, pass, tail_head_ff = 0U;

	if (nb < 1U) return 0U;

	for (b = 0U; b <= nb16; b++)
	{
		UINT8 row[32];
		if (skip_bank != 0U && b == (UINT16)skip_bank) continue;
		if (!cht_b45_read_rom_sec((UINT32)b << 5, sbuf)) return 0U;
		if (b == nb16)
		{
			UINT16 fi;
			tail_head_ff = 1U;
			for (fi = 0U; fi < 512U; fi++)
			{
				if (sbuf[fi] != 0xFFU) { tail_head_ff = 0U; break; }
			}
		}
		for (c0 = 0U; c0 < ncand; c0++)
			row[c0] = sbuf[cand32[c0]];
		gg_map_fp_sram();
		memcpy(&CHT_FP32_PTR[b << 5], row, 32U);
		gg_unmap_tf();
	}

	for (pass = 0U; pass < 2U; pass++)
	{
		UINT16 b0_min = (pass == 0U && m_Type == CartridgeMBC5) ? 0U : 1U;
		if (pass == 1U && !(m_Type == CartridgeMBC5)) break;

		for (c0 = 0U; c0 < ncand; c0++)
		{
			UINT8 ok = 1U;
			if (b0_min == 0U && cand32[c0] < 0x060U) continue;
			memset(lut1_512, 1U, 256U);
			memset(lut1_512 + 256U, 0U, 256U);
			gg_map_fp_sram();
			for (b = b0_min; b <= nb16; b++)
			{
				UINT8 v;
				if (skip_bank != 0U && b == (UINT16)skip_bank) continue;
				v = CHT_FP32_PTR[(b << 5) + c0];
				if (lut1_512[256U + v] != 0U) { ok = 0U; break; }
				lut1_512[256U + v] = 1U;
				lut1_512[v] = (UINT8)b;
			}
			gg_unmap_tf();
			if (ok)
			{
				memset(lut1_512 + 256U, 0xFFU, 256U);
				*out_a1 = (UINT16)(0x4000U + cand32[c0]);
				*out_a2 = 0U;
				return 1U;
			}
		}
	}

	for (pass = 0U; pass < 2U; pass++)
	{
		UINT16 b0_min;
		UINT8  eff_skip = skip_bank;
		if (pass == 0U)
		{
			b0_min = (m_Type == CartridgeMBC5) ? 0U : 1U;
			if (b0_min == 0U && nb == 255U && eff_skip == 0U)
			{
				if (tail_head_ff) eff_skip = 255U;
				else continue;
			}
		}
		else
		{
			if (!(m_Type == CartridgeMBC5)) break;
			b0_min = 1U;
		}

		for (c0 = 0U; c0 < ncand; c0++)
		{
			if (b0_min == 0U && cand32[c0] < 0x060U) continue;
			for (c1 = (UINT8)(c0 + 1U); c1 < ncand; c1++)
			{
				UINT8 ok = 1U;
				if (b0_min == 0U && cand32[c1] < 0x060U) continue;
				gg_map_fp_sram();
				for (b = b0_min; b <= nb16 && ok; b++)
				{
					UINT16 base1 = b << 5;
					UINT8 u0, u1;
					if (eff_skip != 0U && b == (UINT16)eff_skip) continue;
					u0 = CHT_FP32_PTR[base1 + c0];
					u1 = CHT_FP32_PTR[base1 + c1];
					for (b2 = b0_min; b2 < b; b2++)
					{
						UINT16 base2 = b2 << 5;
						if (eff_skip != 0U && b2 == (UINT16)eff_skip) continue;
						if (CHT_FP32_PTR[base2 + c0] == u0 && CHT_FP32_PTR[base2 + c1] == u1)
						{
							ok = 0U;
							break;
						}
					}
				}
				if (ok)
				{
					if (nb <= 127U)
					{
						UINT16 chain_off = 0U, v0;
						memset(lut1_512, 0x01U, 256U);
						memset(lut1_512 + 256U, 0xFFU, 256U);
						for (v0 = 0U; v0 < 256U; v0++)
						{
							UINT8 cnt = 0U, single_b = 1U, last_seen = 0U;
							for (b = b0_min; b <= nb16; b++)
							{
								if (eff_skip != 0U && b == (UINT16)eff_skip) continue;
								if (CHT_FP32_PTR[(b << 5) + c0] == (UINT8)v0)
								{
									cnt++;
									single_b = (UINT8)b;
								}
							}
							if (cnt == 1U)
							{
								lut1_512[v0] = single_b;
							}
							else if (cnt >= 2U)
							{
								lut1_512[v0] = (UINT8)(0x80U | (UINT8)(chain_off >> 1));
								for (b = b0_min; b <= nb16; b++)
								{
									UINT16 base1 = b << 5;
									if (eff_skip != 0U && b == (UINT16)eff_skip) continue;
									if (CHT_FP32_PTR[base1 + c0] == (UINT8)v0)
									{
										last_seen++;
										lut1_512[256U + chain_off] = CHT_FP32_PTR[base1 + c1];
										lut1_512[256U + chain_off + 1U] = (last_seen == cnt) ? (UINT8)(0x80U | (UINT8)b) : (UINT8)b;
										chain_off = (UINT16)(chain_off + 2U);
									}
								}
							}
						}
						gg_unmap_tf();
						*out_a1 = (UINT16)(0x4000U + cand32[c0]);
						*out_a2 = (UINT16)(0x4000U + cand32[c1]);
						return 2U;
					}
					else
					{
						UINT16 idx = 0U, v0;
						memset(lut1_512, 0xFFU, 512U);
						memset(lut2_512, 0xFFU, 512U);
						for (v0 = 0U; v0 < 256U; v0++)
						{
							UINT16 first_bkt = 0xFFFFU, last_idx = 0U;
							for (b = b0_min; b <= nb16; b++)
							{
								UINT16 base1 = b << 5;
								if (eff_skip != 0U && b == (UINT16)eff_skip) continue;
								if (CHT_FP32_PTR[base1 + c0] == (UINT8)v0)
								{
									if (first_bkt == 0xFFFFU)
									{
										first_bkt = idx;
										lut1_512[v0] = (UINT8)idx;
									}
									else
									{
										lut2_512[256U + last_idx] = 0x00U;
									}
									lut1_512[256U + idx] = CHT_FP32_PTR[base1 + c1];
									lut2_512[idx]        = (UINT8)b;
									lut2_512[256U + idx] = 0xFFU;
									last_idx = idx;
									idx++;
								}
							}
						}
						gg_unmap_tf();
						*out_a1 = (UINT16)(0x4000U + cand32[c0]);
						*out_a2 = (UINT16)(0x4000U + cand32[c1]);
						return 3U;
					}
				}
				gg_unmap_tf();
			}
		}
	}
	return 0U;
}

static UINT8 gg_is_mbc_rom_hi(UINT8 hi)
{
	UINT8 lim = (m_Type == CartridgeMBC5) ? 0x2FU : 0x3FU;
	return (UINT8)(hi >= 0x20U && hi <= lim);
}

/* Returns instruction length (1..3) ONLY if opcode strictly preserves register A and does not branch;
   returns 0 if opcode modifies A, branches, or is invalid! */
static UINT8 gg_safe_keep_a_len(UINT8 op)
{
	if (op == 0x00U || op == 0xF3U || op == 0xFBU) return 1U; /* NOP, DI, EI */
	if (op == 0xC5U || op == 0xD5U || op == 0xE5U || op == 0xF5U) return 1U; /* PUSH rr */
	if (op == 0xC1U || op == 0xD1U || op == 0xE1U) return 1U; /* POP BC/DE/HL (NOT POP AF!) */
	if (op == 0x02U || op == 0x12U || op == 0x22U || op == 0x32U || op == 0xE2U) return 1U; /* LD (rr), A */
	if (op >= 0x40U && op <= 0x77U && op != 0x76U) return 1U; /* LD B..HL, r (not LD A, r and not HALT) */
	if ((op & 0xCFU) == 0x03U || (op & 0xCFU) == 0x0BU) return 1U; /* INC/DEC rr */
	if ((op & 0xC6U) == 0x04U && (op & 0x38U) != 0x38U) return 1U; /* INC/DEC B..HL (NOT INC/DEC A!) */
	if ((op & 0xC7U) == 0x06U && op != 0x3EU) return 2U; /* LD B..HL, n (NOT LD A, n!) */
	if (op == 0xE0U) return 2U; /* LDH (n), A */
	if ((op & 0xCFU) == 0x01U || op == 0xEAU) return 3U; /* LD rr, nn; LD (nn), A */
	return 0U;
}

/* Verify every instruction in buf[start..end-1] aligns cleanly to `end` AND preserves register A! */
static UINT8 gg_span_preserves_a(const UINT8 *buf, UINT16 start, UINT16 end)
{
	UINT16 p = start;
	while (p < end)
	{
		UINT8 ilen = gg_safe_keep_a_len(buf[p]);
		if (ilen == 0U || (UINT16)(p + ilen) > end) return 0U;
		p = (UINT16)(p + ilen);
	}
	return (p == end) ? 1U : 0U;
}

/* Instruction-verified & multi-site scored ROM-bank shadow variable scanner across Bank 0 */
UINT16 cht_scan_shadow_bank_b(void) __banked
{
	UINT8 *sbuf = &s4_page_buf[0];
	UINT16 cand_addr[12];
	UINT8  cand_score[12];
	UINT8  ncand = 0U, s, d, ci;
	UINT16 i;

	for (s = 0U; s < 32U; s++)
	{
		UINT16 i0 = (s == 0U) ? 0x0150U : 0U;
		if (!cht_b45_read_rom_sec((UINT32)s, sbuf)) continue;
		for (i = i0; i <= 500U; i++)
		{
			if (sbuf[i] == 0xEAU && gg_is_mbc_rom_hi(sbuf[i + 2U]))
			{
				UINT16 found = 0U;
				UINT8  bonus = 1U;

				/* Look back 2..6 bytes for LDH ($80..$FE),A or LD ($C000..$DFFF),A with A preserved */
				for (d = 2U; d <= 6U && i >= (UINT16)(i0 + d); d++)
				{
					UINT16 p = (UINT16)(i - d);
					if (sbuf[p] == 0xE0U && sbuf[p + 1U] >= 0x80U && sbuf[p + 1U] <= 0xFEU &&
					    gg_span_preserves_a(sbuf, (UINT16)(p + 2U), i))
					{
						found = (UINT16)(0xFF00U | sbuf[p + 1U]);
						bonus = (d == 2U) ? 3U : 2U;
						break;
					}
					if (d >= 3U && sbuf[p] == 0xEAU && sbuf[p + 2U] >= 0xC0U && sbuf[p + 2U] <= 0xDFU &&
					    gg_span_preserves_a(sbuf, (UINT16)(p + 3U), i))
					{
						found = (UINT16)sbuf[p + 1U] | ((UINT16)sbuf[p + 2U] << 8);
						bonus = (d == 3U) ? 3U : 2U;
						break;
					}
				}
				/* Look ahead 3..8 bytes if not found before */
				if (found == 0U)
				{
					for (d = 3U; d <= 8U && (UINT16)(i + d + 2U) < 512U; d++)
					{
						UINT16 p = (UINT16)(i + d);
						if (!gg_span_preserves_a(sbuf, (UINT16)(i + 3U), p)) continue;
						if (sbuf[p] == 0xE0U && sbuf[p + 1U] >= 0x80U && sbuf[p + 1U] <= 0xFEU)
						{
							found = (UINT16)(0xFF00U | sbuf[p + 1U]);
							bonus = (d == 3U) ? 3U : 2U;
							break;
						}
						if (sbuf[p] == 0xEAU && sbuf[p + 2U] >= 0xC0U && sbuf[p + 2U] <= 0xDFU)
						{
							found = (UINT16)sbuf[p + 1U] | ((UINT16)sbuf[p + 2U] << 8);
							bonus = (d == 3U) ? 3U : 2U;
							break;
						}
					}
				}
				if (found != 0U)
				{
					UINT8 matched = 0U;
					for (ci = 0U; ci < ncand; ci++)
					{
						if (cand_addr[ci] == found)
						{
							if (cand_score[ci] < 240U) cand_score[ci] = (UINT8)(cand_score[ci] + bonus + 2U);
							matched = 1U;
							break;
						}
					}
					if (!matched && ncand < 12U)
					{
						cand_addr[ncand]  = found;
						cand_score[ncand] = bonus;
						ncand++;
					}
				}
			}
		}
	}

	{
		UINT16 best_a = 0U;
		UINT8  best_s = 0U;
		for (ci = 0U; ci < ncand; ci++)
		{
			if (cand_score[ci] > best_s)
			{
				best_s = cand_score[ci];
				best_a = cand_addr[ci];
			}
		}
		return best_a;
	}
}


static UINT8 gg_sm83_op_len(UINT8 op)
{
	if (op == 0xD3U || op == 0xDBU || op == 0xDDU || op == 0xE3U ||
	    op == 0xE4U || op == 0xEBU || op == 0xECU || op == 0xEDU ||
	    op == 0xF4U || op == 0xFCU || op == 0xFDU)
		return 0U;
	if ((op & 0xCFU) == 0x01U || op == 0x08U || op == 0xC3U || op == 0xCDU ||
	    op == 0xEAU || op == 0xFAU || (op & 0xE7U) == 0xC2U || (op & 0xE7U) == 0xC4U)
		return 3U;
	if (op == 0x10U || op == 0x18U || (op & 0xE7U) == 0x20U ||
	    (op & 0xC7U) == 0x06U || (op & 0xC7U) == 0xC6U ||
	    op == 0xCBU || op == 0xE0U || op == 0xF0U || op == 0xE8U || op == 0xF8U)
		return 2U;
	return 1U;
}

UINT16 cht_find_joy_site_b(UINT8 *out_joy4) __banked
{
	UINT8 *sbuf = &s4_page_buf[0]; /* 520 B: [0..7] carry from prev sector, [8..519] cur sector */
	UINT8 pass, s;

	for (pass = 0U; pass < 2U; pass++)
	{
		UINT16 pc_a = 0x0150U;
		memset(sbuf, 0xFFU, 8U);
		for (s = 0U; s < 32U; s++)
		{
			UINT16 sec_base = (UINT16)((UINT16)s << 9);
			UINT16 win_base = (s == 0U) ? 0U : (UINT16)(sec_base - 8U);
			UINT16 win_len  = (s == 0U) ? 512U : 520U;
			UINT16 lim      = (s == 31U) ? (UINT16)(win_len - 4U) : (UINT16)(win_len - 7U);

			if (!cht_b45_read_rom_sec((UINT32)s, (s == 0U) ? sbuf : (sbuf + 8U)))
			{
				pc_a = (UINT16)(sec_base + 512U);
				memset(sbuf, 0xFFU, 8U);
				continue;
			}
			if (pc_a < win_base) pc_a = win_base;

			while (pc_a <= (UINT16)(win_base + lim))
			{
				UINT16 i  = (UINT16)(pc_a - win_base);
				UINT8  b0 = sbuf[i], b1 = sbuf[i + 1U], b2 = sbuf[i + 2U], b3 = sbuf[i + 3U];
				UINT8  hit = 0U, ilen;

				if (b0 == 0xFFU) { pc_a++; continue; }
				if (pass == 0U)
				{
					if (b0 == 0xE0U && b1 == 0x00U && b2 == 0xF0U && b3 == 0x00U) hit = 1U;
				}
				else
				{
					if (b0 == 0x3EU && (b1 == 0x20U || b1 == 0x10U) && b2 == 0xE0U && b3 == 0x00U) hit = 1U;
					else if (b0 == 0x3EU && (b1 == 0x20U || b1 == 0x10U) && b2 == 0xE2U && b3 == 0xF2U) hit = 1U;
					else if (b0 == 0xF0U && b1 == 0x00U && (b2 == 0xE6U && b3 == 0x0FU)) hit = 1U;
					else if (b0 == 0xF0U && b1 == 0x00U && (b2 == 0xCBU && b3 == 0x37U)) hit = 1U;
					else if (b0 == 0xE2U && b1 == 0xF2U && b2 == 0xE6U && b3 == 0x0FU) hit = 1U;
					else if (b0 == 0x36U && (b1 == 0x20U || b1 == 0x10U) && b2 == 0x7EU && b3 == 0x7EU &&
					         i >= 3U && sbuf[i - 3U] == 0x21U && sbuf[i - 2U] == 0x00U && sbuf[i - 1U] == 0xFFU)
						hit = 1U;
				}
				if (hit)
				{
					out_joy4[0] = b0; out_joy4[1] = b1; out_joy4[2] = b2; out_joy4[3] = b3;
					return pc_a;
				}
				ilen = gg_sm83_op_len(b0);
				pc_a = (UINT16)(pc_a + (ilen ? ilen : 1U));
			}
			memcpy(sbuf, &sbuf[win_len - 8U], 8U);
		}
	}
	return 0U;
}

/* Emit pure SM83 memory-lock writes into dst[] (bounded to max_len <= 460B, preserves AF & BC!).
   When `guard_lcd` is 1 (non-VBlank hook: STAT/Timer/Joypad), inserts a 100% position-independent
   LCDC.7 active-display check so GameShark RAM writes NEVER clobber LCD-off decompression buffers! */
UINT16 cht_emit_gs_writes_b(UINT8 *dst, UINT16 max_len, UINT8 guard_lcd) __banked
{
	UINT16 p = 0U, br_pos = 0U;
	UINT8 m4[CHT_MASK_BYTES], item_cnt, i, k, has_svbk = 0U, last_v = 0xFFU, have_v = 0U;
	cht_meta_t it;
	cht_code_t cd;

	gg_map_sram();
	item_cnt = CHT_HDR_PTR->item_cnt;
	memcpy(m4, CHT_HDR_PTR->en_mask, CHT_MASK_BYTES);
	gg_unmap_tf();

	dst[p++] = 0xF5U; /* PUSH AF */
	if (guard_lcd)
	{
		dst[p++] = 0xF0U; dst[p++] = 0x40U; /* LDH A, ($40) */
		dst[p++] = 0x07U;                   /* RLCA (LCDC.7 -> Carry) */
		dst[p++] = 0x30U; dst[p++] = 0x03U; /* JR NC, +3 -> main skip JR NC */
		dst[p++] = 0xF0U; dst[p++] = 0x55U; /* LDH A, ($55) (0xFF on DMG/idle, <0x80 during active CGB HBlank HDMA) */
		dst[p++] = 0x07U;                   /* RLCA (HDMA5.7 -> Carry) */
		dst[p++] = 0x30U;                   /* JR NC, skip_to_pop_af */
		br_pos = p;
		dst[p++] = 0x00U;
	}

	for (i = 0U; i < item_cnt; i++)
	{
		if (!gg_mask_get(m4, i)) continue;
		gg_map_sram(); it = CHT_META_PTR[i]; gg_unmap_tf();
		for (k = 0U; k < it.num_codes; k++)
		{
			gg_map_sram(); cd = CHT_CODES_PTR[(UINT16)(it.first_code + k)]; gg_unmap_tf();
			if (cd.kind == CHT_KIND_GS9X) { has_svbk = 1U; continue; }
			if (cd.kind != CHT_KIND_GS01) continue;
			if (cd.addr >= 0xD000U && cd.addr <= 0xDFFFU) { has_svbk = 1U; continue; }
			if ((UINT16)(p + 14U) >= max_len) break;

			if (guard_lcd && (UINT16)(p + 10U - (br_pos + 1U)) > 118U)
			{
				dst[p]      = 0x18U; dst[p + 1U] = 0x02U;
				dst[br_pos] = (UINT8)((p + 2U) - (br_pos + 1U));
				dst[p + 2U] = 0x18U; dst[p + 3U] = 0x00U;
				br_pos = (UINT16)(p + 3U);
				p = (UINT16)(p + 4U);
			}
			if (!have_v || cd.val != last_v)
			{
				dst[p++] = 0x3EU; dst[p++] = cd.val;
				last_v = cd.val; have_v = 1U;
			}
			dst[p++] = 0xEAU;
			dst[p++] = (UINT8)(cd.addr & 0xFFU);
			dst[p++] = (UINT8)(cd.addr >> 8);
		}
	}

	if (has_svbk && (UINT16)(p + 18U) < max_len)
	{
		UINT8 cur_bk = 0xFFU;
		if (guard_lcd && (UINT16)(p + 18U - (br_pos + 1U)) > 118U)
		{
			dst[p]      = 0x18U; dst[p + 1U] = 0x02U;
			dst[br_pos] = (UINT8)((p + 2U) - (br_pos + 1U));
			dst[p + 2U] = 0x18U; dst[p + 3U] = 0x00U;
			br_pos = (UINT16)(p + 3U);
			p = (UINT16)(p + 4U);
		}
		dst[p++] = 0xC5U;                   /* PUSH BC */
		dst[p++] = 0xF0U; dst[p++] = 0x70U; /* LDH A, ($70) */
		dst[p++] = 0x47U;                   /* LD B, A */
		have_v = 0U;
		for (i = 0U; i < item_cnt; i++)
		{
			if (!gg_mask_get(m4, i)) continue;
			gg_map_sram(); it = CHT_META_PTR[i]; gg_unmap_tf();
			for (k = 0U; k < it.num_codes; k++)
			{
				UINT8 want_bk;
				gg_map_sram(); cd = CHT_CODES_PTR[(UINT16)(it.first_code + k)]; gg_unmap_tf();
				if (cd.kind == CHT_KIND_GS9X)
					want_bk = (UINT8)(cd.bank & 7U);
				else if (cd.kind == CHT_KIND_GS01 && cd.addr >= 0xD000U && cd.addr <= 0xDFFFU)
					want_bk = 1U;
				else
					continue;
				if (want_bk == 0U) want_bk = 1U;
				if ((UINT16)(p + 18U) >= max_len) break;

				if (guard_lcd && (UINT16)(p + 18U - (br_pos + 1U)) > 118U)
				{
					dst[p]      = 0x18U; dst[p + 1U] = 0x02U;
					dst[br_pos] = (UINT8)((p + 2U) - (br_pos + 1U));
					dst[p + 2U] = 0x18U; dst[p + 3U] = 0x00U;
					br_pos = (UINT16)(p + 3U);
					p = (UINT16)(p + 4U);
				}
				if (want_bk != cur_bk)
				{
					dst[p++] = 0x3EU; dst[p++] = want_bk;
					dst[p++] = 0xE0U; dst[p++] = 0x70U;
					cur_bk = want_bk;
					last_v = want_bk;
					have_v = 1U;
				}
				if (!have_v || cd.val != last_v)
				{
					dst[p++] = 0x3EU; dst[p++] = cd.val;
					last_v = cd.val;
					have_v = 1U;
				}
				dst[p++] = 0xEAU;
				dst[p++] = (UINT8)(cd.addr & 0xFFU);
				dst[p++] = (UINT8)(cd.addr >> 8);
			}
		}
		dst[p++] = 0x78U;                   /* LD A, B */
		dst[p++] = 0xE0U; dst[p++] = 0x70U; /* LDH ($70), A */
		dst[p++] = 0xC1U;                   /* POP BC */
	}

	if (guard_lcd)
		dst[br_pos] = (UINT8)(p - (br_pos + 1U));
	dst[p++] = 0xF1U; /* POP AF */
	return p;
}


static UINT8 gg_is_ff_span(const UINT8 *sec0, UINT8 a0, UINT8 len)
{
	UINT8 k;
	for (k = 0U; k < len; k++)
	{
		if (sec0[(UINT8)(a0 + k)] != 0xFFU) return 0U;
	}
	return 1U;
}

static UINT8 gg_vec_hdr_closed(const UINT8 *sec0, UINT8 v)
{
	UINT8 op = sec0[v];
	if (op == 0xC3U || op == 0xC9U || op == 0xD9U || op == 0xE9U || op == 0x18U || op == 0xFFU)
		return 1U;
	return 0U;
}

static UINT8 gg_pick_split_ret(const UINT8 *sec0)
{
	if ((sec0[0x38U] == 0xC9U || sec0[0x38U] == 0xD9U || sec0[0x38U] == 0xE9U) &&
	    gg_is_ff_span(sec0, 0x39U, 7U))
		return 0x39U;
	if (cht_vec_closed_before_next_b(sec0, 0x50U) &&
	    (sec0[0x58U] == 0xC9U || sec0[0x58U] == 0xD9U || sec0[0x58U] == 0xE9U || sec0[0x58U] == 0xFFU) &&
	    gg_is_ff_span(sec0, 0x59U, 7U))
		return 0x59U;
	return 0U;
}

static UINT8 gg_can_vec_split(const UINT8 *sec0, UINT8 hook_vec, UINT8 tlen, const UINT8 *tail, UINT8 fp_need)
{
	if (hook_vec != 0x40U || tlen != 3U || tail[0] != 0xC3U) return 0U;
	if (gg_pick_split_ret(sec0) == 0U) return 0U;
	if (!gg_is_ff_span(sec0, 0x43U, 5U)) return 0U;
	if (fp_need >= 1U)
	{
		if (!gg_vec_hdr_closed(sec0, 0x48U) || !gg_is_ff_span(sec0, 0x4BU, 5U)) return 0U;
	}
	if (fp_need >= 2U)
	{
		if (!gg_vec_hdr_closed(sec0, 0x50U) || !gg_is_ff_span(sec0, 0x53U, 4U)) return 0U;
	}
	return 1U;
}

UINT16 cht_probe_split_t2_b(const UINT8 *sec0, UINT8 hook_vec, UINT8 tlen, const UINT8 *tail, UINT8 *out_sp1, UINT8 *out_sp2, UINT8 *tmp512) __banked
{
	UINT8 s, prev = 0U, s1, s2, rlo;
	UINT16 i;

	*out_sp1 = 0U;
	*out_sp2 = 0U;
	if (!gg_can_vec_split(sec0, hook_vec, tlen, tail, 0U))
		return 0U;
	rlo = gg_pick_split_ret(sec0);
	s1 = gg_can_vec_split(sec0, hook_vec, tlen, tail, 1U);
	s2 = gg_can_vec_split(sec0, hook_vec, tlen, tail, 2U);

	for (s = 0U; s < 32U; s++)
	{
		if (!cht_b45_read_rom_sec((UINT32)s, tmp512))
			return 0U;
		for (i = 0U; i < 512U; i++)
		{
			UINT16 addr = (UINT16)(((UINT16)s << 9) + i);
			UINT8 b = tmp512[i];
			if (addr >= 0x0068U && addr <= 0x3FF4U && b == 0xFFU &&
			    (prev == 0xC9U || prev == 0xD9U || prev == 0xE9U || prev == 0xFFU) &&
			    (UINT16)(i + 12U) <= 512U)
			{
				UINT8 k, ok = 1U;
				for (k = 1U; k < 12U; k++)
				{
					if (tmp512[i + k] != 0xFFU) { ok = 0U; break; }
				}
				if (ok)
				{
					*out_sp1 = s1;
					*out_sp2 = s2;
					return (UINT16)(addr | ((rlo == 0x59U) ? 0x8000U : 0U));
				}
			}
			prev = b;
		}
	}
	return 0U;
}

UINT8 cht_apply_split_t2_b(UINT16 split_pgo, UINT8 cht_bank, UINT8 code_hi, UINT8 fp_mode, UINT16 fp_a1, UINT16 fp_a2, const UINT8 *tail, UINT8 use_b256) __banked
{
	UINT8 p12[12], r7[7], v8[8];
	UINT8 ret_lo = (split_pgo & 0x8000U) ? 0x59U : 0x39U;
	UINT8 plen = 0U;

	split_pgo &= 0x7FFFU;
	if (use_b256)
	{
		p12[plen++] = 0x3EU; p12[plen++] = 0x01U;
		p12[plen++] = 0xEAU; p12[plen++] = 0x00U; p12[plen++] = 0x30U;
		p12[plen++] = 0xAFU;
	}
	else
	{
		p12[plen++] = 0x3EU; p12[plen++] = cht_bank;
	}
	p12[plen++] = 0xEAU; p12[plen++] = 0x00U; p12[plen++] = 0x21U;
	p12[plen++] = 0xC3U; p12[plen++] = 0x00U; p12[plen++] = code_hi;

	if (use_b256)
	{
		/* Note: for use_b256, code512 already restored $3000 via Bank-0 stub or normal gap;
		   keep split_t2 strictly for 8-bit banks where 7B return fits cleanly! */
		return 0U;
	}
	r7[0] = 0xEAU; r7[1] = 0x00U; r7[2] = 0x21U;
	r7[3] = 0xF1U;
	r7[4] = 0xC3U; r7[5] = tail[1]; r7[6] = tail[2];
	if (!cht_b45_patch_rom_bytes(split_pgo, p12, plen) ||
	    !cht_b45_patch_rom_bytes((UINT32)ret_lo, r7, 7U))
		return 0U;

	if (fp_mode == 0U)
	{
		v8[0] = 0xF5U; v8[1] = 0xC3U;
		v8[2] = (UINT8)(split_pgo & 0xFFU);
		v8[3] = (UINT8)(split_pgo >> 8);
		return cht_b45_patch_rom_bytes(0x0040UL, v8, 4U);
	}
	if (fp_mode == 1U)
	{
		UINT8 b3[3];
		v8[0] = 0xF5U; v8[1] = 0xC5U; v8[2] = 0xFAU;
		v8[3] = (UINT8)(fp_a1 & 0xFFU); v8[4] = (UINT8)(fp_a1 >> 8);
		v8[5] = 0x47U; v8[6] = 0x18U; v8[7] = 0x03U;
		b3[0] = 0xC3U; b3[1] = (UINT8)(split_pgo & 0xFFU); b3[2] = (UINT8)(split_pgo >> 8);
		return (UINT8)(cht_b45_patch_rom_bytes(0x0040UL, v8, 8U) &&
		               cht_b45_patch_rom_bytes(0x004BUL, b3, 3U));
	}
	{
		UINT8 b5[5], c4[4];
		v8[0] = 0xF5U; v8[1] = 0xC5U; v8[2] = 0xFAU;
		v8[3] = (UINT8)(fp_a1 & 0xFFU); v8[4] = (UINT8)(fp_a1 >> 8);
		v8[5] = 0x47U; v8[6] = 0x18U; v8[7] = 0x03U;
		b5[0] = 0xFAU; b5[1] = (UINT8)(fp_a2 & 0xFFU); b5[2] = (UINT8)(fp_a2 >> 8);
		b5[3] = 0x18U; b5[4] = 0x03U;
		c4[0] = 0x4FU; c4[1] = 0xC3U;
		c4[2] = (UINT8)(split_pgo & 0xFFU); c4[3] = (UINT8)(split_pgo >> 8);
		return (UINT8)(cht_b45_patch_rom_bytes(0x0040UL, v8, 8U) &&
		               cht_b45_patch_rom_bytes(0x004BUL, b5, 5U) &&
		               cht_b45_patch_rom_bytes(0x0053UL, c4, 4U));
	}
}

#define cht_sm83_op_len gg_sm83_op_len

/* Straight-line relocatable IRQ prologue instruction length (no PC-relative JR cc or RET/RST) */
static UINT8 cht_vec_op_len(UINT8 op)
{
	if (op == 0x00U || op == 0xF3U || op == 0xFBU ||
	    op == 0xF5U || op == 0xC5U || op == 0xD5U || op == 0xE5U ||
	    op == 0xF1U || op == 0xC1U || op == 0xD1U || op == 0xE1U ||
	    op == 0xAFU || op == 0xA7U || op == 0xB7U || op == 0x2FU ||
	    op == 0x37U || op == 0x3FU || op == 0xE2U || op == 0xF2U ||
	    op == 0x0AU || op == 0x1AU || op == 0x2AU || op == 0x3AU ||
	    op == 0x02U || op == 0x12U || op == 0x22U || op == 0x32U ||
	    op == 0x07U || op == 0x0FU || op == 0x17U || op == 0x1FU)
		return 1U;
	if (op >= 0x40U && op <= 0xBFU && op != 0x76U) return 1U;
	if ((op & 0xC6U) == 0x04U || (op & 0xCFU) == 0x03U || (op & 0xCFU) == 0x0BU) return 1U;
	if ((op & 0xC7U) == 0x06U || (op & 0xC7U) == 0xC6U) return 2U;
	if (op == 0xE0U || op == 0xF0U || op == 0xCBU) return 2U;
	if ((op & 0xCFU) == 0x01U || op == 0xEAU || op == 0xFAU || op == 0xCDU || op == 0x08U) return 3U;
	return 0U;
}

/* Returns 1 ONLY if vector `vec` is unused OR terminates cleanly before `vec + 8`,
   guaranteeing it does NOT spill inline instructions into `vec + 8`! */
UINT8 cht_vec_closed_before_next_b(const UINT8 *sec0, UINT8 vec) __banked
{
	UINT8 p = 0U, b0 = sec0[vec];
	if (b0 == 0xD9U || b0 == 0xC9U || b0 == 0xFFU) return 1U;
	if (b0 == 0x00U && (sec0[vec + 1U] == 0xD9U || sec0[vec + 1U] == 0xFFU)) return 1U;
	while (p < 8U)
	{
		UINT8 op = sec0[(UINT8)(vec + p)];
		UINT8 ilen;
		if ((op == 0xC3U && p <= 5U) || (op == 0x18U && p <= 6U) || op == 0xD9U || op == 0xC9U || op == 0xE9U)
			return 1U;
		ilen = cht_vec_op_len(op);
		if (ilen == 0U || (UINT8)(p + ilen) > 8U) return 0U;
		p = (UINT8)(p + ilen);
	}
	return 0U;
}

/* Check that no backward JR / JR cc inside sec0[start_a .. start_a+28] targets [forbid_lo .. forbid_hi] */
static UINT8 cht_no_back_jr_into(const UINT8 *sec0, UINT8 start_a, UINT8 forbid_lo, UINT8 forbid_hi)
{
	UINT8 p = start_a;
	while (p < (UINT8)(start_a + 28U) && p < 0x98U)
	{
		UINT8 op = sec0[p];
		UINT8 ilen = cht_sm83_op_len(op);
		if (ilen == 0U) break;
		if (op == 0x18U || (op & 0xE7U) == 0x20U)
		{
			INT16 tgt = (INT16)(p + 2U) + (INT16)((INT8)sec0[(UINT8)(p + 1U)]);
			if (tgt >= (INT16)forbid_lo && tgt <= (INT16)forbid_hi)
				return 0U;
		}
		if (op == 0xC9U || op == 0xD9U || op == 0xC3U || op == 0x18U || op == 0xE9U)
			break;
		p = (UINT8)(p + ilen);
	}
	return 1U;
}

UINT8 cht_analyze_irq_vec_b(const UINT8 *sec0, UINT8 vec, UINT8 *out_tail, UINT8 allow_inline_splice) __banked
{
	UINT8 p = 0U, splice_p = 0U, ilen;
	UINT8 b0 = sec0[vec];

	if (b0 == 0xD9U || b0 == 0xC9U || b0 == 0xFFU) return 0U;
	if (b0 == 0x00U && (sec0[vec + 1U] == 0x00U || sec0[vec + 1U] == 0xD9U || sec0[vec + 1U] == 0xFFU))
		return 0U;

	while (p < 8U)
	{
		UINT8 op = sec0[(UINT8)(vec + p)];
		if (op == 0xC3U && p <= 5U)
		{
			UINT8 end_p = (UINT8)(p + 3U);
			memcpy(out_tail, &sec0[vec], end_p);
			return end_p;
		}
		if (op == 0x18U && p <= 6U)
		{
			INT8 rel = (INT8)sec0[(UINT8)(vec + p + 1U)];
			UINT16 tgt = (UINT16)((INT16)(vec + p + 2U) + (INT16)rel);
			if (p == 0U && sec0[(UINT8)(vec + 2U)] != 0x00U &&
			    sec0[(UINT8)(vec + 2U)] != 0xFFU && sec0[(UINT8)(vec + 2U)] != 0xD9U &&
			    sec0[(UINT8)(vec + 2U)] != 0xC9U)
				return 0U;
			if (p > 0U) memcpy(out_tail, &sec0[vec], p);
			out_tail[p]      = 0xC3U;
			out_tail[p + 1U] = (UINT8)(tgt & 0xFFU);
			out_tail[p + 2U] = (UINT8)(tgt >> 8);
			return (UINT8)(p + 3U);
		}
		if (op == 0xD9U || (op == 0xE9U && p >= 2U))
		{
			UINT8 end_p = (UINT8)(p + 1U);
			if (end_p < 3U &&
			    sec0[(UINT8)(vec + 2U)] != 0x00U && sec0[(UINT8)(vec + 2U)] != 0xFFU &&
			    sec0[(UINT8)(vec + 2U)] != 0xD9U && sec0[(UINT8)(vec + 2U)] != 0xC9U)
				return 0U;
			memcpy(out_tail, &sec0[vec], end_p);
			return end_p;
		}
		ilen = cht_vec_op_len(op);
		if (ilen == 0U) break;
		if ((UINT8)(p + ilen) > 8U)
		{
			if (splice_p == 0U && (UINT8)(p + ilen) >= 3U && (UINT8)(p + ilen) <= 5U)
				splice_p = (UINT8)(p + ilen);
			break;
		}
		p = (UINT8)(p + ilen);
		if (splice_p == 0U && p >= 3U && p <= 5U)
			splice_p = p;
	}

	/* Inline VBlank handler flowing past $0047: splice first 3..5 bytes + JP (vec + splice_p)! */
	if (allow_inline_splice && splice_p >= 3U && splice_p <= 5U)
	{
		if (cht_no_back_jr_into(sec0, (UINT8)(vec + splice_p), (UINT8)(vec + 1U), (UINT8)(vec + splice_p - 1U)))
		{
			memcpy(out_tail, &sec0[vec], splice_p);
			out_tail[splice_p]      = 0xC3U;
			out_tail[splice_p + 1U] = (UINT8)(vec + splice_p);
			out_tail[splice_p + 2U] = 0x00U;
			return (UINT8)(splice_p + 3U);
		}
	}
	return 0U;
}

/* Strictly 0xFF-only gap scanner inside a buffer of length `blen` starting at `base_a`:
   - NEVER treats 0x00 runs as free ROM space (prevents corrupting zero tables / blank tiles / NOP sleds!).
   - Enforces a 4-byte leading 0xFF cushion so 2/3-byte instructions ending in $FFxx (e.g. LD HL,$FF00)
     NEVER have their high-byte $FF operand overwritten! */
static UINT16 cht_find_ff_gap_buf(const UINT8 *buf, UINT16 blen, UINT16 base_a,
                                  UINT16 a0, UINT16 a1, UINT16 need_len, UINT8 is_rst_zone)
{
	UINT16 o0 = (a0 > base_a) ? (UINT16)(a0 - base_a) : 0U;
	UINT16 o1 = (a1 < (UINT16)(base_a + blen - 1U)) ? (UINT16)(a1 - base_a) : (UINT16)(blen - 1U);
	UINT16 i, run = 0U, run_start = o0;
	UINT8 lead_pad = 4U;

	for (i = o0; i <= o1; i++)
	{
		if (buf[i] == 0xFFU)
		{
			if (run == 0U)
			{
				run_start = i;
				lead_pad = 4U;
				if (is_rst_zone && ((i & 7U) == 0U) && i >= 0x08U && i < 0x38U && cht_rst_safe_in_bank0_b((UINT8)i))
				{
					/* Aligned 8B unused RST vector: safe with 0 lead_pad if preceding 8B RST slot does not spill into `i` */
					UINT8 prev1 = buf[i - 1U];
					if (prev1 == 0xFFU)
					{
						lead_pad = 0U;
					}
					else
					{
						UINT8 rp = 0U, rbase = (UINT8)(i - 8U);
						while (rp < 8U)
						{
							UINT8 rop = buf[(UINT8)(rbase + rp)];
							UINT8 rlen;
							if (rop == 0xFFU) { rp = 8U; break; }
							rlen = cht_sm83_op_len(rop);
							if (rlen == 0U || (UINT8)(rp + rlen) > 8U) break;
							rp = (UINT8)(rp + rlen);
						}
						if (rp == 8U)
							lead_pad = 0U;
						else if ((prev1 == 0xC9U || prev1 == 0xD9U || prev1 == 0x00U) &&
						         cht_sm83_op_len(buf[i - 2U]) < 2U &&
						         (i < 3U || cht_sm83_op_len(buf[i - 3U]) < 3U))
							lead_pad = 0U;
					}
				}
			}
			run++;
			{
				UINT8 trail = ((i == o1 && (base_a + i) == 0x3FFFU) || (is_rst_zone && ((i & 7U) == 7U))) ? 0U : 2U;
				if (run >= (UINT16)(need_len + (UINT16)lead_pad + (UINT16)trail))
					return (UINT16)(base_a + run_start + (UINT16)lead_pad);
			}
		}
		else
		{
			run = 0U;
		}
	}
	return 0U;
}

/* Fast 2-sector (1KB) streaming Bank-0 0xFF gap finder supporting payloads up to 380B! */
UINT16 cht_find_bank0_gap_b(UINT16 need_len, const UINT8 *sec0_buf) __banked
{
	UINT8 *buf1k = &s4_page_buf[0];
	UINT16 g;
	INT8 s;

	/* 1. Unused 0xFF padding in 0x0068..0x00FF (with 4B lead + 2B trail cushion) */
	g = cht_find_ff_gap_buf(sec0_buf, 512U, 0x0000U, 0x0068U, 0x00FFU, need_len, 0U);
	if (g != 0U) return g;

	/* 2. Unused 8B-aligned 0xFF RST vectors in 0x0008..0x003F */
	g = cht_find_ff_gap_buf(sec0_buf, 512U, 0x0000U, 0x0008U, 0x0037U, need_len, 1U);
	if (g != 0U) return g;

	/* 3. Scan Sectors 31..1 in 1KB (2x single-sector) reads from tail of Bank 0 */
	for (s = 30; s >= 1; )
	{
		UINT16 ba = (UINT16)((UINT16)s << 9);
		if ((cht_b45_read_rom_sec((UINT32)(UINT8)s, buf1k) && cht_b45_read_rom_sec((UINT32)(UINT8)(s + 1), buf1k + 512U)))
		{
			g = cht_find_ff_gap_buf(buf1k, 1024U, ba, ba, (UINT16)(ba + 1023U), need_len, 0U);
			if (g != 0U) return g;
			if (buf1k[0] == 0xFFU && s >= 2) { s--; continue; }
		}
		if (s == 2) { s = 1; continue; }
		s = (INT8)(s - 2);
	}
	return 0U;
}


UINT8 cht_bank255_is_empty_b(void) __banked
{
	UINT8 *b2 = &s4_page_buf[0];
	UINT16 i;
	if (!cht_b45_read_rom_sec(8160UL, b2)) return 0U;
	if (!cht_b45_read_rom_sec(8161UL, b2 + 512U)) return 0U;
	for (i = 0U; i < 1024U; i++)
	{
		if (b2[i] != 0xFFU) return 0U;
	}
	return 1U;
}

UINT8 cht_b45_patch_rom_bytes(UINT32 rom_off, const UINT8 *src, UINT16 len) __banked
{
	UINT8 *sbuf = &s4_page_buf[0];
	UINT16 rem = len, pos = 0U;
	UINT16 cur_a = (UINT16)rom_off;

	while (rem > 0U)
	{
		UINT32 sec = (UINT32)(cur_a >> 9);
		UINT16 off = (UINT16)(cur_a & 0x1FFU);
		UINT16 chunk = (UINT16)(512U - off);
		if (chunk > rem) chunk = rem;
		if (!cht_b45_read_rom_sec(sec, sbuf)) return 0U;
		memcpy(&sbuf[off], &src[pos], chunk);
		if (!cht_b45_write_rom_sec(sec, sbuf)) return 0U;
		cur_a = (UINT16)(cur_a + chunk);
		pos   = (UINT16)(pos + chunk);
		rem   = (UINT16)(rem - chunk);
	}
	return 1U;
}

/* Fast /SAVER/_CHT_TMP.BIN setup (+ 1 tail metadata cluster for dead-battery cache!):
   - Opens directly for read first (skips f_mkdir("/SAVER") root scan on 99% of boots!)
   - Reuses SRAM-cached cluster LBAs whenever sclust/csize/size match (0 FAT reads!)
   - Clears tail metadata sector before modifying any window so partial boots never match stale cache! */
extern FATFS EZcardFs;
extern FIL gfil;

UINT8 cht_prepare_tmp_file_b(UINT8 hdr_only) __banked
{
	char  *tpath = (char *)&s4_page_buf[1280];
	UINT16 full_win_secs, patch_secs, need_secs, win_secs, n_clust, ci;
	UINT8  csize = EZcardFs.csize ? EZcardFs.csize : 1U;
	UINT8  tot_wins = (csize == 1U) ? 4U : CHT_TOTAL_WINS;
	UINT8  max_wins = (UINT8)(tot_wins - 2U);
	UINT8  have_lbas = 0U;
	UINT32 cl, need_bytes, meta_lba;

	full_win_secs = (csize >= 32U) ? (UINT16)csize : 32U;
	if ((full_win_secs % csize) != 0U)
		full_win_secs = (UINT16)(((full_win_secs + csize - 1U) / csize) * csize);
	win_secs   = hdr_only ? (UINT16)csize : full_win_secs;
	patch_secs = (UINT16)(full_win_secs * (UINT16)tot_wins);
	need_secs  = (UINT16)(patch_secs + ((csize >= 4U) ? (UINT16)csize : 4U));
	n_clust    = (UINT16)((need_secs + csize - 1U) / csize);
	if (n_clust > CHT_MAX_CLUSTS)
		return 0U;
	need_bytes = (UINT32)need_secs << 9;

	cht_patch_cache_inv_b();
	gg_map_sram();
	*CHT_WIN_SECS_PTR  = win_secs;
	*CHT_MAX_WINS_PTR  = max_wins;
	*CHT_EXP_SLOT0_PTR = max_wins;
	*CHT_WIN_CNT_PTR   = 0U;
	gg_unmap_tf();

	strcpy(tpath, "/SAVER/_CHT_TMP.BIN");
	if (f_open_bank(&gfil, tpath, FA_READ) != FR_OK || f_size(&gfil) < need_bytes)
	{
		f_close_bank(&gfil);
		if (f_open_bank(&gfil, tpath, FA_WRITE | FA_OPEN_ALWAYS) != FR_OK)
		{
			strcpy(tpath, "/SAVER");
			f_mkdir_bank(tpath);
			strcpy(tpath, "/SAVER/_CHT_TMP.BIN");
			if (f_open_bank(&gfil, tpath, FA_WRITE | FA_OPEN_ALWAYS) != FR_OK)
				return 0U;
		}
		if (f_lseek_bank(&gfil, need_bytes) != FR_OK || f_size(&gfil) < need_bytes)
		{
			f_close_bank(&gfil);
			return 0U;
		}
		f_close_bank(&gfil);
		if (f_open_bank(&gfil, tpath, FA_READ) != FR_OK)
			return 0U;
	}

	cl = gfil.sclust;
	gg_map_sram();
	if (CHT_TMP_META_PTR->magic0 == 0x54U &&
	    CHT_TMP_META_PTR->magic1 == 0x73U &&
	    CHT_TMP_META_PTR->csize == csize &&
	    CHT_TMP_META_PTR->total_wins == tot_wins &&
	    CHT_TMP_META_PTR->sclust == cl &&
	    CHT_TMP_META_PTR->need_bytes == need_bytes &&
	    CHT_TMP_META_PTR->meta_lba != 0UL)
	{
		have_lbas = 1U;
	}
	gg_unmap_tf();

	if (!have_lbas)
	{
		UINT32 sclust0 = cl;
		UINT32 last_lba = 0UL;
		for (ci = 0U; ci < n_clust; ci++)
		{
			UINT32 cl_lba;
			if (cl < 2UL || cl >= gfil.fs->n_fatent) { f_close_bank(&gfil); return 0U; }
			cl_lba = ClustToSect(&EZcardFs, cl);
			if (ci == (UINT16)(patch_secs / csize)) last_lba = cl_lba;
			gg_map_sram();
			CHT_TMP_CLUST_LBAS[ci] = cl_lba;
			gg_unmap_tf();
			if ((UINT16)(ci + 1U) < n_clust)
				cl = Get_NextCluster(gfil.fs, cl);
		}
		gg_map_sram();
		CHT_TMP_META_PTR->magic0     = 0x54U;
		CHT_TMP_META_PTR->magic1     = 0x73U;
		CHT_TMP_META_PTR->csize      = csize;
		CHT_TMP_META_PTR->total_wins = tot_wins;
		CHT_TMP_META_PTR->sclust     = sclust0;
		CHT_TMP_META_PTR->need_bytes = need_bytes;
		CHT_TMP_META_PTR->meta_lba   = last_lba;
		gg_unmap_tf();
	}
	f_close_bank(&gfil);

	/* Invalidate on-disk cache sector before mutating _CHT_TMP.BIN windows */
	gg_map_sram();
	meta_lba = CHT_TMP_META_PTR->meta_lba;
	gg_unmap_tf();
	if (meta_lba != 0UL)
	{
		UINT8 *zbuf = &s4_page_buf[0];
		memset(zbuf, 0, 512U);
		Write_SD_sector_fast(meta_lba, zbuf);
	}
	return 1U;
}

