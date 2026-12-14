/* Host model of the ESP-IDF 5.5.3 steps that run after start_fw_update()
 * selects the factory app. The product calls these three entry points.
 * The model follows the functions read from that IDF tag:
 *   components/app_update/esp_ota_ops.c esp_ota_set_boot_partition
 *   components/esp_partition/partition_target.c esp_partition_erase_range
 *   components/bootloader_support/src/bootloader_utility.c
 *     bootloader_utility_get_selected_boot_partition
 *   components/bootloader_support/src/bootloader_common_loader.c
 *     bootloader_common_ota_select_crc / _invalid / select_otadata
 *   components/esp_rom/linux/esp_rom_crc.c esp_rom_crc32_le
 *   components/esp_system/esp_system.c esp_restart
 *
 * image_load() (esp_image_format.c) accepts an image whose header magic is
 * ESP_IMAGE_HEADER_MAGIC and then checks segments, checksum, and hash.
 * This controller's partition table ships a factory app for the ISP jump,
 * so the factory image here is a bootable header (magic 0xE9). An erased
 * header (0xFF) fails validation and must not erase otadata. The segment
 * checksum and hash steps are not re-executed byte for byte; they pass for
 * this bootable header and fail for an erased one, which is the gate
 * esp_ota_set_boot_partition uses before erasing otadata.
 */
#include <stdint.h>
#include <stddef.h>
#include <string.h>
#include <stdbool.h>
#include "esp_err.h"
#include "esp_ota_ops.h"
#include "esp_rom_crc.h"

#define SPI_FLASH_SEC_SIZE 4096
#define FACTORY_INDEX (-1)
#define ESP_OTA_IMG_VALID 0x2u
#define ESP_OTA_IMG_INVALID 0x3u
#define ESP_OTA_IMG_ABORTED 0x4u
#define ESP_IMAGE_HEADER_MAGIC 0xE9

typedef struct {
    uint32_t ota_seq;
    uint8_t seq_label[20];
    uint32_t ota_state;
    uint32_t crc;
} esp_ota_select_entry_t;

static esp_partition_t factory_part = {
    .type = ESP_PARTITION_TYPE_APP,
    .subtype = ESP_PARTITION_SUBTYPE_APP_FACTORY,
    .address = 0x10000,
    .size = 0x100000,
    .erase_size = SPI_FLASH_SEC_SIZE,
    .label = "factory",
};
static esp_partition_t ota0_part = {
    .type = ESP_PARTITION_TYPE_APP,
    .subtype = ESP_PARTITION_SUBTYPE_APP_OTA_0,
    .address = 0x110000,
    .size = 0x100000,
    .erase_size = SPI_FLASH_SEC_SIZE,
    .label = "ota_0",
};
static esp_partition_t otadata_part = {
    .type = ESP_PARTITION_TYPE_DATA,
    .subtype = ESP_PARTITION_SUBTYPE_DATA_OTA,
    .address = 0xd000,
    .size = 0x2000,
    .erase_size = SPI_FLASH_SEC_SIZE,
    .label = "otadata",
};

static uint8_t otadata[0x2000];
static uint8_t factory_image[32];
static uint8_t ota0_image[32];
int boot_model_restarts;

static uint32_t ota_select_crc(const esp_ota_select_entry_t *s)
{
    return esp_rom_crc32_le(UINT32_MAX, (uint8_t *)&s->ota_seq, 4);
}

static bool ota_select_invalid(const esp_ota_select_entry_t *s)
{
    return s->ota_seq == UINT32_MAX || s->ota_state == ESP_OTA_IMG_INVALID || s->ota_state == ESP_OTA_IMG_ABORTED;
}

static bool ota_select_valid(const esp_ota_select_entry_t *s)
{
    return !ota_select_invalid(s) && s->crc == ota_select_crc(s);
}

static int select_otadata(const esp_ota_select_entry_t *two, bool valid0, bool valid1)
{
    if (valid0 && valid1) {
        return (two[0].ota_seq >= two[1].ota_seq) ? 0 : 1;
    }
    if (valid0) return 0;
    if (valid1) return 1;
    return -1;
}

static void read_otadata(esp_ota_select_entry_t out[2])
{
    memcpy(&out[0], otadata, sizeof(out[0]));
    memcpy(&out[1], otadata + SPI_FLASH_SEC_SIZE, sizeof(out[1]));
}

