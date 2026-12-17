/* ============================================================================
   midplay_synth.c  -  Bank 57 Clean-Room 4-Channel GBC Hardware Acoustic-
                       Refined GM Synthesizer (Zero 4-Bit PCM Quantization Hiss):
                         - 12 Custom 32-Sample Acoustic Wavetables + 68% Mid-Scale
                           Bank for Smooth 6-Step Ch3 Wave Envelope Decay
                         - 2-Frame Pluck Duty Morphing (12.5%/25% -> 50% Body)
                           on CH1/CH2 for Nylon/Steel Guitar, Harp & Grand Piano
                         - 3-Burst Flamenco Hand Clap & 2-Stage Tonal-Transient
                           Snare on CH4 + GBC Speaker / Headphone EQ Balance
                         - Single-Call Batch Event Dispatcher (mid_synth_batch_b)
   ========================================================================== */

#include <gb/gb.h>
#include <string.h>

#pragma bank 57

#include "ezgb_hw.h"
#include "main.h"
#include "ezcfg.h"
#include "ui_zh.h"
#include "midplay.h"
/* Pure 4-Channel CGB Acoustic-Refined Precision Synthesizer (Optimal Speaker & Bass Tuning Locked) */
#if 0
static UINT8 s_hyb_unused;
static UINT8  s_kit_playing = 0U;
static UINT8  s_kit_env = 0U;
static UINT8  s_kit_band = 0U;
static UINT8  s_kit_gate = 0U;

/* 8 Punchy LSDj-Timed 8,192 Hz (k=128) Full-Scale 16-Level Drum KIT Slots in SVBK Banks 2..3 (320 pkts = 5,120 B, 110..188 ms):
   Releases Ch3 immediately after drum body so Ch3 Walking Bass & Sampled KIT Drums groove together on every beat!
   0: Kick (0..39, 156ms)     1: Clap (40..79, 156ms)    2: Rimshot (80..107, 109ms) 3: Acoustic Snare (108..155, 188ms)
   4: E-Snare (156..199, 172ms) 5: Low Tom (200..243, 172ms) 6: Mid Tom (244..283, 156ms) 7: High Tom/Latin (284..319, 141ms) */
static const UINT16 HYB_KIT_START[8] = {   0U,  40U,  80U, 108U, 156U, 200U, 244U, 284U };
static const UINT16 HYB_KIT_END[8]   = {  40U,  80U, 108U, 156U, 200U, 244U, 284U, 320U };
static const UINT8  HYB_KIT_PATCH[8] = {  16U,  17U,  17U,  18U,  18U,  21U,  21U,  21U };
/* 8.8 step at 8,192 Hz from 4,096 Hz GM.SBK drum (0x0080 = 1.00x pitch!) */
static const UINT8  HYB_KIT_STP[8]   = { 0x80U, 0x80U, 0xA0U, 0x80U, 0x90U, 0x64U, 0x80U, 0xA4U };

/* O(1) Zero-Division Full-Scale 1..15 Wave RAM Nibble Lookup Tables (indexed by (UINT8)(s8 + 128)) */
static const UINT8 HYB_S8_NIB[256] = {
	0x01U, 0x01U, 0x01U, 0x01U, 0x01U, 0x01U, 0x01U, 0x01U, 0x01U, 0x01U, 0x01U, 0x01U, 0x01U, 0x01U, 0x01U, 0x01U,
	0x01U, 0x01U, 0x01U, 0x01U, 0x01U, 0x02U, 0x02U, 0x02U, 0x02U, 0x02U, 0x02U, 0x02U, 0x02U, 0x02U, 0x02U, 0x02U,
	0x02U, 0x02U, 0x02U, 0x02U, 0x03U, 0x03U, 0x03U, 0x03U, 0x03U, 0x03U, 0x03U, 0x03U, 0x03U, 0x03U, 0x03U, 0x03U,
	0x03U, 0x03U, 0x03U, 0x04U, 0x04U, 0x04U, 0x04U, 0x04U, 0x04U, 0x04U, 0x04U, 0x04U, 0x04U, 0x04U, 0x04U, 0x04U,
	0x04U, 0x04U, 0x04U, 0x05U, 0x05U, 0x05U, 0x05U, 0x05U, 0x05U, 0x05U, 0x05U, 0x05U, 0x05U, 0x05U, 0x05U, 0x05U,
	0x05U, 0x05U, 0x06U, 0x06U, 0x06U, 0x06U, 0x06U, 0x06U, 0x06U, 0x06U, 0x06U, 0x06U, 0x06U, 0x06U, 0x06U, 0x06U,
	0x06U, 0x06U, 0x07U, 0x07U, 0x07U, 0x07U, 0x07U, 0x07U, 0x07U, 0x07U, 0x07U, 0x07U, 0x07U, 0x07U, 0x07U, 0x07U,
	0x07U, 0x08U, 0x08U, 0x08U, 0x08U, 0x08U, 0x08U, 0x08U, 0x08U, 0x08U, 0x08U, 0x08U, 0x08U, 0x08U, 0x08U, 0x08U,
	0x08U, 0x08U, 0x08U, 0x08U, 0x08U, 0x08U, 0x08U, 0x08U, 0x08U, 0x08U, 0x08U, 0x08U, 0x08U, 0x08U, 0x08U, 0x08U,
	0x09U, 0x09U, 0x09U, 0x09U, 0x09U, 0x09U, 0x09U, 0x09U, 0x09U, 0x09U, 0x09U, 0x09U, 0x09U, 0x09U, 0x09U, 0x0AU,
	0x0AU, 0x0AU, 0x0AU, 0x0AU, 0x0AU, 0x0AU, 0x0AU, 0x0AU, 0x0AU, 0x0AU, 0x0AU, 0x0AU, 0x0AU, 0x0AU, 0x0AU, 0x0BU,
	0x0BU, 0x0BU, 0x0BU, 0x0BU, 0x0BU, 0x0BU, 0x0BU, 0x0BU, 0x0BU, 0x0BU, 0x0BU, 0x0BU, 0x0BU, 0x0BU, 0x0CU, 0x0CU,
	0x0CU, 0x0CU, 0x0CU, 0x0CU, 0x0CU, 0x0CU, 0x0CU, 0x0CU, 0x0CU, 0x0CU, 0x0CU, 0x0CU, 0x0CU, 0x0CU, 0x0DU, 0x0DU,
	0x0DU, 0x0DU, 0x0DU, 0x0DU, 0x0DU, 0x0DU, 0x0DU, 0x0DU, 0x0DU, 0x0DU, 0x0DU, 0x0DU, 0x0DU, 0x0EU, 0x0EU, 0x0EU,
	0x0EU, 0x0EU, 0x0EU, 0x0EU, 0x0EU, 0x0EU, 0x0EU, 0x0EU, 0x0EU, 0x0EU, 0x0EU, 0x0EU, 0x0FU, 0x0FU, 0x0FU, 0x0FU,
	0x0FU, 0x0FU, 0x0FU, 0x0FU, 0x0FU, 0x0FU, 0x0FU, 0x0FU, 0x0FU, 0x0FU, 0x0FU, 0x0FU, 0x0FU, 0x0FU, 0x0FU, 0x0FU
};
static const UINT8 HYB_S8_NIB_BST[256] = {
	0x01U, 0x01U, 0x01U, 0x01U, 0x01U, 0x01U, 0x01U, 0x01U, 0x01U, 0x01U, 0x01U, 0x01U, 0x01U, 0x01U, 0x01U, 0x01U,
	0x01U, 0x01U, 0x01U, 0x01U, 0x01U, 0x01U, 0x01U, 0x01U, 0x01U, 0x01U, 0x01U, 0x01U, 0x01U, 0x01U, 0x01U, 0x01U,
	0x01U, 0x01U, 0x01U, 0x01U, 0x01U, 0x01U, 0x01U, 0x01U, 0x01U, 0x01U, 0x01U, 0x02U, 0x02U, 0x02U, 0x02U, 0x02U,
	0x02U, 0x02U, 0x02U, 0x02U, 0x02U, 0x02U, 0x02U, 0x03U, 0x03U, 0x03U, 0x03U, 0x03U, 0x03U, 0x03U, 0x03U, 0x03U,
	0x03U, 0x03U, 0x03U, 0x04U, 0x04U, 0x04U, 0x04U, 0x04U, 0x04U, 0x04U, 0x04U, 0x04U, 0x04U, 0x04U, 0x04U, 0x04U,
	0x05U, 0x05U, 0x05U, 0x05U, 0x05U, 0x05U, 0x05U, 0x05U, 0x05U, 0x05U, 0x05U, 0x05U, 0x06U, 0x06U, 0x06U, 0x06U,
	0x06U, 0x06U, 0x06U, 0x06U, 0x06U, 0x06U, 0x06U, 0x06U, 0x07U, 0x07U, 0x07U, 0x07U, 0x07U, 0x07U, 0x07U, 0x07U,
	0x07U, 0x07U, 0x07U, 0x07U, 0x08U, 0x08U, 0x08U, 0x08U, 0x08U, 0x08U, 0x08U, 0x08U, 0x08U, 0x08U, 0x08U, 0x08U,
	0x08U, 0x08U, 0x08U, 0x08U, 0x08U, 0x08U, 0x08U, 0x08U, 0x08U, 0x08U, 0x08U, 0x08U, 0x08U, 0x09U, 0x09U, 0x09U,
	0x09U, 0x09U, 0x09U, 0x09U, 0x09U, 0x09U, 0x09U, 0x09U, 0x09U, 0x0AU, 0x0AU, 0x0AU, 0x0AU, 0x0AU, 0x0AU, 0x0AU,
	0x0AU, 0x0AU, 0x0AU, 0x0AU, 0x0AU, 0x0AU, 0x0BU, 0x0BU, 0x0BU, 0x0BU, 0x0BU, 0x0BU, 0x0BU, 0x0BU, 0x0BU, 0x0BU,
	0x0BU, 0x0BU, 0x0CU, 0x0CU, 0x0CU, 0x0CU, 0x0CU, 0x0CU, 0x0CU, 0x0CU, 0x0CU, 0x0CU, 0x0CU, 0x0CU, 0x0CU, 0x0DU,
	0x0DU, 0x0DU, 0x0DU, 0x0DU, 0x0DU, 0x0DU, 0x0DU, 0x0DU, 0x0DU, 0x0DU, 0x0DU, 0x0EU, 0x0EU, 0x0EU, 0x0EU, 0x0EU,
	0x0EU, 0x0EU, 0x0EU, 0x0EU, 0x0EU, 0x0EU, 0x0EU, 0x0FU, 0x0FU, 0x0FU, 0x0FU, 0x0FU, 0x0FU, 0x0FU, 0x0FU, 0x0FU,
	0x0FU, 0x0FU, 0x0FU, 0x0FU, 0x0FU, 0x0FU, 0x0FU, 0x0FU, 0x0FU, 0x0FU, 0x0FU, 0x0FU, 0x0FU, 0x0FU, 0x0FU, 0x0FU,
	0x0FU, 0x0FU, 0x0FU, 0x0FU, 0x0FU, 0x0FU, 0x0FU, 0x0FU, 0x0FU, 0x0FU, 0x0FU, 0x0FU, 0x0FU, 0x0FU, 0x0FU, 0x0FU
};

