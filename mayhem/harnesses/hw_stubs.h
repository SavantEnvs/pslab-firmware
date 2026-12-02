/*
 * Host stand-ins for the PSLab hardware the fuzzed command handlers talk to:
 *   - the UART driver API (uart.h). UART1, the host <-> firmware command link:
 *     reads come from an in-memory byte stream, writes are captured into an
 *     output buffer. UART2 (expansion header) has nothing attached.
 *   - the SD card behind SPI (src/sdcard/sd_spi.h): a RAM disk image.
 *   - the RTC behind get_fattime(): a constant timestamp.
 */
#ifndef PSLAB_HW_STUBS_H
#define PSLAB_HW_STUBS_H

#include <stddef.h>
#include <stdint.h>

/* Bytes the host sends; reads past the end return 0 (an idle line). */
void hw_uart_set_input(const uint8_t *data, size_t size);
size_t hw_uart_input_consumed(void);
/* Bytes the firmware sent back since the last reset. */
const uint8_t *hw_uart_output(size_t *size);
void hw_uart_reset_output(void);

/* Card contents: `size` is rounded up to whole 512-byte sectors (zero filled).
 * The image is copied, so writes never touch `data`. */
int hw_sd_set_image(const uint8_t *data, size_t size);
const uint8_t *hw_sd_image(size_t *size);
void hw_sd_free(void);

#endif
