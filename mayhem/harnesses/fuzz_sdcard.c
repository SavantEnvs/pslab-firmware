/*
 * fuzz_sdcard — the PSLab SD-card commands (primary command 14) over a fuzzed
 * FAT volume.
 *
 * Reaches src/sdcard/sdcard.c (SDCARD_read_file / SDCARD_write_file /
 * SDCARD_get_file_info) and through it the vendored FatFs (ff.c: f_mount
 * volume/BPB parsing, path and directory parsing, FAT12/16/32 cluster chains,
 * f_open / f_stat / f_read / f_write / f_close) and diskio.c. The SD card is a
 * RAM image and UART1 is an in-memory byte stream (mayhem/harnesses/hw_stubs.c).
 *
 * Input layout:
 *   u16 LE  N        number of UART1 bytes that follow
 *   N bytes          what the host sends on UART1: a sequence of commands,
 *                    each = 1 secondary-command byte (1 read_file, 2
 *                    write_file, 3 get_file_info, as in cmd_table[14]) followed
 *                    by that command's arguments (see src/sdcard/sdcard.h)
 *   rest             the SD card's contents (zero padded to whole sectors)
 *
 * Every input starts from a fresh copy of its own image and fresh UART buffers.
 */
#include <stddef.h>
#include <stdint.h>
#include <string.h>

#include "bus/uart/uart.h"
#include "hw_stubs.h"
#include "sdcard_proto.h"
#include "sdcard/sdcard.h"

#define MAX_COMMANDS 8

int LLVMFuzzerTestOneInput(const uint8_t *data, size_t size) {
    if (size < 2) return -1;
    size_t n = (size_t)data[0] | (size_t)data[1] << 8;
    if (n > size - 2) return -1;
    const uint8_t *uart = data + 2;

    if (hw_sd_set_image(uart + n, size - 2 - n)) return 0;
    hw_uart_set_input(uart, n);
    hw_uart_reset_output();

    for (int c = 0; c < MAX_COMMANDS; ++c) {
        size_t pos = hw_uart_input_consumed();
        if (pos >= n) break;
        uint8_t sel = uart[pos];
        switch (sel % 3) { /* 1, 2, 3 as in cmd_table[14]; wraps mod 3 */
        case 1:
            (void)UART1_Read();
            SDCARD_read_file();
            break;
        case 2:
            if (!write_args_complete(uart, n, pos + 1)) goto done;
            (void)UART1_Read();
            SDCARD_write_file();
            break;
        default:
            (void)UART1_Read();
            SDCARD_get_file_info();
            break;
        }
    }
done:
    hw_sd_free();
    return 0;
}
