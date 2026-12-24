#include <stdio.h>
#include <string.h>
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "esp_eth.h"
#include "esp_event.h"
#include "esp_log.h"
#include "driver/gpio.h"
#include "sdkconfig.h"
#include "ethernet_task.h"
#include "hub_lte_pppos.h"
#include "hub_network_manager.h"
#include "hub_w5500.h"
#include "define.h"
#include "wifi.h"
#include "esp_netif.h"
#include "esp_netif_ip_addr.h"
#include "flash.h"


#include "lwip/dns.h"
void eth_start(void);

static const char *TAG = "ethernet_task";
//uint8_t mac_addr[6] = {0};

#if HUB_W5500_DRIVER_REG_DEBUG || HUB_W5500_PHYCFGR_READ_DEBUG
#define W5500_MR_REG_ADDR               ((uint32_t)(0x0000 << 16))
#define W5500_PHYCFGR_REG_ADDR          ((uint32_t)(0x002E << 16))
#define W5500_VERSIONR_REG_ADDR         ((uint32_t)(0x0039 << 16))
#define W5500_EXPECTED_VERSIONR         0x04
#endif

#if HUB_W5500_DRIVER_REG_DEBUG
#define W5500_DEBUG_MAX_PHY_RESETS      3
#endif

static const char *eth_event_name(int32_t event_id)
{
    switch (event_id) {
    case ETHERNET_EVENT_CONNECTED:
        return "CONNECTED";
    case ETHERNET_EVENT_DISCONNECTED:
        return "DISCONNECTED";
    case ETHERNET_EVENT_START:
        return "START";
    case ETHERNET_EVENT_STOP:
        return "STOP";
    default:
        return "UNKNOWN";
    }
}

#if HUB_W5500_DRIVER_REG_DEBUG
static void eth_log_mac(const char *prefix, const uint8_t mac[6])
{
    ESP_LOGI(TAG, "%s %02x:%02x:%02x:%02x:%02x:%02x",
             prefix,
             mac[0], mac[1], mac[2], mac[3], mac[4], mac[5]);
}
#endif

/** Event handler for Ethernet events */
static void eth_event_handler(void *arg, esp_event_base_t event_base,
                              int32_t event_id, void *event_data)
{

#if HUB_W5500_DRIVER_REG_DEBUG
    /* we can get the ethernet driver handle from event data */
    esp_eth_handle_t eth_handle = *(esp_eth_handle_t *)event_data;
#else
    (void)event_data;
#endif
    ESP_LOGI(TAG, "ETH event: %s (%ld)", eth_event_name(event_id), (long)event_id);
    switch (event_id) {
    case ETHERNET_EVENT_CONNECTED:
#if HUB_W5500_DRIVER_REG_DEBUG
        if (esp_eth_ioctl(eth_handle, ETH_CMD_G_MAC_ADDR, Modbus.mac_addr) == ESP_OK) {
            eth_log_mac("Ethernet Link Up, MAC:", Modbus.mac_addr);
        } else {
            ESP_LOGW(TAG, "Ethernet Link Up, MAC read failed");
        }
#else
        ESP_LOGI(TAG, "Ethernet Link Up");
#endif
        debug_info("Ethernet Link Up");
        bool eth_proven = true;
        if (Modbus.mini_type == PROJECT_HUB) {
            uint8_t mr = 0, versionr = 0, phycfg = 0;
            esp_err_t reg_ret = hub_w5500_read_common_regs(&mr, &versionr, &phycfg);
            if (reg_ret == ESP_OK) {
                ESP_LOGI(TAG,
                         "W5500 on link: VERSIONR=0x%02x PHYCFGR=0x%02x LNK=%d (need VERSIONR=0x04 LNK=1)",
                         versionr, phycfg, (phycfg & 0x01) ? 1 : 0);
                if (versionr != 0x04 || (phycfg & 0x01) == 0) {
                    ESP_LOGW(TAG, "W5500 link looks fake/bad SPI — do not use ETH as WAN");
                    eth_proven = false;
                }
            } else {
                ESP_LOGW(TAG, "W5500 reg read failed on link up: %s — check SPI/CS/RST",
                         esp_err_to_name(reg_ret));
                eth_proven = false;
            }
        }
        hub_network_manager_set_eth_status(true, false);
        Modbus.ethernet_status = ETHERNET_EVENT_CONNECTED;
        /* Restart DHCP when link comes up (DHCP mode), or publish static IP. */
        {
            esp_netif_t *eth_netif = esp_netif_get_handle_from_ifkey("ETH_DEF");
            bool use_static = (Modbus.tcp_type == 0) &&
                ((Modbus.ip_addr[0] | Modbus.ip_addr[1] | Modbus.ip_addr[2] | Modbus.ip_addr[3]) != 0);

            if (eth_netif != NULL && use_static) {
                esp_netif_ip_info_t ip_info = {0};
                if (esp_netif_get_ip_info(eth_netif, &ip_info) == ESP_OK && ip_info.ip.addr != 0) {
                    ESP_LOGI(TAG, "Ethernet static IP active: " IPSTR,
                             esp_ip4_addr1(&ip_info.ip), esp_ip4_addr2(&ip_info.ip),
                             esp_ip4_addr3(&ip_info.ip), esp_ip4_addr4(&ip_info.ip));
                    Modbus.ethernet_status = 4;
                    /* Unproven W5500 must not steal default route from working Wi-Fi (breaks NTP). */
                    hub_network_manager_set_eth_status(true, eth_proven);
                    if (!eth_proven) {
                        ESP_LOGW(TAG, "ETH static IP present but W5500 unproven — keep Wi-Fi as WAN");
                    }
                }
            } else if (eth_netif != NULL) {
                esp_err_t dhcpc_ret = esp_netif_dhcpc_start(eth_netif);
                if (dhcpc_ret == ESP_OK || dhcpc_ret == ESP_ERR_INVALID_STATE) {
                    ESP_LOGI(TAG, "Ethernet DHCP client (re)started on link up");
                } else {
                    ESP_LOGW(TAG, "Ethernet DHCP start failed: %s", esp_err_to_name(dhcpc_ret));
                }
            }
        }
        break;
    case ETHERNET_EVENT_DISCONNECTED:
        ESP_LOGW(TAG, "Ethernet Link Down");
    	debug_info("Ethernet Link Down");
        hub_network_manager_set_eth_status(false, false);
        Modbus.ethernet_status = ETHERNET_EVENT_DISCONNECTED;
        break;
    case ETHERNET_EVENT_START:
        ESP_LOGI(TAG, "Ethernet Started");
    	debug_info("Ethernet Started");
        Modbus.ethernet_status = ETHERNET_EVENT_START;
        break;
    case ETHERNET_EVENT_STOP:Test[19]++;
        ESP_LOGW(TAG, "Ethernet Stopped");
    	debug_info("Ethernet Stopped");
        Modbus.ethernet_status = ETHERNET_EVENT_STOP;
        break;
    default:
        break;
    }
}

