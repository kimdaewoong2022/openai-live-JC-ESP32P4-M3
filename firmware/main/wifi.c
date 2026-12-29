#include "wifi.h"

#include <ctype.h>
#include <stdatomic.h>
#include <stdlib.h>
#include <string.h>
#include "esp_event.h"
#include "esp_log.h"
#include "esp_netif.h"
#include "esp_netif_sntp.h"
#include "esp_wifi.h"
#include "freertos/FreeRTOS.h"
#include "freertos/event_groups.h"
#include "freertos/semphr.h"
#include "freertos/task.h"

#if CONFIG_ESP_WIFI_NVS_ENABLED || CONFIG_WIFI_RMT_NVS_ENABLED
#error "Disable WIFI_RMT_NVS_ENABLED. Hosted otherwise forces the C6 to use flash."
#endif
#if !CONFIG_ESP_HOSTED_CP_TARGET_ESP32C6 || CONFIG_ESP_HOSTED_SDIO_SLOT != 1 || \
    CONFIG_ESP_HOSTED_SDIO_PIN_CMD != 19 || CONFIG_ESP_HOSTED_SDIO_PIN_CLK != 18 || \
    CONFIG_ESP_HOSTED_SDIO_PIN_D0 != 14 || CONFIG_ESP_HOSTED_SDIO_PIN_D1 != 15 || \
    CONFIG_ESP_HOSTED_SDIO_PIN_D2 != 16 || CONFIG_ESP_HOSTED_SDIO_PIN_D3 != 17 || \
    CONFIG_ESP_HOSTED_SDIO_GPIO_RESET_SLAVE != 54
#error "Incorrect JC-ESP32P4-M3-DEV SDIO configuration"
#endif

enum { WANT = BIT0, IP_UP = BIT1, SYNCED = BIT2, RETRY = BIT3, STARTED = BIT4 };
static EventGroupHandle_t state;
static SemaphoreHandle_t radio;
static atomic_bool initialized;
static _Atomic uint32_t network_epoch, station_ip;
static portMUX_TYPE health_lock = portMUX_INITIALIZER_UNLOCKED;
static unsigned ps_disabled, link_losses, loss_reason;

void p4_wifi_health(unsigned *ps_ok, unsigned *losses, unsigned *last_reason)
{
    portENTER_CRITICAL(&health_lock);
    if (ps_ok) *ps_ok = ps_disabled;
    if (losses) *losses = link_losses;
    if (last_reason) *last_reason = loss_reason;
    portEXIT_CRITICAL(&health_lock);
}

static void time_synced(struct timeval *tv)
{
    if (tv->tv_sec >= 1704067200) xEventGroupSetBits(state, SYNCED);
}

// Keep blocking ESP-Hosted calls off the IDF event loop. C6 events also arrive
// on this loop when the synchronous RPC that triggered them is still in flight.
static void wifi_event(void *arg, esp_event_base_t base, int32_t id, void *data)
{
    if (base == WIFI_EVENT && id == WIFI_EVENT_STA_START) {
        xEventGroupSetBits(state, STARTED);
    } else if (base == IP_EVENT && id == IP_EVENT_STA_GOT_IP) {
        const ip_event_got_ip_t *event = data;
        if (!event || !event->ip_info.ip.addr) return;
        // A duplicate DHCP notification on an established link need not
        // invalidate the call. A real outage clears IP_UP first.
        EventBits_t bits = xEventGroupGetBits(state);
        if (!(bits & WANT)) return;
        if ((bits & IP_UP) && !event->ip_changed && station_ip == event->ip_info.ip.addr)
            return;
        ++network_epoch;
        station_ip = event->ip_info.ip.addr;
        xEventGroupClearBits(state, RETRY);
        xEventGroupSetBits(state, IP_UP);
        esp_netif_sntp_start();
    } else if ((base == WIFI_EVENT && id == WIFI_EVENT_STA_DISCONNECTED) ||
               (base == IP_EVENT && id == IP_EVENT_STA_LOST_IP)) {
        // ClearBits returns the previous state. Count each established link
        // once, excluding join failures and intentional clear_profile calls.
        EventBits_t prior = xEventGroupClearBits(state, IP_UP);
        if ((prior & (WANT | IP_UP)) == (WANT | IP_UP)) {
            const wifi_event_sta_disconnected_t *event = base == WIFI_EVENT ? data : NULL;
            portENTER_CRITICAL(&health_lock);
            ++link_losses;
            loss_reason = event ? event->reason : 0;
            portEXIT_CRITICAL(&health_lock);
        }
        ++network_epoch;
        if (xEventGroupGetBits(state) & WANT) xEventGroupSetBits(state, RETRY);
    }
}

