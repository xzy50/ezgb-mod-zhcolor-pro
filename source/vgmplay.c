/* ============================================================================
   vgmplay.c  -  Bank 62 Native Game Boy / Game Boy Color (.VGM) Hardware Player
                 - Direct SM83 APU Register Stream (`0xB3 aa dd`, `$FF10..$FF3F`)
                 - 72 KB Three-Tier Zero-SD-Read RAM Cache (`SRAM 4..7` + `SVBK 6..7`
                   + `SRAM 26..29`) + Single-Block `0x01` Sector Streamer for >72 KB
                 - Seamless Hardware `loop_offset` Jump in Single-Loop Mode
                 - Real-Time 4-Channel Pitch, Hardware Envelope, Sweep, Wave-RAM
                   Amplitude & CH4 3-Band Percussion Analyzer Driving All 6 `SE`
                   60.0 fps Visualizers + 100% Calm Baseline on Pause
                 - 30-Frame (`22,150`-Sample) Look-Ahead Shadow Stream Driving
                   Style 5 Falling-Note Piano Roll with Zero Lag
                 - Seamless `UP / DOWN` Cross-Playlist Switching with `.MID`
   ========================================================================== */

#include <gb/gb.h>
#include <string.h>

#pragma bank 62

#include "ezgb_hw.h"
#include "main.h"
#include "ff.h"
#include "Bank_fun.h"
#include "ezcfg.h"
#include "ui_zh.h"
#include "zh_str.h"
#include "wavplay.h"
#include "wavplay_viz.h"
#include "midplay.h"
#include "vgmplay.h"
#include "theme_wp.h"
#include "v8_hub_wp.h"

extern UINT16 game_folder_total;
extern UINT8  SD_buffer[0x200];
extern FIL    gfil;
extern FM_FILE_FS *pFilename_buffer;
extern TCHAR  currentpath[MAX_path_len];
extern TCHAR  currentpath_temp[MAX_path_len];
extern UINT8  s4_page_buf[1808];
extern UINT8  s6_scan_media;
extern void   s4_card_toast(const UINT8 *line1, const UINT8 *line2) __banked;

extern UINT8  wav_is_midi_mode;
extern UINT8  music_chain_req;
extern UINT16 music_chain_idx;

#define VGM_RAM_TIER0    32768UL  /* SRAM Banks 4..7   (32 KB) */
#define VGM_RAM_TIER1    40960UL  /* + SVBK Banks 6..7 (40 KB) */
#define VGM_RAM_TIER2    73728UL  /* + SRAM Banks 26..29 (72 KB when folder <= 256) */
#define VGM_SRAM_BANK    13U      /* 0xA000..0xA0FF Main 256B win, 0xA100..0xA1FF Lookahead 256B win, 0xA200 state */

typedef struct {
	UINT32 cur;
	UINT32 end;
	UINT32 loop_pos;
	UINT32 wait_smp;
	UINT32 win_base;
	UINT16 win_len;
	UINT16 win_idx;
	UINT8  frac_q8;
	UINT8  done;
} vgm_strm_t;

typedef struct {
	UINT16 freq[3];      /* CH1, CH2, CH3 11-bit hardware frequency (0..2047) */
	UINT8  vol[4];       /* CH1..CH4 instantaneous 0..15 envelope volume */
	UINT8  env_init[4];  /* NR12/22/42 initial volume (0..15) */
	UINT8  env_dir[4];   /* NR12/22/42 envelope direction (0=down, 1=up) */
	UINT8  env_per[4];   /* NR12/22/42 period (0..7) */
	UINT8  env_cnt[4];   /* 64 Hz envelope divider counter */
	UINT8  dac_on[4];    /* Channel DAC power flag */
	UINT8  active[4];    /* Channel active trigger flag */
	UINT8  len_en[4];    /* NRx4 bit 6 length counter enable */
	UINT16 len_cnt[4];   /* Remaining length steps (CH3 up to 256, others 64) */
	UINT8  swp_per;      /* CH1 NR10 sweep period */
	UINT8  swp_cnt;      /* CH1 sweep counter */
	UINT8  swp_neg;      /* CH1 sweep negate */
	UINT8  swp_sh;       /* CH1 sweep shift */
	UINT8  nr32_lvl;     /* CH3 output level code (0..3) */
	UINT8  wave_amp;     /* Peak-to-peak amplitude across $FF30..$FF3F (0..15) */
	UINT8  wave_ram[16]; /* Shadow Wave RAM $FF30..$FF3F */
	UINT8  nr43;         /* CH4 noise clock shift / width / divisor */
	UINT8  drm_band;     /* 0=Kick, 1=Snare/Tom, 2=Hi-Hat */
	UINT8  drm_env;      /* Transient drum visual punch */
	UINT8  nr50;         /* Master volume shadow */
	UINT8  nr51;         /* Stereo panning shadow */
	UINT8  nr52_on;      /* Master APU power (NR52 bit 7) */
} vgm_apu_t;

typedef struct {
	vgm_strm_t main_s;
	vgm_strm_t la_s;
	vgm_apu_t  apu;
	vgm_apu_t  la_apu;
	UINT32     file_sz;
	UINT32     data_start;
	UINT32     data_end;
	UINT32     loop_pos;
	UINT32     total_samples;
	UINT32     loop_samples;
	UINT16     total_sec;
	UINT16     total_frames;
	UINT16     intro_frames;
	UINT16     elapsed_frames;
	UINT8      in_ram;
	UINT8      bars_smooth[16];
	UINT8      title[48];
} vgm_ctx_t;

static UINT8 __at(0xA000) vgm_main_win_sram[256];
static UINT8 __at(0xA100) vgm_la_win_sram[256];
static vgm_ctx_t __at(0xA200) vgm_ctx_sram;
#define VMAIN_WIN   (vgm_main_win_sram)
#define VLA_WIN     (vgm_la_win_sram)
#define VCTX        (&vgm_ctx_sram)

static const UINT8 VGM_D_LO[128] = {
	 96U, 107U, 107U, 107U, 107U, 107U, 107U, 107U, 107U, 107U, 107U, 107U, 107U, 107U, 107U, 107U,
	107U, 107U, 107U, 107U, 107U, 107U, 107U, 107U, 107U, 107U, 107U, 107U, 107U, 107U, 107U, 107U,
	107U, 107U, 107U, 106U, 106U, 105U, 105U, 104U, 104U, 103U, 103U, 103U, 102U, 102U, 101U, 101U,
	101U, 100U, 100U, 100U,  99U,  99U,  99U,  98U,  98U,  98U,  97U,  97U,  97U,  96U,  96U,  96U,
	 96U,  95U,  95U,  95U,  95U,  94U,  94U,  94U,  94U,  93U,  93U,  93U,  93U,  92U,  92U,  92U,
	 92U,  92U,  91U,  91U,  91U,  91U,  91U,  90U,  90U,  90U,  90U,  90U,  89U,  89U,  89U,  89U,
	 89U,  88U,  88U,  88U,  88U,  88U,  88U,  87U,  87U,  87U,  87U,  87U,  87U,  86U,  86U,  86U,
	 86U,  86U,  86U,  85U,  85U,  85U,  85U,  85U,  85U,  85U,  84U,  84U,  84U,  84U,  84U,  84U
};

