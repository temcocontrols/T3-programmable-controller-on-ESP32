/*
 * sntp_app.c  —  SNTP for ESP32
 *   Variables (extern):
 *     uint8_t  sntpc_Conns_State       — state read by other modules
 *     uint8_t  flag_Update_Sntp        — read by other modules
 *     uint8_t  Update_Sntp_Retry       — read by other modules
 *     uint32_t count_sntp              — kept for compatibility
 *     uint8_t  flag_send_udp_timesync  — set here, consumed elsewhere
 *     char     sntp_server[30]         — filled by caller before init
 *
 *   Functions (called from other files):
 *     void        update_sntp(void)               — call every 1 s
 *     void        sntp_select_time_server(uint8_t)— triggers a (re)start
 *     uint8_t     SNTPC_GetState(void)            — returns sntpc_Conns_State
 *     void        time_sync_notification_cb(...)  — registered with esp_sntp
 */

#include <string.h>
#include <time.h>
#include <sys/time.h>
#include <netdb.h>
#include <arpa/inet.h>

#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "freertos/event_groups.h"
#include "esp_system.h"
#include "esp_event.h"
#include "esp_log.h"
#include "esp_attr.h"
#include "esp_sleep.h"
#include "nvs_flash.h"
#include "sntp_app.h"
#include "hub_network_manager.h" /* before pack(1) Temco headers */
#include "user_data.h"
#include "define.h"
#include "wifi.h"
#include "esp_sntp.h"
#include "esp_netif.h"
#include "flash.h"

static const char *TAG = "sntp";

/* ── Tunables ─────────────────────────────────────────────────────────────── */
#define SNTP_RETRY_INTERVAL_SEC   45    /* wait this long before re-init       */
#define SNTP_MAX_RETRY_COUNT      10    /* retries before declaring timeout    */
#define SNTP_RESYNC_INTERVAL_SEC  (24u * 3600u)  /* daily re-sync             */
#define SNTP_MIN_VALID_YEAR       2024  /* reject timestamps older than this   */

/* ── Externally visible variables (used by other files — do NOT rename) ───── */
uint8_t  sntpc_Conns_State;
uint8_t  flag_send_udp_timesync;
uint8_t  flag_Update_Sntp;
uint8_t  Update_Sntp_Retry;
uint32_t count_sntp;                   /* kept for ABI compat; not used here  */
char     sntp_server[30];              /* caller fills this before first call  */

/* ── Forward declarations of helpers defined elsewhere ───────────────────── */
/* matches declaration in wifi.h */
void     Get_RTC_by_timestamp(U32_T timestamp, UN_Time *rtc, U8_T source);
int      PCF_systohc(void);
void     update_timers(void);
uint32_t get_current_time(void);
uint32_t Rtc_Set(uint16_t syear, uint8_t smon, uint8_t sday,
                 uint8_t hour,   uint8_t min,  uint8_t sec, uint8_t flag);
void     Send_TimeSync_Broadcast(uint8_t protocol);

/* ── Module-private state ─────────────────────────────────────────────────── */
static uint32_t s_retry_tick  = 0;   /* seconds elapsed in current attempt   */
static uint32_t s_resync_tick = 0;   /* seconds elapsed since last good sync */
static uint8_t  s_fallback_sntp_index; /* next fallback when no custom server */

static const char *const s_fallback_sntp_servers[] = {
    "time.google.com",
    "time.cloudflare.com",
    "pool.ntp.org",
};

/* Used when hostname DNS fails (common when router blocks UDP/53 to public DNS). */
static const char *const s_fallback_sntp_ips[] = {
    "216.239.35.4",     /* time.google.com */
    "162.159.200.123",  /* time.cloudflare.com */
    "129.6.15.28",      /* time.nist.gov */
};

static bool s_use_ip_ntp; /* once set, skip all further hostname DNS for NTP */

static void sntp_save_cached_time(time_t ts)
{
    nvs_handle_t h;
    if (nvs_open(STORAGE_NAMESPACE, NVS_READWRITE, &h) != ESP_OK) {
        return;
    }
    if (nvs_set_i64(h, FLASH_LAST_UNIX_TIME, (int64_t)ts) == ESP_OK) {
        nvs_commit(h);
    }
    nvs_close(h);
}

