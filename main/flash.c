#include <stdio.h>
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "esp_system.h"
#include "nvs_flash.h"
#include "nvs.h"
#include "esp_flash.h"
#include "flash.h"
#include "wifi.h"
#include "define.h"
#include "ud_str.h"
#include "user_data.h"
#include "bacnet.h"
#include "esp_log.h"

#include "esp_partition.h"
#include "esp_heap_caps.h"
#include "esp_system.h"
#include <string.h>
#include "freertos/semphr.h"
#include "ud_str.h"
#include "user_data.h"
#include "driver/uart.h"
#include "scan.h"
#include "WireGuard_App.h"
#include "store.h"

uint8_t ChangeFlash;
uint16_t count_write_Flash;
uint8_t count_reboot = 0;
extern S16_T timezone;
extern U8_T lcddisplay[7];
void Get_AVS(void);

extern const uint8 Var_Description[16][21];
extern const uint8 Var_label[16][9];

extern uint16_t input_cal[16];

extern uint16_t count_lcd_time_off_delay;
extern uint8_t com_config_back[3];

extern uint16_t current_page;
extern char sntp_server[30];

#if 1//LSW_ON_OFF
extern uint16_t LSW_on_time;
extern uint16_t LSW_off_time;
#endif

extern uint32_t  high_spd_counter_tempbuf[32/*HI_COMMON_CHANNEL*/];

#define POINT_INFO_ADDR	0
#define POINT_INFO_LEN 	0x10000

#define TRENDLOG_ADDR	0x10000
#define TRENDLOG_LEN	0x10000

#define SPI_FLASH_SEC_SIZE 4096

/* ---- trendlog page lock ---------------------------------------------------

   save_trendlog() runs in the monitor task. It erases one 4 KB page, then
   writes it. read_trendlog() runs in the HTTP task and reads the same pages.
   Nothing spaced the two apart, so a read that landed inside the erase came
   back blank or half old, half new.

   This one mutex serialises one page access at a time. It changes no stored
   layout, no record size and no page count. Both callers keep their existing
   signatures.

   Created once in Flash_Inital(), which app_main() calls before the monitor
   task or the HTTP server starts. If it is not there yet, both functions run
   unlocked, as they did before.                                            */

static SemaphoreHandle_t trendlog_lock = NULL;

static int trendlog_lock_take(TickType_t wait)
{
	if (trendlog_lock == NULL)
	{
		return true;
	}
	return xSemaphoreTake(trendlog_lock, wait) == pdTRUE;
}

static void trendlog_lock_give(void)
{
	if (trendlog_lock != NULL)
	{
		(void)xSemaphoreGive(trendlog_lock);
	}
}

esp_err_t save_uint8_to_flash(const char* key, uint8_t value)
{
	nvs_handle_t my_handle;
	esp_err_t err;
	// Open
	err = nvs_open(STORAGE_NAMESPACE, NVS_READWRITE, &my_handle);
	if (err != ESP_OK) return err;

	err = nvs_set_u8(my_handle, key, value);
	if (err != ESP_OK) { nvs_close(my_handle); return err; }

	/* nvs_close() only releases the handle; without nvs_commit() the value
	 * stays in the page cache and is lost if the unit is powered off. */
	err = nvs_commit(my_handle);
	nvs_close(my_handle);
	return err;
}

esp_err_t save_uint16_to_flash(const char* key, uint16_t value)
{
	nvs_handle_t my_handle;
	esp_err_t err;
//	return ESP_OK;
	// Open
	err = nvs_open(STORAGE_NAMESPACE, NVS_READWRITE, &my_handle);
	if (err != ESP_OK) return err;

	err = nvs_set_u16(my_handle, key, value);
	if (err != ESP_OK) { nvs_close(my_handle); return err; }

	err = nvs_commit(my_handle);
	nvs_close(my_handle);
	return err;
}

esp_err_t save_int16_to_flash(const char* key, int16_t value)
{
	nvs_handle_t my_handle;
	esp_err_t err;

	// Open
	err = nvs_open(STORAGE_NAMESPACE, NVS_READWRITE, &my_handle);
	if (err != ESP_OK) return err;

	err = nvs_set_i16(my_handle, key, value);
	if (err != ESP_OK) { nvs_close(my_handle); return err; }

	err = nvs_commit(my_handle);
	nvs_close(my_handle);
	return err;
}

esp_err_t read_uint8_from_falsh(const char* key, uint8_t* value)
{
	nvs_handle_t my_handle;
	esp_err_t err;

	// Open
	err = nvs_open(STORAGE_NAMESPACE, NVS_READWRITE, &my_handle);
	if (err != ESP_OK) return err;
	err = nvs_get_u8(my_handle, key, value);
	if(err ==ESP_ERR_NVS_NOT_FOUND)
	{
		return ESP_ERR_NVS_NOT_FOUND;
	}
	nvs_close(my_handle);
	return ESP_OK;
}

esp_err_t read_uint16_from_falsh(const char* key, uint16_t* value)
{
	nvs_handle_t my_handle;
	esp_err_t err;

	// Open
	err = nvs_open(STORAGE_NAMESPACE, NVS_READWRITE, &my_handle);
	if (err != ESP_OK) return err;
	err = nvs_get_u16(my_handle, key, value);
	if(err ==ESP_ERR_NVS_NOT_FOUND)
	{
		return ESP_ERR_NVS_NOT_FOUND;
	}
	nvs_close(my_handle);
	return ESP_OK;
}


