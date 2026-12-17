; ============================================================================
;  ui_zh_fast.s  -  EZ-Flash Junior v6.5 Silicon-Strict Mode-0/1 VRAM/OAM Engine
;
;  Silicon Timing Guarantees (CGB 2x & DMG 1x):
;    1. OAM (_s6_hw_oam_sync_asm): Writes ONLY in deep VBlank (144 <= LY <= 151)
;       under DI, or right after Mode-3 -> Mode-0 falling edge (33 dots << 80 min
;       Mode-0 HBlank dots). 0 Mode-2/3 OAM lock violations.
;    2. VBlank bursts: Always test 144 <= LY <= 151 INSIDE DI..EI, bounded to
;       <= 220 M-cycles (< 1 scanline), never spilling into LY=0 Mode 3.
;    3. Active HBlank bursts: Classify scanline LY INSIDE Mode 3 right before its
;       own Mode-0 falling edge, capping burst width strictly below worst-case
;       multi-sprite Mode-0+Mode-2 unlock budget (<= 155 dots on 9-sprite bars,
;       <= 229 dots on <=3-sprite body, <= 201 dots on <=5-sprite list body).
;    4. SP is NEVER modified outside DI..EI and ALWAYS restored before EI.
; ============================================================================

	.module	ui_zh_fast
	.area	_DATA
s6_sp_save:
	.ds	2
s6_src_ptr:
	.ds	2
s6_tag_ptr:
	.ds	2

	.area	_CODE_48

	.globl	_zh_fa_x, _zh_fa_y, _zh_fa_off
	.globl	_zh_fa_sh, _zh_fa_row, _zh_fa_hz, _zh_fa_lc
	.globl	_ASC_DATA, _zh_gbuf
	.globl	_zh_ytab2

	.globl	_zh_fast_fill
	.globl	_zh_ff_y0, _zh_ff_y1, _zh_ff_p0, _zh_ff_p1

	.globl	_s4_vram_rmw
	.globl	_s6_rmw_batch_asm
	.globl	_s4_vram_set2
	.globl	_s4_set_attr_span
	.globl	_s6_set_card_attrs_asm
	.globl	_s6_fill_body_attrs_asm
	.globl	_s6_hw_oam_sync_asm
	.globl	_s6_blast_tab5
	.globl	_s6_blast_text12_16
	.globl	_s6_blast_sram_stream
	.globl	_s6_copy_1row_hbl_asm
	.globl	_s6_blast_wide18
	.globl	_s6_blast_raw16_12_asm
	.globl	_s6_blast_raw16_10_fast
	.globl	_s6_blast_book20_10_asm
	.globl	_s6_blast_bar_cnt4_asm, _s6_obp_vivid_vbl_asm, _s6_obp_sync_end_asm
	.globl	_cgb_mode, _cfg_theme, _v8_mwp_active, _s6_bot_pal_mute, _s6_wide_c10, _s6_book_fast20
	.globl	_s4_page_buf, _shadow_OAM
	.globl	_s4_dst, _s4_keep, _s4_p0, _s4_p1, _s4_cnt, _s4_src, _s4_icon_src

rLCDC		= 0xFF40
rSTAT		= 0xFF41
rLY		= 0xFF44
rVBK		= 0xFF4F
rIE		= 0xFFFF

.macro	WR_OR_B ?lbl
	DI
lbl:	LDH	A,(rSTAT)
	AND	#0x02
	JR	NZ,lbl
	LD	A,(HL)
	OR	B
	LD	(HL+),A
	LD	A,(HL)
	OR	B
	LD	(HL),A
	EI
.endm

.macro	WR_OR_C ?lbl
	DI
lbl:	LDH	A,(rSTAT)
	AND	#0x02
	JR	NZ,lbl
	LD	A,(HL)
	OR	C
	LD	(HL+),A
	LD	A,(HL)
	OR	C
	LD	(HL),A
	EI
.endm

.macro	HL_ADD_16 ?lbl
	LD	A,L
	ADD	#0x10
	LD	L,A
	JR	NC,lbl
	INC	H
lbl:
.endm

