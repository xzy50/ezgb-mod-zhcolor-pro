/* ============================================================================
   s4_pages.h  -  Settings Tab, Clock Editor & Modal Cards
   ========================================================================== */
#ifndef S4_PAGES_H
#define S4_PAGES_H

#include <gb/gb.h>

/* Returns: 0 = go to Tab 0 (File), 2 = pick_rom in Tab 0 then return to Settings */
UINT8 s4_settings_tab(UINT8 start_row) __banked;

/* Centered rounded modal card inside Left Main Window (s1/s2 in WRAM or NULL) */
void s4_card_toast(const UINT8 *s1, const UINT8 *s2) __banked;
void s4_card_alert_a(const UINT8 *s1, const UINT8 *s2) __banked;

/* Boot RTC ④-A restore card (returns 1 = [A] restore SD backup, 0 = [B] skip) */
UINT8 s4_boot_rtc_prompt(const UINT8 *chip_raw, const UINT8 *sd_rtc) __banked;

/* Localized boot save backup dialog inside main CGB/DMG shell */
void s4_boot_save_dialog(UINT32 save_blocks, UINT8 autosave) __banked;

#endif /* S4_PAGES_H */