esp_err_t read_default_from_flash(void)
{
	nvs_handle_t my_handle;
	esp_err_t err;
	uint8_t temp[4];
	uint16_t temp_int[2];
	size_t len;

	esp_err_t ret = nvs_flash_init();
	if (ret == ESP_ERR_NVS_NO_FREE_PAGES || ret == ESP_ERR_NVS_NEW_VERSION_FOUND) {
	  ESP_ERROR_CHECK(nvs_flash_erase());
	  ret = nvs_flash_init();

	}
	// Open

	err = nvs_open(STORAGE_NAMESPACE, NVS_READWRITE, &my_handle);
	if (err != ESP_OK) return err;
	ESP_LOGI("FL","Read_default_from_flash nvs_open");

	err = nvs_get_u8(my_handle,FLASH_MODBUS_ID, &Modbus.address);
	if(err ==ESP_ERR_NVS_NOT_FOUND)
	{
		Modbus.address = 1;
		nvs_set_u8(my_handle, FLASH_MODBUS_ID, Modbus.address);
	}
	err = nvs_get_u8(my_handle, FLASH_BAUD_RATE, &Modbus.baudrate[0]);
	if(err ==ESP_ERR_NVS_NOT_FOUND)
	{
		Modbus.baudrate[0] = 9;
		nvs_set_u8(my_handle, FLASH_BAUD_RATE, Modbus.baudrate[0]);
	}

	err = nvs_get_u8(my_handle, FLASH_BAUD_RATE2, &Modbus.baudrate[2]);

	if(err ==ESP_ERR_NVS_NOT_FOUND)
	{
		Modbus.baudrate[2] = 9;
		nvs_set_u8(my_handle, FLASH_BAUD_RATE2, Modbus.baudrate[2]);
	}
	err = nvs_get_u8(my_handle, FLASH_SERIAL_NUM1, &Modbus.serialNum[0]);
	if(err ==ESP_ERR_NVS_NOT_FOUND)
	{
		Modbus.serialNum[0] = 4;
		nvs_set_u8(my_handle, FLASH_SERIAL_NUM1, Modbus.serialNum[0]);
	}

	err = nvs_get_u8(my_handle, FLASH_SERIAL_NUM2, &Modbus.serialNum[1]);
	if(err ==ESP_ERR_NVS_NOT_FOUND)
	{
		Modbus.serialNum[1] = 4;
		nvs_set_u8(my_handle, FLASH_SERIAL_NUM2, Modbus.serialNum[1]);
	}

	err = nvs_get_u8(my_handle, FLASH_SERIAL_NUM3, &Modbus.serialNum[2]);
	if(err ==ESP_ERR_NVS_NOT_FOUND)
	{
		Modbus.serialNum[2] = 0;
		nvs_set_u8(my_handle, FLASH_SERIAL_NUM3, Modbus.serialNum[2]);
	}

	err = nvs_get_u8(my_handle, FLASH_SERIAL_NUM4, &Modbus.serialNum[3]);
	if(err ==ESP_ERR_NVS_NOT_FOUND)
	{
		Modbus.serialNum[3] = 0;
		nvs_set_u8(my_handle, FLASH_SERIAL_NUM4, Modbus.serialNum[3]);
	}

	/* T3000 Product Type comes from this byte (88 = T3Controller). Same key as TSTAT11. */
	err = nvs_get_u8(my_handle, FLASH_PRODUCT_MODEL, &Modbus.product_model);
	if(err == ESP_ERR_NVS_NOT_FOUND || Modbus.product_model == 0)
	{
		Modbus.product_model = 88;
		nvs_set_u8(my_handle, FLASH_PRODUCT_MODEL, Modbus.product_model);
	}

	err = nvs_get_u8(my_handle, FLASH_HARDWARE_REV, &Modbus.hardRev);
	if(err == ESP_ERR_NVS_NOT_FOUND)
	{
		Modbus.hardRev = 2;
		nvs_set_u8(my_handle, FLASH_HARDWARE_REV, Modbus.hardRev);
	}

	err = nvs_get_u8(my_handle, FLASH_INSTANCE1, &temp[0]);
	if(err ==ESP_ERR_NVS_NOT_FOUND)
	{
		temp[0] = Modbus.serialNum[0];
		nvs_set_u8(my_handle, FLASH_INSTANCE1, temp[0]);
	}

	err = nvs_get_u8(my_handle, FLASH_INSTANCE2, &temp[1]);
	if(err ==ESP_ERR_NVS_NOT_FOUND)
	{
		temp[1] = Modbus.serialNum[1];
		nvs_set_u8(my_handle, FLASH_INSTANCE2, temp[1]);
	}

	err = nvs_get_u8(my_handle, FLASH_INSTANCE3, &temp[2]);
	if(err ==ESP_ERR_NVS_NOT_FOUND)
	{
		temp[2] = Modbus.serialNum[2];
		nvs_set_u8(my_handle, FLASH_INSTANCE3, temp[2]);
	}

	err = nvs_get_u8(my_handle, FLASH_INSTANCE4, &temp[3]);
	if(err ==ESP_ERR_NVS_NOT_FOUND)
	{
		temp[3] = Modbus.serialNum[3];
		nvs_set_u8(my_handle, FLASH_INSTANCE4, temp[3]);
	}
	Instance = ((uint32)temp[3]<<24)+((uint32)temp[2]<<16)+((uint16)temp[1]<<8) + temp[0];
	if((Instance >= 0x3fffff) || ((Instance == 1028) &&  (Modbus.serialNum[0] != 4)))
	{
		Instance =  Modbus.serialNum[0] + (U16_T)(Modbus.serialNum[1] << 8) + ((U32_T)Modbus.serialNum[2] << 16) + ((U32_T)Modbus.serialNum[3] << 24);
		nvs_set_u8(my_handle, FLASH_INSTANCE1, temp[0]);
		nvs_set_u8(my_handle, FLASH_INSTANCE2, temp[1]);
		nvs_set_u8(my_handle, FLASH_INSTANCE3, temp[2]);
		nvs_set_u8(my_handle, FLASH_INSTANCE4, temp[3]);
	}
	err = nvs_get_u8(my_handle, FLASH_FIX_COM_CONFIG, &Modbus.fix_com_config);
	if(err == ESP_ERR_NVS_NOT_FOUND)
	{
		Modbus.fix_com_config = 1;
		nvs_set_u8(my_handle, FLASH_FIX_COM_CONFIG, Modbus.fix_com_config);
	}

	err = nvs_get_u16(my_handle, FLASH_WRITE_FLASH, &Modbus.write_flash);
	if(err ==ESP_ERR_NVS_NOT_FOUND)
	{
		Modbus.write_flash = 0;
		nvs_set_u16(my_handle, FLASH_WRITE_FLASH, Modbus.write_flash);
	}

	if(Modbus.write_flash != 0)
	{
		ChangeFlash = 2;
		count_write_Flash = 0;
	}
	else
		ChangeFlash = 0;

	err = nvs_get_u8(my_handle, FLASH_UART_CONFIG, &Modbus.com_config[0]);
	if(err ==ESP_ERR_NVS_NOT_FOUND)
	{
		Modbus.com_config[0] = MODBUS_SLAVE;
		nvs_set_u8(my_handle, FLASH_UART_CONFIG, Modbus.com_config[0]);
	}
	err = nvs_get_u8(my_handle, FLASH_UART2_CONFIG, &Modbus.com_config[2]);
	if(err ==ESP_ERR_NVS_NOT_FOUND)
	{
		Modbus.com_config[2] = MODBUS_SLAVE;
		nvs_set_u8(my_handle, FLASH_UART2_CONFIG, Modbus.com_config[2]);
	}

	// for get rid of modbus slave and master
	if(Modbus.fix_com_config == 0)
	{
		if(Modbus.com_config[0] == MODBUS_MASTER)
		{
			Modbus.com_config[0] = MODBUS_SLAVE;
			nvs_set_u8(my_handle, FLASH_UART_CONFIG, Modbus.com_config[0]);
		}
		if(Modbus.com_config[2] == MODBUS_MASTER)
		{
			Modbus.com_config[2] = MODBUS_SLAVE;
			nvs_set_u8(my_handle, FLASH_UART2_CONFIG, Modbus.com_config[2]);
		}
	}
	com_config_back[0] = Modbus.com_config[0];
	com_config_back[2] = Modbus.com_config[2];

	err = nvs_get_u8(my_handle, FLASH_MINI_TYPE, &Modbus.mini_type);
	if((err == ESP_ERR_NVS_NOT_FOUND) || (Modbus.mini_type < PROJECT_HUB))
	{
		Modbus.mini_type = MINI_TSTAT11;
		nvs_set_u8(my_handle, FLASH_MINI_TYPE, Modbus.mini_type);
	}
	err = nvs_get_u8(my_handle, FLASH_THEME_TYPE, &Modbus.LcdTheme);
	if(err == ESP_ERR_NVS_NOT_FOUND)
	{
		Modbus.LcdTheme = 0;
		nvs_set_u8(my_handle, FLASH_THEME_TYPE, Modbus.LcdTheme);
	}
	err = nvs_get_u8(my_handle, FLASH_DIS_HOME_SCREEN, &Modbus.enabled_Display_HomeScreen);
	if(err == ESP_ERR_NVS_NOT_FOUND)
	{
		Modbus.enabled_Display_HomeScreen = 0; // Default Disable home screen display
		nvs_set_u8(my_handle, FLASH_DIS_HOME_SCREEN, Modbus.enabled_Display_HomeScreen);
	}
	err = nvs_get_u16(my_handle, FLASH_NETWORK_NUMBER, &Modbus.network_number);

	if((Modbus.network_number == 0) || (err == ESP_ERR_NVS_NOT_FOUND))
	{
		Modbus.network_number = 0xffff;
		nvs_set_u16(my_handle, FLASH_NETWORK_NUMBER, Modbus.network_number);
	}

	err = nvs_get_u16(my_handle, FLASH_MSTP_NETWORK, &Modbus.mstp_network);
	if((Modbus.mstp_network == 0) ||((Modbus.mstp_network == 0xffff)) || (err == ESP_ERR_NVS_NOT_FOUND))
	{
		Modbus.mstp_network = 1;
		nvs_set_u16(my_handle, FLASH_MSTP_NETWORK, Modbus.mstp_network);
	}

	err = nvs_get_u16(my_handle, FLASH_TCP_PORT, &Modbus.tcp_port);
	if((Modbus.tcp_port == 0) ||((Modbus.tcp_port == 0xffff)) || (err == ESP_ERR_NVS_NOT_FOUND))
	{
		Modbus.tcp_port = 502;
		nvs_set_u16(my_handle, FLASH_TCP_PORT, Modbus.tcp_port);
	}

	err = nvs_get_u8(my_handle, FLASH_TCP_TYPE, &Modbus.tcp_type);
	if(err == ESP_ERR_NVS_NOT_FOUND)
	{
		Modbus.tcp_type = 1;  //AUTO
		nvs_set_u8(my_handle, FLASH_TCP_TYPE, Modbus.tcp_type);
	}

	nvs_get_u8(my_handle, FLASH_JASON, &webview_json_flash);
	nvs_get_u8(my_handle, FLASH_EN_TIME_SYNC_PC, &Modbus.en_time_sync_with_pc);
	if(Modbus.en_time_sync_with_pc == 255)
	{
		/* Default: time server (same choice UI as other devices). User may switch to PC sync. */
		Modbus.en_time_sync_with_pc = 0;
		nvs_set_u8(my_handle, FLASH_EN_TIME_SYNC_PC, Modbus.en_time_sync_with_pc);
	}
	/* The Time screen reads the sync mode from the settings image, which nothing
	 * else seeds at boot (it is otherwise only written by the UI, or forced to 0
	 * by sntp_start_default on a WireGuard gateway). */
	Setting_Info.reg.en_time_sync_with_pc = Modbus.en_time_sync_with_pc;
	ESP_LOGI("FL", "boot: en_time_sync_with_pc=%u", (unsigned)Modbus.en_time_sync_with_pc);
	nvs_get_u8(my_handle, FLASH_EN_SNTP, &Modbus.en_sntp);
	if(err == ESP_ERR_NVS_NOT_FOUND || Modbus.en_sntp == 0 || Modbus.en_sntp > 5)
	{
		/* Default: timeserver1 (en_sntp >= 2 enables SNTP). */
		Modbus.en_sntp = 2;
		nvs_set_u8(my_handle, FLASH_EN_SNTP, Modbus.en_sntp);
	}

	err = nvs_get_u16(my_handle, FLASH_TIME_ZONE, (uint16 *)&timezone);
	if(err != ESP_OK)
	{
		/* No usable persisted value (missing, or written by an older build as a
		 * different NVS type): fall back to the +08:00 default that Timer_task
		 * used to hard-code, and store it with the type the reader expects. */
		timezone = 800;
		nvs_set_u16(my_handle, FLASH_TIME_ZONE, (uint16_t)timezone);
	}
	ESP_LOGI("FL", "boot: timezone=%d (read err=%s)", (int)timezone, esp_err_to_name(err));
	nvs_get_u8(my_handle, FLASH_DSL, &Daylight_Saving_Time);

	err = nvs_get_u8(my_handle, FLASH_MAX_VARS, &max_vars);
	if(err == ESP_ERR_NVS_NOT_FOUND || max_vars == 0)
	{
		max_vars = 128;
		nvs_set_u8(my_handle, FLASH_MAX_VARS, max_vars);
	}
	err = nvs_get_u8(my_handle, FLASH_MAX_OUTS, &max_outputs);
	if(err == ESP_ERR_NVS_NOT_FOUND || max_outputs == 0)
	{
		max_outputs = 64;
		nvs_set_u8(my_handle, FLASH_MAX_OUTS, max_outputs);
	}
	err = nvs_get_u8(my_handle, FLASH_MAX_INS, &max_inputs);
	if(err == ESP_ERR_NVS_NOT_FOUND || max_inputs == 0)
	{
		max_inputs = 64;
		nvs_set_u8(my_handle, FLASH_MAX_INS, max_inputs);
	}

	err = nvs_get_u8(my_handle, FLASH_EN_USERNAME, &Modbus.en_username);
	if(err == ESP_ERR_NVS_NOT_FOUND)
	{
		Modbus.en_username = MINI_NANO;
		nvs_set_u8(my_handle, FLASH_EN_USERNAME, Modbus.en_username);
	}

	err = nvs_get_u8(my_handle, FLASH_ENABLE_MQTT, &Modbus.enable_mqtt);
	if(err == ESP_ERR_NVS_NOT_FOUND)
	{
		Modbus.enable_mqtt = 0; // Default off
		nvs_set_u8(my_handle, FLASH_ENABLE_MQTT, Modbus.enable_mqtt);
	}

	err = nvs_get_u8(my_handle, FLASH_BOOTLOADER, &Modbus.IspVer);
	err = nvs_get_u8(my_handle, FLASH_COUNT_REBOOT, &count_reboot);
	Test[21]++;
	if(Modbus.mini_type == MINI_SMALL_ARM || Modbus.mini_type == MINI_BIG_ARM || Modbus.mini_type == PROJECT_CO2)
	{Test[22]++;
		if(count_reboot > 10)
		{ // reboot
			nvs_set_u8(my_handle, FLASH_COUNT_REBOOT, 0);
			start_fw_update();
		}
		else
		{	Test[23]++;
			Test[24] = count_reboot;
			nvs_set_u8(my_handle, FLASH_COUNT_REBOOT, ++count_reboot);
		}
	}
	else
	{
		if(Modbus.mini_type != PROJECT_MPPT){
			if(count_reboot >= 5)
			{ // reboot
				nvs_set_u8(my_handle, FLASH_COUNT_REBOOT, 0);
				start_fw_update();
			}
			else
			{
				nvs_set_u8(my_handle, FLASH_COUNT_REBOOT, ++count_reboot);
			}
		}
	}

	if(err == ESP_ERR_NVS_NOT_FOUND)
	{// old ISP, REV < 26
		//Modbus.mini_type = MINI_NANO;
		//nvs_set_u8(my_handle, FLASH_MINI_TYPE, Modbus.mini_type);

	}

	len = sizeof(multiple_struct) * MAX_MSV * STR_MSV_MULTIPLE_COUNT;
	err = nvs_get_blob(my_handle, FLASH_MSV, &msv_data, &len);


	len = sizeof(Str_Email_point);
	nvs_get_blob(my_handle, FLASH_EMAIL, &Email_Setting, &len);

	len = sizeof(STR_SSID);
	nvs_get_blob(my_handle, FLASH_SSID_INFO, &SSID_Info, &len);
	SSID_Info.IP_Wifi_Status = 0;

	len = 12;
	nvs_get_blob(my_handle, FLASH_NET_INFO, &Modbus.ip_addr[0], &len);

	// panel name
	len = 20;
	err = nvs_get_blob(my_handle, FLASH_PANEL_NAME, &panelname, &len);

	// SNTP
	len = 30;
	err = nvs_get_blob(my_handle, FLASH_SNTP, &sntp_server, &len);

	len = 4*32;
	err = nvs_get_blob(my_handle, FLASH_SPD_CNT, &high_spd_counter_tempbuf, &len);


	len = 7;
	err = nvs_get_blob(my_handle, FLASH_LCD_CONFIG, &lcddisplay, &len);

	if(err == ESP_ERR_NVS_NOT_FOUND)
	{
		memset(lcddisplay,0,sizeof(lcdconfig));
		if(Modbus.mini_type == MINI_TSTAT10 || Modbus.mini_type == MINI_TSTAT11)
		{
			lcddisplay[0] = 1;
			lcddisplay[2] = IN;
			lcddisplay[1] = 9;  // IN9 is internal termperature
		}
		if(Modbus.mini_type == PROJECT_AIRLAB)
		{
			lcddisplay[0] = 1;
			lcddisplay[2] = IN;
			lcddisplay[1] = 1;  // IN9 is internal termperature
		}
	}
	// read input calibrate
	err = nvs_get_u16(my_handle, FLASH_IN1_CAL, &input_cal[0]);
	if(err == ESP_ERR_NVS_NOT_FOUND)
	{
		if(Modbus.mini_type == MINI_TSTAT10 || Modbus.mini_type == MINI_TSTAT11)
			input_cal[0] = 3680;
		else
			input_cal[0] = 4095;
		nvs_set_u16(my_handle, FLASH_IN1_CAL, input_cal[0]);
	}
	err = nvs_get_u16(my_handle, FLASH_IN2_CAL, &input_cal[1]);
	if(err == ESP_ERR_NVS_NOT_FOUND)
	{
		if(Modbus.mini_type == MINI_TSTAT10 || Modbus.mini_type == MINI_TSTAT11)
			input_cal[1] = 3680;
		else
			input_cal[1] = 4095;
		nvs_set_u16(my_handle, FLASH_IN2_CAL, input_cal[1]);
	}
	err = nvs_get_u16(my_handle, FLASH_IN3_CAL, &input_cal[2]);
	if(err == ESP_ERR_NVS_NOT_FOUND)
	{
		if(Modbus.mini_type == MINI_TSTAT10 || Modbus.mini_type == MINI_TSTAT11)
			input_cal[2] = 3680;
		else
			input_cal[2] = 4095;
		nvs_set_u16(my_handle, FLASH_IN3_CAL, input_cal[2]);
	}
	err = nvs_get_u16(my_handle, FLASH_IN4_CAL, &input_cal[3]);
	if(err == ESP_ERR_NVS_NOT_FOUND)
	{
		if(Modbus.mini_type == MINI_TSTAT10 || Modbus.mini_type == MINI_TSTAT11)
			input_cal[3] = 3680;
		else
			input_cal[3] = 4095;
		nvs_set_u16(my_handle, FLASH_IN4_CAL, input_cal[3]);
	}
	err = nvs_get_u16(my_handle, FLASH_IN5_CAL, &input_cal[4]);
	if(err == ESP_ERR_NVS_NOT_FOUND)
	{
		if(Modbus.mini_type == MINI_TSTAT10 || Modbus.mini_type == MINI_TSTAT11)
			input_cal[4] = 3680;
		else
			input_cal[4] = 4095;
		nvs_set_u16(my_handle, FLASH_IN5_CAL, input_cal[4]);
	}

	err = nvs_get_u16(my_handle, FLASH_IN6_CAL, &input_cal[5]);
	if(err == ESP_ERR_NVS_NOT_FOUND)
	{
		if(Modbus.mini_type == MINI_TSTAT10 || Modbus.mini_type == MINI_TSTAT11)
			input_cal[5] = 3680;
		else
			input_cal[5] = 4095;
		nvs_set_u16(my_handle, FLASH_IN6_CAL, input_cal[5]);
	}
	err = nvs_get_u16(my_handle, FLASH_IN7_CAL, &input_cal[6]);
	if(err == ESP_ERR_NVS_NOT_FOUND)
	{
		if(Modbus.mini_type == MINI_TSTAT10 || Modbus.mini_type == MINI_TSTAT11)
			input_cal[6] = 3680;
		else
			input_cal[6] = 4095;
		nvs_set_u16(my_handle, FLASH_IN7_CAL, input_cal[6]);
	}
	err = nvs_get_u16(my_handle, FLASH_IN8_CAL, &input_cal[7]);
	if(err == ESP_ERR_NVS_NOT_FOUND)
	{
		if(Modbus.mini_type == MINI_TSTAT10 || Modbus.mini_type == MINI_TSTAT11)
			input_cal[7] = 3680;
		else
			input_cal[7] = 4095;
		nvs_set_u16(my_handle, FLASH_IN8_CAL, input_cal[7]);
	}
	err = nvs_get_u16(my_handle, FLASH_IN9_CAL, &input_cal[8]);
	if(err == ESP_ERR_NVS_NOT_FOUND)
	{
		if(Modbus.mini_type == MINI_TSTAT10 || Modbus.mini_type == MINI_TSTAT11)
			input_cal[8] = 3680;
		else
			input_cal[8] = 4095;
		nvs_set_u16(my_handle, FLASH_IN9_CAL, input_cal[8]);
	}
	err = nvs_get_u16(my_handle, FLASH_IN10_CAL, &input_cal[9]);
	if(err == ESP_ERR_NVS_NOT_FOUND)
	{
		if(Modbus.mini_type == MINI_TSTAT10 || Modbus.mini_type == MINI_TSTAT11)
			input_cal[9] = 3680;
		else
			input_cal[9] = 4095;
		nvs_set_u16(my_handle, FLASH_IN10_CAL, input_cal[9]);
	}

	err = nvs_get_u16(my_handle, FLASH_IN11_CAL, &input_cal[10]);
	if(err == ESP_ERR_NVS_NOT_FOUND)
	{
		if(Modbus.mini_type == MINI_TSTAT10 || Modbus.mini_type == MINI_TSTAT11)
			input_cal[10] = 3680;
		else
			input_cal[10] = 4095;
		nvs_set_u16(my_handle, FLASH_IN11_CAL, input_cal[10]);
	}
	err = nvs_get_u16(my_handle, FLASH_IN12_CAL, &input_cal[11]);
	if(err == ESP_ERR_NVS_NOT_FOUND)
	{
		if(Modbus.mini_type == MINI_TSTAT10 || Modbus.mini_type == MINI_TSTAT11)
			input_cal[11] = 3680;
		else
			input_cal[11] = 4095;
		nvs_set_u16(my_handle, FLASH_IN12_CAL, input_cal[11]);
	}
	err = nvs_get_u16(my_handle, FLASH_IN13_CAL, &input_cal[12]);
	if(err == ESP_ERR_NVS_NOT_FOUND)
	{
		if(Modbus.mini_type == MINI_TSTAT10 || Modbus.mini_type == MINI_TSTAT11)
			input_cal[12] = 3680;
		else
			input_cal[12] = 4095;
		nvs_set_u16(my_handle, FLASH_IN13_CAL, input_cal[12]);
	}
	err = nvs_get_u16(my_handle, FLASH_IN14_CAL, &input_cal[13]);
	if(err == ESP_ERR_NVS_NOT_FOUND)
	{
		if(Modbus.mini_type == MINI_TSTAT10 || Modbus.mini_type == MINI_TSTAT11)
			input_cal[13] = 3680;
		else
			input_cal[13] = 4095;
		nvs_set_u16(my_handle, FLASH_IN14_CAL, input_cal[13]);
	}
	err = nvs_get_u16(my_handle, FLASH_IN15_CAL, &input_cal[14]);
	if(err == ESP_ERR_NVS_NOT_FOUND)
	{
		if(Modbus.mini_type == MINI_TSTAT10 || Modbus.mini_type == MINI_TSTAT11)
			input_cal[14] = 3680;
		else
			input_cal[14] = 4095;
		nvs_set_u16(my_handle, FLASH_IN15_CAL, input_cal[14]);
	}
	err = nvs_get_u16(my_handle, FLASH_IN16_CAL, &input_cal[15]);
	if(err == ESP_ERR_NVS_NOT_FOUND)
	{
		if(Modbus.mini_type == MINI_TSTAT10 || Modbus.mini_type == MINI_TSTAT11)
			input_cal[15] = 3680;
		else
			input_cal[15] = 4095;
		nvs_set_u16(my_handle, FLASH_IN16_CAL, input_cal[15]);
	}


	err = nvs_get_u8(my_handle, FLASH_ICON_CONFIG, &Modbus.icon_config);
	if(err == ESP_ERR_NVS_NOT_FOUND)
	{
		Modbus.icon_config = 0;
		nvs_set_u8(my_handle, FLASH_ICON_CONFIG, Modbus.icon_config);
	}

	/*err = nvs_get_u8(my_handle, FLASH_LCD_EN_TIMEOVER, &lcd_time_over_en);
	if(err == ESP_ERR_NVS_NOT_FOUND)
	{
		lcd_time_over_en = 0;
		nvs_set_u8(my_handle, FLASH_LCD_EN_TIMEOVER, lcd_time_over_en);
	}*/

	err = nvs_get_u8(my_handle, FLASH_LCD_TIME_OFF_DELAY, &Modbus.LCD_time_off_delay);

	if(err == ESP_ERR_NVS_NOT_FOUND)
	{
		Modbus.LCD_time_off_delay = 255;
		//nvs_set_u8(my_handle, FLASH_LCD_TIME_OFF_DELAY, Modbus.LCD_time_off_delay);
	}

	if(Modbus.mini_type == MINI_TSTAT11)
	{
		err = nvs_get_u16(my_handle, FLASH_OCC_TRIGGER_TIMER, &occ_trigger.timer);
		if((err == ESP_ERR_NVS_NOT_FOUND) || (occ_trigger.timer == 0))
		{
			occ_trigger.timer = 300;
			nvs_set_u16(my_handle, FLASH_OCC_TRIGGER_TIMER, occ_trigger.timer);
		}
		err = nvs_get_u16(my_handle, FLASH_OCC_TRIGGER_VALUE, &occ_trigger.trigger);
		if(err == ESP_ERR_NVS_NOT_FOUND)
		{
			occ_trigger.trigger = 1;
			nvs_set_u16(my_handle, FLASH_OCC_TRIGGER_VALUE, occ_trigger.trigger);
		}
	}

	err = nvs_get_u16(my_handle, FLASH_CURRENT_TLG_PAGE, &current_page);
	if(err == ESP_ERR_NVS_NOT_FOUND)
	{
		current_page = 0;  //AUTO
		nvs_set_u16(my_handle, FLASH_CURRENT_TLG_PAGE, current_page);
	}


	err = nvs_get_u16(my_handle, FLASH_READ_POINT_TIMER, &READ_POINT_TIMER_FROM_EEP);
	if(err == ESP_ERR_NVS_NOT_FOUND)
	{
		READ_POINT_TIMER_FROM_EEP = 200;
		nvs_set_u16(my_handle, FLASH_READ_POINT_TIMER, READ_POINT_TIMER_FROM_EEP);
		READ_POINT_TIMER = READ_POINT_TIMER_FROM_EEP;
	}
#if LSW_ON_OFF
	if(Modbus.mini_type == PROJECT_LSW_SENSOR)
	{

		err = nvs_get_u16(my_handle, FLASH_LSW_ONTIME, &LSW_on_time);
		if(err == ESP_ERR_NVS_NOT_FOUND)
		{
			LSW_on_time = 60;  //AUTO
			nvs_set_u16(my_handle, FLASH_LSW_ONTIME, LSW_on_time);
		}
		if(LSW_on_time < 10)
			LSW_on_time = 10;

		err = nvs_get_u16(my_handle, FLASH_LSW_OFFTIME, &LSW_off_time);
		if(err == ESP_ERR_NVS_NOT_FOUND)
		{
			LSW_off_time = 1800;  //AUTO
			nvs_set_u16(my_handle, FLASH_LSW_OFFTIME, LSW_off_time);
		}
	}
#endif
	/* Persist the defaults this pass created (nvs_close alone drops them). */
	err = nvs_commit(my_handle);
	// Close
	nvs_close(my_handle);

	(void)load_mqtt_config_from_flash();
	(void)load_snmp_config_from_flash();

	Flash_Inital();

	return ESP_OK;
}


