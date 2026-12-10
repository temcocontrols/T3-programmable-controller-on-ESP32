/**
 * @file sd_store.c
 * @brief microSD mount (SPI) and binary trend history for HUB2.
 */

#include <stdio.h>
#include <string.h>
#include <stdbool.h>
#include <stdint.h>
#include <sys/stat.h>
#include <unistd.h>

#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "freertos/semphr.h"
#include "esp_log.h"
#include "esp_timer.h"
#include "esp_heap_caps.h"
#include "esp_wifi.h"

#include "driver/spi_master.h"
#include "driver/sdspi_host.h"
#include "sdmmc_cmd.h"
#include "esp_vfs_fat.h"

#include "ud_str.h"
#include "sd_store.h"

static const char *TAG = "SD_STORE";

#define TREND_FILE      SD_MOUNT_POINT "/trend.bin"
#define TREND_OLD_FILE  SD_MOUNT_POINT "/trend_old.bin"
#define TREND_MAX_BYTES (2 * 1024 * 1024)
#define SAMPLE_PERIOD_S 30

typedef struct {
    uint32_t t;        /* seconds since boot */
    int16_t  heap_kb;  /* free heap, KB */
    int8_t   rssi;     /* Wi-Fi RSSI, dBm, 0 when wired */
    uint8_t  flags;
    int16_t  in[4];    /* input_raw[0..3] */
    int16_t  out[2];   /* output_raw[0..1] */
} __attribute__((packed)) trend_rec_t;

const char *const sd_trend_col_name[SD_TREND_COLS] = {
    "heap", "rssi", "in0", "in1", "in2", "in3", "out0", "out1"
};

static bool s_mounted = false;
static sdmmc_card_t *s_card = NULL;
static SemaphoreHandle_t s_lock = NULL;

static trend_rec_t s_ring[SD_TREND_POINTS];
static int s_ring_head = 0;
static int s_ring_count = 0;

static bool lock(void)
{
    if (!s_lock) return false;
    return xSemaphoreTake(s_lock, pdMS_TO_TICKS(2000)) == pdTRUE;
}

static void unlock(void)
{
    if (s_lock) xSemaphoreGive(s_lock);
}

static esp_err_t mount_card(bool format_if_failed)
{
    spi_bus_config_t bus_cfg = {
        .mosi_io_num = SD_PIN_MOSI,
        .miso_io_num = SD_PIN_MISO,
        .sclk_io_num = SD_PIN_CLK,
        .quadwp_io_num = -1,
        .quadhd_io_num = -1,
        .max_transfer_sz = 8192,
    };

    esp_err_t err = spi_bus_initialize(SD_SPI_HOST, &bus_cfg, SDSPI_DEFAULT_DMA);
    if (err != ESP_OK && err != ESP_ERR_INVALID_STATE) {
        ESP_LOGE(TAG, "spi_bus_initialize failed: %s", esp_err_to_name(err));
        return err;
    }

    sdmmc_host_t host = SDSPI_HOST_DEFAULT();
    host.slot = SD_SPI_HOST;

    sdspi_device_config_t slot_cfg = SDSPI_DEVICE_CONFIG_DEFAULT();
    slot_cfg.gpio_cs = SD_PIN_CS;
    slot_cfg.host_id = SD_SPI_HOST;

    esp_vfs_fat_mount_config_t mount_cfg = {
        .format_if_mount_failed = format_if_failed,
        .max_files = 4,
        .allocation_unit_size = 16 * 1024,
        .disk_status_check_enable = false,
    };

    err = esp_vfs_fat_sdspi_mount(SD_MOUNT_POINT, &host, &slot_cfg, &mount_cfg, &s_card);
    if (err != ESP_OK) {
        ESP_LOGW(TAG, "card mount failed: %s", esp_err_to_name(err));
        s_card = NULL;
        return err;
    }

    s_mounted = true;
    ESP_LOGI(TAG, "card mounted at %s: %s %u MB", SD_MOUNT_POINT,
             s_card->cid.name, (unsigned)(s_card->csd.capacity / (1024 * 1024 / 512)));
    return ESP_OK;
}

esp_err_t sd_store_init(void)
{
    if (!s_lock) {
        s_lock = xSemaphoreCreateMutex();
        if (!s_lock) return ESP_ERR_NO_MEM;
    }
    if (s_mounted) return ESP_OK;
    return mount_card(false);
}

bool sd_store_card_ready(void)
{
    return s_mounted;
}

bool sd_store_info(uint64_t *total_kb, uint64_t *free_kb, uint16_t *card_type)
{
    if (total_kb) *total_kb = 0;
    if (free_kb) *free_kb = 0;
    if (card_type) *card_type = 0;
    if (!s_mounted) return false;

    uint64_t total = 0, freeb = 0;
    if (esp_vfs_fat_info(SD_MOUNT_POINT, &total, &freeb) != ESP_OK) return false;
    if (total_kb) *total_kb = total / 1024;
    if (free_kb) *free_kb = freeb / 1024;
    if (card_type) *card_type = (uint16_t)(s_card->is_mmc ? 1 : 0);
    return true;
}

esp_err_t sd_store_format(void)
{
    if (!s_mounted || !s_card) return ESP_ERR_INVALID_STATE;
    if (!lock()) return ESP_ERR_TIMEOUT;

    esp_err_t err = esp_vfs_fat_sdcard_format(SD_MOUNT_POINT, s_card);
    unlock();
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "format failed: %s", esp_err_to_name(err));
        return err;
    }
    ESP_LOGW(TAG, "card formatted, history cleared");
    return ESP_OK;
}

