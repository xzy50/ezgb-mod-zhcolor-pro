/* ============================================================================
   Star Falcon (星河战隼) — Original Open-Source GBC Vertical Shoot-'Em-Up ROM
   License: Apache-2.0 OR MIT (Part of ezgb-mod-zhcolor-pro examples)
   Controls:
     D-PAD        : Pilot the Star Falcon fighter (8-way smooth movement)
     A (Hold/Tap) : Fire plasma cannons (Single bolt -> 5-stream laser w/ Cheat 2)
     B            : Trigger Full-Screen Supernova Mega-Bomb (clears enemies/shots)
     START        : Pause / Restart after Game Over
   Fixed WRAM Cheat Addresses (for testing EZ-Flash Junior `.cht` Cheat Engine):
     0xCF00 : g_cheat_shield  (`010100CF` -> Golden Hex Energy Shield Aura + Invincible)
     0xCF01 : g_cheat_weapon  (`010101CF` -> Max Triple-Spread Laser + Twin Wingman Pods)
     0xCF02 : g_bombs         (`010902CF` -> Infinite Mega-Bombs Locked at B x 9)
     0xCF03 : g_lives         (`010903CF` -> Lives Locked at Heart x 9 + 2x Score Bonus)
   ========================================================================== */

#include <gb/gb.h>
#include <gb/cgb.h>
#include <stdint.h>
#include <string.h>

/* Fixed WRAM addresses locked by `/CHEATS/星河战隼_原创自制示例.cht` */
uint8_t __at(0xCF00) g_cheat_shield;
uint8_t __at(0xCF01) g_cheat_weapon;
uint8_t __at(0xCF02) g_bombs;
uint8_t __at(0xCF03) g_lives;

#define MAX_P_SHOTS  8U
#define MAX_ENEMIES  6U
#define MAX_E_SHOTS  6U
#define MAX_SPARKS   4U

typedef struct {
    uint8_t active;
    uint8_t x, y;
    int8_t  vx, vy;
    uint8_t kind;
} PShot;

typedef struct {
    uint8_t active;
    uint8_t x, y;
    int8_t  vx, vy;
    uint8_t kind;   /* 0=Crimson Scout, 1=Amber Interceptor, 2=Emerald Cruiser */
    uint8_t hp;
    uint8_t timer;
} Enemy;

typedef struct {
    uint8_t active;
    uint8_t x, y;
    int8_t  vx, vy;
} EShot;

typedef struct {
    uint8_t active;
    uint8_t x, y;
    uint8_t ttl;
} Spark;

static PShot   p_shots[MAX_P_SHOTS];
static Enemy   enemies[MAX_ENEMIES];
static EShot   e_shots[MAX_E_SHOTS];
static Spark   sparks[MAX_SPARKS];

static uint8_t  px, py;
static uint8_t  fire_cd;
static uint8_t  inv_frames;
static uint8_t  bomb_flash;
static uint8_t  game_over;
static uint8_t  frame_tick;
static uint8_t  wave_no;
static uint8_t  kills_in_wave;
static uint16_t score;
static uint16_t rng_state;

/* Parallax animated star tiles updated cleanly during VBlank */
static uint8_t star_slow_tile[16];
static uint8_t star_fast_tile[16];

static const uint16_t bg_pals[24] = {
    /* BGP 0: Deep Cosmic Space + Distant Cyan/White Stars */
    RGB8(6, 10, 24),   RGB8(26, 44, 88),   RGB8(96, 168, 238), RGB8(236, 248, 255),
    /* BGP 1: Top HUD Armor Bar (Slate-Blue + Crisp White/Gold Text) */
    RGB8(18, 24, 42),  RGB8(52, 68, 108),  RGB8(255, 206, 72), RGB8(246, 250, 255),
    /* BGP 2: HUD Crimson Heart & Bomb Accent */
    RGB8(18, 24, 42),  RGB8(120, 24, 36),  RGB8(236, 68, 76),  RGB8(255, 236, 210),
    /* BGP 3: HUD Active Cheat Badge Emerald/Gold */
    RGB8(18, 24, 42),  RGB8(18, 96, 56),   RGB8(72, 224, 132), RGB8(255, 236, 120),
    /* BGP 4: Distant Violet Nebula */
    RGB8(6, 10, 24),   RGB8(42, 22, 68),   RGB8(96, 52, 142),  RGB8(172, 124, 224),
    /* BGP 5: Supernova Mega-Bomb Flash Palette */
    RGB8(255, 250, 210), RGB8(255, 220, 110), RGB8(255, 160, 48), RGB8(255, 255, 255)
};