void sntp_restore_cached_time(void)
{
    nvs_handle_t h;
    int64_t ts = 0;
    struct timeval tv;
    struct tm t;

    if (nvs_open(STORAGE_NAMESPACE, NVS_READONLY, &h) != ESP_OK) {
        return;
    }
    esp_err_t err = nvs_get_i64(h, FLASH_LAST_UNIX_TIME, &ts);
    nvs_close(h);
    if (err != ESP_OK || ts <= 0) {
        return;
    }

    {
        time_t tsec = (time_t)ts;
        gmtime_r(&tsec, &t);
        if ((t.tm_year + 1900) < SNTP_MIN_VALID_YEAR) {
            return;
        }
        tv.tv_sec = tsec;
        tv.tv_usec = 0;
    }
    if (settimeofday(&tv, NULL) == 0) {
        Get_RTC_by_timestamp((U32_T)ts, &Rtc, 1);
        /* Update soft rtc_date without touching missing PCF on Hub. */
        Rtc_Set(Rtc.Clk.year, Rtc.Clk.mon, Rtc.Clk.day,
                Rtc.Clk.hour, Rtc.Clk.min, Rtc.Clk.sec, 0);
        ESP_LOGW(TAG, "Restored cached time from NVS (unix=%lld)", (long long)ts);
    }
}

/* ── Internal helpers ─────────────────────────────────────────────────────── */

static bool sntp_host_is_ipv4(const char *host)
{
    struct in_addr addr;
    return (host != NULL) && (host[0] != '\0') && (inet_aton(host, &addr) != 0);
}

static void sntp_stop_safe(void)
{
    if (esp_sntp_enabled()) {
        esp_sntp_stop();
        ESP_LOGI(TAG, "SNTP STOP");
    }
}

static bool timestamp_is_sane(time_t ts)
{
    struct tm t;
    gmtime_r(&ts, &t);
    int year = t.tm_year + 1900;
    if (year < SNTP_MIN_VALID_YEAR) {
        ESP_LOGW(TAG, "Suspicious NTP year %d — ignoring", year);
        return false;
    }
    return true;
}

static const char *sntp_dns_err(int err)
{
    switch (err) {
    case 0:          return "no result";
    case EAI_NONAME: return "name not found";
    case EAI_FAIL:   return "lookup failed";
    case EAI_FAMILY: return "address family not supported";
    case EAI_MEMORY: return "out of memory";
    case TRY_AGAIN:  return "temporary failure";
    default:         return "unknown";
    }
}

static int sntp_lookup_host(const char *host)
{
    struct addrinfo hints = {
        .ai_family = AF_INET,
        .ai_socktype = SOCK_DGRAM,
    };
    struct addrinfo *res = NULL;
    int err = getaddrinfo(host, "123", &hints, &res);

    if (err != 0 || res == NULL) {
        ESP_LOGE(TAG, "DNS lookup failed for %s: %d (%s)", host, err, sntp_dns_err(err));
        if (res != NULL)
            freeaddrinfo(res);
        return (err != 0) ? err : EAI_FAIL;
    }

    struct sockaddr_in *addr = (struct sockaddr_in *)res->ai_addr;
    ESP_LOGI(TAG, "NTP DNS %s -> %s", host, inet_ntoa(addr->sin_addr));
    freeaddrinfo(res);
    return 0;
}

static void sntp_log_dns_servers(void)
{
    static const char *const ifkeys[] = { "WIFI_STA_DEF", "ETH_DEF" };
    for (unsigned k = 0; k < sizeof(ifkeys) / sizeof(ifkeys[0]); k++) {
        esp_netif_t *netif = esp_netif_get_handle_from_ifkey(ifkeys[k]);
        if (netif == NULL)
            continue;
        for (int i = ESP_NETIF_DNS_MAIN; i <= ESP_NETIF_DNS_FALLBACK; i++) {
            esp_netif_dns_info_t dns = {0};
            if (esp_netif_get_dns_info(netif, i, &dns) != ESP_OK)
                continue;
            if (dns.ip.type != ESP_IPADDR_TYPE_V4 || dns.ip.u_addr.ip4.addr == 0)
                continue;
            ESP_LOGI(TAG, "DNS %s %d: " IPSTR, ifkeys[k], i,
                     esp_ip4_addr1(&dns.ip.u_addr.ip4), esp_ip4_addr2(&dns.ip.u_addr.ip4),
                     esp_ip4_addr3(&dns.ip.u_addr.ip4), esp_ip4_addr4(&dns.ip.u_addr.ip4));
        }
    }
}

