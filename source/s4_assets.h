#ifndef S4_ASSETS_H
#define S4_ASSETS_H
#include <gb/gb.h>

#define S4_SPR_TILES_COUNT 106U
#define S4_TILE_ARROW        0x00U  /* 1 8x16 sprite(s) */
#define S4_TILE_TAB_FILE     0x02U  /* 2 8x16 sprite(s) */
#define S4_TILE_TAB_MEDIA    0x06U  /* 2 8x16 sprite(s) */
#define S4_TILE_TAB_FAV      0x0AU  /* 2 8x16 sprite(s) */
#define S4_TILE_TAB_SET      0x0EU  /* 2 8x16 sprite(s) */
#define S4_TILE_ROW_DIR      0x12U  /* 2 8x16 sprite(s) */
#define S4_TILE_ROW_GB       0x16U  /* 2 8x16 sprite(s) */
#define S4_TILE_ROW_GBC      0x1AU  /* 2 8x16 sprite(s) */
#define S4_TILE_ROW_MUSIC    0x1EU  /* 2 8x16 sprite(s) */
#define S4_TILE_ROW_BOOK     0x22U  /* 2 8x16 sprite(s) */
#define S4_TILE_KEY_A        0x26U  /* 2 8x16 sprite(s) */
#define S4_TILE_KEY_B        0x2AU  /* 2 8x16 sprite(s) */
#define S4_TILE_KEY_SE       0x2EU  /* 2 8x16 sprite(s) */
#define S4_TILE_KEY_ST       0x32U  /* 2 8x16 sprite(s) */
#define S4_TILE_KEY_LR       0x36U  /* 2 8x16 sprite(s) */
#define S4_TILE_PLAY6        0x3AU  /* 1 8x16 sprite(s) */
#define S4_TILE_PAUSE7       0x3CU  /* 1 8x16 sprite(s) */
#define S4_TILE_KNOB4        0x3EU  /* 1 8x16 sprite(s) */
#define S4_TILE_TCORN_STD    0x40U  /* 1 8x16 sprite(s) */
#define S4_TILE_TCORN_T3     0x42U  /* 1 8x16 sprite(s) */
#define S4_TILE_ROW_CLOCK    0x44U  /* 2 8x16 sprite(s) */
#define S4_TILE_BMK_GOLD     0x48U  /* 1 8x16 sprite(s) */
#define S4_TILE_ROW_IMAGE    0x4AU  /* 2 8x16 sprite(s) */
#define S4_TILE_CAT_MUSIC    0x4EU  /* 2 8x16 sprite(s) */
#define S4_TILE_CAT_READ     0x52U  /* 2 8x16 sprite(s) */
#define S4_TILE_CAT_IMAGE    0x56U  /* 2 8x16 sprite(s) */
#define S4_TILE_SD_ROOT      0x5AU  /* 2 8x16 sprite(s) */
#define S4_TILE_CAT_HQMUSIC  0x5EU  /* 2 8x16 sprite(s) */
#define S4_TILE_ROW_GBM      0x62U  /* 2 8x16 sprite(s) */
#define S4_TILE_ROW_VGM      0x66U  /* 2 8x16 sprite(s) - 款式六 圆角头戴小耳机 */

extern const UINT8 S4_BGP_DATA[64];
extern const UINT8 S4_OBP_DATA[64];
extern const UINT8 S6_BGP7_BOOK[8];
extern const UINT8 S6_BGP7_TAB[8];
extern const UINT8 S6_OBP4_BOOK[8];
extern const UINT8 S6_OBP4_DMG[8];
extern const UINT8 S6_OBP5_BMK[8];
extern const UINT8 S6_OBP5_GBC[8];
extern const UINT8 S4_SPR_DATA[1696];
extern const UINT8 S4_ASC10[950];
extern const UINT8 S6_TAB_SLICES[1360];
extern const UINT8 S6_ROW_W_SLICES[270];
extern const UINT8 S6_DMG_ROW_SLICES[720];
extern const UINT8 S6_KEY_W_MASKS[90];
extern const UINT8 S6_WAV_BOX_SLICE[88];

void s6_load_vram_sprites(void) __banked;
void s6_fetch_tab_slice(UINT8 slot, UINT8 *dst170) __banked;
void s6_fetch_wav_box(UINT8 *dst88) __banked;

#endif