static const uint16_t spr_pals[32] = {
    /* OBP 0: Star Falcon Fighter (Crimson wings, Cyan canopy, Pure White fuselage) */
    RGB8(0, 0, 0), RGB8(220, 48, 56),  RGB8(64, 204, 255), RGB8(250, 252, 255),
    /* OBP 1: Golden Invincible Shield Aura & Hovering Wingman Pods */
    RGB8(0, 0, 0), RGB8(184, 96, 16),  RGB8(255, 196, 40), RGB8(255, 252, 200),
    /* OBP 2: Player Twin Plasma & Spread Laser Beams */
    RGB8(0, 0, 0), RGB8(24, 112, 216), RGB8(88, 228, 255), RGB8(255, 255, 255),
    /* OBP 3: Crimson/Amber Enemy Fighters */
    RGB8(0, 0, 0), RGB8(144, 20, 44),  RGB8(244, 88, 56),  RGB8(255, 228, 132),
    /* OBP 4: Emerald Heavy Cruiser Mini-Boss */
    RGB8(0, 0, 0), RGB8(16, 104, 68),  RGB8(56, 216, 132), RGB8(216, 255, 228),
    /* OBP 5: Hot-Pink Enemy Energy Orbs & Explosion Sparks */
    RGB8(0, 0, 0), RGB8(164, 24, 108), RGB8(255, 92, 188), RGB8(255, 244, 196),
    /* OBP 6..7: Thruster Flame */
    RGB8(0, 0, 0), RGB8(216, 68, 20),  RGB8(255, 176, 36), RGB8(255, 252, 220),
    RGB8(0, 0, 0), RGB8(216, 68, 20),  RGB8(255, 176, 36), RGB8(255, 252, 220)
};

/* BG Tiles 0..7: empty space, slow star, fast star, nebula, HUD border, heart, bomb, shield badge */
static const uint8_t bg_gfx[8 * 16] = {
    /* 0: Pure deep space */
    0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,
    /* 1: Slow parallax star (copied & rotated in VBlank) */
    0x00,0x00,0x10,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x02,0x00,0x00,0x00,0x00,
    /* 2: Fast bright parallax star (copied & rotated 2px in VBlank) */
    0x00,0x00,0x00,0x00,0x00,0x40,0x00,0x00,0x00,0x00,0x00,0x00,0x04,0x04,0x00,0x00,
    /* 3: Nebula wisp */
    0x00,0x00,0x18,0x00,0x3C,0x18,0x7E,0x3C,0x3C,0x18,0x18,0x00,0x00,0x00,0x00,0x00,
    /* 4: HUD bottom divider bar */
    0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0xFF,0x00,0xFF,0xFF,0x00,0x00,
    /* 5: Heart icon (HUD lives) */
    0x00,0x00,0x66,0x66,0xFF,0x99,0xFF,0xDF,0x7E,0x7E,0x3C,0x3C,0x18,0x18,0x00,0x00,
    /* 6: Bomb icon (HUD mega-bomb) */
    0x08,0x08,0x10,0x10,0x3C,0x3C,0x7E,0x5E,0x7E,0x7E,0x7E,0x7E,0x3C,0x3C,0x00,0x00,
    /* 7: Star/Shield active icon */
    0x18,0x18,0x7E,0x66,0xFF,0xBD,0xFF,0xBD,0x7E,0x66,0x3C,0x3C,0x18,0x18,0x00,0x00
};

/* Compact 1bpp HUD glyphs: '0'..'9' (0..9), 'A'..'Z' subset:
   10='S', 11='C', 12='W', 13='V', 14='M', 15='X', 16='H', 17='D', 18='G', 19='O', 20='E', 21='R', 22='!' */
static const uint8_t hud_font1bpp[23 * 8] = {
    0x3C,0x66,0x6E,0x76,0x66,0x66,0x3C,0x00, /* 0 */
    0x18,0x38,0x18,0x18,0x18,0x18,0x7E,0x00, /* 1 */
    0x3C,0x66,0x06,0x1C,0x30,0x60,0x7E,0x00, /* 2 */
    0x3C,0x66,0x06,0x1C,0x06,0x66,0x3C,0x00, /* 3 */
    0x0C,0x1C,0x3C,0x6C,0x7E,0x0C,0x0C,0x00, /* 4 */
    0x7E,0x60,0x7C,0x06,0x06,0x66,0x3C,0x00, /* 5 */
    0x1C,0x30,0x60,0x7C,0x66,0x66,0x3C,0x00, /* 6 */
    0x7E,0x06,0x0C,0x18,0x30,0x30,0x30,0x00, /* 7 */
    0x3C,0x66,0x66,0x3C,0x66,0x66,0x3C,0x00, /* 8 */
    0x3C,0x66,0x66,0x3E,0x06,0x0C,0x38,0x00, /* 9 */
    0x3C,0x60,0x3C,0x06,0x06,0x66,0x3C,0x00, /* 10: S */
    0x3C,0x66,0x60,0x60,0x60,0x66,0x3C,0x00, /* 11: C */
    0x63,0x63,0x6B,0x7F,0x77,0x63,0x63,0x00, /* 12: W */
    0x66,0x66,0x66,0x66,0x66,0x3C,0x18,0x00, /* 13: V */
    0x63,0x77,0x7F,0x6B,0x63,0x63,0x63,0x00, /* 14: M */
    0x66,0x66,0x3C,0x18,0x3C,0x66,0x66,0x00, /* 15: X */
    0x66,0x66,0x66,0x7E,0x66,0x66,0x66,0x00, /* 16: H */
    0x78,0x6C,0x66,0x66,0x66,0x6C,0x78,0x00, /* 17: D */
    0x3C,0x66,0x60,0x6E,0x66,0x66,0x3E,0x00, /* 18: G */
    0x3C,0x66,0x66,0x66,0x66,0x66,0x3C,0x00, /* 19: O */
    0x7E,0x60,0x60,0x7C,0x60,0x60,0x7E,0x00, /* 20: E */
    0x7C,0x66,0x66,0x7C,0x6C,0x66,0x66,0x00, /* 21: R */
    0x18,0x18,0x18,0x18,0x18,0x00,0x18,0x00  /* 22: ! */
};

