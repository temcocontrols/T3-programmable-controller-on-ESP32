/*
 * Symbols required by temco_bacnet and Tstat11 app code.
 */

#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include "esp_attr.h"
#include "nvs.h"
#include "user_data.h"
#include "flash.h"

#define DEFAULT_FILTER 5

/* IDF bacnet builds with NEW_IO=1, so inputs/outputs/vars live in the app.
 * Do not redefine wireguard_point / gsm_status_point / mqtt_point / snmp_point
 * here — those are already provided by IDF temco_bacnet user_data.c.
 */

EXT_RAM_BSS_ATTR Str_in_point inputs[MAX_INS];
EXT_RAM_BSS_ATTR Str_out_point outputs[MAX_OUTS];
EXT_RAM_BSS_ATTR Str_variable_point vars[MAX_VARS + 12];


uint8_t flag_receive_rmbp;

/* Moved here from temco_bacnet (removed in 4b89d01 sync); used after bind. */
void init_bound_io_defaults(void)
{
	uint16_t i;

	for (i = 0; i < MAX_INS; i++) {
		Str_in_point *pin = &inputs[i];
		memset(pin, 0, sizeof(*pin));
		pin->filter = DEFAULT_FILTER;
		pin->control = 1;
		pin->digital_analog = 1;
		pin->calibration_sign = 1;
		snprintf((char *)pin->description, sizeof(pin->description), "IN %d", (int)(i + 1));
		snprintf((char *)pin->label, sizeof(pin->label), "IN%d", (int)(i + 1));
	}

	for (i = 0; i < MAX_OUTS; i++) {
		Str_out_point *pout = &outputs[i];
		memset(pout, 0, sizeof(*pout));
		if (i < 12) {
			pout->range = 1;
			pout->digital_analog = 0;
		} else if (i < 24) {
			pout->range = 4;
			pout->digital_analog = 1;
		}
		snprintf((char *)pout->description, sizeof(pout->description), "OUT%d", (int)(i + 1));
		snprintf((char *)pout->label, sizeof(pout->label), "OUT%d", (int)(i + 1));
	}

	for (i = 0; i < MAX_VARS; i++) {
		Str_variable_point *pvar = &vars[i];
		memset(pvar, 0, sizeof(*pvar));
		pvar->digital_analog = 1;
		pvar->unused = 2;
		snprintf((char *)pvar->description, sizeof(pvar->description), "VAR%d", (int)(i + 1));
		snprintf((char *)pvar->label, sizeof(pvar->label), "VAR%d", (int)(i + 1));
	}
}

/*
 * Bind the BACnet pointers to the app arrays before BACnet initialization.
 */
void bacnet_io_buffers_bind(void)
{
	memset(inputs, 0, sizeof(inputs));
	memset(outputs, 0, sizeof(outputs));
	memset(vars, 0, sizeof(vars));
	new_inputs = inputs;
	new_outputs = outputs;
	new_vars = vars;
	init_bound_io_defaults();
}


extern uint16_t flash_trendlog_num[MAX_MONITORS * 2];
extern void save_TemcoAV_AIRALB(uint16_t index, uint16_t value);
extern uint16_t get_TemcoAVS_airlab(uint8_t index);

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
			   sizeof(flash_trendlog_num));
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
}