static void hyb_push_pkt16_svbk(UINT8 bank, UINT8 *dst) __naked
{
	(void)bank;
	(void)dst;
	__asm
	push	bc
	ld	b, a
	ld	hl, #_wav_b0_stage
	di
	ld	a, b
	ldh	(0x70), a
	ld	c, #8
00001$:
	ld	a, (hl+)
	ld	(de), a
	inc	e
	dec	c
	jr	NZ, 00001$
	ld	a, #0x01
	ldh	(0x70), a
	ei
	di
	ld	a, b
	ldh	(0x70), a
	ld	c, #8
00002$:
	ld	a, (hl+)
	ld	(de), a
	inc	e
	dec	c
	jr	NZ, 00002$
	ld	a, #0x01
	ldh	(0x70), a
	ei
	pop	bc
	ret
	__endasm;
}

static void hyb_stop_kit_isr(void)
{
	__asm__("di");
	wav_isr_active = 0U;
	IE_REG &= (UINT8)~TIM_IFLAG;
	IF_REG &= (UINT8)~TIM_IFLAG;
	__asm__("ei");
	s_kit_playing = 0U;
}

/* Fast Pointer-Stepping O(1) LUT Pre-Bake (< 6 frames / < 95 ms, 0 mul/div, 0 SD reads!) */
static void hyb_prebake_kits_to_svbk(void)
{
	UINT8 hdr_tbl[22][4];
	UINT8 k;

	HW_BANK = 11U;
	hw_set_page(A000Address_SRAM);
	memcpy(hdr_tbl, (const void *)0xA010U, 88U);

	for (k = 0U; k < 8U; k++)
	{
		UINT8  pid = HYB_KIT_PATCH[k];
		UINT8  sbk = hdr_tbl[pid][0];
		UINT8  spg = hdr_tbl[pid][1];
		UINT8  epg = hdr_tbl[pid][2];
		const UINT8 *p     = (const UINT8 *)(((UINT16)spg << 8));
		const UINT8 *p_lim = (epg > spg) ? (const UINT8 *)(((UINT16)epg << 8)) : (p + 256U);
		UINT8  frac = 0U;
		UINT8  stp  = HYB_KIT_STP[k];
		const UINT8 *lut = ((cfg_midi_eq == 0U) && (k == 0U || k == 5U)) ? HYB_S8_NIB_BST : HYB_S8_NIB;
		UINT16 pkt, p_end = HYB_KIT_END[k];
		UINT8  nibs[32];

		HW_BANK = sbk;
		hw_set_page(A000Address_SRAM);

		for (pkt = HYB_KIT_START[k]; pkt < p_end; pkt++)
		{
			UINT8 s;
			if ((UINT16)(pkt + 1U) == p_end)
			{
				memset(wav_b0_stage, 0x88U, 16U);
			}
			else if ((UINT16)(p_lim - p) > 24U)
			{
				for (s = 0U; s < 32U; s++)
				{
					UINT8 u0 = (UINT8)(p[0] ^ 0x80U);
					if (frac & 0x80U)
						u0 = (UINT8)(((UINT16)u0 + (UINT16)(UINT8)(p[1] ^ 0x80U)) >> 1);
					nibs[s] = lut[u0];
					{
						UINT16 nxt = (UINT16)frac + (UINT16)stp;
						if (nxt & 0x0100U) p++;
						frac = (UINT8)nxt;
					}
				}
				wav_b0_stage[0] = (UINT8)((nibs[31] << 4) | (nibs[0] & 0x0FU));
				for (s = 1U; s < 16U; s++)
					wav_b0_stage[s] = (UINT8)((nibs[(UINT8)((s << 1) - 1U)] << 4) | (nibs[(UINT8)(s << 1)] & 0x0FU));
			}
			else
			{
				for (s = 0U; s < 32U; s++)
				{
					if (p >= p_lim)
					{
						nibs[s] = 8U;
					}
					else
					{
						UINT8 u0 = (UINT8)(p[0] ^ 0x80U);
						if ((frac & 0x80U) && (p + 1U) < p_lim)
							u0 = (UINT8)(((UINT16)u0 + (UINT16)(UINT8)(p[1] ^ 0x80U)) >> 1);
						nibs[s] = lut[u0];
						{
							UINT16 nxt = (UINT16)frac + (UINT16)stp;
							if (nxt & 0x0100U) p++;
							frac = (UINT8)nxt;
						}
					}
				}
				wav_b0_stage[0] = (UINT8)((nibs[31] << 4) | (nibs[0] & 0x0FU));
				for (s = 1U; s < 16U; s++)
					wav_b0_stage[s] = (UINT8)((nibs[(UINT8)((s << 1) - 1U)] << 4) | (nibs[(UINT8)(s << 1)] & 0x0FU));
			}
			hyb_push_pkt16_svbk((UINT8)(2U + ((UINT8)(pkt >> 8) & 3U)),
			                    (UINT8 *)(0xD000U + ((pkt & 0xFFU) << 4)));
		}
	}
	HW_BANK = 0U;
	hw_set_page(A000Address_TF);
}

#endif

static const UINT16 MID_GB_FREQ[84] = {
	  44U,  156U,  262U,  363U,  457U,  547U,  631U,  710U,  786U,  854U,  923U,  986U, /* 24..35 C1..B1 */
	1046U, 1102U, 1155U, 1205U, 1253U, 1297U, 1339U, 1379U, 1417U, 1452U, 1486U, 1517U, /* 36..47 C2..B2 */
	1546U, 1575U, 1602U, 1627U, 1650U, 1673U, 1694U, 1714U, 1732U, 1750U, 1767U, 1783U, /* 48..59 C3..B3 */
	1798U, 1812U, 1825U, 1837U, 1849U, 1860U, 1871U, 1881U, 1890U, 1899U, 1907U, 1915U, /* 60..71 C4..B4 */
	1923U, 1930U, 1936U, 1943U, 1949U, 1954U, 1959U, 1964U, 1969U, 1974U, 1978U, 1982U, /* 72..83 C5..B5 */
	1985U, 1988U, 1992U, 1995U, 1998U, 2001U, 2004U, 2006U, 2009U, 2011U, 2013U, 2015U, /* 84..95 C6..B6 */
	2017U, 2018U, 2020U, 2022U, 2023U, 2025U, 2026U, 2027U, 2028U, 2029U, 2030U, 2031U  /* 96..107 C7..B7 */
};

/* 12 Full-Scale Acoustic GM Wavetables for Channel 3 ($FF30..$FF3F):
   0: Grand Piano  1: Fingered Bass  2: Synth Bass    3: Drawbar Organ
   4: Strings/Pad  5: Brass/Trumpet  6: Ocarina/Flute 7: Warm Triangle
   8: Nylon Guitar 9: Steel Guitar  10: Accordion    11: Solo Violin */