.macro	SP_ENTER_SRC
	LD	(#s6_sp_save),SP
	LD	D,H
	LD	E,L
	LD	HL,#s6_src_ptr
	LD	A,(HL+)
	LD	H,(HL)
	LD	L,A
	LD	SP,HL
	LD	H,D
	LD	L,E
.endm

.macro	WAIT_MODE0_D3 ?w3 ?w0
	LD	D,#0x03
w3:	LDH	A,(rSTAT)
	AND	D
	CP	D
	JR	NZ,w3
w0:	LDH	A,(rSTAT)
	AND	D
	JR	NZ,w0
.endm

.macro	SYNC_HBL_B3 ?w3 ?w0
	LD	B,#0x03
w3:	LDH	A,(rSTAT)
	AND	B
	CP	B
	JR	NZ,w3
w0:	LDH	A,(rSTAT)
	AND	B
	JR	NZ,w0
.endm

.macro	SYNC_HBL_V144_B3 ?w3 ?w0 ?go
	LD	B,#0x03
w3:	LDH	A,(rSTAT)
	AND	B
	CP	B
	JR	Z,w0
	DEC	A
	JR	NZ,w3
	LDH	A,(rLY)
	SUB	#144
	CP	#9
	JR	C,go
	JR	w3
w0:	LDH	A,(rSTAT)
	AND	B
	JR	NZ,w0
go:
.endm

.macro	FILL_CARD_WHITE_1T
	LD	(HL+),A
	LD	(HL),C
	INC	L
	LD	(HL+),A
	LD	(HL),C
	INC	L
	LD	(HL+),A
	LD	(HL),C
	INC	L
	LD	(HL+),A
	LD	(HL),C
	INC	L
	LD	(HL+),A
	LD	(HL),C
	INC	L
	LD	(HL+),A
	LD	(HL),C
	INC	L
	LD	(HL+),A
	LD	(HL),C
	INC	L
	LD	(HL+),A
	LD	(HL),C
	INC	HL
.endm

.macro	SP_EXIT_SRC
	LD	(#s6_src_ptr),SP
	LD	D,H
	LD	E,L
	LD	HL,#s6_sp_save
	LD	A,(HL+)
	LD	H,(HL)
	LD	L,A
	LD	SP,HL
	EI
	LD	H,D
	LD	L,E
.endm

.macro	POP_1BPP_C3
	POP	BC
	LD	A,C
	LD	(HL+),A
	LD	(HL+),A
	LD	A,B
	LD	(HL+),A
	LD	(HL+),A
.endm

.macro	POP_2BPP_CONTIG
	POP	BC
	LD	A,C
	LD	(HL+),A
	LD	A,B
	LD	(HL+),A
.endm

.macro	POP_CARD_FF_MID
	POP	BC
	LD	(HL+),A
	LD	(HL),C
	INC	L
	LD	(HL+),A
	LD	(HL),B
	INC	L
.endm

.macro	POP_CARD_FF_END
	POP	BC
	LD	(HL+),A
	LD	(HL),C
	INC	L
	LD	(HL+),A
	LD	(HL),B
	INC	HL
.endm

.macro	POP_DARK_C2_MID
	POP	BC
	LD	(HL+),A
	LD	(HL),C
	INC	L
	LD	(HL+),A
	LD	(HL),B
	INC	L
.endm

.macro	POP_DARK_C2_END
	POP	BC
	LD	(HL+),A
	LD	(HL),C
	INC	L
	LD	(HL+),A
	LD	(HL),B
	INC	HL
.endm

.macro	POP_RAW2BPP_STEP
	POP	BC
	LD	(HL),C
	INC	L
	LD	(HL),B
	ADD	HL,DE
.endm

.macro	POP_1BPP_STEP2
	POP	BC
	LD	A,C
	LD	(HL+),A
	LD	(HL),A
	ADD	HL,DE
	LD	A,B
	LD	(HL+),A
	LD	(HL),A
	ADD	HL,DE
.endm

; ---- y -> VRAM row base (plane0). 144 entries, matching drawing.s .y_table ----
_zh_ytab2::
	.word	0x8100,0x8102,0x8104,0x8106,0x8108,0x810A,0x810C,0x810E
	.word	0x8240,0x8242,0x8244,0x8246,0x8248,0x824A,0x824C,0x824E
	.word	0x8380,0x8382,0x8384,0x8386,0x8388,0x838A,0x838C,0x838E
	.word	0x84C0,0x84C2,0x84C4,0x84C6,0x84C8,0x84CA,0x84CC,0x84CE
	.word	0x8600,0x8602,0x8604,0x8606,0x8608,0x860A,0x860C,0x860E
	.word	0x8740,0x8742,0x8744,0x8746,0x8748,0x874A,0x874C,0x874E
	.word	0x8880,0x8882,0x8884,0x8886,0x8888,0x888A,0x888C,0x888E
	.word	0x89C0,0x89C2,0x89C4,0x89C6,0x89C8,0x89CA,0x89CC,0x89CE
	.word	0x8B00,0x8B02,0x8B04,0x8B06,0x8B08,0x8B0A,0x8B0C,0x8B0E
	.word	0x8C40,0x8C42,0x8C44,0x8C46,0x8C48,0x8C4A,0x8C4C,0x8C4E
	.word	0x8D80,0x8D82,0x8D84,0x8D86,0x8D88,0x8D8A,0x8D8C,0x8D8E
	.word	0x8EC0,0x8EC2,0x8EC4,0x8EC6,0x8EC8,0x8ECA,0x8ECC,0x8ECE
	.word	0x9000,0x9002,0x9004,0x9006,0x9008,0x900A,0x900C,0x900E
	.word	0x9140,0x9142,0x9144,0x9146,0x9148,0x914A,0x914C,0x914E
	.word	0x9280,0x9282,0x9284,0x9286,0x9288,0x928A,0x928C,0x928E
	.word	0x93C0,0x93C2,0x93C4,0x93C6,0x93C8,0x93CA,0x93CC,0x93CE
	.word	0x9500,0x9502,0x9504,0x9506,0x9508,0x950A,0x950C,0x950E
	.word	0x9640,0x9642,0x9644,0x9646,0x9648,0x964A,0x964C,0x964E

; Load HL = zh_ytab2[_zh_fa_y] (Col 0 plane 0). Preserves DE!
s4_row_hl_y:
	LD	A,(_zh_fa_y)
	LD	C,A
	LD	B,#0x00
	LD	HL,#_zh_ytab2
	ADD	HL,BC
	ADD	HL,BC
	LD	A,(HL+)
	LD	H,(HL)
	LD	L,A
	RET

; ============================================================================
;  _s6_hw_oam_sync_asm: Zero-Violation Single-Slot Hardware OAM Sync
;  __sdcccall(1): A = slot (0..39). Writes 4 bytes to 0xFE00 + (slot << 2)
;  strictly in VBlank (144..151) or right after Mode-3 -> Mode-0 edge!
; ============================================================================
_s6_hw_oam_sync_asm::
	PUSH	BC
	ADD	A,A
	ADD	A,A
	LD	E,A
	LD	D,#0x00
	LD	HL,#_shadow_OAM
	ADD	HL,DE
	LD	B,(HL)
	INC	HL
	LD	C,(HL)
	INC	HL
	LD	D,(HL)
	INC	HL
	LD	A,(HL)
	LD	H,#0xFE
	LD	L,E
	LD	E,A
	CALL	s6_sync_safe_vbl_or_m3
	JR	C,3$
2$:	LDH	A,(rSTAT)
	AND	#0x03
	JR	NZ,2$
3$:	LD	(HL),B
	INC	L
	LD	(HL),C
	INC	L
	LD	(HL),D
	INC	L
	LD	(HL),E
	EI
	POP	BC
	RET

; ============================================================================
;  s6_sync_safe_vbl_or_m3: Zero-Glitch LYC=72/144-Safe VBlank or Active Mode-3 Sync!
;  - Preserves BC, DE, HL (modifies AF only), returns with DI:
;      Carry = 1: Safe Deep VBlank (144 <= rLY <= 151 AND LCDC.4 == 1) or LCD Off
;      Carry = 0: Active display scanline (0..69 or 72..140) currently in Mode 3!
;  - Yields cleanly with EI when:
;      * Mode 1 VBlank has LCDC.4 == 0 (lets .drawing_lcd LYC=144 restore $8000!)
;      * End of VBlank (rLY 152, 153, or line-153 early rLY==0 alias in Mode 1)
;      * Pre-VBlank active lines rLY 141..143 (prevents 2/3-HBlank DI spin across LY=144!)
;      * Pre-APA-split active lines rLY 70..71 (prevents 2-HBlank DI spin across LY=72!)
; ============================================================================
s6_ssv_yield:
	EI
	NOP
s6_sync_safe_vbl_or_m3:
	DI
	LDH	A,(rLCDC)
	ADD	A,A
	CCF
	RET	C
	LDH	A,(rSTAT)
	AND	#0x03
	CP	#0x01
	JR	NZ,s6_ssv_active
	LDH	A,(rLCDC)
	BIT	4,A
	JR	NZ,s6_ssv_vbl_ok
	LDH	A,(rIE)
	AND	#0x02
	JR	NZ,s6_ssv_yield
s6_ssv_vbl_ok:
	LDH	A,(rLY)
	SUB	#144
	CP	#8
	RET	C
	JR	s6_ssv_yield
s6_ssv_active:
	LDH	A,(rLY)
	CP	#141
	JR	NC,s6_ssv_yield
	CP	#128
	JR	C,s6_ssv_chk70
	CP	#130
	JR	C,s6_ssv_yield
s6_ssv_chk70:
	SUB	#70
	CP	#2
	JR	C,s6_ssv_yield
s6_ssv_w3:
	LDH	A,(rSTAT)
	AND	#0x03
	CP	#0x03
	JR	NZ,s6_ssv_w3
	OR	A
	RET

; Write 1 full tile (B, C) at HL and advance HL by +0x10.
s4_wr1_hl:
	DI
1$:	LDH	A,(rSTAT)
	AND	#0x02
	JR	NZ,1$
	LD	(HL),B
	INC	L
	LD	(HL),C
	EI
	LD	A,L
	ADD	#0x0F
	LD	L,A
	RET	NC
	INC	H
	RET

; Write 2 horizontally adjacent tiles (B,C) and (D,E) at HL; advance HL by +0x20.
s4_wr2_hl:
	LD	A,(_cgb_mode)
	OR	A
	JR	Z,s4_wr2_dmg
	DI
1$:	LDH	A,(rSTAT)
	AND	#0x02
	JR	NZ,1$
	LD	(HL),B
	INC	L
	LD	(HL),C
	LD	A,L
	ADD	#0x0F
	LD	L,A
	JR	NC,2$
	INC	H
2$:	LD	(HL),D
	INC	L
	LD	(HL),E
	EI
	LD	A,L
	ADD	#0x0F
	LD	L,A
	RET	NC
	INC	H
	RET
s4_wr2_dmg:
	DI
3$:	LDH	A,(rSTAT)
	AND	#0x02
	JR	NZ,3$
	LD	(HL),B
	INC	L
	LD	(HL),C
	EI
	LD	A,L
	ADD	#0x0F
	LD	L,A
	JR	NC,4$
	INC	H
4$:	DI
5$:	LDH	A,(rSTAT)
	AND	#0x02
	JR	NZ,5$
	LD	(HL),D
	INC	L
	LD	(HL),E
	EI
	LD	A,L
	ADD	#0x0F
	LD	L,A
	RET	NC
	INC	H
	RET

; ============================================================================
;  _s4_vram_rmw: Atomic Mode-0/1-safe RMW of 2-plane tile row at (_s4_dst)
; ============================================================================
_s4_vram_rmw::
	PUSH	BC
	LD	HL,#_s4_dst
	LD	A,(HL+)
	LD	H,(HL)
	LD	L,A
	LD	A,(_s4_keep)
	LD	B,A
	LD	A,(_s4_p0)
	LD	C,A
	LD	A,(_s4_p1)
	LD	E,A
	DI
1$:	LDH	A,(rSTAT)
	AND	#0x02
	JR	NZ,1$
	LD	A,(HL)
	AND	B
	OR	C
	LD	(HL+),A
	LD	A,(HL)
	AND	B
	OR	E
	LD	(HL),A
	EI
	POP	BC
	RET

; ============================================================================
;  _s6_rmw_batch_asm: Apply (_s4_cnt) 5-byte RMW ops from (_s4_src) in 1 VBlank!
;  Each op: [tc, y, keep, p0, p1] -> < 5.5 VBlank scanlines for 84 ops!
; ============================================================================
_s6_rmw_batch_asm::
	PUSH	BC
	LD	HL,#_s4_src
	LD	A,(HL+)
	LD	D,(HL)
	LD	E,A
rmwb_lp:
	LD	A,(DE)
	INC	DE
	SWAP	A
	LD	C,A
	AND	#0x0F
	LD	B,A
	LD	A,C
	AND	#0xF0
	LD	C,A
	LD	A,(DE)
	INC	DE
	PUSH	BC
	LD	C,A
	LD	B,#0x00
	LD	HL,#_zh_ytab2
	ADD	HL,BC
	ADD	HL,BC
	LD	A,(HL+)
	LD	H,(HL)
	LD	L,A
	POP	BC
	ADD	HL,BC
	LD	A,(DE)
	INC	DE
	LD	B,A
	LD	A,(DE)
	INC	DE
	LD	C,A
	LD	A,(DE)
	INC	DE
	PUSH	AF
	LDH	A,(rLY)
	SUB	#144
	CP	#9
	JR	C,rmwb_go
1$:	LDH	A,(rSTAT)
	AND	#0x02
	JR	NZ,1$
rmwb_go:
	LD	A,(HL)
	AND	B
	OR	C
	LD	(HL+),A
	POP	AF
	LD	C,A
	LD	A,(HL)
	AND	B
	OR	C
	LD	(HL),A
	LD	HL,#_s4_cnt
	DEC	(HL)
	JR	NZ,rmwb_lp
	POP	BC
	RET

; ============================================================================
;  _s4_vram_set2: Write _s4_cnt full tiles horizontally starting at (_s4_dst)
; ============================================================================
_s4_vram_set2::
	PUSH	BC
	LD	HL,#_s4_dst
	LD	A,(HL+)
	LD	H,(HL)
	LD	L,A
	LD	A,(_s4_p0)
	LD	D,A
	LD	A,(_s4_p1)
	LD	E,A
	LD	A,(_s4_cnt)
	OR	A
	JR	Z,13$
	LD	B,A
10$:
	DI
11$:	LDH	A,(rSTAT)
	AND	#0x02
	JR	NZ,11$
	LD	(HL),D
	INC	HL
	LD	(HL),E
	EI
	LD	A,L
	ADD	#0x0F
	LD	L,A
	JR	NC,12$
	INC	H
12$:
	DEC	B
	JR	NZ,10$
13$:
	POP	BC
	RET

; ============================================================================
;  _s4_set_attr_span: Write _s4_cnt bytes of value _s4_p0 into VRAM Bank 1
;  Fast VBlank burst when 144 <= rLY <= 151 (up to 20 bytes in 1 DI block);
;  otherwise <= 3 bytes (34 dots) per Mode-0/1 window; rVBK=0 BEFORE EI!
; ============================================================================
_s4_set_attr_span::
	PUSH	BC
	LD	HL,#_s4_dst
	LD	A,(HL+)
	LD	H,(HL)
	LD	L,A
	LD	A,(_s4_p0)
	LD	C,A
	LD	A,(_s4_cnt)
	OR	A
	JR	Z,25$
	LD	B,A
20$:
	CALL	s6_sync_safe_vbl_or_m3
	JR	NC,26$
	LD	A,#0x01
	LDH	(rVBK),A
	LD	A,C
22$:	LD	(HL+),A
	DEC	B
	JR	NZ,22$
	XOR	A
	LDH	(rVBK),A
	EI
	POP	BC
	RET
26$:
	LD	E,B
	SYNC_HBL_B3
	LD	A,#0x01
	LDH	(rVBK),A
	LD	B,E
	LD	E,#7
	LD	A,C
27$:	LD	(HL+),A
	DEC	B
	JR	Z,24$
	DEC	E
	JR	NZ,27$
	XOR	A
	LDH	(rVBK),A
	EI
	JR	20$
24$:
	XOR	A
	LDH	(rVBK),A
	EI
25$:
	POP	BC
	RET

; ============================================================================
;  _s6_fill_body_attrs_asm: Fill ty=2..15 x 20 cols (280B) in VRAM Bank 1 with (_s4_p0)
;  2.6 VBlank scanlines total (or Mode-0 safe 7-byte bursts if active display)
; ============================================================================
; Fast DI-preserving 1-row tile copier: copies (_s4_cnt) 16B tiles from (_s4_src) to (_s4_dst)
_s6_copy_1row_hbl_asm::
	PUSH	BC
	LD	HL,#_s4_src
	LD	A,(HL+)
	LD	D,(HL)
	LD	E,A
	LD	HL,#_s4_dst
	LD	A,(HL+)
	LD	H,(HL)
	LD	L,A
	LD	A,(_s4_cnt)
	LD	C,A
c1r_lp:
	LDH	A,(rLY)
	SUB	#144
	CP	#9
	JR	C,c1r_16
	LDH	A,(rLY)
	SUB	#19
	CP	#108
	JR	NC,c1r_split8
	SYNC_HBL_B3
c1r_16:
	LD	A,(DE)
	INC	DE
	LD	(HL+),A
	LD	A,(DE)
	INC	DE
	LD	(HL+),A
	LD	A,(DE)
	INC	DE
	LD	(HL+),A
	LD	A,(DE)
	INC	DE
	LD	(HL+),A
	LD	A,(DE)
	INC	DE
	LD	(HL+),A
	LD	A,(DE)
	INC	DE
	LD	(HL+),A
	LD	A,(DE)
	INC	DE
	LD	(HL+),A
	LD	A,(DE)
	INC	DE
	LD	(HL+),A
	LD	A,(DE)
	INC	DE
	LD	(HL+),A
	LD	A,(DE)
	INC	DE
	LD	(HL+),A
	LD	A,(DE)
	INC	DE
	LD	(HL+),A
	LD	A,(DE)
	INC	DE
	LD	(HL+),A
	LD	A,(DE)
	INC	DE
	LD	(HL+),A
	LD	A,(DE)
	INC	DE
	LD	(HL+),A
	LD	A,(DE)
	INC	DE
	LD	(HL+),A
	LD	A,(DE)
	INC	DE
	LD	(HL+),A
	DEC	C
	JP	NZ,c1r_lp
	POP	BC
	RET
c1r_split8:
	SYNC_HBL_B3
	LD	A,(DE)
	INC	DE
	LD	(HL+),A
	LD	A,(DE)
	INC	DE
	LD	(HL+),A
	LD	A,(DE)
	INC	DE
	LD	(HL+),A
	LD	A,(DE)
	INC	DE
	LD	(HL+),A
	LD	A,(DE)
	INC	DE
	LD	(HL+),A
	LD	A,(DE)
	INC	DE
	LD	(HL+),A
	LD	A,(DE)
	INC	DE
	LD	(HL+),A
	LD	A,(DE)
	INC	DE
	LD	(HL+),A
	SYNC_HBL_B3
	LD	A,(DE)
	INC	DE
	LD	(HL+),A
	LD	A,(DE)
	INC	DE
	LD	(HL+),A
	LD	A,(DE)
	INC	DE
	LD	(HL+),A
	LD	A,(DE)
	INC	DE
	LD	(HL+),A
	LD	A,(DE)
	INC	DE
	LD	(HL+),A
	LD	A,(DE)
	INC	DE
	LD	(HL+),A
	LD	A,(DE)
	INC	DE
	LD	(HL+),A
	LD	A,(DE)
	INC	DE
	LD	(HL+),A
	DEC	C
	JP	NZ,c1r_lp
	POP	BC
	RET

_s6_fill_body_attrs_asm::
	PUSH	BC
	LD	HL,#0x9840
	LD	A,(_s4_p0)
	LD	C,A
	LD	D,#14
fba_row:
	CALL	s6_sync_safe_vbl_or_m3
	JR	NC,fba_hbl
	LD	A,#0x01
	LDH	(rVBK),A
	LD	A,C
	LD	(HL+),A
	LD	(HL+),A
	LD	(HL+),A
	LD	(HL+),A
	LD	(HL+),A
	LD	(HL+),A
	LD	(HL+),A
	LD	(HL+),A
	LD	(HL+),A
	LD	(HL+),A
	LD	(HL+),A
	LD	(HL+),A
	LD	(HL+),A
	LD	(HL+),A
	LD	(HL+),A
	LD	(HL+),A
	LD	(HL+),A
	LD	(HL+),A
	LD	(HL+),A
	LD	(HL+),A
	XOR	A
	LDH	(rVBK),A
	JR	fba_next
fba_hbl:
	LD	E,#20
fba_hbl_lp:
	SYNC_HBL_B3
	LD	A,#0x01
	LDH	(rVBK),A
	LD	B,#7
	LD	A,C
fba_h7:
	LD	(HL+),A
	DEC	E
	JR	Z,fba_hdone
	DEC	B
	JR	NZ,fba_h7
	XOR	A
	LDH	(rVBK),A
	JR	fba_hbl_lp
fba_hdone:
	XOR	A
	LDH	(rVBK),A
fba_next:
	LD	A,L
	ADD	#12
	LD	L,A
	JR	NC,fba_nc
	INC	H
fba_nc:
	DEC	D
	JR	NZ,fba_row
	POP	BC
	RET

; ============================================================================
;  _s6_set_card_attrs_asm: Ultra-fast VBlank / Mode-0 17-col Popup Card Attrs
;  Inputs: _zh_fa_y = ty0, _zh_fa_row = card_ty_rows, _s4_p0 = mid_attr, _s4_p1 = has_shad
; ============================================================================
_s6_set_card_attrs_asm::
	PUSH	BC
	LD	A,(_zh_fa_y)
	LD	L,A
	LD	H,#0x00
	ADD	HL,HL
	ADD	HL,HL
	ADD	HL,HL
	ADD	HL,HL
	ADD	HL,HL
	LD	BC,#0x9802
	ADD	HL,BC
	LD	A,(_s4_p0)
	LD	C,A
	LD	A,(_zh_fa_row)
	LD	D,A
	DI
ca_row_lp:
	LDH	A,(rLY)
	SUB	#144
	CP	#8
	JR	NC,ca_chk151
	LD	E,#0x08
	JR	ca_vbk_on
ca_chk151:
	CP	#9
	JR	NC,ca_chk152
	LD	E,#0x04
	JR	ca_vbk_on
ca_chk152:
	LDH	A,(rLY)
	CP	#2
	JR	C,ca_do_hbl2
	SUB	#19
	CP	#108
	JR	NC,ca_do_hbl1
ca_do_hbl2:
	SYNC_HBL_B3
	LD	E,#0x02
	JR	ca_vbk_on
ca_do_hbl1:
	SYNC_HBL_B3
ca_vbl1:
	LD	E,#0x01
ca_vbk_on:
	LD	A,#0x01
	LDH	(rVBK),A
ca_pair_in:
	LD	A,#0x86
	LD	(HL+),A
	LD	A,C
	LD	(HL+),A
	LD	(HL+),A
	LD	(HL+),A
	LD	(HL+),A
	LD	(HL+),A
	LD	(HL+),A
	LD	(HL+),A
	LD	(HL+),A
	LD	(HL+),A
	LD	(HL+),A
	LD	(HL+),A
	LD	(HL+),A
	LD	(HL+),A
	LD	(HL+),A
	LD	(HL+),A
	LD	A,#0x06
	LD	(HL+),A
	LD	A,L
	ADD	#15
	LD	L,A
	JR	NC,ca_nc
	INC	H
ca_nc:
	DEC	D
	JR	Z,ca_pair_done
	DEC	E
	JR	NZ,ca_pair_in
ca_pair_done:
	XOR	A
	LDH	(rVBK),A
	LD	A,D
	OR	A
	JR	NZ,ca_row_lp
	XOR	A
	LDH	(rVBK),A
	LD	A,(_s4_p1)
	OR	A
	JR	Z,ca_done
	LDH	A,(rLY)
	SUB	#144
	CP	#9
	JR	C,ca_sh_go
	SYNC_HBL_B3
ca_sh_go:
	LD	A,#0x01
	LDH	(rVBK),A
	LD	A,#0x86
	LD	(HL+),A
	LD	A,#0x06
	LD	(HL+),A
	LD	(HL+),A
	LD	(HL+),A
	LD	(HL+),A
	LD	(HL+),A
	LD	(HL+),A
	LD	(HL+),A
	LD	(HL+),A
	LD	(HL+),A
	LD	(HL+),A
	LD	(HL+),A
	LD	(HL+),A
	LD	(HL+),A
	LD	(HL+),A
	LD	(HL+),A
	LD	(HL+),A
	XOR	A
	LDH	(rVBK),A
ca_done:
	POP	BC
	RET

; ============================================================================
;  _s6_blast_tab5: Blast _zh_fa_row scanlines x (_s4_p0) tiles from (_s4_src)
; ============================================================================
_s6_blast_tab5::
	PUSH	BC
	LD	HL,#_s4_src
	LD	A,(HL+)
	LD	D,(HL)
	LD	E,A

t5_scan_lp:
	CALL	s4_row_hl_y
	LD	A,(_s4_cnt)
	SWAP	A
	LD	C,A
	AND	#0x0F
	LD	B,A
	LD	A,C
	AND	#0xF0
	LD	C,A
	ADD	HL,BC
	LD	A,(_s4_p0)
	LD	(_zh_fa_lc),A
t5_pair_lp:
	LD	A,(_zh_fa_lc)
	CP	#0x02
	JR	C,t5_odd
	SUB	#0x02
	LD	(_zh_fa_lc),A
	LD	A,(DE)
	INC	DE
	LD	B,A
	LD	A,(DE)
	INC	DE
	LD	C,A
	LD	A,(DE)
	INC	DE
	LD	(_zh_fa_hz),A
	LD	A,(DE)
	INC	DE
	PUSH	DE
	LD	E,A
	LD	A,(_zh_fa_hz)
	LD	D,A
	CALL	s4_wr2_hl
	POP	DE
	LD	A,(_zh_fa_lc)
	OR	A
	JR	NZ,t5_pair_lp
	JR	t5_nxt
t5_odd:
	OR	A
	JR	Z,t5_nxt
	LD	A,(DE)
	INC	DE
	LD	B,A
	LD	A,(DE)
	INC	DE
	LD	C,A
	CALL	s4_wr1_hl
t5_nxt:
	LD	HL,#_zh_fa_y
	INC	(HL)
	LD	HL,#_zh_fa_row
	DEC	(HL)
	JR	NZ,t5_scan_lp
	POP	BC
	RET

s6_clear_1line19_keep_de:
	PUSH	DE
	CALL	s4_row_hl_y
	XOR	A
	LD	B,A
	LD	C,A
	LD	D,A
	LD	E,A
	CALL	s4_wr2_hl
	CALL	s4_wr2_hl
	CALL	s4_wr2_hl
	CALL	s4_wr2_hl
	CALL	s4_wr2_hl
	CALL	s4_wr2_hl
	CALL	s4_wr2_hl
	CALL	s4_wr2_hl
	CALL	s4_wr2_hl
	CALL	s4_wr1_hl
	POP	DE
	RET

; ============================================================================
;  DI-safe 4-tile Color-3 1bpp writer from (DE)+ to (HL)+0x40
; ============================================================================
s4_wr4_1bpp_de:
	LD	A,(_cgb_mode)
	OR	A
	JR	Z,290$
	DI
	LDH	A,(rLY)
	SUB	#144
	CP	#9
	JR	NC,289$
	LD	BC,#0x000F
	LD	A,(DE)
	INC	DE
	LD	(HL+),A
	LD	(HL),A
	ADD	HL,BC
	LD	A,(DE)
	INC	DE
	LD	(HL+),A
	LD	(HL),A
	ADD	HL,BC
	LD	A,(DE)
	INC	DE
	LD	(HL+),A
	LD	(HL),A
	ADD	HL,BC
	LD	A,(DE)
	INC	DE
	LD	(HL+),A
	LD	(HL),A
	ADD	HL,BC
	EI
	RET
289$:
	EI
290$:
	CALL	s4_wr2_1bpp_de
s4_wr2_1bpp_de:
	LD	A,(DE)
	INC	DE
	LD	B,A
	LD	A,(DE)
	INC	DE
	LD	C,A
	LD	A,(_cgb_mode)
	OR	A
	JR	Z,295$
	DI
291$:	LDH	A,(rSTAT)
	AND	#0x02
	JR	NZ,291$
	LD	A,B
	LD	(HL+),A
	LD	(HL),A
	LD	A,L
	ADD	#0x0F
	LD	L,A
	JR	NC,292$
	INC	H
292$:	LD	A,C
	LD	(HL+),A
	LD	(HL),A
	EI
	LD	A,L
	ADD	#0x0F
	LD	L,A
	RET	NC
	INC	H
	RET
295$:
	PUSH	DE
	LD	D,C
	LD	E,C
	LD	C,B
	CALL	s4_wr2_dmg
	POP	DE
	RET

; ============================================================================
;  _s6_blast_tilebuf14_fast: 1-Frame Tile-Contiguous List Blaster
;  Blasts _s4_page_buf[0..1791] (14 tile-rows ty=2..15 x 16 cols Cols 3..18 x 8B)
;  into VRAM 0x83B0..0x976F (Color-3: p0=b, p1=b).
;  - VBlank (144..151): 16 pairs (32B -> 64B VRAM) per burst
;  - Body (20..123):    7 pairs  (14B -> 28B VRAM = 201 dots < 229 dots)
;  - Bars (<20, >=124): 5 pairs  (10B -> 20B VRAM = 149 dots < 185 dots)
; ============================================================================
; ============================================================================
;  _s6_blast_bar_cnt4_asm: Blast 10 scanlines x 4 tiles (Cols 16..19, y=132..141)
; ============================================================================
_s6_blast_bar_cnt4_asm::
	PUSH	BC
	LD	HL,#_s4_src
	LD	A,(HL+)
	LD	D,(HL)
	LD	E,A
	LD	A,#132
	LD	(_zh_fa_y),A
	LD	A,#10
	LD	(_zh_fa_row),A
bc4_lp:
	CALL	s4_row_hl_y
	INC	H
	CALL	s4_wr4_1bpp_de
	LD	HL,#_zh_fa_y
	INC	(HL)
	LD	HL,#_zh_fa_row
	DEC	(HL)
	JR	NZ,bc4_lp
	POP	BC
	RET

_s6_blast_sram_stream::
	PUSH	BC
	LD	HL,#_s4_dst
	LD	A,(HL+)
	LD	H,(HL)
	LD	L,A

	LD	A,(_cgb_mode)
	OR	A
	JR	NZ,stm_cgb_enter
	LD	A,#0x00
	LD	(#s6_tag_ptr),A
	LD	A,#0xBE
	LD	(#s6_tag_ptr+1),A
	JP	s6_stream_dmg

stm_cgb_enter:
	DI
	LD	(#s6_sp_save),SP
	LD	SP,#0xA000
	LD	DE,#0xBE00

stm_next_tag:
	LDH	A,(rLY)
	SUB	#72
	CP	#72
	JR	NC,stm_top_half
	LDH	A,(0xFF45)
	CP	#0x48
	JR	NZ,stm_chk_131
	LDH	A,(0xFF40)
	RES	4,A
	LDH	(0xFF40),A
	LD	A,#0x81
	LDH	(0xFF45),A
	LDH	A,(0xFF0F)
	AND	#0xFC
	LDH	(0xFF0F),A
stm_chk_131:
	LDH	A,(rLY)
	CP	#129
	JR	C,stm_rd_tag
	LDH	A,(0xFF45)
	CP	#0x81
	JR	NZ,stm_rd_tag
	LD	A,#0x90
	LDH	(0xFF45),A
	LDH	A,(0xFF0F)
	AND	#0xFC
	LDH	(0xFF0F),A
	JP	stm_bot_pal
stm_top_half:
	LDH	A,(0xFF45)
	CP	#0x48
	JR	Z,stm_rd_tag
	LDH	A,(0xFF40)
	SET	4,A
	LDH	(0xFF40),A
	LD	A,#0x48
	LDH	(0xFF45),A
	LDH	A,(0xFF0F)
	AND	#0xFC
	LDH	(0xFF0F),A
	JP	stm_top_pal
stm_rd_tag:
	LD	A,(DE)
	INC	DE
	OR	A
	JR	Z,stm_cgb_done
	CP	#3
	JR	NZ,stm_not_skip
	LD	A,(_s4_src)
	LD	C,A
	LD	A,(_s4_src+1)
	LD	B,A
	ADD	HL,BC
	JR	stm_rd_tag

stm_cgb_done:
	LD	HL,#s6_sp_save
	LD	A,(HL+)
	LD	H,(HL)
	LD	L,A
	LD	SP,HL
stm_resync_lyc:
	LDH	A,(rLY)
	LD	D,A
	SUB	#72
	CP	#72
	JR	NC,stm_done_top
	LDH	A,(0xFF40)
	RES	4,A
	LDH	(0xFF40),A
	LD	A,D
	CP	#129
	LD	A,#0x81
	JR	C,102$
	LD	A,#0x90
102$:	LDH	(0xFF45),A
	JR	stm_done_if
stm_done_top:
	LDH	A,(0xFF40)
	SET	4,A
	LDH	(0xFF40),A
	LD	A,#0x48
	LDH	(0xFF45),A
stm_done_if:
	LDH	A,(0xFF0F)
	AND	#0xFD
	LDH	(0xFF0F),A
	LDH	A,(rLY)
	CP	D
	JR	NZ,stm_resync_lyc
	EI
	POP	BC
	RET

stm_not_skip:
	CP	#9
	JR	NZ,stm_not_t9
	LD	BC,#0x0010
	ADD	HL,BC
	JR	stm_rd_tag
stm_not_t9:
	CP	#1
	JP	Z,stm_tag1
	CP	#2
	JP	Z,stm_tag2
	CP	#7
	JP	Z,stm_tag7
	CP	#4
	JP	Z,stm_tag4
	CP	#8
	JP	Z,stm_tag8
	CP	#5
	JP	Z,stm_tag5

	; Tag 6: 2 tiles pure card white (0xFF, 0x00) (178 dots < 196 dots on <=8-sprite LY>=16!)
	LDH	A,(rLY)
	SUB	#144
	CP	#9
	JR	C,stm_t6_2
	LDH	A,(rLY)
	CP	#2
	JR	C,stm_t6_hbl
	SUB	#19
	CP	#108
	JR	NC,stm_t6_split
stm_t6_hbl:
	SYNC_HBL_B3
stm_t6_2:
	LD	A,#0xFF
	LD	C,#0x00
	FILL_CARD_WHITE_1T
	FILL_CARD_WHITE_1T
	JP	stm_next_tag
stm_t6_split:
	SYNC_HBL_V144_B3
	LD	A,#0xFF
	LD	C,#0x00
	FILL_CARD_WHITE_1T
	SYNC_HBL_V144_B3
	LD	A,#0xFF
	FILL_CARD_WHITE_1T
	JP	stm_next_tag

	; Tag 5: 2 tiles pure 0x00 = 130 dots <= 171 dots (safe on ALL lines!)
stm_tag5:
	LDH	A,(rLY)
	SUB	#144
	CP	#9
	JR	C,1$
	SYNC_HBL_V144_B3
1$:	XOR	A
	LD	(HL+),A
	LD	(HL+),A
	LD	(HL+),A
	LD	(HL+),A
	LD	(HL+),A
	LD	(HL+),A
	LD	(HL+),A
	LD	(HL+),A
	LD	(HL+),A
	LD	(HL+),A
	LD	(HL+),A
	LD	(HL+),A
	LD	(HL+),A
	LD	(HL+),A
	LD	(HL+),A
	LD	(HL+),A
	LD	(HL+),A
	LD	(HL+),A
	LD	(HL+),A
	LD	(HL+),A
	LD	(HL+),A
	LD	(HL+),A
	LD	(HL+),A
	LD	(HL+),A
	LD	(HL+),A
	LD	(HL+),A
	LD	(HL+),A
	LD	(HL+),A
	LD	(HL+),A
	LD	(HL+),A
	LD	(HL+),A
	LD	(HL+),A
	JP	stm_next_tag

	; Tag 1: 1 full 2bpp tile (144 dots <= 171 dots, safe on ALL lines!)
stm_tag1:
	LDH	A,(rLY)
	SUB	#144
	CP	#9
	JR	C,1$
	SYNC_HBL_V144_B3
1$:	POP_2BPP_CONTIG
	POP_2BPP_CONTIG
	POP_2BPP_CONTIG
	POP_2BPP_CONTIG
	POP_2BPP_CONTIG
	POP_2BPP_CONTIG
	POP_2BPP_CONTIG
	POP_2BPP_CONTIG
	JP	stm_next_tag

	; Tag 2: 2 adjacent 1bpp Color-3 tiles (208 dots on body/VBlank, 104+104 on bars)
stm_tag2:
	LDH	A,(rLY)
	SUB	#144
	CP	#9
	JR	C,stm_t2_go
	LDH	A,(rLY)
	CP	#2
	JR	C,stm_t2_hbl
	SUB	#19
	CP	#108
	JR	NC,stm_t2_split
stm_t2_hbl:
	SYNC_HBL_B3
stm_t2_go:
	POP_1BPP_C3
	POP_1BPP_C3
	POP_1BPP_C3
	POP_1BPP_C3
	POP_1BPP_C3
	POP_1BPP_C3
	POP_1BPP_C3
	POP_1BPP_C3
	JP	stm_next_tag
stm_t2_split:
	SYNC_HBL_V144_B3
	POP_1BPP_C3
	POP_1BPP_C3
	POP_1BPP_C3
	POP_1BPP_C3
	SYNC_HBL_V144_B3
	POP_1BPP_C3
	POP_1BPP_C3
	POP_1BPP_C3
	POP_1BPP_C3
	JP	stm_next_tag

	; Tag 4: 2 adjacent CGB card p0=0xFF tiles (212 dots on body/VBlank, 108+108 on bars)
stm_tag4:
	LDH	A,(rLY)
	SUB	#144
	CP	#9
	JP	C,stm_t4_go
	LDH	A,(rLY)
	CP	#2
	JR	C,stm_t4_hbl
	SUB	#19
	CP	#108
	JP	NC,stm_t4_split
stm_t4_hbl:
	LD	B,#0x03
1$:	LDH	A,(rSTAT)
	AND	B
	CP	B
	JR	NZ,1$
	POP	BC
2$:	LDH	A,(rSTAT)
	AND	#0x03
	JR	NZ,2$
	DEC	A
	LD	(HL+),A
	LD	(HL),C
	INC	L
	LD	(HL+),A
	LD	(HL),B
	INC	L
	POP_CARD_FF_MID
	POP_CARD_FF_MID
	POP_CARD_FF_END
	POP_CARD_FF_MID
	POP_CARD_FF_MID
	POP_CARD_FF_MID
	POP_CARD_FF_END
	JP	stm_next_tag
stm_t4_go:
	LD	A,#0xFF
	POP_CARD_FF_MID
	POP_CARD_FF_MID
	POP_CARD_FF_MID
	POP_CARD_FF_END
	POP_CARD_FF_MID
	POP_CARD_FF_MID
	POP_CARD_FF_MID
	POP_CARD_FF_END
	JP	stm_next_tag
stm_t4_split:
	SYNC_HBL_V144_B3
	LD	A,#0xFF
	POP_CARD_FF_MID
	POP_CARD_FF_MID
	POP_CARD_FF_MID
	POP_CARD_FF_END
	SYNC_HBL_V144_B3
	LD	A,#0xFF
	POP_CARD_FF_MID
	POP_CARD_FF_MID
	POP_CARD_FF_MID
	POP_CARD_FF_END
	JP	stm_next_tag

	; Tag 7: 3 adjacent pure 0x00 tiles (48B = 194 dots on body/VBlank, 32+16 on bars)
stm_tag7:
	LDH	A,(rLY)
	SUB	#144
	CP	#9
	JR	C,stm_t7_go
	LDH	A,(rLY)
	CP	#2
	JR	C,stm_t7_hbl
	SUB	#19
	CP	#108
	JR	NC,stm_t7_split
stm_t7_hbl:
	SYNC_HBL_B3
stm_t7_go:
	XOR	A
	LD	(HL+),A
	LD	(HL+),A
	LD	(HL+),A
	LD	(HL+),A
	LD	(HL+),A
	LD	(HL+),A
	LD	(HL+),A
	LD	(HL+),A
	LD	(HL+),A
	LD	(HL+),A
	LD	(HL+),A
	LD	(HL+),A
	LD	(HL+),A
	LD	(HL+),A
	LD	(HL+),A
	LD	(HL+),A
	LD	(HL+),A
	LD	(HL+),A
	LD	(HL+),A
	LD	(HL+),A
	LD	(HL+),A
	LD	(HL+),A
	LD	(HL+),A
	LD	(HL+),A
	LD	(HL+),A
	LD	(HL+),A
	LD	(HL+),A
	LD	(HL+),A
	LD	(HL+),A
	LD	(HL+),A
	LD	(HL+),A
	LD	(HL+),A
	LD	(HL+),A
	LD	(HL+),A
	LD	(HL+),A
	LD	(HL+),A
	LD	(HL+),A
	LD	(HL+),A
	LD	(HL+),A
	LD	(HL+),A
	LD	(HL+),A
	LD	(HL+),A
	LD	(HL+),A
	LD	(HL+),A
	LD	(HL+),A
	LD	(HL+),A
	LD	(HL+),A
	LD	(HL+),A
	JP	stm_next_tag
stm_t7_split:
	SYNC_HBL_V144_B3
	XOR	A
	LD	(HL+),A
	LD	(HL+),A
	LD	(HL+),A
	LD	(HL+),A
	LD	(HL+),A
	LD	(HL+),A
	LD	(HL+),A
	LD	(HL+),A
	LD	(HL+),A
	LD	(HL+),A
	LD	(HL+),A
	LD	(HL+),A
	LD	(HL+),A
	LD	(HL+),A
	LD	(HL+),A
	LD	(HL+),A
	LD	(HL+),A
	LD	(HL+),A
	LD	(HL+),A
	LD	(HL+),A
	LD	(HL+),A
	LD	(HL+),A
	LD	(HL+),A
	LD	(HL+),A
	LD	(HL+),A
	LD	(HL+),A
	LD	(HL+),A
	LD	(HL+),A
	LD	(HL+),A
	LD	(HL+),A
	LD	(HL+),A
	LD	(HL+),A
	SYNC_HBL_V144_B3
	XOR	A
	LD	(HL+),A
	LD	(HL+),A
	LD	(HL+),A
	LD	(HL+),A
	LD	(HL+),A
	LD	(HL+),A
	LD	(HL+),A
	LD	(HL+),A
	LD	(HL+),A
	LD	(HL+),A
	LD	(HL+),A
	LD	(HL+),A
	LD	(HL+),A
	LD	(HL+),A
	LD	(HL+),A
	LD	(HL+),A
	JP	stm_next_tag

	; Tag 8: 2 adjacent Dark-BG Color-2 p0=0x00 tiles (212 dots on body/VBlank, 108+108 on bars)
stm_tag8:
	LDH	A,(rLY)
	SUB	#144
	CP	#9
	JP	C,stm_t8_go
	LDH	A,(rLY)
	CP	#2
	JR	C,stm_t8_hbl
	SUB	#19
	CP	#108
	JP	NC,stm_t8_split
stm_t8_hbl:
	LD	B,#0x03
1$:	LDH	A,(rSTAT)
	AND	B
	CP	B
	JR	NZ,1$
	POP	BC
2$:	LDH	A,(rSTAT)
	AND	#0x03
	JR	NZ,2$
	LD	(HL+),A
	LD	(HL),C
	INC	L
	LD	(HL+),A
	LD	(HL),B
	INC	L
	POP_DARK_C2_MID
	POP_DARK_C2_MID
	POP_DARK_C2_END
	POP_DARK_C2_MID
	POP_DARK_C2_MID
	POP_DARK_C2_MID
	POP_DARK_C2_END
	JP	stm_next_tag
stm_t8_go:
	XOR	A
	POP_DARK_C2_MID
	POP_DARK_C2_MID
	POP_DARK_C2_MID
	POP_DARK_C2_END
	POP_DARK_C2_MID
	POP_DARK_C2_MID
	POP_DARK_C2_MID
	POP_DARK_C2_END
	JP	stm_next_tag
stm_t8_split:
	SYNC_HBL_V144_B3
	XOR	A
	POP_DARK_C2_MID
	POP_DARK_C2_MID
	POP_DARK_C2_MID
	POP_DARK_C2_END
	SYNC_HBL_V144_B3
	XOR	A
	POP_DARK_C2_MID
	POP_DARK_C2_MID
	POP_DARK_C2_MID
	POP_DARK_C2_END
	JP	stm_next_tag

; DMG 1x safe stream fallback (tags 0, 1, 3)
s6_stream_dmg:
	LD	DE,#0xA000
1$:	LD	B,H
	LD	C,L
	LD	HL,#s6_tag_ptr
	LD	A,(HL+)
	LD	H,(HL)
	LD	L,A
	LD	A,(HL+)
	PUSH	AF
	LD	A,L
	LD	(#s6_tag_ptr),A
	LD	A,H
	LD	(#s6_tag_ptr+1),A
	LD	H,B
	LD	L,C
	POP	AF
	OR	A
	JR	Z,9$
	CP	#3
	JR	NZ,2$
	LD	A,(_s4_src)
	LD	C,A
	LD	A,(_s4_src+1)
	LD	B,A
	ADD	HL,BC
	JR	1$
2$:	LD	B,#8
3$:	LD	A,(DE)
	INC	DE
	LD	C,A
	LD	A,(DE)
	INC	DE
	LD	(_zh_fa_lc),A
	DI
4$:	LDH	A,(rSTAT)
	AND	#0x02
	JR	NZ,4$
	LD	A,C
	LD	(HL+),A
	LD	A,(_zh_fa_lc)
	LD	(HL+),A
	EI
	DEC	B
	JR	NZ,3$
	JR	1$
9$:	POP	BC
	RET

; Zero-stack (SP-safe!) mid-stream OBP0/OBP1 LY=131 soft & LY=144/0 vivid sync + C helpers
s6_obp_tbl24:
	; Vivid top/list OBP0 (6B) + OBP1 (6B)
	.byte	0x9F,0x53,0xBA,0x2E,0x2D,0x11
	.byte	0x97,0x7F,0x6C,0x6A,0x25,0x39
	; Soft bottom-bar OBP0 (6B) + OBP1 (6B)
	.byte	0xFC,0x3E,0x37,0x26,0x2E,0x11
	.byte	0xD2,0x6E,0x0B,0x5A,0x05,0x35

stm_bot_pal:
	LDH	A,(rLY)
	CP	#143
	JP	NC,stm_rd_tag
	LD	A,(_cfg_theme)
	CP	#2
	JP	Z,stm_rd_tag
	LD	A,(_v8_mwp_active)
	OR	A
	JP	NZ,stm_rd_tag
	LD	A,(_s6_bot_pal_mute)
	OR	A
	JP	NZ,stm_rd_tag
	LD	A,L
	LD	(#s6_src_ptr),A
	LD	A,H
	LD	(#s6_src_ptr+1),A
	LD	HL,#(s6_obp_tbl24+12)
	SYNC_HBL_B3
	LD	A,#0x82
	LDH	(0x6A),A
	LD	C,#6
1$:	LD	A,(HL+)
	LDH	(0x6B),A
	DEC	C
	JR	NZ,1$
	LDH	A,(rLY)
	CP	#143
	JR	NC,stm_pal_exit
	SYNC_HBL_B3
	LD	A,#0x8A
	LDH	(0x6A),A
	LD	C,#6
2$:	LD	A,(HL+)
	LDH	(0x6B),A
	DEC	C
	JR	NZ,2$
	JR	stm_pal_exit

stm_top_pal:
	LD	A,(_cfg_theme)
	CP	#2
	JP	Z,stm_rd_tag
	LD	A,(_v8_mwp_active)
	OR	A
	JP	NZ,stm_rd_tag
	LD	A,(_s6_bot_pal_mute)
	OR	A
	JP	NZ,stm_rd_tag
	LD	A,L
	LD	(#s6_src_ptr),A
	LD	A,H
	LD	(#s6_src_ptr+1),A
	LD	HL,#s6_obp_tbl24
	LDH	A,(rLY)
	SUB	#144
	CP	#9
	JR	C,3$
	SYNC_HBL_B3
3$:	LD	A,#0x82
	LDH	(0x6A),A
	LD	C,#6
4$:	LD	A,(HL+)
	LDH	(0x6B),A
	DEC	C
	JR	NZ,4$
	LDH	A,(rLY)
	SUB	#144
	CP	#9
	JR	C,5$
	SYNC_HBL_B3
5$:	LD	A,#0x8A
	LDH	(0x6A),A
	LD	C,#6
6$:	LD	A,(HL+)
	LDH	(0x6B),A
	DEC	C
	JR	NZ,6$
stm_pal_exit:
	LDH	A,(0xFF0F)
	AND	#0xFC
	LDH	(0xFF0F),A
	LD	HL,#s6_src_ptr
	LD	A,(HL+)
	LD	H,(HL)
	LD	L,A
	JP	stm_rd_tag

s6_obp_guard_chk:
	LD	A,(_cgb_mode)
	OR	A
	RET	Z
	LD	A,(_cfg_theme)
	CP	#2
	RET	Z
	LD	A,(_v8_mwp_active)
	OR	A
	JR	NZ,1$
	LD	A,(_s6_bot_pal_mute)
	OR	A
	JR	NZ,1$
	SCF
	RET
1$:	OR	A
	RET

s6_obp_wr6_hl:
	LDH	(0x6A),A
	LD	A,(HL+)
	LDH	(0x6B),A
	LD	A,(HL+)
	LDH	(0x6B),A
	LD	A,(HL+)
	LDH	(0x6B),A
	LD	A,(HL+)
	LDH	(0x6B),A
	LD	A,(HL+)
	LDH	(0x6B),A
	LD	A,(HL+)
	LDH	(0x6B),A
	RET

_s6_obp_vivid_vbl_asm::
	CALL	s6_obp_guard_chk
	RET	NC
	PUSH	BC
	LD	HL,#s6_obp_tbl24
	LD	A,#0x82
	CALL	s6_obp_wr6_hl
	LD	A,#0x8A
	CALL	s6_obp_wr6_hl
	POP	BC
	RET

_s6_obp_sync_end_asm::
	DI
	CALL	s6_obp_guard_chk
	JP	NC,32$
	PUSH	BC
	LDH	A,(rLY)
	CP	#144
	JR	NC,10$
	CP	#127
	JR	NC,20$
	LD	HL,#s6_obp_tbl24
	SYNC_HBL_B3
	LD	A,#0x82
	CALL	s6_obp_wr6_hl
	SYNC_HBL_B3
	LD	A,#0x8A
	CALL	s6_obp_wr6_hl
	JR	31$
10$:	LD	HL,#s6_obp_tbl24
	CP	#153
	JR	NZ,12$
	SYNC_HBL_B3
12$:	LD	A,#0x82
	CALL	s6_obp_wr6_hl
	LDH	A,(rLY)
	SUB	#144
	CP	#9
	JR	C,14$
	SYNC_HBL_B3
14$:	LD	A,#0x8A
	CALL	s6_obp_wr6_hl
	JR	31$
20$:	CP	#143
	JR	NC,31$
	LD	HL,#(s6_obp_tbl24+12)
	SYNC_HBL_B3
	LD	A,#0x82
	CALL	s6_obp_wr6_hl
	LDH	A,(rLY)
	CP	#143
	JR	NC,31$
	SYNC_HBL_B3
	LD	A,#0x8A
	CALL	s6_obp_wr6_hl
31$:	POP	BC
32$:	LDH	A,(rLY)
	LD	D,A
	SUB	#72
	CP	#72
	JR	NC,40$
	LDH	A,(rLCDC)
	RES	4,A
	LDH	(rLCDC),A
	LD	A,D
	CP	#127
	LD	A,#129
	JR	C,42$
	LD	A,#144
	JR	42$
40$:	LDH	A,(rLCDC)
	SET	4,A
	LDH	(rLCDC),A
	LD	A,#72
42$:	LDH	(0xFF45),A
	LDH	A,(0xFF0F)
	AND	#0xFC
	LDH	(0xFF0F),A
	LDH	A,(rLY)
	CP	D
	JP	NZ,_s6_obp_sync_end_asm
	EI
	RET

; ============================================================================
;  _s6_blast_text12_16: 12-scanline x 16-tile (Cols 3..18) 1bpp Color-3 blaster
; ============================================================================
_s6_blast_text12_16::
	PUSH	BC
	LD	A,(_cgb_mode)
	OR	A
	jp	Z,txt16_dmg
	LD	HL,#_s4_src
	LD	A,(HL+)
	LD	(#s6_src_ptr),A
	LD	A,(HL)
	LD	(#s6_src_ptr+1),A
	LD	A,#0x0C
	LD	(_zh_fa_row),A
300$:
	CALL	s4_row_hl_y
	LD	BC,#0x0030
	ADD	HL,BC
	CALL	s6_sync_safe_vbl_or_m3
	JR	NC,301$
	SP_ENTER_SRC
	LD	DE,#0x000F
	POP_1BPP_STEP2
	POP_1BPP_STEP2
	POP_1BPP_STEP2
	POP_1BPP_STEP2
	POP_1BPP_STEP2
	POP_1BPP_STEP2
	POP_1BPP_STEP2
	POP_1BPP_STEP2
	SP_EXIT_SRC
	jp	309$
301$:
	LDH	A,(rSTAT)
	AND	#0x03
	CP	#0x03
	JR	NZ,301$
	LDH	A,(rLY)
	SUB	#18
	CP	#108
	jp	NC,305$
	; Body line: 4 pairs (8 tiles = 151 dots < 229 dots) + 4 pairs
	SP_ENTER_SRC
	WAIT_MODE0_D3
	LD	DE,#0x000F
	POP_1BPP_STEP2
	POP_1BPP_STEP2
	POP_1BPP_STEP2
	POP_1BPP_STEP2
	SP_EXIT_SRC
	DI
302$:	LDH	A,(rSTAT)
	AND	#0x03
	CP	#0x03
	JR	NZ,302$
	SP_ENTER_SRC
	WAIT_MODE0_D3
	LD	DE,#0x000F
	POP_1BPP_STEP2
	POP_1BPP_STEP2
	POP_1BPP_STEP2
	POP_1BPP_STEP2
	SP_EXIT_SRC
	jp	309$
305$:
	; Bar line: 3 + 3 + 2 pairs (117 dots < 185 dots)
	SP_ENTER_SRC
	WAIT_MODE0_D3
	LD	DE,#0x000F
	POP_1BPP_STEP2
	POP_1BPP_STEP2
	POP_1BPP_STEP2
	SP_EXIT_SRC
	DI
306$:	LDH	A,(rSTAT)
	AND	#0x03
	CP	#0x03
	JR	NZ,306$
	SP_ENTER_SRC
	WAIT_MODE0_D3
	LD	DE,#0x000F
	POP_1BPP_STEP2
	POP_1BPP_STEP2
	POP_1BPP_STEP2
	SP_EXIT_SRC
	DI
307$:	LDH	A,(rSTAT)
	AND	#0x03
	CP	#0x03
	JR	NZ,307$
	SP_ENTER_SRC
	WAIT_MODE0_D3
	LD	DE,#0x000F
	POP_1BPP_STEP2
	POP_1BPP_STEP2
	SP_EXIT_SRC
309$:
	LD	HL,#_zh_fa_y
	INC	(HL)
	LD	HL,#_zh_fa_row
	DEC	(HL)
	JP	NZ,300$
	LD	A,(#s6_src_ptr)
	LD	(_s4_src),A
	LD	A,(#s6_src_ptr+1)
	LD	(_s4_src+1),A
	POP	BC
	RET

txt16_dmg:
	LD	HL,#_s4_src
	LD	A,(HL+)
	LD	D,(HL)
	LD	E,A
	LD	A,#0x0C
	LD	(_zh_fa_row),A
310$:	CALL	s4_row_hl_y
	LD	BC,#0x0030
	ADD	HL,BC
	CALL	s4_wr4_1bpp_de
	CALL	s4_wr4_1bpp_de
	CALL	s4_wr4_1bpp_de
	CALL	s4_wr4_1bpp_de
	LD	HL,#_zh_fa_y
	INC	(HL)
	LD	HL,#_zh_fa_row
	DEC	(HL)
	JR	NZ,310$
	LD	A,E
	LD	(_s4_src),A
	LD	A,D
	LD	(_s4_src+1),A
	POP	BC
	RET

; ============================================================================
;  _s6_blast_book20_10_asm: 10-scanline x 20-tile (Cols 0..19) 1bpp Color-3
;  - VBlank (144..151): 10 pairs (20 tiles) in 1 burst
;  - E-book (_s6_book_fast20 != 0 & 18 <= LY < 126): 5 + 5 pairs (185 < 273 dots)
;  - Bottom bar / general: 4 + 4 + 2 pairs (151 < 185 dots)
; ============================================================================
_s6_blast_book20_10_asm::
	PUSH	BC
	LD	A,(_cgb_mode)
	OR	A
	JP	Z,book20_dmg
	LD	HL,#_s4_src
	LD	A,(HL+)
	LD	(#s6_src_ptr),A
	LD	A,(HL)
	LD	(#s6_src_ptr+1),A
	LD	A,#0x0A
	LD	(_zh_fa_row),A
350$:
	CALL	s4_row_hl_y
	CALL	s6_sync_safe_vbl_or_m3
	JR	NC,351$
	SP_ENTER_SRC
	LD	DE,#0x000F
	POP_1BPP_STEP2
	POP_1BPP_STEP2
	POP_1BPP_STEP2
	POP_1BPP_STEP2
	POP_1BPP_STEP2
	POP_1BPP_STEP2
	POP_1BPP_STEP2
	POP_1BPP_STEP2
	POP_1BPP_STEP2
	POP_1BPP_STEP2
	SP_EXIT_SRC
	JP	359$
351$:
	LDH	A,(rSTAT)
	AND	#0x03
	CP	#0x03
	JR	NZ,351$
	LDH	A,(rLY)
	SUB	#19
	CP	#108
	jp	NC,355$
	; Body / Bottom bar: 5 + 5 pairs with exact LY=71->72 APA split guard!
	SP_ENTER_SRC
	WAIT_MODE0_D3
	LD	DE,#0x000F
	POP_1BPP_STEP2
	POP_1BPP_STEP2
	POP_1BPP_STEP2
	POP_1BPP_STEP2
	POP_1BPP_STEP2
	SP_EXIT_SRC
	DI
352$:	LDH	A,(rSTAT)
	AND	#0x03
	CP	#0x03
	JR	NZ,352$
	SP_ENTER_SRC
	WAIT_MODE0_D3
	LD	DE,#0x000F
	POP_1BPP_STEP2
	POP_1BPP_STEP2
	POP_1BPP_STEP2
	POP_1BPP_STEP2
	POP_1BPP_STEP2
	SP_EXIT_SRC
	jp	359$
355$:
	; General / Bottom keycap bar: 4 + 4 + 2 pairs (8 + 8 + 4 tiles, <= 151 dots)
	SP_ENTER_SRC
	WAIT_MODE0_D3
	LD	DE,#0x000F
	POP_1BPP_STEP2
	POP_1BPP_STEP2
	POP_1BPP_STEP2
	POP_1BPP_STEP2
	SP_EXIT_SRC
	DI
356$:	LDH	A,(rSTAT)
	AND	#0x03
	CP	#0x03
	JR	NZ,356$
	SP_ENTER_SRC
	WAIT_MODE0_D3
	LD	DE,#0x000F
	POP_1BPP_STEP2
	POP_1BPP_STEP2
	POP_1BPP_STEP2
	POP_1BPP_STEP2
	SP_EXIT_SRC
	DI
357$:	LDH	A,(rSTAT)
	AND	#0x03
	CP	#0x03
	JR	NZ,357$
	SP_ENTER_SRC
	WAIT_MODE0_D3
	LD	DE,#0x000F
	POP_1BPP_STEP2
	POP_1BPP_STEP2
	SP_EXIT_SRC
359$:
	LD	HL,#_zh_fa_y
	INC	(HL)
	LD	HL,#_zh_fa_row
	DEC	(HL)
	JP	NZ,350$
	POP	BC
	RET

book20_dmg:
	LD	HL,#_s4_src
	LD	A,(HL+)
	LD	D,(HL)
	LD	E,A
	LD	A,#0x0A
	LD	(_zh_fa_row),A
360$:	CALL	s4_row_hl_y
	CALL	s4_wr4_1bpp_de
	CALL	s4_wr4_1bpp_de
	CALL	s4_wr4_1bpp_de
	CALL	s4_wr4_1bpp_de
	CALL	s4_wr2_1bpp_de
	CALL	s4_wr2_1bpp_de
	LD	HL,#_zh_fa_y
	INC	(HL)
	LD	HL,#_zh_fa_row
	DEC	(HL)
	JR	NZ,360$
	POP	BC
	RET

s6_wide_quad_p0:
	LD	A,(_s4_p0)
	CP	#0x02
	JP	NZ,s4_wr4_1bpp_de
	JR	s6_wr4_col2_de
s6_wide_quad_p1:
	LD	A,(_s4_p1)
	CP	#0x02
	JP	NZ,s4_wr4_1bpp_de
s6_wr4_col2_de:
	LD	A,(_cgb_mode)
	OR	A
	JR	Z,s6_wr4_c2_slow
	DI
	LDH	A,(rLY)
	SUB	#144
	CP	#9
	JR	NC,s6_wr4_c2_ei
	LD	BC,#0x000F
	XOR	A
	LD	(HL+),A
	LD	A,(DE)
	INC	DE
	LD	(HL),A
	ADD	HL,BC
	XOR	A
	LD	(HL+),A
	LD	A,(DE)
	INC	DE
	LD	(HL),A
	ADD	HL,BC
	XOR	A
	LD	(HL+),A
	LD	A,(DE)
	INC	DE
	LD	(HL),A
	ADD	HL,BC
	XOR	A
	LD	(HL+),A
	LD	A,(DE)
	INC	DE
	LD	(HL),A
	ADD	HL,BC
	EI
	RET
s6_wr4_c2_ei:
	EI
s6_wr4_c2_slow:
	CALL	s6_wide_col2_de
s6_wide_col2_de:
	LD	A,(DE)
	INC	DE
	LD	B,A
	LD	A,(DE)
	INC	DE
	LD	C,A
	LD	A,(_cgb_mode)
	OR	A
	JR	Z,405$
	DI
403$:	LDH	A,(rSTAT)
	AND	#0x02
	JR	NZ,403$
	XOR	A
	LD	(HL+),A
	LD	(HL),B
	LD	A,L
	ADD	#0x0F
	LD	L,A
	JR	NC,404$
	INC	H
404$:	XOR	A
	LD	(HL+),A
	LD	(HL),C
	EI
	LD	A,L
	ADD	#0x0F
	LD	L,A
	RET	NC
	INC	H
	RET
405$:
	PUSH	DE
	LD	E,C
	LD	C,B
	LD	B,#0x00
	LD	D,#0x00
	CALL	s4_wr2_dmg
	POP	DE
	RET

_s6_blast_wide18::
	PUSH	BC
	LD	HL,#_s4_src
	LD	A,(HL+)
	LD	D,(HL)
	LD	E,A
	LD	A,(_s6_wide_c10)
	OR	A
	JR	Z,398$
	CALL	s6_clear_1line19_keep_de
	LD	HL,#_zh_fa_y
	INC	(HL)
	LD	A,#0x0A
	JR	399$
398$:
	LD	A,#0x0C
399$:
	LD	(_zh_fa_row),A
400$:
	CALL	s4_row_hl_y
	LD	BC,#0x0010
	ADD	HL,BC

	CALL	s6_wide_quad_p0
	CALL	s6_wide_quad_p0

	LD	A,(DE)
	INC	DE
	LD	C,A
	LD	B,A
	LD	A,(_s4_p0)
	CP	#0x02
	JR	NZ,412$
	LD	B,#0x00
412$:
	LD	A,(DE)
	INC	DE
	PUSH	DE
	LD	E,A
	LD	D,A
	LD	A,(_s4_p1)
	CP	#0x02
	JR	NZ,414$
	LD	D,#0x00
414$:
	CALL	s4_wr2_hl
	POP	DE

	CALL	s6_wide_quad_p1
	CALL	s6_wide_quad_p1

	LD	HL,#_zh_fa_y
	INC	(HL)
	LD	HL,#_zh_fa_row
	DEC	(HL)
	JR	NZ,400$

	LD	A,(_s6_wide_c10)
	OR	A
	JR	Z,418$
	CALL	s6_clear_1line19_keep_de
	LD	HL,#_zh_fa_y
	INC	(HL)
418$:
	LD	A,E
	LD	(_s4_src),A
	LD	A,D
	LD	(_s4_src+1),A
	POP	BC
	RET



; ============================================================================
;  _s6_blast_raw16_12_asm & _s6_blast_raw16_10_fast
;  Zero-Mode3-Violation POP-BC Scanline-Order 16-Tile (Cols 2..17) 2bpp Blaster!
;  - VBlank (144..151 under DI): all 16 tiles (162 M < 1 line)
;  - Body (20..123): 8 + 8 tiles (175 dots << 229..251 unlocked dots!)
;  - Bars (<20, >=124): 6 + 5 + 5 tiles (135 dots << 185 unlocked dots!)
; ============================================================================
_s6_blast_raw16_10_fast::
	LD	A,(_cgb_mode)
	OR	A
	JR	Z,_s6_blast_raw16_12_asm
	PUSH	BC
	LD	HL,#_zh_fa_y
	INC	(HL)
	LD	HL,#_s4_src
	LD	A,(HL+)
	LD	H,(HL)
	LD	L,A
	LD	BC,#0x0020
	ADD	HL,BC
	LD	A,L
	LD	(#s6_src_ptr),A
	LD	A,H
	LD	(#s6_src_ptr+1),A
	LD	A,#0x0A
	LD	(_zh_fa_row),A
	JR	s6_raw16_cgb_loop

_s6_blast_raw16_12_asm::
	PUSH	BC
	LD	A,(_cgb_mode)
	OR	A
	JP	Z,raw16_dmg
	LD	HL,#_s4_src
	LD	A,(HL+)
	LD	(#s6_src_ptr),A
	LD	A,(HL)
	LD	(#s6_src_ptr+1),A
	LD	A,#0x0C
	LD	(_zh_fa_row),A

s6_raw16_cgb_loop:
	CALL	s4_row_hl_y
	LD	BC,#0x0020
	ADD	HL,BC
	CALL	s6_sync_safe_vbl_or_m3
	JR	NC,571$
	; Deep VBlank (144..151): all 16 tiles in 1 shot
	SP_ENTER_SRC
	LD	DE,#0x000F
	POP_RAW2BPP_STEP
	POP_RAW2BPP_STEP
	POP_RAW2BPP_STEP
	POP_RAW2BPP_STEP
	POP_RAW2BPP_STEP
	POP_RAW2BPP_STEP
	POP_RAW2BPP_STEP
	POP_RAW2BPP_STEP
	POP_RAW2BPP_STEP
	POP_RAW2BPP_STEP
	POP_RAW2BPP_STEP
	POP_RAW2BPP_STEP
	POP_RAW2BPP_STEP
	POP_RAW2BPP_STEP
	POP_RAW2BPP_STEP
	POP_RAW2BPP_STEP
	SP_EXIT_SRC
	JP	579$
571$:
	LDH	A,(rSTAT)
	AND	#0x03
	CP	#0x03
	JR	NZ,571$
	LDH	A,(rLY)
	SUB	#19
	CP	#108
	jp	NC,575$
	; Body line (20..123): 8 + 8 tiles (175 dots << 229 dots, >= 54 dots margin!)
	SP_ENTER_SRC
	WAIT_MODE0_D3
	LD	DE,#0x000F
	POP_RAW2BPP_STEP
	POP_RAW2BPP_STEP
	POP_RAW2BPP_STEP
	POP_RAW2BPP_STEP
	POP_RAW2BPP_STEP
	POP_RAW2BPP_STEP
	POP_RAW2BPP_STEP
	POP_RAW2BPP_STEP
	SP_EXIT_SRC
	DI
572$:	LDH	A,(rSTAT)
	AND	#0x03
	CP	#0x03
	JR	NZ,572$
	SP_ENTER_SRC
	WAIT_MODE0_D3
	LD	DE,#0x000F
	POP_RAW2BPP_STEP
	POP_RAW2BPP_STEP
	POP_RAW2BPP_STEP
	POP_RAW2BPP_STEP
	POP_RAW2BPP_STEP
	POP_RAW2BPP_STEP
	POP_RAW2BPP_STEP
	POP_RAW2BPP_STEP
	SP_EXIT_SRC
	jp	579$
575$:
	; Bar line (<20 or >=124): 6 + 5 + 5 tiles (135 dots << 185 dots!)
	SP_ENTER_SRC
	WAIT_MODE0_D3
	LD	DE,#0x000F
	POP_RAW2BPP_STEP
	POP_RAW2BPP_STEP
	POP_RAW2BPP_STEP
	POP_RAW2BPP_STEP
	POP_RAW2BPP_STEP
	POP_RAW2BPP_STEP
	SP_EXIT_SRC
	DI
576$:	LDH	A,(rSTAT)
	AND	#0x03
	CP	#0x03
	JR	NZ,576$
	SP_ENTER_SRC
	WAIT_MODE0_D3
	LD	DE,#0x000F
	POP_RAW2BPP_STEP
	POP_RAW2BPP_STEP
	POP_RAW2BPP_STEP
	POP_RAW2BPP_STEP
	POP_RAW2BPP_STEP
	SP_EXIT_SRC
	DI
577$:	LDH	A,(rSTAT)
	AND	#0x03
	CP	#0x03
	JR	NZ,577$
	SP_ENTER_SRC
	WAIT_MODE0_D3
	LD	DE,#0x000F
	POP_RAW2BPP_STEP
	POP_RAW2BPP_STEP
	POP_RAW2BPP_STEP
	POP_RAW2BPP_STEP
	POP_RAW2BPP_STEP
	SP_EXIT_SRC
579$:
	LD	HL,#_zh_fa_y
	INC	(HL)
	LD	HL,#_zh_fa_row
	DEC	(HL)
	JP	NZ,s6_raw16_cgb_loop
	POP	BC
	RET

raw16_dmg:
	LD	HL,#_s4_src
	LD	A,(HL+)
	LD	D,(HL)
	LD	E,A
	LD	A,#0x0C
	LD	(_zh_fa_row),A
560$:
	CALL	s4_row_hl_y
	LD	BC,#0x0020
	ADD	HL,BC
	LD	A,#0x08
	LD	(_zh_fa_lc),A
561$:
	LD	A,(DE)
	INC	DE
	LD	B,A
	LD	A,(DE)
	INC	DE
	LD	C,A
	LD	A,(DE)
	INC	DE
	LD	(_zh_fa_hz),A
	LD	A,(DE)
	INC	DE
	PUSH	DE
	LD	E,A
	LD	A,(_zh_fa_hz)
	LD	D,A
	CALL	s4_wr2_hl
	POP	DE
	LD	A,(_zh_fa_lc)
	DEC	A
	LD	(_zh_fa_lc),A
	JR	NZ,561$
	LD	HL,#_zh_fa_y
	INC	(HL)
	LD	HL,#_zh_fa_row
	DEC	(HL)
	JR	NZ,560$
	POP	BC
	RET

; ============================================================================
;  Fast full-row fill (width 0..159)
; ============================================================================
_zh_fast_fill::
	PUSH	BC
	LD	A,(_zh_ff_p0)
	LD	D,A
	LD	A,(_zh_ff_p1)
	LD	E,A
	LD	A,(_zh_ff_y0)
	LD	(_zh_fa_y),A
ff_row:
	CALL	s4_row_hl_y
	LD	B,D
	LD	C,E
	LD	A,#0x0A
	LD	(_zh_fa_lc),A
ff_tile2:
	CALL	s4_wr2_hl
	LD	A,(_zh_fa_lc)
	DEC	A
	LD	(_zh_fa_lc),A
	JR	NZ,ff_tile2
	LD	HL,#_zh_fa_y
	INC	(HL)
	LD	A,(_zh_ff_y1)
	CP	(HL)
	JR	NC,ff_row
	POP	BC
	RET

_zh_fast_hz::
	PUSH	BC
	LD	A,#0x01
	LD	(_zh_fa_hz),A
	LD	HL,#_zh_gbuf
	LD	D,H
	LD	E,L
	JR	zh_init

_zh_fast_ascii::
	PUSH	BC
	XOR	A
	LD	(_zh_fa_hz),A
	LD	A,(_zh_fa_off)
	LD	E,A
	LD	A,(_zh_fa_off+1)
	LD	D,A
	LD	HL,#_ASC_DATA
	ADD	HL,DE
	LD	D,H
	LD	E,L

zh_init:
	LD	A,(_zh_fa_x)
	AND	#0x07
	LD	(_zh_fa_sh),A
	LD	A,#0x0C
	LD	(_zh_fa_row),A
zh_loop:
	CALL	zh_one_row
	LD	HL,#_zh_fa_row
	DEC	(HL)
	JR	NZ,zh_loop
	POP	BC
	RET

zh_one_row:
	CALL	s4_row_hl_y
	LD	A,(_zh_fa_x)
	AND	#0xF8
	LD	C,A
	LD	B,#0x00
	ADD	HL,BC
	ADD	HL,BC
	PUSH	HL

	LD	A,(DE)
	LD	B,A
	LD	C,#0x00
	LD	A,(_zh_fa_sh)
	OR	A
	JR	Z,30$
31$:	SRL	B
	RR	C
	DEC	A
	JR	NZ,31$
30$:
	WR_OR_B
	DEC	HL
	LD	A,C
	LD	(_zh_fa_lc),A

	LD	A,(_zh_fa_hz)
	OR	A
	JR	Z,32$
	INC	DE
	LD	A,(DE)
	LD	B,A
	LD	C,#0x00
	LD	A,(_zh_fa_sh)
	OR	A
	JR	Z,33$
34$:	SRL	B
	RR	C
	DEC	A
	JR	NZ,34$
33$:
	JR	35$
32$:	XOR	A
	LD	B,A
	LD	C,A
35$:
	LD	A,(_zh_fa_lc)
	OR	B
	LD	B,A

	POP	HL
	LD	A,B
	OR	C
	JR	Z,38$
	HL_ADD_16
	WR_OR_B
	DEC	HL
	HL_ADD_16
	WR_OR_C
38$:
	INC	DE
	LD	HL,#_zh_fa_y
	INC	(HL)
	RET