/** Event handler for IP_EVENT_ETH_GOT_IP */
static void got_ip_event_handler(void *arg,
                                 esp_event_base_t event_base,
                                 int32_t event_id,
                                 void *event_data)
{
    ip_event_got_ip_t *event = (ip_event_got_ip_t *)event_data;
    const esp_netif_ip_info_t *ip_info = &event->ip_info;

    Test[1]++;
    debug_info("Ethernet Got IP Address");
    debug_info("~~~~~~~~~~~");

    ESP_LOGI(TAG, "Ethernet Got IP Address");

    bool eth_proven = true;
    if (Modbus.mini_type == PROJECT_HUB) {
        uint8_t mr = 0, versionr = 0, phycfg = 0;
        esp_err_t reg_ret = hub_w5500_read_common_regs(&mr, &versionr, &phycfg);
        if (reg_ret != ESP_OK || versionr != 0x04 || (phycfg & 0x01) == 0) {
            eth_proven = false;
            ESP_LOGW(TAG,
                     "PROJECT_HUB Got IP but W5500 unproven (ret=%s VERSIONR=0x%02x PHYCFGR=0x%02x) — keep Wi-Fi as WAN",
                     esp_err_to_name(reg_ret), versionr, phycfg);
        }
    }

    Modbus.ip_addr[0] = esp_ip4_addr1(&ip_info->ip);
    Modbus.ip_addr[1] = esp_ip4_addr2(&ip_info->ip);
    Modbus.ip_addr[2] = esp_ip4_addr3(&ip_info->ip);
    Modbus.ip_addr[3] = esp_ip4_addr4(&ip_info->ip);

    Modbus.subnet[0] = esp_ip4_addr1(&ip_info->netmask);
    Modbus.subnet[1] = esp_ip4_addr2(&ip_info->netmask);
    Modbus.subnet[2] = esp_ip4_addr3(&ip_info->netmask);
    Modbus.subnet[3] = esp_ip4_addr4(&ip_info->netmask);

    Modbus.getway[0] = esp_ip4_addr1(&ip_info->gw);
    Modbus.getway[1] = esp_ip4_addr2(&ip_info->gw);
    Modbus.getway[2] = esp_ip4_addr3(&ip_info->gw);
    Modbus.getway[3] = esp_ip4_addr4(&ip_info->gw);

    ESP_LOGI(TAG, "ETHIP:" IPSTR,
             esp_ip4_addr1(&ip_info->ip), esp_ip4_addr2(&ip_info->ip),
             esp_ip4_addr3(&ip_info->ip), esp_ip4_addr4(&ip_info->ip));
    ESP_LOGI(TAG, "ETHMASK:" IPSTR,
             esp_ip4_addr1(&ip_info->netmask), esp_ip4_addr2(&ip_info->netmask),
             esp_ip4_addr3(&ip_info->netmask), esp_ip4_addr4(&ip_info->netmask));
    ESP_LOGI(TAG, "ETHGW:" IPSTR,
             esp_ip4_addr1(&ip_info->gw), esp_ip4_addr2(&ip_info->gw),
             esp_ip4_addr3(&ip_info->gw), esp_ip4_addr4(&ip_info->gw));

    Modbus.ethernet_status = 4;  // GOT IP
    hub_network_manager_set_eth_status(true, eth_proven);

#if 1 // DNS
    if ((Modbus.getway[0] != 0) ||
        (Modbus.getway[1] != 0) ||
        (Modbus.getway[2] != 0) ||
        (Modbus.getway[3] != 0))
    {
        esp_netif_dns_info_t dns_info = {0};

        // MAIN DNS = Gateway
        IP4_ADDR(&dns_info.ip.u_addr.ip4,
                     Modbus.getway[0],
                     Modbus.getway[1],
                     Modbus.getway[2],
                     Modbus.getway[3]);
        dns_info.ip.type = ESP_IPADDR_TYPE_V4;

        esp_netif_t *eth_netif = esp_netif_get_handle_from_ifkey("ETH_DEF");

        ESP_ERROR_CHECK(esp_netif_set_dns_info(eth_netif,
                                               ESP_NETIF_DNS_MAIN,
                                               &dns_info));

        // BACKUP DNS = 8.8.8.8
        IP4_ADDR(&dns_info.ip.u_addr.ip4, 8, 8, 8, 8);
        ESP_ERROR_CHECK(esp_netif_set_dns_info(eth_netif,
                                               ESP_NETIF_DNS_BACKUP,
                                               &dns_info));

        // FALLBACK DNS = 8.8.4.4
        IP4_ADDR(&dns_info.ip.u_addr.ip4, 8, 8, 4, 4);
        ESP_ERROR_CHECK(esp_netif_set_dns_info(eth_netif,
                                               ESP_NETIF_DNS_FALLBACK,
                                               &dns_info));
    }
#endif

    multicast_addr = Get_multicast_addr((unsigned char *)&Modbus.ip_addr);

    Save_Ethernet_Info();

    debug_info("~~~~~~~~~~~");
}