static const UINT8 VGM_D_HI[481] = {
	 84U,  83U,  83U,  82U,  82U,  81U,  81U,  80U,  80U,  79U,  79U,  79U,  78U,  78U,  77U,  77U,
	 77U,  76U,  76U,  76U,  75U,  75U,  75U,  74U,  74U,  74U,  73U,  73U,  73U,  72U,  72U,  72U,
	 72U,  71U,  71U,  71U,  71U,  70U,  70U,  70U,  70U,  69U,  69U,  69U,  69U,  68U,  68U,  68U,
	 68U,  68U,  67U,  67U,  67U,  67U,  67U,  66U,  66U,  66U,  66U,  66U,  65U,  65U,  65U,  65U,
	 65U,  64U,  64U,  64U,  64U,  64U,  64U,  63U,  63U,  63U,  63U,  63U,  63U,  62U,  62U,  62U,
	 62U,  62U,  62U,  61U,  61U,  61U,  61U,  61U,  61U,  61U,  60U,  60U,  60U,  60U,  60U,  60U,
	 60U,  59U,  59U,  59U,  59U,  59U,  59U,  59U,  59U,  58U,  58U,  58U,  58U,  58U,  58U,  58U,
	 58U,  57U,  57U,  57U,  57U,  57U,  57U,  57U,  57U,  57U,  56U,  56U,  56U,  56U,  56U,  56U,
	 56U,  56U,  56U,  55U,  55U,  55U,  55U,  55U,  55U,  55U,  55U,  55U,  55U,  54U,  54U,  54U,
	 54U,  54U,  54U,  54U,  54U,  54U,  54U,  53U,  53U,  53U,  53U,  53U,  53U,  53U,  53U,  53U,
	 53U,  53U,  52U,  52U,  52U,  52U,  52U,  52U,  52U,  52U,  52U,  52U,  52U,  51U,  51U,  51U,
	 51U,  51U,  51U,  51U,  51U,  51U,  51U,  51U,  51U,  50U,  50U,  50U,  50U,  50U,  50U,  50U,
	 50U,  50U,  50U,  50U,  50U,  50U,  49U,  49U,  49U,  49U,  49U,  49U,  49U,  49U,  49U,  49U,
	 49U,  49U,  49U,  49U,  48U,  48U,  48U,  48U,  48U,  48U,  48U,  48U,  48U,  48U,  48U,  48U,
	 48U,  48U,  47U,  47U,  47U,  47U,  47U,  47U,  47U,  47U,  47U,  47U,  47U,  47U,  47U,  47U,
	 47U,  47U,  46U,  46U,  46U,  46U,  46U,  46U,  46U,  46U,  46U,  46U,  46U,  46U,  46U,  46U,
	 46U,  46U,  45U,  45U,  45U,  45U,  45U,  45U,  45U,  45U,  45U,  45U,  45U,  45U,  45U,  45U,
	 45U,  45U,  45U,  44U,  44U,  44U,  44U,  44U,  44U,  44U,  44U,  44U,  44U,  44U,  44U,  44U,
	 44U,  44U,  44U,  44U,  44U,  43U,  43U,  43U,  43U,  43U,  43U,  43U,  43U,  43U,  43U,  43U,
	 43U,  43U,  43U,  43U,  43U,  43U,  43U,  43U,  43U,  42U,  42U,  42U,  42U,  42U,  42U,  42U,
	 42U,  42U,  42U,  42U,  42U,  42U,  42U,  42U,  42U,  42U,  42U,  42U,  42U,  41U,  41U,  41U,
	 41U,  41U,  41U,  41U,  41U,  41U,  41U,  41U,  41U,  41U,  41U,  41U,  41U,  41U,  41U,  41U,
	 41U,  41U,  41U,  40U,  40U,  40U,  40U,  40U,  40U,  40U,  40U,  40U,  40U,  40U,  40U,  40U,
	 40U,  40U,  40U,  40U,  40U,  40U,  40U,  40U,  40U,  40U,  39U,  39U,  39U,  39U,  39U,  39U,
	 39U,  39U,  39U,  39U,  39U,  39U,  39U,  39U,  39U,  39U,  39U,  39U,  39U,  39U,  39U,  39U,
	 39U,  39U,  38U,  38U,  38U,  38U,  38U,  38U,  38U,  38U,  38U,  38U,  38U,  38U,  38U,  38U,
	 38U,  38U,  38U,  38U,  38U,  38U,  38U,  38U,  38U,  38U,  38U,  38U,  37U,  37U,  37U,  37U,
	 37U,  37U,  37U,  37U,  37U,  37U,  37U,  37U,  37U,  37U,  37U,  37U,  37U,  37U,  37U,  37U,
	 37U,  37U,  37U,  37U,  37U,  37U,  37U,  36U,  36U,  36U,  36U,  36U,  36U,  36U,  36U,  36U,
	 36U,  36U,  36U,  36U,  36U,  36U,  36U,  36U,  36U,  36U,  36U,  36U,  36U,  36U,  36U,  36U,
	 36U
};

static const UINT8 VGM_C30_M[30] = {
	0U, 0x80U, 1U, 0x81U, 2U, 3U, 0x82U, 4U, 0x83U, 5U, 0x84U, 6U,
	7U, 0x85U, 8U, 0x86U, 9U, 10U, 0x87U, 11U, 0x88U, 12U, 0x89U, 13U,
	14U, 0x8AU, 15U, 0x8BU, 16U, 17U
};

static const UINT16 VGM_BM16[12] = {
	0x0001U, 0x0002U, 0x0004U, 0x0008U, 0x0010U, 0x0020U,
	0x0040U, 0x0080U, 0x0100U, 0x0200U, 0x0400U, 0x0800U
};
static const UINT32 VGM_WM32[18] = {
	0x00000001UL, 0x00000002UL, 0x00000004UL, 0x00000008UL, 0x00000010UL, 0x00000020UL,
	0x00000040UL, 0x00000080UL, 0x00000100UL, 0x00000200UL, 0x00000400UL, 0x00000800UL,
	0x00001000UL, 0x00002000UL, 0x00004000UL, 0x00008000UL, 0x00010000UL, 0x00020000UL
};

static void vgm_out_ff10(UINT8 aa, UINT8 dd) __naked
{
	(void)aa; (void)dd;
	__asm
	add	a, #0x10
	ld	c, a
	ld	a, e
	ldh	(c), a
	ret
	__endasm;
}

static void vgm_map_sram(void)
{
	HW_BANK = VGM_SRAM_BANK;
	hw_set_page(A000Address_SRAM);
}

static void vgm_unmap_tf(void)
{
	HW_BANK = 0U;
	hw_set_page(A000Address_TF);
}

static UINT32 vgm_rd_u32(const UINT8 *p)
{
	return (UINT32)p[0] | ((UINT32)p[1] << 8) | ((UINT32)p[2] << 16) | ((UINT32)p[3] << 24);
}

/* Micro-sliced 512B copy from Bank-0 SD_buffer into CGB SVBK 6..7 (8B per di..ei slice -> 0 STAT jitter!) */
static void vgm_svbk_push512(UINT8 bank, UINT8 *dst_d000) __naked
{
	(void)bank;
	(void)dst_d000;
	__asm
	push	bc
	ld	b, a
	ld	hl, #_SD_buffer
	ld	c, #64
00001$:
	di
	ld	a, b
	ldh	(0x70), a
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
	ld	a, #0x01
	ldh	(0x70), a
	ei
	dec	c
	jr	NZ, 00001$
	pop	bc
	ret
	__endasm;
}

static void vgm_svbk_pull256(UINT8 bank, const UINT8 *src_d000) __naked
{
	(void)bank;
	(void)src_d000;
	__asm
	push	bc
	ld	b, a
	ld	l, e
	ld	h, d
	ld	de, #_SD_buffer
	ld	c, #32
00001$:
	di
	ld	a, b
	ldh	(0x70), a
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
	ld	a, #0x01
	ldh	(0x70), a
	ei
	dec	c
	jr	NZ, 00001$
	pop	bc
	ret
	__endasm;
}

UINT8 vgm_is_vgm_name(const char *nm) __banked
{
	UINT8 n = (UINT8)strlen(nm);
	if (n > 4U && nm[n - 4U] == '.')
	{
		UINT8 c1 = (UINT8)(nm[n - 3U] & 0xDFU);
		UINT8 c2 = (UINT8)(nm[n - 2U] & 0xDFU);
		UINT8 c3 = (UINT8)(nm[n - 1U] & 0xDFU);
		if (c1 == 'V' && c2 == 'G' && c3 == 'M')
			return 1U;
	}
	return 0U;
}

/* Fill 256B stream window (`is_la`: 0=VMAIN_WIN, 1=VLA_WIN) starting at `fpos` */
static UINT16 vgm_fill_win256(UINT8 is_la, UINT32 fpos)
{
	UINT32 dend, rem;
	UINT16 to_rd, got = 0U;
	UINT8  in_ram;
	vgm_strm_t *st;

	vgm_map_sram();
	st     = is_la ? &VCTX->la_s : &VCTX->main_s;
	dend   = st->end;
	in_ram = VCTX->in_ram;
	vgm_unmap_tf();

	if (fpos >= dend) return 0U;
	rem   = dend - fpos;
	to_rd = (rem >= 256UL) ? 256U : (UINT16)rem;

	if (in_ram)
	{
		UINT16 done = 0U;
		while (done < to_rd)
		{
			UINT32 p = fpos + (UINT32)done;
			UINT16 chunk;
			if (p < VGM_RAM_TIER0 || p >= VGM_RAM_TIER1)
			{
				UINT8  sbk  = (p < VGM_RAM_TIER0) ? (UINT8)(4U + (UINT8)(p >> 13))
				                                  : (UINT8)(26U + (UINT8)((p - VGM_RAM_TIER1) >> 13));
				UINT16 soff = (UINT16)(p & 0x1FFFU);
				chunk = (UINT16)(8192U - soff);
				if (p < VGM_RAM_TIER0 && (p + (UINT32)chunk) > VGM_RAM_TIER0)
					chunk = (UINT16)(VGM_RAM_TIER0 - p);
				if (chunk > (UINT16)(to_rd - done)) chunk = (UINT16)(to_rd - done);
				HW_BANK = sbk;
				hw_set_page(A000Address_SRAM);
				memcpy(SD_buffer, (const UINT8 *)(0xA000U + soff), chunk);
				vgm_map_sram();
				memcpy((is_la ? VLA_WIN : VMAIN_WIN) + done, SD_buffer, chunk);
			}
			else
			{
				UINT32 sp        = p - VGM_RAM_TIER0;
				UINT8  bk        = (UINT8)(6U + (UINT8)(sp >> 12));
				UINT16 off_in_bk = (UINT16)(sp & 0x0FFFU);
				UINT16 base_off  = (off_in_bk > 3840U) ? 3840U : off_in_bk;
				chunk = (UINT16)(4096U - off_in_bk);
				if (chunk > (UINT16)(to_rd - done)) chunk = (UINT16)(to_rd - done);
				if (chunk > 256U) chunk = 256U;
				if ((UINT16)((off_in_bk - base_off) + chunk) > 256U)
					chunk = (UINT16)(256U - (off_in_bk - base_off));
				vgm_svbk_pull256(bk, (const UINT8 *)(0xD000U + base_off));
				vgm_map_sram();
				memcpy((is_la ? VLA_WIN : VMAIN_WIN) + done, SD_buffer + (off_in_bk - base_off), chunk);
			}
			vgm_unmap_tf();
			done = (UINT16)(done + chunk);
		}
		got = to_rd;
	}
	else
	{
		HW_BANK = 0U;
		hw_set_page(A000Address_TF);
		if (gfil.fptr != fpos)
			f_lseek_bank(&gfil, fpos);
		if (f_read_bank(&gfil, SD_buffer, to_rd, &got) != FR_OK || got == 0U)
			return 0U;
		vgm_map_sram();
		memcpy(is_la ? VLA_WIN : VMAIN_WIN, SD_buffer, got);
		vgm_unmap_tf();
	}

	vgm_map_sram();
	st           = is_la ? &VCTX->la_s : &VCTX->main_s;
	st->cur      = fpos;
	st->win_base = fpos;
	st->win_len  = got;
	st->win_idx  = 0U;
	vgm_unmap_tf();
	return got;
}