static const UINT8 MID_CH3_WAVES[12][16] = {
	{ 0x8AU,0xCEU,0xFEU,0xDCU,0xBAU,0x98U,0x89U,0x98U, 0x75U,0x43U,0x21U,0x12U,0x34U,0x56U,0x67U,0x78U },
	{ 0x9CU,0xEEU,0xFFU,0xEEU,0xDCU,0xBAU,0x98U,0x76U, 0x54U,0x32U,0x11U,0x00U,0x11U,0x23U,0x46U,0x78U },
	{ 0xFFU,0xEEU,0xDCU,0xCCU,0xBBU,0x98U,0xAAU,0x87U, 0x65U,0x54U,0x43U,0x32U,0x22U,0x11U,0x01U,0x39U },
	{ 0x9BU,0xDFU,0xEDU,0xBCU,0xCDU,0xB9U,0x76U,0x67U, 0x88U,0x75U,0x32U,0x23U,0x32U,0x10U,0x24U,0x68U },
	{ 0x12U,0x34U,0x56U,0x78U,0x9AU,0xBCU,0xCDU,0xDEU, 0xEFU,0xFEU,0xDCU,0xA8U,0x76U,0x54U,0x32U,0x11U },
	{ 0x8CU,0xFFU,0xFEU,0xEDU,0xDCU,0xCCU,0xBAU,0x98U, 0x76U,0x54U,0x33U,0x22U,0x11U,0x00U,0x13U,0x57U },
	{ 0x8AU,0xBCU,0xDEU,0xEFU,0xFEU,0xEDU,0xCBU,0xA8U, 0x75U,0x43U,0x21U,0x10U,0x01U,0x12U,0x34U,0x67U },
	{ 0x01U,0x23U,0x45U,0x67U,0x89U,0xABU,0xCDU,0xEFU, 0xFEU,0xDCU,0xBAU,0x98U,0x76U,0x54U,0x32U,0x10U },
	{ 0x8BU,0xEFU,0xEDU,0xB9U,0x9AU,0xBBU,0x97U,0x54U, 0x45U,0x65U,0x42U,0x10U,0x13U,0x56U,0x66U,0x67U }, /* 8 Nylon Gtr */
	{ 0x8DU,0xFEU,0xB9U,0xBCU,0xDAU,0x75U,0x79U,0x86U, 0x42U,0x36U,0x53U,0x10U,0x25U,0x64U,0x35U,0x67U }, /* 9 Steel Gtr */
	{ 0x8CU,0xFDU,0xBBU,0xDFU,0xC8U,0x67U,0x9AU,0x85U, 0x23U,0x54U,0x20U,0x26U,0x75U,0x33U,0x57U,0x77U }, /* 10 Accordion */
	{ 0x23U,0x57U,0x9BU,0xCEU,0xFEU,0xCDU,0xEFU,0xCAU, 0x75U,0x42U,0x12U,0x32U,0x10U,0x11U,0x12U,0x22U }  /* 11 Solo Violin */
};

/* Pre-scaled ~68% amplitude companion waves so NR32 (100%/50%/25%) yields 6 smooth steps (100/68/50/34/25/17%)! */
static const UINT8 MID_CH3_WAVES_68[12][16] = {
	{ 0x89U,0xBCU,0xDCU,0xCBU,0xA9U,0x98U,0x89U,0x98U, 0x76U,0x54U,0x43U,0x34U,0x45U,0x67U,0x77U,0x78U },
	{ 0x9BU,0xCCU,0xDDU,0xCCU,0xBBU,0xA9U,0x98U,0x77U, 0x65U,0x44U,0x33U,0x22U,0x33U,0x44U,0x56U,0x78U },
	{ 0xDDU,0xCCU,0xBBU,0xBBU,0xAAU,0x98U,0x99U,0x87U, 0x76U,0x65U,0x54U,0x44U,0x44U,0x33U,0x23U,0x59U },
	{ 0x9AU,0xBCU,0xCBU,0xAAU,0xBBU,0xA9U,0x77U,0x77U, 0x88U,0x76U,0x44U,0x44U,0x44U,0x32U,0x45U,0x78U },
	{ 0x34U,0x45U,0x67U,0x78U,0x99U,0xAAU,0xBBU,0xBCU, 0xCCU,0xDCU,0xBBU,0x98U,0x77U,0x65U,0x44U,0x33U },
	{ 0x8BU,0xDDU,0xDCU,0xCBU,0xBBU,0xBBU,0xA9U,0x98U, 0x77U,0x65U,0x44U,0x44U,0x33U,0x22U,0x34U,0x67U },
	{ 0x89U,0xAAU,0xBCU,0xCDU,0xDCU,0xCBU,0xBAU,0x98U, 0x76U,0x54U,0x43U,0x32U,0x23U,0x34U,0x45U,0x77U },
	{ 0x23U,0x44U,0x56U,0x77U,0x89U,0x9AU,0xBBU,0xCDU, 0xDCU,0xBBU,0xA9U,0x98U,0x77U,0x65U,0x44U,0x32U },
	{ 0x8AU,0xCDU,0xCBU,0xA9U,0x99U,0xAAU,0x97U,0x65U, 0x56U,0x76U,0x54U,0x32U,0x34U,0x67U,0x77U,0x77U },
	{ 0x8BU,0xDCU,0xA9U,0xAAU,0xB9U,0x76U,0x79U,0x87U, 0x54U,0x47U,0x64U,0x32U,0x46U,0x75U,0x46U,0x77U },
	{ 0x8BU,0xDCU,0xAAU,0xCDU,0xB8U,0x77U,0x99U,0x86U, 0x44U,0x65U,0x42U,0x47U,0x76U,0x44U,0x67U,0x77U },
	{ 0x44U,0x67U,0x9AU,0xBCU,0xDCU,0xBBU,0xCDU,0xB9U, 0x76U,0x54U,0x34U,0x44U,0x32U,0x33U,0x34U,0x44U }
};

static const UINT8 MID_CHROM30[30] = {
	0U, 0x80U, 1U, 0x81U, 2U, 3U, 0x82U, 4U, 0x83U, 5U, 0x84U, 6U,
	7U, 0x85U, 8U, 0x86U, 9U, 10U, 0x87U, 11U, 0x88U, 12U, 0x89U, 13U,
	14U, 0x8AU, 15U, 0x8BU, 16U, 17U
};

typedef struct {
	UINT8 ch_prog[16];
	UINT8 ch_vol[16];
	UINT8 ch_exp[16];
	UINT8 ch_pan[16];
	UINT8 ch_sust[16];
	INT8  ch_bend[16];

	UINT8 v_active[3];
	UINT8 v_ch[3];
	UINT8 v_note[3];
	UINT8 v_vel[3];
	UINT8 v_age[3];
	UINT8 v_env[3];
	UINT8 v_dec_div[3];
	UINT8 v_fhi[3];
	UINT8 v_morph[3];      /* 1 = morph pulse duty to warm 50% body on frame 2! */

	UINT8 drm_env;
	UINT8 drm_band;
	UINT8 drm_gate;
	UINT8 drm_clap_rem;    /* remaining Flamenco Hand Clap micro-bursts (2..0) */
	UINT8 drm_clap_vol;
	UINT8 drm_snare_body;  /* 1 = switch Snare tonal transient -> wire noise on frame 1 */
	UINT8 cur_wave_id;     /* bit 6 = 68% pre-scaled bank flag */
	UINT8 vib_phase;
	UINT8 nr51_shadow;
	UINT8 bars_smooth[16];
} mid_synth_st_t;

#define MS_BANK 13U
static mid_synth_st_t __at(0xBC00) g_ms_st;
#define MS_PTR  (&g_ms_st)

static void ms_map(void)
{
	HW_BANK = MS_BANK;
	hw_set_page(A000Address_SRAM);
}

static void ms_unmap(void)
{
	HW_BANK = 0U;
	hw_set_page(A000Address_TF);
}