static void sntp_pick_ipv4_server(void)
{
    const unsigned nips = sizeof(s_fallback_sntp_ips) / sizeof(s_fallback_sntp_ips[0]);
    const char *ip = s_fallback_sntp_ips[s_fallback_sntp_index % nips];

    strncpy(sntp_server, ip, sizeof(sntp_server) - 1);
    sntp_server[sizeof(sntp_server) - 1] = '\0';
    s_fallback_sntp_index = (uint8_t)((s_fallback_sntp_index + 1) % nips);
}

static void sntp_apply_server_slots(void)
{
    if (s_use_ip_ntp) {
        const unsigned nips = sizeof(s_fallback_sntp_ips) / sizeof(s_fallback_sntp_ips[0]);

        for (int i = 0; i < 4; i++) {
            esp_sntp_setservername((uint8_t)i,
                                  s_fallback_sntp_ips[(s_fallback_sntp_index + (unsigned)i) % nips]);
        }
        if (sntp_host_is_ipv4(sntp_server) ||
            (Modbus.en_sntp == 5 && sntp_server[0] != '\0')) {
            esp_sntp_setservername(0, sntp_server);
        }
        ESP_LOGI(TAG, "NTP using IPv4 (no DNS): %s", sntp_server);
        return;
    }

    esp_sntp_setservername(0, sntp_server);
    esp_sntp_setservername(1, "cn.pool.ntp.org");
    esp_sntp_setservername(2, "time.windows.com");
    esp_sntp_setservername(3, "time.cloudflare.com");
}

static void sntp_log_dns(const char *host)
{
    if (s_use_ip_ntp || sntp_host_is_ipv4(host))
        return;

    if (sntp_lookup_host(host) == 0)
        return;

    wifi_ensure_public_dns(true);
    sntp_log_dns_servers();

    /*
     * Hostname DNS failed even after public DNS push. Do not try another
     * hostname (each getaddrinfo can block ~20 s). Switch to IPv4 NTP only.
     */
    s_use_ip_ntp = true;
    if (Modbus.en_sntp != 5) {
        sntp_pick_ipv4_server();
        ESP_LOGW(TAG, "DNS failed for NTP hostnames — switching to IPv4 '%s'", sntp_server);
    } else {
        ESP_LOGW(TAG, "DNS failed for custom NTP host '%s' — later retries use IPv4 fallbacks",
                 host);
        sntp_pick_ipv4_server();
    }
}

static void sntp_do_init(void)
{
    esp_log_level_set(TAG, ESP_LOG_WARN);

    ESP_LOGI(TAG, "Initializing SNTP");
    sntpc_Conns_State = SNTP_STATE_INITIAL;
    ESP_LOGI(TAG, "SNTP INTIAL");

    sntp_stop_safe();

    esp_sntp_setoperatingmode(SNTP_OPMODE_POLL);

    /*
     * Primary server follows Modbus.en_sntp / UI dropdown when not on IPv4-only path:
     *   2 → time.windows.com
     *   3 → cn.pool.ntp.org
     *   4 → time.nist.gov
     *   5 → customer string in sntp_server[]
     */
    if (s_use_ip_ntp)
    {
        sntp_pick_ipv4_server();
        ESP_LOGI(TAG, "Using IPv4 NTP server '%s'", sntp_server);
    }
    else if (Modbus.en_sntp == 5 && sntp_server[0] != '\0')
    {
        ESP_LOGI(TAG, "Using custom SNTP server from Modbus config: '%s'", sntp_server);
    }
    else
    {
        switch (Modbus.en_sntp) {
        case 2:
            strncpy(sntp_server, "time.windows.com", sizeof(sntp_server) - 1);
            break;
        case 3:
            strncpy(sntp_server, "cn.pool.ntp.org", sizeof(sntp_server) - 1);
            break;
        case 4:
            strncpy(sntp_server, "time.nist.gov", sizeof(sntp_server) - 1);
            break;
        default: {
            const unsigned nservers = sizeof(s_fallback_sntp_servers) / sizeof(s_fallback_sntp_servers[0]);
            const char *name = s_fallback_sntp_servers[s_fallback_sntp_index % nservers];
            strncpy(sntp_server, name, sizeof(sntp_server) - 1);
            s_fallback_sntp_index = (uint8_t)((s_fallback_sntp_index + 1) % nservers);
            break;
        }
        }
        sntp_server[sizeof(sntp_server) - 1] = '\0';
        ESP_LOGI(TAG, "SNTP primary server (en_sntp=%u): '%s'",
                 (unsigned)Modbus.en_sntp, sntp_server);
    }

    sntp_log_dns_servers();
    sntp_log_dns(sntp_server);
    sntp_apply_server_slots();

    esp_sntp_set_time_sync_notification_cb(time_sync_notification_cb);

#ifdef CONFIG_SNTP_TIME_SYNC_METHOD_SMOOTH
    esp_sntp_set_sync_mode(SNTP_SYNC_MODE_SMOOTH);
#endif

    esp_sntp_init();

    sntpc_Conns_State = SNTP_STATE_WAIT;
    s_retry_tick      = 0;
}

