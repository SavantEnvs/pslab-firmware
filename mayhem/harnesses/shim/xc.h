/*
 * Host stand-in for Microchip XC16's <xc.h> (PIC24EP256GP204 device header).
 *
 * The SD-card command path (src/sdcard/sdcard.c) only touches a handful of
 * special-function registers through registers/system/{system,watchdog}.h.
 * On the host they are plain globals defined in mayhem/harnesses/hw_stubs.c;
 * nothing in the fuzzed code reads them back.
 */
#ifndef PSLAB_HOST_XC_H
#define PSLAB_HOST_XC_H

#include <stdint.h>

typedef struct {
    unsigned POR : 1;
    unsigned BOR : 1;
    unsigned IDLE : 1;
    unsigned SLEEP : 1;
    unsigned WDTO : 1;
    unsigned SWDTEN : 1;
    unsigned SWR : 1;
    unsigned EXTR : 1;
    unsigned VREGS : 1;
    unsigned CM : 1;
    unsigned : 1;
    unsigned VREGSF : 1;
    unsigned : 2;
    unsigned IOPUWR : 1;
    unsigned TRAPR : 1;
} RCONBITS;

extern volatile uint16_t CORCON;
extern volatile RCONBITS RCONbits;

#define __DEVID_BASE 0xFF0000UL
#define ClrWdt() ((void)0)
#define Nop() ((void)0)

#endif /* PSLAB_HOST_XC_H */