/* Sprite Tiles (0..13):
   0,1 : Star Falcon 16x16 Left & Right halves (top) + 2,3 bottom? Even cleaner: 8x8 modular sprites!
   0,1 : Star Falcon Left Wing/Fuselage & Right Wing/Fuselage (16x12 fighter!)
   2   : Thruster Flame
   3,4 : Golden Invincible Hex Shield Aura Left & Right arcs (wraps fighter!)
   5   : Hovering Wingman Pod (8x8 mini fighter pod!)
   6   : Player Twin/Center Plasma Laser Bolt
   7   : Player Spread Angled Laser Bolt
   8,9 : Crimson/Amber Enemy Fighter Left & Right (16x8)
   10,11: Emerald Heavy Cruiser Mini-Boss Left & Right (16x12)
   12  : Enemy Energy Orb Bullet
   13  : Explosion Spark Burst */
static const uint8_t spr_gfx[14 * 16] = {
    /* 0: Falcon Left Half (white body, cyan canopy, red wingtip) */
    0x03,0x03, 0x07,0x05, 0x07,0x03, 0x0F,0x0B, 0x1F,0x17, 0x7F,0x1F, 0xFF,0x3D, 0x63,0x63,
    /* 1: Falcon Right Half */
    0xC0,0xC0, 0xE0,0xA0, 0xE0,0xC0, 0xF0,0xD0, 0xF8,0xE8, 0xFE,0xF8, 0xFF,0xBC, 0xC6,0xC6,
    /* 2: Thruster Flame */
    0x3C,0x3C, 0x18,0x3C, 0x18,0x24, 0x00,0x18, 0x00,0x00, 0x00,0x00, 0x00,0x00, 0x00,0x00,
    /* 3: Golden Invincible Shield Ring Left Arc */
    0x0F,0x0F, 0x30,0x3F, 0x40,0x70, 0x80,0xC0, 0x80,0xC0, 0x40,0x70, 0x30,0x3F, 0x0F,0x0F,
    /* 4: Golden Invincible Shield Ring Right Arc */
    0xF0,0xF0, 0x0C,0xFC, 0x02,0x0E, 0x01,0x03, 0x01,0x03, 0x02,0x0E, 0x0C,0xFC, 0xF0,0xF0,
    /* 5: Hovering Wingman Pod */
    0x18,0x18, 0x3C,0x24, 0x7E,0x7E, 0xFF,0xDB, 0x7E,0x3C, 0x24,0x24, 0x00,0x00, 0x00,0x00,
    /* 6: Player Vertical Laser Bolt */
    0x18,0x18, 0x3C,0x18, 0x3C,0x3C, 0x3C,0x18, 0x3C,0x18, 0x18,0x18, 0x18,0x00, 0x00,0x00,
    /* 7: Player Spread Plasma Shot */
    0x00,0x00, 0x18,0x18, 0x3C,0x3C, 0x7E,0x3C, 0x3C,0x3C, 0x18,0x18, 0x00,0x00, 0x00,0x00,
    /* 8: Enemy Fighter Left Half */
    0x63,0x63, 0x7F,0x3F, 0x3F,0x1D, 0x1F,0x17, 0x0F,0x0F, 0x07,0x05, 0x03,0x03, 0x01,0x01,
    /* 9: Enemy Fighter Right Half */
    0xC6,0xC6, 0xFE,0xFC, 0xFC,0xB8, 0xF8,0xE8, 0xF0,0xF0, 0xE0,0xA0, 0xC0,0xC0, 0x80,0x80,
    /* 10: Heavy Cruiser Mini-Boss Left */
    0x3F,0x3F, 0x7F,0x43, 0xFF,0xBD, 0xFF,0xDB, 0xFF,0xFF, 0x7F,0x63, 0x36,0x36, 0x14,0x14,
    /* 11: Heavy Cruiser Mini-Boss Right */
    0xFC,0xFC, 0xFE,0xC2, 0xFF,0xBD, 0xFF,0xDB, 0xFF,0xFF, 0xFE,0xC6, 0x6C,0x6C, 0x28,0x28,
    /* 12: Enemy Pink Energy Orb */
    0x00,0x00, 0x18,0x18, 0x3C,0x24, 0x3C,0x24, 0x18,0x18, 0x00,0x00, 0x00,0x00, 0x00,0x00,
    /* 13: Explosion Spark Burst */
    0x42,0x42, 0x24,0x3C, 0x18,0x7E, 0x66,0xFF, 0x66,0xFF, 0x18,0x7E, 0x24,0x3C, 0x42,0x42
};