/* ── SNTP callback — called from lwIP task on successful sync ─────────────── */
void time_sync_notification_cb(struct timeval *tv)
{
    if (!timestamp_is_sane(tv->tv_sec)) {
        /*
         * Bad timestamp: stay in WAIT state so the retry logic will
         * attempt another sync after SNTP_RETRY_INTERVAL_SEC seconds.
         */
        ESP_LOGW(TAG, "NTP returned bad time — will retry");
        return;
    }

    debug_info((char *)"------ntp completed");

    /* Update application RTC */
    Get_RTC_by_timestamp(tv->tv_sec, &Rtc, 1);

    /*
     * BUG FIX: original passed Rtc.Clk.mon as the seconds argument.
     * Correct parameter order: year, mon, day, hour, min, SEC, flag
     */
    Rtc_Set(Rtc.Clk.year,
            Rtc.Clk.mon,
            Rtc.Clk.day,
            Rtc.Clk.hour,
            Rtc.Clk.min,
            Rtc.Clk.sec,   /* ← fixed: was Rtc.Clk.mon */
            0);

    update_timers();

    update_sntp_last_time = get_current_time();
    Setting_Info.reg.update_sntp_last_time = update_sntp_last_time;

    sntpc_Conns_State = SNTP_STATE_GET_DONE;
    Setting_Info.reg.sync_with_ntp_result = 1;

    flag_Update_Sntp  = 1;
    Update_Sntp_Retry = 0;
    s_fallback_sntp_index = 0;   /* next session starts at first fallback */
    /* Hub keeps IPv4 NTP — DNS is often flaky on LTE / dual-WAN. */
    if (Modbus.mini_type != PROJECT_HUB) {
        s_use_ip_ntp = false; /* allow hostname again after a good sync */
    }
    s_resync_tick     = 0;   /* reset 24-hour counter */

    sntp_save_cached_time(tv->tv_sec);

    sntp_stop_safe();        /* we drive re-sync from update_sntp(); stop polling */

    /* Propagate time to network peers */
    if (Modbus.network_master == 1)
        flag_send_udp_timesync = 1;

    if (Modbus.com_config[0] == BACNET_MASTER ||
        Modbus.com_config[0] == BACNET_SLAVE  ||
        Modbus.com_config[2] == BACNET_MASTER ||
        Modbus.com_config[2] == BACNET_SLAVE)
        Send_TimeSync_Broadcast(BAC_MSTP);
}

/* ── Public API ───────────────────────────────────────────────────────────── */

uint8_t SNTPC_GetState(void)
{
    return sntpc_Conns_State;
}

/*
 * sntp_select_time_server()
 * Called by application code to (re)start SNTP with the selected server type.
 * Signature unchanged from original.
 */
void sntp_select_time_server(uint8_t type)
{
    if (type < 2 || type > 5) return;
    sntp_do_init();
}

void sntp_start_default(void)
{
    if (Modbus.en_sntp < 2) {
        Modbus.en_sntp = 2;
    }
    Setting_Info.reg.en_time_sync_with_pc = 0;
    flag_Update_Sntp = 0;
    Update_Sntp_Retry = 0;
    s_retry_tick = 0;
    sntpc_Conns_State = SNTP_STATE_INITIAL;
    s_fallback_sntp_index = 0;

    /* Hub/LTE: prefer IPv4 NTP (DNS often broken on cellular). Other devices keep hostname defaults. */
    if (Modbus.mini_type == PROJECT_HUB) {
        s_use_ip_ntp = true;
        strncpy(sntp_server, s_fallback_sntp_ips[0], sizeof(sntp_server) - 1);
        sntp_server[sizeof(sntp_server) - 1] = '\0';
        ESP_LOGI(TAG, "Starting default SNTP (Hub/IPv4): %s", sntp_server);
    } else {
        s_use_ip_ntp = false;
        strncpy(sntp_server, s_fallback_sntp_servers[0], sizeof(sntp_server) - 1);
        sntp_server[sizeof(sntp_server) - 1] = '\0';
        ESP_LOGI(TAG, "Starting default SNTP: %s", sntp_server);
    }
    sntp_do_init();
}

