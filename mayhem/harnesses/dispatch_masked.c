/*
 * src/bus/uart/uart.c is not built for fuzz_dispatch: it drives the UART
 * registers directly (busy-waits on status bits, reads RX registers), which a
 * host cannot feed, so the UART driver API is modelled in hw_stubs.c instead.
 * The UART2 / passthrough command handlers it also holds forward bytes to
 * UART2 without parsing them; fuzz_dispatch skips them (see its masked()), and
 * these definitions only satisfy cmd_table's references.
 */
#include <stdio.h>
#include <stdlib.h>

#include "bus/uart/uart.h"

static response_t masked(const char *name) {
    fprintf(stderr, "fuzz_dispatch: masked command %s was dispatched\n", name);
    abort();
}

response_t UART2_Read(void) { return masked("UART2_Read"); }
response_t UART2_ReadWord(void) { return masked("UART2_ReadWord"); }
response_t UART2_Write(void) { return masked("UART2_Write"); }
response_t UART2_WriteWord(void) { return masked("UART2_WriteWord"); }
response_t UART2_RxReady(void) { return masked("UART2_RxReady"); }
response_t UART2_SetBaud(void) { return masked("UART2_SetBaud"); }
response_t UART2_SetMode(void) { return masked("UART2_SetMode"); }
response_t UART_Passthrough(void) { return masked("UART_Passthrough"); }