/* GM Program -> Attack Duty, Body Morph Flag, Envelope Decay, & 12-Wave Ch3 Patch */
static void mid_gm_patch_params(UINT8 prog, UINT8 *out_duty, UINT8 *out_morph, UINT8 *out_env_dec, UINT8 *out_wave)
{
	*out_morph = 0U;
	if (prog <= 7U) /* Piano / EP */
	{
		*out_duty = 1U; *out_morph = 1U; *out_env_dec = 3U; *out_wave = 0U;
	}
	else if (prog <= 15U) /* Marimba / Vibes / Bells */
	{
		*out_duty = 1U; *out_morph = 1U; *out_env_dec = 2U; *out_wave = 6U;
	}
	else if (prog <= 20U) /* Organ */
	{
		*out_duty = 2U; *out_env_dec = 0U; *out_wave = 3U;
	}
	else if (prog <= 23U) /* Accordion / Bandoneon / Harmonica */
	{
		*out_duty = 1U; *out_env_dec = 0U; *out_wave = 10U;
	}
	else if (prog == 24U) /* Spanish Nylon Guitar */
	{
		*out_duty = 1U; *out_morph = 1U; *out_env_dec = 3U; *out_wave = 8U;
	}
	else if (prog == 25U) /* Acoustic Steel Guitar */
	{
		*out_duty = 0U; *out_morph = 1U; *out_env_dec = 3U; *out_wave = 9U;
	}
	else if (prog <= 31U) /* Electric / Overdriven Guitar */
	{
		*out_duty = (prog >= 29U) ? 0U : 1U; *out_env_dec = 4U; *out_wave = 9U;
	}
	else if (prog <= 39U) /* Acoustic / Fingered / Synth Bass */
	{
		*out_duty = 2U; *out_env_dec = 3U; *out_wave = (prog >= 36U) ? 2U : 1U;
	}
	else if (prog <= 43U || prog == 110U) /* Solo Violin / Cello / Fiddle */
	{
		*out_duty = 1U; *out_env_dec = 0U; *out_wave = 11U;
	}
	else if (prog == 45U || prog == 46U || (prog >= 104U && prog <= 109U)) /* Pizz / Harp / Ethnic Pluck */
	{
		*out_duty = 1U; *out_morph = 1U; *out_env_dec = 2U; *out_wave = 8U;
	}
	else if (prog <= 55U || (prog >= 88U && prog <= 95U)) /* String Ensemble / Choir / Pad */
	{
		*out_duty = 3U; *out_env_dec = 0U; *out_wave = 4U;
	}
	else if (prog <= 63U) /* Trumpet / Brass */
	{
		*out_duty = 1U; *out_env_dec = 0U; *out_wave = 5U;
	}
	else if (prog <= 71U || prog == 111U) /* Reed / Oboe / Sax */
	{
		*out_duty = 0U; *out_env_dec = 0U; *out_wave = 5U;
	}
	else if (prog <= 79U) /* Flute / Ocarina */
	{
		*out_duty = 2U; *out_env_dec = 0U; *out_wave = 6U;
	}
	else if (prog <= 87U) /* Synth Lead */
	{
		*out_duty = (prog == 80U) ? 2U : 1U; *out_env_dec = 0U; *out_wave = (prog == 80U) ? 7U : 2U;
	}
	else
	{
		*out_duty = 1U; *out_morph = 1U; *out_env_dec = 2U; *out_wave = 7U;
	}
}

static UINT16 mid_calc_freq11(UINT8 note, INT8 bend8, UINT8 is_ch3)
{
	INT16 n = (INT16)note + (is_ch3 ? 12 : 0);
	UINT16 f0, f1;
	while (n < 24)  n += 12;
	while (n > 106) n -= 12;
	f0 = MID_GB_FREQ[(UINT8)(n - 24)];
	if (bend8 > 0 && n < 106)
	{
		f1 = MID_GB_FREQ[(UINT8)(n - 23)];
		f0 = (UINT16)(f0 + (UINT16)(((UINT16)(f1 - f0) * (UINT8)bend8) / 12U));
	}
	else if (bend8 < 0 && n > 24)
	{
		f1 = MID_GB_FREQ[(UINT8)(n - 25)];
		f0 = (UINT16)(f0 - (UINT16)(((UINT16)(f0 - f1) * (UINT8)(-bend8)) / 12U));
	}
	if (f0 > 2040U) f0 = 2040U;
	return f0;
}

static void mid_load_ch3_wave(UINT8 wave_key)
{
	UINT8 wid = (UINT8)(wave_key & 0x3FU);
	const UINT8 *w;
	UINT8 saved_51 = NR51_REG;
	UINT8 i;
	if (wid >= 12U) wid = 0U;
	w = (wave_key & 0x40U) ? MID_CH3_WAVES_68[wid] : MID_CH3_WAVES[wid];
	NR51_REG = (UINT8)(saved_51 & (UINT8)~0x44U);
	NR30_REG = 0x00U;
	for (i = 0U; i < 16U; i++)
		((volatile UINT8 *)0xFF30U)[i] = w[i];
	NR30_REG = 0x80U;
	NR51_REG = saved_51;
}

static UINT8 mid_ch3_vol_params(UINT8 vol4, UINT8 *out_sub68)
{
	if (vol4 >= 12U) { *out_sub68 = 0U;    return 0x20U; } /* 100% */
	if (vol4 >= 9U)  { *out_sub68 = 0x40U; return 0x20U; } /* 68%  */
	if (vol4 >= 7U)  { *out_sub68 = 0U;    return 0x40U; } /* 50%  */
	if (vol4 >= 5U)  { *out_sub68 = 0x40U; return 0x40U; } /* 34%  */
	if (vol4 >= 3U)  { *out_sub68 = 0U;    return 0x60U; } /* 25%  */
	if (vol4 >= 1U)  { *out_sub68 = 0x40U; return 0x60U; } /* 17%  */
	*out_sub68 = 0U;
	return 0x00U;
}

static void mid_sync_nr51(void)
{
	static const UINT8 l_bits[4] = { 0x10U, 0x20U, 0x40U, 0x80U };
	static const UINT8 r_bits[4] = { 0x01U, 0x02U, 0x04U, 0x08U };
	UINT8 mask = 0x88U;
	UINT8 v;
	for (v = 0U; v < 3U; v++)
	{
		UINT8 pan = MS_PTR->ch_pan[MS_PTR->v_ch[v] & 15U];
		if (pan <= 88U) mask |= l_bits[v];
		if (pan >= 40U) mask |= r_bits[v];
	}
	if (mask != MS_PTR->nr51_shadow)
	{
		MS_PTR->nr51_shadow = mask;
		NR51_REG = mask;
	}
}

static UINT8 mid_eff_vol4(UINT8 ch, UINT8 vel, UINT8 note)
{
	UINT16 v = ((UINT16)vel * (UINT16)MS_PTR->ch_vol[ch]) >> 7;
	v = (v * (UINT16)MS_PTR->ch_exp[ch]) >> 7;
	v = (v * 15U + 80U) >> 7;
	if (ch != 9U && note < 54U)
		v = (UINT16)(v + 2U); /* GBC 喇叭增强: warm bass boost */
	if (v < 2U && vel > 0U) v = 2U;
	if (v > 15U) v = 15U;
	return (UINT8)v;
}

static void mid_trigger_hw_voice(UINT8 v, UINT8 ch, UINT8 note, UINT8 vol4)
{
	UINT8 duty, morph, dec, wave_id, fhi;
	UINT16 f11;
	mid_gm_patch_params(MS_PTR->ch_prog[ch], &duty, &morph, &dec, &wave_id);
	f11 = mid_calc_freq11(note, MS_PTR->ch_bend[ch], (UINT8)(v == 2U));
	fhi = (UINT8)((f11 >> 8) & 7U);
	MS_PTR->v_fhi[v]   = fhi;
	MS_PTR->v_morph[v] = (v < 2U) ? morph : 0U;

	if (v == 0U)
	{
		NR11_REG = (UINT8)(duty << 6);
		NR12_REG = (UINT8)((vol4 << 4) | (dec & 7U));
		NR13_REG = (UINT8)(f11 & 0xFFU);
		NR14_REG = (UINT8)(0x80U | fhi);
	}
	else if (v == 1U)
	{
		NR21_REG = (UINT8)(duty << 6);
		NR22_REG = (UINT8)((vol4 << 4) | (dec & 7U));
		NR23_REG = (UINT8)(f11 & 0xFFU);
		NR24_REG = (UINT8)(0x80U | fhi);
	}
	else
	{
		UINT8 sub68, nr32, wkey;
		nr32 = mid_ch3_vol_params(vol4, &sub68);
		wkey = (UINT8)(wave_id | sub68);
		if (MS_PTR->cur_wave_id != wkey)
		{
			MS_PTR->cur_wave_id = wkey;
			mid_load_ch3_wave(wkey);
		}
		if (!(NR30_REG & 0x80U))
		{
			UINT8 s51 = NR51_REG;
			NR51_REG = (UINT8)(s51 & (UINT8)~0x44U);
			NR30_REG = 0x80U;
			NR51_REG = s51;
		}
		NR31_REG = 0x00U;
		NR32_REG = nr32;
		NR33_REG = (UINT8)(f11 & 0xFFU);
		NR34_REG = (UINT8)(0x80U | fhi);
	}
	mid_sync_nr51();
}

