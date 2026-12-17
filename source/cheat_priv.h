#ifndef CHEAT_PRIV_H
#define CHEAT_PRIV_H

#include <gb/gb.h>
#include "ezgb_hw.h"
#include "main.h"

/* ----------------------------------------------------------------------------
   v8.5 Pro 128-Item Zero-Slowdown Cheat Engine Memory Map:
   - SRAM Bank 16 (RECENT_sram_bank, battery-backed) 0xAE00..0xBFFF (4,608 B):
       * 0xAE00..0xAEFF (  256 B): cht_hdr_t (128-bit en_mask[16] + stem)
       * 0xAF00..0xB5FF (1,792 B): CHT_CODES_PTR[224] (224 * 8 B decoded codes)
       * 0xB600..0xB7FF (  512 B): CHT_META_PTR[128]  (128 * 4 B item metadata)
       * 0xB800..0xB84F (   80 B): Patch window base sectors & _CHT_TMP.BIN meta
       * 0xB850..0xBBFF (  944 B): cht_pcache_t (436 B) / GG & live-FP scratch
       * 0xBC00..0xBDFF (  512 B): CHT_ORIG_FAT
       * 0xBE00..0xBFFF (  512 B): CHT_TMP_CLUST_LBAS (128 * 4 B)
     -> Game boot patching & 0-write repeat-launch cache stay 100% inside
        SRAM Bank 16 with ZERO extra bank switches and ZERO speed penalty!
   - SRAM Bank 12 (CHT_TITLE_SRAM_BANK) 0xA000..0xB6FF:
       * 0xA000..0xB5FF (5,632 B): CHT_TITLES_PTR[128][44] (up to 21 CJK chars)
       * 0xB600..0xB6FF (  256 B): cht_thdr_t title-cache coherence stamp
   ---------------------------------------------------------------------------- */
#define CHT_SRAM_BANK        RECENT_sram_bank
#define CHT_TITLE_SRAM_BANK  12U
#define CHT_MAX_ITEMS        128U
#define CHT_MAX_CODES        224U
#define CHT_MASK_BYTES       16U
#define CHT_MAX_WINS         6U    /* Up to 6 csize-aligned ROM patch windows */
#define CHT_TOTAL_WINS       8U    /* [0..5] ROM patch windows, [6..7] Tier-2 exp banks */
#define CHT_MAX_CLUSTS       128U  /* Up to 128 cluster LBAs in 0xBE00..0xBFFF */

#define CHT_KIND_GG6         1U
#define CHT_KIND_GG9         2U
#define CHT_KIND_GS01        3U
#define CHT_KIND_GS9X        4U

typedef struct {
	UINT8  magic0;       /* 0xC5 */
	UINT8  magic1;       /* 0x90 */
	UINT8  has_file;     /* 1 if .cht parsed with >=1 valid item */
	UINT8  item_cnt;     /* 0..128 */
	UINT8  code_cnt;     /* 0..224 */
	UINT8  dirty_cfg;    /* 1 if user toggled items */
	UINT8  en_mask[CHT_MASK_BYTES]; /* 128-bit enable mask (16 B) */
	char   stem[150];    /* cached clean stem of ROM */
	UINT32 cht_sclust;   /* .cht starting cluster coherence stamp */
	UINT32 cht_fsize;    /* .cht byte size coherence stamp (180 B <= 256 B) */
} cht_hdr_t;

typedef struct {
	UINT16 first_code;   /* 0..223 */
	UINT8  num_codes;
	UINT8  flags;        /* bit 0 = GG, bit 1 = GS */
} cht_meta_t;          /* 4 bytes (power-of-2 -> 0 __mulint!) * 128 = 512 B */

typedef struct {
	char title[44];      /* GBK title (up to 21 CJK chars) */
} cht_title_t;         /* 44 bytes * 128 = 5,632 B in SRAM Bank 12 */

typedef struct {
	UINT8 magic0;        /* 0xC5 */
	UINT8 magic1;        /* 0x12 */
	UINT8 item_cnt;
	char  stem[150];
} cht_thdr_t;

typedef struct {
	UINT8  kind;
	UINT8  bank;
	UINT8  val;
	UINT8  cmp;
	UINT16 addr;
	UINT8  pad[2];
} cht_code_t;          /* 8 bytes * 224 = 1,792 B */

