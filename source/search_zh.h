#ifndef SEARCH_ZH_H
#define SEARCH_ZH_H

#include <gb/gb.h>

#define SRCH_SRAM_BANK   31U
#define SRCH_CACHE_BASE  0xA000U   /* 416 * 14 = 5,824 B [0xA000..0xB6BF] */
#define SRCH_ACTIVE_MAP  0xB700U   /* 416 * 2  =   832 B [0xB700..0xBA3F] */
#define SRCH_TEMP_MAP    0xBA40U   /* 416 * 2  =   832 B [0xBA40..0xBD7F] */

/* Opens 10px 9x4 A-Z/0-9 Search Popup.
   On START with >= 1 matches, commits all matching entry indices into SRCH_ACTIVE_MAP,
   sets s6_srch_active = 1 and s6_srch_count = match_cnt, and returns 1U.
   Returns 0U if cancelled (B on empty query, SELECT, or START on empty query). */
UINT8 search_zh_open(void) __banked;

#endif /* SEARCH_ZH_H */