/* Called WITH SRAM Bank 13 MAPPED; returns WITH SRAM Bank 13 MAPPED */
static UINT8 vgm_next_u8_sram(vgm_strm_t *st, const UINT8 *win, UINT8 is_la)
{
	UINT32 fpos;
	if (st->win_idx < st->win_len)
		return win[st->win_idx++];
	fpos = (st->win_len != 0U) ? (st->win_base + (UINT32)st->win_len) : st->cur;
	if (fpos >= st->end)
	{
		st->done = 1U;
		return 0x66U;
	}
	vgm_unmap_tf();
	if (!vgm_fill_win256(is_la, fpos))
	{
		vgm_map_sram();
		st->done = 1U;
		return 0x66U;
	}
	vgm_map_sram();
	st->win_idx = 1U;
	return win[0];
}

static void vgm_skip_sram(vgm_strm_t *st, UINT32 len)
{
	UINT16 rem = (st->win_idx < st->win_len) ? (UINT16)(st->win_len - st->win_idx) : 0U;
	if ((UINT32)rem >= len)
	{
		st->win_idx = (UINT16)(st->win_idx + (UINT16)len);
		return;
	}
	st->cur     = st->win_base + (UINT32)st->win_idx + len;
	st->win_len = 0U;
	st->win_idx = 0U;
	if (st->cur >= st->end)
		st->done = 1U;
}

static UINT8 vgm_freq_to_note(UINT16 freq11, UINT8 is_ch3)
{
	UINT16 d;
	UINT8  note;
	if (freq11 >= 2047U) d = 1U;
	else                 d = (UINT16)(2048U - freq11);
	if (d < 128U) note = VGM_D_LO[d];
	else          note = VGM_D_HI[(UINT16)((d - 128U) >> 2)];
	if (is_ch3 && note >= 12U)
		note = (UINT8)(note - 12U);
	return note;
}

static void vgm_apu_reset_sram(vgm_apu_t *a)
{
	memset(a, 0, sizeof(vgm_apu_t));
	a->nr50     = 0x77U;
	a->nr51     = 0xFFU;
	a->nr52_on  = 1U;
	a->wave_amp = 15U;
}

/* Update shadow APU state (and real hardware APU registers when `hw_write != 0`)!
   Called WITH SRAM Bank 13 MAPPED! */
static void vgm_apu_write_sram(vgm_apu_t *a, UINT8 aa, UINT8 dd, UINT8 hw_write)
{
	if (aa >= 0x30U) return;

	if (hw_write)
		vgm_out_ff10(aa, dd);

	if (aa == 0x16U) /* NR52 ($FF26) */
	{
		if (!(dd & 0x80U))
		{
			UINT8 w_bak[16];
			memcpy(w_bak, a->wave_ram, 16U);
			memset(a, 0, sizeof(vgm_apu_t));
			memcpy(a->wave_ram, w_bak, 16U);
			a->wave_amp = 15U;
		}
		else
		{
			a->nr52_on = 1U;
		}
		return;
	}

	if (aa >= 0x20U) /* Wave RAM $FF30..$FF3F */
	{
		UINT8 idx = (UINT8)(aa - 0x20U);
		UINT8 i, lo = 15U, hi = 0U;
		a->wave_ram[idx] = dd;
		for (i = 0U; i < 16U; i++)
		{
			UINT8 b  = a->wave_ram[i];
			UINT8 n0 = (UINT8)(b >> 4);
			UINT8 n1 = (UINT8)(b & 0x0FU);
			if (n0 < lo) lo = n0;
			if (n0 > hi) hi = n0;
			if (n1 < lo) lo = n1;
			if (n1 > hi) hi = n1;
		}
		a->wave_amp = (hi >= lo) ? (UINT8)(hi - lo) : 0U;
		return;
	}

	if (!a->nr52_on) return;

	switch (aa)
	{
	case 0x00U: /* NR10 Sweep */
		a->swp_per = (UINT8)((dd >> 4) & 0x07U);
		a->swp_neg = (UINT8)((dd >> 3) & 0x01U);
		a->swp_sh  = (UINT8)(dd & 0x07U);
		a->swp_cnt = a->swp_per;
		break;
	case 0x01U: /* NR11 Length */
		a->len_cnt[0] = (UINT16)(64U - (dd & 0x3FU));
		break;
	case 0x02U: /* NR12 Envelope */
		a->env_init[0] = (UINT8)(dd >> 4);
		a->env_dir[0]  = (UINT8)((dd >> 3) & 1U);
		a->env_per[0]  = (UINT8)(dd & 7U);
		a->dac_on[0]   = (dd & 0xF8U) ? 1U : 0U;
		if (!a->dac_on[0]) { a->active[0] = 0U; a->vol[0] = 0U; }
		break;
	case 0x03U: /* NR13 Freq lo */
		a->freq[0] = (UINT16)((a->freq[0] & 0x0700U) | (UINT16)dd);
		break;
	case 0x04U: /* NR14 Freq hi + Trigger */
		a->freq[0]   = (UINT16)((a->freq[0] & 0x00FFU) | ((UINT16)(dd & 0x07U) << 8));
		a->len_en[0] = (dd & 0x40U) ? 1U : 0U;
		if (dd & 0x80U)
		{
			if (a->len_cnt[0] == 0U) a->len_cnt[0] = 64U;
			a->vol[0]     = a->env_init[0];
			a->env_cnt[0] = 0U;
			a->swp_cnt    = a->swp_per;
			a->active[0]  = a->dac_on[0];
		}
		break;

	case 0x06U: /* NR21 Length */
		a->len_cnt[1] = (UINT16)(64U - (dd & 0x3FU));
		break;
	case 0x07U: /* NR22 Envelope */
		a->env_init[1] = (UINT8)(dd >> 4);
		a->env_dir[1]  = (UINT8)((dd >> 3) & 1U);
		a->env_per[1]  = (UINT8)(dd & 7U);
		a->dac_on[1]   = (dd & 0xF8U) ? 1U : 0U;
		if (!a->dac_on[1]) { a->active[1] = 0U; a->vol[1] = 0U; }
		break;
	case 0x08U: /* NR23 Freq lo */
		a->freq[1] = (UINT16)((a->freq[1] & 0x0700U) | (UINT16)dd);
		break;
	case 0x09U: /* NR24 Freq hi + Trigger */
		a->freq[1]   = (UINT16)((a->freq[1] & 0x00FFU) | ((UINT16)(dd & 0x07U) << 8));
		a->len_en[1] = (dd & 0x40U) ? 1U : 0U;
		if (dd & 0x80U)
		{
			if (a->len_cnt[1] == 0U) a->len_cnt[1] = 64U;
			a->vol[1]     = a->env_init[1];
			a->env_cnt[1] = 0U;
			a->active[1]  = a->dac_on[1];
		}
		break;

	case 0x0AU: /* NR30 Wave DAC */
		a->dac_on[2] = (dd & 0x80U) ? 1U : 0U;
		if (!a->dac_on[2]) { a->active[2] = 0U; a->vol[2] = 0U; }
		break;
	case 0x0BU: /* NR31 Wave Length */
		a->len_cnt[2] = (UINT16)(256U - (UINT16)dd);
		break;
	case 0x0CU: /* NR32 Wave Output Level */
		a->nr32_lvl = (UINT8)((dd >> 5) & 0x03U);
		break;
	case 0x0DU: /* NR33 Wave Freq lo */
		a->freq[2] = (UINT16)((a->freq[2] & 0x0700U) | (UINT16)dd);
		break;
	case 0x0EU: /* NR34 Wave Freq hi + Trigger */
		a->freq[2]   = (UINT16)((a->freq[2] & 0x00FFU) | ((UINT16)(dd & 0x07U) << 8));
		a->len_en[2] = (dd & 0x40U) ? 1U : 0U;
		if (dd & 0x80U)
		{
			if (a->len_cnt[2] == 0U) a->len_cnt[2] = 256U;
			a->active[2] = a->dac_on[2];
		}
		break;

	case 0x10U: /* NR41 Noise Length */
		a->len_cnt[3] = (UINT16)(64U - (dd & 0x3FU));
		break;
	case 0x11U: /* NR42 Noise Envelope */
		a->env_init[3] = (UINT8)(dd >> 4);
		a->env_dir[3]  = (UINT8)((dd >> 3) & 1U);
		a->env_per[3]  = (UINT8)(dd & 7U);
		a->dac_on[3]   = (dd & 0xF8U) ? 1U : 0U;
		if (!a->dac_on[3]) { a->active[3] = 0U; a->vol[3] = 0U; }
		break;
	case 0x12U: /* NR43 Noise Polynomial */
		a->nr43 = dd;
		{
			UINT8 sh = (UINT8)(dd >> 4);
			if (sh >= 6U)                      a->drm_band = 0U; /* Bass Kick */
			else if (sh >= 3U || (dd & 0x08U)) a->drm_band = 1U; /* Snare / Tom */
			else                               a->drm_band = 2U; /* Hi-Hat / Cymbal */
		}
		break;
	case 0x13U: /* NR44 Noise Trigger */
		a->len_en[3] = (dd & 0x40U) ? 1U : 0U;
		if (dd & 0x80U)
		{
			if (a->len_cnt[3] == 0U) a->len_cnt[3] = 64U;
			a->vol[3]     = a->env_init[3];
			a->env_cnt[3] = 0U;
			a->active[3]  = a->dac_on[3];
			if (a->dac_on[3])
				a->drm_env = a->env_init[3];
		}
		break;

	case 0x14U: /* NR50 Master Volume */
		a->nr50 = dd;
		break;
	case 0x15U: /* NR51 Stereo Panning */
		a->nr51 = dd;
		break;
	default:
		break;
	}
}