typedef struct {
	UINT8  magic0;       /* 0x54 */
	UINT8  magic1;       /* 0x73 */
	UINT8  csize;
	UINT8  total_wins;   /* 8 normally, 4 when csize == 1 */
	UINT32 sclust;
	UINT32 need_bytes;
	UINT32 meta_lba;     /* LBA of dedicated tail metadata sector on _CHT_TMP.BIN */
} cht_tmp_meta_t;      /* 16 bytes at 0xB824..0xB833 */

#define CHT_HDR_PTR        ((cht_hdr_t *)0xAE00U)
#define CHT_CODES_PTR      ((cht_code_t *)0xAF00U)  /* 0xAF00..0xB5FF (1,792 B) */
#define CHT_META_PTR       ((cht_meta_t *)0xB600U)  /* 0xB600..0xB7FF (  512 B) */
#define CHT_TITLES_PTR     ((cht_title_t *)0xA000U) /* SRAM Bank 12 0xA000..0xB5FF */
#define CHT_THDR_PTR       ((cht_thdr_t *)0xB600U)  /* SRAM Bank 12 0xB600..0xB699 */

#define CHT_WIN_BASE_SEC   ((UINT32 *)0xB800U)      /* 6 * 4 = 24 B (0xB800..0xB817) */
#define CHT_WIN_SECS_PTR   ((UINT16 *)0xB820U)      /* sectors per window (>=32, multiple of csize) */
#define CHT_MAX_WINS_PTR   ((UINT8 *)0xB822U)       /* active max ROM patch windows (6 or 2) */
#define CHT_EXP_SLOT0_PTR  ((UINT8 *)0xB823U)       /* starting window slot for Tier-2 exp bank (6 or 2) */
#define CHT_TMP_META_PTR   ((cht_tmp_meta_t *)0xB824U)
#define CHT_WIN_CNT_PTR    ((UINT8 *)0xB840U)       /* active ROM patch windows (0..6) */
#define CHT_FP_TABLE       ((UINT8 *)0xB850U)       /* 944 B (0xB850..0xBBFF) live bank FP scratch */

#define CHT_PCACHE_MAX_RUNS 48U
typedef struct {
	UINT8  magic0;           /* 0xC7 */
	UINT8  magic1;           /* 0x90 */
	UINT8  en_mask[CHT_MASK_BYTES]; /* active 128-bit cheat enable mask (16 B) */
	UINT8  csize;            /* EZcardFs.csize */
	UINT8  m_type_out;       /* post-patch m_Type */
	UINT8  hdr_chk_out;      /* post-patch Header_Checksum */
	UINT8  orig_run_cnt;     /* number of runs in CHT_ORIG_FAT */
	UINT8  out_cnt;          /* number of runs in patched FAT_table (1..48) */
	UINT8  rom_size_out;     /* post-patch m_iROMSize (0x148) */
	UINT16 rom_banks_out;    /* post-patch ROMBankCount_real */
	UINT16 codes_crc16;      /* CRC16 over CHT_CODES_PTR[0..code_cnt-1] */
	UINT16 orig_sec0_crc16;  /* CRC16 over unpatched original ROM LBA0 (512 B) */
	UINT32 orig_fsize;       /* original ROM byte size */
	UINT32 orig_lba0;        /* first run LBA of original ROM */
	UINT32 orig_lba_last;    /* last run LBA of original ROM */
	UINT32 tmp_sclust;       /* /SAVER/_CHT_TMP.BIN starting cluster */
	UINT32 tmp_need_bytes;   /* required _CHT_TMP.BIN size */
	UINT32 patched_fsize;    /* patched FAT_table[0x1F0/4] byte size */
	UINT32 out_runs[CHT_PCACHE_MAX_RUNS * 2U]; /* 384 B -> total 438 B <= 512 B! */
} cht_pcache_t;

#define CHT_PCACHE_PTR     ((cht_pcache_t *)0xB850U)
#define CHT_ORIG_FAT       ((UINT8 *)0xBC00U)       /* 512 B original FAT_table */
#define CHT_TMP_CLUST_LBAS ((UINT32 *)0xBE00U)      /* 128 * 4 = 512 B cluster base LBAs */