void Save_SPD_CNT(void)
{
	save_block(FLASH_BLOCK_SPD);
}


void save_LSW_ON_OFF_TIME(uint8_t index,uint16_t time)
{
	if(index == 0)
		save_uint16_to_flash(FLASH_LSW_ONTIME,time);
	else if(index == 1)
		save_uint16_to_flash(FLASH_LSW_OFFTIME,time);
}

void clear_currnet_page(void)
{
	current_page = 0;
	save_uint16_to_flash(FLASH_CURRENT_TLG_PAGE,current_page);
}

/*void clear_count_reboot(void)
{
	save_uint8_to_flash(FLASH_COUNT_REBOOT,0);
}*/

/* ==================== WireGuard Flash Functions ==================== */

/**
 * @brief Save WireGuard configuration to flash (NVS)
 * Saves all WireGuard configuration with support for both string keys (blobs)
 * and individual byte/word values
 */
esp_err_t save_wireguard_config_to_flash(void)
{
	nvs_handle_t my_handle;
	esp_err_t err;

	err = nvs_open(STORAGE_NAMESPACE, NVS_READWRITE, &my_handle);
	if (err != ESP_OK) {
		wireguard_app_request_reload();
		return err;
	}

	// Save enable flag
	err = nvs_set_u8(my_handle, FLASH_WIREGUARD_ENABLE, wireguard_point.reg.wireguard_enable);
	if (err != ESP_OK) goto done;

	// Save private key (64 bytes)
	err = nvs_set_blob(my_handle, FLASH_WIREGUARD_PRIVATE_KEY,
		wireguard_point.reg.wireguard_private_key, sizeof(wireguard_point.reg.wireguard_private_key));
	if (err != ESP_OK) goto done;

	// Save peer public key (64 bytes)
	err = nvs_set_blob(my_handle, FLASH_WIREGUARD_PEER_PUBLIC_KEY,
		wireguard_point.reg.wireguard_peer_public_key, sizeof(wireguard_point.reg.wireguard_peer_public_key));
	if (err != ESP_OK) goto done;

	// Save preshared key (64 bytes)
	err = nvs_set_blob(my_handle, FLASH_WIREGUARD_PRESHARED_KEY,
		wireguard_point.reg.wireguard_preshared_key, sizeof(wireguard_point.reg.wireguard_preshared_key));
	if (err != ESP_OK) goto done;

	// Save local IP (4 bytes)
	err = nvs_set_blob(my_handle, FLASH_WIREGUARD_LOCAL_IP,
		wireguard_point.reg.wireguard_local_ip, sizeof(wireguard_point.reg.wireguard_local_ip));
	if (err != ESP_OK) goto done;

	// Save port (both local and peer use same port)
	err = nvs_set_u16(my_handle, FLASH_WIREGUARD_PORT, wireguard_point.reg.wireguard_port);
	if (err != ESP_OK) goto done;

	// Save peer IP (4 bytes)
	err = nvs_set_blob(my_handle, FLASH_WIREGUARD_PEER_IP,
		wireguard_point.reg.wireguard_peer_ip, sizeof(wireguard_point.reg.wireguard_peer_ip));
	if (err != ESP_OK) goto done;

	err = nvs_commit(my_handle);

done:
	nvs_close(my_handle);
	wireguard_app_request_reload();
	return err;
}

/**
 * @brief Load WireGuard configuration from flash (NVS)
 * Loads WireGuard configuration, using defaults if not found
 */
esp_err_t load_wireguard_config_from_flash(void)
{
	nvs_handle_t my_handle;
	esp_err_t err;
	size_t len;

	err = nvs_open(STORAGE_NAMESPACE, NVS_READWRITE, &my_handle);
	if (err != ESP_OK) return err;

	// Load enable flag
	err = nvs_get_u8(my_handle, FLASH_WIREGUARD_ENABLE, &wireguard_point.reg.wireguard_enable);
	if (err == ESP_ERR_NVS_NOT_FOUND) {
		wireguard_point.reg.wireguard_enable = 0;  // Disabled by default
		nvs_set_u8(my_handle, FLASH_WIREGUARD_ENABLE, wireguard_point.reg.wireguard_enable);
	}

	// Load private key
	len = sizeof(wireguard_point.reg.wireguard_private_key);
	err = nvs_get_blob(my_handle, FLASH_WIREGUARD_PRIVATE_KEY,
		wireguard_point.reg.wireguard_private_key, &len);
	if (err == ESP_ERR_NVS_NOT_FOUND) {
		memset(wireguard_point.reg.wireguard_private_key, 0, sizeof(wireguard_point.reg.wireguard_private_key));
	}

	// Load peer public key
	len = sizeof(wireguard_point.reg.wireguard_peer_public_key);
	err = nvs_get_blob(my_handle, FLASH_WIREGUARD_PEER_PUBLIC_KEY,
		wireguard_point.reg.wireguard_peer_public_key, &len);
	if (err == ESP_ERR_NVS_NOT_FOUND) {
		memset(wireguard_point.reg.wireguard_peer_public_key, 0, sizeof(wireguard_point.reg.wireguard_peer_public_key));
	}

	// Load preshared key
	len = sizeof(wireguard_point.reg.wireguard_preshared_key);
	err = nvs_get_blob(my_handle, FLASH_WIREGUARD_PRESHARED_KEY,
		wireguard_point.reg.wireguard_preshared_key, &len);
	if (err == ESP_ERR_NVS_NOT_FOUND) {
		memset(wireguard_point.reg.wireguard_preshared_key, 0, sizeof(wireguard_point.reg.wireguard_preshared_key));
	}

	// Load local IP
	len = sizeof(wireguard_point.reg.wireguard_local_ip);
	err = nvs_get_blob(my_handle, FLASH_WIREGUARD_LOCAL_IP,
		wireguard_point.reg.wireguard_local_ip, &len);
	if (err == ESP_ERR_NVS_NOT_FOUND) {
		memset(wireguard_point.reg.wireguard_local_ip, 0, sizeof(wireguard_point.reg.wireguard_local_ip));
	}

	// Load port
	err = nvs_get_u16(my_handle, FLASH_WIREGUARD_PORT, &wireguard_point.reg.wireguard_port);
	if (err == ESP_ERR_NVS_NOT_FOUND) {
		wireguard_point.reg.wireguard_port = 51821;  // Default WireGuard port
		nvs_set_u16(my_handle, FLASH_WIREGUARD_PORT, wireguard_point.reg.wireguard_port);
	}

	// Load peer IP
	len = sizeof(wireguard_point.reg.wireguard_peer_ip);
	err = nvs_get_blob(my_handle, FLASH_WIREGUARD_PEER_IP,
		wireguard_point.reg.wireguard_peer_ip, &len);
	if (err == ESP_ERR_NVS_NOT_FOUND) {
		memset(wireguard_point.reg.wireguard_peer_ip, 0, sizeof(wireguard_point.reg.wireguard_peer_ip));
	}

	nvs_close(my_handle);
	return ESP_OK;
}