/* Advance 1 frame (60 Hz) of hardware length counters, envelopes & CH1 sweep on `a` (SRAM mapped) */
static void vgm_apu_tick_frame_sram(vgm_apu_t *a)
{
	UINT8 c;
	static const UINT8 w_lvl_gain[4] = { 0U, 15U, 9U, 5U };

	for (c = 0U; c < 4U; c++)
	{
		if (!a->active[c]) { a->vol[c] = 0U; continue; }
		if (a->len_en[c] && a->len_cnt[c] != 0U)
		{
			if (a->len_cnt[c] <= 4U)
			{
				a->len_cnt[c] = 0U;
				a->active[c]  = 0U;
				a->vol[c]     = 0U;
				continue;
			}
			a->len_cnt[c] = (UINT16)(a->len_cnt[c] - 4U);
		}
		if (c != 2U && a->env_per[c] != 0U)
		{
			a->env_cnt[c]++;
			if (a->env_cnt[c] >= a->env_per[c])
			{
				a->env_cnt[c] = 0U;
				if (a->env_dir[c])
				{
					if (a->vol[c] < 15U) a->vol[c]++;
				}
				else
				{
					if (a->vol[c] != 0U) a->vol[c]--;
				}
			}
		}
	}

	/* CH1 frequency sweep (~128 Hz -> 2 steps per 60 Hz frame) */
	if (a->active[0] && a->swp_per != 0U && a->swp_sh != 0U)
	{
		UINT8 stp;
		for (stp = 0U; stp < 2U; stp++)
		{
			if (a->swp_cnt != 0U) a->swp_cnt--;
			if (a->swp_cnt == 0U)
			{
				UINT16 df = (UINT16)(a->freq[0] >> a->swp_sh);
				a->swp_cnt = a->swp_per;
				if (a->swp_neg)
				{
					a->freq[0] = (a->freq[0] > df) ? (UINT16)(a->freq[0] - df) : 0U;
				}
				else
				{
					UINT16 nf = (UINT16)(a->freq[0] + df);
					if (nf > 2047U) { a->active[0] = 0U; a->vol[0] = 0U; break; }
					a->freq[0] = nf;
				}
			}
		}
	}

	/* Effective CH3 Wave volume scaled by Wave RAM peak-to-peak amplitude */
	if (a->active[2] && a->dac_on[2])
	{
		UINT8 g = w_lvl_gain[a->nr32_lvl & 3U];
		a->vol[2] = (UINT8)(((UINT16)g * (UINT16)(a->wave_amp + 1U)) >> 4);
	}
	else
	{
		a->vol[2] = 0U;
	}

	if (a->drm_env > 2U) a->drm_env = (UINT8)(a->drm_env - 2U);
	else                 a->drm_env = 0U;
}

/* Advance `vbls` VBlank frames (738.3516 samples/VBlank = 44,100 Hz @ 59.7275 Hz) on stream `is_la` */
static void vgm_advance_vblanks(UINT8 is_la, UINT8 vbls, UINT8 allow_loop)
{
	vgm_strm_t  *st;
	vgm_apu_t   *ap;
	const UINT8 *win;
	UINT32       budget;
	UINT16       guard = 0U;

	if (vbls == 0U) return;

	vgm_map_sram();
	st  = is_la ? &VCTX->la_s   : &VCTX->main_s;
	ap  = is_la ? &VCTX->la_apu : &VCTX->apu;
	win = is_la ? VLA_WIN       : VMAIN_WIN;

	if (st->done)
	{
		vgm_unmap_tf();
		return;
	}

	{
		UINT16 f_acc = (UINT16)st->frac_q8 + (UINT16)((UINT16)90U * (UINT16)vbls);
		st->frac_q8  = (UINT8)(f_acc & 0xFFU);
		budget       = (UINT32)((UINT32)738UL * (UINT32)vbls) + (UINT32)(f_acc >> 8);
	}

	while (budget != 0UL && !st->done)
	{
		if (st->wait_smp != 0UL)
		{
			if (st->wait_smp >= budget)
			{
				st->wait_smp -= budget;
				budget = 0UL;
				break;
			}
			budget      -= st->wait_smp;
			st->wait_smp = 0UL;
		}

		while (st->wait_smp == 0UL && !st->done)
		{
			UINT8 op = vgm_next_u8_sram(st, win, is_la);
			if (op == 0xB3U)
			{
				UINT8 aa = vgm_next_u8_sram(st, win, is_la);
				UINT8 dd = vgm_next_u8_sram(st, win, is_la);
				vgm_apu_write_sram(ap, aa, dd, (UINT8)(!is_la));
			}
			else if (op == 0x62U)
			{
				st->wait_smp = 735UL;
			}
			else if (op == 0x63U)
			{
				st->wait_smp = 882UL;
			}
			else if (op == 0x61U)
			{
				UINT8 lo = vgm_next_u8_sram(st, win, is_la);
				UINT8 hi = vgm_next_u8_sram(st, win, is_la);
				st->wait_smp = (UINT32)((UINT16)lo | ((UINT16)hi << 8));
			}
			else if ((op & 0xF0U) == 0x70U)
			{
				st->wait_smp = (UINT32)((op & 0x0FU) + 1U);
			}
			else if (op == 0x66U)
			{
				if (allow_loop && st->loop_pos != 0UL && st->loop_pos < st->end)
				{
					UINT32 lp = st->loop_pos;
					vgm_unmap_tf();
					if (vgm_fill_win256(is_la, lp))
					{
						vgm_map_sram();
						if (!is_la)
							VCTX->elapsed_frames = VCTX->intro_frames;
						continue;
					}
					vgm_map_sram();
				}
				st->done = 1U;
				break;
			}
			else if (op == 0x67U)
			{
				UINT8 d0, d1, s0, s1, s2, s3;
				UINT32 blk_sz;
				d0 = vgm_next_u8_sram(st, win, is_la);
				d1 = vgm_next_u8_sram(st, win, is_la);
				(void)d0; (void)d1;
				s0 = vgm_next_u8_sram(st, win, is_la);
				s1 = vgm_next_u8_sram(st, win, is_la);
				s2 = vgm_next_u8_sram(st, win, is_la);
				s3 = vgm_next_u8_sram(st, win, is_la);
				blk_sz = (UINT32)s0 | ((UINT32)s1 << 8) | ((UINT32)s2 << 16) | ((UINT32)s3 << 24);
				vgm_skip_sram(st, blk_sz);
			}
			else if (op == 0x68U)
			{
				vgm_skip_sram(st, 11UL);
			}
			else if ((op & 0xF0U) == 0x80U)
			{
				st->wait_smp = (UINT32)(op & 0x0FU);
			}
			else if (op == 0x4FU || op == 0x50U || (op >= 0x30U && op <= 0x3FU) || op == 0x94U)
			{
				vgm_skip_sram(st, 1UL);
			}
			else if ((op >= 0x40U && op <= 0x4EU) || (op >= 0x51U && op <= 0x5FU) || (op >= 0xA0U && op <= 0xBFU))
			{
				vgm_skip_sram(st, 2UL);
			}
			else if (op >= 0xC0U && op <= 0xDFU)
			{
				vgm_skip_sram(st, 3UL);
			}
			else if ((op >= 0xE0U) || op == 0x90U || op == 0x91U || op == 0x95U)
			{
				vgm_skip_sram(st, 4UL);
			}
			else if (op == 0x92U)
			{
				vgm_skip_sram(st, 5UL);
			}
			else if (op == 0x93U)
			{
				vgm_skip_sram(st, 10UL);
			}

			if (++guard >= 2048U)
				break;
		}
		if (guard >= 2048U) break;
	}

	vgm_unmap_tf();
}