static bool sntp_underlay_ready(void)
{
    if (SSID_Info.IP_Wifi_Status == WIFI_NORMAL) {
        return true;
    }
    if (Modbus.ethernet_status == 4) {
        return true;
    }

    /* LTE PPPoS underlay exists only on Hub — never query GSM path on other devices. */
    if (Modbus.mini_type != PROJECT_HUB) {
        return false;
    }

    hub_network_manager_status_t net;
    if (hub_network_manager_get_status(&net) != ESP_OK) {
        return false;
    }
    return net.lte_connected && (net.lte_ip_addr[0] != '\0');
}

/*
 * update_sntp()
 * Call every 1 second.  Drives retry logic and daily re-sync.
 * All variable names and external behaviour identical to original.
 *
 * Key differences:
 *  - Retry fires every SNTP_RETRY_INTERVAL_SEC (30 s) not every 20 s
 *  - Won't restart while a sync is genuinely in progress within the window
 *  - Daily re-sync uses s_resync_tick (private) not the shared count_sntp
 */
void update_sntp(void)
{
    /* WireGuard gateway / Hub: require NTP on (keep 2..5), disable PC sync, prefer IPv4 */
    if (Modbus.mini_type == PROJECT_WIREGUARD_GATEWAY)
    {
        if (Modbus.en_sntp < 2 || Modbus.en_sntp > 5)
            Modbus.en_sntp = 2;
        Setting_Info.reg.en_time_sync_with_pc = 0;
        s_use_ip_ntp = true;
    }

    if (Modbus.en_sntp < 2)
        return;

    /* Guard: Wi-Fi / Ethernet; LTE only when mini_type == PROJECT_HUB */
    if (!sntp_underlay_ready())
        return;
    if (Setting_Info.reg.en_time_sync_with_pc != 0)
        return;

    static bool first_call = true;
    if (first_call)
    {
        esp_log_level_set(TAG, ESP_LOG_WARN);
        s_retry_tick = SNTP_RETRY_INTERVAL_SEC;  /* trigger immediate sync on first call */
        first_call = false;
    }
    if (flag_Update_Sntp == 0) {
        /* ── Waiting for first / retry sync ─────────────────────── */
        s_retry_tick++;

        if (sntpc_Conns_State == SNTP_STATE_GET_DONE) {
            /* Callback already marked success — shouldn't normally land here,
             * but handle it cleanly just in case.                            */
            Update_Sntp_Retry = 0;
            flag_Update_Sntp  = 1;
            s_retry_tick      = 0;
            return;
        }

        if (s_retry_tick >= SNTP_RETRY_INTERVAL_SEC) {
            s_retry_tick = 0;

            if (Update_Sntp_Retry >= SNTP_MAX_RETRY_COUNT) {
                ESP_LOGE(TAG, "NTP sync failed after %d retries", Update_Sntp_Retry);
                debug_info((char *)"update SNTP fail");
                Update_Sntp_Retry = 0;
                flag_Update_Sntp  = 1;
                sntpc_Conns_State = SNTP_STATE_TIMEOUT;
                sntp_stop_safe();
            } else {
                /*
                 * First window: keep the live session (old code stop/re-init
                 * every 20 s discarded in-flight replies). Later windows:
                 * rotate server and re-init.
                 */
                Update_Sntp_Retry++;
                if (Update_Sntp_Retry == 1 &&
                    sntpc_Conns_State == SNTP_STATE_WAIT &&
                    esp_sntp_enabled()) {
                    ESP_LOGW(TAG, "NTP still waiting (1/%d) — keep session",
                             SNTP_MAX_RETRY_COUNT);
                } else {
                    ESP_LOGW(TAG, "NTP retry %d/%d", Update_Sntp_Retry, SNTP_MAX_RETRY_COUNT);
                    sntp_select_time_server(Modbus.en_sntp);
                }
            }
        }

    } else {
        /* ── Sync done — wait for daily re-sync ─────────────────── */
        s_resync_tick++;

        if (s_resync_tick >= SNTP_RESYNC_INTERVAL_SEC) {
            ESP_LOGI(TAG, "24-hour re-sync triggered");
            debug_info((char *)"update SNTP per day");

            flag_Update_Sntp  = 0;
            Update_Sntp_Retry = 0;
            s_resync_tick     = 0;
            s_retry_tick      = 0;

            sntp_select_time_server(Modbus.en_sntp);
        }
    }
}