static void mqtt_config_set_defaults(void)
{
	memset(&mqtt_point, 0, sizeof(mqtt_point));
	mqtt_point.reg.enable = 0;
	mqtt_point.reg.port = 1883;
	strncpy(mqtt_point.reg.broker, "broker.hivemq.com", sizeof(mqtt_point.reg.broker) - 1);
	strncpy(mqtt_point.reg.client_id, "temco_hub", sizeof(mqtt_point.reg.client_id) - 1);
	strncpy(mqtt_point.reg.pub_topic, "temco/test/hub/pub", sizeof(mqtt_point.reg.pub_topic) - 1);
	strncpy(mqtt_point.reg.sub_topic, "temco/test/hub/sub", sizeof(mqtt_point.reg.sub_topic) - 1);
}

static void snmp_config_set_defaults(void)
{
	memset(&snmp_point, 0, sizeof(snmp_point));
	snmp_point.reg.enable = 0;
	snmp_point.reg.port = 161;
	snmp_point.reg.trap_dest_port = 162;
	strncpy(snmp_point.reg.ro_community, "public", sizeof(snmp_point.reg.ro_community) - 1);
	strncpy(snmp_point.reg.rw_community, "private", sizeof(snmp_point.reg.rw_community) - 1);
	strncpy(snmp_point.reg.sys_name, "Temco Hub", sizeof(snmp_point.reg.sys_name) - 1);
	strncpy(snmp_point.reg.sys_location, "Temco Controls", sizeof(snmp_point.reg.sys_location) - 1);
	strncpy(snmp_point.reg.sys_contact, "support@temcocontrols.com", sizeof(snmp_point.reg.sys_contact) - 1);
}

esp_err_t save_mqtt_config_to_flash(void)
{
	nvs_handle_t my_handle;
	esp_err_t err;

	err = nvs_open(STORAGE_NAMESPACE, NVS_READWRITE, &my_handle);
	if (err != ESP_OK) {
		return err;
	}
	Modbus.enable_mqtt = mqtt_point.reg.enable ? 1 : 0;
	err = nvs_set_u8(my_handle, FLASH_ENABLE_MQTT, Modbus.enable_mqtt);
	if (err == ESP_OK) {
		err = nvs_set_blob(my_handle, FLASH_MQTT_BLOB, mqtt_point.all, sizeof(mqtt_point.all));
	}
	if (err == ESP_OK) {
		err = nvs_commit(my_handle);
	}
	nvs_close(my_handle);
	return err;
}

esp_err_t load_mqtt_config_from_flash(void)
{
	nvs_handle_t my_handle;
	esp_err_t err;
	size_t len = sizeof(mqtt_point.all);

	mqtt_config_set_defaults();

	err = nvs_open(STORAGE_NAMESPACE, NVS_READWRITE, &my_handle);
	if (err != ESP_OK) {
		return err;
	}
	err = nvs_get_blob(my_handle, FLASH_MQTT_BLOB, mqtt_point.all, &len);
	if (err == ESP_ERR_NVS_NOT_FOUND) {
		mqtt_config_set_defaults();
		nvs_get_u8(my_handle, FLASH_ENABLE_MQTT, &Modbus.enable_mqtt);
		mqtt_point.reg.enable = Modbus.enable_mqtt ? 1 : 0;
		nvs_set_blob(my_handle, FLASH_MQTT_BLOB, mqtt_point.all, sizeof(mqtt_point.all));
		nvs_commit(my_handle);
	} else if (err == ESP_OK) {
		Modbus.enable_mqtt = mqtt_point.reg.enable ? 1 : 0;
		if (mqtt_point.reg.port == 0) {
			mqtt_point.reg.port = 1883;
		}
		if (mqtt_point.reg.broker[0] == '\0') {
			strncpy(mqtt_point.reg.broker, "broker.hivemq.com", sizeof(mqtt_point.reg.broker) - 1);
		}
		if (mqtt_point.reg.pub_topic[0] == '\0') {
			strncpy(mqtt_point.reg.pub_topic, "temco/test/hub/pub", sizeof(mqtt_point.reg.pub_topic) - 1);
		}
		if (mqtt_point.reg.sub_topic[0] == '\0') {
			strncpy(mqtt_point.reg.sub_topic, "temco/test/hub/sub", sizeof(mqtt_point.reg.sub_topic) - 1);
		}
	}
	nvs_close(my_handle);
	return ESP_OK;
}

esp_err_t save_snmp_config_to_flash(void)
{
	nvs_handle_t my_handle;
	esp_err_t err;

	err = nvs_open(STORAGE_NAMESPACE, NVS_READWRITE, &my_handle);
	if (err != ESP_OK) {
		return err;
	}
	err = nvs_set_blob(my_handle, FLASH_SNMP_BLOB, snmp_point.all, sizeof(snmp_point.all));
	if (err == ESP_OK) {
		err = nvs_commit(my_handle);
	}
	nvs_close(my_handle);
	return err;
}

esp_err_t load_snmp_config_from_flash(void)
{
	nvs_handle_t my_handle;
	esp_err_t err;
	size_t len = sizeof(snmp_point.all);

	snmp_config_set_defaults();

	err = nvs_open(STORAGE_NAMESPACE, NVS_READWRITE, &my_handle);
	if (err != ESP_OK) {
		return err;
	}
	err = nvs_get_blob(my_handle, FLASH_SNMP_BLOB, snmp_point.all, &len);
	if (err == ESP_ERR_NVS_NOT_FOUND) {
		snmp_config_set_defaults();
		nvs_set_blob(my_handle, FLASH_SNMP_BLOB, snmp_point.all, sizeof(snmp_point.all));
		nvs_commit(my_handle);
	} else if (err == ESP_OK) {
		if (snmp_point.reg.port == 0) {
			snmp_point.reg.port = 161;
		}
		if (snmp_point.reg.trap_dest_port == 0) {
			snmp_point.reg.trap_dest_port = 162;
		}
		if (snmp_point.reg.ro_community[0] == '\0') {
			strncpy(snmp_point.reg.ro_community, "public", sizeof(snmp_point.reg.ro_community) - 1);
		}
		if (snmp_point.reg.rw_community[0] == '\0') {
			strncpy(snmp_point.reg.rw_community, "private", sizeof(snmp_point.reg.rw_community) - 1);
		}
	}
	snmp_point.reg.running = 0;
	nvs_close(my_handle);
	return ESP_OK;
}


typedef struct
{
	U16_T addr;
	U16_T len;
	U8_T valid;
}STR_Flash_POS;

STR_Flash_POS  Flash_Position[24];

void Flash_Inital(void)
{
	uint8_t loop;
	uint16_t baseAddr = 0;
	uint16_t  len = 0;
//	ChangeFlash = 0;
	count_write_Flash = 0;
	if (trendlog_lock == NULL)
	{
		trendlog_lock = xSemaphoreCreateMutex();
	}
	for(loop = 0;loop < MAX_POINT_TYPE;loop++)
	{
		Flash_Position[loop].valid = 1;
		switch(loop)
		{
		case OUT:
			baseAddr = 0;
#if NEW_IO
			if(max_outputs <= MAX_OUTS)
				len = sizeof(Str_out_point) * MAX_OUTS;
			else
				len = sizeof(Str_out_point) * max_outputs;
#else
			len = sizeof(Str_out_point) * MAX_OUTS;
#endif
			break;
		case IN:
			baseAddr += len;
#if NEW_IO
			if(max_inputs <= MAX_INS)
				len = sizeof(Str_in_point) * MAX_INS;
			else
				len = sizeof(Str_in_point) * max_inputs;
#else
			len = sizeof(Str_in_point) * MAX_INS;
#endif
			break;
		case VAR:
			baseAddr += len;
#if NEW_IO
			if(max_vars <= MAX_VARS)
				len = sizeof(Str_variable_point) * MAX_VARS;
			else
				len = sizeof(Str_variable_point) * max_vars;
#else
			len = sizeof(Str_variable_point) * MAX_VARS;
#endif
			break;
		case CON:
			baseAddr += len;
			len = sizeof(Str_controller_point) * MAX_CONS;
			break;
		case WRT:
			baseAddr += len;
			len = sizeof(Str_weekly_routine_point) * MAX_WR;
			break;
		case AR:
			baseAddr += len;
			len = sizeof(Str_annual_routine_point) * MAX_AR;
			break;
		case PRG:
			baseAddr += len;
			len = sizeof(Str_program_point) * MAX_PRGS;
			break;
	/*	case TBL:
			baseAddr += len;
			len = sizeof(Tbl_point) * MAX_TBLS * 16;
			break;
		case TZ:
			baseAddr += len;
			len = sizeof(Str_totalizer_point) * MAX_TOTALIZERS;
			break;*/
		case AMON:
			baseAddr += len;
			len = sizeof(Str_monitor_point) * MAX_MONITORS;
			break;
		case GRP:
			baseAddr += len;
			len = sizeof(Control_group_point) * MAX_GRPS;
			break;
	/*	case ARRAY:
			baseAddr += len;
			len = sizeof(Str_array_point) * MAX_ARRAYS;
			break;	*/
		case ALARMM:
			baseAddr += len;
			len = sizeof(Alarm_point) * MAX_ALARMS;
			break;
		/*case ALARM_SET:
			baseAddr += len;
			len = sizeof(Alarm_set_point) * MAX_ALARMS_SET;
			break;*/
		case PRG_CODE:
			baseAddr += len;
			len = MAX_PRGS * MAX_CODE * CODE_ELEMENT;
			break;
		case UNIT:
			baseAddr += len;
			len = sizeof(Units_element) * MAX_DIG_UNIT;
			break;
		case USER_NAME:
			baseAddr += len;
			len = sizeof(Password_point) * MAX_PASSW;
			break;
		case WR_TIME:
			baseAddr += len;
			len = sizeof(Wr_one_day) * MAX_WR * MAX_SCHEDULES_PER_WEEK;
			break;
		case AR_DATA:
			baseAddr += len;
			len = sizeof(S8_T) * MAX_AR * AR_DATES_SIZE;
			break;
		case GRP_POINT:
			baseAddr += len;
			len = sizeof(Str_grp_element) * 240;
			break;
		case TBL:
			baseAddr += len;
			len = sizeof(Str_table_point) * MAX_TBLS ;
			break;
		case SUB_DB:
			baseAddr += len;
			len = sizeof(SCAN_DB) * SUB_NO;
			break;
		/*case ID_ROUTION:
			baseAddr += len;
			len = STORE_ID_LEN * 254;
			break;*/
		default:
			//len = 0;
			Flash_Position[loop].valid = 0;
			break;
		}

		//if(len % 2048 != 0)
			//	len = (len / 2048 + 1) * 2048;

		Flash_Position[loop].addr = baseAddr;
		Flash_Position[loop].len = len;
		//write_page_en[loop] = 0;
	}
	for(loop = 0;loop < MAX_PRGS;loop++)
		programs[loop].real_byte = 0;
}

esp_err_t save_wifi_info(void)
{
	nvs_handle_t my_handle;
	esp_err_t err;

	debug_info("save_wifi_info\n");
	// Open
	err = nvs_open(STORAGE_NAMESPACE, NVS_READWRITE, &my_handle);
	if (err != ESP_OK) return err;


	err = nvs_set_blob(my_handle, FLASH_SSID_INFO, (const void*)(&SSID_Info), sizeof(STR_SSID));
	if (err != ESP_OK) return err;
	debug_info("nvs_set_blob\n");


	// Commit
	err = nvs_commit(my_handle);
	if (err != ESP_OK) return err;
	debug_info("nvs_commit\n");

	// Close
	nvs_close(my_handle);
	return ESP_OK;
}


void Set_Object_Name(char * name)
{
	// store it to flash memory
	memcpy(panelname,name,strlen(name));
	save_block(FLASH_BLOCK2_PN);
}