/* Compute smoothed 16-band spectrum bars from live APU state (1 frame tick) */
static void vgm_tick_bars_60hz(UINT8 *out_bars16)
{
	UINT8 tgt[16];
	UINT8 c, i;

	vgm_map_sram();
	vgm_apu_tick_frame_sram(&VCTX->apu);

	if (!out_bars16)
	{
		vgm_unmap_tf();
		return;
	}

	memset(tgt, 1U, 16U);

	for (c = 0U; c < 3U; c++)
	{
		UINT8 v = VCTX->apu.vol[c];
		UINT8 pan_mask = (UINT8)(0x11U << c);
		if (v == 0U || !VCTX->apu.active[c] || !(VCTX->apu.nr51 & pan_mask))
			continue;
		{
			UINT8 note = vgm_freq_to_note(VCTX->apu.freq[c], (UINT8)(c == 2U));
			UINT8 bin;
			UINT8 h = (UINT8)(3U + (((UINT16)v * 24U) >> 4));
			if (h > 28U) h = 28U;
			if (note <= 40U)      bin = 1U;
			else if (note >= 88U) bin = 13U;
			else                  bin = (UINT8)(1U + ((UINT8)(note - 40U) >> 2));
			if (h > tgt[bin]) tgt[bin] = h;
			if (bin > 0U)
			{
				UINT8 hl = (UINT8)((h * 3U) >> 2);
				if (hl > tgt[(UINT8)(bin - 1U)]) tgt[(UINT8)(bin - 1U)] = hl;
			}
			if (bin < 15U)
			{
				UINT8 hr = (UINT8)((h * 3U) >> 2);
				if (hr > tgt[(UINT8)(bin + 1U)]) tgt[(UINT8)(bin + 1U)] = hr;
			}
		}
	}

	/* CH4 Percussion energy across Low/Mid/High spectrum bands */
	{
		UINT8 nv = VCTX->apu.vol[3];
		if (VCTX->apu.drm_env > nv) nv = VCTX->apu.drm_env;
		if (nv != 0U && (VCTX->apu.nr51 & 0x88U))
		{
			UINT8 dh = (UINT8)(4U + (((UINT16)nv * 23U) >> 4));
			if (dh > 27U) dh = 27U;
			if (VCTX->apu.drm_band == 0U)
			{
				if (dh > tgt[0]) tgt[0] = dh;
				if ((UINT8)(dh - 2U) > tgt[1]) tgt[1] = (UINT8)(dh - 2U);
				if ((UINT8)(dh >> 1) > tgt[2]) tgt[2] = (UINT8)(dh >> 1);
			}
			else if (VCTX->apu.drm_band == 1U)
			{
				if (dh > tgt[6]) tgt[6] = dh;
				if ((UINT8)(dh - 2U) > tgt[7]) tgt[7] = (UINT8)(dh - 2U);
				if ((UINT8)(dh - 3U) > tgt[5]) tgt[5] = (UINT8)(dh - 3U);
			}
			else
			{
				if (dh > tgt[14]) tgt[14] = dh;
				if ((UINT8)(dh - 2U) > tgt[13]) tgt[13] = (UINT8)(dh - 2U);
				if ((UINT8)(dh - 2U) > tgt[15]) tgt[15] = (UINT8)(dh - 2U);
			}
		}
	}

	for (i = 0U; i < 16U; i++)
	{
		UINT8 cur = VCTX->bars_smooth[i];
		UINT8 t   = tgt[i];
		if (t > cur)
		{
			UINT8 up = (UINT8)(t - cur);
			if (up > 15U) up = 15U;
			cur = (UINT8)(cur + up);
		}
		else if (cur > t)
		{
			UINT8 diff = (UINT8)(cur - t);
			UINT8 dn_s = (diff > 11U) ? 3U : ((diff > 4U) ? 2U : 1U);
			cur = (UINT8)(cur - dn_s);
		}
		VCTX->bars_smooth[i] = cur;
		out_bars16[i]        = cur;
	}

	vgm_unmap_tf();
}

/* Push 1 look-ahead piano row from `la_apu` (CH1..CH3 melodic voices -> 30-key mask) */
static void vgm_push_la_row(void)
{
	UINT32 wm = 0UL;
	UINT16 bm = 0U;
	UINT8  c;

	vgm_map_sram();
	vgm_apu_tick_frame_sram(&VCTX->la_apu);

	for (c = 0U; c < 3U; c++)
	{
		UINT8 v = VCTX->la_apu.vol[c];
		UINT8 pan_mask = (UINT8)(0x11U << c);
		/* Threshold >= 2 avoids silent envelope tails leaving lingering piano trails */
		if (v < 2U || !VCTX->la_apu.active[c] || !(VCTX->la_apu.nr51 & pan_mask))
			continue;
		{
			UINT8 n_fold = vgm_freq_to_note(VCTX->la_apu.freq[c], (UINT8)(c == 2U));
			UINT8 k;
			while (n_fold < 48U) n_fold = (UINT8)(n_fold + 12U);
			while (n_fold > 77U) n_fold = (UINT8)(n_fold - 12U);
			n_fold = (UINT8)(n_fold - 48U);
			k = VGM_C30_M[n_fold];
			if (k & 0x80U)
			{
				UINT8 bi = (UINT8)(k & 15U);
				if (bi < 12U) bm |= VGM_BM16[bi];
			}
			else
			{
				if (k < 18U) wm |= VGM_WM32[k];
			}
		}
	}
	vgm_unmap_tf();

	wav_viz_push_piano_mask_b(wm, bm);
}

static void vgm_init_piano_roll(UINT8 allow_loop)
{
	UINT8  f;
	UINT32 cur_fpos;

	wav_viz_clear_piano_b();

	vgm_map_sram();
	memcpy(&VCTX->la_s,   &VCTX->main_s, sizeof(vgm_strm_t));
	memcpy(&VCTX->la_apu, &VCTX->apu,    sizeof(vgm_apu_t));
	cur_fpos = VCTX->main_s.win_base;
	memcpy(VLA_WIN, VMAIN_WIN, 256U);
	vgm_unmap_tf();
	(void)cur_fpos;

	vgm_push_la_row();
	for (f = 0U; f < 30U; f++)
	{
		vgm_advance_vblanks(1U, 1U, allow_loop);
		vgm_push_la_row();
	}
}

static void vgm_hw_silence(void)
{
	NR50_REG = 0x00U;
	NR51_REG = 0x00U;
	NR12_REG = 0x00U;
	NR22_REG = 0x00U;
	NR30_REG = 0x00U;
	NR42_REG = 0x00U;
	NR52_REG = 0x00U;
}

static void vgm_hw_pause(UINT8 pause_on)
{
	if (pause_on)
	{
		NR50_REG = 0x00U;
		NR51_REG = 0x00U;
	}
	else
	{
		UINT8 n50, n51, n52;
		vgm_map_sram();
		n50 = VCTX->apu.nr50;
		n51 = VCTX->apu.nr51;
		n52 = VCTX->apu.nr52_on;
		vgm_unmap_tf();
		if (n52)
		{
			NR50_REG = n50;
			NR51_REG = n51;
		}
	}
}