static void reconnect(void *arg)
{
    unsigned delay_sec = 1;
    while (true) {
        xEventGroupWaitBits(state, RETRY, pdFALSE, pdTRUE, portMAX_DELAY);
        vTaskDelay(pdMS_TO_TICKS(delay_sec * 1000));
        xSemaphoreTake(radio, portMAX_DELAY);
        EventBits_t bits = xEventGroupGetBits(state);
        xEventGroupClearBits(state, RETRY);
        if ((bits & (RETRY | WANT | IP_UP)) == (RETRY | WANT)) {
            if (esp_wifi_connect() != ESP_OK) xEventGroupSetBits(state, RETRY);
            delay_sec = delay_sec < 16 ? delay_sec * 2 : 16;
        }
        xSemaphoreGive(radio);
        // Successful associations reset backoff. Never initiate a Live session.
        if (xEventGroupWaitBits(state, IP_UP | RETRY, pdFALSE, pdFALSE,
                                pdMS_TO_TICKS(20000)) & IP_UP) delay_sec = 1;
    }
}

#define TRY(call) do { esp_err_t status = (call); if (status != ESP_OK) return status; } while (0)

esp_err_t p4_wifi_init(void)
{
    if (initialized) return ESP_OK;
    if (state) return ESP_ERR_INVALID_STATE;
    state = xEventGroupCreate();
    radio = xSemaphoreCreateMutex();
    if (!state || !radio) return ESP_ERR_NO_MEM;

    // Host and RPC diagnostic output can include identifiers at higher levels.
    esp_log_level_set("wifi", ESP_LOG_NONE);
    esp_log_level_set("wpa", ESP_LOG_NONE);
    esp_log_level_set("rpc_utils", ESP_LOG_NONE);
    TRY(esp_netif_init());
    esp_err_t loop = esp_event_loop_create_default();
    if (loop != ESP_OK && loop != ESP_ERR_INVALID_STATE) return loop;
    if (!esp_netif_create_default_wifi_sta()) return ESP_ERR_NO_MEM;
    wifi_init_config_t cfg = WIFI_INIT_CONFIG_DEFAULT();
    cfg.nvs_enable = false;
    TRY(esp_wifi_init(&cfg));
    TRY(esp_wifi_set_storage(WIFI_STORAGE_RAM));
    TRY(esp_wifi_set_mode(WIFI_MODE_STA));
    TRY(esp_event_handler_register(WIFI_EVENT, ESP_EVENT_ANY_ID, wifi_event, NULL));
    TRY(esp_event_handler_register(IP_EVENT, ESP_EVENT_ANY_ID, wifi_event, NULL));

    esp_sntp_config_t ntp = ESP_NETIF_SNTP_DEFAULT_CONFIG_MULTIPLE(
        2, ESP_SNTP_SERVER_LIST("pool.ntp.org", "time.google.com"));
    ntp.start = false;
    ntp.wait_for_sync = false;
    ntp.sync_cb = time_synced;
    TRY(esp_netif_sntp_init(&ntp));
    TRY(esp_wifi_start());
    if (!(xEventGroupWaitBits(state, STARTED, pdFALSE, pdTRUE,
                              pdMS_TO_TICKS(6000)) & STARTED)) return ESP_ERR_TIMEOUT;
    // Synchronous C6 RPC only at startup, before association or audio.
    // Older radios may not support this setting. Keep Wi-Fi usable either way.
    esp_err_t ps = esp_wifi_set_ps(WIFI_PS_NONE);
    if (ps != ESP_OK && ps != ESP_ERR_NOT_SUPPORTED) {
        vTaskDelay(pdMS_TO_TICKS(80));
        ps = esp_wifi_set_ps(WIFI_PS_NONE);
    }
    portENTER_CRITICAL(&health_lock);
    ps_disabled = ps == ESP_OK;
    portEXIT_CRITICAL(&health_lock);
    if (xTaskCreate(reconnect, "wifi_retry", 4096, NULL, 4, NULL) != pdPASS)
        return ESP_ERR_NO_MEM;
    initialized = true;
    return ESP_OK;
}