esp_eth_handle_t eth_handle = NULL;

extern uint8_t count_reboot;

#if HUB_W5500_DRIVER_REG_DEBUG || HUB_W5500_PHYCFGR_READ_DEBUG
static esp_err_t w5500_read_reg_u8(esp_eth_handle_t handle, uint32_t reg_addr, uint32_t *value)
{
    if (value == NULL) {
        return ESP_ERR_INVALID_ARG;
    }

    *value = 0;
    esp_eth_phy_reg_rw_data_t reg = {
        .reg_addr = reg_addr,
        .reg_value_p = value,
    };

    return esp_eth_ioctl(handle, ETH_CMD_READ_PHY_REG, &reg);
}
#endif

#if HUB_W5500_PHYCFGR_READ_DEBUG
static void w5500_phycfg_read_poll_task(void *pvParameters)
{
    (void)pvParameters;
    uint32_t count = 0;
    int last_link_bit = -1;

    while (1) {
        uint8_t mr = 0;
        uint8_t version = 0;
        uint8_t phycfg = 0;
        esp_err_t spi_ret = hub_w5500_read_common_regs(&mr, &version, &phycfg);

        int cs_level = HUB_W5500_CS_GPIO == GPIO_NUM_NC ? -1 : gpio_get_level(HUB_W5500_CS_GPIO);
        int rst_level = HUB_W5500_RST_GPIO == GPIO_NUM_NC ? -1 : gpio_get_level(HUB_W5500_RST_GPIO);
        int link_bit = spi_ret == ESP_OK ? (int)(phycfg & 0x01) : -1;
        unsigned int ethernet_status = Modbus.ethernet_status;

        if ((last_link_bit >= 0) && (link_bit >= 0) && (link_bit != last_link_bit)) {
            ESP_LOGW(TAG,
                     "W5500 cable link changed: %d -> %d directSPI.PHYCFGR=0x%02x VERSIONR=0x%02x MR=0x%02x cs_gpio%d=%d rst_gpio%d=%d eth_status=%u",
                     last_link_bit,
                     link_bit,
                     (unsigned int)(phycfg & 0xff),
                     (unsigned int)(version & 0xff),
                     (unsigned int)(mr & 0xff),
                     HUB_W5500_CS_GPIO,
                     cs_level,
                     HUB_W5500_RST_GPIO,
                     rst_level,
                     ethernet_status);
        }
        if (link_bit >= 0) {
            last_link_bit = link_bit;
        }

        if (spi_ret != ESP_OK) {
            ESP_LOGW(TAG, "W5500 SPI read failed: %s directSPI.PHYCFGR=0x%02x VERSIONR=0x%02x MR=0x%02x cs_gpio%d=%d rst_gpio%d=%d eth_status=%u",
                     esp_err_to_name(spi_ret),
                     (unsigned int)(phycfg & 0xff),
                     (unsigned int)(version & 0xff),
                     (unsigned int)(mr & 0xff),
                     HUB_W5500_CS_GPIO,
                     cs_level,
                     HUB_W5500_RST_GPIO,
                     rst_level,
                     ethernet_status);
        } else {
            if (version != W5500_EXPECTED_VERSIONR) {
                ESP_LOGW(TAG, "W5500 VERSIONR unexpected over SPI: 0x%02x (expected 0x%02x) cs_gpio%d=%d rst_gpio%d=%d eth_status=%u",
                         (unsigned int)version, W5500_EXPECTED_VERSIONR,
                         HUB_W5500_CS_GPIO, cs_level,
                         HUB_W5500_RST_GPIO, rst_level,
                         ethernet_status);
            }

            ESP_LOGW(TAG,
                 "W5500 link monitor[%lu]: directSPI.PHYCFGR=0x%02x VERSIONR=0x%02x expected=0x%02x MR=0x%02x link=%d eth_status=%u cs_gpio%d=%d rst_gpio%d=%d reset=%lu speed=%lu duplex=%lu opmode=%lu opsel=%lu",
                     (unsigned long)count,
                     (unsigned int)(phycfg & 0xff),
                     (unsigned int)(version & 0xff),
                     W5500_EXPECTED_VERSIONR,
                     (unsigned int)(mr & 0xff),
                     link_bit,
                     ethernet_status,
                     HUB_W5500_CS_GPIO,
                     cs_level,
                     HUB_W5500_RST_GPIO,
                     rst_level,
                     (unsigned long)((phycfg >> 7) & 0x01),
                     (unsigned long)((phycfg >> 1) & 0x01),
                     (unsigned long)((phycfg >> 2) & 0x01),
                     (unsigned long)((phycfg >> 3) & 0x07),
                     (unsigned long)((phycfg >> 6) & 0x01));
        }

        count++;
        vTaskDelay(pdMS_TO_TICKS(1000));
    }
}
#endif