static void mid_silence_hw_voice(UINT8 v)
{
	if (v < 2U)
	{
		UINT8 ch   = MS_PTR->v_ch[v] & 15U;
		UINT16 f11 = mid_calc_freq11(MS_PTR->v_note[v], MS_PTR->ch_bend[ch], 0U);
		UINT8 fhi  = (UINT8)((f11 >> 8) & 7U);
		UINT8 ev   = MS_PTR->v_env[v];
		UINT8 rv   = (ev == 0U) ? 0U : (UINT8)((ev + 1U) >> 1);
		if (rv > 5U) rv = 5U;
		MS_PTR->v_fhi[v] = fhi;
		if (rv == 0U)
		{
			if (v == 0U) { NR12_REG = 0x08U; NR13_REG = (UINT8)f11; NR14_REG = (UINT8)(0x80U | fhi); }
			else         { NR22_REG = 0x08U; NR23_REG = (UINT8)f11; NR24_REG = (UINT8)(0x80U | fhi); }
		}
		else
		{
			UINT8 env_rel = (UINT8)((rv << 4) | 1U);
			if (v == 0U) { NR12_REG = env_rel; NR13_REG = (UINT8)f11; NR14_REG = (UINT8)(0x80U | fhi); }
			else         { NR22_REG = env_rel; NR23_REG = (UINT8)f11; NR24_REG = (UINT8)(0x80U | fhi); }
		}
	}
	else
	{
		NR32_REG = 0x00U;
	}
	MS_PTR->v_active[v] = 0U;
	MS_PTR->v_env[v]    = 0U;
	MS_PTR->v_morph[v]  = 0U;
}

#if 0
static void hyb_restore_ch3_bass(void)
{
	if (MS_PTR->v_active[2] && MS_PTR->v_env[2] > 0U)
	{
		MS_PTR->cur_wave_id = 0xFFU;
		mid_trigger_hw_voice(2U, MS_PTR->v_ch[2], MS_PTR->v_note[2], MS_PTR->v_env[2]);
	}
	else
	{
		NR32_REG = 0x00U;
	}
}

static void hyb_trigger_kit_slot(UINT8 slot, UINT8 vol4, UINT8 band)
{
	UINT16 ks = HYB_KIT_START[slot];
	UINT16 ke = HYB_KIT_END[slot];
	/* Protect fresh Kick (band 0) during first 2 frames from minor percussion override */
	if (s_kit_playing && s_kit_band == 0U && band != 0U && s_kit_gate >= 9U)
		return;
	hyb_stop_kit_isr();
	MS_PTR->cur_wave_id = 0xFFU;
	s_kit_playing = 1U;
	s_kit_env     = vol4;
	s_kit_band    = band;
	s_kit_gate    = 11U;
	mid_sync_nr51();

	wav_isr_svbk     = 1U;
	wav_isr_pkt_mask = 0x03FFU;
	wav_isr_nr33     = 0x03U; /* 2048 - 253 = 1795 = 0x0703 -> 0 tail truncation @ k=128 (8,192 Hz)! */
	wav_isr_nr34     = 0x87U;
	wav_isr_silent   = 0U;
	wav_pull_and_commit_home(ks);

	__asm__("di");
	wav_isr_pkt_rd = (UINT16)(ks + 1U);
	wav_isr_pkt_wr = ke;
	wav_isr_active = 1U;
	TMA_REG  = 128U;
	TIMA_REG = 128U;
	TAC_REG  = 0x07U;
	IF_REG  &= (UINT8)~TIM_IFLAG;
	IE_REG  |= TIM_IFLAG;
	__asm__("ei");
}

#endif

static void mid_trigger_drum(UINT8 note, UINT8 vol4)
{
	UINT8 nr42, nr43, gate, band;
	if (vol4 < 4U) vol4 = 4U;
#if 0
	if (0)
	{
		/* Route Hi-Hats, Cymbals & Shakers to Ch4 LFSR (simultaneous with Ch3 KIT drums!),
		   and route Kick, Snare, Clap, Rimshot, Toms, Congas & Bongos to Ch3 Full-Scale Sampled KIT! */
		UINT8 is_hat = (UINT8)(note == 42U || note == 44U || note == 46U || note == 49U ||
		                       note == 51U || note == 52U || note == 53U || note == 54U ||
		                       note == 55U || note == 57U || note == 59U || note >= 69U);
		if (!is_hat)
		{
			UINT8 slot = 7U, kb = 1U;
			if (note == 35U || note == 36U)      { slot = 0U; kb = 0U; }
			else if (note == 39U)                { slot = 1U; kb = 1U; }
			else if (note == 37U)                { slot = 2U; kb = 1U; }
			else if (note == 38U)                { slot = 3U; kb = 1U; }
			else if (note == 40U)                { slot = 4U; kb = 1U; }
			else if (note == 41U || note == 43U || note == 66U) { slot = 5U; kb = 0U; }
			else if (note == 45U || note == 47U || note == 63U || note == 64U) { slot = 6U; kb = 1U; }
			return;
		}
	}
#endif
	MS_PTR->drm_clap_rem   = 0U;
	MS_PTR->drm_snare_body = 0U;

	if (note == 35U || note == 36U) /* Acoustic / Bass Drum 1 */
	{
		UINT8 kv = (vol4 < 14U) ? (UINT8)(vol4 + 2U) : vol4;
		nr42 = (UINT8)((kv << 4) | 1U);
		nr43 = 0x57U;
		gate = 5U;
		band = 0U;
	}
	else if (note == 38U || note == 40U) /* Acoustic / Electric Snare: 2-stage drumhead + wire! */
	{
		nr42 = (UINT8)((vol4 << 4) | 2U);
		nr43 = 0x3DU; /* Frame 0: 7-bit ~200Hz drumhead transient -> Frame 1 switches to 0x35 wire! */
		MS_PTR->drm_snare_body = 1U;
		gate = 9U;
		band = 1U;
	}
	else if (note == 39U) /* Flamenco 3-Burst Hand Clap! */
	{
		nr42 = (UINT8)((vol4 << 4) | 1U);
		nr43 = 0x25U;
		MS_PTR->drm_clap_rem = 2U;
		MS_PTR->drm_clap_vol = vol4;
		gate = 8U;
		band = 1U;
	}
	else if (note == 37U) /* Side Stick / Rimshot */
	{
		nr42 = (UINT8)((vol4 << 4) | 1U);
		nr43 = 0x2CU;
		gate = 5U;
		band = 1U;
	}
	else if (note == 42U || note == 44U || note >= 70U) /* Closed Hi-Hat & Shaker */
	{
		UINT8 trim = 3U;
		UINT8 hv = (vol4 > (UINT8)(trim + 1U)) ? (UINT8)(vol4 - trim) : 2U;
		nr42 = (UINT8)((hv << 4) | 1U);
		nr43 = 0x01U;
		gate = 3U;
		band = 2U;
	}
	else if (note == 46U || note == 49U || note == 51U || note == 55U || note == 57U)
	{
		UINT8 cv = (vol4 > 4U) ? (UINT8)(vol4 - 2U) : vol4;
		nr42 = (UINT8)((cv << 4) | ((note == 46U) ? 3U : 4U));
		nr43 = (note == 46U) ? 0x12U : 0x13U;
		gate = (note == 46U) ? 14U : 22U;
		band = 2U;
	}
	else /* Low / Mid / High Toms & Congas */
	{
		nr42 = (UINT8)((vol4 << 4) | 2U);
		nr43 = (note <= 43U) ? 0x4CU : ((note <= 47U) ? 0x3DU : 0x3AU);
		gate = 8U;
		band = (note <= 43U) ? 0U : 1U;
	}

	/* Protect active Kick/Clap/Snare in first 2 frames from closed hat choke */
	if (band == 2U && MS_PTR->drm_band != 2U && MS_PTR->drm_gate >= 5U)
		return;

	NR41_REG = 0x00U;
	NR42_REG = nr42;
	NR43_REG = nr43;
	NR44_REG = 0x80U;

	MS_PTR->drm_env  = vol4;
	MS_PTR->drm_band = band;
	MS_PTR->drm_gate = gate;
}