static uint8_t next_rng(void) {
    rng_state = (uint16_t)(rng_state * 25173U + 13849U);
    return (uint8_t)(rng_state >> 8);
}

static void sfx_laser(void) {
    NR10_REG = 0x1CU;
    NR11_REG = 0x82U;
    NR12_REG = 0xA1U;
    NR13_REG = 0x90U;
    NR14_REG = 0xC6U;
}

static void sfx_boom(void) {
    NR41_REG = 0x08U;
    NR42_REG = 0xD2U;
    NR43_REG = 0x55U;
    NR44_REG = 0x80U;
}

static void sfx_megabomb(void) {
    NR41_REG = 0x00U;
    NR42_REG = 0xF4U;
    NR43_REG = 0x67U;
    NR44_REG = 0x80U;
    NR10_REG = 0x7EU;
    NR11_REG = 0x80U;
    NR12_REG = 0xF2U;
    NR13_REG = 0x20U;
    NR14_REG = 0x85U;
}

static void sfx_shield_ping(void) {
    NR21_REG = 0x80U;
    NR22_REG = 0xB1U;
    NR23_REG = 0xC0U;
    NR24_REG = 0xC7U;
}

static void put_hud_tile(uint8_t x, uint8_t y, uint8_t t, uint8_t pal) {
    VBK_REG = 1U;
    set_bkg_tile_xy(x, y, pal);
    VBK_REG = 0U;
    set_bkg_tile_xy(x, y, t);
}

static void update_hud_vblank(void) {
    uint16_t s = score;
    uint8_t d4, d3, d2, d1, d0;
    uint8_t lv = (g_lives > 9U) ? 9U : g_lives;
    uint8_t bm = (g_bombs > 9U) ? 9U : g_bombs;

    /* Lives: Heart x N (Cols 0..2) */
    put_hud_tile(0U, 0U, 5U, 2U);
    put_hud_tile(1U, 0U, (uint8_t)(8U + 15U), 1U); /* 'X' */
    put_hud_tile(2U, 0U, (uint8_t)(8U + lv), 1U);

    /* Bombs: Bomb x N (Cols 4..6) */
    put_hud_tile(4U, 0U, 6U, 2U);
    put_hud_tile(5U, 0U, (uint8_t)(8U + 15U), 1U);
    put_hud_tile(6U, 0U, (uint8_t)(8U + bm), 1U);

    /* Active Cheat Badges (Cols 8..13): SHD / MAX / 2X */
    if (g_cheat_shield) {
        put_hud_tile(8U, 0U, 7U, 3U);
        put_hud_tile(9U, 0U, (uint8_t)(8U + 16U), 3U); /* H */
    } else {
        put_hud_tile(8U, 0U, 0U, 1U);
        put_hud_tile(9U, 0U, 0U, 1U);
    }
    if (g_cheat_weapon) {
        put_hud_tile(10U, 0U, (uint8_t)(8U + 14U), 3U); /* M */
        put_hud_tile(11U, 0U, (uint8_t)(8U + 15U), 3U); /* X */
    } else {
        put_hud_tile(10U, 0U, 0U, 1U);
        put_hud_tile(11U, 0U, 0U, 1U);
    }
    if (g_lives >= 9U) {
        put_hud_tile(12U, 0U, (uint8_t)(8U + 2U), 3U);  /* 2 */
        put_hud_tile(13U, 0U, (uint8_t)(8U + 15U), 3U); /* X */
    } else {
        put_hud_tile(12U, 0U, 0U, 1U);
        put_hud_tile(13U, 0U, 0U, 1U);
    }

    /* 5-Digit Score on Right (Cols 15..19) */
    d4 = (uint8_t)((s / 10000U) % 10U);
    d3 = (uint8_t)((s / 1000U) % 10U);
    d2 = (uint8_t)((s / 100U) % 10U);
    d1 = (uint8_t)((s / 10U) % 10U);
    d0 = (uint8_t)(s % 10U);
    put_hud_tile(15U, 0U, (uint8_t)(8U + d4), 1U);
    put_hud_tile(16U, 0U, (uint8_t)(8U + d3), 1U);
    put_hud_tile(17U, 0U, (uint8_t)(8U + d2), 1U);
    put_hud_tile(18U, 0U, (uint8_t)(8U + d1), 1U);
    put_hud_tile(19U, 0U, (uint8_t)(8U + d0), 1U);
}