#if HUB_W5500_DRIVER_REG_DEBUG
static void w5500_force_phy_all_capable(esp_eth_handle_t handle);

static void w5500_log_gpio_snapshot(const char *reason)
{
    int rst = HUB_W5500_RST_GPIO == GPIO_NUM_NC ? -1 : gpio_get_level(HUB_W5500_RST_GPIO);
    int cs = HUB_W5500_CS_GPIO == GPIO_NUM_NC ? -1 : gpio_get_level(HUB_W5500_CS_GPIO);
    int miso = HUB_W5500_MISO_GPIO == GPIO_NUM_NC ? -1 : gpio_get_level(HUB_W5500_MISO_GPIO);
    int mosi = HUB_W5500_MOSI_GPIO == GPIO_NUM_NC ? -1 : gpio_get_level(HUB_W5500_MOSI_GPIO);
    int sclk = HUB_W5500_SCLK_GPIO == GPIO_NUM_NC ? -1 : gpio_get_level(HUB_W5500_SCLK_GPIO);
    int intr = HUB_W5500_INT_GPIO == GPIO_NUM_NC ? -1 : gpio_get_level(HUB_W5500_INT_GPIO);

    ESP_LOGW(TAG,
             "W5500 GPIO snapshot (%s): RST%d=%d CS%d=%d MISO%d=%d MOSI%d=%d SCLK%d=%d INT%d=%d",
             reason,
             HUB_W5500_RST_GPIO,
             rst,
             HUB_W5500_CS_GPIO,
             cs,
             HUB_W5500_MISO_GPIO,
             miso,
             HUB_W5500_MOSI_GPIO,
             mosi,
             HUB_W5500_SCLK_GPIO,
             sclk,
             HUB_W5500_INT_GPIO,
             intr);
}

static void w5500_log_common_regs(esp_eth_handle_t handle, const char *reason)
{
    uint32_t mr = 0;
    uint32_t phycfg = 0;
    esp_err_t mr_ret = w5500_read_reg_u8(handle, W5500_MR_REG_ADDR, &mr);
    esp_err_t phycfg_ret = w5500_read_reg_u8(handle, W5500_PHYCFGR_REG_ADDR, &phycfg);

    ESP_LOGW(TAG,
             "W5500 common regs (%s): MR=0x%02lx(%s) PHYCFGR=0x%02lx(%s)",
             reason,
             mr & 0xff,
             esp_err_to_name(mr_ret),
             phycfg & 0xff,
             esp_err_to_name(phycfg_ret));
}

