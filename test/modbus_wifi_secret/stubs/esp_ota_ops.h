#pragma once
#include "esp_err.h"
typedef struct { char label[16]; } esp_partition_t;
#define ESP_PARTITION_TYPE_APP 0
#define ESP_PARTITION_SUBTYPE_APP_FACTORY 0
static inline const esp_partition_t *esp_partition_find_first(int type, int subtype, const char *label)
{
    (void)type; (void)subtype; (void)label;
    return 0;
}
static inline esp_err_t esp_ota_set_boot_partition(const esp_partition_t *p)
{
    (void)p;
    return 0;
}