static UINT8 vgm_open_and_parse(void)
{
	UINT16 got = 0U;
	UINT32 fsz = gfil.fsize;
	UINT32 ver, eof_off, gd3_off, tot_smp, loop_off, loop_smp, data_off, gb_clk;
	UINT32 data_start, data_end, loop_pos, ram_cap;
	UINT16 tot_sec, tot_frm, intro_frm;
	UINT8  in_ram = 0U;

	if (fsz < 0x84UL) return 0U;

	HW_BANK = 0U;
	hw_set_page(A000Address_TF);
	if (f_read_bank(&gfil, SD_buffer, 256U, &got) != FR_OK || got < 0x84U)
		return 0U;

	/* Verify "Vgm " magic, Version >= 1.61 (0x161), and non-zero Game Boy DMG clock at 0x80 */
	if (SD_buffer[0] != 'V' || SD_buffer[1] != 'g' || SD_buffer[2] != 'm' || SD_buffer[3] != ' ')
		return 0U;

	eof_off  = vgm_rd_u32(&SD_buffer[0x04]);
	ver      = vgm_rd_u32(&SD_buffer[0x08]);
	gd3_off  = vgm_rd_u32(&SD_buffer[0x14]);
	tot_smp  = vgm_rd_u32(&SD_buffer[0x18]);
	loop_off = vgm_rd_u32(&SD_buffer[0x1C]);
	loop_smp = vgm_rd_u32(&SD_buffer[0x20]);
	data_off = vgm_rd_u32(&SD_buffer[0x34]);
	gb_clk   = vgm_rd_u32(&SD_buffer[0x80]) & 0x3FFFFFFFUL;

	if (ver < 0x00000161UL || gb_clk == 0UL)
		return 0U;

	data_start = (ver >= 0x00000150UL && data_off != 0UL) ? (0x34UL + data_off) : 0x40UL;
	if (data_start >= fsz) return 0U;

	data_end = fsz;
	if (eof_off != 0UL && (0x04UL + eof_off) < data_end)
		data_end = 0x04UL + eof_off;
	if (gd3_off != 0UL && (0x14UL + gd3_off) > data_start && (0x14UL + gd3_off) < data_end)
		data_end = 0x14UL + gd3_off;

	loop_pos = 0UL;
	if (loop_off != 0UL)
	{
		UINT32 cand = 0x1CUL + loop_off;
		if (cand >= data_start && cand < data_end)
			loop_pos = cand;
	}

	if (tot_smp == 0UL)
		tot_smp = 44100UL * 90UL;
	{
		UINT32 sec32 = (tot_smp + 22050UL) / 44100UL;
		UINT32 frm32 = (tot_smp + 369UL) / 738UL;
		if (sec32 < 1UL)    sec32 = 1UL;
		if (sec32 > 3599UL) sec32 = 3599UL;
		if (frm32 < 60UL)   frm32 = 60UL;
		if (frm32 > 65000UL) frm32 = 65000UL;
		tot_sec = (UINT16)sec32;
		tot_frm = (UINT16)frm32;

		if (loop_pos != 0UL && loop_smp != 0UL && loop_smp < tot_smp)
		{
			UINT32 ifrm = ((tot_smp - loop_smp) + 369UL) / 738UL;
			intro_frm = (ifrm < (UINT32)tot_frm) ? (UINT16)ifrm : 0U;
		}
		else
		{
			intro_frm = 0U;
		}
	}

	/* Cache entire .VGM command region up to 72 KB (0 SD reads during playback!) */
	ram_cap = cgb_mode ? ((game_folder_total <= 256U) ? VGM_RAM_TIER2 : VGM_RAM_TIER1) : VGM_RAM_TIER0;
	if (data_end <= ram_cap)
	{
		UINT32 loaded = 0UL;
		HW_BANK = 0U;
		hw_set_page(A000Address_TF);
		f_lseek_bank(&gfil, 0UL);
		in_ram = 1U;
		while (loaded < data_end)
		{
			UINT16 ask = ((data_end - loaded) >= 512UL) ? 512U : (UINT16)(data_end - loaded);
			UINT16 r_got = 0U;
			HW_BANK = 0U;
			hw_set_page(A000Address_TF);
			if (f_read_bank(&gfil, SD_buffer, ask, &r_got) != FR_OK || r_got == 0U)
			{
				in_ram = 0U;
				break;
			}
			if (loaded < VGM_RAM_TIER0 || loaded >= VGM_RAM_TIER1)
			{
				UINT8  sbk  = (loaded < VGM_RAM_TIER0) ? (UINT8)(4U + (UINT8)(loaded >> 13))
				                                       : (UINT8)(26U + (UINT8)((loaded - VGM_RAM_TIER1) >> 13));
				UINT16 soff = (UINT16)(loaded & 0x1FFFU);
				HW_BANK = sbk;
				hw_set_page(A000Address_SRAM);
				memcpy((void *)(0xA000U + soff), SD_buffer, r_got);
			}
			else
			{
				UINT32 sp  = loaded - VGM_RAM_TIER0;
				UINT8  bk  = (UINT8)(6U + (UINT8)(sp >> 12));
				UINT16 off = (UINT16)(sp & 0x0FFFU);
				if (r_got < 512U) memset(SD_buffer + r_got, 0, (UINT16)(512U - r_got));
				vgm_svbk_push512(bk, (UINT8 *)(0xD000U + off));
			}
			loaded += (UINT32)r_got;
		}
		HW_BANK = 0U;
		hw_set_page(A000Address_TF);
	}

	vgm_map_sram();
	memset(VCTX, 0, sizeof(vgm_ctx_t));
	VCTX->file_sz       = fsz;
	VCTX->data_start    = data_start;
	VCTX->data_end      = data_end;
	VCTX->loop_pos      = loop_pos;
	VCTX->total_samples = tot_smp;
	VCTX->loop_samples  = loop_smp;
	VCTX->total_sec     = tot_sec;
	VCTX->total_frames  = tot_frm;
	VCTX->intro_frames  = intro_frm;
	VCTX->in_ram        = in_ram;
	vgm_unmap_tf();
	return 1U;
}

static void vgm_start_active_engine(UINT8 allow_loop)
{
	UINT32 dstart, dend, lpos;
	UINT8  i;

	vgm_hw_silence();
	NR52_REG = 0x80U;
	NR50_REG = 0x77U;
	NR51_REG = 0xFFU;

	vgm_map_sram();
	dstart = VCTX->data_start;
	dend   = VCTX->data_end;
	lpos   = VCTX->loop_pos;
	VCTX->elapsed_frames  = 0U;
	VCTX->main_s.cur      = dstart;
	VCTX->main_s.end      = dend;
	VCTX->main_s.loop_pos = lpos;
	VCTX->main_s.wait_smp = 0UL;
	VCTX->main_s.win_len  = 0U;
	VCTX->main_s.win_idx  = 0U;
	VCTX->main_s.frac_q8  = 0U;
	VCTX->main_s.done     = 0U;
	vgm_apu_reset_sram(&VCTX->apu);
	for (i = 0U; i < 16U; i++) VCTX->bars_smooth[i] = 1U;
	vgm_unmap_tf();

	(void)vgm_fill_win256(0U, dstart);

	if (wav_viz_style == WAV_STYLE_PIANO)
		vgm_init_piano_roll(allow_loop);
}

static void vgm_close_all(UINT8 in_ram)
{
	vgm_hw_silence();
	if (!in_ram)
	{
		HW_BANK = 0U;
		hw_set_page(A000Address_TF);
		f_close_bank(&gfil);
	}
	wav_is_midi_mode = 0U;
}