static void scroll_star_tiles_vblank(void) {
    uint8_t t0, t1, b0, b1, i;
    /* Shift slow star down 1 row every 2 frames */
    if ((frame_tick & 1U) == 0U) {
        t0 = star_slow_tile[14];
        t1 = star_slow_tile[15];
        for (i = 15U; i >= 2U; i -= 2U) {
            star_slow_tile[i]     = star_slow_tile[i - 2U];
            star_slow_tile[i - 1U] = star_slow_tile[i - 3U];
        }
        star_slow_tile[0] = t0;
        star_slow_tile[1] = t1;
        set_bkg_data(1U, 1U, star_slow_tile);
    }
    /* Shift fast star down 1 row every frame */
    b0 = star_fast_tile[14];
    b1 = star_fast_tile[15];
    for (i = 15U; i >= 2U; i -= 2U) {
        star_fast_tile[i]     = star_fast_tile[i - 2U];
        star_fast_tile[i - 1U] = star_fast_tile[i - 3U];
    }
    star_fast_tile[0] = b0;
    star_fast_tile[1] = b1;
    set_bkg_data(2U, 1U, star_fast_tile);
}

static void spawn_spark(uint8_t x, uint8_t y) {
    uint8_t i;
    for (i = 0U; i < MAX_SPARKS; i++) {
        if (!sparks[i].active) {
            sparks[i].active = 1U;
            sparks[i].x = x;
            sparks[i].y = y;
            sparks[i].ttl = 10U;
            return;
        }
    }
}

static void fire_pshot(uint8_t x, uint8_t y, int8_t vx, int8_t vy, uint8_t kind) {
    uint8_t i;
    for (i = 0U; i < MAX_P_SHOTS; i++) {
        if (!p_shots[i].active) {
            p_shots[i].active = 1U;
            p_shots[i].x = x;
            p_shots[i].y = y;
            p_shots[i].vx = vx;
            p_shots[i].vy = vy;
            p_shots[i].kind = kind;
            return;
        }
    }
}

static void spawn_enemy_shot(uint8_t x, uint8_t y, int8_t vx, int8_t vy) {
    uint8_t i;
    for (i = 0U; i < MAX_E_SHOTS; i++) {
        if (!e_shots[i].active) {
            e_shots[i].active = 1U;
            e_shots[i].x = x;
            e_shots[i].y = y;
            e_shots[i].vx = vx;
            e_shots[i].vy = vy;
            return;
        }
    }
}

static void trigger_megabomb(void) {
    uint8_t i;
    uint16_t mult = (g_lives >= 9U) ? 2U : 1U;
    bomb_flash = 12U;
    sfx_megabomb();
    for (i = 0U; i < MAX_E_SHOTS; i++) {
        e_shots[i].active = 0U;
    }
    for (i = 0U; i < MAX_ENEMIES; i++) {
        if (enemies[i].active) {
            spawn_spark(enemies[i].x, enemies[i].y);
            enemies[i].active = 0U;
            score += (uint16_t)(15U * mult);
        }
    }
}

static void init_stage(void) {
    uint8_t x, y, i;
    memset(p_shots, 0, sizeof(p_shots));
    memset(enemies, 0, sizeof(enemies));
    memset(e_shots, 0, sizeof(e_shots));
    memset(sparks,  0, sizeof(sparks));

    px = 76U;
    py = 118U;
    fire_cd = 0U;
    inv_frames = 30U;
    bomb_flash = 0U;
    game_over = 0U;
    wave_no = 1U;
    kills_in_wave = 0U;
    score = 0U;

    if (g_lives == 0U || g_lives > 9U) g_lives = 3U;
    if (g_bombs > 9U) g_bombs = 2U;
    if (g_bombs == 0U) g_bombs = 2U;

    /* Populate HUD row 0, divider row 1, and deep-space starfield rows 2..17 */
    for (x = 0U; x < 20U; x++) {
        put_hud_tile(x, 0U, 0U, 1U);
        put_hud_tile(x, 1U, 4U, 1U);
    }
    for (y = 2U; y < 18U; y++) {
        for (x = 0U; x < 20U; x++) {
            uint8_t r = next_rng();
            uint8_t t = 0U, p = 0U;
            if ((r & 0x1FU) == 0U) { t = 3U; p = 4U; }
            else if ((r & 0x07U) == 1U) { t = 1U; p = 0U; }
            else if ((r & 0x0FU) == 2U) { t = 2U; p = 0U; }
            put_hud_tile(x, y, t, p);
        }
    }

    /* Spawn initial formation right away so screen opens rich with action! */
    for (i = 0U; i < 3U; i++) {
        enemies[i].active = 1U;
        enemies[i].x = (uint8_t)(28U + i * 48U);
        enemies[i].y = (uint8_t)(28U + (i & 1U) * 14U);
        enemies[i].vx = (i & 1U) ? 1 : -1;
        enemies[i].vy = 1;
        enemies[i].kind = (uint8_t)(i & 1U);
        enemies[i].hp = (uint8_t)(1U + (i & 1U));
        enemies[i].timer = (uint8_t)(i * 15U);
    }
}