static void w5500_debug_reset_gpio_pulse(void)
{
    if (HUB_W5500_RST_GPIO == GPIO_NUM_NC) {
        ESP_LOGW(TAG, "W5500 debug reset skipped: reset GPIO is NC");
        return;
    }

    gpio_config_t io_conf = {
        .pin_bit_mask = 1ULL << HUB_W5500_RST_GPIO,
        .mode = GPIO_MODE_OUTPUT,
        .pull_up_en = GPIO_PULLUP_DISABLE,
        .pull_down_en = GPIO_PULLDOWN_DISABLE,
        .intr_type = GPIO_INTR_DISABLE,
    };

    esp_err_t ret = gpio_config(&io_conf);
    if (ret != ESP_OK) {
        ESP_LOGE(TAG, "W5500 debug reset GPIO config failed: %s", esp_err_to_name(ret));
        return;
    }

    ESP_LOGW(TAG, "W5500 debug hardware reset pulse on GPIO%d", HUB_W5500_RST_GPIO);
    gpio_set_level(HUB_W5500_RST_GPIO, 0);
    vTaskDelay(pdMS_TO_TICKS(20));
    gpio_set_level(HUB_W5500_RST_GPIO, 1);
    vTaskDelay(pdMS_TO_TICKS(250));
}

static void w5500_status_poll_task(void *pvParameters)
{
    esp_eth_handle_t handle = (esp_eth_handle_t)pvParameters;
    uint32_t count = 0;

    while (1) {
        uint32_t phycfg = 0;
        esp_err_t phy_ret = w5500_read_reg_u8(handle, W5500_PHYCFGR_REG_ADDR, &phycfg);

        eth_speed_t speed = ETH_SPEED_10M;
        eth_duplex_t duplex = ETH_DUPLEX_HALF;
        esp_err_t speed_ret = esp_eth_ioctl(handle, ETH_CMD_G_SPEED, &speed);
        esp_err_t duplex_ret = esp_eth_ioctl(handle, ETH_CMD_G_DUPLEX_MODE, &duplex);

        if (phy_ret == ESP_OK) {
            ESP_LOGI(TAG,
                     "W5500 poll[%lu]: PHYCFGR=0x%02lx link=%lu speed_bit=%lu duplex_bit=%lu opmode=%lu opsel=%lu reset=%lu driver_speed=%s(%s) driver_duplex=%s(%s) eth_status=%u",
                     (unsigned long)count,
                     phycfg & 0xff,
                     phycfg & 0x01,
                     (phycfg >> 1) & 0x01,
                     (phycfg >> 2) & 0x01,
                     (phycfg >> 3) & 0x07,
                     (phycfg >> 6) & 0x01,
                     (phycfg >> 7) & 0x01,
                     speed == ETH_SPEED_100M ? "100M" : "10M",
                     esp_err_to_name(speed_ret),
                     duplex == ETH_DUPLEX_FULL ? "full" : "half",
                     esp_err_to_name(duplex_ret),
                     Modbus.ethernet_status);

            if (((phycfg & 0xff) == 0x00) || (((phycfg >> 7) & 0x01) == 0)) {
                ESP_LOGW(TAG,
                         "W5500 poll[%lu]: PHYCFGR abnormal, try force all-capable auto-negotiation again",
                         (unsigned long)count);
                w5500_log_common_regs(handle, "poll abnormal before force");
                w5500_log_gpio_snapshot("poll abnormal before force");
                w5500_force_phy_all_capable(handle);
            }
        } else {
            ESP_LOGE(TAG,
                     "W5500 poll[%lu]: PHYCFGR read failed: %s speed_ret=%s duplex_ret=%s eth_status=%u",
                     (unsigned long)count,
                     esp_err_to_name(phy_ret),
                     esp_err_to_name(speed_ret),
                     esp_err_to_name(duplex_ret),
                     Modbus.ethernet_status);
        }

        count++;
        vTaskDelay(pdMS_TO_TICKS(2000));
    }
}

