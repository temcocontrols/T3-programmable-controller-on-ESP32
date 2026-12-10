/**
 * @file sd_store.h
 * @brief microSD storage for trend history on HUB2 (SPI mode).
 *
 * Hardware: HUB2_REV1 socket J14 (MICRO_SD).  Wiring from pstxnet.dat:
 *   J14/2 (DAT3/CS)  -> IO42
 *   J14/3 (CMD/MOSI) -> IO41
 *   J14/5 (CLK)      -> IO40
 *   J14/7 (DAT0/MISO)-> IO39
 * J14 pins 1,8,14,15 are GND, J14/4 is 3V3.  The socket runs in 4-wire SPI mode,
 * which matches #define SD_BUS SPI_BUS_TYPE in product.h.
 *
 * Note: IO39..IO42 are the ESP32-S3 JTAG pins, so JTAG debug is not available
 * while the card interface is enabled.
 */

#ifndef SD_STORE_H
#define SD_STORE_H

#include <stdint.h>
#include <stdbool.h>
#include <stddef.h>
#include "esp_err.h"

#ifdef __cplusplus
extern "C" {
#endif

#define SD_SPI_HOST      SPI3_HOST      /* SPI2_HOST is taken by mm_spi (HY3131) */
#define SD_PIN_CS        42
#define SD_PIN_MOSI      41
#define SD_PIN_CLK       40
#define SD_PIN_MISO      39
#define SD_MOUNT_POINT   "/sdcard"

#define SD_TREND_COLS    8
#define SD_TREND_POINTS  240            /* RAM ring depth when no card is fitted */

/* Column names, in this order: heap, rssi, in0..in3, out0, out1 */
extern const char *const sd_trend_col_name[SD_TREND_COLS];

/** Mount the card.  Safe to call when no card is fitted; returns an error then. */
esp_err_t sd_store_init(void);

/** True when a card is mounted and writable. */
bool sd_store_card_ready(void);

/** Capacity in kilobytes.  Returns false when no card is mounted. */
bool sd_store_info(uint64_t *total_kb, uint64_t *free_kb, uint16_t *card_type);

/** Erase and re-create the FAT volume.  All trend data is lost. */
esp_err_t sd_store_format(void);

/** Take one sample and append it to the RAM ring and, when present, the card. */
esp_err_t sd_store_sample(void);

/** Start the 30 s trend logger task. */
void sd_store_trend_start(void);

/**
 * Build a JSON document with the newest @p n samples of column @p col.
 * Result: {"src":"sd"|"ram","col":"heap","n":N,"pts":[[t,v],...]}
 * @return number of bytes written, or -1 when the column name is unknown.
 */
int sd_store_history(const char *col, int n, char *out, size_t out_len);

#ifdef __cplusplus
}
#endif

#endif /* SD_STORE_H */