UINT8 vgm_play_file(UINT16 cur_entry_idx) __banked
{
	char   *track_name = (char *)(&s4_page_buf[1088]);
	UINT16 pl_info[4];
	UINT8  tbuf[8];
	UINT8  local_bars[16];
	UINT8  local_title[48];
	UINT16 total_sec, total_frames, cur_sec, shown_sec, ef, last_vbl;
	UINT8  paused, keys, cur_px, shown_px, tab_id, force_viz, i, in_ram, all_dn;
	UINT8  px_div = 0U, loop_toast_rem = 0U, mwp_last_t, last_viz_t, wake_guard = 0U, allow_loop;

	tab_id = s6_scan_media ? 1U : 0U;

load_vgm_track:
	music_chain_req = 0U;
	vgm_hw_silence();

	hw_set_page(A000Address_SRAM);
	HW_BANK = (UINT8)(Folder_sram_bank + (UINT8)(cur_entry_idx >> 5));
	strncpy(track_name, (const char *)pFilename_buffer[cur_entry_idx & 31U].filename, 250U);
	track_name[250] = 0;
	HW_BANK = 0U;
	hw_set_page(A000Address_TF);

	if (!vgm_is_vgm_name(track_name))
	{
		if (mid_is_mid_name(track_name))
		{
			wav_is_midi_mode = 0U;
			music_chain_req  = 2U; /* Seamless handoff to Bank 56 MIDI engine! */
			music_chain_idx  = cur_entry_idx;
			return 1U;
		}
		wav_is_midi_mode = 0U;
		return 0U;
	}

	wav_is_midi_mode = 0U; /* 0U renders crisp [VGM] hollow pill badge! */
	wav_scan_playlist_b(cur_entry_idx, pl_info);

	{
		extern void s6_resolve_open_name_b(UINT16 entry_idx, char *out_name) __banked;
		char *open_nm = (char *)(&s4_page_buf[1344]);
		s6_resolve_open_name_b(cur_entry_idx, open_nm);
		strcpy(currentpath_temp, currentpath);
		if (currentpath[1] != 0) strcat(currentpath_temp, "/");
		strcat(currentpath_temp, open_nm);
	}

	HW_BANK = 0U;
	hw_set_page(A000Address_TF);
	if (f_open_bank(&gfil, currentpath_temp, FA_READ) != FR_OK)
		return 1U;

	if (!vgm_open_and_parse())
	{
		UINT8 w;
		f_close_bank(&gfil);
		strcpy((char *)local_title, ZHS_WAV_ERR);
		s4_card_toast(local_title, (const UINT8 *)0);
		for (w = 0U; w < 36U; w++) wait_vbl_done();
		return 1U;
	}

	{
		UINT8 cut = (UINT8)strlen(track_name);
		if (cut > 4U && track_name[cut - 4U] == '.') cut = (UINT8)(cut - 4U);
		if (cut > 46U) cut = 46U;
		memcpy(local_title, track_name, cut);
		local_title[cut] = 0U;
	}

	vgm_map_sram();
	total_sec    = VCTX->total_sec;
	total_frames = VCTX->total_frames ? VCTX->total_frames : 60U;
	in_ram       = VCTX->in_ram;
	memcpy(VCTX->title, local_title, 48U);
	vgm_unmap_tf();

	if (in_ram)
	{
		HW_BANK = 0U;
		hw_set_page(A000Address_TF);
		f_close_bank(&gfil);
	}

	for (i = 0U; i < 16U; i++) local_bars[i] = 1U;
	paused        = 0U;
	shown_px      = 0U;
	shown_sec     = 0U;
	wav_ui_paused = 0U;
	wav_ui_px     = 0U;
	wav_ui_sec    = 0U;
	force_viz     = 1U;

	wav_fmt_mmss_b(total_sec, tbuf);
	loop_toast_rem = 0U;
	if (!v8_mwp_active)
		s6_open_wav_atomic(tab_id, pl_info[0], pl_info[1], local_title, tbuf);
	else
		v8_music_wp_refresh_track_b(local_title, tbuf);

	allow_loop = (UINT8)(wav_loop_mode == WAV_LOOP_ONE ||
	                     (wav_loop_mode == WAV_LOOP_LIST && (pl_info[1] <= 1U || pl_info[3] == cur_entry_idx)));
	vgm_start_active_engine(allow_loop);

	if (!v8_mwp_active) pad_take();
	last_vbl   = sys_time;
	mwp_last_t = (UINT8)sys_time;
	last_viz_t = (UINT8)sys_time;

	while (1)
	{
		allow_loop = (UINT8)(wav_loop_mode == WAV_LOOP_ONE ||
		                     (wav_loop_mode == WAV_LOOP_LIST && (pl_info[1] <= 1U || pl_info[3] == cur_entry_idx)));

		keys = pad_take();
		if (v8_mwp_active)
		{
			if ((keys || joypad()) && !v8_music_wp_is_waking_b())
			{
				wav_ui_paused = paused;
				wav_ui_px     = shown_px;
				wav_ui_sec    = shown_sec;
				v8_music_wp_begin_wake_b();
				pad_take();
				keys = 0U;
			}
		}
		else if (wake_guard)
		{
			if (joypad() != 0U)
			{
				keys = 0U;
			}
			else
			{
				wake_guard = 0U;
				pad_take();
				keys = 0U;
			}
			v8_mwp_idle_frames = 0U;
			mwp_last_t         = (UINT8)sys_time;
		}
		else if (keys || joypad() || paused)
		{
			v8_mwp_idle_frames = 0U;
			mwp_last_t         = (UINT8)sys_time;
		}
		else if (v8_music_wp_can_enter_b())
		{
			UINT16 ilim = wp_idle_threshold_frames();
			if (ilim != 0U)
			{
				UINT8 dt = (UINT8)((UINT8)sys_time - mwp_last_t);
				if (dt != 0U) mwp_last_t = (UINT8)sys_time;
				if (dt > 16U) dt = 1U;
				v8_mwp_idle_frames = (UINT16)(v8_mwp_idle_frames + dt);
				if (v8_mwp_idle_frames >= ilim)
				{
					v8_mwp_idle_frames = 0U;
					if (loop_toast_rem != 0U)
					{
						loop_toast_rem = 0U;
						v8_draw_loop_toast_b(0xFFU, tbuf);
					}
					wav_ui_paused = paused;
					wav_ui_px     = shown_px;
					wav_ui_sec    = shown_sec;
					v8_music_wp_begin_enter_b();
					pad_take();
					keys = 0U;
				}
			}
		}

		if (!v8_mwp_active && keys)
		{
			if (keys & J_B)
			{
				vgm_close_all(in_ram);
				return 1U;
			}
			if (keys & J_A)
			{
				paused ^= 1U;
				wav_ui_paused = paused;
				force_viz     = 1U;
				if (paused)
				{
					vgm_hw_pause(1U);
					vgm_map_sram();
					for (i = 0U; i < 16U; i++) VCTX->bars_smooth[i] = 1U;
					vgm_unmap_tf();
					for (i = 0U; i < 16U; i++) local_bars[i] = 1U;
					wav_viz_reset_dyn_b();
					{
						UINT16 cf_p;
						vgm_map_sram(); ef = VCTX->elapsed_frames; vgm_unmap_tf();
						cf_p = (ef > total_frames) ? total_frames : ef;
						cur_px = (UINT8)(((UINT32)cf_p * 133UL) / (UINT32)total_frames);
						if (cur_px != shown_px) { wav_step_progress_b(cur_px, shown_px, 1U); shown_px = cur_px; wav_ui_px = cur_px; }
					}
					s6_place_music_sprites(1U, (UINT8)(12U + (shown_px > 132U ? 132U : shown_px)));
					s4_update_bottom_bar(WAV_CUR_BAR_MODE(1U), pl_info[0], pl_info[1]);
				}
				else
				{
					vgm_map_sram();
					all_dn = VCTX->main_s.done;
					vgm_unmap_tf();
					if (all_dn)
					{
						shown_px   = 0U;
						shown_sec  = 0U;
						wav_ui_px  = 0U;
						wav_ui_sec = 0U;
						vgm_start_active_engine(allow_loop);
						wav_draw_elapsed_b(0U);
						wav_step_progress_b(0U, 0xFFU, 0U);
					}
					else
					{
						vgm_hw_pause(0U);
					}
					last_vbl   = sys_time;
					last_viz_t = (UINT8)sys_time;
					s6_place_music_sprites(0U, (UINT8)(12U + (shown_px > 132U ? 132U : shown_px)));
					s4_update_bottom_bar(WAV_CUR_BAR_MODE(0U), pl_info[0], pl_info[1]);
				}
				continue;
			}
			if (keys & J_SELECT)
			{
				wav_viz_style = (UINT8)((wav_viz_style + 1U) % WAV_STYLE_COUNT);
			L_vgm_live_sw:
				wav_ui_paused = paused;
				wav_ui_px     = shown_px;
				wav_ui_sec    = shown_sec;
				if (cgb_mode) v8_switch_viz_live_cgb_b(pl_info[0], pl_info[1], local_title, tbuf);
				else          s6_open_wav_atomic(tab_id, pl_info[0], pl_info[1], local_title, tbuf);
				if (wav_viz_style == WAV_STYLE_PIANO)
					vgm_init_piano_roll(allow_loop);
				if ((UINT16)(sys_time - last_vbl) > 1U) last_vbl = (UINT16)(sys_time - 1U);
				last_viz_t = (UINT8)sys_time;
				force_viz  = 1U;
				continue;
			}
			if (keys & (J_LEFT | J_RIGHT))
			{
				if (wav_viz_style == WAV_STYLE_CASSETTE)
				{
					if (keys & J_RIGHT)
						wav_cas_era = (UINT8)((wav_cas_era + 1U) % 6U);
					else
						wav_cas_era = (wav_cas_era == 0U) ? 5U : (UINT8)(wav_cas_era - 1U);
					goto L_vgm_live_sw;
				}
				else
				{
					if (keys & J_RIGHT)
						wav_viz_pal = (UINT8)((wav_viz_pal + 1U) % 6U);
					else
						wav_viz_pal = (wav_viz_pal == 0U) ? 5U : (UINT8)(wav_viz_pal - 1U);
					wav_viz_apply_pal_vbl_b();
				}
				continue;
			}
			if (keys & J_START)
			{
				wav_loop_mode  = (UINT8)((wav_loop_mode + 1U) % WAV_LOOP_COUNT);
				loop_toast_rem = 75U;
				v8_draw_loop_toast_b(wav_loop_mode, tbuf);
				continue;
			}
			if (keys & (J_UP | J_DOWN))
			{
				v8_mwp_idle_frames = 0U;
				if (pl_info[1] > 1U)
				{
					vgm_hw_silence();
					if (!in_ram) { HW_BANK = 0U; hw_set_page(A000Address_TF); f_close_bank(&gfil); }
					cur_entry_idx = (keys & J_UP) ? pl_info[2] : pl_info[3];
					goto load_vgm_track;
				}
				paused        = 0U;
				wav_ui_paused = 0U;
				shown_px      = 0U; wav_ui_px  = 0U;
				shown_sec     = 0U; wav_ui_sec = 0U;
				vgm_start_active_engine(allow_loop);
				wav_draw_elapsed_b(0U);
				wav_step_progress_b(0U, 0xFFU, 0U);
				s4_update_bottom_bar(WAV_CUR_BAR_MODE(0U), pl_info[0], pl_info[1]);
				last_vbl  = sys_time;
				force_viz = 1U;
				continue;
			}
		}

		if (!paused)
		{
			UINT16 now_vbl = sys_time;
			UINT16 dv      = (UINT16)(now_vbl - last_vbl);
			UINT8  steps_v, sv_i;
			if (dv >= 0x8000U) { last_vbl = now_vbl; dv = 0U; }
			steps_v  = (dv > 16U) ? 16U : (UINT8)dv;
			last_vbl = (UINT16)(last_vbl + steps_v);

			if (steps_v != 0U)
				vgm_advance_vblanks(0U, steps_v, allow_loop);

			vgm_map_sram();
			if (steps_v != 0U && !VCTX->main_s.done && VCTX->elapsed_frames < 65000U)
				VCTX->elapsed_frames = (UINT16)(VCTX->elapsed_frames + steps_v);
			ef     = VCTX->elapsed_frames;
			all_dn = VCTX->main_s.done;
			vgm_unmap_tf();

			if (steps_v != 0U)
			{
				UINT8 env_n = (steps_v > 2U) ? 2U : steps_v;
				if (wav_viz_style == WAV_STYLE_PIANO && !v8_mwp_active)
				{
					for (sv_i = 0U; sv_i < env_n; sv_i++)
						vgm_tick_bars_60hz(NULL);
					for (sv_i = 0U; sv_i < steps_v; sv_i++)
					{
						vgm_advance_vblanks(1U, 1U, allow_loop);
						vgm_push_la_row();
					}
				}
				else
				{
					for (sv_i = 0U; sv_i < env_n; sv_i++)
						vgm_tick_bars_60hz((!v8_mwp_active && (UINT8)(sv_i + 1U) == env_n) ? local_bars : NULL);
				}
			}
		}
		else
		{
			last_vbl = sys_time;
			for (i = 0U; i < 16U; i++) local_bars[i] = 1U;
			vgm_map_sram();
			ef     = VCTX->elapsed_frames;
			all_dn = VCTX->main_s.done;
			vgm_unmap_tf();
		}

		if (v8_mwp_active)
		{
			wav_ui_paused = paused;
			if (v8_music_wp_need_prog_b())
			{
				UINT16 clamped_f = (ef > total_frames) ? total_frames : ef;
				wav_ui_px  = (UINT8)(((UINT32)clamped_f * 133UL) / (UINT32)total_frames);
				cur_sec    = (UINT16)(ef / 60U);
				if (cur_sec > total_sec) cur_sec = total_sec;
				wav_ui_sec = cur_sec;
			}

			(void)v8_music_wp_prep_b(tbuf);
			if (v8_music_wp_vbl_b(pl_info[0], pl_info[1]))
			{
				if (wav_viz_style == WAV_STYLE_PIANO)
					vgm_init_piano_roll(allow_loop);
				shown_px           = v8_mwp_staged_px;
				wav_ui_px          = shown_px;
				shown_sec          = v8_mwp_staged_sec;
				wav_ui_sec         = shown_sec;
				wav_reset_elapsed_cache_b();
				px_div             = 17U;
				force_viz          = 1U;
				loop_toast_rem     = 0U;
				v8_mwp_idle_frames = 0U;
				mwp_last_t         = (UINT8)sys_time;
				pad_take();
				wake_guard         = (joypad() != 0U) ? 1U : 0U;
			}
		}
		else
		{
			UINT8 span_info;
			{
				UINT8 vdt = (UINT8)((UINT8)sys_time - last_viz_t);
				last_viz_t = (UINT8)sys_time;
				wav_viz_dv = force_viz ? 1U : ((vdt == 0U) ? 1U : ((vdt > 24U) ? 24U : vdt));
			}
			span_info = wav_viz_prepare_frame_b(local_bars, paused, shown_px, 0U, 0U, 0U);
			force_viz = 0U;

			if (!paused)
			{
				UINT16 dv2 = (UINT16)(sys_time - last_vbl);
				if (dv2 != 0U && dv2 < 0x8000U)
				{
					UINT8 st2 = (dv2 > 4U) ? 4U : (UINT8)dv2;
					last_vbl = (UINT16)(last_vbl + st2);
					vgm_advance_vblanks(0U, st2, allow_loop);
					vgm_map_sram();
					if (!VCTX->main_s.done && VCTX->elapsed_frames < 65000U)
						VCTX->elapsed_frames = (UINT16)(VCTX->elapsed_frames + st2);
					ef     = VCTX->elapsed_frames;
					all_dn = VCTX->main_s.done;
					vgm_unmap_tf();
					if (wav_viz_style == WAV_STYLE_PIANO && !v8_mwp_active)
					{
						UINT8 k2;
						vgm_tick_bars_60hz(NULL);
						for (k2 = 0U; k2 < st2; k2++)
						{
							vgm_advance_vblanks(1U, 1U, allow_loop);
							vgm_push_la_row();
						}
					}
					else
					{
						vgm_tick_bars_60hz(NULL);
					}
				}
			}
			wav_viz_commit_16col_b((UINT8)(span_info >> 4), (UINT8)(span_info & 15U));

			/* Handle seamless loop rewind UI refresh when elapsed_frames wrapped back to intro_frames */
			if ((UINT16)(ef / 60U) < shown_sec)
			{
				shown_sec  = (UINT16)(ef / 60U);
				wav_ui_sec = shown_sec;
				wav_draw_elapsed_b(shown_sec);
				cur_px = (UINT8)(((UINT32)ef * 133UL) / (UINT32)total_frames);
				wav_step_progress_b(cur_px, 0xFFU, paused);
				shown_px  = cur_px;
				wav_ui_px = cur_px;
			}

			if (!paused) px_div++;
			if (!paused && (px_div >= 18U || all_dn))
			{
				UINT16 clamped_f = (ef > total_frames) ? total_frames : ef;
				px_div = 0U;
				cur_px = (UINT8)(((UINT32)clamped_f * 133UL) / (UINT32)total_frames);
				if (cur_px != shown_px)
				{
					wav_step_progress_b(cur_px, shown_px, paused);
					shown_px  = cur_px;
					wav_ui_px = cur_px;
				}
			}
			if (ef >= (UINT16)((shown_sec + 1U) * 60U) && shown_sec < total_sec)
			{
				cur_sec = (UINT16)(shown_sec + 1U);
				while (ef >= (UINT16)((cur_sec + 1U) * 60U) && cur_sec < total_sec) cur_sec++;
				shown_sec  = cur_sec;
				wav_ui_sec = cur_sec;
				wav_draw_elapsed_b(cur_sec);
			}
			if (loop_toast_rem != 0U)
			{
				loop_toast_rem--;
				if (loop_toast_rem == 0U)
					v8_draw_loop_toast_b(0xFFU, tbuf);
			}
		}

		if (!paused && all_dn)
		{
			vgm_hw_silence();
			if (allow_loop)
			{
				shown_px   = 0U; wav_ui_px  = 0U;
				shown_sec  = 0U; wav_ui_sec = 0U;
				vgm_start_active_engine(allow_loop);
				if (!v8_mwp_active)
				{
					wav_draw_elapsed_b(0U);
					wav_step_progress_b(0U, 0xFFU, 0U);
					force_viz = 1U;
				}
				last_vbl = sys_time;
				continue;
			}
			if (wav_loop_mode == WAV_LOOP_LIST && pl_info[1] > 1U && pl_info[3] != cur_entry_idx)
			{
				v8_music_wp_sync_track_b(tbuf, pl_info[0], pl_info[1], 0U);
				if (!in_ram) { HW_BANK = 0U; hw_set_page(A000Address_TF); f_close_bank(&gfil); }
				cur_entry_idx = pl_info[3];
				goto load_vgm_track;
			}
			paused        = 1U;
			wav_ui_paused = 1U;
			shown_px      = 133U; wav_ui_px  = 133U;
			shown_sec     = total_sec; wav_ui_sec = total_sec;
			for (i = 0U; i < 16U; i++) local_bars[i] = 1U;
			if (v8_mwp_active)
			{
				v8_music_wp_sync_track_b(tbuf, pl_info[0], pl_info[1], 1U);
				pad_take();
			}
			s4_update_bottom_bar(WAV_CUR_BAR_MODE(1U), pl_info[0], pl_info[1]);
			wav_draw_elapsed_b(total_sec);
			wav_step_progress_b(133U, 0xFFU, 1U);
			force_viz = 1U;
		}
	}
}