void Save_SNTP_sever(void)
{
	// store it to flash memory
	//memcpy(sntp_server,sntp,strlen(sntp));
	save_block(FLASH_BLOCK_SNTP);
}

esp_err_t Save_Ethernet_Info(void)
{
	esp_err_t err = 0;
	err = save_block(FLASH_BLOCK3_NET);
	return err;
}

esp_err_t Save_Lcd_config(void)
{
	esp_err_t err = 0;
	err = save_block(FLASH_BLOCK_LCD_CONFIG);
	return err;
}

void Save_Email_Setting(void)
{
	save_block(FLASH_BLOCK_EMAIL);
}

void Save_MSV(void)
{
	save_block(FLASH_BLOCK_MSV);
}

extern uint8_t flag_change_uart0;
extern uint8_t count_change_uart0;
void save_TemcoAV_AIRALB(uint16_t index, uint16_t value)
{
	if(index == 0)
	{
		Modbus.address = value;
		Station_NUM = Modbus.address;
		Setting_Info.reg.MSTP_ID = Station_NUM;
		dlmstp_init(NULL);
		save_uint8_to_flash( FLASH_MODBUS_ID, Modbus.address);
	}
	if(index == 1)
	{
		Modbus.baudrate[0] = value;
		save_uint8_to_flash( FLASH_BAUD_RATE, Modbus.baudrate[0]);
		flag_change_uart0 = 1;
		count_change_uart0 = 0;
	}
	if(index == 2)
	{
		Modbus.com_config[0] = value;
		save_uint8_to_flash( FLASH_UART_CONFIG, Modbus.com_config[0]);
		flag_change_uart0 = 1;
		count_change_uart0 = 0;
		Count_com_config();
	}
}

uint16_t get_TemcoAVS_airlab(uint8_t index)
{
	if(index == 0)
	{
		return Modbus.address;
	}
	if(index == 1)
	{
		return Modbus.baudrate[0];
	}
	if(index == 2)
	{
		return Modbus.com_config[0];
	}
	return 0;
}


void Store_Instance_To_Eeprom(uint32_t Instance)
{
	save_uint8_to_flash(FLASH_INSTANCE1,Instance);
	save_uint8_to_flash(FLASH_INSTANCE2,(U8_T)(Instance >> 8));
	save_uint8_to_flash(FLASH_INSTANCE3,(U8_T)(Instance >> 16));
	save_uint8_to_flash(FLASH_INSTANCE4,(U8_T)(Instance >> 24));

}

esp_err_t save_block(uint8_t key)
{
	nvs_handle_t my_handle;
	esp_err_t err;
	// Open
	err = nvs_open(STORAGE_NAMESPACE, NVS_READWRITE, &my_handle);
	if (err != ESP_OK) return err;
	switch(key)
	{
	case FLASH_BLOCK1_SSID:
		err = nvs_set_blob(my_handle, FLASH_SSID_INFO, (const void*)(&SSID_Info), sizeof(STR_SSID));
		if (err != ESP_OK) return err;
		break;
	case FLASH_BLOCK2_PN:
		err = nvs_set_blob(my_handle, FLASH_PANEL_NAME, (const void*)(&panelname[0]), 20);
		if (err != ESP_OK) return err;
		break;
	case FLASH_BLOCK3_NET:
		err = nvs_set_blob(my_handle, FLASH_NET_INFO, (const void*)(&Modbus.ip_addr[0]), 12);
		if (err != ESP_OK) return err;
		break;
	case FLASH_BLOCK_LCD_CONFIG:
		err = nvs_set_blob(my_handle, FLASH_LCD_CONFIG, (const void*)(&lcddisplay[0]), 7);
		if (err != ESP_OK) return err;
		break;
	case FLASH_BLOCK_EMAIL:
		err = nvs_set_blob(my_handle, FLASH_EMAIL, (const void*)(&Email_Setting), sizeof(Str_Email_point));
		if (err != ESP_OK) return err;
		break;
	case FLASH_BLOCK_SNTP:
		err = nvs_set_blob(my_handle, FLASH_SNTP, (const void*)(&sntp_server), sizeof(sntp_server));
		if (err != ESP_OK) return err;
		break;
	case FLASH_BLOCK_SPD:
		err = nvs_set_blob(my_handle, FLASH_SPD_CNT, (const void*)(&high_spd_counter_tempbuf), 4*32/*sizeof(high_spd_counter_tempbuf)*/);
		if (err != ESP_OK) return err;
		break;
	case FLASH_BLOCK_MSV:
		Test[10]++;
		err = nvs_set_blob(my_handle, FLASH_MSV, (const void*)(&msv_data), sizeof(multiple_struct) * MAX_MSV * STR_MSV_MULTIPLE_COUNT);
		if (err != ESP_OK) return err;
		break;
	default:
		break;
	}
	// Commit
	err = nvs_commit(my_handle);
	if (err != ESP_OK) return err;
	debug_info("nvs_commit\n");

	// Close
	nvs_close(my_handle);
	return ESP_OK;
}

typedef struct
{
	U8_T table;
	U16_T index;
	U8_T flag;
	U32_T len;
	//U8_T dat[500];
}STR_flag_flash;


esp_err_t save_point_info(uint8_t point_type)
{
	STR_flag_flash ptr_flash;
	uint8_t err=0xff;
	uint16_t loop;
	//  step 1: Ѱ���û�flash id
//	return ESP_OK;
	const esp_partition_t *partition = esp_partition_find_first(ESP_PARTITION_TYPE_DATA,ESP_PARTITION_SUBTYPE_ANY, "storage");

	assert(partition != NULL);

	err = esp_partition_erase_range(partition, POINT_INFO_ADDR, POINT_INFO_LEN/*partition->size*/);
	if(err!=0)
	{
		return err;//ESP_LOGI(TAG, "user  flash erase range ----%d",err);
	}


	//debug_info(" erase ok");
	for(loop = 0;loop < MAX_POINT_TYPE;loop++)
	{
		//if(loop == point_type)
		{
			uint8_t *tempbuf = NULL;
			ptr_flash.table = loop;
			ptr_flash.len = Flash_Position[loop].len;

#if NEW_IO
			if(loop == OUT)
			{
				if(new_outputs != NULL)
				{
					tempbuf = new_outputs;
					Flash_Position[loop].len = max_outputs *sizeof(Str_out_point);
				}
			}
			else if(loop == IN)
			{
				if(new_inputs != NULL)
				{
					tempbuf = new_inputs;
					Flash_Position[loop].len = max_inputs *sizeof(Str_in_point);
				}
			}
			else if(loop == VAR)
			{
				if(new_vars != NULL)
				{
					tempbuf = new_vars;
					Flash_Position[loop].len = max_vars *sizeof(Str_variable_point);
				}
			}
			else
				tempbuf = (uint8_t*)malloc(ptr_flash.len);
#else
			tempbuf = (uint8_t*)malloc(ptr_flash.len);
#endif
			switch(loop)
			{
#if !NEW_IO
			case OUT:
				memcpy(tempbuf,&outputs,sizeof(Str_out_point) * MAX_OUTS);
				break;
			case IN:
				memcpy(tempbuf,&inputs,sizeof(Str_in_point) * MAX_INS);
				break;
			case VAR:
				memcpy(tempbuf,&vars,sizeof(Str_variable_point) * MAX_VARS);
				break;
#endif
			case CON:
				memcpy(tempbuf,&controllers,sizeof(Str_controller_point) * MAX_CONS);
				break;

			case WRT:
				memcpy(tempbuf,&weekly_routines,sizeof(Str_weekly_routine_point) * MAX_WR);
				break;
			case AR:
				memcpy(tempbuf,&annual_routines,sizeof(Str_annual_routine_point) * MAX_AR);
				break;
			case PRG:
				memcpy(tempbuf,&programs,sizeof(Str_program_point) * MAX_PRGS);
				break;
	#if 1
			case TBL:
				memcpy(tempbuf,&custom_tab,sizeof(Str_table_point) * MAX_TBLS);
				break;
		/*	case TZ:
				memcpy(&tempbuf,&totalizers,sizeof(Str_totalizer_point) * MAX_TOTALIZERS);
				break;	*/
			case AMON:
				memcpy(tempbuf,&monitors,sizeof(Str_monitor_point) * MAX_MONITORS);
				break;
		case GRP:
				memcpy(tempbuf,&control_groups,sizeof(Control_group_point) * MAX_GRPS);
				break;
	/*			case ARRAY:
				memcpy(&tempbuf,&arrays,sizeof(Str_array_point) * MAX_ARRAYS);
				break;
			case ALARMM:
	//				memcpy(&tempbuf,&alarms,sizeof(Alarm_point) * MAX_ALARMS);
				break;
				case ALARM_SET:
				memcpy(tempbuf,&alarms_set,sizeof(Alarm_set_point) * MAX_ALARMS_SET);
				break;*/
			case PRG_CODE: //prg_code[MAX_PRGS][MAX_CODE * CODE_ELEMENT];
				memcpy(tempbuf,&prg_code,MAX_CODE * CODE_ELEMENT * MAX_PRGS);
				break;
			case UNIT:
				memcpy(tempbuf,&digi_units,sizeof(Units_element) * MAX_DIG_UNIT);
				break;
			case USER_NAME:
				memcpy(tempbuf,&passwords,sizeof(Password_point) * MAX_PASSW);
				break;
			case WR_TIME:
				memcpy(tempbuf,&wr_times,sizeof(Wr_one_day) * 9 * MAX_WR);
				break;
			case AR_DATA:
				memcpy(tempbuf,&ar_dates,46 * sizeof(S8_T) * MAX_AR);
				break;

			case GRP_POINT:
				memcpy(tempbuf,&group_data_new,sizeof(Str_grp_element_new));
				break;
	/*		case ID_ROUTION:
				for(i = 0;i < 254;i++)
				memcpy(&tempbuf[i * STORE_ID_LEN],&ID_Config[i], STORE_ID_LEN);		// store 15 bytes
				break;*/
			case SUB_DB:
				memcpy(tempbuf,&scan_db,sizeof(SCAN_DB) * SUB_NO);
				break;
	#endif
			default:
				break;

			}

		// step 3�������Ҫ������û�����
			if(Flash_Position[loop].valid == 1)
			{
				err = esp_partition_write(partition, Flash_Position[loop].addr,tempbuf,Flash_Position[loop].len);
				//debug_info("write ...");

			}
#if NEW_IO
		if((loop != OUT) && (loop != IN) && (loop != VAR))
			free(tempbuf);
#else
		free(tempbuf);
#endif

		}
	   //debug_info("user  flash write success");
	}
	return ESP_OK;
}

