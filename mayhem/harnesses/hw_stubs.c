/* See hw_stubs.h. Mocks the board's hardware, not firmware logic. */
#include <stdbool.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>

#include "hw_stubs.h"
#include "bus/uart/uart.h"
#include "sdcard/sd_spi.h"
#include "sdcard/fatfs/ff.h"

/* ---- UART1 ------------------------------------------------------------ */
static const uint8_t *s_in;
static size_t s_in_size, s_in_pos;
static uint8_t s_out[1 << 16];
static size_t s_out_size;

void hw_uart_set_input(const uint8_t *data, size_t size) {
    s_in = data;
    s_in_size = size;
    s_in_pos = 0;
}
size_t hw_uart_input_consumed(void) { return s_in_pos; }
const uint8_t *hw_uart_output(size_t *size) { *size = s_out_size; return s_out; }
void hw_uart_reset_output(void) { s_out_size = 0; }

uint8_t UART1_Read(void) {
    if (s_in_pos < s_in_size) return s_in[s_in_pos++];
    s_in_pos++;
    return 0;
}
/* Multi-byte values are sent little-endian, as the firmware's UART_ReadInt /
 * UART_read_u32 assemble them (low byte first). */
uint16_t UART1_ReadInt(void) {
    uint16_t lo = UART1_Read();
    uint16_t hi = UART1_Read();
    return (uint16_t)(lo | (hi << 8));
}
uint32_t UART1_read_u32(void) {
    uint32_t lo = UART1_ReadInt();
    uint32_t hi = UART1_ReadInt();
    return lo | (hi << 16);
}
void UART1_Write(uint8_t b) {
    if (s_out_size < sizeof s_out) s_out[s_out_size++] = b;
}
void UART1_WriteInt(uint16_t w) {
    UART1_Write((uint8_t)w);
    UART1_Write((uint8_t)(w >> 8));
}
void UART1_write_u32(uint32_t const d) {
    UART1_WriteInt((uint16_t)d);
    UART1_WriteInt((uint16_t)(d >> 16));
}

/* The rest of the UART driver API (uart.h). UART1 is the host link above; UART2
 * is the expansion header, with nothing attached: it never has data, and
 * bytes sent to it are dropped. */
void UART_Initialize(const EUxSelect select) { (void)select; }
uint8_t UART_Read(const EUxSelect select) { return select == U1SELECT ? UART1_Read() : 0; }
uint16_t UART_ReadInt(const EUxSelect select) {
    return select == U1SELECT ? UART1_ReadInt() : 0;
}
uint32_t UART_read_u32(EUxSelect const select) {
    return select == U1SELECT ? UART1_read_u32() : 0;
}
void UART_Write(const EUxSelect select, uint8_t b) { if (select == U1SELECT) UART1_Write(b); }
void UART_WriteInt(const EUxSelect select, uint16_t w) { if (select == U1SELECT) UART1_WriteInt(w); }
void UART_write_u32(EUxSelect const select, uint32_t const d) {
    if (select == U1SELECT) UART1_write_u32(d);
}
bool UART_IsRxReady(const EUxSelect select) {
    return select == U1SELECT && s_in_pos < s_in_size;
}
void UART_ClearBuffer(const EUxSelect select) { (void)select; }

/* ---- SD card (sd_spi.h) ---------------------------------------------- */
static uint8_t *s_img;
static size_t s_sectors;

int hw_sd_set_image(const uint8_t *data, size_t size) {
    free(s_img);
    s_sectors = (size + 511) / 512;
    s_img = calloc(s_sectors ? s_sectors : 1, 512);
    if (!s_img) return -1;
    if (size) memcpy(s_img, data, size);
    return 0;
}
const uint8_t *hw_sd_image(size_t *size) { *size = s_sectors * 512; return s_img; }
void hw_sd_free(void) { free(s_img); s_img = NULL; s_sectors = 0; }

bool SD_SPI_IsMediaPresent(void) { return true; }
bool SD_SPI_IsMediaInitialized(void) { return true; }
bool SD_SPI_MediaInitialize(void) { return true; }
bool SD_SPI_IsWriteProtected(void) { return false; }
uint16_t SD_SPI_GetSectorSize(void) { return 512; }
uint32_t SD_SPI_GetSectorCount(void) { return (uint32_t)s_sectors; }

bool SD_SPI_SectorRead(uint32_t sector, uint8_t *buffer, uint16_t count) {
    if (sector > s_sectors || count > s_sectors - sector) return false;
    memcpy(buffer, s_img + (size_t)sector * 512, (size_t)count * 512);
    return true;
}
bool SD_SPI_SectorWrite(uint32_t sector, const uint8_t *buffer, uint16_t count) {
    if (sector > s_sectors || count > s_sectors - sector) return false;
    memcpy(s_img + (size_t)sector * 512, buffer, (size_t)count * 512);
    return true;
}