static void render_oam_sprites(void) {
    uint8_t oam = 0U;
    uint8_t i;
    uint8_t show_ship = (inv_frames == 0U) || (g_cheat_shield != 0U) || ((frame_tick & 2U) == 0U);

    if (!game_over && show_ship) {
        /* Player Star Falcon 16x8 core fighter */
        move_sprite(oam, px + 8U,  py + 16U);
        set_sprite_tile(oam, 0U);
        set_sprite_prop(oam, 0U);
        oam++;

        move_sprite(oam, px + 16U, py + 16U);
        set_sprite_tile(oam, 1U);
        set_sprite_prop(oam, 0U);
        oam++;

        /* Animated Thruster Flame */
        if ((frame_tick & 1U) == 0U) {
            move_sprite(oam, px + 12U, py + 24U);
            set_sprite_tile(oam, 2U);
            set_sprite_prop(oam, 6U);
            oam++;
        }

        /* CHEAT 1 (`0xCF00`): Visible Pulsing Golden Hex Energy Shield Aura! */
        if (g_cheat_shield) {
            uint8_t pulse = (frame_tick & 4U) ? 1U : 0U;
            move_sprite(oam, (uint8_t)(px + 4U - pulse), py + 16U);
            set_sprite_tile(oam, 3U);
            set_sprite_prop(oam, 1U);
            oam++;

            move_sprite(oam, (uint8_t)(px + 20U + pulse), py + 16U);
            set_sprite_tile(oam, 4U);
            set_sprite_prop(oam, 1U);
            oam++;
        }

        /* CHEAT 2 (`0xCF01`): Twin Hovering Wingman Pods flanking player! */
        if (g_cheat_weapon) {
            int8_t bob = (frame_tick & 8U) ? 1 : -1;
            if (px >= 14U) {
                move_sprite(oam, px - 4U, (uint8_t)(py + 18U + bob));
                set_sprite_tile(oam, 5U);
                set_sprite_prop(oam, 1U);
                oam++;
            }
            if (px <= 130U) {
                move_sprite(oam, px + 28U, (uint8_t)(py + 18U - bob));
                set_sprite_tile(oam, 5U);
                set_sprite_prop(oam, 1U);
                oam++;
            }
        }
    }

    /* Player Shots */
    for (i = 0U; i < MAX_P_SHOTS && oam < 38U; i++) {
        if (p_shots[i].active) {
            move_sprite(oam, p_shots[i].x + 8U, p_shots[i].y + 16U);
            set_sprite_tile(oam, (p_shots[i].kind == 0U) ? 6U : 7U);
            set_sprite_prop(oam, (p_shots[i].kind == 2U) ? 1U : 2U);
            oam++;
        }
    }

    /* Enemies */
    for (i = 0U; i < MAX_ENEMIES && oam < 37U; i++) {
        if (enemies[i].active) {
            uint8_t base_t = (enemies[i].kind == 2U) ? 10U : 8U;
            uint8_t pal    = (enemies[i].kind == 2U) ? 4U  : 3U;
            move_sprite(oam, enemies[i].x + 8U,  enemies[i].y + 16U);
            set_sprite_tile(oam, base_t);
            set_sprite_prop(oam, pal);
            oam++;

            move_sprite(oam, enemies[i].x + 16U, enemies[i].y + 16U);
            set_sprite_tile(oam, (uint8_t)(base_t + 1U));
            set_sprite_prop(oam, pal);
            oam++;
        }
    }

    /* Enemy Bullets */
    for (i = 0U; i < MAX_E_SHOTS && oam < 39U; i++) {
        if (e_shots[i].active) {
            move_sprite(oam, e_shots[i].x + 8U, e_shots[i].y + 16U);
            set_sprite_tile(oam, 12U);
            set_sprite_prop(oam, 5U);
            oam++;
        }
    }

    /* Explosion Sparks */
    for (i = 0U; i < MAX_SPARKS && oam < 40U; i++) {
        if (sparks[i].active) {
            move_sprite(oam, sparks[i].x + 12U, sparks[i].y + 16U);
            set_sprite_tile(oam, 13U);
            set_sprite_prop(oam, 5U);
            oam++;
        }
    }

    /* Hide remaining unused OAM slots */
    while (oam < 40U) {
        move_sprite(oam, 0U, 0U);
        oam++;
    }
}

