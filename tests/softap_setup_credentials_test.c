/*
 * Security properties for the setup access point and its credential save path.
 *
 * An attacker who can learn the setup join secret from one controller (or from
 * the firmware image, when every controller uses the same secret) must not be
 * able to join another controller and replace its station network.
 *
 * The station-failure paths in wifi.c are what start that access point.
 * Modbus writes that also store station credentials are a different interface
 * and are not covered here.
 */
#include "test_platform.h"
#include "wifi.h"
#include "wifi_web_server.h"
#include "flash.h"
#include "nvs.h"

#include <stdio.h>
#include <string.h>

static const char k_owner_ssid[] = "owner-net";
static const char k_owner_secret[] = "placeholder-owner-secret";
static const char k_attacker_ssid[] = "attacker-net";
static const char k_attacker_secret[] = "placeholder-station-secret";

static int g_failures;

static void fail(const char *name, const char *why)
{
    fprintf(stderr, "FAIL %s: %s\n", name, why);
    g_failures++;
}

static void seed_owner_station(void)
{
    memset(&SSID_Info, 0, sizeof(SSID_Info));
    SSID_Info.MANUEL_EN = 1;
    memcpy(SSID_Info.name, k_owner_ssid, sizeof(k_owner_ssid));
    memcpy(SSID_Info.password, k_owner_secret, sizeof(k_owner_secret));
    if (save_wifi_info() != ESP_OK) {
        fail("seed_owner_station", "could not store the owner station record");
    }
}

static void load_station_from_nvs(void)
{
    nvs_handle_t handle;
    size_t len = sizeof(STR_SSID);
    memset(&SSID_Info, 0, sizeof(SSID_Info));
    if (nvs_open(STORAGE_NAMESPACE, NVS_READONLY, &handle) != ESP_OK) {
        return;
    }
    /* read_default_from_flash loads the station blob, then clears link status. */
    nvs_get_blob(handle, FLASH_SSID_INFO, &SSID_Info, &len);
    nvs_close(handle);
    SSID_Info.IP_Wifi_Status = 0;
}

static int station_ssid_is(const char *ssid)
{
    uint8_t got[32];
    uint8_t expect[32];
    if (!test_sta_ssid(got, sizeof(got))) return 0;
    memset(expect, 0, sizeof(expect));
    memcpy(expect, ssid, strlen(ssid) + 1);
    return memcmp(got, expect, sizeof(expect)) == 0;
}

static int secrets_match(const uint8_t *a, const uint8_t *b)
{
    return memcmp(a, b, 65) == 0;
}

/* Bring the victim up the way wifi_task does, then replay another device's
 * setup join secret. Returns 1 when that client replaced the station network. */
static int shared_secret_retargets(test_sta_outcome_t outcome)
{
    uint8_t secret_a[65];
    uint8_t secret_b[65];
    char body[128];

    test_reset_device(1);
    test_nvs_reset();
    test_clear_radio_state();
    wifi_web_server_stop();
    test_set_sta_outcome(TEST_STA_TIMEOUT);
    seed_owner_station();
    wifi_start_softap();
    test_setup_ap_join_secret(secret_a, sizeof(secret_a));

    test_reset_device(2);
    test_nvs_reset();
    test_clear_radio_state();
    wifi_web_server_stop();
    test_set_sta_outcome(outcome);
    seed_owner_station();
    wifi_init_sta();

    if (!test_setup_ap_is_up()) {
        return 0;
    }
    test_setup_ap_join_secret(secret_b, sizeof(secret_b));

    int open_ap = test_setup_ap_authmode() == WIFI_AUTH_OPEN;
    int joined = open_ap || secrets_match(secret_a, secret_b);
    if (!joined) {
        return 0;
    }
    if (!test_http_has_handler(HTTP_POST, "/save")) {
        return 0;
    }

    snprintf(body, sizeof(body), "ssid=%s&password=%s", k_attacker_ssid, k_attacker_secret);
    test_dispatch_http(HTTP_POST, "/save", body);

    /* Reboot: driver state is gone, station record comes back from NVS,
     * and wifi_init_sta applies it to the station interface. */
    test_clear_radio_state();
    wifi_web_server_stop();
    load_station_from_nvs();
    test_set_sta_outcome(TEST_STA_TIMEOUT);
    wifi_init_sta();
    return station_ssid_is(k_attacker_ssid);
}

static void test_timeout_does_not_retarget(void)
{
    const char *name = "test_association_timeout_does_not_let_shared_setup_secret_retarget_station";
    if (shared_secret_retargets(TEST_STA_TIMEOUT)) {
        fail(name, "a client that joined with another device's setup secret replaced the station network");
    } else {
        printf("PASS %s\n", name);
    }
}

static void test_five_failures_do_not_retarget(void)
{
    const char *name = "test_repeated_association_failures_do_not_let_shared_setup_secret_retarget_station";
    if (shared_secret_retargets(TEST_STA_FIVE_DISCONNECTS)) {
        fail(name, "a client that joined with another device's setup secret replaced the station network");
    } else {
        printf("PASS %s\n", name);
    }
}

static void test_unconfigured_station_does_not_open_setup_ap(void)
{
    const char *name = "test_unconfigured_station_does_not_open_setup_ap";
    test_reset_device(3);
    test_nvs_reset();
    test_clear_radio_state();
    wifi_web_server_stop();
    memset(&SSID_Info, 0, sizeof(SSID_Info));
    SSID_Info.MANUEL_EN = 0;
    wifi_init_sta();
    if (test_setup_ap_is_up()) {
        fail(name, "station mode disabled and the setup access point still came up");
    } else {
        printf("PASS %s\n", name);
    }
}

int main(void)
{
    /* Timeout first so the disconnect counter is still at zero for the
     * five-failure case, which arms only on the fifth disconnect. */
    test_timeout_does_not_retarget();
    test_five_failures_do_not_retarget();
    test_unconfigured_station_does_not_open_setup_ap();
    if (g_failures) {
        fprintf(stderr, "%d security test(s) failed\n", g_failures);
        return 1;
    }
    printf("all setup-credential security tests passed\n");
    return 0;
}