static void ring_push(const trend_rec_t *rec)
{
    s_ring[s_ring_head] = *rec;
    s_ring_head = (s_ring_head + 1) % SD_TREND_POINTS;
    if (s_ring_count < SD_TREND_POINTS) s_ring_count++;
}

static void card_append(const trend_rec_t *rec)
{
    if (!s_mounted) return;
    if (!lock()) return;

    FILE *f = fopen(TREND_FILE, "ab");
    if (f) {
        long size = 0;
        if (fseek(f, 0, SEEK_END) == 0) size = ftell(f);
        if (size >= TREND_MAX_BYTES) {
            fclose(f);
            remove(TREND_OLD_FILE);
            rename(TREND_FILE, TREND_OLD_FILE);
            f = fopen(TREND_FILE, "ab");
        }
        if (f) {
            fwrite(rec, sizeof(*rec), 1, f);
            fclose(f);
        }
    }
    unlock();
}

esp_err_t sd_store_sample(void)
{
    trend_rec_t rec = {0};
    rec.t = (uint32_t)(esp_timer_get_time() / 1000000LL);
    rec.heap_kb = (int16_t)(esp_get_free_heap_size() / 1024);

    wifi_ap_record_t ap = {0};
    if (esp_wifi_sta_get_ap_info(&ap) == ESP_OK) rec.rssi = (int8_t)ap.rssi;

    for (int i = 0; i < 4; i++) rec.in[i] = (int16_t)input_raw[i];
    rec.out[0] = (int16_t)output_raw[0];
    rec.out[1] = (int16_t)output_raw[1];

    if (!lock()) return ESP_ERR_TIMEOUT;
    ring_push(&rec);
    unlock();

    card_append(&rec);
    return ESP_OK;
}

static void trend_task(void *arg)
{
    (void)arg;
    vTaskDelay(pdMS_TO_TICKS(5000));
    for (;;) {
        sd_store_sample();
        vTaskDelay(pdMS_TO_TICKS(SAMPLE_PERIOD_S * 1000));
    }
}

void sd_store_trend_start(void)
{
    xTaskCreate(trend_task, "sd_trend", 4096, NULL, 3, NULL);
}

static int16_t rec_value(const trend_rec_t *r, int col)
{
    switch (col) {
    case 0: return r->heap_kb;
    case 1: return r->rssi;
    case 2: return r->in[0];
    case 3: return r->in[1];
    case 4: return r->in[2];
    case 5: return r->in[3];
    case 6: return r->out[0];
    case 7: return r->out[1];
    default: return 0;
    }
}

static int col_index(const char *name)
{
    if (!name || !*name) return 0;
    for (int i = 0; i < SD_TREND_COLS; i++) {
        if (strcmp(name, sd_trend_col_name[i]) == 0) return i;
    }
    return -1;
}

static int emit_json(const char *src, int col, int n, const trend_rec_t *recs, char *out, size_t out_len)
{
    int off = snprintf(out, out_len, "{\"src\":\"%s\",\"col\":\"%s\",\"n\":%d,\"pts\":[",
                       src, sd_trend_col_name[col], n);
    for (int i = 0; i < n && off < (int)out_len; i++) {
        off += snprintf(out + off, out_len - off, "%s[%u,%d]",
                        i ? "," : "", (unsigned)recs[i].t, (int)rec_value(&recs[i], col));
    }
    if (off < (int)out_len) off += snprintf(out + off, out_len - off, "]}");
    return off;
}

int sd_store_history(const char *col, int n, char *out, size_t out_len)
{
    int ci = col_index(col);
    if (ci < 0) return -1;
    if (n <= 0) n = SD_TREND_POINTS;
    if (n > SD_TREND_POINTS) n = SD_TREND_POINTS;

    if (s_mounted && lock()) {
        FILE *f = fopen(TREND_FILE, "rb");
        if (f) {
            long size = 0;
            if (fseek(f, 0, SEEK_END) == 0) size = ftell(f);
            int total = (int)(size / (long)sizeof(trend_rec_t));
            int want = total < n ? total : n;
            if (want > 0 &&
                fseek(f, (long)(total - want) * (long)sizeof(trend_rec_t), SEEK_SET) == 0) {
                trend_rec_t *tmp = malloc(sizeof(trend_rec_t) * (size_t)want);
                if (tmp) {
                    int got = (int)fread(tmp, sizeof(trend_rec_t), (size_t)want, f);
                    int written = emit_json("sd", ci, got, tmp, out, out_len);
                    free(tmp);
                    fclose(f);
                    unlock();
                    return written;
                }
            }
            fclose(f);
        }
        unlock();
    }

    if (!lock()) return -1;
    trend_rec_t tmp[SD_TREND_POINTS];
    int cnt = s_ring_count;
    if (cnt > n) cnt = n;
    int start = (s_ring_head - cnt + SD_TREND_POINTS) % SD_TREND_POINTS;
    for (int i = 0; i < cnt; i++) {
        tmp[i] = s_ring[(start + i) % SD_TREND_POINTS];
    }
    unlock();
    return emit_json("ram", ci, cnt, tmp, out, out_len);
}
