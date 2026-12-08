/*
 * Symbols required by IDF temco_bacnet (NEW_IO=1) and Tstat11 app code.
 * Keep IDF temco_bacnet unchanged; provide app-side definitions here.
 */

#include <stdint.h>
#include <string.h>
#include "esp_attr.h"
#include "nvs.h"
#include "user_data.h"
#include "flash.h"

/* IDF bacnet builds with NEW_IO=1, so inputs/outputs/vars live in the app. */
EXT_RAM_BSS_ATTR Str_in_point inputs[MAX_INS];
EXT_RAM_BSS_ATTR Str_out_point outputs[MAX_OUTS];
EXT_RAM_BSS_ATTR Str_variable_point vars[MAX_VARS + 12];

EXT_RAM_BSS_ATTR Str_Wireguard_point wireguard_point;
EXT_RAM_BSS_ATTR Str_Gsm_status_point gsm_status_point;
EXT_RAM_BSS_ATTR Str_Mqtt_point mqtt_point;
EXT_RAM_BSS_ATTR Str_Snmp_point snmp_point;

uint8_t flag_receive_rmbp;

/*
 * IDF temco_bacnet is built with NEW_IO=1 and accesses IO via new_inputs /
 * new_outputs / new_vars. Point those at the app arrays before any bacnet
 * init, otherwise Count_*_Object_Number crashes on NULL (EXCVADDR ~0x23).
 */
void bacnet_io_buffers_bind(void)
{
	new_inputs = inputs;
	new_outputs = outputs;
	new_vars = vars;
}

extern uint32_t flash_trendlog_num[];
extern void save_TemcoAV_AIRALB(uint16_t index, uint16_t value);
extern uint16_t get_TemcoAVS_airlab(uint8_t index);
extern esp_err_t save_point_info(uint8_t point_type);

#define MAX_TREND_PAGE_DEFAULT 16
#define FLASH_TRENDLOG_NUM_KEY "TRENDLOG_NUM"

uint16_t get_max_trend_page(void)
{
	return MAX_TREND_PAGE_DEFAULT;
}

void save_flash_trendlog_num(void)
{
	nvs_handle_t my_handle;
	esp_err_t err = nvs_open(STORAGE_NAMESPACE, NVS_READWRITE, &my_handle);
	if (err != ESP_OK) {
		return;
	}

	err = nvs_set_blob(my_handle, FLASH_TRENDLOG_NUM_KEY, flash_trendlog_num,
			   sizeof(uint32_t) * MAX_MONITORS * 2);
	if (err == ESP_OK) {
		nvs_commit(my_handle);
	}
	nvs_close(my_handle);
}

char *get_TemcoAV_description(uint8_t index)
{
	switch (index) {
	case 0: return "device id";
	case 1: return "baudrate";
	case 2: return "protocal";
	default: return " ";
	}
}

char *get_TemcoAV_label(uint8_t index)
{
	switch (index) {
	case 0: return "ID";
	case 1: return "baudrate";
	case 2: return "protocal";
	default: return " ";
	}
}

uint16_t get_TemcoAVS_value(uint8_t index)
{
	return get_TemcoAVS_airlab(index);
}

void save_TemcoAV_value(uint16_t index, uint32_t value)
{
	save_TemcoAV_AIRALB(index, (uint16_t)value);
	save_point_info(0);
}
