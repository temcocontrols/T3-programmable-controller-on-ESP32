idf_component_register(SRCS "main.c" "hub_w5500.c"
                       INCLUDE_DIRS "."
                       REQUIRES esp_eth esp_netif esp_http_server driver esp_timer app_update spi_flash)
