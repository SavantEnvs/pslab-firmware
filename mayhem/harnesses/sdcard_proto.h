/* Shared by fuzz_sdcard and fuzz_dispatch. */
#ifndef PSLAB_SDCARD_PROTO_H
#define PSLAB_SDCARD_PROTO_H
#include <stddef.h>
#include <stdint.h>

#define FILENAME_SIZE 13 /* SFN_MAX + SFN_SUFFIX_LEN + 1 in sdcard.c */

/*
 * SDCARD_write_file reads `data_size` (u32) payload bytes from UART1 after the
 * filename and mode (sdcard.h: "Rx[512] data [repeats until data_size
 * written]"). On the board UART1_Read blocks until the host sends them, so a
 * stream that declares more payload than it carries is not a valid host
 * transaction. Returns false for such a stream.
 */
static inline int write_args_complete(const uint8_t *u, size_t n, size_t pos) {
    size_t i = 0;
    while (i < FILENAME_SIZE) {         /* get_filename: stops after a NUL */
        uint8_t c = pos + i < n ? u[pos + i] : 0;
        i++;
        if (!c) break;
    }
    pos += i + 1;                       /* + mode byte */
    if (pos + 4 > n) return 0;
    uint32_t size = (uint32_t)u[pos] | (uint32_t)u[pos + 1] << 8 |
                    (uint32_t)u[pos + 2] << 16 | (uint32_t)u[pos + 3] << 24;
    pos += 4;
    return size <= n - pos;
}

#endif
