/*
 * fuzz_dispatch — the PSLab command interface: the byte stream a host sends on
 * UART1, run through the firmware's own dispatcher (STATES_RunState(
 * STATE_RUNCOMMAND) -> RunCommand -> cmd_table[primary][secondary]) and every
 * command handler behind it (buffer, SPI, I2C, oscilloscope, logic analyzer,
 * wave generator, multimeter, power source, sensors, RTC, interval, ...).
 *
 * AFL file-input target: one input file = the UART1 stream, one fresh process
 * per input (the firmware keeps state in globals, so this is what makes each
 * input's result depend only on that input).
 *
 * The board is host-modelled (mayhem/harnesses/dispatch_shim): special-function
 * registers are zero-initialised globals, UART1 reads come from the input and
 * return 0 once it is used up (as the firmware's own UART_Read does on a
 * timeout), UART2 has nothing attached, the SD card is absent.
 *
 * Commands that cannot mean anything on the host are skipped, by handler
 * (allow-list by cmd_table entry, not by raw bytes):
 *   - DEVICE_ReadRegisterData / DEVICE_WriteRegisterData: raw peek/poke of a
 *     host-supplied 16-bit address by design (PIC24 register access);
 *   - DEVICE_Reset: resets the MCU;
 *   - the UART2 and UART passthrough commands: uart.c is replaced by the UART
 *     model (see dispatch_masked.c);
 *   - commands that clear a hardware event flag and then busy-wait for the
 *     hardware to raise it (ADC1_WaitForInterruptEvent's _AD1IF,
 *     TMR5_WaitForInterruptEvent's _T5IF, DMA3REQbits.FORCE in
 *     WAVEGENERATOR_SetSineDual): with no hardware behind the flag they never
 *     return. MULTIMETER_GetVoltage, MULTIMETER_GetVoltageSummed,
 *     MULTIMETER_GetCTMUVolts, MULTIMETER_GetCapacitance, MULTIMETER_GetCapRange,
 *     WAVEGENERATOR_SetSineDual.
 */
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>

#include "commands.h"
#include "states.h"
#include "bus/uart/uart.h"
#include "helpers/device.h"
#include "instruments/multimeter.h"
#include "instruments/wavegenerator.h"
#include "hw_stubs.h"
#include "sdcard/sdcard.h"
#include "sdcard_proto.h"
#include "registers/system/system.h"
#include "xc.h"

#define MAX_COMMANDS 256
#define MAX_INPUT (1 << 20)

static int masked(command_func_t *f) {
    return f == DEVICE_ReadRegisterData || f == DEVICE_WriteRegisterData ||
           f == DEVICE_Reset || f == UART2_Read || f == UART2_ReadWord ||
           f == UART2_Write || f == UART2_WriteWord || f == UART2_RxReady ||
           f == UART2_SetBaud || f == UART2_SetMode || f == UART_Passthrough ||
           f == MULTIMETER_GetVoltage || f == MULTIMETER_GetVoltageSummed ||
           f == MULTIMETER_GetCTMUVolts || f == MULTIMETER_GetCapacitance ||
           f == MULTIMETER_GetCapRange || f == WAVEGENERATOR_SetSineDual;
}

int main(int argc, char **argv) {
    if (argc != 2) {
        fprintf(stderr, "usage: %s <uart1 stream file>\n", argv[0]);
        return 2;
    }
    FILE *f = fopen(argv[1], "rb");
    if (!f) { perror(argv[1]); return 2; }
    uint8_t *buf = malloc(MAX_INPUT);
    if (!buf) return 2;
    size_t n = fread(buf, 1, MAX_INPUT, f);
    fclose(f);

    /* Status flags a real board raises on its own and the firmware busy-waits
     * for without clearing them first: the oscillator PLL lock, the SPI receive
     * buffer, the ADC conversion done flag. */
    OSCCONbits.LOCK = 1;
    SPI1STATbits.SPIRBF = 1;
    AD1CON1bits.DONE = 1;
    SYSTEM_Initialize(); /* as main() does before entering the state loop */

    hw_uart_set_input(buf, n);
    hw_uart_reset_output();
    if (hw_sd_set_image(NULL, 0)) return 2;

    for (int c = 0; c < MAX_COMMANDS; ++c) {
        size_t pos = hw_uart_input_consumed();
        if (pos >= n) break;
        command_t p = buf[pos];
        command_t s = pos + 1 < n ? buf[pos + 1] : 0;
        /* Same bounds RunCommand applies before indexing cmd_table. */
        if (p <= NUM_PRIMARY_CMDS && s <= num_secondary_cmds[p] && masked(cmd_table[p][s])) {
            (void)UART1_Read();
            (void)UART1_Read();
            continue;
        }
        /* SDCARD_write_file: the stream must carry the payload it declares
         * (see sdcard_proto.h); a host that does not is not a valid peer. */
        if (p <= NUM_PRIMARY_CMDS && s <= num_secondary_cmds[p] &&
            cmd_table[p][s] == SDCARD_write_file && !write_args_complete(buf, n, pos + 2))
            break;
        STATES_RunState(STATE_RUNCOMMAND);
    }

    size_t out_n;
    const uint8_t *out = hw_uart_output(&out_n);
    fwrite(out, 1, out_n, stdout);
    hw_sd_free();
    free(buf);
    return 0;
}