/* Mirrors bootloader_utility_get_selected_boot_partition when anti-rollback
 * is off (this project's sdkconfig leaves CONFIG_BOOTLOADER_APP_ANTI_ROLLBACK unset)
 * and a factory partition is present. */
int boot_model_selected_index(void)
{
    esp_ota_select_entry_t slots[2];
    read_otadata(slots);
    const int app_count = 1; /* temco_partitions.cvs has ota_0 only */
    if (ota_select_invalid(&slots[0]) && ota_select_invalid(&slots[1])) {
        return FACTORY_INDEX;
    }
    int active = select_otadata(slots, ota_select_valid(&slots[0]), ota_select_valid(&slots[1]));
    if (active < 0) {
        return FACTORY_INDEX;
    }
    uint32_t ota_seq = slots[active].ota_seq - 1;
    return (int)(ota_seq % app_count);
}

int boot_model_boots_factory(void)
{
    return boot_model_selected_index() == FACTORY_INDEX;
}

void boot_model_reset(void)
{
    memset(otadata, 0xFF, sizeof(otadata));
    memset(factory_image, 0xFF, sizeof(factory_image));
    memset(ota0_image, 0xFF, sizeof(ota0_image));
    factory_image[0] = ESP_IMAGE_HEADER_MAGIC;
    ota0_image[0] = ESP_IMAGE_HEADER_MAGIC;
    esp_ota_select_entry_t slot;
    memset(&slot, 0xFF, sizeof(slot));
    slot.ota_seq = 1; /* (seq - 1) % 1 == ota_0 */
    slot.ota_state = ESP_OTA_IMG_VALID;
    slot.crc = ota_select_crc(&slot);
    memcpy(otadata, &slot, sizeof(slot));
    boot_model_restarts = 0;
}

static int image_header_ok(uint32_t address)
{
    const uint8_t *image = NULL;
    if (address == factory_part.address) image = factory_image;
    else if (address == ota0_part.address) image = ota0_image;
    if (image == NULL) return 0;
    /* verify_image_header rejects anything other than the ESP image magic. */
    return image[0] == ESP_IMAGE_HEADER_MAGIC;
}

const esp_partition_t *esp_partition_find_first(esp_partition_type_t type, esp_partition_subtype_t subtype, const char *label)
{
    const esp_partition_t *parts[] = { &factory_part, &ota0_part, &otadata_part };
    for (unsigned i = 0; i < 3; i++) {
        if (parts[i]->type != type) continue;
        if (parts[i]->subtype != subtype) continue;
        if (label != NULL && strcmp(parts[i]->label, label) != 0) continue;
        return parts[i];
    }
    return NULL;
}

esp_err_t esp_partition_erase_range(const esp_partition_t *partition, size_t offset, size_t size)
{
    if (partition == NULL) return ESP_ERR_INVALID_ARG;
    if (partition->readonly) return ESP_FAIL;
    if (offset > partition->size || size > partition->size - offset) return ESP_ERR_INVALID_SIZE;
    if ((size % SPI_FLASH_SEC_SIZE) != 0 || (offset % SPI_FLASH_SEC_SIZE) != 0) return ESP_ERR_INVALID_SIZE;
    if (partition == &otadata_part) {
        memset(otadata + offset, 0xFF, size);
        return ESP_OK;
    }
    return ESP_ERR_NOT_FOUND;
}

esp_err_t esp_ota_set_boot_partition(const esp_partition_t *partition)
{
    if (partition == NULL) return ESP_ERR_INVALID_ARG;
    if (!image_header_ok(partition->address)) return 0x1503; /* ESP_ERR_OTA_VALIDATE_FAILED */
    if (partition->type != ESP_PARTITION_TYPE_APP) return ESP_ERR_INVALID_ARG;
    if (partition->subtype == ESP_PARTITION_SUBTYPE_APP_FACTORY) {
        const esp_partition_t *found = esp_partition_find_first(ESP_PARTITION_TYPE_DATA, ESP_PARTITION_SUBTYPE_DATA_OTA, NULL);
        if (found == NULL) return ESP_ERR_NOT_FOUND;
        return esp_partition_erase_range(found, 0, found->size);
    }
    return ESP_ERR_INVALID_ARG;
}

void esp_restart(void)
{
    boot_model_restarts++;
}