void main(void) {
    uint8_t i, j, exp_buf[16];
    uint8_t prev_keys = 0U;

    DISPLAY_OFF;
    if (_cpu == CGB_TYPE) {
        cpu_fast();
        set_bkg_palette(0U, 6U, bg_pals);
        set_sprite_palette(0U, 8U, spr_pals);
    }

    /* Enable 4-Channel GBC Sound */
    NR52_REG = 0x80U;
    NR51_REG = 0xFFU;
    NR50_REG = 0x77U;

    memcpy(star_slow_tile, &bg_gfx[16], 16U);
    memcpy(star_fast_tile, &bg_gfx[32], 16U);
    set_bkg_data(0U, 8U, bg_gfx);

    for (i = 0U; i < 23U; i++) {
        for (j = 0U; j < 8U; j++) {
            uint8_t row = hud_font1bpp[i * 8U + j];
            exp_buf[j * 2U]     = row;
            exp_buf[j * 2U + 1U] = row;
        }
        set_bkg_data((uint8_t)(8U + i), 1U, exp_buf);
    }
    set_sprite_data(0U, 14U, spr_gfx);
    SPRITES_8x8;

    rng_state = 0x5FA1U;
    g_cheat_shield = 0U;
    g_cheat_weapon = 0U;
    g_bombs = 2U;
    g_lives = 3U;

    init_stage();
    update_hud_vblank();
    render_oam_sprites();

    SHOW_BKG;
    SHOW_SPRITES;
    DISPLAY_ON;

    while (1) {
        uint8_t keys = joypad();
        uint8_t pressed = (uint8_t)(keys & (uint8_t)(~prev_keys));
        uint16_t mult = (g_lives >= 9U) ? 2U : 1U;
        prev_keys = keys;
        frame_tick++;

        if (game_over) {
            if (pressed & (J_START | J_A)) {
                g_lives = 3U;
                g_bombs = 2U;
                wait_vbl_done();
                DISPLAY_OFF;
                init_stage();
                DISPLAY_ON;
            }
            wait_vbl_done();
            update_hud_vblank();
            continue;
        }

        /* 8-Way Smooth Fighter Movement */
        if ((keys & J_LEFT)  && px > 6U)   px -= 2U;
        if ((keys & J_RIGHT) && px < 138U) px += 2U;
        if ((keys & J_UP)    && py > 22U)  py -= 2U;
        if ((keys & J_DOWN)  && py < 126U) py += 2U;

        if (inv_frames > 0U) inv_frames--;
        if (fire_cd > 0U)    fire_cd--;

        /* Fire Weapons (A held or tapped) */
        if ((keys & J_A) && fire_cd == 0U) {
            sfx_laser();
            if (g_cheat_weapon) {
                /* MAX 3-Way Spread + Twin Wingman Pod Lasers! */
                fire_pshot(px + 4U, py - 4U,  0, -4, 0U);
                fire_pshot(px + 2U, py - 2U, -1, -4, 1U);
                fire_pshot(px + 6U, py - 2U,  1, -4, 1U);
                if (px >= 14U)  fire_pshot(px - 10U, py, 0, -4, 2U);
                if (px <= 130U) fire_pshot(px + 18U, py, 0, -4, 2U);
                fire_cd = 6U;
            } else {
                /* Standard Single Center Plasma Bolt */
                fire_pshot(px + 4U, py - 4U, 0, -4, 0U);
                fire_cd = 8U;
            }
        }

        /* Supernova Mega-Bomb (B pressed) */
        if ((pressed & J_B) && g_bombs > 0U) {
            g_bombs--;
            trigger_megabomb();
        }

        /* Update Player Shots */
        for (i = 0U; i < MAX_P_SHOTS; i++) {
            if (p_shots[i].active) {
                int16_t nx = (int16_t)p_shots[i].x + p_shots[i].vx;
                int16_t ny = (int16_t)p_shots[i].y + p_shots[i].vy;
                if (ny < 16 || nx < 2 || nx > 152) {
                    p_shots[i].active = 0U;
                } else {
                    p_shots[i].x = (uint8_t)nx;
                    p_shots[i].y = (uint8_t)ny;
                }
            }
        }

        /* Spawn New Enemy Waves Continuously */
        if ((frame_tick & 31U) == 0U) {
            for (i = 0U; i < MAX_ENEMIES; i++) {
                if (!enemies[i].active) {
                    uint8_t r = next_rng();
                    uint8_t k = (kills_in_wave >= 8U) ? 2U : (uint8_t)(r & 1U);
                    if (k == 2U) kills_in_wave = 0U;
                    enemies[i].active = 1U;
                    enemies[i].x = (uint8_t)(14U + (r % 120U));
                    enemies[i].y = 18U;
                    enemies[i].vx = (r & 2U) ? 1 : -1;
                    enemies[i].vy = 1;
                    enemies[i].kind = k;
                    enemies[i].hp = (k == 2U) ? 5U : (uint8_t)(1U + k);
                    enemies[i].timer = 0U;
                    break;
                }
            }
        }

        /* Update Enemies & Collision Checks */
        for (i = 0U; i < MAX_ENEMIES; i++) {
            if (!enemies[i].active) continue;
            enemies[i].timer++;
            if ((enemies[i].timer & 1U) == 0U) {
                enemies[i].y = (uint8_t)(enemies[i].y + (uint8_t)enemies[i].vy);
            }
            if (enemies[i].kind != 0U) {
                int16_t ex = (int16_t)enemies[i].x + enemies[i].vx;
                if (ex <= 8 || ex >= 136) enemies[i].vx = (int8_t)(-enemies[i].vx);
                else enemies[i].x = (uint8_t)ex;
            }
            if (enemies[i].y > 138U) {
                enemies[i].active = 0U;
                continue;
            }

            /* Enemy Fires Energy Orbs */
            if (enemies[i].timer == 38U || (enemies[i].kind == 2U && enemies[i].timer == 76U)) {
                int8_t aim_vx = (px > enemies[i].x + 8U) ? 1 : ((px + 8U < enemies[i].x) ? -1 : 0);
                spawn_enemy_shot(enemies[i].x + 4U, enemies[i].y + 8U, aim_vx, 2);
            }

            /* Player Shot vs Enemy Hitbox */
            for (j = 0U; j < MAX_P_SHOTS; j++) {
                if (!p_shots[j].active) continue;
                if (p_shots[j].x + 6U >= enemies[i].x && p_shots[j].x <= enemies[i].x + 15U &&
                    p_shots[j].y + 6U >= enemies[i].y && p_shots[j].y <= enemies[i].y + 10U) {
                    p_shots[j].active = 0U;
                    if (enemies[i].hp > 1U) {
                        enemies[i].hp--;
                        score += (uint16_t)(2U * mult);
                    } else {
                        spawn_spark(enemies[i].x, enemies[i].y);
                        sfx_boom();
                        enemies[i].active = 0U;
                        kills_in_wave++;
                        score += (uint16_t)(((enemies[i].kind == 2U) ? 50U : 10U) * mult);
                        break;
                    }
                }
            }

            /* Enemy Body vs Player Ship / Golden Energy Shield */
            if (enemies[i].active &&
                px + 13U >= enemies[i].x && px <= enemies[i].x + 13U &&
                py + 9U  >= enemies[i].y && py <= enemies[i].y + 9U) {
                spawn_spark(enemies[i].x, enemies[i].y);
                enemies[i].active = 0U;
                if (g_cheat_shield) {
                    sfx_shield_ping();
                    score += (uint16_t)(15U * mult);
                } else if (inv_frames == 0U) {
                    sfx_boom();
                    if (g_lives > 1U) {
                        g_lives--;
                        inv_frames = 55U;
                    } else {
                        g_lives = 0U;
                        game_over = 1U;
                    }
                }
            }
        }

        /* Update Enemy Bullets vs Player Ship / Golden Shield */
        for (i = 0U; i < MAX_E_SHOTS; i++) {
            if (!e_shots[i].active) continue;
            {
                int16_t bx = (int16_t)e_shots[i].x + e_shots[i].vx;
                int16_t by = (int16_t)e_shots[i].y + e_shots[i].vy;
                if (by > 140 || bx < 2 || bx > 154) {
                    e_shots[i].active = 0U;
                    continue;
                }
                e_shots[i].x = (uint8_t)bx;
                e_shots[i].y = (uint8_t)by;
            }
            if (e_shots[i].x + 5U >= px && e_shots[i].x <= px + 13U &&
                e_shots[i].y + 5U >= py && e_shots[i].y <= py + 9U) {
                e_shots[i].active = 0U;
                if (g_cheat_shield) {
                    /* Vaporized harmlessly on the golden shield ring! */
                    sfx_shield_ping();
                } else if (inv_frames == 0U) {
                    spawn_spark(px, py);
                    sfx_boom();
                    if (g_lives > 1U) {
                        g_lives--;
                        inv_frames = 55U;
                    } else {
                        g_lives = 0U;
                        game_over = 1U;
                    }
                }
            }
        }

        /* Update Sparks */
        for (i = 0U; i < MAX_SPARKS; i++) {
            if (sparks[i].active) {
                if (sparks[i].ttl > 0U) sparks[i].ttl--;
                else sparks[i].active = 0U;
            }
        }

        /* VBlank Atomic VRAM / OAM Commit (Zero Mode-3 Violations!) */
        wait_vbl_done();
        if (bomb_flash > 0U) {
            bomb_flash--;
            if (_cpu == CGB_TYPE) {
                set_bkg_palette(0U, 1U, (bomb_flash & 2U) ? &bg_pals[20] : &bg_pals[0]);
            }
        }
        scroll_star_tiles_vblank();
        update_hud_vblank();
        render_oam_sprites();
    }
}