esp_err_t p4_wifi_scan(unsigned *count)
{
    if (!count) return ESP_ERR_INVALID_ARG;
    *count = 0;
    if (!initialized) return ESP_ERR_INVALID_STATE;
    xSemaphoreTake(radio, portMAX_DELAY);
    uint16_t found = 0;
    esp_err_t result = esp_wifi_scan_start(NULL, true);
    if (result == ESP_OK) {
        result = esp_wifi_scan_get_ap_num(&found);
        (void)esp_wifi_clear_ap_list();
    }
    xSemaphoreGive(radio);
    if (result == ESP_OK) *count = found;
    return result;
}

// Single control task and one short-lived worker. Publish the snapshot by
// storing the final status only after the worker's last access to the list.
static atomic_int scan_status = ESP_ERR_INVALID_STATE;
static p4_ap_t networks[P4_SCAN_MAX];
static unsigned network_count;

static void add_ap(const wifi_ap_record_t *record)
{
    const char *name = (const char *)record->ssid;
    size_t n = strnlen(name, sizeof(record->ssid));
    if (!n || n > 32) return;
    for (size_t i = 0; i < n; ++i)
        if (record->ssid[i] < 0x20 || record->ssid[i] == 0x7f) return;

    wifi_auth_mode_t mode = record->authmode;
    bool supported = mode == WIFI_AUTH_WPA2_PSK || mode == WIFI_AUTH_WPA_WPA2_PSK ||
                     mode == WIFI_AUTH_WPA3_PSK || mode == WIFI_AUTH_WPA2_WPA3_PSK ||
                     mode == WIFI_AUTH_WPA3_EXT_PSK || mode == WIFI_AUTH_WPA3_EXT_PSK_MIXED_MODE;
    unsigned i = 0;
    while (i < network_count && strcmp(networks[i].ssid, name)) ++i;
    if (i < network_count) {
        // Prefer a usable AP over an unsupported one sharing its name.
        if (networks[i].supported != supported ? !supported : networks[i].rssi >= record->rssi)
            return;
        --network_count;
        memmove(&networks[i], &networks[i + 1], (network_count - i) * sizeof(*networks));
    }
    if (network_count == P4_SCAN_MAX) return;
    i = network_count++;
    while (i && networks[i - 1].rssi < record->rssi) {
        networks[i] = networks[i - 1];
        --i;
    }
    networks[i] = (p4_ap_t){.rssi = record->rssi, .supported = supported};
    memcpy(networks[i].ssid, name, n);
}

static void scan_task(void *arg)
{
    network_count = 0;
    xSemaphoreTake(radio, portMAX_DELAY);
    esp_err_t rc = esp_wifi_scan_start(NULL, true);
    // A stale saved network can keep the C6 associating, blocking scans.
    // Interrupt only a failed association, never an existing IP connection.
    if (rc == ESP_ERR_WIFI_STATE && (xEventGroupGetBits(state) & (WANT | IP_UP)) == WANT) {
        (void)esp_wifi_disconnect();
        xEventGroupSetBits(state, RETRY);
        rc = esp_wifi_scan_start(NULL, true);
    }
    if (rc == ESP_OK) {
        uint16_t found = 0;
        rc = esp_wifi_scan_get_ap_num(&found);
        if (rc == ESP_OK && found) {
            if (found > P4_SCAN_MAX) found = P4_SCAN_MAX;
            wifi_ap_record_t *records = calloc(found, sizeof(*records));
            rc = records ? esp_wifi_scan_get_ap_records(&found, records) : ESP_ERR_NO_MEM;
            if (rc == ESP_OK)
                for (unsigned i = 0; i < found; ++i) add_ap(&records[i]);
            free(records);
        }
        if (rc != ESP_OK || !found) (void)esp_wifi_clear_ap_list();
    }
    xSemaphoreGive(radio);
    scan_status = rc == ESP_ERR_NOT_FINISHED ? ESP_FAIL : rc;
    vTaskDelete(NULL);
}

