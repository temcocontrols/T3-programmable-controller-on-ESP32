if(IDF_TARGET STREQUAL "esp32s3")
	set(IR_BLASTER_REQUIRES ir_blaster)
else()
	set(IR_BLASTER_REQUIRES)
endif()

idf_component_register(		SRCS
							"app_main.c"
							"modbus.c"
							"Mqtt_Handler/Mqtt_Handler.c"
#							"deviceparams.c"
							"i2c_task.c"
#							"microphone.c"
							"wifi.c"
							"sgp30_featureset.c"
							"sensirion_common.c"
							"sgp30.c"
							"ethernet_task.c"
							"HUB_Module/hub_module.c"
							"HUB_Module/hub_lte_pppos.c"
							"HUB_Module/hub_network_manager.c"
							"HUB_Module/hub_w5500.c"
							"flash.c"
							"pro_info.c"
							"fw_rev.c"
#							"scd40.c"
							"store.c"
							"led_pwm.c"
							"inputs.c"
							"outputs.c"
							"io.c"
							"mlx90632.c"
							"mlx90632_extended_meas.c"
							"rtc.c"
							"timegm.c"
							"sht4x.c"
							"sht3x.c"
							"scd4x_i2c.c"
							"scan.c"
							"commsub.c"
							"ade7953.c"
							"lcd.c"
#							"pic.c"
							"smtp_client.c"
							"airlab.c"
							"LightSwitch.c"
							"LS_LED.c"
							"INA228.c"
							"mppt_task.c"
#							"spi_master_arm.c"
#							"ble_mesh.c"
							"Menu.c"
							"menuIdle.c"
							"menuMain.c"
						#	"Constcode.c"
							"menuSet.c"
						#	"menuDaySet.c"
							"sntp_app.c"
							"multiMeter.c"
							"mm_spi.c"
							"hy3131_sw.c"
							"Light_pwm.c"
							"ddns.c"
						#	"lowPower.c"
							"co2.c"
							"lora.c"
							"HUB_Module/a7608.c"
							"HUB_Module/hub_gsm_status.c"
							"HUB_Module/hub_snmp.c"
							"HUB_Module/hub_snmp_trap.c"
							"HUB_Module/hub_api_prom.c"
							"HUB_Module/hub_api_bind.c"
							"HUB_Module/hub_api_tls.c"
							"HUB_Module/hub_history_window.c"
							"HUB_Module/hub_senml.c"
							"lcdTheme.c"
							"DisHomeScreen.c"
							"DisFonts.c"
							"DisSymbol.c"
							"LCD_Driver/lcd_drv.c"
							"LCD_Driver/lcd_task.c"
							"LCD_Driver/touch_drv.c"
							"LCD_Driver/lv_UserPeram.c"
							"usb_cdc.c"
							"WireGuard_App/WireGuard_App.c"
							"wifi_web_server.c"
							"sd_store.c"

						#	EMBED_TXTFILES server_root_cert.pem esp_logo.png
#							EMBED_TXTFILES ${project_dir}/server_certs/smtp2go.crt
			INCLUDE_DIRS "."
							"HUB_Module"
							"LCD_Driver"
							"TemcoScreen"
							"Mqtt_Handler"
							"WireGuard_App"
			REQUIRES app_update
						driver
						esp_adc
						esp_app_format
						esp_driver_gpio
						esp_driver_i2c
						esp_driver_ledc
						esp_driver_pcnt
						esp_driver_rmt
						esp_driver_spi
						esp_driver_sdspi
						esp_driver_sdmmc
						sdmmc
						fatfs
						esp_driver_uart
						esp_driver_usb_serial_jtag
						esp_eth
						esp_event
						esp_http_client
						esp_http_server
						esp_https_ota
						esp_https_server
						json
						mqtt
						esp_netif
						esp_partition
						esp_rom
						esp_timer
						esp_wifi
						heap
						lwip
						mbedtls
						nvs_flash
						spi_flash
						temco_IO_control
						temco_bacnet
						temco_dynamic_display
						esp_wireguard
						snmp_agent
						${IR_BLASTER_REQUIRES}
			PRIV_REQUIRES espressif__esp_modem
						EMBED_TXTFILES "HUB_Module/api_cert.pem" "HUB_Module/api_key.pem"
						"webui/site.html" "webui/hub.html"
						)

# Auto-include all .c files from TemcoScreen subdirectory
file(GLOB TEMCO_SCREEN_SOURCES CONFIGURE_DEPENDS "TemcoScreen/*.c")
target_sources(${COMPONENT_LIB} PRIVATE ${TEMCO_SCREEN_SOURCES})

#                    		EMBED_TXTFILES ${project_dir}/server_certs/ca_cert.pem)
set(COMPONENT_ADD_INCLUDEDIRS "." "HUB_Module")

target_link_libraries(${COMPONENT_TARGET} "-u pro_info")