/* Bank 41 v8.6 Pro fast /CHEATS/ raw-sector directory indexer & Mode-1 VBlank GDMA helpers */
void   cht_b41_dir_idx_inv(void) __banked;
UINT8  cht_b41_locate_cht(const char *stem_w, const char *base_w, UINT32 *out_sclust, UINT32 *out_fsize) __banked;
void   cht_b41_bg_save_restore(UINT8 restore) __banked;
UINT8 *cht_b41_build_gdma6_from_sram30(void) __banked;

/* Bank 44 cross-bank helpers */
void  cht_extract_stem_b(const char *rom_name, char *dst_base, char *dst_stem) __banked;
UINT8 cht_load_chc_b(const char *stem_wram, UINT8 *out_m16) __banked;
void  cht_ensure_loaded_b(const char *rom_name) __banked;
void  cheat_flush_pending(void) __banked;
void  cheat_boot_sync(void) __banked;
void  cht_patch_cache_inv_b(void) __banked;
UINT8 cht_patch_cache_try_b(const UINT8 *m16) __banked;
void  cht_patch_cache_save_b(const UINT8 *m16) __banked;

/* Bank 45 cross-bank window & sector accessors called by Bank 52 */
UINT8 cht_b45_find_or_alloc_win(UINT32 rom_sec, UINT8 alloc_if_missing, UINT16 *out_tmp_sec) __banked;
UINT8 cht_b45_read_rom_sec(UINT32 rom_sec, UINT8 *buf512) __banked;
UINT8 cht_b45_write_rom_sec(UINT32 rom_sec, const UINT8 *buf512) __banked;

/* Bank 63 cross-bank patch cache, in-place 2MB/4MB slot scanner & GS warning toast */
void   cht_notify_gs_fail_b(UINT8 gg_ok) __banked;
UINT8  cht_find_inplace_t2_slot_b(UINT16 total_banks, UINT8 *out_bank, UINT8 *out_code_hi) __banked;
UINT8  cht_mbc5_can_bank256_b(void) __banked;
UINT8  cht_rst_safe_in_bank0_b(UINT8 rst_addr) __banked;
UINT8  cht_fpcache_try_b(UINT16 total_banks, UINT8 *out_inp_bank, UINT8 *out_code_hi, UINT8 *out_b256,
                         UINT8 *out_fpm, UINT16 *out_a1, UINT16 *out_a2, UINT8 *lut1_512, UINT8 *lut2_512) __banked;
void   cht_fpcache_save_b(UINT16 total_banks, UINT8 inp_bank, UINT8 code_hi, UINT8 b256,
                          UINT8 fpm, UINT16 a1, UINT16 a2, const UINT8 *lut1_512, const UINT8 *lut2_512) __banked;

/* Bank 52 cross-bank fast GG engine & 1..255-bank live fingerprinter / shadow scanner */
void   cht_apply_gg_fast_b(const UINT8 *m16, UINT8 item_cnt, UINT32 total_banks) __banked;
UINT8  cht_build_live_fp_b(UINT8 nb, UINT8 skip_bank, UINT16 *out_a1, UINT16 *out_a2, UINT8 *lut1_512, UINT8 *lut2_512) __banked;
UINT16 cht_scan_shadow_bank_b(void) __banked;
UINT16 cht_find_joy_site_b(UINT8 *out_joy4) __banked;
UINT16 cht_emit_gs_writes_b(UINT8 *dst, UINT16 max_len, UINT8 guard_lcd) __banked;

UINT8  cht_b45_patch_rom_bytes(UINT32 rom_off, const UINT8 *src, UINT16 len) __banked;
UINT8  cht_vec_closed_before_next_b(const UINT8 *sec0, UINT8 vec) __banked;
UINT8  cht_analyze_irq_vec_b(const UINT8 *sec0, UINT8 vec, UINT8 *out_tail, UINT8 allow_inline_splice) __banked;
UINT16 cht_find_bank0_gap_b(UINT16 need_len, const UINT8 *sec0_buf) __banked;
UINT16 cht_probe_split_t2_b(const UINT8 *sec0, UINT8 hook_vec, UINT8 tlen, const UINT8 *tail, UINT8 *out_sp1, UINT8 *out_sp2, UINT8 *tmp512) __banked;
UINT8  cht_apply_split_t2_b(UINT16 split_pgo, UINT8 cht_bank, UINT8 code_hi, UINT8 fp_mode, UINT16 fp_a1, UINT16 fp_a2, const UINT8 *tail, UINT8 use_b256) __banked;

#endif /* CHEAT_PRIV_H */