esp_err_t p4_scan_start(void)
{
    if (!initialized) return ESP_ERR_INVALID_STATE;
    if (scan_status == ESP_ERR_NOT_FINISHED) return ESP_OK;
    scan_status = ESP_ERR_NOT_FINISHED;
    if (xTaskCreate(scan_task, "wifi_scan", 6144, NULL, 4, NULL) != pdPASS) {
        scan_status = ESP_ERR_INVALID_STATE;
        return ESP_ERR_NO_MEM;
    }
    return ESP_OK;
}

esp_err_t p4_scan_read(p4_ap_t out[P4_SCAN_MAX], unsigned *count)
{
    if (!out || !count) return ESP_ERR_INVALID_ARG;
    *count = 0;
    esp_err_t rc = scan_status;
    if (rc == ESP_ERR_NOT_FINISHED) return rc;
    if (rc == ESP_OK) {
        memcpy(out, networks, network_count * sizeof(*out));
        *count = network_count;
    }
    scan_status = ESP_ERR_INVALID_STATE;
    return rc;
}

static void clear_profile(void)
{
    xEventGroupClearBits(state, WANT | IP_UP | RETRY);
    ++network_epoch;
    (void)esp_wifi_disconnect();
    wifi_config_t blank = {0};
    (void)esp_wifi_set_config(WIFI_IF_STA, &blank);
}

esp_err_t p4_wifi_connect(const char *ssid, const char *password)
{
    if (!initialized) return ESP_ERR_INVALID_STATE;
    if (!ssid || !password) return ESP_ERR_INVALID_ARG;
    size_t n = strnlen(ssid, 33), m = strnlen(password, 65);
    if (!n || n > 32 || m < 8 || m > 64) return ESP_ERR_INVALID_ARG;
    if (m == 64) {
        for (size_t i = 0; i < m; i++)
            if (!isxdigit((unsigned char)password[i])) return ESP_ERR_INVALID_ARG;
    }
    xSemaphoreTake(radio, portMAX_DELAY);
    if (xEventGroupGetBits(state) & WANT) clear_profile();
    wifi_config_t profile = {0};
    memcpy(profile.sta.ssid, ssid, n);
    memcpy(profile.sta.password, password, m);
    profile.sta.threshold.authmode = WIFI_AUTH_WPA2_PSK;
    profile.sta.pmf_cfg.capable = true;
    profile.sta.sae_pwe_h2e = WPA3_SAE_PWE_BOTH;
    esp_err_t result = esp_wifi_set_config(WIFI_IF_STA, &profile);
    explicit_bzero(&profile, sizeof(profile));
    if (result == ESP_OK) {
        xEventGroupSetBits(state, WANT);
        result = esp_wifi_connect();
        if (result != ESP_OK) clear_profile();
    }
    xSemaphoreGive(radio);
    return result;
}

bool p4_wifi_connected(void)
{
    const EventBits_t mask = WANT | IP_UP;
    return initialized && (xEventGroupGetBits(state) & mask) == mask;
}

bool p4_wifi_ip(char address[16])
{
    if (!address) return false;
    address[0] = 0;
    if (!p4_wifi_connected()) return false;
    const esp_ip4_addr_t ip = {.addr = station_ip};
    return ip.addr && esp_ip4addr_ntoa(&ip, address, 16) != NULL;
}

bool p4_wifi_ready(void)
{
    const EventBits_t mask = WANT | IP_UP | SYNCED;
    return initialized && (xEventGroupGetBits(state) & mask) == mask;
}

uint32_t p4_wifi_epoch(void)
{
    return atomic_load(&network_epoch);
}

void p4_wifi_disconnect(void)
{
    if (!initialized) return;
    xSemaphoreTake(radio, portMAX_DELAY);
    clear_profile();
    xSemaphoreGive(radio);
}