extern UINT8 s6_card_ys[8];

void s4_sub_commit(UINT8 mode_rows, UINT8 cur_x, UINT8 cur_y, UINT8 ax, UINT8 bx, UINT8 bar_mode, UINT16 idx, UINT16 total) __banked
{
	UINT8 kind_bit = (UINT8)(mode_rows & 0x80U);
	UINT8 nrows    = (UINT8)(mode_rows & 0x07U);

	(void)ax;
	(void)bx;

	if (kind_bit)
	{
		s6_card_ys[0] = 25U;
		s6_card_ys[1] = 43U;
		s6_card_ys[2] = 57U;
		s6_card_ys[3] = 71U;
		s6_card_ys[4] = 85U;
		s6_card_ys[5] = 99U;
		s6_overlay_card_ex(22U, 115U, 38U, (UINT8)(1U + nrows), cur_x, cur_y, bar_mode, idx, total);
	}
	else
	{
		s6_card_ys[0] = 27U;
		s6_card_ys[1] = 45U;
		s6_card_ys[2] = 61U;
		s6_card_ys[3] = 77U;
		s6_card_ys[4] = 93U;
		s6_overlay_card_ex(24U, 113U, 40U, (UINT8)(1U + nrows), cur_x, cur_y, bar_mode, idx, total);
	}
}

void s4_show_loading_toast(void) __banked
{
	UINT8 wb[16], i;

	for (i = 0U; ZHS_READING[i]; i++) wb[i] = (UINT8)ZHS_READING[i];
	wb[i] = 0U;

	s4_wide_begin(1U);
	s4_wide_colors(0U, 3U, 3U);
	s4_wide_text10(0U, 58U, wb, 140U);
	s6_card_ys[0] = 63U;
	s6_overlay_card(54U, 86U, 0xFFU, 1U, 0U, 0U);
	s6_loading_toast_up = 1U;
}