static void w5500_force_phy_all_capable(esp_eth_handle_t handle)
{
    static uint32_t debug_reset_count = 0;
    uint32_t phycfg = 0xf8;
    esp_eth_phy_reg_rw_data_t reg = {
        .reg_addr = W5500_PHYCFGR_REG_ADDR,
        .reg_value_p = &phycfg,
    };

    esp_err_t ret = esp_eth_ioctl(handle, ETH_CMD_WRITE_PHY_REG, &reg);
    ESP_LOGW(TAG, "W5500 force PHYCFGR write 0x%02lx: %s", phycfg & 0xff, esp_err_to_name(ret));

    vTaskDelay(pdMS_TO_TICKS(20));

    phycfg = 0;
    ret = esp_eth_ioctl(handle, ETH_CMD_READ_PHY_REG, &reg);
    if (ret == ESP_OK) {
        ESP_LOGW(TAG,
                 "W5500 force PHYCFGR readback: 0x%02lx link=%lu speed_bit=%lu duplex_bit=%lu opmode=%lu opsel=%lu reset=%lu",
                 phycfg & 0xff,
                 phycfg & 0x01,
                 (phycfg >> 1) & 0x01,
                 (phycfg >> 2) & 0x01,
                 (phycfg >> 3) & 0x07,
                 (phycfg >> 6) & 0x01,
                 (phycfg >> 7) & 0x01);

        if (((phycfg & 0xff) == 0x00) && (debug_reset_count < W5500_DEBUG_MAX_PHY_RESETS)) {
            debug_reset_count++;
            ESP_LOGW(TAG,
                     "W5500 force readback stayed 0x00, run debug hardware reset %lu/%u",
                     (unsigned long)debug_reset_count,
                     W5500_DEBUG_MAX_PHY_RESETS);
            w5500_debug_reset_gpio_pulse();

            w5500_log_gpio_snapshot("after debug hardware reset pulse");
            w5500_log_common_regs(handle, "after debug hardware reset before rewrite");

            phycfg = 0xf8;
            ret = esp_eth_ioctl(handle, ETH_CMD_WRITE_PHY_REG, &reg);
            ESP_LOGW(TAG, "W5500 post-reset PHYCFGR write 0x%02lx: %s", phycfg & 0xff, esp_err_to_name(ret));
            vTaskDelay(pdMS_TO_TICKS(20));

            phycfg = 0;
            ret = esp_eth_ioctl(handle, ETH_CMD_READ_PHY_REG, &reg);
            if (ret == ESP_OK) {
                ESP_LOGW(TAG,
                         "W5500 post-reset PHYCFGR readback: 0x%02lx link=%lu speed_bit=%lu duplex_bit=%lu opmode=%lu opsel=%lu reset=%lu",
                         phycfg & 0xff,
                         phycfg & 0x01,
                         (phycfg >> 1) & 0x01,
                         (phycfg >> 2) & 0x01,
                         (phycfg >> 3) & 0x07,
                         (phycfg >> 6) & 0x01,
                         (phycfg >> 7) & 0x01);
                w5500_log_common_regs(handle, "after debug hardware reset rewrite");
            } else {
                ESP_LOGE(TAG, "W5500 post-reset PHYCFGR readback failed: %s", esp_err_to_name(ret));
            }
        }
    } else {
        ESP_LOGE(TAG, "W5500 force PHYCFGR readback failed: %s", esp_err_to_name(ret));
    }
}
#endif

static esp_err_t ethernet_attach_and_start(esp_netif_t *eth_netif)
{
    esp_err_t ret = ESP_OK;

    if (eth_handle != NULL)
    {
        ESP_LOGI(TAG, "Attaching Ethernet netif to driver handle %p", eth_handle);
        ret = esp_netif_attach(eth_netif,
            esp_eth_new_netif_glue(eth_handle));

        if (ret == ESP_OK)
        {
            ESP_LOGI(TAG, "esp_netif_attach OK, starting Ethernet");
            ret = esp_eth_start(eth_handle);
            if(ret == ESP_OK) {
                ESP_LOGI(TAG, "esp_eth_start OK");
                debug_info("esp_eth_start finished^^^^^^^^");
#if HUB_W5500_DRIVER_REG_DEBUG
                w5500_force_phy_all_capable(eth_handle);
                xTaskCreate(w5500_status_poll_task, "w5500_poll", 4096, eth_handle, 4, NULL);
#endif
#if HUB_W5500_PHYCFGR_READ_DEBUG
                xTaskCreate(w5500_phycfg_read_poll_task, "w5500_phycfg", 4096, eth_handle, 4, NULL);
#endif
            } else {
                ESP_LOGE(TAG, "esp_eth_start failed: %s", esp_err_to_name(ret));
                debug_info("esp_eth_start failed");
            }
        }
        else
        {
            ESP_LOGE(TAG, "esp_netif_attach failed: %s", esp_err_to_name(ret));
            debug_info("esp_netif_attach failed");
        }
    }
    else
    {
        ESP_LOGE(TAG, "Ethernet not started (handle NULL)");
        debug_info("Ethernet not started (handle NULL)");
        ret = ESP_FAIL;
    }

    return ret;
}

