/* Board pieces only the SD-card target (fuzz_sdcard / sdcard_selftest) needs:
 * the two SFRs its headers name (see shim/xc.h) and the RTC. */
#include "xc.h"
#include "sdcard/fatfs/ff.h"

volatile uint16_t CORCON;
volatile RCONBITS RCONbits;

/* ---- RTC ---------------------------------------------------------------
 * src/sdcard/fatfs/ff_time.c reads the DS1307 over I2C; the host has none, so
 * every file gets 2021-04-13 12:00:00. */
DWORD get_fattime(void) {
    return ((DWORD)(2021 - 1980) << 25) | ((DWORD)4 << 21) | ((DWORD)13 << 16) |
           ((DWORD)12 << 11);
}