static void ms_note_on_in(UINT8 ch, UINT8 note, UINT8 vel)
{
	UINT8 vol4, v, best_v = 0U, is_bass;
	vol4 = mid_eff_vol4(ch, vel, note);

	if (ch == 9U)
	{
		mid_trigger_drum(note, vol4);
		return;
	}

	for (v = 0U; v < 3U; v++)
	{
		if (MS_PTR->v_active[v] && MS_PTR->v_ch[v] == ch && MS_PTR->v_note[v] == note)
		{
			best_v = v;
			goto assign_voice;
		}
	}

	is_bass = (UINT8)(note < 52U || (MS_PTR->ch_prog[ch] >= 32U && MS_PTR->ch_prog[ch] <= 39U));
	if (is_bass && (!MS_PTR->v_active[2] || MS_PTR->v_active[2] == 2U || MS_PTR->v_ch[2] == ch ||
	                (MS_PTR->ch_prog[MS_PTR->v_ch[2]] < 32U || MS_PTR->ch_prog[MS_PTR->v_ch[2]] > 39U) ||
	                note <= MS_PTR->v_note[2]))
	{
		best_v = 2U;
		goto assign_voice;
	}



	/* Prefer Ch3 Wave for Spanish Nylon Guitar / Accordion / Violin lead when Ch3 isn't holding bass! */
	if (!MS_PTR->v_active[2] && (MS_PTR->ch_prog[ch] == 24U || (MS_PTR->ch_prog[ch] >= 21U && MS_PTR->ch_prog[ch] <= 23U) ||
	                             (MS_PTR->ch_prog[ch] >= 40U && MS_PTR->ch_prog[ch] <= 42U)))
	{
		best_v = 2U;
		goto assign_voice;
	}

	for (v = 0U; v < 3U; v++)
		if (!MS_PTR->v_active[v]) { best_v = v; goto assign_voice; }
	for (v = 0U; v < 3U; v++)
		if (MS_PTR->v_active[v] == 2U) { best_v = v; goto assign_voice; }
	{
		UINT16 best_score = 0U;
		for (v = 0U; v < 3U; v++)
		{
			UINT16 sc = ((UINT16)(16U - MS_PTR->v_env[v]) << 4) + MS_PTR->v_age[v];
			if (v == 2U && !is_bass && MS_PTR->v_note[2] < 52U)
				if (sc > 12U) sc -= 12U;
			if (sc >= best_score) { best_score = sc; best_v = v; }
		}
	}

assign_voice:
	MS_PTR->v_active[best_v]  = 1U;
	MS_PTR->v_ch[best_v]      = ch;
	MS_PTR->v_note[best_v]    = note;
	MS_PTR->v_vel[best_v]     = vel;
	MS_PTR->v_age[best_v]     = 0U;
	MS_PTR->v_env[best_v]     = vol4;
	MS_PTR->v_dec_div[best_v] = 0U;
	mid_trigger_hw_voice(best_v, ch, note, vol4);
}

static void ms_note_off_in(UINT8 ch, UINT8 note)
{
	UINT8 v;
	if (ch == 9U) return;
	for (v = 0U; v < 3U; v++)
	{
		if (MS_PTR->v_active[v] == 1U && MS_PTR->v_ch[v] == ch && MS_PTR->v_note[v] == note)
		{
			if (MS_PTR->ch_sust[ch] >= 64U)
				MS_PTR->v_active[v] = 2U;
			else
				mid_silence_hw_voice(v);
		}
	}
}

static void ms_ctrl_in(UINT8 ch, UINT8 cc, UINT8 val)
{
	UINT8 v;
	if (cc == 7U)       MS_PTR->ch_vol[ch] = val;
	else if (cc == 11U) MS_PTR->ch_exp[ch] = val;
	else if (cc == 10U) { MS_PTR->ch_pan[ch] = val; mid_sync_nr51(); }
	else if (cc == 64U)
	{
		MS_PTR->ch_sust[ch] = val;
		if (val < 64U)
		{
			for (v = 0U; v < 3U; v++)
				if (MS_PTR->v_active[v] == 2U && MS_PTR->v_ch[v] == ch)
					mid_silence_hw_voice(v);
		}
	}
	else if (cc == 121U)
	{
		MS_PTR->ch_exp[ch]  = 127U;
		MS_PTR->ch_sust[ch] = 0U;
		MS_PTR->ch_bend[ch] = 0;
	}
	else if (cc == 120U || cc == 123U)
	{
		for (v = 0U; v < 3U; v++)
			if (MS_PTR->v_active[v] && MS_PTR->v_ch[v] == ch)
				mid_silence_hw_voice(v);
	}
}

static void ms_pitch_in(UINT8 ch, UINT8 lsb, UINT8 msb)
{
	INT16 raw = (INT16)(((UINT16)(msb & 0x7FU) << 7) | (lsb & 0x7FU)) - 8192;
	INT8  b8  = (INT8)(raw / 341);
	UINT8 v;
	MS_PTR->ch_bend[ch] = b8;
	for (v = 0U; v < 3U; v++)
	{
		if (MS_PTR->v_active[v] && MS_PTR->v_ch[v] == ch)
		{
			UINT16 f11 = mid_calc_freq11(MS_PTR->v_note[v], b8, (UINT8)(v == 2U));
			UINT8  fhi = (UINT8)((f11 >> 8) & 7U);
			if (v == 0U)      { NR13_REG = (UINT8)f11; if (fhi != MS_PTR->v_fhi[0]) { MS_PTR->v_fhi[0] = fhi; NR14_REG = fhi; } }
			else if (v == 1U) { NR23_REG = (UINT8)f11; if (fhi != MS_PTR->v_fhi[1]) { MS_PTR->v_fhi[1] = fhi; NR24_REG = fhi; } }
			else                     { NR33_REG = (UINT8)f11; if (fhi != MS_PTR->v_fhi[2]) { MS_PTR->v_fhi[2] = fhi; NR34_REG = fhi; } }
		}
	}
}

void mid_synth_batch_b(const UINT8 *ev4, UINT8 count) __banked
{
	UINT8 i;
	if (count == 0U) return;
	ms_map();
	for (i = 0U; i < count; i++, ev4 += 4U)
	{
		UINT8 st  = ev4[0];
		UINT8 d1  = ev4[1];
		UINT8 d2  = ev4[2];
		UINT8 cmd = (UINT8)(st & 0xF0U);
		UINT8 ch  = (UINT8)(st & 0x0FU);

		if (cmd == 0x90U && d2 != 0U)                   ms_note_on_in(ch, d1, d2);
		else if (cmd == 0x80U || (cmd == 0x90U && !d2)) ms_note_off_in(ch, d1);
		else if (cmd == 0xC0U)                          MS_PTR->ch_prog[ch] = (UINT8)(d1 & 0x7FU);
		else if (cmd == 0xB0U)                          ms_ctrl_in(ch, d1, d2);
		else if (cmd == 0xE0U)                          ms_pitch_in(ch, d1, d2);
	}
	ms_unmap();
}

void mid_synth_init_b(void) __banked
{
	UINT8 i;

	ms_map();
	memset(MS_PTR, 0, sizeof(mid_synth_st_t));
	for (i = 0U; i < 16U; i++)
	{
		MS_PTR->ch_vol[i] = 108U;
		MS_PTR->ch_exp[i] = 127U;
		MS_PTR->ch_pan[i] = 64U;
		MS_PTR->bars_smooth[i] = 1U;
	}
	MS_PTR->cur_wave_id = 0xFFU;
	MS_PTR->nr51_shadow = 0xFFU;
	ms_unmap();

	NR52_REG = 0x80U;
	NR50_REG = 0x77U;
	NR51_REG = 0x00U;
	NR10_REG = 0x00U;
	NR12_REG = 0x08U; NR14_REG = 0x80U;
	NR22_REG = 0x08U; NR24_REG = 0x80U;
	NR32_REG = 0x00U;
	NR42_REG = 0x08U; NR44_REG = 0x80U;
	mid_load_ch3_wave(0U);
	NR51_REG = 0xFFU;
}

void mid_synth_stop_b(void) __banked
{
	TAC_REG  = 0x00U;
	NR51_REG = 0x00U;
	NR12_REG = 0x08U; NR14_REG = 0x80U;
	NR22_REG = 0x08U; NR24_REG = 0x80U;
	NR32_REG = 0x00U;
	NR42_REG = 0x08U; NR44_REG = 0x80U;
	NR52_REG = 0x00U;
}

void mid_synth_pause_b(UINT8 pause_on) __banked
{
	UINT8 v;
	if (pause_on)
	{
		NR51_REG = 0x00U;
		NR12_REG = 0x08U; NR14_REG = 0x80U;
		NR22_REG = 0x08U; NR24_REG = 0x80U;
		NR32_REG = 0x00U;
		NR42_REG = 0x08U; NR44_REG = 0x80U;
	}
	else
	{
		ms_map();
		for (v = 0U; v < 3U; v++)
			MS_PTR->v_active[v] = 0U;
		MS_PTR->drm_env = 0U;
		MS_PTR->drm_clap_rem = 0U;
		NR51_REG = 0xFFU;
		ms_unmap();
	}
}

void mid_synth_note_on_b(UINT8 ch, UINT8 note, UINT8 vel) __banked
{
	ch &= 15U;
	if (!vel) { mid_synth_note_off_b(ch, note); return; }
	ms_map();
	ms_note_on_in(ch, note, vel);
	ms_unmap();
}

void mid_synth_note_off_b(UINT8 ch, UINT8 note) __banked
{
	ms_map();
	ms_note_off_in((UINT8)(ch & 15U), note);
	ms_unmap();
}

void mid_synth_ctrl_b(UINT8 ch, UINT8 cc, UINT8 val) __banked
{
	ms_map();
	ms_ctrl_in((UINT8)(ch & 15U), cc, val);
	ms_unmap();
}

void mid_synth_prog_b(UINT8 ch, UINT8 prog) __banked
{
	ms_map();
	MS_PTR->ch_prog[ch & 15U] = (UINT8)(prog & 0x7FU);
	ms_unmap();
}

void mid_synth_pitch_b(UINT8 ch, UINT8 lsb, UINT8 msb) __banked
{
	ms_map();
	ms_pitch_in((UINT8)(ch & 15U), lsb, msb);
	ms_unmap();
}