esp_err_t ethernet_init(void)
{
    esp_err_t ret = ESP_OK;

    ESP_LOGI(TAG, "ethernet_init begin: mini_type=%u tcp_type=%u", Modbus.mini_type, Modbus.tcp_type);

#if CONFIG_IDF_TARGET_ESP32S3 && (HUB_W5500_SPI_ONLY_TEST || HUB_W5500_RAW_SPI_READONLY_TEST)
    if (Modbus.mini_type == PROJECT_HUB)
    {
        ESP_LOGW(TAG, "W5500 raw SPI-only mode enabled: skip netif/events/esp_eth_start and enter W5500 direct SPI loop");
        eth_handle = NULL;
        return hub_w5500_install(&eth_handle);
    }
#endif

    ESP_ERROR_CHECK(esp_netif_init());

    ret = esp_event_loop_create_default();
    if(ret == ESP_OK) {
        ESP_LOGI(TAG, "esp_event_loop_create_default OK");
        debug_info("esp_event_loop_create_default() finished^^^^^^^^");
    } else if (ret == ESP_ERR_INVALID_STATE) {
        ESP_LOGW(TAG, "default event loop already exists");
    } else {
        ESP_LOGE(TAG, "esp_event_loop_create_default failed: %s", esp_err_to_name(ret));
    }
    // else
    //  Test[0]++;

    /* tcpip_adapter_set_default_eth_handlers(); */
    // Not required in IDF5 (handled by esp_netif)
    debug_info("tcpip_adapter_set_default_eth_handlers() finished^^^^^^^^");

    /* Create default ETH netif */
    esp_netif_config_t cfg = ESP_NETIF_DEFAULT_ETH();
    esp_netif_t *eth_netif = esp_netif_new(&cfg);
    if (!eth_netif)
    {
        ESP_LOGE(TAG, "eth_netif creation failed");
        debug_info("eth_netif creation failed");
        return ESP_FAIL;
    }
    ESP_LOGI(TAG, "eth_netif created: %p", eth_netif);
    if (Modbus.mini_type == PROJECT_HUB) {
        hub_network_manager_set_eth_netif(eth_netif);
    }

    /* tcp_type: 0 = STATIC, 1 = DHCP. Static with 0.0.0.0 falls back to DHCP. */
    {
        bool use_static = (Modbus.tcp_type == 0) &&
            ((Modbus.ip_addr[0] | Modbus.ip_addr[1] | Modbus.ip_addr[2] | Modbus.ip_addr[3]) != 0);

        ESP_LOGI(TAG, "Ethernet IP mode: tcp_type=%u -> %s",
                 Modbus.tcp_type, use_static ? "STATIC" : "DHCP");

        if (use_static)
        {
            Test[2]++;

            esp_netif_dhcpc_stop(eth_netif);

            esp_netif_ip_info_t ip_info  = {0};

            ip_info.ip.addr = ESP_IP4TOADDR(
                Modbus.ip_addr[0],Modbus.ip_addr[1],
                Modbus.ip_addr[2],Modbus.ip_addr[3]);

            ip_info.netmask.addr = ESP_IP4TOADDR(
                Modbus.subnet[0], Modbus.subnet[1],
                Modbus.subnet[2], Modbus.subnet[3]);

            ip_info.gw.addr = ESP_IP4TOADDR(
                Modbus.getway[0],Modbus.getway[1],
                Modbus.getway[2],Modbus.getway[3]);

            esp_netif_set_ip_info(eth_netif, &ip_info);

            ESP_LOGI(TAG, "Ethernet static IP configured: ip=" IPSTR " mask=" IPSTR " gw=" IPSTR,
                 esp_ip4_addr1(&ip_info.ip), esp_ip4_addr2(&ip_info.ip),
                 esp_ip4_addr3(&ip_info.ip), esp_ip4_addr4(&ip_info.ip),
                 esp_ip4_addr1(&ip_info.netmask), esp_ip4_addr2(&ip_info.netmask),
                 esp_ip4_addr3(&ip_info.netmask), esp_ip4_addr4(&ip_info.netmask),
                 esp_ip4_addr1(&ip_info.gw), esp_ip4_addr2(&ip_info.gw),
                 esp_ip4_addr3(&ip_info.gw), esp_ip4_addr4(&ip_info.gw));

            debug_info("tcpip_adapter_set_ip_info() finished^^^^^^^^");

#if 1//DNS
            esp_netif_dns_info_t dns_info = {0};

            if(ip_info.gw.addr != 0)
            {
                IP4_ADDR(&dns_info.ip.u_addr.ip4,
                    Modbus.getway[0],Modbus.getway[1],
                    Modbus.getway[2],Modbus.getway[3]);

                dns_info.ip.type = IPADDR_TYPE_V4;

                esp_netif_set_dns_info(
                    eth_netif,
                    ESP_NETIF_DNS_MAIN,
                    &dns_info);

                IP4_ADDR(&dns_info.ip.u_addr.ip4,8,8,8,8);
                esp_netif_set_dns_info(
                    eth_netif,
                    ESP_NETIF_DNS_BACKUP,
                    &dns_info);

                IP4_ADDR(&dns_info.ip.u_addr.ip4,8,8,4,4);
                esp_netif_set_dns_info(
                    eth_netif,
                    ESP_NETIF_DNS_FALLBACK,
                    &dns_info);
            }
#endif
        }
        else
        {
            esp_err_t dhcpc_ret = esp_netif_dhcpc_start(eth_netif);
            if (dhcpc_ret == ESP_OK || dhcpc_ret == ESP_ERR_INVALID_STATE) {
                ESP_LOGI(TAG, "Ethernet DHCP client started");
            } else {
                ESP_LOGW(TAG, "Ethernet DHCP client start failed: %s", esp_err_to_name(dhcpc_ret));
            }
        }
    }

    ret = esp_event_handler_register(ETH_EVENT, ESP_EVENT_ANY_ID, &eth_event_handler, NULL);
    if(ret == ESP_OK) {
        ESP_LOGI(TAG, "ETH event handler registered");
        debug_info("esp_event_handler_register(ESP_EVENT_ANY_ID) finished^^^^^^^^");
    } else {
        ESP_LOGE(TAG, "ETH event handler register failed: %s", esp_err_to_name(ret));
    }
    // else
    //  ;//Test[4]++;

    ret = esp_event_handler_register(IP_EVENT, IP_EVENT_ETH_GOT_IP, &got_ip_event_handler, NULL);
    if(ret == ESP_OK) {
        ESP_LOGI(TAG, "ETH got-ip handler registered");
        debug_info("esp_event_handler_register(IP_EVENT_ETH_GOT_IP) finished^^^^^^^^");
    } else {
        ESP_LOGE(TAG, "ETH got-ip handler register failed: %s", esp_err_to_name(ret));
    }
    // else
    //  ;//Test[5]++;

#if CONFIG_IDF_TARGET_ESP32

    eth_mac_config_t mac_config = ETH_MAC_DEFAULT_CONFIG();
    eth_phy_config_t phy_config = ETH_PHY_DEFAULT_CONFIG();

    /* Configure ESP32 EMAC specific config */
    eth_esp32_emac_config_t esp32_emac_config = ETH_ESP32_EMAC_DEFAULT_CONFIG();

    if( Modbus.mini_type == MINI_SMALL_ARM ||
        Modbus.mini_type == MINI_BIG_ARM ||
        Modbus.mini_type == PROJECT_CO2)
    {
        esp32_emac_config.smi_gpio.mdc_num = 23;
        esp32_emac_config.smi_gpio.mdio_num = 18;
    }

    esp_eth_mac_t *mac = esp_eth_mac_new_esp32(
        &esp32_emac_config,
        &mac_config
    );

    if (!mac)
    {
        debug_info("MAC init failed");
        return ESP_FAIL;
    }

    phy_config.phy_addr = 1;//CONFIG_EXAMPLE_ETH_PHY_ADDR;
    phy_config.reset_gpio_num = 5;//CONFIG_EXAMPLE_ETH_PHY_RST_GPIO;

    esp_eth_phy_t *phy = esp_eth_phy_new_ip101(&phy_config);

    if (!phy)
    {
        debug_info("PHY init failed");
        return ESP_FAIL;
    }

    esp_eth_config_t config = ETH_DEFAULT_CONFIG(mac, phy);

    /* ===== YOUR ORIGINAL CONDITION PRESERVED ===== */
    if( Modbus.mini_type == MINI_SMALL_ARM ||
        Modbus.mini_type == MINI_BIG_ARM ||
        Modbus.mini_type == PROJECT_CO2)
    {
        if(esp_eth_driver_install(&config, &eth_handle)==ESP_OK){
            debug_info("esp_eth_driver_install finished^^^^^^^^");
        }
        else
        {
            eth_handle = NULL;  // prevent crash
            if(count_reboot < 5)
                esp_restart();
        }
    }
    else
    {
        if((ret = esp_eth_driver_install(&config, &eth_handle))==ESP_OK)
            debug_info("esp_eth_driver_install finished^^^^^^^^");
        else
            eth_handle = NULL;  // prevent crash
    }
    /* ============================================= */

#endif

#if CONFIG_IDF_TARGET_ESP32S3
    if(Modbus.mini_type == PROJECT_HUB)
    {
        ESP_LOGI(TAG, "Installing PROJECT_HUB W5500 driver");
        ret = hub_w5500_install(&eth_handle);
        if(ret == ESP_OK) {
            ESP_LOGI(TAG, "hub_w5500_install OK, handle=%p", eth_handle);
            debug_info("hub_w5500_install finished^^^^^^^^");
        } else {
            ESP_LOGE(TAG, "hub_w5500_install failed: %s", esp_err_to_name(ret));
            eth_handle = NULL;
        }
    }
    else
    {
        ESP_LOGW(TAG, "ESP32S3 Ethernet requires PROJECT_HUB W5500 config, mini_type=%u", Modbus.mini_type);
        debug_info("ESP32S3 Ethernet requires PROJECT_HUB W5500 config");
    }
#endif

    if(eth_handle != NULL)
        ret = ethernet_attach_and_start(eth_netif);

    ESP_LOGI(TAG, "ethernet_init end: ret=%s eth_handle=%p status=%u",
             esp_err_to_name(ret), eth_handle, Modbus.ethernet_status);

#if 1//DNS
//  dns_init();
#endif

    return ret;
}
#if 0
extern uint8_t count_reboot;
void ethernet_check_task( void *pvParameters)
{
	for(;;){
		if((ESP_ERR_NOT_FINISHED == eth_status)&&(count_reboot<6)){
			ethernet_init();
		}
		vTaskDelay(1000/portTICK_PERIOD_MS);
	}
}
#endif

void eth_start(void)
{
	/*uint8_t ret;
	//esp_eth_start(eth_handle);ret = esp_event_handler_register(IP_EVENT, IP_EVENT_ETH_GOT_IP, &got_ip_event_handler, NULL);
	ret = esp_event_handler_register(IP_EVENT, IP_EVENT_ETH_GOT_IP, &got_ip_event_handler, NULL);
	if(ret == ESP_OK)
	{
		debug_info("esp_event_handler_register(IP_EVENT_ETH_GOT_IP) finished^^^^^^^^");
	}*/
}
