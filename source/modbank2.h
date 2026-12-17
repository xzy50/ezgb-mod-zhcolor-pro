/* mod: a second bank for new features. In the Chinese build bank 8 is nearly
   full with ezcfg.c and browser.c, so modbank2 modules live in bank 31. */
#ifdef LANG_ZH
#pragma bank 31
#else
#pragma bank 12
#endif
