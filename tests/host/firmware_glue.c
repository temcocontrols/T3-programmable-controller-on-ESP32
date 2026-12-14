#include "freertos/FreeRTOS.h"
#include "esp_system.h"
#include "flash.h"
#include "wifi.h"
#include "define.h"
#include "nvs.h"

#include <string.h>

SemaphoreHandle_t CountHandle;
STR_Task_Test task_test;
STR_MODBUS Modbus;
uint16_t Test[50];
STR_PLC plc_power;

void rtc_value_backup_flush(void)
{
}

void mini_bms_clear_bootloader_indication(void)
{
}

/* Same control flow as tcp_server.c esp_retboot. A normal product type restarts. */
void esp_retboot(void)
{
    if (((Modbus.mini_type == PROJECT_RMC1232) || (Modbus.mini_type == MINI_BMS && Test[48] == 0))
        && (plc_power.flag_48V_exist != 1)) {
        if (Modbus.mini_type == MINI_BMS)
            mini_bms_clear_bootloader_indication();
        return;
    }
    rtc_value_backup_flush();
    esp_restart();
}

/* Same sequence as flash.c save_wifi_info: the station record is committed to NVS. */
esp_err_t save_wifi_info(void)
{
    nvs_handle_t my_handle;
    esp_err_t err;

    debug_info("save_wifi_info\n");
    err = nvs_open(STORAGE_NAMESPACE, NVS_READWRITE, &my_handle);
    if (err != ESP_OK) return err;

    err = nvs_set_blob(my_handle, FLASH_SSID_INFO, (const void *)(&SSID_Info), sizeof(STR_SSID));
    if (err != ESP_OK) return err;
    debug_info("nvs_set_blob\n");

    err = nvs_commit(my_handle);
    if (err != ESP_OK) return err;
    debug_info("nvs_commit\n");

    nvs_close(my_handle);
    return ESP_OK;
}