void Initial_points(uint8_t point_type)
{
	Str_points_ptr ptr;
	uint8_t i;
	if(point_type == OUT)
	{
		if(Modbus.mini_type == PROJECT_FAN_MODULE)
		{
			ptr = put_io_buf(OUT,0);
			memcpy(ptr.pout->description,"FAN AO",strlen("FAN AO"));
			if(ptr.pout->range == 0)
			{
				ptr.pout->switch_status = 1;
				ptr.pout->auto_manual = 1;
				ptr.pout->digital_analog = 1;
				ptr.pout->range = 4;
				memcpy(ptr.pout->description,"FAN PWM 1",strlen("FAN PWM 1"));
				memcpy(ptr.pout->label,"FANOUT1",strlen("FANOUT1"));
			}
			ptr = put_io_buf(OUT,1);
			memcpy(ptr.pout->description,"FAN PWM",strlen("FAN PWM"));
			if(ptr.pout->range == 0)
			{
				ptr.pout->switch_status = 1;
				ptr.pout->auto_manual = 1;
				ptr.pout->digital_analog = 1;
				ptr.pout->range = 4;
				memcpy(ptr.pout->description,"FAN PWM 2",strlen("FAN PWM 2"));
				memcpy(ptr.pout->label,"FANOUT2",strlen("FANOUT2"));
			}
		}
		if(Modbus.mini_type == PROJECT_TRANSDUCER)
		{
			ptr = put_io_buf(OUT,1);
			memcpy(ptr.pout->description,"TEMP OUTPUT",strlen("TEMP OUTPUT"));
			if(ptr.pout->range == 0)
			{
				ptr.pout->switch_status = 1;
				ptr.pout->auto_manual = 1;
				ptr.pout->digital_analog = 1;
				ptr.pout->range = 4;
				memcpy(ptr.pout->description,"TEMP OUTPUT",strlen("TEMP OUTPUT"));
				memcpy(ptr.pout->label,"TEMPOUT",strlen("TEMPOUT"));
			}

			ptr = put_io_buf(OUT,1);
			memcpy(ptr.pout->description,"HUMI OUTPUT",strlen("HUMI OUTPUT"));
			if(ptr.pout->range == 0)
			{
				ptr.pout->switch_status = 1;
				ptr.pout->auto_manual = 1;
				ptr.pout->digital_analog = 1;
				ptr.pout->range = 4;
				memcpy(ptr.pout->description,"HUMI OUTPUT",strlen("HUMI OUTPUT"));
				memcpy(ptr.pout->label,"HUMIOUT",strlen("HUMIOUT"));
			}

			ptr = put_io_buf(OUT,2);
			memcpy(ptr.pout->description,"CO2",strlen("CO2"));
			if(ptr.pout->range == 0)
			{
				ptr.pout->switch_status = 1;
				ptr.pout->auto_manual = 1;
				ptr.pout->digital_analog = 1;
				ptr.pout->range = 4;
				memcpy(ptr.pout->description,"CO2 OUTPUT",strlen("CO2 OUTPUT"));
				memcpy(ptr.pout->label,"CO2OUT",strlen("CO2OUT"));
			}
		}
	}
	else if(point_type == IN)
	{
		if(Modbus.mini_type == PROJECT_MPPT)
		{
			ptr = put_io_buf(IN,0);
			memcpy(ptr.pin->description,"INPUT VOLTAGE",strlen("INPUT VOLTAGE"));
			memcpy(ptr.pin->label,"INVOLT",strlen("INVOLT"));
			if(ptr.pin->range == 0)
			{
				ptr.pin->digital_analog = 1;
				ptr.pin->range = 30;
				memcpy(ptr.pin->description,"INPUT VOLTAGE",strlen("INPUT VOLTAGE"));
			}

			ptr = put_io_buf(IN,1);
			memcpy(ptr.pin->description,"INPUT CURRENT",strlen("INPUT CURRENT"));
			memcpy(ptr.pin->label,"INCURNT",strlen("INCURNT"));
			if(ptr.pin->range == 0)
			{
				ptr.pin->digital_analog = 1;
				ptr.pin->range = 12;
				memcpy(ptr.pin->description,"INPUT CURRENT",strlen("INPUT CURRENT"));
			}

			ptr = put_io_buf(IN,2);
			memcpy(ptr.pin->description,"INPUT POWER",strlen("INPUT POWER"));
			memcpy(ptr.pin->label,"INPWR",strlen("INPWR"));
			if(ptr.pin->range == 0)
			{
				ptr.pin->digital_analog = 1;
				ptr.pin->range = 31;
				memcpy(ptr.pin->description,"INPUT POWER",strlen("INPUT POWER"));
			}

			ptr = put_io_buf(IN,3);
			memcpy(ptr.pin->description,"INPUT ENERGY",strlen("INPUT ENERGY"));
			memcpy(ptr.pin->label,"INENGY",strlen("INENGY"));
			if(ptr.pin->range == 0)
			{
				ptr.pin->digital_analog = 1;
				ptr.pin->range = 32;
				memcpy(ptr.pin->description,"INPUT ENERGY",strlen("INPUT ENERGY"));
			}
			ptr = put_io_buf(IN,4);
			memcpy(ptr.pin->description,"OUTPUT VOLTAGE",strlen("OUTPUT VOLTAGE"));
			memcpy(ptr.pin->label,"OUTVOLT",strlen("OUTVOLT"));
			if(ptr.pin->range == 0)
			{
			    ptr.pin->digital_analog = 1;
			    ptr.pin->range = 30;
			    memcpy(ptr.pin->description,"OUTPUT VOLTAGE",strlen("OUTPUT VOLTAGE"));
			}

			ptr = put_io_buf(IN,5);
			memcpy(ptr.pin->description,"OUTPUT CURRENT",strlen("OUTPUT CURRENT"));
			memcpy(ptr.pin->label,"OUTCURNT",strlen("OUTCURNT"));
			if(ptr.pin->range == 0)
			{
			    ptr.pin->digital_analog = 1;
			    ptr.pin->range = 12;
			    memcpy(ptr.pin->description,"OUTPUT CURRENT",strlen("OUTPUT CURRENT"));
			}

			ptr = put_io_buf(IN,6);
			memcpy(ptr.pin->description,"OUTPUT POWER",strlen("OUTPUT POWER"));
			memcpy(ptr.pin->label,"OUTPWR",strlen("OUTPWR"));
			if(ptr.pin->range == 0)
			{
			    ptr.pin->digital_analog = 1;
			    ptr.pin->range = 31;
			    memcpy(ptr.pin->description,"OUTPUT POWER",strlen("OUTPUT POWER"));
			}

			ptr = put_io_buf(IN,7);
			memcpy(ptr.pin->description,"OUTPUT ENERGY",strlen("OUTPUT ENERGY"));
			memcpy(ptr.pin->label,"OUTENGY",strlen("OUTENGY"));
			if(ptr.pin->range == 0)
			{
			    ptr.pin->digital_analog = 1;
			    ptr.pin->range = 32;
			    memcpy(ptr.pin->description,"OUTPUT ENERGY",strlen("OUTPUT ENERGY"));
			}
		}
		if(Modbus.mini_type == PROJECT_FAN_MODULE)
		{
			ptr = put_io_buf(IN,0);
			memcpy(ptr.pin->description,"TEMP ON BOARD",strlen("TEMP ON BOARD"));
			memcpy(ptr.pin->label,"TEMP1",strlen("TEMP1"));
			if(ptr.pin->range == 0)
			{
				ptr.pin->digital_analog = 1;
				ptr.pin->range = 3;
				memcpy(ptr.pin->description,"TEMP ON BOARD",strlen("TEMP ON BOARD"));
			}

			ptr = put_io_buf(IN,1);
			memcpy(ptr.pin->description,"HUMIDITY",strlen("HUMIDITY"));
			memcpy(ptr.pin->label,"HUM",strlen("HUM"));
			if(ptr.pin->range == 0)
			{
				ptr.pin->digital_analog = 1;
				ptr.pin->range = 27;
				memcpy(ptr.pin->description,"HUMIDITY",strlen("HUMIDITY"));
			}

			ptr = put_io_buf(IN,2);
			memcpy(ptr.pin->description,"TEMP REMOTE",strlen("TEMP REMOTE"));
			memcpy(ptr.pin->label,"TEMP2",strlen("TEMP2"));
			if(ptr.pin->range == 0)
			{
				ptr.pin->digital_analog = 1;
				ptr.pin->range = 3;
				memcpy(ptr.pin->description,"TEMP REMOTE",strlen("TEMP REMOTE"));
			}

			ptr = put_io_buf(IN,3);
			memcpy(ptr.pin->description,"FAN STATUS",strlen("FAN STATUS"));
			memcpy(ptr.pin->label,"FANSTAT",strlen("FANSTAT"));
			if(ptr.pin->range == 0)
			{
				ptr.pin->digital_analog = 1;
				ptr.pin->range = 19;
				memcpy(ptr.pin->description,"FAN STATUS",strlen("FAN STATUS"));
			}

			ptr = put_io_buf(IN,4);
			memcpy(ptr.pin->description,"FAN SPEED",strlen("FAN SPEED"));
			memcpy(ptr.pin->label,"FANSPD",strlen("FANSPD"));
			if(ptr.pin->range == 0)
			{
				ptr.pin->digital_analog = 1;
				ptr.pin->range = 26;
				memcpy(ptr.pin->description,"FAN SPEED",strlen("FAN SPEED"));
			}

			ptr = put_io_buf(IN,5);
			memcpy(ptr.pin->description,"THERMEL TEMP",strlen("THERMEL TEMP"));
			memcpy(ptr.pin->label,"TEMP3",strlen("TEMP3"));
			if(ptr.pin->range == 0)
			{
				ptr.pin->digital_analog = 1;
				ptr.pin->range = 3;
				memcpy(ptr.pin->description,"THERMEL TEMP",strlen("THERMEL TEMP"));
			}
		}

		if(Modbus.mini_type == PROJECT_TRANSDUCER)
		{
			ptr = put_io_buf(IN,0);
			memcpy(ptr.pin->description,"TEMP ON BOARD",strlen("TEMP ON BOARD"));
			memcpy(ptr.pin->label,"TEMP1",strlen("TEMP1"));
			if(ptr.pin->range == 0)
			{
				ptr.pin->digital_analog = 1;
				ptr.pin->range = 3;
				memcpy(ptr.pin->description,"TEMP ON BOARD",strlen("TEMP ON BOARD"));
			}

			ptr = put_io_buf(IN,1);
			memcpy(ptr.pin->description,"HUMIDITY",strlen("HUMIDITY"));
			memcpy(ptr.pin->label,"HUM",strlen("HUM"));
			if(ptr.pin->range == 0)
			{
				ptr.pin->digital_analog = 1;
				ptr.pin->range = 27;
				memcpy(ptr.pin->description,"HUMIDITY",strlen("HUMIDITY"));
			}

			ptr = put_io_buf(IN,2);
			memcpy(ptr.pin->label,"CO2",strlen("CO2"));
			memcpy(ptr.pin->description,"CO2",strlen("CO2"));
			if(ptr.pin->range == 0)
			{
				ptr.pin->digital_analog = 1;
				ptr.pin->range = 28;
				memcpy(ptr.pin->description,"CO2",strlen("CO2"));
			}
		}

		if(Modbus.mini_type == PROJECT_AIRLAB)
		{
			ptr = put_io_buf(IN,0);
			memcpy(ptr.pin->description,"TEMPERATURE",strlen("TEMPERATURE"));
			memcpy(ptr.pin->label,"TEMP",strlen("TEMP"));
			ptr.pin->digital_analog = 1;
			ptr.pin->range = R10K_40_120DegC;

			ptr = put_io_buf(IN,1);
			memcpy(ptr.pin->description,"HUMIDITY",strlen("HUMIDITY"));
			memcpy(ptr.pin->label,"HUM",strlen("HUM"));
			ptr.pin->range = Humidty;

			ptr = put_io_buf(IN,2);
			memcpy(ptr.pin->description,"CO2 ",strlen("CO2 "));
			memcpy(ptr.pin->label,"CO2",strlen("CO2"));
			ptr.pin->range = CO2_PPM;

			ptr = put_io_buf(IN,3);
			memcpy(ptr.pin->description,"TVOC",strlen("TVOC"));
			memcpy(ptr.pin->label,"TVOC",strlen("TVOC"));
			ptr.pin->range = TVOC_PPB;

			ptr = put_io_buf(IN,4);
			memcpy(ptr.pin->description,"PM1.0DEN",strlen("PM1.0DEN"));
			memcpy(ptr.pin->label,"PM1.0DEN",strlen("PM1.0DEN"));
			ptr.pin->range = UG_M3;

			ptr = put_io_buf(IN,5);
			memcpy(ptr.pin->description,"PM2.5DEN",strlen("PM2.5DEN"));
			memcpy(ptr.pin->label,"PM2.5DEN",strlen("PM2.5DEN"));
			ptr.pin->range = UG_M3;

			ptr = put_io_buf(IN,6);
			memcpy(ptr.pin->description,"PM4.0DEN",strlen("PM4.0DEN"));
			memcpy(ptr.pin->label,"PM4.0DEN",strlen("PM1.0DEN"));
			ptr.pin->range = UG_M3;

			ptr = put_io_buf(IN,7);
			memcpy(ptr.pin->description,"PM10DEN",strlen("PM10DEN"));
			memcpy(ptr.pin->label,"PM10DEN",strlen("PM10DEN"));
			ptr.pin->range = UG_M3;

			ptr = put_io_buf(IN,8);
			memcpy(ptr.pin->description,"PM0.5C",strlen("PM0.5C"));
			memcpy(ptr.pin->label,"PM0.5C",strlen("PM0.5C"));
			ptr.pin->range = NUM_CM3;

			ptr = put_io_buf(IN,9);
			memcpy(ptr.pin->description,"PM1.0C",strlen("PM1.0C"));
			memcpy(ptr.pin->label,"PM1.0C",strlen("PM1.0C"));
			ptr.pin->range = NUM_CM3;

			ptr = put_io_buf(IN,10);
			memcpy(ptr.pin->description,"PM2.5C",strlen("PM2.5C"));
			memcpy(ptr.pin->label,"PM2.5C",strlen("PM2.5C"));
			ptr.pin->range = NUM_CM3;

			ptr = put_io_buf(IN,11);
			memcpy(ptr.pin->description,"PM4.0C",strlen("PM4.0C"));
			memcpy(ptr.pin->label,"PM4.0C",strlen("PM4.0C"));
			ptr.pin->range = NUM_CM3;

			ptr = put_io_buf(IN,12);
			memcpy(ptr.pin->description,"PM10C",strlen("PM10C"));
			memcpy(ptr.pin->label,"PM10C",strlen("PM10C"));
			ptr.pin->range = NUM_CM3;

			ptr = put_io_buf(IN,13);
			memcpy(ptr.pin->description,"P_size",strlen("P_size"));
			memcpy(ptr.pin->label,"P_size",strlen("P_size"));

			ptr = put_io_buf(IN,14);
			memcpy(ptr.pin->description,"SOUND",strlen("SOUND"));
			memcpy(ptr.pin->label,"SOUND",strlen("SOUND"));
			ptr.pin->range = DB;

			ptr = put_io_buf(IN,15);
			memcpy(ptr.pin->description,"LIGHT",strlen("LIGHT"));
			memcpy(ptr.pin->label,"LIGHT",strlen("LIGHT"));
			ptr.pin->range = LUX;

			ptr = put_io_buf(IN,16);
			memcpy(ptr.pin->description,"OCCUPIED SENSOR",strlen("OCCUPIED SENSOR"));
			memcpy(ptr.pin->label,"OCC   ",strlen("OCC   "));
			ptr.pin->digital_analog = 0;
			if(ptr.pin->range == 0)
				ptr.pin->range = UNOCCUPIED_OCCUPIED;
		}
		if(Modbus.mini_type == PROJECT_LSW_SENSOR)
		{
			ptr = put_io_buf(IN,0);
			memcpy(ptr.pin->description,"TEMPERATURE",strlen("TEMPERATURE"));
			memcpy(ptr.pin->label,"TEMP",strlen("TEMP"));
			ptr.pin->digital_analog = 1;
			ptr.pin->range = R10K_40_120DegC;

			ptr = put_io_buf(IN,1);
			memcpy(ptr.pin->description,"HUMIDITY",strlen("HUMIDITY"));
			memcpy(ptr.pin->label,"HUM",strlen("HUM"));
			ptr.pin->range = Humidty;

			ptr = put_io_buf(IN,2);
			memcpy(ptr.pin->description,"CO2 ",strlen("CO2 "));
			memcpy(ptr.pin->label,"CO2",strlen("CO2"));
			ptr.pin->range = CO2_PPM;

			ptr = put_io_buf(IN,3);
			memcpy(ptr.pin->description,"TVOC",strlen("TVOC"));
			memcpy(ptr.pin->label,"TVOC",strlen("TVOC"));
			ptr.pin->range = TVOC_PPB;

			ptr = put_io_buf(IN,4);
			memcpy(ptr.pin->description,"PM1.0DEN",strlen("PM1.0DEN"));
			memcpy(ptr.pin->label,"PM1.0DEN",strlen("PM1.0DEN"));
			ptr.pin->range = UG_M3;

			ptr = put_io_buf(IN,5);
			memcpy(ptr.pin->description,"PM2.5DEN",strlen("PM2.5DEN"));
			memcpy(ptr.pin->label,"PM2.5DEN",strlen("PM2.5DEN"));
			ptr.pin->range = UG_M3;

			ptr = put_io_buf(IN,6);
			memcpy(ptr.pin->description,"PM4.0DEN",strlen("PM4.0DEN"));
			memcpy(ptr.pin->label,"PM4.0DEN",strlen("PM1.0DEN"));
			ptr.pin->range = UG_M3;

			ptr = put_io_buf(IN,7);
			memcpy(ptr.pin->description,"PM10DEN",strlen("PM10DEN"));
			memcpy(ptr.pin->label,"PM10DEN",strlen("PM10DEN"));
			ptr.pin->range = UG_M3;

			ptr = put_io_buf(IN,8);
			memcpy(ptr.pin->description,"PM0.5C",strlen("PM0.5C"));
			memcpy(ptr.pin->label,"PM0.5C",strlen("PM0.5C"));
			ptr.pin->range = NUM_CM3;

			ptr = put_io_buf(IN,9);
			memcpy(ptr.pin->description,"PM1.0C",strlen("PM1.0C"));
			memcpy(ptr.pin->label,"PM1.0C",strlen("PM1.0C"));
			ptr.pin->range = NUM_CM3;

			ptr = put_io_buf(IN,10);
			memcpy(ptr.pin->description,"PM2.5C",strlen("PM2.5C"));
			memcpy(ptr.pin->label,"PM2.5C",strlen("PM2.5C"));
			ptr.pin->range = NUM_CM3;

			ptr = put_io_buf(IN,11);
			memcpy(ptr.pin->description,"PM4.0C",strlen("PM4.0C"));
			memcpy(ptr.pin->label,"PM4.0C",strlen("PM4.0C"));
			ptr.pin->range = NUM_CM3;

			ptr = put_io_buf(IN,12);
			memcpy(ptr.pin->description,"PM10C",strlen("PM10C"));
			memcpy(ptr.pin->label,"PM10C",strlen("PM10C"));
			ptr.pin->range = NUM_CM3;

			ptr = put_io_buf(IN,13);
			memcpy(ptr.pin->description,"P_size",strlen("P_size"));
			memcpy(ptr.pin->label,"P_size",strlen("P_size"));
		}

		if(Modbus.mini_type == MINI_TSTAT10)
		{
			ptr = put_io_buf(IN,8);
			memcpy(ptr.pin->description,"TEMPERATURE",strlen("TEMPERATURE"));
			memcpy(ptr.pin->label,"TEMP",strlen("TEMP"));
			ptr.pin->digital_analog = 1;
			ptr.pin->range = R10K_40_120DegC;

			ptr = put_io_buf(IN,10);
			memcpy(ptr.pin->description,"HUMIDITY",strlen("HUMIDITY"));
			memcpy(ptr.pin->label,"HUM",strlen("HUM"));
			ptr.pin->range = Humidty;

			ptr = put_io_buf(IN,12);
			memcpy(ptr.pin->description,"CO2 ",strlen("CO2 "));
			memcpy(ptr.pin->label,"CO2",strlen("CO2"));
			ptr.pin->range = CO2_PPM;

			ptr = put_io_buf(IN,9);
			memcpy(ptr.pin->description,"TVOC",strlen("TVOC"));
			memcpy(ptr.pin->label,"TVOC",strlen("TVOC"));
			ptr.pin->range = TVOC_PPB;

			ptr = put_io_buf(IN,11);
			memcpy(ptr.pin->description,"OCCUPIED SENSOR",strlen("OCCUPIED SENSOR"));
			memcpy(ptr.pin->label,"OCC   ",strlen("OCC   "));
			ptr.pin->digital_analog = 0;
			if(ptr.pin->range == 0)
				ptr.pin->range = UNOCCUPIED_OCCUPIED;

			ptr = put_io_buf(IN,13);
			if(ptr.pin->range == 0)
				ptr.pin->range = LUX;
			memcpy(ptr.pin->label,"LUX",strlen("LUX"));
		}

		if(Modbus.mini_type == MINI_TSTAT11)
		{
			ptr = put_io_buf(IN,0);
			memcpy(ptr.pin->description,"TEMPERATURE",strlen("TEMPERATURE"));
			memcpy(ptr.pin->label,"TEMP",strlen("TEMP"));
			ptr.pin->digital_analog = 1;
			ptr.pin->range = R10K_40_120DegC;

			ptr = put_io_buf(IN,1);
			memcpy(ptr.pin->description,"HUMIDITY",strlen("HUMIDITY"));
			memcpy(ptr.pin->label,"HUM",strlen("HUM"));
			ptr.pin->range = Humidty;

			ptr = put_io_buf(IN,2);
			memcpy(ptr.pin->description,"CO2 ",strlen("CO2 "));
			memcpy(ptr.pin->label,"CO2",strlen("CO2"));
			ptr.pin->range = CO2_PPM;

			ptr = put_io_buf(IN,3);
			memcpy(ptr.pin->description,"TVOC",strlen("TVOC"));
			memcpy(ptr.pin->label,"TVOC",strlen("TVOC"));
			ptr.pin->range = TVOC_PPB;

			ptr = put_io_buf(IN,4);
			memcpy(ptr.pin->description,"OCCUPIED SENSOR",strlen("OCCUPIED SENSOR"));
			memcpy(ptr.pin->label,"OCC   ",strlen("OCC   "));
			ptr.pin->digital_analog = 0;
			if(ptr.pin->range == 0)
				ptr.pin->range = UNOCCUPIED_OCCUPIED;

			ptr = put_io_buf(IN,5);
			if(ptr.pin->range == 0)
				ptr.pin->range = LUX;
			memcpy(ptr.pin->label,"LUX",strlen("LUX"));
		}
	}
	else if(point_type == VAR)
	{
		if(Modbus.mini_type == PROJECT_AIRLAB)
		{
			for(i = 0; i < 16; i++ )  // AL_BTN 增肌3个AV
			{
				ptr = put_io_buf(VAR,i);
				memcpy(ptr.pvar->description,Var_Description[i],strlen((char *)Var_Description[i]));
				memcpy(ptr.pvar->label,Var_label[i],strlen((char *)Var_label[i]));
				//vars[i].value = 0;
				ptr.pvar->auto_manual = 0 ;
				ptr.pvar->digital_analog = 1;
				ptr.pvar->range = MAX_INPUT_RANGE;
			}
			Get_AVS();
		}
		if(Modbus.mini_type == MINI_TSTAT10 || Modbus.mini_type == MINI_TSTAT11)
		{
			ptr = put_io_buf(VAR,0);
			memcpy(ptr.pvar->label,"STP",4);
			ptr.pvar->value = 0;
			ptr.pvar->auto_manual = 0 ;
			ptr.pvar->digital_analog = 1;
			ptr.pvar->range = Y3K_40_150DegC;

			ptr = put_io_buf(VAR,1);
			memcpy(ptr.pvar->label,"SYS",4);
			ptr.pvar->value = 0;
			ptr.pvar->auto_manual = 0 ;
			ptr.pvar->digital_analog = 1;
			ptr.pvar->range = MAX_INPUT_RANGE;

			ptr = put_io_buf(VAR,2);
			memcpy(ptr.pvar->label,"FAN",4);
			ptr.pvar->value = 0;
			ptr.pvar->auto_manual = 0 ;
			ptr.pvar->digital_analog = 1;
			ptr.pvar->range = MAX_INPUT_RANGE;

			Get_AVS();
		}
	}
}