void mid_map_note_piano_b(UINT8 ch, UINT8 note, UINT32 *io_wm, UINT16 *io_bm) __banked
{
	UINT8 k30, km;
	if ((ch & 15U) == 9U) return;
	while (note < 48U) note = (UINT8)(note + 12U);
	while (note > 77U) note = (UINT8)(note - 12U);
	k30 = (UINT8)(note - 48U);
	km  = MID_CHROM30[k30];
	if (km & 0x80U) *io_bm |= (UINT16)(1U << (km & 15U));
	else            *io_wm |= (1UL << km);
}

void mid_synth_tick_60hz_b(UINT8 *out_bars16, UINT32 *out_wmask, UINT16 *out_bmask) __banked
{
	static const INT8 vib8[8] = { 0, 1, 2, 1, 0, -1, -2, -1 };
	UINT8 tgt[16];
	UINT8 i, v;
	UINT32 wm = 0UL;
	UINT16 bm = 0U;

	ms_map();

	if (out_bars16) memset(tgt, 1U, 16U);
	MS_PTR->vib_phase = (UINT8)((MS_PTR->vib_phase + 1U) & 31U);

	/* Advance 2-stage Snare & 3-burst Flamenco Hand Clap on CH4! */
	if (MS_PTR->drm_snare_body)
	{
		MS_PTR->drm_snare_body = 0U;
		NR43_REG = 0x35U; /* Switch from 7-bit drumhead strike to 15-bit snare wire rattle! */
	}
	if (MS_PTR->drm_clap_rem != 0U)
	{
		UINT8 cv = MS_PTR->drm_clap_vol;
		MS_PTR->drm_clap_rem--;
		NR41_REG = 0x00U;
		NR42_REG = (UINT8)((cv << 4) | ((MS_PTR->drm_clap_rem == 0U) ? 2U : 1U));
		NR43_REG = (MS_PTR->drm_clap_rem == 0U) ? 0x26U : 0x25U;
		NR44_REG = 0x80U;
	}

	for (v = 0U; v < 3U; v++)
	{
		if (MS_PTR->v_active[v])
		{
			UINT8 ch = MS_PTR->v_ch[v];
			UINT8 note = MS_PTR->v_note[v];
			UINT8 duty, morph, dec, wave_id, bin, h;

			if (MS_PTR->v_age[v] < 250U) MS_PTR->v_age[v]++;

			/* Frame-2 Pluck Duty Morphing: bright 12.5%/25% pick transient -> warm 50% hollow body! */
			if (v < 2U && MS_PTR->v_morph[v] && MS_PTR->v_age[v] == 2U)
			{
				MS_PTR->v_morph[v] = 0U;
				if (v == 0U) NR11_REG = 0x80U;
				else         NR21_REG = 0x80U;
			}

			mid_gm_patch_params(MS_PTR->ch_prog[ch], &duty, &morph, &dec, &wave_id);
			if (dec == 0U && MS_PTR->v_age[v] >= 14U && (MS_PTR->vib_phase & 1U) == 0U)
			{
				INT8 vb = (INT8)(MS_PTR->ch_bend[ch] + vib8[(MS_PTR->vib_phase >> 2) & 7U]);
				UINT16 f11 = mid_calc_freq11(note, vb, (UINT8)(v == 2U));
				UINT8  fhi = (UINT8)((f11 >> 8) & 7U);
				if (v == 0U)      { NR13_REG = (UINT8)f11; if (fhi != MS_PTR->v_fhi[0]) { MS_PTR->v_fhi[0] = fhi; NR14_REG = fhi; } }
				else if (v == 1U) { NR23_REG = (UINT8)f11; if (fhi != MS_PTR->v_fhi[1]) { MS_PTR->v_fhi[1] = fhi; NR24_REG = fhi; } }
				else                     { NR33_REG = (UINT8)f11; if (fhi != MS_PTR->v_fhi[2]) { MS_PTR->v_fhi[2] = fhi; NR34_REG = fhi; } }
			}

			MS_PTR->v_dec_div[v]++;
			if (dec != 0U || MS_PTR->v_active[v] == 2U)
			{
				UINT8 period = (dec == 0U) ? 8U : (UINT8)(dec + 2U);
				if (MS_PTR->v_dec_div[v] >= period)
				{
					MS_PTR->v_dec_div[v] = 0U;
					if (MS_PTR->v_env[v] > 1U)
					{
						MS_PTR->v_env[v]--;
						if (v == 2U)
						{
							UINT8 sub68, nr32, wkey;
							nr32 = mid_ch3_vol_params(MS_PTR->v_env[v], &sub68);
							wkey = (UINT8)(wave_id | sub68);
							if (nr32 != 0U && MS_PTR->cur_wave_id != wkey)
							{
								UINT16 f11 = mid_calc_freq11(note, MS_PTR->ch_bend[ch], 1U);
								UINT8  fhi = (UINT8)((f11 >> 8) & 7U);
								MS_PTR->cur_wave_id = wkey;
								mid_load_ch3_wave(wkey);
								NR32_REG = nr32;
								NR33_REG = (UINT8)f11;
								NR34_REG = (UINT8)(0x80U | fhi);
								MS_PTR->v_fhi[2] = fhi;
							}
							else
							{
								NR32_REG = nr32;
							}
						}
					}
					else
					{
						MS_PTR->v_active[v] = 0U;
						mid_silence_hw_voice(v);
						continue;
					}
				}
			}

			if (out_wmask && MS_PTR->v_active[v] == 1U && MS_PTR->v_age[v] >= 2U &&
			    (dec ? (MS_PTR->v_age[v] <= 15U) : (MS_PTR->v_age[v] <= 18U || ((MS_PTR->v_age[v] & 15U) < 13U))))
			{
				UINT8 k_n = note, km;
				while (k_n < 48U) k_n = (UINT8)(k_n + 12U);
				while (k_n > 77U) k_n = (UINT8)(k_n - 12U);
				km = MID_CHROM30[(UINT8)(k_n - 48U)];
				if (km & 0x80U) bm |= (UINT16)(1U << (km & 15U));
				else            wm |= (1UL << km);
			}

			if (!out_bars16) continue;
			bin = (note <= 32U) ? 0U : ((note >= 92U) ? 15U : (UINT8)((note - 32U) >> 2));
			h   = (UINT8)(3U + (((UINT16)MS_PTR->v_env[v] * 21U) >> 4));
			if (MS_PTR->v_age[v] <= 3U) h = (UINT8)(h + 4U);
			if (h > 26U) h = 26U;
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

	if (MS_PTR->drm_gate != 0U)
	{
		if (!out_bars16)
		{
			MS_PTR->drm_gate--;
			if (MS_PTR->drm_gate == 0U) MS_PTR->drm_env = 0U;
			else if (MS_PTR->drm_env > 2U) MS_PTR->drm_env = (UINT8)(MS_PTR->drm_env - 2U);
		}
		else
		{
			UINT8 dh = (UINT8)(4U + (((UINT16)MS_PTR->drm_env * 23U) >> 4));
			if (dh > 27U) dh = 27U;
			if (MS_PTR->drm_band == 0U)
			{
				if (dh > tgt[0]) tgt[0] = dh;
				if ((UINT8)(dh - 2U) > tgt[1]) tgt[1] = (UINT8)(dh - 2U);
				if ((UINT8)(dh >> 1) > tgt[2]) tgt[2] = (UINT8)(dh >> 1);
			}
			else if (MS_PTR->drm_band == 1U)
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
			MS_PTR->drm_gate--;
			if (MS_PTR->drm_gate == 0U) MS_PTR->drm_env = 0U;
			else if (MS_PTR->drm_env > 2U) MS_PTR->drm_env = (UINT8)(MS_PTR->drm_env - 2U);
		}
	}



	if (out_bars16)
	{
		for (i = 0U; i < 16U; i++)
		{
			UINT8 cur = MS_PTR->bars_smooth[i];
			UINT8 t   = tgt[i];
			if (t > cur)
			{
				UINT8 up = (UINT8)(t - cur);
				if (up > 14U) up = 14U;
				cur = (UINT8)(cur + up);
			}
			else if (cur > t)
			{
				UINT8 diff = (UINT8)(cur - t);
				UINT8 dn_s = (diff > 11U) ? 3U : ((diff > 4U) ? 2U : 1U);
				cur = (UINT8)(cur - dn_s);
			}
			MS_PTR->bars_smooth[i] = cur;
			out_bars16[i] = cur;
		}
	}

	if (out_wmask) *out_wmask = wm;
	if (out_bmask) *out_bmask = bm;
	ms_unmap();
}


extern UINT8 SD_buffer[0x200];
#define MID_RAM_TIER0    32768UL
#define MID_RAM_TIER1    40960UL

static void ms_svbk_pull128(UINT8 bank, const UINT8 *src_d000) __naked
{
	(void)bank;
	(void)src_d000;
	__asm
	push	bc
	ld	b, a
	ld	l, e
	ld	h, d
	ld	de, #_SD_buffer
	ld	c, #16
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

/* Direct Zero-Copy 8KB-Window + 16-Bit Fast-Path RAM SMF Duration Scanner:
   Scans 52 KB / 14,000-event 12-track SMF in < 10 frames (< 0.16s) on 8.38 MHz GBC! */
static const UINT8 *s_fscan_p;
static const UINT8 *s_fscan_end;
static UINT32 s_fscan_rem;
static UINT32 s_fscan_fpos;

static UINT8 mid_fscan_refill(void)
{
	UINT16 avail;
	if (s_fscan_rem == 0UL) return 0U;
	if (s_fscan_fpos < MID_RAM_TIER0 || s_fscan_fpos >= MID_RAM_TIER1)
	{
		UINT8  sbk  = (s_fscan_fpos < MID_RAM_TIER0) ? (UINT8)(4U + (UINT8)(s_fscan_fpos >> 13))
		                                             : (UINT8)(26U + (UINT8)((s_fscan_fpos - MID_RAM_TIER1) >> 13));
		UINT16 soff = (UINT16)(s_fscan_fpos & 0x1FFFU);
		avail = (UINT16)(8192U - soff);
		if (s_fscan_fpos < MID_RAM_TIER0 && (s_fscan_fpos + (UINT32)avail) > MID_RAM_TIER0)
			avail = (UINT16)(MID_RAM_TIER0 - s_fscan_fpos);
		if ((UINT32)avail > s_fscan_rem) avail = (UINT16)s_fscan_rem;
		HW_BANK = sbk;
		hw_set_page(A000Address_SRAM);
		s_fscan_p     = (const UINT8 *)(0xA000U + soff);
		s_fscan_end   = s_fscan_p + avail;
		s_fscan_fpos += (UINT32)avail;
		s_fscan_rem  -= (UINT32)avail;
		return 1U;
	}
	{
		UINT32 sp  = s_fscan_fpos - MID_RAM_TIER0;
		UINT8  bk  = (UINT8)(6U + (UINT8)(sp >> 12));
		UINT16 off = (UINT16)(sp & 0x0FFFU);
		UINT16 base_off, delta;
		avail = (UINT16)(4096U - off);
		if (avail > 128U) avail = 128U;
		if ((UINT32)avail > s_fscan_rem) avail = (UINT16)s_fscan_rem;
		base_off = (off > 3968U) ? 3968U : off;
		delta    = (UINT16)(off - base_off);
		if ((UINT16)(delta + avail) > 128U) avail = (UINT16)(128U - delta);
		HW_BANK = 0U;
		hw_set_page(A000Address_TF);
		ms_svbk_pull128(bk, (const UINT8 *)(0xD000U + base_off));
		s_fscan_p     = SD_buffer + delta;
		s_fscan_end   = s_fscan_p + avail;
		s_fscan_fpos += (UINT32)avail;
		s_fscan_rem  -= (UINT32)avail;
		return 1U;
	}
}

static void mid_fscan_skip(UINT8 n)
{
	while (n != 0U)
	{
		UINT16 left = (UINT16)(s_fscan_end - s_fscan_p);
		if (left >= (UINT16)n) { s_fscan_p += n; return; }
		n = (UINT8)(n - (UINT8)left);
		s_fscan_p = s_fscan_end;
		if (!mid_fscan_refill()) return;
	}
}

UINT16 mid_fast_ram_sec_b(const UINT32 *trk_starts, const UINT32 *trk_ends, UINT8 ntrk, UINT16 ppqn) __banked
{
	UINT32 max_ticks = 0UL;
	UINT32 usp = 500000UL;
	UINT8  t;

	for (t = 0U; t < ntrk; t++)
	{
		UINT32 cur_ticks = 0UL;
		UINT16 sub_ticks = 0U;
		UINT8  run_st = 0U;
		UINT8  run_1b = 0U;

		if (trk_ends[t] <= trk_starts[t]) continue;
		s_fscan_fpos = trk_starts[t];
		s_fscan_rem  = trk_ends[t] - trk_starts[t];
		s_fscan_p    = NULL;
		s_fscan_end  = NULL;
		if (!mid_fscan_refill()) continue;

		#define NEXT_B(dst) do { \
			if (s_fscan_p >= s_fscan_end) { if (!mid_fscan_refill()) goto trk_fin; } \
			dst = *s_fscan_p++; \
		} while (0)

		while (1)
		{
			UINT8 b, st, cmd;

			/* 16-bit Zero-Call Fast Path for >=98% of MIDI events! */
			if ((UINT16)(s_fscan_end - s_fscan_p) >= 8U)
			{
				const UINT8 *p = s_fscan_p;
				UINT16 dt16;
				b = *p++;
				dt16 = (UINT16)(b & 0x7FU);
				if (b & 0x80U)
				{
					b = *p++;
					dt16 = (UINT16)((dt16 << 7) | (UINT16)(b & 0x7FU));
					if (b & 0x80U)
					{
						UINT32 dt32 = (UINT32)dt16;
						b = *p++;
						dt32 = (dt32 << 7) | (UINT32)(b & 0x7FU);
						if (b & 0x80U)
						{
							b = *p++;
							dt32 = (dt32 << 7) | (UINT32)(b & 0x7FU);
						}
						cur_ticks += (UINT32)sub_ticks + dt32;
						sub_ticks = 0U;
						goto fast_status;
					}
				}
				sub_ticks = (UINT16)(sub_ticks + dt16);
				if (sub_ticks >= 0x4000U)
				{
					cur_ticks += (UINT32)sub_ticks;
					sub_ticks = 0U;
				}
			fast_status:
				st = *p++;
				if (st < 0x80U)
				{
					if (run_st < 0x80U) { s_fscan_p = p; break; }
					if (!run_1b) p++;
					s_fscan_p = p;
					continue;
				}
				if (st < 0xF0U)
				{
					cmd = (UINT8)(st & 0xF0U);
					run_st = st;
					run_1b = (cmd == 0xC0U || cmd == 0xD0U) ? 1U : 0U;
					s_fscan_p = p + (run_1b ? 1U : 2U);
					continue;
				}
				s_fscan_p = p;
				goto handle_meta_sysex;
			}

			/* Boundary slow path across 8KB/128B window edge */
			{
				UINT32 dt = 0UL;
				UINT8  k;
				NEXT_B(b);
				dt = (UINT32)(b & 0x7FU);
				if (b & 0x80U)
				{
					for (k = 0U; k < 3U; k++)
					{
						NEXT_B(b);
						dt = (dt << 7) | (UINT32)(b & 0x7FU);
						if (!(b & 0x80U)) break;
					}
				}
				cur_ticks += (UINT32)sub_ticks + dt;
				sub_ticks = 0U;
			}

			NEXT_B(st);
			if (st < 0x80U)
			{
				if (run_st < 0x80U) break;
				if (!run_1b) mid_fscan_skip(1U);
				continue;
			}
			if (st < 0xF0U)
			{
				cmd = (UINT8)(st & 0xF0U);
				run_st = st;
				run_1b = (cmd == 0xC0U || cmd == 0xD0U) ? 1U : 0U;
				mid_fscan_skip(run_1b ? 1U : 2U);
				continue;
			}

		handle_meta_sysex:
			if (st == 0xFFU)
			{
				UINT8 mtype, mlen8, k;
				NEXT_B(mtype);
				NEXT_B(b);
				mlen8 = (UINT8)(b & 0x7FU);
				if (b & 0x80U)
				{
					UINT32 ml = (UINT32)mlen8;
					for (k = 0U; k < 3U; k++)
					{
						NEXT_B(b);
						ml = (ml << 7) | (UINT32)(b & 0x7FU);
						if (!(b & 0x80U)) break;
					}
					while (ml > 128UL) { mid_fscan_skip(128U); ml -= 128UL; }
					mlen8 = (UINT8)ml;
				}
				if (mtype == 0x2FU) break;
				if (mtype == 0x51U && mlen8 == 3U)
				{
					UINT8 b0, b1, b2;
					NEXT_B(b0); NEXT_B(b1); NEXT_B(b2);
					usp = ((UINT32)b0 << 16) | ((UINT32)b1 << 8) | (UINT32)b2;
					if (usp < 40000UL) usp = 40000UL;
				}
				else if (mlen8 != 0U)
				{
					mid_fscan_skip(mlen8);
				}
			}
			else if (st == 0xF0U || st == 0xF7U)
			{
				NEXT_B(b);
				mid_fscan_skip((UINT8)(b & 0x7FU));
			}
		}
	trk_fin:
		cur_ticks += (UINT32)sub_ticks;
		if (cur_ticks > max_ticks) max_ticks = cur_ticks;
		#undef NEXT_B
	}
	HW_BANK = 0U;
	hw_set_page(A000Address_TF);
	{
		UINT32 qn  = max_ticks / (UINT32)(ppqn ? ppqn : 96U);
		UINT32 sec = ((qn * (usp >> 7)) + 3906UL) / 7812UL;
		if (sec < 1UL) sec = 1UL;
		if (sec > 1080UL) sec = 1080UL;
		return (UINT16)sec;
	}
}