/* Factory-programmed empty is 0x04; complete flash erase is 0xFF. */
static int points_flash_is_blank(const uint8_t *buf)
{
	if(buf == NULL)
	{
		return 1;
	}
	if(buf[0] == 0x04 && buf[1] == 0x04 && buf[2] == 0x04)
	{
		return 1;
	}
	if(buf[0] == 0xFF && buf[1] == 0xFF && buf[2] == 0xFF)
	{
		return 1;
	}
	return 0;
}

void read_point_info(void)
{
	// Find the partition map in the partition table
	const esp_partition_t *partition = esp_partition_find_first(ESP_PARTITION_TYPE_DATA, ESP_PARTITION_SUBTYPE_ANY, "storage");
	assert(partition != NULL);
	//STR_flag_flash ptr_flash;
	//U16_T base_addr;
	U8_T loop,i;
	U8_T page;
	uint8_t  err = 0xff;
	uint8_t *tempbuf = NULL;
	uint8_t apply_defaults = 0;

	for(loop = 0;loop < MAX_POINT_TYPE;loop++)
	{

		if(Flash_Position[loop].valid == 0)
			continue;

		{
			uint8_t hdr[3] = {0, 0, 0};
			if(esp_partition_read(partition, Flash_Position[loop].addr, hdr, sizeof(hdr)) == ESP_OK &&
			   points_flash_is_blank(hdr))
			{
				if((loop == OUT) || (loop == IN) || (loop == VAR))
				{
					Initial_points(loop);
				}
				apply_defaults = 1;
				continue;
			}
		}

#if NEW_IO

		if(loop == OUT)
		{
			if(new_outputs != NULL)
			{
				tempbuf = new_outputs;
				Flash_Position[loop].len = max_outputs *sizeof(Str_out_point);
			}
		}
		else if(loop == IN)
		{
			if(new_inputs != NULL)
			{
				tempbuf = new_inputs;
				Flash_Position[loop].len = max_inputs *sizeof(Str_in_point);
			}
		}
		else if(loop == VAR)
		{
			if(new_vars != NULL)
			{
				tempbuf = new_vars;
				Flash_Position[loop].len = max_vars *sizeof(Str_variable_point);
			}
		}
		else
		{
			tempbuf = (uint8_t*)malloc(Flash_Position[loop].len);

		}
#else
		tempbuf = (uint8_t*)malloc(Flash_Position[loop].len);
#endif

		err = esp_partition_read(partition, Flash_Position[loop].addr, tempbuf, Flash_Position[loop].len);

		switch(loop)
		{

		case OUT:
#if !NEW_IO
			memcpy(&outputs,tempbuf,sizeof(Str_out_point) * MAX_OUTS);
#endif
			break;
		case IN:
#if !NEW_IO
			memcpy(&inputs,tempbuf,sizeof(Str_in_point) * MAX_INS);
#endif
			break;
		case VAR:
#if !NEW_IO
			memcpy(&vars,tempbuf,sizeof(Str_variable_point) * MAX_VARS);
#endif
			break;

		case CON:
			memcpy(&controllers,tempbuf,sizeof(Str_controller_point) * MAX_CONS);
			break;
		case WRT:
			memcpy(&weekly_routines,tempbuf,sizeof(Str_weekly_routine_point) * MAX_WR);
			break;
		case AR:
			memcpy(&annual_routines,tempbuf,sizeof(Str_annual_routine_point) * MAX_AR);
			break;
		case PRG:
			memcpy(&programs,tempbuf,sizeof(Str_program_point) * MAX_PRGS);
			break;
		case TBL:
			memcpy(&custom_tab,tempbuf,sizeof(Str_table_point) * MAX_TBLS);
			break;
	/*	case TZ:
			memcpy(&totalizers,tempbuf,sizeof(Str_totalizer_point) * MAX_TOTALIZERS);
			break;	*/
		case AMON:
			memcpy(&monitors,tempbuf,sizeof(Str_monitor_point) * MAX_MONITORS);
			break;
		case GRP:
			memcpy(&control_groups,tempbuf,sizeof(Control_group_point) * MAX_GRPS);
			break;
/*			case ARRAY:
			memcpy(&arrays,&tempbuf,sizeof(Str_array_point) * MAX_ARRAYS);
			break; */
		case ALARMM:
			memcpy(&alarms,tempbuf,sizeof(Alarm_point) * MAX_ALARMS);
			break;
		/*case ALARM_SET:
			memcpy(&alarms_set,tempbuf,sizeof(Alarm_set_point) * MAX_ALARMS_SET);
			break;*/
		case PRG_CODE:
			memcpy(&prg_code,tempbuf,MAX_PRGS * MAX_CODE * CODE_ELEMENT);
			break;
		case UNIT:
			memcpy(&digi_units,tempbuf,sizeof(Units_element) * MAX_DIG_UNIT);
			break;
		case USER_NAME:
			memcpy(&passwords,tempbuf,sizeof(Password_point) * MAX_PASSW);
			break;
		case WR_TIME:
			memcpy(&wr_times,tempbuf,sizeof(Wr_one_day) * 9 * MAX_WR);

			break;
		case AR_DATA:
			memcpy(&ar_dates,tempbuf,46 * sizeof(S8_T) * MAX_AR);
			break;
		case SUB_DB:
			memcpy(&scan_db,tempbuf,sizeof(SCAN_DB) * SUB_NO);
			break;
		case GRP_POINT:
			memcpy(&group_data_new,tempbuf,sizeof(Str_grp_element_new));
			break;
		/*case ID_ROUTION:
			for(i = 0;i < 254;i++)
			{
				memcpy(&ID_Config[i],&tempbuf[i * STORE_ID_LEN],STORE_ID_LEN);
				ID_Config_Sche[i] = ID_Config[i].Str.schedule;
			}
			break;*/

		default:
			break;

			}


#if NEW_IO
		if((loop != OUT) && (loop != IN) && (loop != VAR)){

			free(tempbuf);
		}
#else
		free(tempbuf);
#endif

	}

	if(apply_defaults)
	{
		ESP_LOGI("FL", "blank point flash, loading factory defaults mini_type=%u", Modbus.mini_type);
		save_point_info(0);
	}

}

#if 1//TRENDLOG

/* The trendlog is a ring of 4 KB pages, one stored record block per page.
 *
 * Where it lives is decided at runtime, not compiled in. When the partition
 * table carries a data partition labelled "trendlog" (the shipping table has
 * one of 4 MB), the whole ring uses it: 1024 pages, 262144 records. A unit
 * still carrying the old 9.5 MB table has no such partition, so it falls back
 * to the 64 KB window that has always lived inside "storage" at 0x10000, and
 * boots exactly as before. One image, both layouts.
 *
 * Depth needs no new setting: the record interval stays whatever T3000 already
 * writes, and the store simply stops overwriting so soon.
 *
 * A page index of first-record times is rebuilt from page heads after boot and
 * kept current as pages are written, so a query for a time window reads only
 * the pages that can hold it instead of walking the whole ring.
 */

#define TRENDLOG_PAGE_SIZE      SPI_FLASH_SEC_SIZE   /* 4096 */
#define TRENDLOG_LEGACY_ADDR    0x10000              /* inside "storage" */
#define TRENDLOG_LEGACY_PAGES   16                   /* 64 KB window */
#define TRENDLOG_MAX_PAGES      4096                 /* 16 MB ring */

uint16_t current_page;  //
uint16_t total_page;
extern uint8_t flag_flash_covered;

static const esp_partition_t *s_tlog_part;
static uint32_t s_tlog_base;      /* offset inside the partition of page 0 */
static uint16_t s_tlog_pages;     /* pages in use */
static bool     s_tlog_ready;
static bool     s_tlog_indexed;

/* First stored record time of each page, 0 when the page holds nothing yet.
 * Sixteen megabytes of pages means a sixteen kilobyte index, which does not
 * belong in internal RAM next to BACnet and WireGuard, so it comes from
 * PSRAM once and is released never. */
static uint32_t *s_tlog_time;

static uint32_t *trendlog_index_alloc(void)
{
    uint32_t *p = (uint32_t *)heap_caps_calloc(TRENDLOG_MAX_PAGES, sizeof(uint32_t),
                                               MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    if (p == NULL) {
        p = (uint32_t *)calloc(TRENDLOG_MAX_PAGES, sizeof(uint32_t));
    }
    return p;
}

static uint32_t trendlog_be_time(U32_T stored)
{
    return ((stored & 0x000000FFu) << 24) |
           ((stored & 0x0000FF00u) << 8)  |
           ((stored & 0x00FF0000u) >> 8)  |
           ((stored & 0xFF000000u) >> 24);
}

static void trendlog_resolve(void)
{
    if (s_tlog_ready) return;

    const esp_partition_t *own =
        esp_partition_find_first(ESP_PARTITION_TYPE_DATA, ESP_PARTITION_SUBTYPE_ANY, "trendlog");

    if (own != NULL && own->size >= (uint32_t)TRENDLOG_PAGE_SIZE * 2) {
        s_tlog_part = own;
        s_tlog_base = 0;
        s_tlog_pages = (uint16_t)(own->size / TRENDLOG_PAGE_SIZE);
    } else {
        s_tlog_part = esp_partition_find_first(ESP_PARTITION_TYPE_DATA,
                                               ESP_PARTITION_SUBTYPE_ANY, "storage");
        s_tlog_base = TRENDLOG_LEGACY_ADDR;
        s_tlog_pages = TRENDLOG_LEGACY_PAGES;
    }
    if (s_tlog_pages > TRENDLOG_MAX_PAGES) s_tlog_pages = TRENDLOG_MAX_PAGES;

    /* The page index is sixteen kilobytes at this depth, so it lives in PSRAM
     * and is taken once. Without it there is no index and no range query, which
     * is a reason to stop here rather than to run without one. */
    if (s_tlog_time == NULL) {
        s_tlog_time = trendlog_index_alloc();
        if (s_tlog_time == NULL) {
            ESP_LOGE("trendlog", "no memory for the %u page index", (unsigned)s_tlog_pages);
            return;
        }
    }
    s_tlog_ready = true;

    ESP_LOGI("trendlog", "%u pages of %u B, %s layout", s_tlog_pages,
             (unsigned)TRENDLOG_PAGE_SIZE, (s_tlog_base == 0) ? "own partition" : "legacy storage window");
}

uint16_t trendlog_page_count(void)
{
    trendlog_resolve();
    return s_tlog_pages;
}

/* Read the head record of every page once, so a range query can skip pages
 * without records in the window. 4096 partition reads of 16 bytes, about a
 * third of a second at boot. */
static void trendlog_index_build(void)
{
    trendlog_resolve();
    if (s_tlog_indexed || s_tlog_time == NULL) return;

    for (uint16_t i = 0; i < s_tlog_pages; i++) {
        Str_mon_element head;
        s_tlog_time[i] = 0;
        if (esp_partition_read(s_tlog_part,
                               s_tlog_base + (uint32_t)i * TRENDLOG_PAGE_SIZE,
                               &head, sizeof(head)) != ESP_OK) {
            continue;
        }
        if (head.mark == 0x0a0d) {
            s_tlog_time[i] = trendlog_be_time(head.time);
        }
    }
    s_tlog_indexed = true;
}

/* Pages that can hold records in [t_from, t_to], in chronological order.
 * Writes advance page 0, 1, 2 ... and wrap, so page times form a rotated
 * ascending sequence; sorting the live pages by their head time puts them back
 * in time order. A page is included when its head time is at or before t_to and
 * the next page's head time is after t_from, so the page that straddles the
 * start of the window is not lost. t_from or t_to may be 0, meaning unbounded.
 * Returns the number of page numbers written to out. */
uint16_t trendlog_pages_for_range(uint32_t t_from, uint32_t t_to,
                                  uint16_t *out, uint16_t out_max)
{
    trendlog_index_build();

    if (out == NULL || out_max == 0) return 0;

    /* 4096 entries is eight kilobytes, too much for this task stack. */
    uint16_t *order = (uint16_t *)heap_caps_malloc(TRENDLOG_MAX_PAGES * sizeof(uint16_t),
                                                   MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    if (order == NULL) {
        order = (uint16_t *)malloc(TRENDLOG_MAX_PAGES * sizeof(uint16_t));
    }
    if (order == NULL) return 0;

    uint16_t n = 0;
    for (uint16_t i = 0; i < s_tlog_pages; i++) {
        if (s_tlog_time[i] == 0) continue;      /* page never written */
        /* insertion sort: the ring is already ordered apart from the wrap, so
         * this is a merge of two ascending runs in practice */
        uint32_t t = s_tlog_time[i];
        int j = (int)n - 1;
        while (j >= 0 && s_tlog_time[order[j]] > t) {
            order[j + 1] = order[j];
            j--;
        }
        order[j + 1] = i;
        n++;
    }
    if (n == 0) {
        free(order);
        return 0;
    }

    uint16_t first = 0;
    uint16_t count = n;
    if (t_from != 0) {
        /* the page whose time is the last one at or before t_from may still
         * hold records inside the window */
        uint16_t k = 0;
        while (k < n && s_tlog_time[order[k]] <= t_from) k++;
        first = (k > 0) ? (uint16_t)(k - 1) : 0;
    }
    if (t_to != 0) {
        uint16_t k = first;
        while (k < n && s_tlog_time[order[k]] <= t_to) k++;
        count = (uint16_t)(k - first);
    } else {
        count = (uint16_t)(n - first);
    }
    if (count > out_max) count = out_max;

    for (uint16_t i = 0; i < count; i++) {
        out[i] = order[first + i];
    }
    free(order);
    return count;
}

esp_err_t save_trendlog(void)
{
	uint8_t err=0xff;
	trendlog_resolve();
	//  step 1: Ѱ���û�flash id
	const esp_partition_t *partition = s_tlog_part;

	assert(partition != NULL);

	if (!trendlog_lock_take(portMAX_DELAY))
	{
		return ESP_ERR_TIMEOUT;
	}

	const uint32_t page = (uint32_t)(current_page % s_tlog_pages);
	const uint32_t addr = s_tlog_base + page * TRENDLOG_PAGE_SIZE;

//	sprintf(debug_array,"save_trendlog current_page = %d \r",current_page);
//	debug_info(debug_array);
	err = esp_partition_erase_range(partition, addr, TRENDLOG_PAGE_SIZE);
	if(err != 0)
	{//debug_info("erase error");
	 trendlog_lock_give();
	 return err;//ESP_LOGI(TAG, "user  flash erase range ----%d",err);
	}
	//else
		//debug_info("erase ok");

	err = esp_partition_write(partition, addr, write_mon_point_buf_to_flash, TRENDLOG_PAGE_SIZE);

   if(err != 0)
   {//debug_info("flash write error");
	   trendlog_lock_give();
	   return err ;
   }
   //else
	  // debug_info("flash write ok");
   // save current_page

   /* keep the page index current: the page now starts with the record that was
    * just written, so the next range query needs no rebuild */
   if (s_tlog_indexed && s_tlog_time != NULL && page < TRENDLOG_MAX_PAGES) {
	   s_tlog_time[page] = trendlog_be_time(write_mon_point_buf_to_flash[0].time);
   }

   current_page++;
   /*if(current_page >= MAX_TREND_PAGE)
   {
	   current_page = 0;
	   flag_flash_covered = 1;
   }*/
   Test[22]++;
   Test[23] = current_page;
   save_uint16_to_flash(FLASH_CURRENT_TLG_PAGE,current_page);
   trendlog_lock_give();
	return ESP_OK;
}


/* Read one trendlog segment into a buffer the caller owns.

   The caller passes the room, so two readers cannot overwrite each other. One
   page holds 10 segments of 25 records and a tail segment of 6. seg 0 to 9 is a
   full segment, seg 10 is the tail. Sizes come from the record type, not from a
   byte count copied by hand. */
esp_err_t read_trendlog_bytes(uint16_t page_total, uint8_t seg,
                              void *dst, size_t dst_len)
{
	trendlog_resolve();
	const esp_partition_t *partition = s_tlog_part;
	const size_t full_seg = (size_t)MAX_MON_POINT_READ * sizeof(Str_mon_element);	// 400
	const size_t tail_seg = (size_t)6 * sizeof(Str_mon_element);					// 96
	size_t need;
	uint32_t page;
	esp_err_t err;

	assert(partition != NULL);

	if (dst == NULL)
	{
		return ESP_ERR_INVALID_ARG;
	}

	if (seg < 10)
	{
		need = full_seg;
	}
	else if (seg == 10)
	{
		need = tail_seg;
	}
	else
	{
		return ESP_ERR_INVALID_ARG;
	}

	if (dst_len < need)
	{
		return ESP_ERR_INVALID_SIZE;
	}

	page = (uint32_t)(page_total % s_tlog_pages);

	Test[20]++;
	Test[21] = page;

	/* The write side holds this lock across erase and write. Wait for it, and
	   fail the segment rather than hand back a page that is mid-erase. */
	if (!trendlog_lock_take(pdMS_TO_TICKS(2000)))
	{
		return ESP_ERR_TIMEOUT;
	}

	err = esp_partition_read(partition,
	                         s_tlog_base + page * TRENDLOG_PAGE_SIZE + seg * 400,
	                         dst, need);

	trendlog_lock_give();
	return err;
}

/* The original call, kept for the bacnet path. It reads into the shared buffer
   and cannot tell two readers apart, so new code uses read_trendlog_bytes. */
esp_err_t read_trendlog(uint16_t page_total,uint8_t seg)
{
	return read_trendlog_bytes(page_total, seg,
	                           read_mon_point_buf_from_flash,
	                           sizeof(read_mon_point_buf_from_flash));
}


#endif
